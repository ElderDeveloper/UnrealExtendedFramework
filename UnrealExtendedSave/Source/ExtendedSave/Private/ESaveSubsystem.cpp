// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveSubsystem.h"

#include "Assets/EFAssetLoading.h"
#include "CoreGlobals.h"
#include "ESaveableComponent.h"
#include "ESaveInternal.h"
#include "ESaveMigration.h"
#include "ESaveSettings.h"
#include "ESaveWorld.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ExtendedSaveModule.h"
#include "GameDelegates.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/CoreDelegates.h"
#include "Misc/PackageName.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Status/EFServiceStatus.h"
#include "Subsystems/EFSubsystems.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace ESaveMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Saving, "Extended.Save.Saving", "A save is about to capture the world.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Saved, "Extended.Save.Saved", "A save slot was written (payload FESaveMessage).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Loaded, "Extended.Save.Loaded", "A save slot was loaded (payload FESaveMessage).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SlotsChanged, "Extended.Save.SlotsChanged", "The list of save slots changed (payload FESaveMessage).");
}

namespace ESavePrivate
{
	void NextTick(TFunction<void()> Work)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Work = MoveTemp(Work)](float)
		{
			Work();
			return false;
		}));
	}

	FEFResult MakeOtherVersionResult(const FString& Save, const FESaveSlotInfo& Info)
	{
		if (Info.FileFormat < ESaveFormat::OldestSlot)
		{
			return FEFResult::Failure(Source, ESaveResultCodes::OldFormat, FString::Printf(TEXT("%s has file format %d, which is no longer read"), *Save, Info.FileFormat));
		}
		return FEFResult::Failure(Source, ESaveResultCodes::NewerVersion, Info.FileFormat > ESaveFormat::Slot
			? FString::Printf(TEXT("%s has file format %d; this build reads up to %d"), *Save, Info.FileFormat, ESaveFormat::Slot)
			: FString::Printf(TEXT("%s has schema version %d; this build reads up to %d"), *Save, Info.SchemaVersion, UESaveSettings::Get()->CurrentSchemaVersion));
	}
}

#if !UE_BUILD_SHIPPING
void FESaveWriteRequest::Observe(const UObject* Save, const bool bQueued, const TCHAR* Kind)
{
	Trace = EFGameplayTrace::Capture(Save);
	if (!Trace.Id) return;
	Trace.Emit(TEXT("Save.Request"), EEFTraceOutcome::Info, Kind, Save);
	if (bQueued) Trace.Emit(TEXT("Save.Queued"), EEFTraceOutcome::Info, TEXT("Waiting for another operation"), Save);
}
#endif

void FESaveWriteRequest::Complete(const FEFResult& Result) const
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FScope Scope(Trace);
	if (Trace.Id) Trace.Emit(TEXT("Save.Result"), Result.IsSuccess() ? EEFTraceOutcome::Accepted : EEFTraceOutcome::Rejected,
		ESavePrivate::OutcomeLabel(Result));
#endif
	if (OnDone) OnDone(Result);
}

// Subsystem

UESaveSubsystem* UESaveSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UESaveSubsystem>(WorldContextObject);
}

void UESaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFMessageSubsystem>();
	Collection.InitializeDependency<UEFPlatformSubsystem>();

	ActiveData = NewObject<UESaveGameData>(this);
	ProfileData = NewObject<UESaveGameData>(this);
	PlayTimeStartSeconds = FPlatformTime::Seconds();
	const FWorldContext* Context = GetGameInstance()->GetWorldContext();
	if (Context && Context->WorldType == EWorldType::PIE && !Context->bIsPrimaryPIEInstance && UESaveSettings::Get()->bSeparateSavesInPIE)
	{
		InstancePrefix = FString::Printf(TEXT("PIE%d__"), Context->PIEInstance);
	}
#if WITH_DEV_AUTOMATION_TESTS
	if (GIsAutomationTesting)
	{
		ESavePrivate::UseTestSaves();
		InstancePrefix = ESavePrivate::TestPrefix + InstancePrefix;
	}
