// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveSubsystem.h"

#include "ESaveInternal.h"
#include "ESaveableInterface.h"
#include "ESaveSettings.h"
#include "ESaveWorld.h"
#include "Engine/GameInstance.h"
#include "ExtendedSaveModule.h"
#include "GameFramework/Actor.h"
#include "GameFramework/SaveGame.h"
#include "Platform/EFPlatformProvider.h"

/**
 * The save subsystem's profile: one more save beside the slots, for what belongs to the player. It uses the same
 * files, list and cloud as the slots. What is different is that it is never picked from a menu: it is read as soon
 * as the player is known, and two versions of it are put together instead of choosing one.
 */

namespace ESaveProfilePrivate
{
	/** Puts a record of one save into another. */
	void TakeOver(const FESaveRecord& Record, const UESaveGameData& From, UESaveGameData& To)
	{
		FESaveRecord Taken = Record;
		Taken.Build = From.Builds.IsValidIndex(Record.Build) ? To.Builds.AddUnique(From.Builds[Record.Build]) : INDEX_NONE;
		To.Names.Append(From.Names);
		To.Records.Add(Taken.Id, Taken);
	}

	bool Merge(UObject& Own, UObject& Other)
	{
		return Own.GetClass()->ImplementsInterface(UESaveable::StaticClass()) && IESaveable::Execute_OnMerge(&Own, &Other);
	}

	FEFResult ReentrantSave()
	{
		return FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Blocked, TEXT("a profile save is already in progress"));
	}

	bool IsWhole(const FESaveRecord& Record)
	{
		EESaveTarget Target = EESaveTarget::Slot;
		FSoftClassPath Class;
		return UESaveGameData::ReadSaveObjectId(Record.Id, Target, Class);
	}
}

// Reading

void UESaveSubsystem::LoadProfile()
{
	const FString SlotName = UESaveSettings::Get()->ProfileSlotName;
	UESaveGameData* Loaded = nullptr;
	bProfileLocked = false;
	bProfileChanged = false;

	if (DoFilesExist(SlotName))
	{
		const TArray<FESaveCopy> Copies = ReadCopiesNow(SlotName);
		for (const FESaveCopy& Copy : Copies)
		{
			FESaveSlotInfo Info;
			if (!ESaveFile::UnpackInfoVerified(Copy.Bytes, Copy.Seal, Info) || (ESaveFile::CanRead(Info.FileFormat) && Info.SlotName != SlotName))
			{
				continue;
			}
			const bool bNewer = IsFromNewerVersion(Info);
			UESaveGameData* Data = bNewer ? nullptr : ESaveFile::UnpackVerified(Copy.Bytes, Copy.Seal);
			if (!Data && !bNewer)
			{
				continue;
			}
			// Use the copy that actually decoded. The next save must leave this file intact,
			// even if a more recent copy has a valid header and a damaged body.
			Info.SlotName = SlotName;
			const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
			if (!Listed || Listed->Revision != Info.Revision || SlotIndex->NewestCopy.FindRef(SlotName) != Copy.Copy)
			{
				if (Listed && Listed->SaveSequence > Info.SaveSequence)
				{
					SlotIndex->SyncedRevisions.Remove(SlotName);
				}
				SlotIndex->RecordSlot(Info, Copy.Copy);
				bIndexWriteNeeded = true;
			}
			FEFResult Problem = FEFResult::Success(ESavePrivate::Source);
			if (bNewer)
			{
				Problem = ESavePrivate::MakeOtherVersionResult(TEXT("it"), Info);
			}
			else if (RunMigrations(Data, Problem))
			{
				Loaded = Data;
				bProfileChanged = Info.SchemaVersion != Data->Info.SchemaVersion;
				break;
			}
			UE_LOG(LogExtendedSave, Warning, TEXT("The player's profile is not used: %s. The game goes on with an empty one and leaves the file as it is."), *Problem.ToString());
			bProfileLocked = true;
			break;
		}
		if (!Loaded && !bProfileLocked)
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("No copy of the player's profile could be read; the game goes on with an empty one."));
		}
	}

	if (!Loaded)
	{
		Loaded = NewObject<UESaveGameData>(this);
		Loaded->Info.SlotName = SlotName;
		if (!bProfileLocked)
		{
			// Whatever is saved now has nothing in common with what the cloud has, and must not simply replace it.
			SlotIndex->SyncedRevisions.Remove(SlotName);
			SlotIndex->RemoveSlot(SlotName);
		}
	}
	SetProfileData(*Loaded);
}

