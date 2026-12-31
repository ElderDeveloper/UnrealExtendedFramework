// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveSubsystem.h"

#include "ESaveableComponent.h"
#include "ESaveInternal.h"
#include "ESaveSettings.h"
#include "ESaveWorld.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ExtendedSaveModule.h"

/**
 * The save subsystem's ways to save a slot: while the game goes on, soon, at once, on a timer, and as the game
 * closes.
 */

// What all of them do

bool UESaveSubsystem::CanSaveSlot(const FString& SlotName, FEFResult& OutProblem) const
{
	if (IsSavingBlocked())
	{
		TArray<FString> Reasons;
		for (const FName& Reason : SaveBlockers)
		{
			Reasons.Add(Reason.ToString());
		}
		OutProblem = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Blocked, FString::Printf(TEXT("saving is blocked (%s)"), *FString::Join(Reasons, TEXT(", "))));
		return false;
	}
	const FESaveSlotInfo* Held = SlotIndex->FindSlot(SlotName);
	if (Held && IsFromNewerVersion(*Held) && DoFilesExist(SlotName))
	{
		// Progress that this build cannot even show. Going over it is for the player to decide, by deleting the slot.
		OutProblem = ESavePrivate::MakeOtherVersionResult(FString::Printf(TEXT("the save in %s"), *SlotName), *Held);
		return false;
	}
	return true;
}

void UESaveSubsystem::CaptureSlot(const FString& SlotName, const FString& DisplayName)
{
	Broadcast(ESaveMessages::Saving, SlotName, true, false);
	CaptureWorldState();

	FESaveSlotInfo& Info = ActiveData->Info;
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	if (!DisplayName.IsEmpty())
	{
		Info.DisplayName = DisplayName;
	}
	else if (Info.DisplayName.IsEmpty() || ActiveSlotName != SlotName)
	{
		// The active save may carry another slot's name: keep the name this slot already has.
		Info.DisplayName = Listed && !Listed->DisplayName.IsEmpty() ? Listed->DisplayName : SlotName;
	}
	Info.PlayTimeSeconds = GetPlayTimeSeconds();
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (World && LeftWorld.Get() != World)  // one that was left is no longer where the game is
	{
		Info.LevelName = GetWorldKey(World);
	}
	if (NextThumbnail.Num() > 0)
	{
		Info.Thumbnail = MoveTemp(NextThumbnail);
		NextThumbnail.Reset();
	}
	UnloadCapture.Reset();  // it remembers the place of its build, which writing the save may change
}

void UESaveSubsystem::ReportSaved(const FString& SlotName, const FEFResult& Result)
{
	if (Result.IsSuccess())
	{
		UE_LOG(LogExtendedSave, Log, TEXT("Saved %s."), *SlotName);
	}
	else if (Result.HasCode(ESaveResultCodes::Blocked))
	{
		UE_LOG(LogExtendedSave, Log, TEXT("%s was not saved: %s"), *SlotName, *Result.ToString());
	}
	else
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("Saving %s failed: %s%s"), *SlotName, *Result.ToString(),
			Result.HasCode(ESaveResultCodes::NewerVersion) ? TEXT(". Delete the slot to use it again.") : TEXT(""));
	}
	TellSaved(EESaveTarget::Slot, Result.IsSuccess());
	OnSlotSaved.Broadcast(SlotName, Result.IsSuccess());
	Broadcast(ESaveMessages::Saved, SlotName, Result.IsSuccess(), false);
	if (Result.IsSuccess())
	{
		NotifySlotsChanged(SlotName);
	}
}

// While the game goes on