#endif

	PreLoadMapHandle = FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(this, &UESaveSubsystem::HandlePreLoadMap);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UESaveSubsystem::HandlePostLoadMap);
	PostLoginHandle = FGameModeEvents::OnGameModePostLoginEvent().AddUObject(this, &UESaveSubsystem::HandlePostLogin);
	if (GEngine)
	{
		TravelFailureHandle = GEngine->OnTravelFailure().AddUObject(this, &UESaveSubsystem::HandleTravelFailure);
	}
	// The earlier the better: when the subsystems shut down, the level and the connection to Steam may be gone. The last
	// chance is Deinitialize, and when the platform ends the game it may not come that far.
	ExitCommandHandle = FGameDelegates::Get().GetExitCommandDelegate().AddUObject(this, &UESaveSubsystem::SaveForClosing);
	TerminateHandle = FCoreDelegates::GetApplicationWillTerminateDelegate().AddUObject(this, &UESaveSubsystem::SaveForClosing);
	// Phones and consoles may end an app that is in the background, and then none of the above is called.
	BackgroundHandle = FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddUObject(this, &UESaveSubsystem::SaveForBackground);

	const UESaveSettings* Settings = UESaveSettings::Get();
	TArray<FSoftObjectPath> MigrationPaths;
	for (const TSoftClassPtr<UESaveMigration>& MigrationClass : Settings->Migrations)
	{
		if (!MigrationClass.IsNull() && !MigrationClass.Get())
		{
			MigrationPaths.Add(MigrationClass.ToSoftObjectPath());
		}
	}
	MigrationPreloadHandle = EFAssets::Preload(MoveTemp(MigrationPaths));

	if (Settings->AutosaveIntervalSeconds > 0.f)
	{
		AutosaveTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UESaveSubsystem::TickAutosave),
			FMath::Max(Settings->AutosaveIntervalSeconds, 1.f));
	}

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	StatusHandle = FEFServiceStatusRegistry::Register(TEXT("Save"), [WeakThis]
	{
		FEFServiceStatus Status;
		const UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			Status.State = EEFServiceState::Unavailable;
			return Status;
		}
		Status.State = EEFServiceState::Ready;
		Status.Summary = FString::Printf(TEXT("active slot %s, %d slot(s), %d saveable actor(s), %d object(s)%s"),
			This->ActiveSlotName.IsEmpty() ? TEXT("(none)") : *This->ActiveSlotName,
			This->GetSlots().Num(), This->LiveComponents.Num(), This->SlotObjects.Num() + This->ProfileObjects.Num() + This->LiveSaveables.Num(),
			This->bOperationRunning ? TEXT(", busy") : TEXT(""));
		if (This->PendingOperations.Num() > 0)
		{
			Status.Details.Add(TEXT("Waiting"), FString::Printf(TEXT("%d save/load request(s)"), This->PendingOperations.Num()));
		}
		const auto ListReasons = [](const TSet<FName>& Blockers)
		{
			TArray<FString> Reasons;
			for (const FName& Reason : Blockers)
			{
				Reasons.Add(Reason.ToString());
			}
			return FString::Join(Reasons, TEXT(", "));
		};
		if (This->SaveBlockers.Num() > 0)
		{
			Status.Details.Add(TEXT("Saving blocked"), ListReasons(This->SaveBlockers));
		}
		if (This->AutosaveBlockers.Num() > 0)
		{
			Status.Details.Add(TEXT("Autosave blocked"), ListReasons(This->AutosaveBlockers));
		}
		Status.Details.Add(TEXT("Play time"), FString::Printf(TEXT("%.0f s"), This->GetPlayTimeSeconds()));
		Status.Details.Add(TEXT("Steam"), StaticEnum<EESaveSteamState>()->GetNameStringByValue(static_cast<int64>(This->GetSteamState())));
		return Status;
	});

	// Last: this picks the list of slots, reads the profile and may start the first sync.
	InitializeCloud(Collection);
}