void UESaveSubsystem::SetProfileData(UESaveGameData& Data)
{
	const TGuardValue<bool> RestoreGuard(bRestoringProfile, true);
	ProfileData = &Data;
	{
		const TGuardValue<bool> CaptureGuard(bInsideProfileSave, true);
		FESaveRestore Restore(*this, Data);
		// A replacement can be an empty profile after a reset on another machine. Keeping
		// registered values here would put the removed records back into the next save.
		AddObjects(EESaveTarget::Profile, /*bResetAll*/ true, Restore);
		Restore.ReadValues();
		Restore.ReadMissing();
		Restore.Notify();
	}
	OnProfileLoaded.Broadcast();
}

void UESaveSubsystem::ResetProfile()
{
	if (CanSaveProfile() && !bInsideProfileSave && !bRestoringProfile)
	{
		UESaveGameData* Empty = NewObject<UESaveGameData>(this);
		Empty->Info = ProfileData->Info;
		bProfileChanged = true;
		SetProfileData(*Empty);
	}
}

// Writing

bool UESaveSubsystem::CaptureProfile()
{
	if (bProfileLocked || bInsideProfileSave)
	{
		return false;
	}
	const TGuardValue<bool> CaptureGuard(bInsideProfileSave, true);
	FESaveCapture Capture(*this, *ProfileData);
	bProfileChanged |= CaptureObjects(EESaveTarget::Profile, Capture);
	return bProfileChanged;
}

void UESaveSubsystem::SaveProfile(FOnSaved OnDone)
{
	const TSharedRef<FESaveWriteRequest> Request = MakeShared<FESaveWriteRequest>();
	Request->OnDone = MoveTemp(OnDone);
#if !UE_BUILD_SHIPPING
	Request->Observe(this, bOperationRunning, TEXT("Profile"));
#endif

	if (bDeinitialized)
	{
		Request->Complete(SaveProfileNow());
		return;
	}
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	FOperation Operation;
	Operation.Description = TEXT("Save the profile");
	Operation.ChangedSlot = UESaveSettings::Get()->ProfileSlotName;
	Operation.Run = [WeakThis, Request]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->DoSaveProfile(*Request);
		}
	};
	Operation.Finish = [WeakThis, Request]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			Request->Complete(This->SaveProfileNow());
		}
	};
	Operation.Cancel = [Request](const FEFResult& Result) { Request->Complete(Result); };
	RunOrQueue(MoveTemp(Operation));
}

