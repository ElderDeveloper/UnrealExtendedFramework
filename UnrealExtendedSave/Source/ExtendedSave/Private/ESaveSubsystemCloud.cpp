// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveSubsystem.h"

#include "CoreGlobals.h"
#include "ESaveInternal.h"
#include "ESaveSettings.h"
#include "Engine/GameInstance.h"
#include "ExtendedSaveModule.h"
#include "Misc/Base64.h"
#include "Misc/CoreMisc.h"
#include "Platform/EFPlatformProvider.h"
#include "Platform/EFPlatformSubsystem.h"
#include "UObject/UObjectHash.h"

/**
 * The save subsystem's cloud part: keeping slots on Steam Cloud as well as on this machine, and the
 * upload and sync calls for other stores.
 *
 * It only knows the foundation's platform layer. Steam is the provider named Steam, which the Steam
 * plugin registers; without that plugin there is none, and slots stay on this machine.
 */

namespace ESaveCloudPrivate
{
	/** How often the plugin looks for Steam and for slots that still have to go there. */
	constexpr float CheckIntervalSeconds = 5.f;

	/** Pause after a sync that failed. */
	constexpr double RetrySeconds = 60.0;

	/** A save waits this long for Steam at most. Steam writes to a local folder, so it normally takes milliseconds. */
	constexpr float MaxSteamWaitSeconds = 3.f;

	/** The mark of a deleted slot stays in the cloud this long, for the player's other machines to see. */
	constexpr double DeletedMarkDays = 60.0;

	const TCHAR* const FileExtension = TEXT(".sav");

	// Foreground syncs run in the operation queue and may need to recover a stale write
	// marker. Explicit or background uploads and timed-out Steam calls can overlap a save.
	bool OverlapsWrite(const FESaveSlotSync& Sync, const UESaveIndex& Index)
	{
		return Index.PendingLocalWrites.Contains(Sync.SlotName)
			|| ((Sync.bUploadOnly || Sync.bAbandoned) && Index.BeingWritten.Contains(Sync.SlotName));
	}

	bool IsUploadInfo(const FString& SlotName, const FESaveSlotInfo& Info)
	{
		return Info.Revision.IsValid()
			&& Info.SlotName.Equals(SlotName, ESearchCase::IgnoreCase) && !UESaveSubsystem::IsFromNewerVersion(Info);
	}

#if !UE_BUILD_SHIPPING
	// Intercept the storage result before any caller translates it into local-save success.
	// Capture only the value snapshot and callback, never the sync that owns the callback.
	void ObserveSlot(FESaveSlotSync& Sync, const UObject* Owner, const TCHAR* Reason, bool bQueued = false)
	{
		Sync.Trace = EFGameplayTrace::Capture(Owner);
		if (!Sync.Trace.Id) return;
		Sync.Trace.Emit(TEXT("Cloud.Request"), EEFTraceOutcome::Info, Reason, Owner);
		if (bQueued) Sync.Trace.Emit(TEXT("Cloud.Queued"), EEFTraceOutcome::Info, TEXT("Waiting for another operation"), Owner);
		Sync.OnDone = [Trace = Sync.Trace, Complete = MoveTemp(Sync.OnDone)](const FEFResult& Result, EESaveSyncAction Done)
		{
			EFGameplayTrace::FScope Scope(Trace);
			const EEFTraceOutcome Outcome = !Result.IsSuccess() ? EEFTraceOutcome::Rejected
				: Done == EESaveSyncAction::None ? EEFTraceOutcome::Skipped : EEFTraceOutcome::Changed;
			Trace.Emit(TEXT("Cloud.Result"), Outcome,
				FString::Printf(TEXT("%s %s"), ESavePrivate::ActionLabel(Done), ESavePrivate::OutcomeLabel(Result)));
			Complete(Result, Done);
		};
	}
#endif
}

FName ESaveSync::SteamProviderName(TEXT("Steam"));

EESaveSyncAction ESaveSync::Decide(const FESaveSyncState& State)
{
	const bool bCloudUnchanged = State.Cloud.IsSet() && State.Synced.IsValid() && *State.Cloud == State.Synced;
	const bool bLocalUnchanged = State.Local.IsSet() && State.Synced.IsValid() && *State.Local == State.Synced;

	if (!State.Local.IsSet())
	{
		if (!State.Cloud.IsSet() || State.bDeletedInCloud)
		{
			return EESaveSyncAction::None;
		}
		// Deleted here. If another machine saved the slot since, that progress is worth more than the delete.
		return State.bDeletedHere && bCloudUnchanged ? EESaveSyncAction::DeleteCloud : EESaveSyncAction::Download;
	}

	if (!State.Cloud.IsSet())
	{
		return EESaveSyncAction::Upload;
	}
	if (State.bDeletedInCloud)
	{
		// Deleted on another machine. Progress made here since the two last matched is kept.
		return bLocalUnchanged || *State.Local == *State.Cloud ? EESaveSyncAction::DeleteLocal : EESaveSyncAction::Upload;
	}
	if (*State.Local == *State.Cloud)
	{
		return EESaveSyncAction::None;
	}
	if (bCloudUnchanged)
	{
		return EESaveSyncAction::Upload;
	}
	return bLocalUnchanged ? EESaveSyncAction::Download : EESaveSyncAction::Conflict;
}

// Setup

void UESaveSubsystem::InitializeCloud(FSubsystemCollectionBase& Collection)
{
	if (const UESaveIndex* Shared = ReadIndex(InstancePrefix))
	{
		if (Shared->SteamChoice != 0)
		{
			SteamChoice = Shared->SteamChoice == 1;
		}
	}

	FString SteamUserId;
	if (IsSteamSaveEnabled())
	{
		// A provider registers itself as it is initialized. Have Steam's do that now, so that this Steam
		// user's slots are listed before the game asks for them.
		TArray<UClass*> ProviderClasses;
		GetDerivedClasses(UEFPlatformProviderSubsystem::StaticClass(), ProviderClasses);
		for (UClass* ProviderClass : ProviderClasses)
		{
			if (!ProviderClass->HasAnyClassFlags(CLASS_Abstract)
				&& ProviderClass->GetDefaultObject<UEFPlatformProviderSubsystem>()->GetProviderName() == ESaveSync::SteamProviderName)
			{
				Collection.InitializeDependency(ProviderClass);
			}
		}

		if (const UEFPlatformProviderSubsystem* Steam = FindSteamProvider())
		{
			SteamUserId = Steam->GetLocalUser().UserId;
		}
		else
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("Save to Steam is on, but the Unreal Extended Steam plugin is not enabled: saves stay on this machine."));
		}
	}

	SelectUser(SteamUserId);
	if (IsSteamSaveEnabled())
	{
		EnsureCloudTicker();
		if (GetCloudProvider())
		{
			SyncWithSteam();
		}
	}
	else if (SlotIndex->UploadsDue.Num() > 0)
	{
		EnsureCloudTicker();
	}
}

void UESaveSubsystem::DeinitializeCloud()
{
	++CloudRequestGeneration;
	if (CloudTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(CloudTickerHandle);
		CloudTickerHandle.Reset();
	}
}

void UESaveSubsystem::EnsureCloudTicker()
{
	if (!CloudTickerHandle.IsValid())
	{
		CloudTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UESaveSubsystem::TickCloud), ESaveCloudPrivate::CheckIntervalSeconds);
	}
}

FString UESaveSubsystem::MakeUserPrefix(const FString& SteamUserId) const
{
	FString Safe;
	for (const TCHAR Character : SteamUserId)
	{
		if (FChar::IsAlnum(Character) || Character == TEXT('-'))
		{
			Safe.AppendChar(Character);
		}
	}
	// Slot names never hold "__", so no slot can be mistaken for another user's file.
	return Safe.IsEmpty() ? InstancePrefix : FString::Printf(TEXT("%sSteam%s__"), *InstancePrefix, *Safe);
}

UEFPlatformProviderSubsystem* UESaveSubsystem::FindSteamProvider() const
{
	const UEFPlatformSubsystem* Platform = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFPlatformSubsystem>() : nullptr;
	return Platform ? Platform->FindProvider(ESaveSync::SteamProviderName) : nullptr;
}

UEFPlatformProviderSubsystem* UESaveSubsystem::GetCloudProvider() const
{
	if (IsSteamSaveEnabled())
	{
		UEFPlatformProviderSubsystem* Steam = FindSteamProvider();
		return Steam && Steam->IsFeatureAvailable(EEFPlatformFeature::CloudStorage) ? Steam : nullptr;
	}
	const UEFPlatformSubsystem* Platform = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFPlatformSubsystem>() : nullptr;
	return Platform ? Platform->GetProvider(EEFPlatformFeature::CloudStorage) : nullptr;
}

UEFPlatformProviderSubsystem* UESaveSubsystem::GetComparedProvider() const
{
	UEFPlatformProviderSubsystem* Cloud = GetCloudProvider();
	return Cloud && SlotIndex && IsIndexUserCurrent()
		&& GetCloudOwner(*Cloud).Equals(SlotIndex->SyncedWith, ESearchCase::CaseSensitive) ? Cloud : nullptr;
}

void UESaveSubsystem::BindCloudRequest(FESaveCloudRequest& Request) const
{
	UEFPlatformProviderSubsystem* Provider = GetCloudProvider();
	Request.Provider = Provider;
	Request.UserIndex = UESaveSettings::Get()->UserIndex;
	Request.CloudOwner = Provider ? GetCloudOwner(*Provider) : FString();
	Request.bSteam = IsSteamSaveEnabled();
	Request.Generation = CloudRequestGeneration;
}

bool UESaveSubsystem::IsCloudRequestCurrent(const FESaveCloudRequest& Request) const
{
	const UEFPlatformProviderSubsystem* Provider = Request.Provider.Get();
	return !bDeinitialized && Provider && IsIndexUserCurrent() && Request.UserIndex == UESaveSettings::Get()->UserIndex
		&& Request.Generation == CloudRequestGeneration && Request.bSteam == IsSteamSaveEnabled()
		&& Provider == GetCloudProvider() && Request.CloudOwner.Equals(GetCloudOwner(*Provider), ESearchCase::CaseSensitive);
}