void UESaveSubsystem::SaveSlot(const FString& SlotName, FOnSaved OnDone, const FString& DisplayName)
{
	const bool bValid = IsValidSlotName(SlotName);
	const TSharedRef<FESaveWriteRequest> Request = MakeShared<FESaveWriteRequest>();
	Request->OnDone = MoveTemp(OnDone);
#if !UE_BUILD_SHIPPING
	Request->Observe(this, bValid && bOperationRunning, TEXT("Manual"));
#endif
	if (!bValid)
	{
		ESavePrivate::NextTick([Request, SlotName]()
		{
			Request->Complete(FEFResult::InvalidArgument(ESavePrivate::Source, FString::Printf(TEXT("'%s' is not a valid slot name"), *SlotName)));
		});
		return;
	}

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	FOperation Operation;
	Operation.Description = FString::Printf(TEXT("Save %s"), *SlotName);
	Operation.ChangedSlot = SlotName;
	Operation.Run = [WeakThis, SlotName, DisplayName, Request]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->DoSave(SlotName, DisplayName, *Request);
		}
	};
	Operation.Finish = [WeakThis, SlotName, DisplayName, Request]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			Request->Complete(This->SaveSlotNow(SlotName, DisplayName));
		}
	};
	Operation.Cancel = [Request](const FEFResult& Result) { Request->Complete(Result); };
	RunOrQueue(MoveTemp(Operation));
}

void UESaveSubsystem::DoSave(const FString& SlotName, const FString& DisplayName, const FESaveWriteRequest& Request)
{
	SavingSlot = SlotName;
	SavingDisplayName = DisplayName;
	bStateTaken = false;
	// Which copy is the older one must be certain before it is written over.
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	WithKnownSlot(SlotName, [WeakThis, SlotName, DisplayName, Request]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->CaptureAndWrite(SlotName, DisplayName, Request);
		}
		else
		{
			Request.Complete(FEFResult::Cancelled(ESavePrivate::Source));
		}
	});
}

void UESaveSubsystem::CaptureAndWrite(const FString& SlotName, const FString& DisplayName, const FESaveWriteRequest& Request)
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FScope CaptureScope(Request.Trace);
	if (Request.Trace.Id) Request.Trace.Emit(TEXT("Save.Capture"), EEFTraceOutcome::Info, TEXT("Checking local copy"), this);
#endif
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const auto FinishLater = [WeakThis, SlotName, Request](const FEFResult& Result, const bool bReported)
	{
		// The caller of Save Slot may still be in that call.
		ESavePrivate::NextTick([WeakThis, SlotName, Request, Result, bReported]()
		{
			if (UESaveSubsystem* This = WeakThis.Get())
			{
				This->FinishSave(SlotName, Result, Request, bReported);
			}
			else
			{
				Request.Complete(Result);
			}
		});
	};
	if (EarlyResult.IsSet())
	{
		FinishLater(*EarlyResult, /*bReported*/ true);
		EarlyResult.Reset();
		return;
	}
	bStateTaken = true;
	FEFResult Problem = FEFResult::Success(ESavePrivate::Source);
	if (!CanSaveSlot(SlotName, Problem))
	{
		FinishLater(Problem, /*bReported*/ false);
		return;
	}

	CaptureSlot(SlotName, DisplayName);
	WriteSlot(SlotName, *ActiveData, [WeakThis, SlotName, Request](const FESaveSlotWrite& Write)
	{
#if !UE_BUILD_SHIPPING
		EFGameplayTrace::FScope WriteScope(Request.Trace);
		if (Request.Trace.Id)
		{
			Request.Trace.Emit(TEXT("Save.Local"), Write.bWritten ? EEFTraceOutcome::Changed : EEFTraceOutcome::Rejected,
				!Write.bWritten ? TEXT("WriteFailed") : Write.bListed ? TEXT("Slot and index written") : TEXT("Slot written, index failed"), WeakThis.Get());
		}
#endif
		const FEFResult Result = Write.GetResult();
		UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			Request.Complete(Result);
			return;
		}
		if (!Write.bWritten)
		{
			This->FinishSave(SlotName, Result, Request, /*bReported*/ false);
			return;
		}

		This->ActiveSlotName = SlotName;
		This->bGameInProgress = true;
		This->SyncAfterSave(SlotName, Write.Bytes, [WeakThis, SlotName, Result, Request]()
		{
			if (UESaveSubsystem* Self = WeakThis.Get())
			{
				Self->FinishSave(SlotName, Result, Request, /*bReported*/ false);
			}
			else
			{
				Request.Complete(Result);
			}
		});
	});
}

void UESaveSubsystem::FinishSave(const FString& SlotName, const FEFResult& Result, const FESaveWriteRequest& Request, const bool bReported)
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FScope CompletionScope(Request.Trace);
#endif
	SavingSlot.Reset();
	Request.Complete(Result);
	if (!bReported)
	{
		ReportSaved(SlotName, Result);
	}
	if (Result.IsSuccess() && CaptureProfile())
	{
		SaveProfile();
	}
	FinishOperation();
}

