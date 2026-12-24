// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSlot.h"

#include "ESQLConnection.h"
#include "ESQLExecution.h"
#include "ESQLFault.h"
#include "ESQLFileLayer.h"
#include "ESQLStorageInternal.h"
#include "IncludeSQLite.h"
#include "HAL/FileManager.h"
#include "Hash/xxhash.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

#if ESQL_PROBE
namespace
{
	FCriticalSection FaultLock;
	TArray<FString> FaultTrace;
	int32 FaultIndex = -1;
	bool bExitAtFault = false;
}
void FESQLStorageProbe::Arm(int32 Index, bool bHardExit)
{
	FScopeLock Lock(&FaultLock);
	FaultTrace.Reset();
	FaultIndex = Index;
	bExitAtFault = bHardExit;
}

TArray<FString> FESQLStorageProbe::Disarm()
{
	FScopeLock Lock(&FaultLock);
	FaultIndex = -1;
	return MoveTemp(FaultTrace);
}

bool FESQLStorageProbe::Point(const TCHAR* Operation)
{
	FScopeLock Lock(&FaultLock);
	if (FaultIndex < 0) return false;
	FaultTrace.Emplace(Operation);
	if (FaultTrace.Num() != FaultIndex) return false;
#if PLATFORM_WINDOWS
	if (bExitAtFault) ::TerminateProcess(::GetCurrentProcess(), 84);
#endif
	return true;
}
#endif

namespace ESQL::Slots
{
	static FESQLResult Failure(const TCHAR* Message, EESQLStatus Code = EESQLStatus::StorageFailed)
	{
		return FESQLResult::Error(Code, Message);
	}

	/** Call right after a refused file call. A full disk, a missing right and a busy file need different answers. */
	static FESQLResult Refused(const TCHAR* Message)
	{
#if PLATFORM_WINDOWS
		switch (::GetLastError())
		{
		case ERROR_SHARING_VIOLATION:
		case ERROR_LOCK_VIOLATION:
			return FESQLResult::Error(EESQLStatus::InUse, FString(Message) + TEXT(" Another program holds a file."));
		case ERROR_ACCESS_DENIED:
			return FESQLResult::Error(EESQLStatus::AccessDenied, FString(Message) + TEXT(" Access was denied."));
		case ERROR_DISK_FULL:
		case ERROR_HANDLE_DISK_FULL:
			return FESQLResult::Error(EESQLStatus::StorageFailed, FString(Message) + TEXT(" The disk is full."), SQLITE_FULL);
		}
#endif
		return Failure(Message);
	}

	bool Flush(const FString& Path, const TArray<uint8>* Data)
	{
#if PLATFORM_WINDOWS
		HANDLE File = FileLayer::OpenHandle(Path, GENERIC_WRITE, 0, Data ? CREATE_NEW : OPEN_EXISTING);
		if (File == INVALID_HANDLE_VALUE) return false;
		DWORD Written = 0;
		const bool bDone = (!Data || Data->IsEmpty() || (!ESQL_FAULT("slot.write") &&
			::WriteFile(File, Data->GetData(), Data->Num(), &Written, nullptr) && Written == DWORD(Data->Num()))) &&
			!ESQL_FAULT("slot.sync") && ::FlushFileBuffers(File);
		const DWORD Error = ::GetLastError();
		const bool bClosed = ::CloseHandle(File) != 0;
		if (!bDone) ::SetLastError(Error);
		return bClosed && bDone;
#else
		return false;
#endif
	}

	static bool WriteText(const FString& Path, const FString& Value)
	{
		FTCHARToUTF8 Utf8(*Value);
		TArray<uint8> Data;
		Data.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		return Flush(Path + TEXT(".tmp"), &Data) && FileLayer::Rename(Path + TEXT(".tmp"), Path);
	}

	FESQLResult Dropped()
	{
		return Failure(TEXT("Copy cancelled at suspend."), EESQLStatus::Cancelled);
	}

