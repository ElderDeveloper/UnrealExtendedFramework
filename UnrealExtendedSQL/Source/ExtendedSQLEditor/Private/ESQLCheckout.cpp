// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCheckout.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "ISourceControlState.h"
#include "IncludeSQLite.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "SourceControlOperations.h"
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <bcrypt.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"

namespace ESQL
{
	bool Checkout(const FString& Directory, const TArray<FString>& Files, FString& Error)
	{
		if (Files.IsEmpty()) return true;
		const auto Fail = [&Error](FString Reason) { Error = MoveTemp(Reason); return false; };
		const FString Root = FPaths::ConvertRelativePathToFull(Directory);
		ISourceControlModule& SCM = ISourceControlModule::Get();
		ISourceControlProvider& Provider = SCM.GetProvider();
		const bool bManaged = SCM.IsEnabled() && Provider.UsesCheckout();
		if (bManaged && !Provider.IsAvailable()) return Fail(TEXT("Source control is offline. Reconnect before publishing."));
		TArray<FString> ToCheckout, ToAdd;
		for (const FString& Item : Files)
		{
			const FString File = FPaths::ConvertRelativePathToFull(Item);
			if (!FPaths::IsUnderDirectory(File, Root)) return Fail(TEXT("Outside the source directory: ") + File);
			if (!bManaged) continue; // Git's index is inspected by the authoring tool. Never stage changes.
			const FSourceControlStatePtr State = Provider.GetState(File, EStateCacheUsage::ForceUpdate);
			if (!State || State->IsUnknown() || State->IsConflicted() || State->IsDeleted())
				return Fail(TEXT("Resolve source-control state for ") + File);
			FString Owner;
			if (State->IsCheckedOutOther(&Owner)) return Fail(File + TEXT(" is checked out by ") + Owner);
			if (State->IsAdded() || State->IsCheckedOut()) continue;
			if (!State->IsSourceControlled() && State->CanAdd()) ToAdd.AddUnique(File);
			else if (State->IsCurrent() && State->CanCheckout()) ToCheckout.AddUnique(File);
			else return Fail(TEXT("Cannot check out ") + File);
		}
		if (!ToCheckout.IsEmpty() && Provider.Execute(ISourceControlOperation::Create<FCheckOut>(), ToCheckout) != ECommandResult::Succeeded)
			return Fail(TEXT("Checkout failed. The working draft is unchanged."));
		if (!ToAdd.IsEmpty() && Provider.Execute(ISourceControlOperation::Create<FMarkForAdd>(), ToAdd) != ECommandResult::Succeeded)
			return Fail(TEXT("Mark for add failed. Add the new row files before publishing."));
		for (const FString& File : Files)
		{
			if (IFileManager::Get().IsReadOnly(*File))
				return Fail(TEXT("Source file is read-only: ") + File);
		}
		return true;
	}

	FCandidate::~FCandidate()
	{
		if (!Scratch.IsEmpty()) IFileManager::Get().DeleteDirectory(*Scratch, false, true);
	}