bool UESaveSubsystem::IsCloudOwnerCurrent(const FESaveCloudRequest& Request) const
{
	return SlotIndex && IsCloudRequestCurrent(Request)
		&& Request.CloudOwner.Equals(SlotIndex->SyncedWith, ESearchCase::CaseSensitive);
}

FString UESaveSubsystem::GetCloudFileName(const FString& SlotName) const
{
	return UESaveSettings::Get()->CloudFilePrefix + InstancePrefix + SlotName + ESaveCloudPrivate::FileExtension;
}

FString UESaveSubsystem::GetSlotOfCloudFile(const FString& FileName) const
{
	// Steam turns file names to lower case, and all of these ignore case.
	const FString Prefix = UESaveSettings::Get()->CloudFilePrefix + InstancePrefix;
	FString SlotName = FileName;
	if (!SlotName.RemoveFromEnd(ESaveCloudPrivate::FileExtension) || (!Prefix.IsEmpty() && !SlotName.RemoveFromStart(Prefix)))
	{
		return FString();
	}
	return IsOwnSlotName(SlotName) ? SlotName : FString();
}

namespace ESaveCloudPrivate
{
	// Keep the original provider:user value for the default namespace. The encoded form never
	// contains a colon, and the separator cannot occur in any of the three Base64 fields.
	FString ScopedOwner(const FString& Provider, const FString& User)
	{
		const FString& Prefix = UESaveSettings::Get()->CloudFilePrefix;
		if (Prefix.IsEmpty())
		{
			return Provider.IsEmpty() ? FString() : Provider + TEXT(":") + User;
		}
		return TEXT("p1|") + FBase64::Encode(Prefix) + TEXT("|") + FBase64::Encode(Provider) + TEXT("|") + FBase64::Encode(User);
	}

	FString UnboundOwner()
	{
		return ScopedOwner(FString(), FString());
	}

	// A new offline save still belongs to the previous account, in the currently configured prefix.
	FString OfflineOwner(const FString& Previous)
	{
		FString Provider;
		FString User;
		if (Previous.IsEmpty() || Previous.Split(TEXT(":"), &Provider, &User))
		{
			return ScopedOwner(Provider, User);
		}
		TArray<FString> Fields;
		Previous.ParseIntoArray(Fields, TEXT("|"), false);
		if (Fields.Num() == 4 && Fields[0] == TEXT("p1")
			&& (Fields[2].IsEmpty() || FBase64::Decode(Fields[2], Provider))
			&& (Fields[3].IsEmpty() || FBase64::Decode(Fields[3], User)))
		{
			return ScopedOwner(Provider, User);
		}
		return Previous;  // an unknown owner must never become a wildcard
	}
}

FString UESaveSubsystem::GetCloudOwner(const UEFPlatformProviderSubsystem& Provider)
{
	return ESaveCloudPrivate::ScopedOwner(Provider.GetProviderName().ToString(), Provider.GetLocalUser().UserId);
}

void UESaveSubsystem::BindDeleteNamespace()
{
	SetCloudComparisonOwner(ESaveCloudPrivate::OfflineOwner(SlotIndex->SyncedWith));
}

void UESaveSubsystem::CheckSyncedWith(const UEFPlatformProviderSubsystem& Provider)
{
	SetCloudComparisonOwner(GetCloudOwner(Provider));
}

void UESaveSubsystem::SetCloudComparisonOwner(const FString& Owner)
{
	if (!SlotIndex->SyncedWith.Equals(Owner, ESearchCase::CaseSensitive))
	{
		// Legacy records do not identify a custom prefix. Compare the files afresh before
		// making any destructive decision. A pre-login delete knows its prefix but no account.
		if (!SlotIndex->SyncedWith.Equals(ESaveCloudPrivate::UnboundOwner(), ESearchCase::CaseSensitive))
		{
			SlotIndex->SyncedRevisions.Reset();
			SlotIndex->DeletesDue.Reset();
		}
		SlotIndex->SyncedWith = Owner;
		bIndexWriteNeeded = true;
		SteamSlots.Reset();
		CloudSaves.Reset();
		CloudConflicts.Reset();
		bSteamSynced = false;
	}
}

// Steam

bool UESaveSubsystem::IsSteamSaveEnabled() const
{
	const UESaveSettings* Settings = UESaveSettings::Get();
	if (IsRunningDedicatedServer() || (GIsEditor && !Settings->bSaveToSteamInEditor))
	{
		return false;
	}
	return SteamChoice.Get(Settings->bSaveToSteam);
}

void UESaveSubsystem::SetSteamSaveEnabled(bool bEnabled)
{
	if (SteamChoice.IsSet() && *SteamChoice == bEnabled)
	{
		return;
	}
	++CloudRequestGeneration;
	SteamChoice = bEnabled;
	UpdateSharedIndex([bEnabled](UESaveIndex& Shared) { Shared.SteamChoice = bEnabled ? 1 : 2; });

	bSteamSynced = false;
	CloudSaves.Reset();
	NextCloudAttemptSeconds = 0.0;
	CloudConflicts.Reset();
	if (IsSteamSaveEnabled())
	{
		EnsureCloudTicker();
		SyncWithSteam();
	}
}

EESaveSteamState UESaveSubsystem::GetSteamState() const
{
	if (!SlotIndex || !IsSteamSaveEnabled())
	{
		return EESaveSteamState::Off;
	}
	if (CloudConflicts.Num() > 0 && GetComparedProvider())
	{
		return EESaveSteamState::Conflict;
	}
	if (!GetCloudProvider())
	{
		return EESaveSteamState::NotAvailable;
	}
	if (bSteamSyncing)
	{
		return EESaveSteamState::Syncing;
	}
	return bSteamSynced && GetComparedProvider() && !HasSlotsToSync() ? EESaveSteamState::UpToDate : EESaveSteamState::Waiting;
}

FGuid UESaveSubsystem::GetListedRevision(const FString& SlotName) const
{
	const FESaveSlotInfo* Info = SlotIndex->FindSlot(SlotName);
	return Info ? Info->Revision : FGuid();
}

bool UESaveSubsystem::IsInLineWithCloud(const FString& SlotName) const
{
	const FGuid Revision = GetListedRevision(SlotName);
	return Revision.IsValid() && SlotIndex->SyncedRevisions.FindRef(SlotName) == Revision;
}

bool UESaveSubsystem::CanSendToSteamNow(const FString& SlotName) const
{
	if (bDeinitialized)
	{
		return false;
	}
	const FGuid* Seen = CloudSaves.Find(SlotName);
	if (const FESaveSlotInfo* Local = SlotIndex->FindSlot(SlotName))
	{
		if (IsFromNewerVersion(*Local) || (IsProfile(SlotName) && bProfileLocked))
		{
			return false;
		}
	}
	if (!Seen)
	{
		return bSteamSynced && !SteamSlots.Contains(SlotName);
	}
	return !Seen->IsValid() || *Seen == SlotIndex->SyncedRevisions.FindRef(SlotName);
}

bool UESaveSubsystem::HasSlotsToSync() const
{
	// A slot without a revision cannot be read, and there is nothing to send.
	return SlotIndex->DeletesDue.Num() > 0
		|| SlotIndex->Slots.ContainsByPredicate([this](const FESaveSlotInfo& Info)
		{
			return Info.Revision.IsValid() && !CloudConflicts.Contains(Info.SlotName) && !IsInLineWithCloud(Info.SlotName);
		});
}

bool UESaveSubsystem::TickCloud(float DeltaTime)
{
	if (!IsIndexUserCurrent())
	{
		bSteamSynced = false;
		CloudSaves.Reset();
		return true;
	}
	if (!IsSteamSaveEnabled())
	{
		RetryUploads();
		return true;
	}
	if (!GetCloudProvider())
	{
		bSteamSynced = false;  // compare everything again once Steam is there
		CloudSaves.Reset();
		return true;
	}
	if (bSteamSynced && !GetComparedProvider())
	{
		// Steam may switch accounts between two ticks without becoming unavailable.
		bSteamSynced = false;
		CloudSaves.Reset();
		NextCloudAttemptSeconds = 0.0;
	}
	if (!bOperationRunning && FPlatformTime::Seconds() >= NextCloudAttemptSeconds && (!bSteamSynced || HasSlotsToSync()))
	{
		SyncWithSteam();
	}
	return true;
}

void UESaveSubsystem::SyncWithSteam(FOnSteamSynced OnDone)
{
	const TSharedRef<FESaveSteamSync> Sync = MakeShared<FESaveSteamSync>();
	BindCloudRequest(*Sync);
	Sync->OnDone = MoveTemp(OnDone);
#if !UE_BUILD_SHIPPING
	Sync->Trace = EFGameplayTrace::Capture(this);
	if (Sync->Trace.Id)
	{
		Sync->Trace.Emit(TEXT("Cloud.SteamRequest"), EEFTraceOutcome::Info, TEXT("All slots"), this);
		Sync->OnDone = [Trace = Sync->Trace, Complete = MoveTemp(Sync->OnDone)](const FEFResult& Result, int32 Downloaded, int32 Uploaded)
		{
			EFGameplayTrace::FScope Scope(Trace);
			Trace.Emit(TEXT("Cloud.SteamResult"), Result.IsSuccess() ? EEFTraceOutcome::Accepted : EEFTraceOutcome::Rejected,
				FString::Printf(TEXT("%s downloaded=%d uploaded=%d"), ESavePrivate::OutcomeLabel(Result), Downloaded, Uploaded));
			if (Complete) Complete(Result, Downloaded, Uploaded);
		};
	}
#endif
	if (!IsSteamSaveEnabled())
	{
		ESavePrivate::NextTick([Sync]()
		{
			if (Sync->OnDone)
			{
				Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, EFResultCodes::NotAvailable, TEXT("Steam saves are turned off")), 0, 0);
			}
		});
		return;
	}

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	FOperation Operation;
	Operation.Description = TEXT("Steam sync");
	Operation.Run = [WeakThis, Sync]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->DoSteamSync(Sync);
		}
	};
	Operation.Cancel = [Sync](const FEFResult& Result)
	{
		if (Sync->OnDone)
		{
			Sync->OnDone(Result, 0, 0);
		}
	};
	RunOrQueue(MoveTemp(Operation));
}