	/** A save that another program holds is busy and one that is gone is missing. Any other failure to read it is damage. */
	static FESQLResult ReadBlocks(const FString& Path, int64 Limit, const TAtomic<bool>* Cancelled,
		TFunctionRef<void(const uint8*, int32)> Take)
	{
#if PLATFORM_WINDOWS
		HANDLE File = FileLayer::OpenHandle(Path, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING);
		if (File == INVALID_HANDLE_VALUE)
		{
			if (::GetLastError() == ERROR_FILE_NOT_FOUND) return Failure(TEXT("Missing file of a save."), EESQLStatus::NotFound);
			FESQLResult Result = Refused(TEXT("Cannot open a save."));
			if (Result.Status == EESQLStatus::StorageFailed) Result.Status = EESQLStatus::Damaged;
			return Result;
		}
		ON_SCOPE_EXIT { ::CloseHandle(File); };
		TArray<uint8> Buffer;
		Buffer.SetNumUninitialized(256 * 1024);
		for (;;)
		{
			if (Cancelled && Cancelled->Load()) return Dropped();
			DWORD Count = 0;
			if (!::ReadFile(File, Buffer.GetData(), Buffer.Num(), &Count, nullptr) || Count > Limit)
				return Failure(TEXT("Unreadable save."), EESQLStatus::Damaged);
			if (!Count) return {};
			Limit -= Count;
			Take(Buffer.GetData(), Count);
		}
#else
		return Failure(TEXT("Unsupported platform."), EESQLStatus::Unsupported);
#endif
	}

	FString Hex(const FXxHash128& Hash)
	{
		uint8 Bytes[16];
		Hash.ToByteArray(Bytes);
		return BytesToHex(Bytes, 16);
	}

	static FESQLResult Digest(const FString& Path, FString& Out, const TAtomic<bool>* Cancelled = nullptr)
	{
		FXxHash128Builder Builder;
		int64 Size = 0;
		FESQLResult Result = ReadBlocks(Path, MAX_int64, Cancelled, [&](const uint8* Data, int32 Count)
		{
			Builder.Update(Data, Count);
			Size += Count;
		});
		if (Result.IsSuccess() && Size < 100) Result = Failure(TEXT("Truncated save."), EESQLStatus::Damaged);
		if (Result.IsSuccess()) Out = Hex(Builder.Finalize());
		return Result;
	}

	FString Digest(const FString& Path)
	{
		FString Hash;
		Digest(Path, Hash);
		return Hash;
	}

