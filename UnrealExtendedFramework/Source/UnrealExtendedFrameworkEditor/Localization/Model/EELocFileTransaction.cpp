// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocFileTransaction.h"

#if WITH_EDITOR

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "ISourceControlState.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SourceControlHelpers.h"

namespace EELocPersistence
{
	namespace
	{
		const FString Missing = TEXT("absent");

		FString Digest(const void* Data, int32 Size)
		{
			FSHAHash Hash;
			FSHA1::HashBuffer(Data, Size, Hash.Hash);
			return Hash.ToString();
		}

		FString History(const FString& Directory)
		{
			const FString Full = FPaths::ConvertRelativePathToFull(Directory);
			return FPaths::ProjectSavedDir() / TEXT("Localization/Recovery") / Digest(*Full, Full.Len() * sizeof(TCHAR));
		}

		struct FChange
		{
			FString Path, Before, After;
			FString Backup, Copy;
		};

		bool Matches(const FString& Path, const FString& Expected, FString& OutError)
		{
			FString Actual;
			if (!Snapshot(Path, Actual, OutError)) return false;
			if (Actual == Expected) return true;
			OutError = TEXT("The file changed externally. Reload and compare before saving: ") + Path;
			return false;
		}

		bool CopyChecked(const FString& From, const FString& To, const FString& Revision, FString& OutError)
		{
			if (IFileManager::Get().Copy(*To, *From, false, false, false) != COPY_OK)
			{
				OutError = TEXT("Cannot create working copy at ") + To;
				return false;
			}
			return Matches(To, Revision, OutError);
		}

		// The working copy and backup survive a failed rename. The sibling is always on the destination volume.
		bool Replace(const FString& Path, const FString& Copy, const FString& From, const FString& To, FString& OutError)
		{
			IFileManager& Files = IFileManager::Get();
			const FString Temp = Path + TEXT(".") + FGuid::NewGuid().ToString() + TEXT(".tmp");
			ON_SCOPE_EXIT { Files.Delete(*Temp, false); };
			if (To != Missing && !CopyChecked(Copy, Temp, To, OutError)) return false;
			if (!Matches(Path, From, OutError)) return false;
			const bool bUpdated = To == Missing ? Files.Delete(*Path, true) : Files.Move(*Path, *Temp, From != Missing);
			if (!bUpdated)
			{
				OutError = TEXT("Cannot replace ") + Path;
				return false;
			}
			return Matches(Path, To, OutError);
		}

		bool Rollback(const TArray<FChange>& Changes, int32 Count, FString& OutError)
		{
			for (int32 Index = Count - 1; Index >= 0; --Index)
			{
				const FChange& Change = Changes[Index];
				FString Revision;
				if (!Snapshot(Change.Path, Revision, OutError)) return false;
				if (Revision == Change.Before) continue;
				if (Revision != Change.After)
				{
					OutError = TEXT("Recovery stopped at an unexpected revision of ") + Change.Path;
					return false;
				}
				if (!Replace(Change.Path, Change.Backup, Change.After, Change.Before, OutError)) return false;
			}
			return true;
		}

		bool PrepareDestination(const FString& Path, bool bNew, bool bSourceControl, FString& OutError)
		{
			if (!bNew && bSourceControl)
			{
				auto& Provider = ISourceControlModule::Get().GetProvider();
				if (Provider.UsesCheckout())
				{
					const auto State = Provider.GetState(Path, EStateCacheUsage::ForceUpdate);
					if (!State.IsValid() || (State->IsSourceControlled() && !State->IsCheckedOut() && !State->IsAdded() &&
						!USourceControlHelpers::CheckOutFile(Path, true)))
					{
						OutError = TEXT("Cannot check out ") + Path;
						return false;
					}
				}
			}
			if (!bNew && IFileManager::Get().IsReadOnly(*Path))
			{
				OutError = TEXT("Read-only localization file: ") + Path;
				return false;
			}
			return true;
		}
	}