void UESaveSubsystem::DoSaveProfile(const FESaveWriteRequest& Request)
{
	const FString SlotName = UESaveSettings::Get()->ProfileSlotName;
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const auto FinishLater = [WeakThis, Request](const FEFResult& Result)
	{
		// The caller of Save Profile may still be in that call.
		ESavePrivate::NextTick([WeakThis, Request, Result]()
		{
			Request.Complete(Result);
			if (UESaveSubsystem* This = WeakThis.Get())
			{
				This->FinishOperation();
			}
		});
	};
	if (bInsideProfileSave)
	{
		FinishLater(ESaveProfilePrivate::ReentrantSave());
		return;
	}
	if (!CanSaveProfile())
	{
		FinishLater(MakeProfileLockedResult());
		return;
	}
	if (!CaptureProfile())
	{
		FinishLater(FEFResult::Success(ESavePrivate::Source));
		return;
	}

	bProfileChanged = false;  // what the game changes from here on is for the next time
	WriteSlot(SlotName, *ProfileData, TakeSnapshot(*ProfileData), [WeakThis, SlotName, Request](const FESaveSlotWrite& Write)
	{
#if !UE_BUILD_SHIPPING
		EFGameplayTrace::FScope WriteScope(Request.Trace);
		if (Request.Trace.Id)
		{
			Request.Trace.Emit(TEXT("Save.Local"), Write.bWritten ? EEFTraceOutcome::Changed : EEFTraceOutcome::Rejected,
				!Write.bWritten ? TEXT("WriteFailed") : Write.bListed ? TEXT("Profile and index written") : TEXT("Profile written, index failed"), WeakThis.Get());
		}
#endif
		const FEFResult Result = Write.GetResult();
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || This->bDeinitialized)
		{
			Request.Complete(Result);
			return;
		}
		if (!Write.bWritten || This->GetListedRevision(SlotName) != Write.Revision)
		{
			// A failed write has already rolled its index entry back. Only retry the profile it captured.
			This->bProfileChanged |= !Write.bWritten && (!Write.Revision.IsValid() || This->ProfileData->Info.Revision == Write.Revision);
			This->FinishSaveProfile(Result, Request);
			return;
		}
		This->SyncAfterSave(SlotName, Write.Bytes, [WeakThis, Result, Request]()
		{
			if (UESaveSubsystem* Self = WeakThis.Get())
			{
				Self->FinishSaveProfile(Result, Request);
			}
			else
			{
				Request.Complete(Result);
			}
		});
	});
}

void UESaveSubsystem::FinishSaveProfile(const FEFResult& Result, const FESaveWriteRequest& Request)
{
	if (!bDeinitialized)
	{
		ReportProfileSaved(Result);
	}
	Request.Complete(Result);
	if (!bDeinitialized)
	{
		FinishOperation();
	}
}

void UESaveSubsystem::ReportProfileSaved(const FEFResult& Result)
{
	if (Result.IsSuccess())
	{
		UE_LOG(LogExtendedSave, Log, TEXT("Saved the profile."));
	}
	else
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("Saving the profile failed: %s"), *Result.ToString());
	}
	const TGuardValue<bool> ReportGuard(bInsideProfileSave, true);
	TellSaved(EESaveTarget::Profile, Result.IsSuccess());
}

FEFResult UESaveSubsystem::MakeProfileLockedResult() const
{
	if (!IsIndexUserCurrent())
	{
		return FEFResult::Cancelled(ESavePrivate::Source);
	}
	const FESaveSlotInfo* Held = SlotIndex->FindSlot(UESaveSettings::Get()->ProfileSlotName);
	return Held && IsFromNewerVersion(*Held)
		? ESavePrivate::MakeOtherVersionResult(TEXT("the profile"), *Held)
		: FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::MigrationFailed, TEXT("the saved profile could not be upgraded and is left as it is"));
}

FEFResult UESaveSubsystem::SaveProfileNow()
{
	if (IsTransferringState())
	{
		return ESaveProfilePrivate::ReentrantSave();
	}
	if (!CanSaveProfile())
	{
		return MakeProfileLockedResult();
	}
	if (!CaptureProfile())
	{
		return FEFResult::Success(ESavePrivate::Source);
	}
	const TGuardValue<bool> WriteGuard(bInsideProfileSave, true);
	const FEFResult Result = WriteSlotNow(UESaveSettings::Get()->ProfileSlotName, *ProfileData, TakeSnapshot(*ProfileData)).GetResult();
	bProfileChanged = !Result.IsSuccess();
	ReportProfileSaved(Result);
	return Result;
}

// Bringing it in line with the cloud

void UESaveSubsystem::CompareProfile(const TSharedRef<FESaveSlotSync>& Sync)
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FScope CompareScope(Sync->Trace);
#endif
	const FString SlotName = Sync->SlotName;
	const FGuid LocalRevision = GetListedRevision(SlotName);
	FESaveSyncState State;
	if (LocalRevision.IsValid() && DoFilesExist(SlotName))
	{
		State.Local = LocalRevision;
	}
	if (Sync->bCloudExists && !Sync->CloudSeal.bDeleted)
	{
		State.Cloud = Sync->CloudSeal.Revision;
	}
	FindCommonSave(*Sync, State);

	const EESaveSyncAction Action = ESaveSync::Decide(State);
	if (Action != EESaveSyncAction::None && bProfileLocked)
	{
		Sync->OnDone(MakeProfileLockedResult(), EESaveSyncAction::None);
		return;
	}