void UESaveSubsystem::Deinitialize()
{
	++GameGeneration;  // a pending read must never apply to a game that has shut down
	SaveForClosing();
	bDeinitialized = true;
	bEnding = true;

	FEFServiceStatusRegistry::Unregister(StatusHandle);
	StatusHandle = 0;
	FCoreUObjectDelegates::PreLoadMapWithContext.Remove(PreLoadMapHandle);
	PreLoadMapHandle.Reset();
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	PostLoadMapHandle.Reset();
	FGameModeEvents::OnGameModePostLoginEvent().Remove(PostLoginHandle);
	PostLoginHandle.Reset();
	if (GEngine)
	{
		GEngine->OnTravelFailure().Remove(TravelFailureHandle);
	}
	TravelFailureHandle.Reset();
	FGameDelegates::Get().GetExitCommandDelegate().Remove(ExitCommandHandle);
	ExitCommandHandle.Reset();
	FCoreDelegates::GetApplicationWillTerminateDelegate().Remove(TerminateHandle);
	TerminateHandle.Reset();
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Remove(BackgroundHandle);
	BackgroundHandle.Reset();
	if (AutosaveTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(AutosaveTickerHandle);
		AutosaveTickerHandle.Reset();
	}
	DeinitializeCloud();

	// The final write included both batches. Their platform callbacks arrive after shutdown.
	TArray<TFunction<void(bool)>> Callbacks = MoveTemp(IndexWriteCallbacks);
	Callbacks.Append(MoveTemp(NextIndexWriteCallbacks));
	IndexWriteCallbacks.Reset();
	NextIndexWriteCallbacks.Reset();
	for (const TFunction<void(bool)>& Callback : Callbacks)
	{
		Callback(bClosingIndexWritten);
	}

	// Other subsystems may save once more as they shut down after this one. Nothing that is still under way
	// will report back, so such a save must not wait for it.
	bOperationRunning = false;
	bGameChanges = false;
	bIndexWriteRunning = false;
	SavingSlot.Reset();
	LevelToOpen.Reset();

	MigrationPreloadHandle.Reset();
	Super::Deinitialize();
}

// Names and keys

bool UESaveSubsystem::IsValidSlotName(const FString& SlotName)
{
	if (SlotName.IsEmpty() || SlotName.Len() > 64 || SlotName.Contains(TEXT("__")) || SlotName.TrimStartAndEnd() != SlotName
		|| SlotName == UESaveSettings::Get()->IndexSlotName || IsProfile(SlotName))
	{
		return false;
	}
	for (const TCHAR Character : SlotName)
	{
		if (!FChar::IsAlnum(Character) && Character != TEXT(' ') && Character != TEXT('-') && Character != TEXT('_'))
		{
			return false;
		}
	}
	return true;
}

bool UESaveSubsystem::IsProfile(const FString& SlotName)
{
	return SlotName == UESaveSettings::Get()->ProfileSlotName;
}

bool UESaveSubsystem::IsOwnSlotName(const FString& SlotName)
{
	return IsProfile(SlotName) || IsValidSlotName(SlotName);
}

FString UESaveSubsystem::GetCopyFileName(const FString& SlotName, int32 Copy)
{
	return Copy == 0 ? SlotName : SlotName + ESavePrivate::BackupSuffix;
}

// Operation queue

void UESaveSubsystem::RunOrQueue(FOperation&& Operation)
{
	if (bOperationRunning)
	{
		UE_LOG(LogExtendedSave, Verbose, TEXT("%s waits for the running save/load."), *Operation.Description);
		PendingOperations.Add(MoveTemp(Operation));
		return;
	}
	bOperationRunning = true;
	bGameChanges = Operation.bChangesGame;
	Operation.Run();
}

void UESaveSubsystem::FinishOperation()
{
	bOperationRunning = false;
	bGameChanges = false;
	if (PendingOperations.Num() > 0)
	{
		FOperation Next = MoveTemp(PendingOperations[0]);
		PendingOperations.RemoveAt(0);
		bOperationRunning = true;
		bGameChanges = Next.bChangesGame;
#if !UE_BUILD_SHIPPING
		// The next operation belongs to its own caller, even when launched inline.
		EFGameplayTrace::FScope ClearCompletedTrace(EFGameplayTrace::FContinuation{});
#endif
		Next.Run();
	}
}

const UESaveSubsystem::FOperation* UESaveSubsystem::FindWaitingChange(const FString& SlotName) const
{
	const FOperation* Last = nullptr;
	for (const FOperation& Operation : PendingOperations)
	{
		if (Operation.ChangedSlot == SlotName)
		{
			Last = &Operation;
		}
	}
	return Last;
}

bool UESaveSubsystem::IsAboutToBeDeleted(const FString& SlotName) const
{
	const FOperation* Change = FindWaitingChange(SlotName);
	return Change && Change->bDeletes;
}

// Slots

TArray<FESaveSlotInfo> UESaveSubsystem::GetSlots() const
{
	TArray<FESaveSlotInfo> Slots = IsIndexUserCurrent() ? SlotIndex->Slots : TArray<FESaveSlotInfo>();
	Slots.RemoveAll([this](const FESaveSlotInfo& Info) { return IsProfile(Info.SlotName) || IsAboutToBeDeleted(Info.SlotName); });
	Slots.Sort([](const FESaveSlotInfo& A, const FESaveSlotInfo& B) { return A.SaveTimeUtc > B.SaveTimeUtc; });
	return Slots;
}

