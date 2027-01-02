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

bool UESaveSubsystem::IsTransferringState() const
{
	return bCapturingSlot || bCapturingWorld || !CapturingObjects.IsEmpty() || bInsideProfileSave
		|| bRestoringSlot || WorldRestore != nullptr;
}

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
	const TGuardValue<bool> Capturing(bCapturingSlot, true);
	Broadcast(ESaveMessages::Saving, SlotName, true, false);
	CaptureWorldState();

	FESaveSlotInfo& Info = ActiveData->Info;
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	if (!DisplayName.IsEmpty())
	{
		Info.DisplayName = DisplayName;
	}
	else if (Info.DisplayName.IsEmpty() || ActiveSlotName != SlotName || Info.SlotName != SlotName)
	{
		// The active save may carry another slot's name, such as the autosave's: keep the name this slot already has.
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
		Info.bHasThumbnail = true;
		NextThumbnail.Reset();
	}
	UnloadCapture.Reset();  // it remembers the place of its build, which writing the save may change
}

void UESaveSubsystem::UndoSlotCapture(FESaveSlotInfo& Before)
{
	FESaveSlotInfo& Info = ActiveData->Info;
	Before.Extra = MoveTemp(Info.Extra);
	if (NextThumbnail.IsEmpty() && Info.Thumbnail != Before.Thumbnail)
	{
		NextThumbnail = MoveTemp(Info.Thumbnail);
	}
	Info = MoveTemp(Before);
}

void UESaveSubsystem::ReportSaved(const FString& SlotName, const FEFResult& Result, const bool bSameGame)
{
	const TGuardValue<bool> Reporting(bReportingSlot, true);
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
	if (bSameGame)
	{
		TellSaved(EESaveTarget::Slot, Result.IsSuccess());
	}
	OnSlotSaved.Broadcast(SlotName, Result.IsSuccess());
	Broadcast(ESaveMessages::Saved, SlotName, Result.IsSuccess(), false);
	if (Result.IsSuccess())
	{
		NotifySlotsChanged(SlotName);
	}
}

void UESaveSubsystem::SelectSavedSlot(const FString& SlotName, const bool bAutosave)
{
	if (!bAutosave || GetSlotToSave() == SlotName)
	{
		ActiveSlotName = SlotName;
	}
	bGameInProgress = true;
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

	if (bDeinitialized)
	{
		// Another subsystem may still save during shutdown. There is no operation queue to wait for.
		Request->Complete(IsTransferringState() || bReportingSlot ? FEFResult::Cancelled(ESavePrivate::Source) : SaveSlotNow(SlotName, DisplayName));
		return;
	}
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	FOperation Operation;
	Operation.Description = FString::Printf(TEXT("Save %s"), *SlotName);
	Operation.ChangedSlot = SlotName;
	Operation.DisplayName = DisplayName;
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
	SavingGame = GameGeneration;
	SavingSlot = SlotName;
	SavingDisplayName = DisplayName;
	bSavingAutosave = Request.bAutosave;
	bStateTaken = false;
	// Which copy is the older one must be certain before it is written over.
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	RefreshSlotForWrite(SlotName, [WeakThis, SlotName, DisplayName, Request](bool bCurrent)
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->CaptureAndWrite(SlotName, DisplayName, Request, bCurrent);
		}
		else
		{
			Request.Complete(FEFResult::Cancelled(ESavePrivate::Source));
		}
	});
}