	bool FCandidate::Prepare(const FString& WorkDirectory, FJsonObject& Request, FString& Error)
	{
		const auto Fail = [&Error](FString Reason) { Error = MoveTemp(Reason); return false; };
		if (!Scratch.IsEmpty()) return Fail(TEXT("A candidate can only be prepared once."));
		const FString Temp = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Candidate-") + FGuid::NewGuid().ToString());
		if (!::CreateDirectoryW(*Temp, nullptr)) return Fail(TEXT("Cannot reserve the private candidate directory."));
		Scratch = Temp;
		const FString Work = FPaths::ConvertRelativePathToFull(WorkDirectory);
		const TSharedRef<FJsonObject> Hashes = MakeShared<FJsonObject>();
		TArray<HANDLE> Handles;
		ON_SCOPE_EXIT { for (HANDLE Handle : Handles) ::CloseHandle(Handle); };
		// An exclusive main handle freezes the file set while we copy sidecars.
		// Even a read-only external GUI must finish the handoff first.
		for (const TCHAR* Name : { TEXT("work.db"), TEXT("work.db-wal"), TEXT("work.db-shm"), TEXT("work.db-journal") })
		{
			const FString Source = Work / Name;
			HANDLE Handle = ::CreateFileW(*Source, GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (Handle == INVALID_HANDLE_VALUE)
			{
				if (::GetLastError() == ERROR_FILE_NOT_FOUND && FCString::Strcmp(Name, TEXT("work.db")) != 0)
				{
					Hashes->SetField(Name, MakeShared<FJsonValueNull>());
					continue;
				}
				return Fail(TEXT("Missing or busy file. Close the external editor and retry: ") + Source);
			}
			Handles.Add(Handle);
			LARGE_INTEGER Size;
			if (!::GetFileSizeEx(Handle, &Size) || Size.QuadPart < 0 || Size.QuadPart > 256 * 1024 * 1024)
				return Fail(TEXT("Authoring file exceeds the 256 MiB copy limit: ") + Source);
			TArray<uint8> Bytes;
			Bytes.SetNumUninitialized(static_cast<int32>(Size.QuadPart));
			DWORD Read = 0;
			if ((!Bytes.IsEmpty() && !::ReadFile(Handle, Bytes.GetData(), Bytes.Num(), &Read, nullptr)) ||
				Read != static_cast<DWORD>(Bytes.Num()) || !FFileHelper::SaveArrayToFile(Bytes, *(Scratch / Name)))
				return Fail(TEXT("Cannot copy ") + Source);
			BCRYPT_ALG_HANDLE Algorithm = nullptr;
			if (BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
				return Fail(TEXT("SHA-256 is unavailable."));
			uint8 Hash[32];
			BCRYPT_HASH_HANDLE Context = nullptr;
			const bool bOk = BCryptCreateHash(Algorithm, &Context, nullptr, 0, nullptr, 0, 0) >= 0 &&
				(Bytes.IsEmpty() || BCryptHashData(Context, Bytes.GetData(), Bytes.Num(), 0) >= 0) &&
				BCryptFinishHash(Context, Hash, sizeof(Hash), 0) >= 0;
			if (Context) BCryptDestroyHash(Context);
			BCryptCloseAlgorithmProvider(Algorithm, 0);
			if (!bOk) return Fail(TEXT("Cannot fingerprint ") + Source);
			Hashes->SetStringField(Name, BytesToHex(Hash, sizeof(Hash)).ToLower());
		}

		const FString Path = Scratch / TEXT("work.db");
		sqlite3* Db = nullptr;
		ON_SCOPE_EXIT { if (Db) sqlite3_close_v2(Db); };
		if (IFileManager::Get().FileSize(*Path) < 100 ||
			sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_PRIVATECACHE, "esql-fs") != SQLITE_OK)
			return Fail(TEXT("Could not open the local copy for recovery."));
		sqlite3_limit(Db, SQLITE_LIMIT_LENGTH, 16 * 1024 * 1024);
		sqlite3_limit(Db, SQLITE_LIMIT_SQL_LENGTH, 1024 * 1024);
		sqlite3_exec(Db, "PRAGMA trusted_schema=OFF; PRAGMA temp_store=MEMORY", nullptr, nullptr, nullptr);
		auto Check = [Db](const char* Sql, const char* Expected)
		{
			sqlite3_stmt* S = nullptr;
			if (sqlite3_prepare_v2(Db, Sql, -1, &S, nullptr) != SQLITE_OK) return false;
			const bool bMatches = sqlite3_step(S) == SQLITE_ROW && sqlite3_column_text(S, 0) &&
				sqlite3_stricmp(reinterpret_cast<const char*>(sqlite3_column_text(S, 0)), Expected) == 0;
			return sqlite3_finalize(S) == SQLITE_OK && bMatches;
		};
		if (!Check("PRAGMA locking_mode=EXCLUSIVE", "exclusive") ||
			!Check("PRAGMA journal_mode=DELETE", "delete") || !Check("PRAGMA quick_check(1)", "ok"))
			return Fail(TEXT("Recovery or integrity check failed. Original files are untouched."));
		const TSharedRef<FJsonObject> Recovered = MakeShared<FJsonObject>();
		Recovered->SetStringField(TEXT("path"), Path);
		Recovered->SetObjectField(TEXT("files"), Hashes);
		Request.SetObjectField(TEXT("recovered"), Recovered);
		return true;
	}
}