bool UESaveSubsystem::DoesSlotExist(const FString& SlotName) const
{
	if (!IsValidSlotName(SlotName) || IsAboutToBeDeleted(SlotName) || !DoFilesExist(SlotName))
	{
		return false;
	}
	return SlotIndex->FindSlot(SlotName) || OwnsLocalFiles(SlotName);
}

bool UESaveSubsystem::DeleteSlot(const FString& SlotName)
{
	const bool bToBeSaved = SavingSlot == SlotName || FindWaitingChange(SlotName) != nullptr;
	if (!IsIndexUserCurrent() || !IsValidSlotName(SlotName) || IsAboutToBeDeleted(SlotName)
		|| (!bToBeSaved && !DoFilesExist(SlotName) && !SlotIndex->FindSlot(SlotName)))
	{
		return false;
	}

	if (!bToBeSaved && !OwnsLocalFiles(SlotName))
	{
		return false;
	}
	if (GetSlotToSave() == SlotName)
	{
		Unschedule(RequestedSave);  // an older request must not recreate the slot or spill into autosave
	}

	// A save of this slot that was asked for earlier would bring the slot back, so the delete waits its
	// turn. The slot counts as gone from now on.
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	FOperation Operation;
	Operation.Description = FString::Printf(TEXT("Delete %s"), *SlotName);
	Operation.ChangedSlot = SlotName;
	Operation.bDeletes = true;
	Operation.Run = [WeakThis, SlotName]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->DoDelete(SlotName);
		}
	};
	Operation.Finish = [WeakThis, SlotName]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			// A save of the slot may still be on its way to the disk and would bring it back.
			if (This->FinishWrites())
			{
				This->DeleteNow(SlotName);
			}
		}
	};
	// Also behind a load that the game never came to: the player was told that the slot is gone.
	Operation.Cancel = [Finish = Operation.Finish](const FEFResult&) { Finish(); };
	RunOrQueue(MoveTemp(Operation));
	return !DoesSlotExist(SlotName);
}

void UESaveSubsystem::DoDelete(const FString& SlotName)
{
	const bool bDeleted = DeleteNow(SlotName);
	if (bDeleted && IsSteamSaveEnabled() && GetCloudProvider())
	{
		// Bind to the deleting user's provider before the next operation can switch the active user.
		QueueSlotSync(SlotName, TOptional<bool>());
	}
	FinishOperation();
}

bool UESaveSubsystem::DeleteNow(const FString& SlotName)
{
	if (!IsIndexUserCurrent()) return false;
	const bool bSteam = IsSteamSaveEnabled();
	TOptional<FESaveDeletedSlot> Previous;
	bool bRecorded = true;
	if (bSteam)
	{
		BindDeleteNamespace();
		// Keep the deletion across crashes before removing the files. A failed delete must never reach Steam.
		if (const FESaveDeletedSlot* Pending = SlotIndex->DeletesDue.Find(SlotName))
		{
			Previous = *Pending;
		}
		FESaveDeletedSlot Deleted;
		Deleted.Revisions = SlotIndex->GetRevisions(SlotName);
		SlotIndex->DeletesDue.Add(SlotName, MoveTemp(Deleted));
		bRecorded = WriteIndexNow(SlotIndex, UserPrefix);
	}
	if (!bRecorded || !RemoveSlot(SlotName))
	{
		if (bSteam)
		{
			if (Previous.IsSet())
			{
				SlotIndex->DeletesDue.Add(SlotName, *Previous);
			}
			else
			{
				SlotIndex->DeletesDue.Remove(SlotName);
			}
			WriteIndex();
		}
		UE_LOG(LogExtendedSave, Warning, TEXT("Could not delete %s. Its cloud copy will be kept."), *SlotName);
		NotifySlotsChanged(SlotName);
		return false;
	}
	CloudConflicts.Remove(SlotName);
	SlotIndex->UploadsDue.Remove(SlotName);
	ClosedSlots.Remove(SlotName);
	WriteIndex();
	NotifySlotsChanged(SlotName);
	return true;
}