// At once

FEFResult UESaveSubsystem::SaveNow(const FString& SlotName)
{
	const FString Slot = SlotName.IsEmpty() ? GetSlotToSave() : SlotName;
	FESaveWriteRequest Request;
#if !UE_BUILD_SHIPPING
	Request.Observe(this, false, TEXT("Now"));
#endif
	FinishWaitingDeletes(Slot);  // they were asked for before this save, and must not take it away later
	const FEFResult Result = IsValidSlotName(Slot)
		? SaveSlotNow(Slot, FString())
		: FEFResult::InvalidArgument(ESavePrivate::Source, FString::Printf(TEXT("'%s' is not a valid slot name"), *Slot));
	SaveProfileNow();
	Request.Complete(Result);
	return Result;
}

FEFResult UESaveSubsystem::SaveSlotNow(const FString& SlotName, const FString& DisplayName)
{
	if (ClosedSlots.Contains(SlotName))
	{
		return FEFResult::Success(ESavePrivate::Source);  // the game is closing, and nothing has changed since
	}
	if (DoFilesExist(SlotName) && !SlotIndex->NewestCopy.Contains(SlotName))
	{
		LearnSlot(SlotName, ReadCopiesNow(SlotName));
	}
	FEFResult Result = FEFResult::Success(ESavePrivate::Source);
	if (CanSaveSlot(SlotName, Result))
	{
		CaptureSlot(SlotName, DisplayName);
		Result = WriteSlotNow(SlotName, *ActiveData).GetResult();
	}
	if (Result.IsSuccess())
	{
		ActiveSlotName = SlotName;
		bGameInProgress = true;
		if (bClosing)
		{
			ClosedSlots.Add(SlotName);
		}
	}
	ReportSaved(SlotName, Result);
	return Result;
}

void UESaveSubsystem::FinishWaitingDeletes(const FString& SlotName)
{
	const auto IsOne = [&SlotName](const FOperation& Operation) { return Operation.bDeletes && Operation.ChangedSlot == SlotName; };
	for (int32 Index = PendingOperations.IndexOfByPredicate(IsOne); Index != INDEX_NONE; Index = PendingOperations.IndexOfByPredicate(IsOne))
	{
		const FOperation Operation = MoveTemp(PendingOperations[Index]);
		PendingOperations.RemoveAt(Index);
		Operation.Finish();
	}
}

void UESaveSubsystem::FinishWaitingSaves(const bool bForClosing)
{
	// What stands behind a load, or behind a new level, is about another game than the one that is here now.
	bool bOtherGame = bGameChanges;
	if (!SavingSlot.IsEmpty() && !bStateTaken && !EarlyResult.IsSet())
	{
		EarlyResult = SaveSlotNow(SavingSlot, SavingDisplayName);
	}
	TArray<FOperation> Waiting = MoveTemp(PendingOperations);
	PendingOperations.Reset();
	TArray<FOperation> Kept;
	for (FOperation& Operation : Waiting)
	{
		bOtherGame |= Operation.bChangesGame;
		if (Operation.Finish && !bOtherGame)
		{
			Operation.Finish();
		}
		else if (!bForClosing)
		{
			Kept.Add(MoveTemp(Operation));
		}
		else if (Operation.Cancel)
		{
			Operation.Cancel(FEFResult::Cancelled(ESavePrivate::Source));
		}
	}
	Kept.Append(MoveTemp(PendingOperations));  // what the answers have asked for
	PendingOperations = MoveTemp(Kept);
}

// Soon

FString UESaveSubsystem::GetSlotToSave() const
{
	return ActiveSlotName.IsEmpty() || IsAboutToBeDeleted(ActiveSlotName) ? UESaveSettings::Get()->AutosaveSlotName : ActiveSlotName;
}

void UESaveSubsystem::RequestSave(float WithinSeconds)
{
	Schedule(RequestedSave, WithinSeconds, &UESaveSubsystem::TickRequestedSave);
}

void UESaveSubsystem::RequestProfileSave(float WithinSeconds)
{
	Schedule(RequestedProfileSave, WithinSeconds, &UESaveSubsystem::TickRequestedProfileSave);
}