void UESaveSubsystem::CaptureAndWrite(const FString& SlotName, const FString& DisplayName, const FESaveWriteRequest& Request, bool bCurrent)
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
	if (!bCurrent)
	{
		FinishLater(FEFResult::Cancelled(ESavePrivate::Source), /*bReported*/ false);
		return;
	}
	FEFResult Problem = FEFResult::Success(ESavePrivate::Source);
	if (!CanSaveSlot(SlotName, Problem))
	{
		FinishLater(Problem, /*bReported*/ false);
		return;
	}

	const TSharedRef<FESaveSlotInfo> Before = MakeShared<FESaveSlotInfo>(ActiveData->Info);
	CaptureSlot(SlotName, DisplayName);
	WriteSlot(SlotName, *ActiveData, [WeakThis, SlotName, Request, Before, Selection = SlotSelection](const FESaveSlotWrite& Write)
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
		if (!Write.bWritten && This->ActiveData && This->ActiveData->Info.Revision == Write.Revision)
		{
			This->UndoSlotCapture(*Before);
		}
		// A later SaveNow or delete already owns this slot. Never send an obsolete copy to the cloud.
		if (This->bDeinitialized || !This->IsIndexUserCurrent() || !Write.bWritten || This->GetListedRevision(SlotName) != Write.Revision)
		{
			This->FinishSave(SlotName, Result, Request, /*bReported*/ false);
			return;
		}

		if (This->SlotSelection == Selection && This->SavingGame == This->GameGeneration)
		{
			This->SelectSavedSlot(SlotName, Request.bAutosave);
		}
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
	if (bDeinitialized)
	{
		return;
	}
	if (!bReported)
	{
		ReportSaved(SlotName, Result, SavingGame == GameGeneration);
	}
	if (Result.IsSuccess() && SavingGame == GameGeneration && CanSaveProfile() && CaptureProfile())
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
	if (IsTransferringState() || bReportingSlot)
	{
		const FEFResult Blocked = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Blocked, TEXT("SaveNow cannot run inside a save callback"));
		Request.Complete(Blocked);
		return Blocked;
	}
	if (IsValidSlotName(Slot))
	{
		FinishCurrentCapture();  // a pending lookup must not take a newer snapshot after this save
		FinishWaitingDeletes(Slot);  // previously requested deletes must not take this save away later
	}
	const FEFResult Result = SaveSlotNow(Slot, FString(), /*bAnswerWaiting*/ true);
	SaveProfileNow();
	Request.Complete(Result);
	return Result;
}