bool UESaveSubsystem::StartNewGameInLevel(TSoftObjectPtr<UWorld> Level)
{
	if (IsTransferringState() || bStartingNewGame)
	{
		return false;
	}
	const FString LevelName = Level.GetLongPackageName();
	if (LevelName.IsEmpty() || !FPackageName::DoesPackageExist(LevelName))
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("A new game cannot start in the level '%s': it does not exist."), *LevelName);
		return false;
	}
	StartNewGame();
	LeftWorld = GetGameInstance()->GetWorld();
	++LiveSerial;

	// When it is its turn: a save that is being written, or a level that a load is opening, comes first.
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	FOperation Operation;
	Operation.Description = FString::Printf(TEXT("New game in %s"), *LevelName);
	Operation.bChangesGame = true;
	Operation.Run = [WeakThis, LevelName]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->LeftWorld = This->GetGameInstance()->GetWorld();
			++This->LiveSerial;
			This->LevelToOpen = LevelName;
			This->OpenLevel(LevelName);
		}
	};
	RunOrQueue(MoveTemp(Operation));
	return true;
}

void UESaveSubsystem::StartNewGame()
{
	if (IsTransferringState() || bStartingNewGame)
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("StartNewGame cannot reset the game during capture, restore or another reset."));
		return;
	}
	const TGuardValue<bool> Starting(bStartingNewGame, true);
	++GameGeneration;
	const bool bRequested = RequestedSave.Ticker.IsValid() && !bGameChanges && !IsSavingBlocked();
	Unschedule(RequestedSave);
	FinishWaitingSaves(EFinishFor::NewGame);
	// A superseded read still owns the queue until it answers, but saves requested from this point
	// belong to the new game. A level already opening still has to settle.
	bGameChanges = IsOpeningLevel();
	if (bRequested)
	{
		SaveSlotNow(GetSlotToSave(), FString());
	}
	SetActiveData(NewObject<UESaveGameData>(this));
	ActiveSlotName.Reset();
	PlayersToRestore.Reset();
	PlayTimeBaseSeconds = 0.0;
	PlayTimeStartSeconds = FPlatformTime::Seconds();
	bGameInProgress = true;

	FESaveRestore Fresh(*this, *ActiveData);
	AddObjects(EESaveTarget::Slot, /*bResetAll*/ false, Fresh);
	Fresh.Notify();
}

double UESaveSubsystem::GetPlayTimeSeconds() const
{
	return PlayTimeBaseSeconds + (FPlatformTime::Seconds() - PlayTimeStartSeconds);
}

// Load

void UESaveSubsystem::LoadSlot(const FString& SlotName, EESaveLoadMode Mode, FOnLoaded OnDone)
{
	if (!IsValidSlotName(SlotName))
	{
		ESavePrivate::NextTick([OnDone = MoveTemp(OnDone), SlotName]()
		{
			if (OnDone)
			{
				OnDone(FEFResult::InvalidArgument(ESavePrivate::Source, FString::Printf(TEXT("'%s' is not a valid slot name"), *SlotName)), false);
			}
		});
		return;
	}

	const TSharedRef<FOnLoaded> Callback = MakeShared<FOnLoaded>(MoveTemp(OnDone));
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);

	FOperation Operation;
	Operation.Description = FString::Printf(TEXT("Load %s"), *SlotName);
	Operation.bChangesGame = true;
	Operation.Run = [WeakThis, SlotName, Mode, Callback]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->DoLoad(SlotName, Mode, *Callback);
		}
	};
	Operation.Cancel = [Callback](const FEFResult& Result)
	{
		if (*Callback)
		{
			(*Callback)(Result, false);
		}
	};
	RunOrQueue(MoveTemp(Operation));
}