#if !UE_BUILD_SHIPPING
	if (Sync->Trace.Id) Sync->Trace.Emit(TEXT("Cloud.Compare"), EEFTraceOutcome::Info, ESavePrivate::ActionLabel(Action), this);
#endif

	switch (Action)
	{
	case EESaveSyncAction::Upload:
		UploadSlot(Sync);
		return;
	case EESaveSyncAction::Download:
	case EESaveSyncAction::Conflict:
		break;
	default:
		if (State.Local.IsSet() && State.Cloud.IsSet() && *State.Local == *State.Cloud && !IsInLineWithCloud(SlotName))
		{
			NoteCommonSave(SlotName, *State.Local);
			WriteIndex();
		}
		Sync->OnDone(FEFResult::Success(ESavePrivate::Source), EESaveSyncAction::None);
		return;
	}

	if (Sync->bUploadOnly || Sync->bAbandoned)
	{
		Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::CloudConflict,
			TEXT("the cloud holds a profile that was saved on another machine; sync it first")), EESaveSyncAction::None);
		return;
	}
	// A profile changes live objects before the file write, so check its destination
	// before touching the game too. This check must never run as part of FinishWrites.
	const int32 Copy = GetCopyToWrite(SlotName);
	const TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	const TWeakObjectPtr<UESaveGameData> Profile(ProfileData.Get());
	CheckWriteDestination(SlotName, Copy, [WeakThis, Owner, Profile, Sync, LocalRevision, Copy, Action, bChanged = bProfileChanged](bool bAllowed)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || !This->IsCloudOwnerCurrent(*Sync) || This->SlotIndex.Get() != Owner.Get() || Sync->bAbandoned
			|| !IsProfile(Sync->SlotName) || This->bProfileLocked || This->ProfileData.Get() != Profile.Get()
			|| This->bProfileChanged != bChanged || This->GetListedRevision(Sync->SlotName) != LocalRevision
			|| This->CompletedUploads.FindRef(Sync->SlotName) > Sync->ReadAfter || This->GetCopyToWrite(Sync->SlotName) != Copy)
		{
			Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
			return;
		}
		if (!bAllowed)
		{
			Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Blocked,
				TEXT("another local file occupies the profile destination")), EESaveSyncAction::None);
			return;
		}
		This->ApplyCloudProfile(Sync, Action);
	}, nullptr, /*bFinishOnShutdown*/ false);
}