	bool Snapshot(const FString& Path, FString& OutRevision, FString& OutError)
	{
		IFileManager& Files = IFileManager::Get();
		if (!Files.FileExists(*Path) && !Files.DirectoryExists(*Path))
		{
			OutRevision = Missing;
			return true;
		}
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path))
		{
			OutError = TEXT("Cannot read ") + Path;
			return false;
		}
		OutRevision = Bytes.IsEmpty() ? TEXT("empty") : Digest(Bytes.GetData(), Bytes.Num());
		return true;
	}

	FString RecoveryDirectory(const FString& TargetDirectory)
	{
		return FPaths::ConvertRelativePathToFull(History(TargetDirectory));
	}

	bool Recover(const FString& TargetDirectory, FString& OutError, bool bAllowRecovery)
	{
		const FString Base = History(TargetDirectory);
		const FString Journal = Base / TEXT("Pending.json");
		if (!IFileManager::Get().FileExists(*Journal)) return true;
		OutError = TEXT("Review the interrupted localization save at ") + Journal;
		if (!bAllowRecovery || IsRunningCommandlet()) return false; // CI never writes or repairs localization targets.
		FString Json, Id;
		TSharedPtr<FJsonObject> Root;
		const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
		FGuid Transaction;
		double Process = 0;
		if (!FFileHelper::LoadFileToString(Json, *Journal) ||
			!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root ||
			!Root->TryGetStringField(TEXT("id"), Id) || !FGuid::ParseExact(Id, EGuidFormats::Digits, Transaction) ||
			!Root->TryGetNumberField(TEXT("process"), Process) ||
			!Root->TryGetArrayField(TEXT("files"), Rows) || Rows->IsEmpty()) return false;
		if (Process != FPlatformProcess::GetCurrentProcessId() && FPlatformProcess::IsApplicationRunning(static_cast<uint32>(Process)))
		{
			OutError = TEXT("Another editor is saving this target. ") + Journal;
			return false;
		}

		TArray<FChange> Changes;
		bool bComplete = true;
		for (const auto& Row : *Rows)
		{
			if (!Row || Row->Type != EJson::Object) return false;
			const auto Object = Row->AsObject();
			FChange Change;
			if (!Object->TryGetStringField(TEXT("path"), Change.Path) ||
				!Object->TryGetStringField(TEXT("before"), Change.Before) ||
				!Object->TryGetStringField(TEXT("after"), Change.After) ||
				!FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Change.Path), TargetDirectory)) return false;
			const FString Prefix = Base / Id / FString::FromInt(Changes.Num());
			Change.Backup = Prefix + TEXT(".before");
			Change.Copy = Prefix + TEXT(".after");
			FString Current, Detail;
			if (!Snapshot(Change.Path, Current, Detail) || (Current != Change.Before && Current != Change.After)) return false;
			bComplete &= Current == Change.After;
			Changes.Add(MoveTemp(Change));
		}

		FString Detail;
		if (!bComplete && !Rollback(Changes, Changes.Num(), Detail))
		{
			OutError += TEXT("\n") + Detail;
			return false;
		}
		if (!IFileManager::Get().Delete(*Journal, true)) return false;
		OutError.Reset();
		return true;
	}

	static bool CommitImpl(const FString& TargetDirectory, const TMap<FString, FString>& StagedFiles,
		const TMap<FString, FString>& Expected, int32 FailAtFile, FString& OutError)
	{
		IFileManager& Files = IFileManager::Get();
		const FString Base = History(TargetDirectory);
		const FString Journal = Base / TEXT("Pending.json");
		if (Files.FileExists(*Journal))
		{
			OutError = TEXT("Reopen the target to recover its previous save. Journal: ") + Journal;
			return false;
		}
		for (const auto& File : Expected)
			if (!Matches(File.Key, File.Value, OutError)) return false;

		const bool bSourceControl = FPaths::IsUnderDirectory(TargetDirectory, FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()))
			&& ISourceControlModule::Get().IsEnabled();
		if (bSourceControl && !ISourceControlModule::Get().GetProvider().IsAvailable())
		{
			OutError = TEXT("The source control provider is unavailable.");
			return false;
		}

		const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString Work = Base / Id;
		TArray<FString> Paths;
		StagedFiles.GetKeys(Paths);
		Paths.Sort([](const FString& A, const FString& B)
		{
			// Commit the review last. An approval must never get ahead of its archive.
			const bool bAReview = A.EndsWith(TEXT(".review.json"));
			const bool bBReview = B.EndsWith(TEXT(".review.json"));
			return bAReview == bBReview ? A < B : bBReview;
		});
		TArray<FChange> Changes;
		for (const FString& Path : Paths)
		{
			const FString* Before = Expected.Find(Path);
			if (!Before || !FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Path), TargetDirectory))
			{
				OutError = TEXT("Unexpected localization destination: ") + Path;
				return false;
			}
			FString After;
			if (!Snapshot(StagedFiles.FindChecked(Path), After, OutError)) return false;
			if (After == Missing)
			{
				OutError = TEXT("Staged file is missing for ") + Path;
				return false;
			}
			if (*Before == After) continue;
			if (!PrepareDestination(Path, *Before == Missing, bSourceControl, OutError)) return false;
			const FString Prefix = Work / FString::FromInt(Changes.Num());
			Changes.Add(FChange{Path, *Before, After, Prefix + TEXT(".before"), Prefix + TEXT(".after")});
		}
		if (Changes.IsEmpty()) return true;
		if (!Files.MakeDirectory(*Work, true))
		{
			OutError = TEXT("Cannot create recovery directory at ") + Work;
			return false;
		}
		TArray<TSharedPtr<FJsonValue>> Rows;
		for (const FChange& Change : Changes)
		{
			if (Change.Before != Missing && !CopyChecked(Change.Path, Change.Backup, Change.Before, OutError)) return false;
			if (!CopyChecked(StagedFiles.FindChecked(Change.Path), Change.Copy, Change.After, OutError)) return false;
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("path"), Change.Path);
			Row->SetStringField(TEXT("before"), Change.Before);
			Row->SetStringField(TEXT("after"), Change.After);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		auto Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("id"), Id);
		Root->SetNumberField(TEXT("process"), FPlatformProcess::GetCurrentProcessId());
		Root->SetArrayField(TEXT("files"), Rows);
		FString Json;
		if (!FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Json)) ||
			!FFileHelper::SaveStringToFile(Json, *(Work / TEXT("Files.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ||
			!FFileHelper::SaveStringToFile(Json, *Journal, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
				&Files, FILEWRITE_NoReplaceExisting))
		{
			OutError = TEXT("Cannot reserve the localization save journal: ") + Journal;
			return false;
		}

		int32 Count = 0;
		auto Abort = [&]()
		{
			FString Detail;
			if (!Rollback(Changes, Count, Detail) || !Files.Delete(*Journal, true))
				OutError += TEXT("\nRecovery needed: ") + Journal + TEXT("\n") + Detail;
			return false;
		};
		for (const auto& File : Expected)
			if (!Matches(File.Key, File.Value, OutError)) return Abort();
		for (const FChange& Change : Changes)
		{
			if (Count == FailAtFile)
			{
				OutError = TEXT("Simulated replacement failure.");
				return Abort();
			}
			++Count;
			if (!Replace(Change.Path, Change.Copy, Change.Before, Change.After, OutError)) return Abort();
		}
		for (const auto& File : Expected)
		{
			if (!StagedFiles.Contains(File.Key) && !Matches(File.Key, File.Value, OutError)) return Abort();
		}
		for (const FChange& Change : Changes)
		{
			if (!Matches(Change.Path, Change.After, OutError)) return Abort();
			if (bSourceControl && Change.Before == Missing && !USourceControlHelpers::MarkFileForAdd(Change.Path, true))
			{
				OutError = TEXT("Cannot mark the new localization file for add: ") + Change.Path;
				return Abort();
			}
		}
		if (!Files.Delete(*Journal, true))
		{
			OutError = TEXT("Cannot finalize save journal: ") + Journal;
			return Abort();
		}
		return true;
	}

	bool Commit(const FString& TargetDirectory, const TMap<FString, FString>& StagedFiles,
		const TMap<FString, FString>& ExpectedRevisions, FString& OutError)
	{
		return CommitImpl(TargetDirectory, StagedFiles, ExpectedRevisions, INDEX_NONE, OutError);
	}

#if WITH_DEV_AUTOMATION_TESTS
	bool CommitWithFailure(const FString& TargetDirectory, const TMap<FString, FString>& StagedFiles,
		const TMap<FString, FString>& ExpectedRevisions, int32 FailAtFile, FString& OutError)
	{
		return CommitImpl(TargetDirectory, StagedFiles, ExpectedRevisions, FailAtFile, OutError);
	}
#endif
}

#endif // WITH_EDITOR