	static FESQLResult TransformCopy(const FString& Path, const FESQLCommand& Command, const FESQLLimits& Limits)
	{
		sqlite3* Db = nullptr;
		ON_SCOPE_EXIT { if (Db) sqlite3_close_v2(Db); };
		if (sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_PRIVATECACHE, FileLayer::Name()) != SQLITE_OK ||
			!FileLayer::Configure(Db) || sqlite3_exec(Db,
				"PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON; PRAGMA temp_store=MEMORY; PRAGMA journal_mode=DELETE",
				nullptr, nullptr, nullptr) != SQLITE_OK)
			return Failure(TEXT("Cannot open the private snapshot for changes."));
		// No live feed or managed-world revision advance. The copy still identifies its source cut.
		auto Results = Execution::WriteGroup(Db, MakeArrayView(&Command, 1), Limits);
		return MoveTemp(Results[0]);
	}

	void StopWhen(sqlite3* Db, const TAtomic<bool>* Cancelled)
	{
		if (Cancelled) sqlite3_progress_handler(Db, 1000, [](void* Flag) -> int
		{
			return static_cast<const TAtomic<bool>*>(Flag)->Load();
		}, const_cast<TAtomic<bool>*>(Cancelled));
	}

	/** StepsLeft must live as long as the connection. */
	static FESQLResult Reopen(const FString& Path, sqlite3*& Db, int64& StepsLeft)
	{
		const int Code = sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READONLY | SQLITE_OPEN_PRIVATECACHE, FileLayer::Name());
		if (Code != SQLITE_OK) return Failure(TEXT("Cannot reopen the standalone destination."),
			Code == SQLITE_BUSY ? EESQLStatus::InUse : EESQLStatus::StorageFailed);
		BoundFileChecks(Db, IFileManager::Get().FileSize(*Path), FESQLLimits().MaxValueBytes, StepsLeft);
		// The full check looks up every row in every index. With SQLite's 2 MB of cache it reads most pages again and again.
		if (!FileLayer::Configure(Db) || sqlite3_exec(Db, "PRAGMA query_only=ON; PRAGMA trusted_schema=OFF; PRAGMA temp_store=MEMORY;"
			"PRAGMA cache_size=-32768", nullptr, nullptr, nullptr) != SQLITE_OK)
			return Failure(TEXT("Cannot configure destination verification."));
		return {};
	}

	FESQLResult Inspect(const FString& Path, FESQLUpgradeReport* Out, const TAtomic<bool>* Cancelled)
	{
		int64 StepsLeft = 0;
		sqlite3* Db = nullptr;
		ON_SCOPE_EXIT { if (Db) sqlite3_close_v2(Db); };
		const FESQLResult Opened = Reopen(Path, Db, StepsLeft);
		if (!Opened.IsSuccess()) return Opened;
		StopWhen(Db, Cancelled);
		sqlite3_stmt* Statement = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Statement); };
		const char* Check = "SELECT (SELECT integrity_check FROM pragma_integrity_check)='ok' "
			"AND NOT EXISTS (SELECT 1 FROM pragma_foreign_key_check) AND (SELECT journal_mode FROM pragma_journal_mode)='delete'";
		if (sqlite3_prepare_v2(Db, Check, -1, &Statement, nullptr) != SQLITE_OK || sqlite3_step(Statement) != SQLITE_ROW ||
			sqlite3_column_int(Statement, 0) != 1)
			return Cancelled && Cancelled->Load() ? Dropped()
				: Failure(TEXT("Invalid standalone database or references."), EESQLStatus::Damaged);
		return Out ? FESQLWorld::ReadMeta(Db, *Out) : FESQLResult();
	}

	static FESQLResult Identify(const FString& Path, FESQLUpgradeReport& Out)
	{
		int64 StepsLeft = 0;
		sqlite3* Db = nullptr;
		ON_SCOPE_EXIT { if (Db) sqlite3_close_v2(Db); };
		const FESQLResult Opened = Reopen(Path, Db, StepsLeft);
		return Opened.IsSuccess() ? FESQLWorld::ReadMeta(Db, Out) : Opened;
	}

	static FString Proof(const FESQLUpgradeReport& Meta, const FString& SqlHash, const FString& ActorHash)
	{
		return FString::Printf(TEXT("ESQL1|%s|%s|%d|%lld|%lld|%s|%s"), *Meta.ProfileId, *Meta.WorldId,
			Meta.Version, Meta.Revision, Meta.Epoch, *SqlHash, *ActorHash);
	}

	// Number determines order. A GUID prevents reuse after a failed attempt, prune or slot deletion.
	static bool SplitName(const FString& Name, FString& Stem, FString& Suffix)
	{
		if (Name.Len() < 55 || Name[0] != 'g' || Name[20] != '_' || Name[53] != '.') return false;
		for (int32 I = 1; I < 20; ++I) if (!FChar::IsDigit(Name[I])) return false;
		FGuid Guid;
		if (!FGuid::ParseExact(Name.Mid(21, 32), EGuidFormats::Digits, Guid)) return false;
		Stem = Name.Left(53);
		Suffix = Name.Mid(53);
		return true;
	}

	struct FLock
	{
		FString Root;
		TArray<FString> Names;
#if PLATFORM_WINDOWS
		HANDLE Handle = INVALID_HANDLE_VALUE;
		~FLock() { if (Handle != INVALID_HANDLE_VALUE) ::CloseHandle(Handle); }
#endif

		bool Erase(const FString& Stem) const
		{
			// The save ends with its database. Whatever else has its name is a leftover from then on.
			if (!FileLayer::Remove((Root / Stem) + TEXT(".db"))) return false;
			TArray<FString> Files;
			IFileManager::Get().FindFiles(Files, *((Root / Stem) + TEXT(".*")), true, false);
			for (const FString& File : Files)
				if (!FileLayer::Remove(Root / File)) return false;
			return true;
		}

		FESQLResult Open(const FString& Directory)
		{
#if PLATFORM_WINDOWS
			if (Directory.IsEmpty() || FPaths::IsRelative(Directory) || Directory.Len() != FCString::Strlen(*Directory))
				return Failure(TEXT("Expected an absolute private slot directory."), EESQLStatus::InvalidArgument);
			Root = Directory;
			if (!IFileManager::Get().MakeDirectory(*Root, true)) return Failure(TEXT("Cannot create slot folder."));
			Handle = FileLayer::OpenHandle(Root / TEXT("esql.lock"), GENERIC_READ | GENERIC_WRITE, 0, OPEN_ALWAYS);
			if (Handle == INVALID_HANDLE_VALUE)
			{
				const FESQLResult Reason = Refused(TEXT("Cannot lock the slot."));
				return Reason.Status == EESQLStatus::InUse ? Failure(TEXT("Slot is busy."), EESQLStatus::InUse) : Reason;
			}
			const FString Marker = Root / TEXT("esql.delete");
			TArray<FString> Files;
			IFileManager::Get().FindFiles(Files, *(Root / TEXT("g*")), true, false);
			TSet<FString> Pending;
			for (const FString& File : Files)
			{
				FString Stem, Ext;
				if (!SplitName(File, Stem, Ext)) continue;
				if (Ext == TEXT(".db")) Names.Add(Stem);
				else Pending.Add(Stem);
			}
			Names.Sort([](const FString& A, const FString& B){ return A > B; });
			for (const FString& Stem : Names) Pending.Remove(Stem);
			// A leftover that cannot go yet hides nothing. The next access tries again.
			for (const FString& Stem : Pending) Erase(Stem);
			if (!FileLayer::Remove(Marker + TEXT(".tmp"))) return Failure(TEXT("Deletion preparation incomplete."));
			if (FPaths::FileExists(Marker))
			{
				FString Last;
				if (!FFileHelper::LoadFileToString(Last, *Marker) || Last.Len() != 53)
					return Failure(TEXT("Unreadable deletion marker. Slot hidden."));
				for (const FString& Stem : Names)
					if (Stem > Last || !Erase(Stem)) return Failure(TEXT("Deletion pending. Slot hidden."));
				if (!FileLayer::Remove(Marker)) return Failure(TEXT("Deletion pending. Slot hidden."));
				Names.Reset();
			}
			return {};
#else
			return Failure(TEXT("Unsupported platform."), EESQLStatus::Unsupported);
#endif
		}

		FESQLResult Read(const FString& Name, FESQLGeneration& Out, const TAtomic<bool>* Cancelled = nullptr) const
		{
			const FString Stem = Root / Name;
			const FString Path = Stem + TEXT(".db");
			FString Hash;
			TArray<uint8> Bytes;
			const auto Take = [&Bytes](const uint8* Data, int32 Count) { Bytes.Append(Data, Count); };
			FESQLResult Result = Digest(Path, Hash, Cancelled);
			if (Result.IsSuccess()) Result = ReadBlocks(Stem + TEXT(".proof"), 4096, Cancelled, Take);
			if (Result.Status == EESQLStatus::NotFound) Result.Status = EESQLStatus::Damaged;
			if (!Result.IsSuccess()) return Result;
			const FUTF8ToTCHAR Decoded(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num());
			const FString Text(Decoded.Length(), Decoded.Get());
			if (!Text.Contains(TEXT("|") + Hash + TEXT("|")))
				return Failure(TEXT("Generation checksum mismatch."), EESQLStatus::Damaged);
			// Commit recorded this checksum for bytes that passed the full check, so a match needs no second one.
			// A save never has a log or a journal. One beside it comes from a foreign tool and would block every reader.
			for (const TCHAR* Suffix : {TEXT("-wal"), TEXT("-shm"), TEXT("-journal")})
				if (!FileLayer::Remove(Path + Suffix)) return Refused(TEXT("Cannot open a save."));
			FESQLGeneration Next;
			Result = Identify(Path, Next.Meta);
			if (!Result.IsSuccess()) return Result;
			FString ActorHash = TEXT("-");
			Bytes.Reset();
			Result = ReadBlocks(Stem + TEXT(".actor"), 64 * 1024 * 1024, Cancelled, Take);
			if (Result.IsSuccess())
			{
				FESQLActorSnapshot& Actor = Next.Actors.Emplace();
				Actor.Bytes = MoveTemp(Bytes);
				ActorHash = Hex(FXxHash128::HashBuffer(Actor.Bytes.GetData(), Actor.Bytes.Num()));
				Actor.WorldId = Next.Meta.WorldId;
				Actor.Revision = Next.Meta.Revision;
			}
			else if (Result.Status != EESQLStatus::NotFound) return Result;
			if (!Text.Equals(Proof(Next.Meta, Hash, ActorHash), ESearchCase::CaseSensitive))
				return Failure(TEXT("Generation identity or actor checksum mismatch."), EESQLStatus::Damaged);
			Next.Path = Path;
			Next.Number = FCString::Atoi64(*Name.Mid(1, 19));
			Out = MoveTemp(Next);
			return {};
		}

		FESQLResult Latest(FESQLGeneration& Out, const TAtomic<bool>* Cancelled = nullptr) const
		{
			Out = {};
			for (const FString& Name : Names)
			{
				const FESQLResult Result = Read(Name, Out, Cancelled);
				if (Result.Status != EESQLStatus::Damaged) return Result;
			}
			return Names.IsEmpty() ? Failure(TEXT("Empty slot."), EESQLStatus::NotFound)
				: Failure(TEXT("No healthy generation found."), EESQLStatus::Damaged);
		}

		FString Next() const
		{
			const int64 Last = Names.IsEmpty() ? 0 : FCString::Atoi64(*Names[0].Mid(1, 19));
			if (Last < 0 || Last == MAX_int64) return {};
			return Root / FString::Printf(TEXT("g%019lld_%s"), Last + 1, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		}

		FESQLResult Retire(int32 Keep, const TAtomic<bool>* Cancelled = nullptr) const
		{
			for (const FString& Name : Names)
			{
				FESQLGeneration Generation;
				auto Result = Read(Name, Generation, Cancelled);
				if (Result.Status == EESQLStatus::Damaged) continue;
				if (!Result.IsSuccess()) return Result;
				if (--Keep < 0 && !Erase(Name)) return Refused(TEXT("Cannot retire prior generation."));
			}
			return {};
		}

		FESQLResult Commit(const FString& Stem, const FString& World, int64 Revision,
			const TOptional<FESQLActorSnapshot>& Actors, FESQLGeneration& Out, const TAtomic<bool>* Cancelled = nullptr,
			const FESQLUpgradeReport* Previous = nullptr) const
		{
			const FString Name = FPaths::GetCleanFilename(Stem);
			// A failed attempt gives its space back at once. On a full disk the live world needs it for its own log.
			bool bPublished = false;
			ON_SCOPE_EXIT { if (!bPublished) Erase(Name); };
			const FString Temp = Stem + TEXT(".tmp");
			FESQLUpgradeReport Meta;
			FString Hash;
			// Take the checksum first. The same value after the rename proves that these bytes passed the check.
			FESQLResult Result = Digest(Temp, Hash, Cancelled);
			if (Result.IsSuccess()) Result = Inspect(Temp, &Meta, Cancelled);
			if (!Result.IsSuccess()) return Result;
			// A restore starts a new epoch and a game update a new version. Both continue the world of this slot.
			// Only a writer from before one of them is obsolete, even when its revision is larger.
			if (Previous && (Meta.Epoch < Previous->Epoch || Meta.Version < Previous->Version ||
				!Previous->ProfileId.Equals(Meta.ProfileId)))
				return Failure(TEXT("Reopen the slot after an upgrade or restore."), EESQLStatus::Refused);
			if (Previous && Meta.Epoch == Previous->Epoch && Meta.Revision < Previous->Revision)
				return Failure(TEXT("The slot belongs to a different or newer world."), EESQLStatus::Refused);
			if (!Meta.WorldId.Equals(World) || Meta.Revision != Revision ||
				(Actors && (!Actors->WorldId.Equals(World) || Actors->Revision != Revision)))
				return Failure(TEXT("Actor and destination revisions must match the collected world."), EESQLStatus::Refused);
			if (!Flush(Temp)) return Refused(TEXT("Failed to sync standalone copy."));
			FString ActorHash = TEXT("-");
			if (Actors)
			{
				if (Actors->Bytes.Num() > 64 * 1024 * 1024) return Failure(TEXT("Could not write actor data."));
				if (!Flush(Stem + TEXT(".actor"), &Actors->Bytes)) return Refused(TEXT("Could not write actor data."));
				ActorHash = Hex(FXxHash128::HashBuffer(Actors->Bytes.GetData(), Actors->Bytes.Num()));
			}
			if (!WriteText(Stem + TEXT(".proof"), Proof(Meta, Hash, ActorHash)))
				return Refused(TEXT("Cannot publish checksum."));
			if (Cancelled && Cancelled->Load()) return Dropped();
			if (!FileLayer::Rename(Temp, Stem + TEXT(".db"))) return Refused(TEXT("Cannot publish generation."));
			bPublished = true;
			if (ESQL_FAULT("slot.published")) return Failure(TEXT("Reconcile slot after publication."), EESQLStatus::OutcomeUnknown);
			Result = Read(Name, Out);
			return Result.IsSuccess() ? Result : Failure(TEXT("Reopen slot to confirm publication."), EESQLStatus::OutcomeUnknown);
		}
	};
}