void UESaveSubsystem::ApplyCloudProfile(const TSharedRef<FESaveSlotSync>& Sync, const EESaveSyncAction Action)
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FScope ApplyScope(Sync->Trace);
#endif
	const FString SlotName = Sync->SlotName;
	const FGuid LocalRevision = GetListedRevision(SlotName);
	const TWeakObjectPtr<UESaveGameData> Profile(ProfileData.Get());
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	const bool bCloudIsNewer = !Listed || Sync->CloudSeal.TimeUtc > Listed->SaveTimeUtc;
	const EESaveProfileConflictPolicy Policy = UESaveSettings::Get()->ProfileConflictPolicy;
	// Capture after the asynchronous check, including live edits made while it was pending.
	const bool bMerges = Policy == EESaveProfileConflictPolicy::Merge
		&& (Action == EESaveSyncAction::Conflict || (Action == EESaveSyncAction::Download && CaptureProfile()));
	const bool bChanged = bProfileChanged;
	UESaveGameData* Cloud = ESaveFile::UnpackVerified(Sync->CloudBytes, Sync->CloudSeal);
	FEFResult Problem = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt, TEXT("the cloud copy of the profile could not be read"));
	if (!Cloud || !RunMigrations(Cloud, Problem))
	{
		Sync->OnDone(Problem, EESaveSyncAction::None);
		return;
	}

	// Migrations run game code, which may replace the profile without writing a new revision.
	if (!IsCloudOwnerCurrent(*Sync) || GetListedRevision(SlotName) != LocalRevision
		|| !Profile.IsValid() || ProfileData.Get() != Profile.Get() || bProfileChanged != bChanged)
	{
		Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
		return;
	}
	if (bMerges)
	{
		Sync->CloudBytes.Empty();
		MergeProfile(*Cloud, bCloudIsNewer);
		UE_LOG(LogExtendedSave, Log, TEXT("The profile changed both here and in the cloud; the two were merged."));
		{
			const TGuardValue<bool> RestoreGuard(bRestoringProfile, true);
			OnProfileLoaded.Broadcast();
		}
		WriteAndUploadProfile(Sync, EESaveSyncAction::Merge);
		return;
	}
	if (Action == EESaveSyncAction::Conflict)
	{
		const bool bKeepLocal = Policy == EESaveProfileConflictPolicy::PreferLocal || (Policy == EESaveProfileConflictPolicy::NewestWins && !bCloudIsNewer);
		UE_LOG(LogExtendedSave, Log, TEXT("The profile changed both here and in the cloud; the one %s is kept."), bKeepLocal ? TEXT("from this machine") : TEXT("from the cloud"));
		if (bKeepLocal)
		{
			Sync->CloudBytes.Empty();
			WriteAndUploadProfile(Sync, EESaveSyncAction::Upload);
			return;
		}
	}

	// Preserve migrations and edits made while the downloaded profile is being written.
	bProfileChanged = Sync->CloudInfo.IsSet() && Sync->CloudInfo->SchemaVersion != Cloud->Info.SchemaVersion;
	SetProfileData(*Cloud);
	if (!IsCloudOwnerCurrent(*Sync) || GetListedRevision(SlotName) != LocalRevision || ProfileData.Get() != Cloud)
	{
		Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
		return;
	}
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	Sync->OnDone = [WeakThis, Downloaded = TWeakObjectPtr<UESaveGameData>(Cloud), Complete = MoveTemp(Sync->OnDone)](const FEFResult& Result, EESaveSyncAction Done)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (This && This->ProfileData.Get() == Downloaded.Get() && !Result.IsSuccess())
		{
			This->bProfileChanged = true;
		}
		Complete(Result, Done);
	};
	DownloadSlot(Sync);
}

UObject* UESaveSubsystem::MakeTemporary(const UESaveGameData& Data, const FESaveRecord& Record, const UObject* Live)
{
	FSoftClassPath ClassPath = Record.Class;
	ClassPath.FixupCoreRedirects();
	UClass* Class = Live ? Live->GetClass() : ClassPath.TryLoadClass<UObject>();
	UObject* Outer = Live ? Live->GetOuter() : this;
	if (!Class || !Outer || Class->HasAnyClassFlags(CLASS_Abstract) || Class->IsChildOf(AActor::StaticClass())
		|| !Class->ImplementsInterface(UESaveable::StaticClass()) || (Class->ClassWithin && !Outer->IsA(Class->ClassWithin)))
	{
		return nullptr;
	}
	UObject* Object = NewObject<UObject>(Outer, Class, NAME_None, RF_Transient);
	FESaveRestore Restore(*this, Data);
	Restore.Add(*Object, Record, ESaveProfilePrivate::IsWhole(Record));
	Restore.ReadValues();
	Restore.ReadMissing();
	Restore.Upgrade();
	return Object;
}