void UESaveSubsystem::DoLoad(const FString& SlotName, EESaveLoadMode Mode, FOnLoaded OnDone, bool bRepaired)
{
	if (!DoFilesExist(SlotName))
	{
		FailLoad(SlotName, FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::NotFound, FString::Printf(TEXT("there is no save in slot %s"), *SlotName)), OnDone);
		return;
	}

	// Both copies are read: the game may have quit after a save was written and before the list said so.
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	ReadCopies(SlotName, [WeakThis, SlotName, Mode, OnDone, bRepaired, Game = GameGeneration](TArray<FESaveCopy>& Copies, bool bLostCopy)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			if (OnDone)
			{
				OnDone(FEFResult::Cancelled(ESavePrivate::Source), false);
			}
			return;
		}

		if (!This->IsIndexUserCurrent() || This->GameGeneration != Game)
		{
			This->FailLoad(SlotName, FEFResult::Cancelled(ESavePrivate::Source), OnDone);
			return;
		}

		for (int32 CopyIndex = 0; CopyIndex < Copies.Num(); ++CopyIndex)
		{
			const FESaveCopy& Copy = Copies[CopyIndex];
			FESaveSlotInfo Info;
			if (!ESaveFile::UnpackInfoVerified(Copy.Bytes, Copy.Seal, Info) || (ESaveFile::CanRead(Info.FileFormat) && Info.SlotName != SlotName))
			{
				bLostCopy = true;
				continue;
			}
			const bool bReadable = ESaveFile::CanRead(Info.FileFormat) && !IsFromNewerVersion(Info);
			UESaveGameData* Data = bReadable ? ESaveFile::UnpackVerified(Copy.Bytes, Copy.Seal) : nullptr;
			if (bReadable && !Data)
			{
				bLostCopy = true;
				continue;
			}

			Info.SlotName = SlotName;
			const FESaveSlotInfo* Listed = This->SlotIndex->FindSlot(SlotName);
			const int32* Newest = This->SlotIndex->NewestCopy.Find(SlotName);
			if (!Listed || Listed->Revision != Info.Revision || !Newest || *Newest != Copy.Copy)
			{
				// The next save writes over the other copy: after a fallback that is the damaged one,
				// never the backup that now holds the only good save.
				This->SlotIndex->RecordSlot(Info, Copy.Copy);
				This->WriteIndex();
			}
			if (!Data)
			{
				// Not the older copy instead: the player would go on from there and leave this progress behind.
				const FEFResult Failure = ESavePrivate::MakeOtherVersionResult(TEXT("the save"), Info);
				UE_LOG(LogExtendedSave, Warning, TEXT("Loading %s failed: %s"), *SlotName, *Failure.ToString());
				This->FailLoad(SlotName, Failure, OnDone);
				return;
			}
			Data->Info.SlotName = SlotName;
			// Restore and migration may allocate the full live game state.
			Copies.Reset();
			This->FinishLoad(SlotName, Mode, Data, /*bRestoredFromBackup*/ bLostCopy, OnDone);
			return;
		}

		Copies.Reset();
		// Whatever the list says, this machine does not have that save any more. A cloud may.
		if (FESaveSlotInfo* Listed = This->SlotIndex->FindSlot(SlotName))
		{
			Listed->Revision.Invalidate();
		}
		const TFunction<void(bool)> GoOn = [WeakThis, SlotName, Mode, OnDone, Game](bool bFetched)
		{
			UESaveSubsystem* Self = WeakThis.Get();
			if (Self && Self->GameGeneration != Game)
			{
				Self->FailLoad(SlotName, FEFResult::Cancelled(ESavePrivate::Source), OnDone);
			}
			else if (Self && bFetched)
			{
				Self->DoLoad(SlotName, Mode, OnDone, /*bRepaired*/ true);
			}
			else if (Self)
			{
				Self->FailLoad(SlotName, FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt, FString::Printf(TEXT("no copy of %s could be read"), *SlotName)), OnDone);
			}
			else if (OnDone)
			{
				OnDone(FEFResult::Cancelled(ESavePrivate::Source), false);
			}
		};
		if (bRepaired)
		{
			GoOn(false);
			return;
		}
		This->FetchUnreadableSlot(SlotName, GoOn);
	});
}

void UESaveSubsystem::FailLoad(const FString& SlotName, const FEFResult& Failure, const FOnLoaded& OnDone)
{
	if (OnDone)
	{
		OnDone(Failure, false);
	}
	if (bDeinitialized)
	{
		return;  // a late read was already detached from the queue during shutdown
	}
	OnSlotLoaded.Broadcast(SlotName, false);
	Broadcast(ESaveMessages::Loaded, SlotName, false, false);
	FinishOperation();
}