void UESaveSubsystem::DoSteamSync(const TSharedRef<FESaveSteamSync>& Sync)
{
	UEFPlatformProviderSubsystem* Steam = IsSteamSaveEnabled() ? GetCloudProvider() : nullptr;
	if (!Steam)
	{
		Sync->Failure = FEFResult::NotAvailable(ESavePrivate::Source, TEXT("Steam Cloud"));
		FinishSteamSync(Sync);
		return;
	}

	if (!IsCloudRequestCurrent(*Sync))
	{
		Sync->Failure = FEFResult::Cancelled(ESavePrivate::Source);
		FinishSteamSync(Sync);
		return;
	}
	bSteamSyncing = true;
	const FString SteamUserId = Steam->GetLocalUser().UserId;
	if (SteamUserId.IsEmpty())
	{
		Sync->Failure = FEFResult::NotAvailable(ESavePrivate::Source, TEXT("a signed-in Steam user"));
		FinishSteamSync(Sync);
		return;
	}
	if (MakeUserPrefix(SteamUserId) != UserPrefix)
	{
		// Steam became available after the game had started.
		if (UserPrefix != InstancePrefix && (bGameInProgress || !ActiveSlotName.IsEmpty()))
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("Another Steam user signed in while the previous one's save was being played. Steam saves go on after a restart."));
			Sync->Failure = FEFResult::NotAvailable(ESavePrivate::Source, TEXT("the Steam user whose save is being played"));
			FinishSteamSync(Sync);
			return;
		}
		CloudConflicts.Reset();
		bSteamSynced = false;
		SelectUser(SteamUserId);
		if (MakeUserPrefix(SteamUserId) != UserPrefix)
		{
			Sync->Failure = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::WriteFailed, TEXT("the previous user's saves are still being written"));
			FinishSteamSync(Sync);
			return;
		}
		NotifySlotsChanged(FString());
		if (!IsCloudRequestCurrent(*Sync))
		{
			Sync->Failure = FEFResult::Cancelled(ESavePrivate::Source);
			FinishSteamSync(Sync);
			return;
		}
	}
	CheckSyncedWith(*Steam);

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	Steam->ListCloudFiles([WeakThis, Sync](const FEFResult& Result, const TArray<FEFCloudFileInfo>& Files)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			if (Sync->OnDone)
			{
				Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), 0, 0);
			}
			return;
		}
		if (!This->IsCloudOwnerCurrent(*Sync))
		{
			Sync->Failure = FEFResult::Cancelled(ESavePrivate::Source);
			This->FinishSteamSync(Sync);
			return;
		}
		if (!Result.IsSuccess())
		{
			Sync->Failure = Result;
			This->FinishSteamSync(Sync);
			return;
		}

		for (const FESaveSlotInfo& Info : This->SlotIndex->Slots)
		{
			Sync->SlotNames.AddUnique(Info.SlotName);
		}
		for (const TPair<FString, FESaveDeletedSlot>& Deleted : This->SlotIndex->DeletesDue)
		{
			Sync->SlotNames.AddUnique(Deleted.Key);
		}
		This->SteamSlots.Reset();
		for (const FEFCloudFileInfo& File : Files)
		{
			const FString SlotName = This->GetSlotOfCloudFile(File.Name);
			if (!SlotName.IsEmpty())
			{
				Sync->SlotNames.AddUnique(SlotName);
				This->SteamSlots.Add(SlotName);
			}
		}
		This->SyncNextSlot(Sync);
	});
}

void UESaveSubsystem::SyncNextSlot(const TSharedRef<FESaveSteamSync>& Sync)
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FScope SteamScope(Sync->Trace);
#endif
	if (!IsCloudOwnerCurrent(*Sync))
	{
		Sync->Failure = FEFResult::Cancelled(ESavePrivate::Source);
		FinishSteamSync(Sync);
		return;
	}
	if (!Sync->SlotNames.IsValidIndex(Sync->Next))
	{
		bSteamSynced = !Sync->Failure.IsSet();
		FinishSteamSync(Sync);
		return;
	}

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TSharedRef<FESaveSlotSync> SlotSync = MakeShared<FESaveSlotSync>();
	// A child slot belongs to this pass even if settings change before the read starts.
	static_cast<FESaveCloudRequest&>(*SlotSync) = *Sync;
	SlotSync->SlotName = Sync->SlotNames[Sync->Next++];
	SlotSync->OnDone = [WeakThis, Sync](const FEFResult& Result, EESaveSyncAction Done)
	{
		if (Result.IsSuccess())
		{
			Sync->Downloaded += Done == EESaveSyncAction::Download || Done == EESaveSyncAction::Merge ? 1 : 0;
			Sync->Uploaded += Done == EESaveSyncAction::Upload || Done == EESaveSyncAction::Merge ? 1 : 0;
		}
		else if (!Sync->Failure.IsSet() && !Result.HasCode(ESaveResultCodes::CloudConflict))
		{
			Sync->Failure = Result;  // the other slots are still synced
		}

		// On the next tick: Steam often answers at once, and many slots would nest these calls deeply.
		ESavePrivate::NextTick([WeakThis, Sync]()
		{
			if (UESaveSubsystem* This = WeakThis.Get())
			{
				This->SyncNextSlot(Sync);
			}
			else if (Sync->OnDone)
			{
				Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), Sync->Downloaded, Sync->Uploaded);
			}
		});
	};
#if !UE_BUILD_SHIPPING
	ESaveCloudPrivate::ObserveSlot(*SlotSync, this, TEXT("Steam pass"));
#endif
	StartSlotSync(SlotSync);
}

void UESaveSubsystem::FinishSteamSync(const TSharedRef<FESaveSteamSync>& Sync)
{
	bSteamSyncing = false;
	const FEFResult Result = Sync->Failure.Get(FEFResult::Success(ESavePrivate::Source));
	if (Result.IsSuccess())
	{
		bCloudProblemReported = false;
		NextCloudAttemptSeconds = FPlatformTime::Seconds() + ESaveCloudPrivate::RetrySeconds;  // for slots that have to wait
		UE_LOG(LogExtendedSave, Log, TEXT("Steam sync: %d slot(s) downloaded, %d uploaded."), Sync->Downloaded, Sync->Uploaded);
	}
	else
	{
		bSteamSynced = false;
		if (!Result.IsCancelled())
		{
			ReportCloudProblem(FString::Printf(TEXT("Steam sync: %s"), *Result.ToString()));
		}
	}
	if (Sync->OnDone)
	{
		Sync->OnDone(Result, Sync->Downloaded, Sync->Uploaded);
	}
	FinishOperation();
}

void UESaveSubsystem::ReportCloudProblem(const FString& Problem)
{
	NextCloudAttemptSeconds = FPlatformTime::Seconds() + ESaveCloudPrivate::RetrySeconds;
	if (bCloudProblemReported)
	{
		UE_LOG(LogExtendedSave, Verbose, TEXT("%s"), *Problem);
		return;
	}
	bCloudProblemReported = true;
	FString Sentence = Problem;
	Sentence.RemoveFromEnd(TEXT("."));  // what a provider says may end with one
	UE_LOG(LogExtendedSave, Warning, TEXT("%s. The slots are safe on this machine, and it is tried again every %.0f seconds."), *Sentence, ESaveCloudPrivate::RetrySeconds);
}

// One slot

void UESaveSubsystem::QueueSlotSync(const FString& SlotName, TOptional<bool> KeepLocal)
{
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TSharedRef<FESaveSlotSync> Sync = MakeShared<FESaveSlotSync>();
	Sync->SlotName = SlotName;
	BindCloudRequest(*Sync);
	Sync->KeepLocal = KeepLocal;
	Sync->bRequested = KeepLocal.IsSet();
	if (KeepLocal.IsSet())
	{
		const FCloudConflict& Offered = CloudConflicts.FindChecked(SlotName);
		Sync->OfferedLocal = Offered.Local.Revision;
		Sync->OfferedCloud = Offered.Cloud.Revision;
	}
	Sync->OnDone = [WeakThis](const FEFResult&, EESaveSyncAction)
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->FinishOperation();
		}
	};

	FOperation Operation;
#if !UE_BUILD_SHIPPING
	ESaveCloudPrivate::ObserveSlot(*Sync, this, KeepLocal.IsSet() ? TEXT("Resolve conflict") : TEXT("Reconcile"), bOperationRunning);
	if (Sync->Trace.Id)
	{
		Operation.Cancel = [Trace = Sync->Trace](const FEFResult& Result)
		{
			Trace.Emit(TEXT("Cloud.Result"), EEFTraceOutcome::Rejected, ESavePrivate::OutcomeLabel(Result));
		};
	}
#endif
	Operation.Description = FString::Printf(TEXT("Cloud sync %s"), *SlotName);
	Operation.Run = [WeakThis, Sync]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->StartSlotSync(Sync);
		}
	};
	RunOrQueue(MoveTemp(Operation));
}

void UESaveSubsystem::StartSlotSync(const TSharedRef<FESaveSlotSync>& Sync)
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FScope StartScope(Sync->Trace);
	if (Sync->Trace.Id) Sync->Trace.Emit(TEXT("Cloud.Start"), EEFTraceOutcome::Info, TEXT("Checking provider"), this);