void UESaveSubsystem::MergeProfile(const UESaveGameData& Cloud, const bool bCloudIsNewer)
{
	using namespace ESaveProfilePrivate;

	CaptureProfile();  // the objects have copied everything into their variables now
	const TGuardValue<bool> MergeGuard(bInsideProfileSave, true);
	FESaveRestore Restore(*this, *ProfileData);
	TArray<TWeakObjectPtr<UObject>> Merged;
	for (const TPair<FName, FESaveRecord>& Pair : Cloud.Records)
	{
		const FESaveRecord& Theirs = Pair.Value;
		const FESaveRecord* Known = ProfileData->Records.Find(Pair.Key);
		if (Known && Known->Values == Theirs.Values && Known->Components == Theirs.Components && Known->Inner == Theirs.Inner && Known->Version == Theirs.Version)
		{
			continue;
		}

		const bool bWhole = IsWhole(Theirs);
		UObject* Live = nullptr;
		EESaveTarget Target = EESaveTarget::Profile;
		FSoftClassPath ClassPath;
		if (UESaveGameData::ReadSaveObjectId(Pair.Key, Target, ClassPath))
		{
			const TObjectPtr<USaveGame>* Object = ProfileObjects.Find(ClassPath.ResolveClass());
			Live = Object ? Object->Get() : nullptr;
		}
		else
		{
			const FLiveSaveable* Saveable = LiveSaveables.FindByPredicate([Id = Pair.Key](const FLiveSaveable& Candidate)
			{
				return Candidate.Target == EESaveTarget::Profile && Candidate.Id == Id && Candidate.Object.IsValid();
			});
			Live = Saveable ? Saveable->Object.Get() : nullptr;
		}

		if (Known)
		{
			const FESaveRecord Ours = *Known;
			UObject* Own = Live ? Live : MakeTemporary(*ProfileData, Ours, nullptr);
			UObject* Other = Own ? MakeTemporary(Cloud, Theirs, Own) : nullptr;
			if (Other && Merge(*Own, *Other))
			{
				// Without On Before Save: it would copy what the object had before over what was just merged.
				FESaveCapture Capture(*this, *ProfileData, /*bTells*/ false);
				CaptureObject(*Own, Pair.Key, bWhole, EESaveTarget::Profile, Capture);
				if (Live)
				{
					Merged.Add(Live);
				}
				continue;
			}
			if (!bCloudIsNewer)
			{
				continue;
			}
		}
		TakeOver(Theirs, Cloud, *ProfileData);
		if (Live)
		{
			ResetState(*Live, bWhole);
			Restore.Add(*Live, ProfileData->Records.FindChecked(Pair.Key), bWhole);
		}
	}
	bProfileChanged = true;
	Restore.ReadValues();
	Restore.ReadMissing();
	Restore.Notify();
	for (const TWeakObjectPtr<UObject>& Object : Merged)
	{
		ESaveEvents::AfterLoad(Object.Get(), /*bFromSave*/ true);
	}
}

void UESaveSubsystem::WriteAndUploadProfile(const TSharedRef<FESaveSlotSync>& Sync, const EESaveSyncAction Done)
{
	CaptureProfile();
	if (!IsCloudOwnerCurrent(*Sync))
	{
		Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
		return;
	}
	bProfileChanged = false;
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	WriteSlot(Sync->SlotName, *ProfileData, TakeSnapshot(*ProfileData), [WeakThis, Sync, Done](const FESaveSlotWrite& Write)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || This->bDeinitialized)
		{
			Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
			return;
		}
		if (!Write.bWritten)
		{
			This->bProfileChanged |= !Write.Revision.IsValid() || This->ProfileData->Info.Revision == Write.Revision;
			Sync->OnDone(Write.GetResult(), EESaveSyncAction::None);
			return;
		}
		if (!This->IsCloudOwnerCurrent(*Sync) || This->GetListedRevision(Sync->SlotName) != Write.Revision)
		{
			Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
			return;
		}
		// What the cloud has is in it now. If sending it fails, it is simply sent the next time.
		This->NoteCommonSave(Sync->SlotName, Sync->CloudSeal.Revision);
		Sync->LocalBytes = Write.Bytes;
		Sync->OnDone = [Done, Complete = MoveTemp(Sync->OnDone)](const FEFResult& Result, EESaveSyncAction)
		{
			Complete(Result, Done);
		};
		This->UploadSlot(Sync);
	});
}