bool UESaveSubsystem::RunMigrations(UESaveGameData* Data, FEFResult& OutFailure) const
{
	Data->FollowRenamedClasses();
	const UESaveSettings* Settings = UESaveSettings::Get();
	const int32 Current = Settings->CurrentSchemaVersion;
	const int32 First = FMath::Max(Data->Info.SchemaVersion, 1);
	if (First >= Current)
	{
		return true;
	}

	// Validate the whole plan before calling any migration. Empty version steps are allowed. A missing
	// configured class, however, could be the only step able to repair this save.
	TMap<int32, UESaveMigration*> Steps;
	for (const TSoftClassPtr<UESaveMigration>& MigrationClass : Settings->Migrations)
	{
		if (MigrationClass.IsNull())
		{
			continue;
		}
		UClass* Class = EFAssets::Resolve(MigrationClass, TEXT("UESaveSubsystem::RunMigrations"));
		UESaveMigration* Step = Class && Class->IsChildOf(UESaveMigration::StaticClass()) && !Class->HasAnyClassFlags(CLASS_Abstract)
			? Class->GetDefaultObject<UESaveMigration>() : nullptr;
		if (!Step)
		{
			OutFailure = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::MigrationFailed,
				FString::Printf(TEXT("the configured save migration %s could not be loaded"), *MigrationClass.ToString()));
			return false;
		}
		if (Step->FromVersion < First || Step->FromVersion >= Current)
		{
			continue;
		}
		if (Steps.Contains(Step->FromVersion))
		{
			OutFailure = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::MigrationFailed,
				FString::Printf(TEXT("multiple save migrations are configured for schema version %d"), Step->FromVersion));
			return false;
		}
		Steps.Add(Step->FromVersion, Step);
	}

	Steps.KeySort([](int32 A, int32 B) { return A < B; });
	for (const TPair<int32, UESaveMigration*>& Step : Steps)
	{
		UE_LOG(LogExtendedSave, Log, TEXT("Migrating %s from schema version %d with %s."), *Data->Info.SlotName, Step.Key, *Step.Value->GetClass()->GetName());
		if (!Step.Value->Migrate(Data))
		{
			OutFailure = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::MigrationFailed,
				FString::Printf(TEXT("%s could not upgrade the save from schema version %d"), *Step.Value->GetClass()->GetName(), Step.Key));
			return false;
		}
		Data->Info.SchemaVersion = Step.Key + 1;
	}
	Data->Info.SchemaVersion = Current;
	return true;
}

void UESaveSubsystem::FinishLoad(const FString& SlotName, EESaveLoadMode Mode, UESaveGameData* Data, bool bRestoredFromBackup, FOnLoaded OnDone)
{
	const uint64 Game = GameGeneration;
	FEFResult Failure;
	if (!RunMigrations(Data, Failure))
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("Loading %s failed: %s"), *SlotName, *Failure.ToString());
		FailLoad(SlotName, Failure, OnDone);
		return;
	}

	if (GameGeneration != Game)
	{
		FailLoad(SlotName, FEFResult::Cancelled(ESavePrivate::Source), OnDone);
		return;
	}

	// The saved level is opened even when it is the current one: only a fresh level brings back placed
	// actors that were destroyed after the save.
	const bool bOpenLevel = Mode == EESaveLoadMode::OpenSavedLevel && !Data->Info.LevelName.IsEmpty();
	if (bOpenLevel && !FPackageName::DoesPackageExist(Data->Info.LevelName))
	{
		Failure = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::LevelNotFound,
			FString::Printf(TEXT("%s was saved in %s, which no longer exists"), *SlotName, *Data->Info.LevelName));
		UE_LOG(LogExtendedSave, Warning, TEXT("Loading %s failed: %s"), *SlotName, *Failure.ToString());
		FailLoad(SlotName, Failure, OnDone);
		return;
	}

	if (bRestoredFromBackup)
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("The newest copy of %s could not be read; the save from %s was loaded instead."), *SlotName, *Data->Info.SaveTimeUtc.ToString());
	}

	SetActiveData(Data);
	ActiveSlotName = SlotName;
	++NumLoads;
	PlayTimeBaseSeconds = Data->Info.PlayTimeSeconds;
	PlayTimeStartSeconds = FPlatformTime::Seconds();
	bGameInProgress = true;

	// Each player gets their state back once, when they have a pawn: now, in the level that opens, or
	// when they join.
	PlayersToRestore.Reset();
	for (const TPair<FName, FESaveRecord>& Pair : ActiveData->Records)
	{
		if (Pair.Value.bPlayer)
		{
			PlayersToRestore.Add(Pair.Key);
		}
	}

	{
		const TGuardValue<bool> Restoring(bRestoringSlot, true);
		UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
		if (bOpenLevel || Mode == EESaveLoadMode::DataOnly)
		{
			// Resolve references against the incoming world. Actors with the same ids in the outgoing
			// world must neither satisfy those references nor write their state over the loaded save.
			LeftWorld = World;
			++LiveSerial;
		}
		RestoreObjects();
		if (bOpenLevel)
		{
			LevelToOpen = Data->Info.LevelName;
			ObjectRestore->Notify();
			UE_LOG(LogExtendedSave, Log, TEXT("Loaded %s; opening %s."), *SlotName, *Data->Info.LevelName);
			OpenLevel(Data->Info.LevelName);
		}
		else if (Mode == EESaveLoadMode::DataOnly)
		{
			ObjectRestore->Notify();
			UE_LOG(LogExtendedSave, Log, TEXT("Loaded the data of %s."), *SlotName);
		}
		else
		{
			if (World)
			{
				RestoreWorld(*World, /*bLoaded*/ true);
			}
			UE_LOG(LogExtendedSave, Log, TEXT("Loaded %s."), *SlotName);
		}
	}

	if (OnDone)
	{
		OnDone(FEFResult::Success(ESavePrivate::Source), bRestoredFromBackup);
	}
	OnSlotLoaded.Broadcast(SlotName, true);
	Broadcast(ESaveMessages::Loaded, SlotName, true, bRestoredFromBackup);
	if (!bOpenLevel)
	{
		FinishOperation();
	}
}