bool ESQL::Slots::Exists(const FString& Directory)
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Directory / TEXT("g*.db")), true, false);
	FString Stem, Ext;
	return FPaths::FileExists(Directory / TEXT("esql.lock")) ||
		Files.ContainsByPredicate([&](const FString& File) { return SplitName(File, Stem, Ext) && Ext == TEXT(".db"); });
}

FESQLResult FESQLSlot::Latest(FESQLGeneration& Out) const
{
	Out = {};
	ESQL::Slots::FLock Lock;
	FESQLResult Result = Lock.Open(Directory);
	return Result.IsSuccess() ? Lock.Latest(Out) : Result;
}

FESQLResult FESQLSlot::Prepare(const FESQLWorldPlan& Plan, FESQLGeneration& Out, bool bRestore) const
{
	Out = {};
	ESQL::Slots::FLock Lock;
	FESQLResult Result = Lock.Open(Directory);
	if (!Result.IsSuccess()) return Result;
	FESQLGeneration Previous;
	Result = Lock.Latest(Previous);
	if (!Result.IsSuccess() && (Result.Status != EESQLStatus::NotFound || bRestore)) return Result;
	const FString Stem = Lock.Next();
	if (Stem.IsEmpty()) return ESQL::Slots::Failure(TEXT("No generation numbers left."));
	FESQLUpgradeReport Report;
	Result = FESQLWorld::Prepare(Plan, Previous.Path, Stem + TEXT(".tmp"), Report, bRestore);
	if (!Result.IsSuccess())
	{
		Out.Meta = MoveTemp(Report);
		return Result;
	}
	// A paired save cannot silently lose its actor data during an upgrade.
	if (Previous.Actors && (Previous.Meta.Version != Report.Version || Previous.Meta.Revision != Report.Revision))
	{
		Lock.Erase(FPaths::GetCleanFilename(Stem));
		return ESQL::Slots::Failure(TEXT("Paired upgrade requires actor reconciliation."), EESQLStatus::Refused);
	}
	Result = Lock.Commit(Stem, Report.WorldId, Report.Revision, Previous.Actors, Out);
	if (Result.IsSuccess()) Out.Meta = MoveTemp(Report);
	return Result;
}