#endif
	UEFPlatformProviderSubsystem* Cloud = GetCloudProvider();
	if (!Cloud)
	{
		Sync->OnDone(FEFResult::NotAvailable(ESavePrivate::Source, TEXT("a provider for cloud storage")), EESaveSyncAction::None);
		return;
	}
	// A slot belongs to the local account that opened its index. A changed Steam login must
	// go through SelectUser in a full sync before an individual slot can touch the new cloud.
	if (!Sync->Generation)
	{
		BindCloudRequest(*Sync);
	}
	const bool bSteamAccount = Sync->bSteam || (UserPrefix != InstancePrefix && Cloud->GetProviderName() == ESaveSync::SteamProviderName);
	const FString SteamUserId = bSteamAccount ? Cloud->GetLocalUser().UserId : FString();
	if ((bSteamAccount && (SteamUserId.IsEmpty() || MakeUserPrefix(SteamUserId) != UserPrefix))
		|| !IsCloudRequestCurrent(*Sync) || ESaveCloudPrivate::OverlapsWrite(*Sync, *SlotIndex))
	{
		Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
		return;
	}
	CheckSyncedWith(*Cloud);
	Sync->bCloudExists = false;
	Sync->bLearned = false;
	Sync->LocalThumbnail.Empty();
	Sync->CloudBytes.Empty();
	Sync->CloudSeal = FESaveSeal();
	Sync->CloudInfo.Reset();
	Sync->ReadAfter = CompletedUploads.FindRef(Sync->SlotName);

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	Cloud->ReadCloudFile(GetCloudFileName(Sync->SlotName), [WeakThis, Sync](const FEFResult& Result, const TArray<uint8>& Bytes)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || !This->IsCloudOwnerCurrent(*Sync))
		{
			Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
			return;
		}

		if (This->CompletedUploads.FindRef(Sync->SlotName) > Sync->ReadAfter)
		{
			This->StartSlotSync(Sync);
			return;
		}
		if (Result.IsSuccess())
		{
			// Until validated, even a previously synced file is unsafe for a shutdown write.
			This->CloudSaves.Remove(Sync->SlotName);
			if (Sync->bSteam)
			{
				This->SteamSlots.Add(Sync->SlotName);
			}
		}
		// A save may have reserved a revision while the provider was reading. Its old
		// disk copy must never displace that revision or be sent in its place.
		if (ESaveCloudPrivate::OverlapsWrite(*Sync, *This->SlotIndex))
		{
			Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
			return;
		}
		if (Result.IsSuccess())
		{
			if (ESaveFile::Check(Bytes, Sync->CloudSeal) && Sync->CloudSeal.Format >= ESaveFormat::OldestSlot)
			{
				if (Sync->CloudSeal.bDeleted && Sync->CloudSeal.Format > ESaveFormat::Slot)
				{
					FESaveSlotInfo Future;
					Future.FileFormat = Sync->CloudSeal.Format;
					This->CloudConflicts.Remove(Sync->SlotName);
					Sync->OnDone(ESavePrivate::MakeOtherVersionResult(TEXT("the cloud deletion marker"), Future), EESaveSyncAction::None);
					return;
				}
				if (!Sync->CloudSeal.bDeleted)
				{
					FESaveSlotInfo Info;
					const bool bReadable = ESaveFile::UnpackInfoVerified(Bytes, Sync->CloudSeal, Info);
					if (bReadable && IsFromNewerVersion(Info))
					{
						This->CloudConflicts.Remove(Sync->SlotName);
						Sync->OnDone(ESavePrivate::MakeOtherVersionResult(FString::Printf(TEXT("the cloud copy of %s"), *Sync->SlotName), Info), EESaveSyncAction::None);
						return;
					}
					// Steam lowercases file names. A different slot or a profile in its place is never a match.
					if (!bReadable || !Info.SlotName.Equals(Sync->SlotName, ESearchCase::IgnoreCase))
					{
						This->CloudConflicts.Remove(Sync->SlotName);
						Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt,
							FString::Printf(TEXT("the cloud file for %s does not contain that slot"), *Sync->SlotName)), EESaveSyncAction::None);
						return;
					}
					Sync->CloudInfo = MoveTemp(Info);
				}
				Sync->bCloudExists = true;
				if (!Sync->CloudSeal.bDeleted && !Sync->bUploadOnly && !Sync->bAbandoned)
				{
					Sync->CloudBytes = Bytes;
				}
			}
			else if (!This->DoFilesExist(Sync->SlotName))
			{
				// Unless the game asked for this slot, that is no reason to call the sync of the others failed.
				UE_LOG(LogExtendedSave, Verbose, TEXT("The cloud file of %s is not a save that can be read; it is left alone."), *Sync->SlotName);
				if (This->SlotIndex->DeletesDue.Remove(Sync->SlotName) > 0)
				{
					This->WriteIndex();  // nothing can come back from there
				}
				Sync->OnDone(Sync->bRequested
					? FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt, FString::Printf(TEXT("the cloud copy of %s could not be read"), *Sync->SlotName))
					: FEFResult::Success(ESavePrivate::Source), EESaveSyncAction::None);
				return;
			}
			else if (!ESaveFile::IsOurs(Bytes))
			{
				This->CloudConflicts.Remove(Sync->SlotName);
				Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, EFResultCodes::Failed,
					FString::Printf(TEXT("the cloud already has a file %s that is not a save of this plugin; set a Cloud File Prefix in the Extended Save settings"), *This->GetCloudFileName(Sync->SlotName))),
					EESaveSyncAction::None);
				return;
			}
			else
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("The cloud copy of %s could not be read; the one on this machine replaces it."), *Sync->SlotName);
			}
		}
		else if (!Result.HasCode(EFPlatformResultCodes::NotFound))
		{
			Sync->OnDone(Result, EESaveSyncAction::None);
			return;
		}

		This->WithKnownSlot(Sync->SlotName, [WeakThis, Sync]()
		{
			UESaveSubsystem* Self = WeakThis.Get();
			if (!Self || !Self->IsCloudOwnerCurrent(*Sync) || ESaveCloudPrivate::OverlapsWrite(*Sync, *Self->SlotIndex))
			{
				Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
			}
			else if (Self->CompletedUploads.FindRef(Sync->SlotName) > Sync->ReadAfter)
			{
				Self->StartSlotSync(Sync);  // the cloud was given another save after it was asked for this one
			}
			else if (IsProfile(Sync->SlotName))
			{
				Self->CompareProfile(Sync);
			}
			else
			{
				Self->CompareSlot(Sync);
			}
		});
	});
}

void UESaveSubsystem::FindCommonSave(const FESaveSlotSync& Sync, FESaveSyncState& State)
{
	const FString SlotName = Sync.SlotName;
	CloudSaves.Add(SlotName, Sync.bCloudExists && !Sync.CloudSeal.bDeleted ? Sync.CloudSeal.Revision : FGuid());

	// The list does not always know it: the game ended before it heard an answer, or the list was lost. But when one of the
	// two came after the other, that one says so.
	const FGuid Listed = SlotIndex->SyncedRevisions.FindRef(SlotName);
	if (State.Cloud.IsSet() && *State.Cloud != Listed && (!State.Local.IsSet() || *State.Local != Listed))
	{
		if (SlotIndex->GetRevisions(SlotName).Contains(*State.Cloud))
		{
			NoteCommonSave(SlotName, *State.Cloud);
		}
		else if (State.Local.IsSet() && Sync.CloudInfo.IsSet() && Sync.CloudInfo->EarlierRevisions.Contains(*State.Local))
		{
			NoteCommonSave(SlotName, *State.Local);
		}
	}
	State.Synced = SlotIndex->SyncedRevisions.FindRef(SlotName);
}

void UESaveSubsystem::NoteCommonSave(const FString& SlotName, const FGuid& Revision)
{
	SlotIndex->SyncedRevisions.Add(SlotName, Revision);
	if (DoFilesExist(SlotName))
	{
		SlotIndex->DeletesDue.Remove(SlotName);
	}
	bIndexWriteNeeded = true;
}

void UESaveSubsystem::CompareSlot(const TSharedRef<FESaveSlotSync>& Sync)
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FScope CompareScope(Sync->Trace);
#endif
	const FString SlotName = Sync->SlotName;
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	const FESaveSlotInfo Local = Listed ? *Listed : FESaveSlotInfo();

	FESaveSyncState State;
	if (Local.Revision.IsValid() && DoFilesExist(SlotName))  // without one, no copy here can be read
	{
		State.Local = Local.Revision;
	}
	if (Sync->bCloudExists)
	{
		State.Cloud = Sync->CloudSeal.Revision;
		State.bDeletedInCloud = Sync->CloudSeal.bDeleted;
	}
	State.bDeletedHere = SlotIndex->DeletesDue.Contains(SlotName);
	FindCommonSave(*Sync, State);
	if (State.bDeletedInCloud && Local.EarlierRevisions.Contains(Sync->CloudSeal.Revision))
	{
		// The deletion names an ancestor. Progress after that save survives a stale marker.
		State.Synced = Sync->CloudSeal.Revision;
	}

	EESaveSyncAction Action = ESaveSync::Decide(State);
#if !UE_BUILD_SHIPPING
	if (Sync->Trace.Id) Sync->Trace.Emit(TEXT("Cloud.Compare"), EEFTraceOutcome::Info, ESavePrivate::ActionLabel(Action), this);