FEFResult UESaveSubsystem::SaveSlotNow(const FString& SlotName, const FString& DisplayName, const bool bAnswerWaiting, const bool bAutosave)
{
	if (!IsValidSlotName(SlotName))
	{
		return FEFResult::InvalidArgument(ESavePrivate::Source, FString::Printf(TEXT("'%s' is not a valid slot name"), *SlotName));
	}
	if (!IsIndexUserCurrent()) return FEFResult::Cancelled(ESavePrivate::Source);
	if (ClosedSlots.Contains(SlotName))
	{
		// The game is closing or going to the background, and nothing has changed since. It may still come back.
		if (!bAutosave)
		{
			++SlotSelection;
		}
		SelectSavedSlot(SlotName, bAutosave);
		return FEFResult::Success(ESavePrivate::Source);
	}
	// Slot events can enqueue work, including a delete or another save. Keep it behind this capture.
	const bool bOwnsQueue = !bOperationRunning;
	bOperationRunning = true;
	// Only the requests already waiting for this game can share this snapshot. Capture and completion
	// callbacks may enqueue more work, including a new request on the same delayed ticker.
	const uint64 DelayedBefore = RequestedSave.Serial;
	const bool bDelayed = bAnswerWaiting && !bGameChanges && RequestedSave.Ticker.IsValid() && GetSlotToSave() == SlotName;
	int32 Waiting = 0;
	FString Label = DisplayName;
	if (bAnswerWaiting && !bGameChanges)
	{
		for (const FOperation& Operation : PendingOperations)
		{
			if (Operation.bChangesGame)
			{
				break;
			}
			++Waiting;
			if (Operation.ChangedSlot == SlotName && !Operation.DisplayName.IsEmpty())
			{
				Label = Operation.DisplayName;
			}
		}
	}
	FEFResult Result = FEFResult::Success(ESavePrivate::Source);
	if (SlotIndex->BeingWritten.Contains(SlotName) && !FinishWrites())
	{
		Result = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::WriteFailed, TEXT("the earlier slot write did not finish"));
	}
	else
	{
		RefreshSlotForWrite(SlotName);
	}
	if (Result.IsSuccess() && CanSaveSlot(SlotName, Result))
	{
		FESaveSlotInfo Before = ActiveData->Info;
		CaptureSlot(SlotName, Label);
		Result = WriteSlotNow(SlotName, *ActiveData).GetResult();
		if (!Result.IsSuccess())
		{
			UndoSlotCapture(Before);
		}
	}
	TArray<TFunction<void(const FEFResult&)>> Answers;
	if (Result.IsSuccess())
	{
		if (!bAutosave)
		{
			++SlotSelection;  // an earlier save that is still being written no longer selects its slot
		}
		SelectSavedSlot(SlotName, bAutosave);
		if (bClosing)
		{
			ClosedSlots.Add(SlotName);
		}
		if (bDelayed && RequestedSave.Serial == DelayedBefore)
		{
			Unschedule(RequestedSave);
		}
		// Remove all matching entries before calling game code. Each original caller gets one answer.
		for (int32 Index = 0; Index < Waiting && PendingOperations.IsValidIndex(Index); )
		{
			FOperation& Operation = PendingOperations[Index];
			if (!Operation.bDeletes && Operation.ChangedSlot == SlotName && Operation.Cancel)
			{
				Answers.Add(MoveTemp(Operation.Cancel));
				PendingOperations.RemoveAt(Index);
				--Waiting;
			}
			else
			{
				++Index;
			}
		}
	}
	ReportSaved(SlotName, Result);
	for (const TFunction<void(const FEFResult&)>& Answer : Answers)
	{
		Answer(Result);
	}
	if (bOwnsQueue)
	{
		FinishOperation();
	}
	return Result;
}