FESQLResult FESQLSlot::Publish(const ESQL::FConnection& Connection, const FString& WorldId, int64 Revision,
	const TOptional<FESQLActorSnapshot>& Actors, FESQLGeneration& Out, const TAtomic<bool>& Cancelled,
	const FESQLLimits& Limits) const
{
	if (Retain != 0 && Retain < 2)
		return ESQL::Slots::Failure(TEXT("Keep two or more generations."), EESQLStatus::InvalidArgument);
	if (Transform.Ledger || (Actors && !Transform.Statements.IsEmpty()))
		return ESQL::Slots::Failure(TEXT("Snapshot changes require plain project writes and an SQL-only save."), EESQLStatus::InvalidArgument);
	ESQL::Slots::FLock Lock;
	FESQLResult Result = Lock.Open(Directory);
	if (!Result.IsSuccess()) return Result;
	FESQLGeneration Last;
	Result = Lock.Latest(Last, &Cancelled);
	if (Result.IsSuccess() && Last.Actors && (bSQLOnly || !Transform.Statements.IsEmpty()))
		return ESQL::Slots::Failure(TEXT("A paired slot requires actor reconciliation."), EESQLStatus::Refused);
	if (Result.IsSuccess() && !Last.Meta.WorldId.Equals(WorldId))
		return ESQL::Slots::Failure(TEXT("The slot belongs to a different or newer world."), EESQLStatus::Refused);
	// Damaged saves stay beside the new one. Refusing here would leave the healthy world without any copy.
	if (!Result.IsSuccess() && Result.Status != EESQLStatus::NotFound && Result.Status != EESQLStatus::Damaged) return Result;
	const FString Stem = Lock.Next();
	if (Stem.IsEmpty()) return ESQL::Slots::Failure(TEXT("No generation numbers left."));
	Result = Connection.WriteTo(Stem + TEXT(".tmp"), &Cancelled);
	if (Result.IsSuccess() && !Transform.Statements.IsEmpty() && !Cancelled.Load())
		Result = ESQL::Slots::TransformCopy(Stem + TEXT(".tmp"), Transform, Limits);
	if (!Result.IsSuccess())
	{
		Lock.Erase(FPaths::GetCleanFilename(Stem));
		return Result;
	}
	Result = Lock.Commit(Stem, WorldId, Revision, Actors, Out, &Cancelled, Last.Path.IsEmpty() ? nullptr : &Last.Meta);
	if (Result.IsSuccess() && Retain > 0 && Lock.Names.Num() >= Retain)
	{
		// Names contains the previous generations only. Cleanup failure cannot undo publication.
		auto Cleanup = Lock.Retire(Retain - 1, &Cancelled);
		if (!Cleanup.IsSuccess()) Result.Message = TEXT("Published. Retention incomplete. ") + Cleanup.Message;
	}
	return Result;
}

FESQLResult FESQLSlot::Prune(int32 Keep) const
{
	if (Keep < 2) return ESQL::Slots::Failure(TEXT("Keep two or more generations."), EESQLStatus::InvalidArgument);
	ESQL::Slots::FLock Lock;
	FESQLResult Result = Lock.Open(Directory);
	return Result.IsSuccess() ? Lock.Retire(Keep) : Result;
}

FESQLResult FESQLSlot::Delete() const
{
	ESQL::Slots::FLock Lock;
	FESQLResult Result = Lock.Open(Directory);
	if (!Result.IsSuccess() || Lock.Names.IsEmpty()) return Result;
	const FString Marker = Directory / TEXT("esql.delete");
	if (!ESQL::Slots::WriteText(Marker, Lock.Names[0])) return ESQL::Slots::Failure(TEXT("Deletion marker failed."));
	for (const FString& Name : Lock.Names)
		if (!Lock.Erase(Name)) return ESQL::Slots::Failure(TEXT("Slot hidden. Deletion will resume on next access."));
	if (!ESQL::FileLayer::Remove(Marker)) return ESQL::Slots::Failure(TEXT("Deletion will resume on next access."));
	return {};
}