#endif
	FEFResult Result = FEFResult::Success(ESavePrivate::Source);
	if (Action != EESaveSyncAction::None && State.Local.IsSet() && IsFromNewerVersion(Local))
	{
		CloudConflicts.Remove(SlotName);
		Sync->OnDone(ESavePrivate::MakeOtherVersionResult(FString::Printf(TEXT("the save in %s"), *SlotName), Local), EESaveSyncAction::None);
		return;
	}
	// A slot write can succeed while both index writes fail. Before accepting a cloud
	// replacement or offering a choice, compare against the latest actual copy on disk.
	const bool bMayReplace = Action == EESaveSyncAction::Download || Action == EESaveSyncAction::DeleteLocal
		|| Action == EESaveSyncAction::Conflict;
	if (bMayReplace && State.Local.IsSet() && !Sync->bLearned && !Sync->bUploadOnly && !Sync->bAbandoned)
	{
		const TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
		ReadCopies(SlotName, [WeakThis, Sync, Revision = Local.Revision, Sequence = Local.SaveSequence](TArray<FESaveCopy>& Copies, bool)
		{
			UESaveSubsystem* This = WeakThis.Get();
			if (!This || !This->IsCloudOwnerCurrent(*Sync) || ESaveCloudPrivate::OverlapsWrite(*Sync, *This->SlotIndex)
				|| This->GetListedRevision(Sync->SlotName) != Revision || This->CompletedUploads.FindRef(Sync->SlotName) > Sync->ReadAfter)
			{
				Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
				return;
			}
			if (Copies.IsEmpty() || Copies[0].Seal.Sequence < Sequence)
			{
				Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt,
					FString::Printf(TEXT("the latest local copy of %s could not be verified"), *Sync->SlotName)), EESaveSyncAction::None);
				return;
			}
			if (Copies[0].Seal.Revision != Revision || Copies[0].Copy != This->SlotIndex->NewestCopy.FindRef(Sync->SlotName))
			{
				if (!This->LearnSlot(Sync->SlotName, Copies) || This->GetListedRevision(Sync->SlotName) != Copies[0].Seal.Revision)
				{
					Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt,
						TEXT("The local save is invalid.")), EESaveSyncAction::None);
					return;
				}
				This->WriteIndex();
			}
			FESaveSlotInfo OnDisk;
			if (ESaveFile::UnpackInfoVerified(Copies[0].Bytes, Copies[0].Seal, OnDisk))
			{
				Sync->LocalThumbnail = MoveTemp(OnDisk.Thumbnail);
			}
			Sync->bLearned = true;
			Copies.Reset();  // release both local files before decoding the download
			This->CompareSlot(Sync);
		}, /*bReportDamage*/ false);
		return;
	}
	if (Sync->KeepLocal.IsSet() && (Sync->OfferedLocal != Local.Revision || Sync->OfferedCloud != Sync->CloudSeal.Revision
		|| State.bDeletedInCloud || !State.Local.IsSet()))
	{
		// An answer belongs only to the pair shown in the menu. Ask again if they still conflict.
		CloudConflicts.Remove(SlotName);
		Sync->KeepLocal.Reset();
		Sync->bRequested = false;
	}
	if (Action == EESaveSyncAction::Conflict)
	{
		Action = ResolveConflict(*Sync, Local, Result);
		if (Action == EESaveSyncAction::Upload)
		{
			// That is decided. If sending it fails it is simply sent the next time, and nobody is asked again.
			NoteCommonSave(SlotName, *State.Cloud);
		}
	}
	else
	{
		CloudConflicts.Remove(SlotName);
	}

	if (Action == EESaveSyncAction::Download || Action == EESaveSyncAction::DeleteLocal)
	{
		if (Sync->bUploadOnly || Sync->bAbandoned)
		{
			Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::CloudConflict,
				FString::Printf(TEXT("the cloud holds a save of %s made on another machine; sync the slot first"), *SlotName)), EESaveSyncAction::None);
			return;
		}
		if (!Sync->bRequested && ActiveSlotName == SlotName)
		{
			// Never swap the save under a running game. Its next save makes this a conflict; without one,
			// the slot is synced when the game starts again.
			UE_LOG(LogExtendedSave, Log, TEXT("%s changed in the cloud while it is being played; it is left alone for now."), *SlotName);
			Sync->OnDone(Result, EESaveSyncAction::None);
			return;
		}
	}

	switch (Action)
	{
	case EESaveSyncAction::Upload:
		UploadSlot(Sync);
		return;
	case EESaveSyncAction::Download:
		DownloadSlot(Sync);
		return;
	case EESaveSyncAction::DeleteCloud:
		MarkDeletedInCloud(Sync, State.Synced);
		return;
	case EESaveSyncAction::DeleteLocal:
		if (!RemoveSlot(SlotName))
		{
			Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::WriteFailed,
				FString::Printf(TEXT("%s was deleted in the cloud but could not be deleted locally"), *SlotName)), EESaveSyncAction::None);
			return;
		}
		SlotIndex->SyncedRevisions.Remove(SlotName);
		WriteIndex();
		UE_LOG(LogExtendedSave, Log, TEXT("%s was deleted on another machine and is deleted here too."), *SlotName);
		NotifySlotsChanged(SlotName);
		break;
	default:
		if (State.Local.IsSet() && State.Cloud.IsSet() && *State.Local == *State.Cloud && !State.bDeletedInCloud && !IsInLineWithCloud(SlotName))
		{
			NoteCommonSave(SlotName, *State.Local);
			WriteIndex();
		}
		if (!State.Local.IsSet() && SlotIndex->DeletesDue.Remove(SlotName) > 0)
		{
			SlotIndex->SyncedRevisions.Remove(SlotName);
			WriteIndex();  // the cloud does not have it either
		}
		if (State.bDeletedInCloud && (FDateTime::UtcNow() - Sync->CloudSeal.TimeUtc).GetTotalDays() > ESaveCloudPrivate::DeletedMarkDays)
		{
			if (UEFPlatformProviderSubsystem* Cloud = GetComparedProvider())
			{
				Cloud->DeleteCloudFile(GetCloudFileName(SlotName), [](const FEFResult&) {});
			}
		}
		break;
	}
	Sync->OnDone(Result, Action);
}

EESaveSyncAction UESaveSubsystem::ResolveConflict(FESaveSlotSync& Sync, const FESaveSlotInfo& Local, FEFResult& OutProblem)
{
	bool bKeepLocal = false;
	if (Sync.KeepLocal.IsSet())
	{
		bKeepLocal = *Sync.KeepLocal;
	}
	else
	{
		switch (UESaveSettings::Get()->CloudConflictPolicy)
		{
		case EESaveCloudConflictPolicy::PreferLocal:
			bKeepLocal = true;
			break;
		case EESaveCloudConflictPolicy::PreferCloud:
			break;
		case EESaveCloudConflictPolicy::AskPlayer:
		{
			OutProblem = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::CloudConflict,
				FString::Printf(TEXT("%s changed here and in the cloud and waits for ResolveCloudConflict"), *Sync.SlotName));
			const FCloudConflict* Previous = CloudConflicts.Find(Sync.SlotName);
			if (!Previous || Previous->Local.Revision != Local.Revision || Previous->Cloud.Revision != Sync.CloudSeal.Revision)
			{
				FESaveSlotInfo Offered = Sync.CloudInfo.Get(FESaveSlotInfo());
				Offered.SlotName = Sync.SlotName;
				Offered.Revision = Sync.CloudSeal.Revision;
				// The list leaves the image out. It is in memory while this save is the active one, and in the slot's file.
				FESaveSlotInfo Mine = Local;
				if (const TArray<uint8>* Thumbnail = FindThumbnail(Sync.SlotName))
				{
					Mine.Thumbnail = *Thumbnail;
				}
				else if (Local.bHasThumbnail)
				{
					if (Sync.LocalThumbnail.IsEmpty())
					{
						// An upload compares without reading the slot first. Conflicts are rare, so the game waits for the file here.
						FESaveSlotInfo OnDisk;
						const bool bFound = ReadCopiesNow(Sync.SlotName).ContainsByPredicate([&Local, &OnDisk](const FESaveCopy& Copy)
						{
							return Copy.Seal.Revision == Local.Revision && ESaveFile::UnpackInfoVerified(Copy.Bytes, Copy.Seal, OnDisk);
						});
						Sync.LocalThumbnail = bFound ? MoveTemp(OnDisk.Thumbnail) : TArray<uint8>();
					}
					Mine.Thumbnail = MoveTemp(Sync.LocalThumbnail);
				}
				CloudConflicts.Add(Sync.SlotName, FCloudConflict{ Mine, Offered });
				OnCloudConflict.Broadcast(Sync.SlotName, Mine, Offered);
			}
			return EESaveSyncAction::None;
		}
		case EESaveCloudConflictPolicy::NewestWins:
		default:
			bKeepLocal = Local.SaveTimeUtc >= Sync.CloudSeal.TimeUtc;
			break;
		}
	}

	CloudConflicts.Remove(Sync.SlotName);
	UE_LOG(LogExtendedSave, Log, TEXT("%s changed both here and in the cloud; the save %s is kept."), *Sync.SlotName, bKeepLocal ? TEXT("from this machine") : TEXT("from the cloud"));
	return bKeepLocal ? EESaveSyncAction::Upload : EESaveSyncAction::Download;
}

void UESaveSubsystem::UploadSlot(const TSharedRef<FESaveSlotSync>& Sync)
{
	FESaveSlotInfo Info;
	if (Sync->LocalBytes.IsValid() && ESaveFile::UnpackInfo(*Sync->LocalBytes, Info) && Info.Revision == GetListedRevision(Sync->SlotName))
	{
		UploadBytes(Sync, *Sync->LocalBytes, Info);
		return;
	}
	Sync->LocalBytes.Reset();

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	ReadCopies(Sync->SlotName, [WeakThis, Sync, Expected = GetListedRevision(Sync->SlotName)](TArray<FESaveCopy>& Copies, bool)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || !This->IsCloudOwnerCurrent(*Sync) || ESaveCloudPrivate::OverlapsWrite(*Sync, *This->SlotIndex)
			|| Expected != This->GetListedRevision(Sync->SlotName) || This->CompletedUploads.FindRef(Sync->SlotName) > Sync->ReadAfter)
		{
			Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::Upload);
			return;
		}
		if (Copies.Num() == 0)
		{
			// Whatever the list says, this machine does not have that save any more.
			if (FESaveSlotInfo* Listed = This->SlotIndex->FindSlot(Sync->SlotName))
			{
				Listed->Revision.Invalidate();
			}
			Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt, FString::Printf(TEXT("no copy of %s could be read"), *Sync->SlotName)), EESaveSyncAction::None);
			return;
		}
		// The seal and header alone do not prove a disk copy can be loaded. A damaged body
		// must never replace a working cloud save, even if its revision still matches the list.
		FESaveSlotInfo DecodedInfo;
		const bool bDecoded = ESaveFile::ValidateBodyVerified(Copies[0].Bytes, Copies[0].Seal, &DecodedInfo);
		if (ESaveFile::CanRead(Copies[0].Seal.Format) && !bDecoded)
		{
			Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt,
				FString::Printf(TEXT("the local copy of %s could not be decoded"), *Sync->SlotName)), EESaveSyncAction::None);
			return;
		}
		if (Copies[0].Seal.Revision != This->GetListedRevision(Sync->SlotName) && !IsProfile(Sync->SlotName) && !Sync->bLearned)
		{
			const FESaveSlotInfo* Listed = This->SlotIndex->FindSlot(Sync->SlotName);
			if (Listed && Copies[0].Seal.Sequence < Listed->SaveSequence && Sync->bCloudExists)
			{
				// A missing primary can leave only its backup. It must never replace a newer remote copy.
				Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt,
					FString::Printf(TEXT("only an older backup of %s could be read"), *Sync->SlotName)), EESaveSyncAction::None);
				return;
			}
			// Someone has put another file there. The list knows it now, so the two are compared once more.
			UE_LOG(LogExtendedSave, Log, TEXT("%s has another save than the list of slots says; its files count."), *Sync->SlotName);
			Sync->bLearned = true;
			if (bDecoded && DecodedInfo.SlotName == Sync->SlotName)
			{
				This->SlotIndex->RecordSlot(DecodedInfo, Copies[0].Copy);
				Sync->LocalBytes = MakeShared<TArray<uint8>>(MoveTemp(Copies[0].Bytes));
			}
			else if (bDecoded || !This->LearnSlot(Sync->SlotName, Copies))
			{
				Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt, TEXT("The local save is invalid.")), EESaveSyncAction::None);
				return;
			}
			This->WriteIndex();
			This->CompareSlot(Sync);
			return;
		}
		if (!bDecoded)
		{
			Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt, TEXT("The local save is invalid.")), EESaveSyncAction::None);
			return;
		}
		This->UploadBytes(Sync, Copies[0].Bytes, DecodedInfo);
	});
}