void UESaveSubsystem::Schedule(FRequested& Requested, const float WithinSeconds, bool (UESaveSubsystem::*Tick)(float))
{
	const float Wait = WithinSeconds < 0.f ? UESaveSettings::Get()->RequestSaveDelaySeconds : WithinSeconds;
	const double Due = FPlatformTime::Seconds() + Wait;
	if (Requested.Ticker.IsValid())
	{
		if (Requested.Due <= Due)
		{
			return;  // the one that waits comes soon enough
		}
		FTSTicker::GetCoreTicker().RemoveTicker(Requested.Ticker);
	}
	Requested.Due = Due;
	Requested.Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, Tick), Wait);
}

void UESaveSubsystem::Unschedule(FRequested& Requested)
{
	if (Requested.Ticker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(Requested.Ticker);
		Requested.Ticker.Reset();
	}
}

bool UESaveSubsystem::TickRequestedSave(float DeltaTime)
{
	if (IsSavingBlocked())
	{
		return true;  // looks again after the same time
	}
	RequestedSave.Ticker.Reset();
	const FString SlotName = GetSlotToSave();
	const FOperation* Waiting = FindWaitingChange(SlotName);
	if (!Waiting || Waiting->bDeletes)  // a save that waits for its turn takes the state then, and so this one along
	{
		SaveSlot(SlotName);
	}
	return false;
}

bool UESaveSubsystem::TickRequestedProfileSave(float DeltaTime)
{
	RequestedProfileSave.Ticker.Reset();
	if (!FindWaitingChange(UESaveSettings::Get()->ProfileSlotName))
	{
		SaveProfile();
	}
	return false;
}

void UESaveSubsystem::SetSavingBlocked(FName Reason, bool bBlocked)
{
	SetBlocked(SaveBlockers, Reason, bBlocked);
}

void UESaveSubsystem::SetBlocked(TSet<FName>& Blockers, const FName Reason, const bool bBlocked)
{
	const FName Key = Reason.IsNone() ? FName(TEXT("Default")) : Reason;
	if (bBlocked)
	{
		Blockers.Add(Key);
	}
	else
	{
		Blockers.Remove(Key);
	}
}

// On a timer

void UESaveSubsystem::RequestAutosave()
{
	const TSharedRef<FESaveWriteRequest> Request = MakeShared<FESaveWriteRequest>();
#if !UE_BUILD_SHIPPING
	Request->Observe(this, bOperationRunning && !IsAutosaveBlocked() && !bAutosaveQueued, TEXT("Autosave"));
#endif
	if (IsAutosaveBlocked() || bAutosaveQueued)
	{
#if !UE_BUILD_SHIPPING
		if (Request->Trace.Id) Request->Trace.Emit(TEXT("Save.Result"), IsAutosaveBlocked() ? EEFTraceOutcome::Skipped : EEFTraceOutcome::Duplicate,
			IsAutosaveBlocked() ? TEXT("Blocked") : TEXT("Already queued"), this);
#endif
		UE_LOG(LogExtendedSave, Verbose, TEXT("Autosave skipped: %s."), IsAutosaveBlocked() ? TEXT("blocked") : TEXT("one is waiting already"));
		return;
	}
	const FString SlotName = UESaveSettings::Get()->AutosaveSlotName;
	if (!IsValidSlotName(SlotName))
	{
#if !UE_BUILD_SHIPPING
		if (Request->Trace.Id) Request->Trace.Emit(TEXT("Save.Result"), EEFTraceOutcome::Rejected, TEXT("InvalidArgument"), this);
#endif
		UE_LOG(LogExtendedSave, Warning, TEXT("Autosave skipped: '%s' (AutosaveSlotName) is not a valid slot name."), *SlotName);
		return;
	}

	bAutosaveQueued = true;
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	FOperation Operation;
	Operation.Description = TEXT("Autosave");
	Operation.ChangedSlot = SlotName;
	Operation.Run = [WeakThis, SlotName, Request]()
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			return;
		}
		This->bAutosaveQueued = false;
		if (This->IsAutosaveBlocked())
		{
#if !UE_BUILD_SHIPPING
			if (Request->Trace.Id) Request->Trace.Emit(TEXT("Save.Result"), EEFTraceOutcome::Skipped, TEXT("Blocked while queued"), This);
#endif
			This->FinishOperation();  // a cutscene or a fight began while it waited
			return;
		}
		This->DoSave(SlotName, FString(), *Request);
	};
	Operation.Finish = [WeakThis, SlotName, Request]()
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (This)
		{
			This->bAutosaveQueued = false;
			Request->Complete(This->IsAutosaveBlocked() ? FEFResult::Cancelled(ESavePrivate::Source) : This->SaveSlotNow(SlotName, FString()));
		}
	};
	Operation.Cancel = [WeakThis, Request](const FEFResult& Result)
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->bAutosaveQueued = false;
		}
		Request->Complete(Result);
	};
	RunOrQueue(MoveTemp(Operation));
}