void UESaveSubsystem::OpenLevel(const FString& LevelName)
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (World && (World->GetNetMode() == NM_ListenServer || World->GetNetMode() == NM_DedicatedServer))
	{
		// Takes the connected players along; opening the level would drop them.
		if (World->ServerTravel(LevelName))
		{
			return;
		}
		UE_LOG(LogExtendedSave, Warning, TEXT("The game mode refused to travel to %s; it is opened without the connected players."), *LevelName);
	}
	UGameplayStatics::OpenLevel(GetGameInstance(), FName(*LevelName));
}

void UESaveSubsystem::FinishOpeningLevel()
{
	if (IsOpeningLevel())
	{
		LevelToOpen.Reset();
		FinishOperation();
	}
}

// Metadata

void UESaveSubsystem::SetActiveData(UESaveGameData* Data)
{
	// These are about the save that was active before.
	++SlotSelection;
	++LiveSerial;
	NextThumbnail.Reset();
	Unschedule(RequestedSave);
	UnloadCapture.Reset();
	ObjectRestore.Reset();
	LeftWorld.Reset();
	ActiveData = Data;
}

void UESaveSubsystem::SetNextSaveThumbnail(const TArray<uint8>& ImageBytes)
{
	NextThumbnail = ImageBytes;
}

void UESaveSubsystem::SetSlotExtra(const FString& Key, const FString& Value)
{
	if (Key.IsEmpty())
	{
		return;
	}
	if (Value.IsEmpty())
	{
		ActiveData->Info.Extra.Remove(Key);
	}
	else
	{
		ActiveData->Info.Extra.Add(Key, Value);
	}
}

// Levels

void UESaveSubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	if (!LoadedWorld || LoadedWorld->GetGameInstance() != GetGameInstance())
	{
		return;
	}
	if (StartedWorld.Get() != LoadedWorld)
	{
		RestoreWorld(*LoadedWorld, /*bLoaded*/ false);
	}
	for (FConstPlayerControllerIterator It = LoadedWorld->GetPlayerControllerIterator(); It; ++It)
	{
		HandlePlayerReady(It->Get());
	}

	// Seamless travel passes through a transition level first. Any other level means that the game went
	// somewhere else instead, which ends the wait as well.
	if (GetWorldKey(LoadedWorld) == LevelToOpen || !LoadedWorld->IsInSeamlessTravel())
	{
		FinishOpeningLevel();
	}
}

void UESaveSubsystem::HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& ErrorString)
{
	if (IsOpeningLevel() && (!World || World->GetGameInstance() == GetGameInstance()))
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("The level could not be opened (%s): %s"), ETravelFailure::ToString(FailureType), *ErrorString);
		FinishOpeningLevel();
	}
}

// Messages

void UESaveSubsystem::Broadcast(const FNativeGameplayTag& Channel, const FString& SlotName, bool bSuccess, bool bRestoredFromBackup)
{
	if (!UESaveSettings::Get()->bBroadcastMessages)
	{
		return;
	}
	if (UEFMessageSubsystem* Messages = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFMessageSubsystem>() : nullptr)
	{
		FESaveMessage Message;
		Message.SlotName = SlotName;
		Message.bSuccess = bSuccess;
		Message.bRestoredFromBackup = bRestoredFromBackup;
		Messages->BroadcastMessage(Channel.GetTag(), Message);
	}
}