void UESaveSubsystem::UploadBytes(const TSharedRef<FESaveSlotSync>& Sync, const TArray<uint8>& Bytes, const FESaveSlotInfo& Info)
{
	if (!ESaveCloudPrivate::IsUploadInfo(Sync->SlotName, Info))
	{
		Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt, TEXT("The local save is invalid.")), EESaveSyncAction::None);
		return;
	}
	if (Info.Revision != GetListedRevision(Sync->SlotName) || CompletedUploads.FindRef(Sync->SlotName) > Sync->ReadAfter)
	{
		Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
		return;
	}
	Sync->CloudBytes.Empty();
	WriteCloudRevision(Sync, Bytes, Info.Revision, EESaveSyncAction::Upload);
}

void UESaveSubsystem::WriteCloudRevision(const TSharedRef<FESaveSlotSync>& Sync, const TArray<uint8>& Bytes,
	const FGuid Revision, const EESaveSyncAction Action)
{
	UEFPlatformProviderSubsystem* Cloud = GetComparedProvider();
	if (!Cloud || !IsCloudOwnerCurrent(*Sync))
	{
		Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
		return;
	}
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	Cloud->WriteCloudFile(GetCloudFileName(Sync->SlotName), Bytes, [WeakThis, Sync, Revision, Action, Number = ++LastUpload](const FEFResult& Result)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || !This->IsCloudOwnerCurrent(*Sync))
		{
			Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
			return;
		}
		// A later write can overtake an older callback, even for the same account.
		if (Result.IsSuccess() && This->CompletedUploads.FindRef(Sync->SlotName) < Number)
		{
			This->CompletedUploads.Add(Sync->SlotName, Number);
			if (Action == EESaveSyncAction::DeleteCloud)
			{
				This->NoteDeletedInCloud(Sync->SlotName);
			}
			else
			{
				This->NoteUploaded(Sync->SlotName, Revision);
			}
			This->WriteIndex();
		}
		Sync->OnDone(Result, Action);
	});
}

void UESaveSubsystem::NoteUploaded(const FString& SlotName, const FGuid& Revision)
{
	UE_LOG(LogExtendedSave, Log, TEXT("Uploaded %s."), *SlotName);
	bCloudProblemReported = false;
	CloudSaves.Add(SlotName, Revision);
	NoteCommonSave(SlotName, Revision);
	if (IsInLineWithCloud(SlotName))
	{
		SlotIndex->UploadsDue.Remove(SlotName);
	}
}

void UESaveSubsystem::DownloadSlot(const TSharedRef<FESaveSlotSync>& Sync)
{
	// Profiles have already been unpacked and migrated by ApplyCloudProfile.
	if (!Sync->CloudInfo.IsSet() || (!IsProfile(Sync->SlotName) && !ESaveFile::ValidateBodyVerified(Sync->CloudBytes, Sync->CloudSeal)))
	{
		Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt, FString::Printf(TEXT("the cloud copy of %s could not be read"), *Sync->SlotName)), EESaveSyncAction::Download);
		return;
	}

	FESaveSlotInfo& Pending = *Sync->CloudInfo;
	const int32 Copy = GetCopyToWrite(Pending.SlotName);
	// The buffer has been private and unchanged since StartSlotSync verified it.
	// Only the sequence in the seal changes when this becomes the newest local copy.
	FESaveSeal Seal = Sync->CloudSeal;
	Seal.Sequence = ++SlotIndex->LastSaveSequence;
	Pending.SaveSequence = Seal.Sequence;
	const TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>(MoveTemp(Sync->CloudBytes));
	if (!ESaveFile::ResealVerified(*Bytes, Sync->CloudSeal, Seal))
	{
		Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt,
			TEXT("the downloaded save could not be resealed")), EESaveSyncAction::None);
		return;
	}

	const FGuid Replaced = GetListedRevision(Pending.SlotName);
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TWeakObjectPtr<UESaveIndex> Owner(SlotIndex.Get());
	const TFunction<void(bool)> HandleWritten = [WeakThis, Owner, Sync, Copy, Replaced](bool bWritten)
	{
		const FESaveSlotInfo& Info = *Sync->CloudInfo;
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || !Owner.IsValid() || This->SlotIndex.Get() != Owner.Get() || !This->IsCloudOwnerCurrent(*Sync))
		{
			// A provider or prefix change can cancel the pending read without changing the
			// local index. Clear our marker only when nothing landed and no save overtook us.
			if (!bWritten && This && Owner.IsValid() && This->SlotIndex.Get() == Owner.Get()
				&& This->GetListedRevision(Info.SlotName) == Replaced)
			{
				This->SlotIndex->BeingWritten.Remove(Info.SlotName);
				This->bIndexWriteNeeded = true;
			}
			Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
			return;
		}
		if (This->GetListedRevision(Info.SlotName) != Replaced)
		{
			// Save Now did not wait for this, and what it wrote is in that file. The next sync finds both saves.
			Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::CloudConflict,
				FString::Printf(TEXT("%s was saved while the save from the cloud was being written"), *Info.SlotName)), EESaveSyncAction::Download);
			return;
		}

		This->SlotIndex->BeingWritten.Remove(Info.SlotName);
		This->bIndexWriteNeeded = true;
		if (!bWritten)
		{
			Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::WriteFailed,
				FString::Printf(TEXT("the cloud copy of %s could not be written"), *Info.SlotName)), EESaveSyncAction::Download);
			return;
		}
		This->SlotIndex->RecordSlot(Info, Copy);
		This->NoteCommonSave(Info.SlotName, Info.Revision);
		This->SlotIndex->UploadsDue.Remove(Info.SlotName);
		This->WriteIndex([WeakThis, Owner, Sync, Revision = Info.Revision, SlotName = Info.SlotName](bool)
		{
#if !UE_BUILD_SHIPPING
			EFGameplayTrace::FScope DownloadScope(Sync->Trace);
#endif
			UESaveSubsystem* Self = WeakThis.Get();
			if (!Self || Self->SlotIndex.Get() != Owner.Get() || !Self->IsCloudOwnerCurrent(*Sync) || Self->GetListedRevision(SlotName) != Revision)
			{
				Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
				return;
			}
			UE_LOG(LogExtendedSave, Log, TEXT("Downloaded %s from the cloud."), *SlotName);
			Self->NotifySlotsChanged(SlotName);
			Sync->OnDone(FEFResult::Success(ESavePrivate::Source), EESaveSyncAction::Download);
		});
	};
	SlotIndex->BeingWritten.Add(Pending.SlotName);
	SlotWritesDue.Add([WeakThis, Owner, Sync, Replaced, Bytes, HandleWritten, Copy, SlotName = Pending.SlotName]()
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || This->SlotIndex.Get() != Owner.Get() || !This->IsCloudOwnerCurrent(*Sync) || This->GetListedRevision(Sync->SlotName) != Replaced)
		{
			HandleWritten(false);
			return;
		}
		// Check the actual destination once, after the index queue. Save Now can still
		// overtake this read, so check the owner, revision and rotation again on completion.
		This->CheckWriteDestination(SlotName, Copy, [WeakThis, Owner, Sync, Replaced, Bytes, HandleWritten, Copy, SlotName](bool bAllowed)
		{
			UESaveSubsystem* Save = WeakThis.Get();
			if (!Save || Save->SlotIndex.Get() != Owner.Get() || !Save->IsCloudOwnerCurrent(*Sync)
				|| Save->GetListedRevision(SlotName) != Replaced)
			{
				HandleWritten(false);
				return;
			}
			if (Sync->bAbandoned || Save->CompletedUploads.FindRef(SlotName) > Sync->ReadAfter
				|| Save->GetCopyToWrite(SlotName) != Copy || !bAllowed)
			{
				Save->SlotIndex->BeingWritten.Remove(SlotName);
				Save->bIndexWriteNeeded = true;
				Sync->OnDone(bAllowed ? FEFResult::Cancelled(ESavePrivate::Source)
					: FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Blocked,
						FString::Printf(TEXT("the local destination of %s changed during download"), *SlotName)), EESaveSyncAction::None);
				return;
			}
			ESaveFile::Write(Save->GetFileName(SlotName, Copy), Bytes, HandleWritten);
		});
	});
	WriteIndex();
}

void UESaveSubsystem::MarkDeletedInCloud(const TSharedRef<FESaveSlotSync>& Sync, const FGuid& Revision)
{
	// Other machines must see the deletion instead of uploading their older copy.
	WriteCloudRevision(Sync, ESaveFile::MakeDeletedMark(Revision), Revision, EESaveSyncAction::DeleteCloud);
}