void UESaveSubsystem::SetAutosaveBlocked(FName Reason, bool bBlocked)
{
	SetBlocked(AutosaveBlockers, Reason, bBlocked);
}

bool UESaveSubsystem::TickAutosave(float DeltaTime)
{
	if (!bOperationRunning && IsAutosaveLevel(GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr))
	{
		RequestAutosave();
	}
	return true;
}

bool UESaveSubsystem::IsAutosaveLevel(const UWorld* World) const
{
	if (!World || !World->IsGameWorld())
	{
		return false;
	}
	const FString LevelName = GetWorldKey(World);
	if (UESaveSettings::Get()->LevelsWithoutAutosave.ContainsByPredicate([&LevelName](const TSoftObjectPtr<UWorld>& Level) { return Level.GetLongPackageName() == LevelName; }))
	{
		return false;
	}
	if (GetLiveComponents().Num() > 0)
	{
		return true;
	}

	// Objects such as a quest log live through menus too, so they alone do not say that a game runs.
	// Before one was started, loaded or saved, an autosave would write an empty game over a real one.
	const bool bHasObjects = SlotObjects.Num() > 0 || LiveSaveables.ContainsByPredicate([](const FLiveSaveable& Saveable) { return Saveable.Target == EESaveTarget::Slot; });
	if (!bGameInProgress || !bHasObjects)
	{
		return false;
	}
	for (const TPair<FName, FESaveRecord>& Pair : ActiveData->Records)
	{
		if (!Pair.Value.World.IsEmpty())
		{
			return false;  // this game saves actors and the level has none: a menu or a loading level
		}
	}
	return true;
}

// As the game closes

void UESaveSubsystem::HandleGameEnding(UWorld& World)
{
	if (!bEnding && World.GetGameInstance() == GetGameInstance())
	{
		SaveForClosing();
		LeftWorld = &World;  // from here on its actors go, one after the other
		bEnding = true;
	}
}

void UESaveSubsystem::SaveForClosing()
{
	if (bClosing || !IsInGameThread())
	{
		return;
	}
	const TGuardValue<bool> ClosingGuard(bClosing, true);
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	// Before a game was started, loaded or saved, this would write a new game over the one that the player has yet to load.
	const bool bInGame = bGameInProgress && !bGameChanges && !bEnding && IsAutosaveLevel(World);
	const bool bRequested = !bGameChanges && RequestedSave.Ticker.IsValid();

	FinishWaitingSaves(/*bForClosing*/ true);
	if (bRequested)
	{
		SaveSlotNow(GetSlotToSave(), FString());
	}
	Unschedule(RequestedSave);
	Unschedule(RequestedProfileSave);  // the profile is saved below in any case
	const UESaveSettings* Settings = UESaveSettings::Get();
	if (bInGame && Settings->bSaveWhenGameCloses)
	{
		const FString SlotName = Settings->ClosingSlotName.IsEmpty() ? Settings->AutosaveSlotName : Settings->ClosingSlotName;
		if (IsValidSlotName(SlotName))
		{
			SaveSlotNow(SlotName, FString());
		}
		else
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("The game closes without a save: '%s' (ClosingSlotName) is not a valid slot name."), *SlotName);
		}
	}
	SaveProfileNow();
	FinishWrites();
	SendRestToSteamNow();
	if (bIndexWriteNeeded)
	{
		WriteIndexNow(SlotIndex, UserPrefix);
	}
	ClosedSlots.Reset();  // the game may still change something and save again
}