void UESaveSubsystem::FinishCurrentCapture()
{
	if (!SavingSlot.IsEmpty() && !bStateTaken && !EarlyResult.IsSet())
	{
		bStateTaken = true;  // also covers a reset requested during the save's completion events
		EarlyResult = SaveSlotNow(SavingSlot, SavingDisplayName, /*bAnswerWaiting*/ false, bSavingAutosave);
	}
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

void UESaveSubsystem::FinishWaitingSaves(const EFinishFor Reason)
{
	// What stands behind a load, or behind a new level, is about another game than the one that is here now.
	bool bOtherGame = bGameChanges;
	FinishCurrentCapture();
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
		// A reset supersedes old loads and any slot capture intended for the game they would restore.
		// Independent profile, delete and cloud work still has to run.
		else if (Reason == EFinishFor::Background || (Reason == EFinishFor::NewGame && !Operation.bChangesGame &&
			(Operation.bDeletes || Operation.ChangedSlot.IsEmpty() || IsProfile(Operation.ChangedSlot))))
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
	++Requested.Serial;
	const float Delay = WithinSeconds < 0.f ? UESaveSettings::Get()->RequestSaveDelaySeconds : WithinSeconds;
	const float Wait = FMath::IsFinite(Delay) ? FMath::Max(0.f, Delay) : 0.f;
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

bool UESaveSubsystem::IsGameAboutToChange() const
{
	return bGameChanges || PendingOperations.ContainsByPredicate([](const FOperation& Op) { return Op.bChangesGame; });
}

bool UESaveSubsystem::TickRequestedSave(float DeltaTime)
{
	if (IsSavingBlocked() || IsGameAboutToChange())
	{
		return true;  // a successful load retires the request, a failed load leaves it for the same game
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
	Request->bAutosave = true;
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
			Request->Complete(This->IsAutosaveBlocked() ? FEFResult::Cancelled(ESavePrivate::Source)
				: This->SaveSlotNow(SlotName, FString(), /*bAnswerWaiting*/ false, /*bAutosave*/ true));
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
		++LiveSerial;
		bEnding = true;
	}
}

void UESaveSubsystem::SaveForClosing()
{
	if (!IsInGameThread() || bClosing || IsTransferringState() || bReportingSlot)
	{
		return;
	}
	const TGuardValue<bool> ClosingGuard(bClosing, true);
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	// Before a game was started, loaded or saved, this would write a new game over the one that the player has yet to load.
	const bool bInGame = bGameInProgress && !bGameChanges && !bEnding && IsAutosaveLevel(World);
	const bool bRequested = !bGameChanges && RequestedSave.Ticker.IsValid();

	FinishWaitingSaves(EFinishFor::Closing);
	if (bRequested)
	{
		SaveSlotNow(GetSlotToSave(), FString());
	}
	Unschedule(RequestedSave);
	Unschedule(RequestedProfileSave);  // the profile is saved below in any case
	if (bInGame)
	{
		SaveClosingSlot();
	}
	SaveProfileNow();
	bClosingIndexWritten = FinishWrites();
	if (bClosingIndexWritten)
	{
		SendRestToSteamNow();
		if (bIndexWriteNeeded)
		{
			bClosingIndexWritten = WriteIndexNow(SlotIndex, UserPrefix);
		}
	}
	ClosedSlots.Reset();  // the game may still change something and save again
}

void UESaveSubsystem::SaveClosingSlot()
{
	const UESaveSettings* Settings = UESaveSettings::Get();
	if (!Settings->bSaveWhenGameCloses)
	{
		return;
	}
	const FString SlotName = Settings->ClosingSlotName.IsEmpty() ? Settings->AutosaveSlotName : Settings->ClosingSlotName;
	if (IsValidSlotName(SlotName))
	{
		SaveSlotNow(SlotName, FString(), /*bAnswerWaiting*/ false, /*bAutosave*/ true);
	}
	else
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("The game closes, or goes to the background, without a save: '%s' (ClosingSlotName) is not a valid slot name."), *SlotName);
	}
}

// As the app goes to the background

void UESaveSubsystem::SaveForBackground()
{
	if (!IsInGameThread() || bClosing || bEnding || bDeinitialized || IsTransferringState() || bReportingSlot)
	{
		return;
	}
	const TGuardValue<bool> ClosingGuard(bClosing, true);
	// A request that comes while this captures the game may be too late for it, and then still has to wait.
	const uint64 LastRequest = RequestedSave.Serial;
	const uint64 LastProfileRequest = RequestedProfileSave.Serial;
	if (!IsSavingBlocked())  // otherwise the saves wait on: the app may come back, and the game unblock them
	{
		// A load may be about to read the slot that a save would write now. The player has left that game already, so what it
		// has not saved is left to the load, as ever: a successful one discards the request, a failed one keeps it.
		const bool bSameGame = !IsGameAboutToChange();
		const bool bRequested = bSameGame && RequestedSave.Ticker.IsValid();
		const bool bInGame = bSameGame && bGameInProgress && IsAutosaveLevel(GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr);
		FinishWaitingSaves(EFinishFor::Background);
		if (bRequested && SaveSlotNow(GetSlotToSave(), FString()).IsSuccess() && RequestedSave.Serial == LastRequest)
		{
			Unschedule(RequestedSave);
		}
		if (bInGame)
		{
			SaveClosingSlot();
		}
	}
	if (SaveProfileNow().IsSuccess() && RequestedProfileSave.Serial == LastProfileRequest)
	{
		Unschedule(RequestedProfileSave);
	}
	// Writes that are on their way may not get there any more, once the app is suspended.
	if (FinishWrites() && bIndexWriteNeeded)
	{
		WriteIndexNow(SlotIndex, UserPrefix);
	}
	ClosedSlots.Reset();
}