void UESaveSubsystem::NoteDeletedInCloud(const FString& SlotName)
{
	UE_LOG(LogExtendedSave, Log, TEXT("Deleted %s in the cloud."), *SlotName);
	CloudSaves.Add(SlotName, FGuid());
	SlotIndex->DeletesDue.Remove(SlotName);
	SlotIndex->SyncedRevisions.Remove(SlotName);
	bIndexWriteNeeded = true;
}

// After a save

void UESaveSubsystem::SyncAfterSave(const FString& SlotName, const TSharedRef<TArray<uint8>>& Bytes, TFunction<void()> Then)
{
	if (!IsIndexUserCurrent())
	{
		Then();
		return;
	}
	const bool bSteam = IsSteamSaveEnabled();
	const UEFPlatformProviderSubsystem* Cloud = bSteam || UESaveSettings::Get()->bUploadToCloud ? GetCloudProvider() : nullptr;
	if (!Cloud || (bSteam && MakeUserPrefix(Cloud->GetLocalUser().UserId) != UserPrefix))
	{
#if !UE_BUILD_SHIPPING
		const auto Trace = EFGameplayTrace::Capture(this);
		if (Trace.Id) Trace.Emit(TEXT("Cloud.Deferred"), EEFTraceOutcome::Skipped,
			bSteam || UESaveSettings::Get()->bUploadToCloud ? TEXT("Provider or account unavailable") : TEXT("Cloud disabled"), this);
#endif
		Then();  // TickCloud catches up once Steam, and the user whose slots these are, is there
		return;
	}

	if (!bSteam)
	{
		// Another store can take seconds to answer. The save is safe here; the game goes on.
		UploadInBackground(SlotName, Bytes);
		Then();
		return;
	}

	// Steam writes to a local folder and uploads once the game has quit. Waiting for that write means a
	// game that quits as soon as it was told the slot is saved has it in the cloud as well.
	const TSharedRef<FESaveSlotSync> Sync = MakeShared<FESaveSlotSync>();
	Sync->SlotName = SlotName;
	Sync->LocalBytes = Bytes;
	const TSharedRef<TFunction<void()>> Waiting = MakeShared<TFunction<void()>>(MoveTemp(Then));
	const TFunction<void()> GoOn = [Waiting]()
	{
		if (*Waiting)
		{
			const TFunction<void()> Once = MoveTemp(*Waiting);
			*Waiting = nullptr;
			Once();
		}
	};
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	Sync->OnDone = [WeakThis, SlotName, GoOn](const FEFResult& Result, EESaveSyncAction)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (This && !Result.IsSuccess() && !Result.HasCode(ESaveResultCodes::CloudConflict))
		{
			This->ReportCloudProblem(FString::Printf(TEXT("%s is not on Steam yet: %s"), *SlotName, *Result.ToString()));
		}
		GoOn();
	};
#if !UE_BUILD_SHIPPING
	ESaveCloudPrivate::ObserveSlot(*Sync, this, TEXT("After save, waiting for Steam"));
#endif
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSync = TWeakPtr<FESaveSlotSync>(Sync), GoOn](float)
	{
		if (const TSharedPtr<FESaveSlotSync> Pending = WeakSync.Pin())
		{
			Pending->bAbandoned = true;
		}
		GoOn();
		return false;
	}), ESaveCloudPrivate::MaxSteamWaitSeconds);
	StartSlotSync(Sync);
}

void UESaveSubsystem::SendToSteamNow(const FString& SlotName, const TArray<uint8>& Bytes, const FESaveSlotInfo* VerifiedInfo)
{
	// ReadCopiesNow can return only the old backup when the latest write failed or timed out.
	// Leave the cloud alone in that case. The next sync can compare the actual copies.
	FESaveSlotInfo Header;
	if (!VerifiedInfo)
	{
		if (!ESaveFile::UnpackInfo(Bytes, Header))
		{
			return;
		}
		VerifiedInfo = &Header;
	}
	const FGuid Revision = VerifiedInfo->Revision;
	if (ESaveCloudPrivate::IsUploadInfo(SlotName, *VerifiedInfo)
		&& Revision == GetListedRevision(SlotName) && WriteToSteamNow(SlotName, Bytes))
	{
		NoteUploaded(SlotName, Revision);
	}
}

bool UESaveSubsystem::WriteToSteamNow(const FString& SlotName, const TArray<uint8>& Bytes)
{
	UEFPlatformProviderSubsystem* Steam = IsSteamSaveEnabled() ? GetComparedProvider() : nullptr;
	if (!Steam || MakeUserPrefix(Steam->GetLocalUser().UserId) != UserPrefix)
	{
		return false;  // the slot goes there the next time the game runs
	}
	FESaveSlotSync Sync;
	Sync.OnDone = [](const FEFResult&, EESaveSyncAction) {};
#if !UE_BUILD_SHIPPING
	ESaveCloudPrivate::ObserveSlot(Sync, this, TEXT("At once"));
#endif
	const FEFResult Result = Steam->WriteCloudFileNow(GetCloudFileName(SlotName), Bytes);
	if (Result.IsSuccess())
	{
		CompletedUploads.Add(SlotName, ++LastUpload);
	}
	else
	{
		ReportCloudProblem(FString::Printf(TEXT("%s is not on Steam yet: %s"), *SlotName, *Result.ToString()));
	}
	Sync.OnDone(Result, EESaveSyncAction::Upload);
	return Result.IsSuccess();
}

void UESaveSubsystem::SendRestToSteamNow()
{
	if (!IsIndexUserCurrent() || !IsSteamSaveEnabled() || !GetComparedProvider())
	{
		return;
	}
	TArray<FString> SlotNames;
	for (const FESaveSlotInfo& Info : SlotIndex->Slots)
	{
		if (Info.Revision.IsValid() && !IsInLineWithCloud(Info.SlotName) && CanSendToSteamNow(Info.SlotName))
		{
			SlotNames.Add(Info.SlotName);
		}
	}
	for (const FString& SlotName : SlotNames)
	{
		const TArray<FESaveCopy> Copies = ReadCopiesNow(SlotName);
		if (Copies.Num() > 0 && Copies[0].Seal.Revision == GetListedRevision(SlotName))
		{
			FESaveSlotInfo Info;
			if (ESaveFile::ValidateBodyVerified(Copies[0].Bytes, Copies[0].Seal, &Info))
			{
				SendToSteamNow(SlotName, Copies[0].Bytes, &Info);
			}
		}
	}

	// And what was deleted: the player may go on at another machine before the game runs here again.
	TArray<FString> Deleted;
	SlotIndex->DeletesDue.GetKeys(Deleted);
	for (const FString& SlotName : Deleted)
	{
		const TArray<FGuid> Revisions = SlotIndex->GetRevisions(SlotName);
		if (Revisions.Num() > 0 && !DoFilesExist(SlotName) && CloudSaves.Contains(SlotName) && CanSendToSteamNow(SlotName)
			&& WriteToSteamNow(SlotName, ESaveFile::MakeDeletedMark(Revisions[0])))
		{
			NoteDeletedInCloud(SlotName);
		}
	}
}

void UESaveSubsystem::NoteUploadDue(const FString& SlotName)
{
	if (!IsSteamSaveEnabled() && UESaveSettings::Get()->bUploadToCloud)
	{
		// For whoever is signed in now: the save must not end up with another user who signs in later.
		const UEFPlatformProviderSubsystem* Cloud = GetCloudProvider();
		const FString* Pending = SlotIndex->UploadsDue.Find(SlotName);
		const FString Owner = Cloud ? GetCloudOwner(*Cloud) : ESaveCloudPrivate::OfflineOwner(Pending ? *Pending : SlotIndex->SyncedWith);
		SlotIndex->UploadsDue.Add(SlotName, Owner);
		EnsureCloudTicker();
	}
}

void UESaveSubsystem::RetryUploads()
{
	const UEFPlatformProviderSubsystem* Cloud = UESaveSettings::Get()->bUploadToCloud && SlotIndex->UploadsDue.Num() > 0 ? GetCloudProvider() : nullptr;
	if (!Cloud || FPlatformTime::Seconds() < NextCloudAttemptSeconds)
	{
		return;
	}

	const FString Owner = GetCloudOwner(*Cloud);
	const FString Unbound = ESaveCloudPrivate::UnboundOwner();
	TArray<FString> SlotNames;
	for (const TPair<FString, FString>& Due : SlotIndex->UploadsDue)
	{
		if (!SlotIndex->BeingWritten.Contains(Due.Key) && !BackgroundUploads.Contains(Due.Key)
			&& (Due.Value.Equals(Unbound, ESearchCase::CaseSensitive) || Due.Value.Equals(Owner, ESearchCase::CaseSensitive)))
		{
			SlotNames.Add(Due.Key);
		}
	}
	for (const FString& SlotName : SlotNames)
	{
		UploadInBackground(SlotName, nullptr);
	}
}

void UESaveSubsystem::UploadInBackground(const FString& SlotName, const TSharedPtr<TArray<uint8>>& Bytes)
{
	const FString* Owner = SlotIndex->UploadsDue.Find(SlotName);
	const UEFPlatformProviderSubsystem* Provider = GetCloudProvider();
	if (!Provider || !Owner || (!Owner->Equals(ESaveCloudPrivate::UnboundOwner(), ESearchCase::CaseSensitive)
		&& !Owner->Equals(GetCloudOwner(*Provider), ESearchCase::CaseSensitive)))
	{
		return;  // the account may have changed during the local write
	}
	if (FBackgroundUpload* Pending = BackgroundUploads.Find(SlotName))
	{
#if !UE_BUILD_SHIPPING
		if (Pending->NextTrace.Id) Pending->NextTrace.Emit(TEXT("Cloud.Result"), EEFTraceOutcome::Skipped, TEXT("Superseded"), this);
		Pending->NextTrace = EFGameplayTrace::Capture(this);
		if (Pending->NextTrace.Id) Pending->NextTrace.Emit(TEXT("Cloud.Queued"), EEFTraceOutcome::Info, TEXT("Waiting for background upload"), this);
#endif
		Pending->bAgain = true;  // the save before it is still on its way; this one follows
		return;
	}
	BackgroundUploads.Add(SlotName, FBackgroundUpload{});

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TSharedRef<FESaveSlotSync> Sync = MakeShared<FESaveSlotSync>();
	Sync->SlotName = SlotName;
	Sync->LocalBytes = Bytes;
	Sync->bUploadOnly = true;
	Sync->OnDone = [WeakThis, SlotName](const FEFResult& Result, EESaveSyncAction)
	{
		UE_LOG(LogExtendedSave, Log, TEXT("Cloud upload of %s: %s"), *SlotName, *Result.ToString());
		UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			return;
		}
		FBackgroundUpload Pending;
		This->BackgroundUploads.RemoveAndCopyValue(SlotName, Pending);
		if (Result.IsCancelled() || !This->IsIndexUserCurrent() || This->SlotIndex->BeingWritten.Contains(SlotName))
		{
			// A late reply cannot remove the newer save's upload. Its successful write
			// starts that upload, and RetryUploads checks the owner again on a retry.
#if !UE_BUILD_SHIPPING
			if (Pending.NextTrace.Id) Pending.NextTrace.Emit(TEXT("Cloud.Result"), EEFTraceOutcome::Skipped, TEXT("Cancelled"), This);
#endif
			return;
		}
		if (Pending.bAgain)
		{
#if !UE_BUILD_SHIPPING
			// This is a later save, not a retry of the upload that just completed.
			EFGameplayTrace::FScope NextScope(Pending.NextTrace);
#endif
			This->UploadInBackground(SlotName, nullptr);
			return;
		}
		if (IsProfile(SlotName) && Result.HasCode(ESaveResultCodes::CloudConflict))
		{
			This->QueueSlotSync(SlotName, TOptional<bool>());  // puts both together, when it is its turn
			return;
		}
		// Trying again helps with none of these: a conflict waits for a sync, which the game asks for, a save
		// of a newer version for the game to be updated, and a slot that is damaged or gone has nothing to send.
		const bool bPointless = Result.HasCode(ESaveResultCodes::CloudConflict) || Result.HasCode(ESaveResultCodes::NewerVersion)
			|| Result.HasCode(ESaveResultCodes::Corrupt) || !This->DoFilesExist(SlotName);
		if (bPointless || This->IsInLineWithCloud(SlotName))
		{
			if (This->SlotIndex->UploadsDue.Remove(SlotName) > 0)
			{
				This->WriteIndex();
			}
		}
		else if (!Result.IsSuccess())
		{
			This->ReportCloudProblem(FString::Printf(TEXT("Cloud upload of %s: %s"), *SlotName, *Result.ToString()));
		}
	};
#if !UE_BUILD_SHIPPING
	ESaveCloudPrivate::ObserveSlot(*Sync, this, TEXT("Background upload"));
#endif
	StartSlotSync(Sync);
}

void UESaveSubsystem::FetchUnreadableSlot(const FString& SlotName, TFunction<void(bool bFetched)> Then)
{
	if (!IsSteamSaveEnabled() || !GetCloudProvider())
	{
		Then(false);
		return;
	}

	const TSharedRef<FESaveSlotSync> Sync = MakeShared<FESaveSlotSync>();
	Sync->SlotName = SlotName;
	Sync->bRequested = true;
	Sync->OnDone = [Then = MoveTemp(Then)](const FEFResult& Result, EESaveSyncAction Done)
	{
		Then(Result.IsSuccess() && Done == EESaveSyncAction::Download);
	};
#if !UE_BUILD_SHIPPING
	ESaveCloudPrivate::ObserveSlot(*Sync, this, TEXT("Recover unreadable slot"));
#endif
	StartSlotSync(Sync);
}

// Calls for one slot

void UESaveSubsystem::UploadSlotToCloud(const FString& SlotName, FOnSaved OnDone)
{
	const TSharedRef<FESaveSlotSync> Sync = MakeShared<FESaveSlotSync>();
	BindCloudRequest(*Sync);
	Sync->SlotName = SlotName;
	Sync->bUploadOnly = true;
	Sync->OnDone = [SlotName, OnDone = MoveTemp(OnDone)](const FEFResult& Result, EESaveSyncAction)
	{
		UE_LOG(LogExtendedSave, Log, TEXT("Cloud upload of %s: %s"), *SlotName, *Result.ToString());
		if (OnDone)
		{
			OnDone(Result);
		}
	};

#if !UE_BUILD_SHIPPING
	ESaveCloudPrivate::ObserveSlot(*Sync, this, TEXT("Explicit upload"));
#endif
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	ESavePrivate::NextTick([WeakThis, Sync]()
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This || !This->IsIndexUserCurrent() || Sync->UserIndex != UESaveSettings::Get()->UserIndex
			|| This->SlotIndex->BeingWritten.Contains(Sync->SlotName))
		{
			Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
		}
		else if (!IsValidSlotName(Sync->SlotName))
		{
			// The name becomes a path below the save folder and a cloud file name: refuse anything else.
			Sync->OnDone(FEFResult::InvalidArgument(ESavePrivate::Source, FString::Printf(TEXT("'%s' is not a valid slot name"), *Sync->SlotName)), EESaveSyncAction::None);
		}
		else if (!This->DoFilesExist(Sync->SlotName))
		{
			Sync->OnDone(FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::NotFound, FString::Printf(TEXT("there is no save in slot %s"), *Sync->SlotName)), EESaveSyncAction::None);
		}
		else
		{
			This->StartSlotSync(Sync);
		}
	});
}

void UESaveSubsystem::SyncProfileFromCloud(FOnCloudSynced OnDone)
{
	RequestSlotSync(UESaveSettings::Get()->ProfileSlotName, MoveTemp(OnDone));
}

void UESaveSubsystem::SyncSlotFromCloud(const FString& SlotName, FOnCloudSynced OnDone)
{
	if (!IsValidSlotName(SlotName))
	{
#if !UE_BUILD_SHIPPING
		const auto Trace = EFGameplayTrace::Capture(this);
		if (Trace.Id)
		{
			Trace.Emit(TEXT("Cloud.Request"), EEFTraceOutcome::Info, TEXT("Explicit sync"), this);
			OnDone = [Trace, Complete = MoveTemp(OnDone)](const FEFResult& Result, bool bDownloaded)
			{
				EFGameplayTrace::FScope Scope(Trace);
				Trace.Emit(TEXT("Cloud.Result"), EEFTraceOutcome::Rejected, ESavePrivate::OutcomeLabel(Result));
				if (Complete) Complete(Result, bDownloaded);
			};
		}
#endif
		ESavePrivate::NextTick([OnDone = MoveTemp(OnDone), SlotName]()
		{
			if (OnDone)
			{
				OnDone(FEFResult::InvalidArgument(ESavePrivate::Source, FString::Printf(TEXT("'%s' is not a valid slot name"), *SlotName)), false);
			}
		});
		return;
	}
	RequestSlotSync(SlotName, MoveTemp(OnDone));
}

void UESaveSubsystem::RequestSlotSync(const FString& SlotName, FOnCloudSynced OnDone)
{
	const TSharedRef<FOnCloudSynced> Callback = MakeShared<FOnCloudSynced>(MoveTemp(OnDone));
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TSharedRef<FESaveSlotSync> Sync = MakeShared<FESaveSlotSync>();
	BindCloudRequest(*Sync);
	Sync->SlotName = SlotName;
	Sync->bRequested = true;
	Sync->OnDone = [WeakThis, Callback](const FEFResult& Result, EESaveSyncAction Done)
	{
		if (*Callback)
		{
			// When sending it failed, the slot here is still the one to go on with.
			const bool bLocalIsRight = Done == EESaveSyncAction::Upload && !Result.IsCancelled();
			(*Callback)(bLocalIsRight ? FEFResult::Success(ESavePrivate::Source) : Result, Result.IsSuccess() && (Done == EESaveSyncAction::Download || Done == EESaveSyncAction::Merge));
		}
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->FinishOperation();
		}
	};

#if !UE_BUILD_SHIPPING
	ESaveCloudPrivate::ObserveSlot(*Sync, this, TEXT("Explicit sync"), bOperationRunning);
#endif
	FOperation Operation;
	Operation.Description = FString::Printf(TEXT("Cloud sync %s"), *SlotName);
	Operation.Run = [WeakThis, Sync]()
	{
		// On the next tick, so that no callback runs inside the call that asked for it.
		ESavePrivate::NextTick([WeakThis, Sync]()
		{
			if (UESaveSubsystem* This = WeakThis.Get())
			{
				This->StartSlotSync(Sync);
			}
			else
			{
				Sync->OnDone(FEFResult::Cancelled(ESavePrivate::Source), EESaveSyncAction::None);
			}
		});
	};
	Operation.Cancel = [Callback, Sync](const FEFResult& Result)
	{
#if !UE_BUILD_SHIPPING
		EFGameplayTrace::FScope CancelScope(Sync->Trace);
		if (Sync->Trace.Id) Sync->Trace.Emit(TEXT("Cloud.Result"), EEFTraceOutcome::Rejected, ESavePrivate::OutcomeLabel(Result));
#endif
		if (*Callback)
		{
			(*Callback)(Result, false);
		}
	};
	RunOrQueue(MoveTemp(Operation));
}

TArray<FString> UESaveSubsystem::GetCloudConflicts() const
{
	TArray<FString> SlotNames;
	if (GetComparedProvider())
	{
		CloudConflicts.GetKeys(SlotNames);
	}
	return SlotNames;
}

bool UESaveSubsystem::GetCloudConflict(const FString& SlotName, FESaveSlotInfo& OutLocalSave, FESaveSlotInfo& OutCloudSave) const
{
	const FCloudConflict* Offered = GetComparedProvider() ? CloudConflicts.Find(SlotName) : nullptr;
	OutLocalSave = Offered ? Offered->Local : FESaveSlotInfo();
	OutCloudSave = Offered ? Offered->Cloud : FESaveSlotInfo();
	return Offered != nullptr;
}

void UESaveSubsystem::ResolveCloudConflict(const FString& SlotName, bool bKeepLocalSave)
{
	if (CloudConflicts.Contains(SlotName) && GetComparedProvider())
	{
		QueueSlotSync(SlotName, bKeepLocalSave);
	}
}
