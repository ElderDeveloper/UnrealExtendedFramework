// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Loading/EFLoadingScreenSubsystem.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "EFFrameworkMessages.h"
#endif

#include "Assets/EFAssetLoading.h"
#include "Assets/EFAssetLoadSubsystem.h"
#include "Engine/Font.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Systems/Loading/Widget/SEFLoadingScreenWidget.h"

#define LOCTEXT_NAMESPACE "EFLoadingTransitions"

namespace EFLoadingTransitions
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	static void Publish(const UEFLoadingScreenSubsystem* Source, FGameplayTag Channel, const FEFLoadingTransition& Snapshot)
	{
		if (auto* Bus = UEFMessageSubsystem::Get(Source))
		{
			FEFLoadingMessage Message;
			Message.TransitionId = Snapshot.TransitionId;
			Message.Phase = Snapshot.Phase;
			Message.bScreenVisible = Snapshot.bScreenVisible;
			if (Snapshot.Phase == EEFLoadingPhase::Finished)
			{
				Message.bSucceeded = Snapshot.Result.IsSuccess();
				Message.bCancelled = Snapshot.Result.IsCancelled();
			}
			Bus->PublishFrom(Source, Channel, Message);
		}
	}
#endif

	FText PhaseText(EEFLoadingPhase Phase)
	{
		switch (Phase)
		{
		case EEFLoadingPhase::Preparing: return LOCTEXT("Preparing", "Preparing resources");
		case EEFLoadingPhase::ReadyForTravel: return LOCTEXT("ReadyForTravel", "Preparing to travel");
		case EEFLoadingPhase::LoadingMap: return LOCTEXT("LoadingMap", "Loading map");
		case EEFLoadingPhase::WaitingForHolds: return LOCTEXT("WaitingForHolds", "Waiting for game data");
		case EEFLoadingPhase::WaitingForWorld: return LOCTEXT("WaitingForWorld", "Preparing the world");
		case EEFLoadingPhase::Settling: return LOCTEXT("Settling", "Ready");
		default: return FText::GetEmpty();
		}
	}

	bool ValidAssetPath(const FSoftObjectPath& Path)
	{
		return Path.IsValid() && FPackageName::IsValidLongPackageName(Path.GetLongPackageName(), true);
	}
}

FString UEFLoadingScreenSubsystem::MapPackage(FString Map)
{
	int32 Options;
	if (Map.FindChar(TEXT('?'), Options))
	{
		Map.LeftInline(Options);
	}
	return UWorld::RemovePIEPrefix(FPackageName::ObjectPathToPackageName(Map));
}

bool UEFLoadingScreenSubsystem::MatchesMap(const FString& Expected, const FString& Actual)
{
	const FString Package = MapPackage(Actual);
	return Expected.Equals(Package, ESearchCase::IgnoreCase)
		|| (FPackageName::IsShortPackageName(Expected)
			&& Expected.Equals(FPackageName::GetShortName(Package), ESearchCase::IgnoreCase));
}

FEFLoadingTransition UEFLoadingScreenSubsystem::GetActiveLoadingTransition() const
{
	FEFLoadingTransition Copy = ActiveTransition;
	Copy.bScreenVisible = IsLoadingScreenVisible();
	return Copy;
}

bool UEFLoadingScreenSubsystem::FindLoadingTransition(int64 TransitionId, FEFLoadingTransition& Transition) const
{
	if (IsCurrent(TransitionId))
	{
		Transition = GetActiveLoadingTransition();
		return true;
	}
	if (const FEFLoadingTransition* Prior = History.FindByPredicate(
		[TransitionId](const FEFLoadingTransition& Item) { return Item.TransitionId == TransitionId; }))
	{
		Transition = *Prior;
		return true;
	}
	Transition = FEFLoadingTransition();
	return false;
}

int64 UEFLoadingScreenSubsystem::WaitForLoadingTransition(int64 TransitionId, FLoadingCallback Callback, bool bPreparationOnly)
{
	const int64 CallId = PendingCalls.Add(MoveTemp(Callback));
	FEFLoadingTransition Snapshot;
	if (!FindLoadingTransition(TransitionId, Snapshot))
	{
		Snapshot.TransitionId = TransitionId;
		const FEFResult Error = FEFResult::InvalidArgument(TEXT("Loading"),
			FString::Printf(TEXT("Unknown or expired loading transition %lld in this game instance."), TransitionId));
		PendingCalls.Complete(CallId, Error, Snapshot);
	}
	else if (Snapshot.Phase == EEFLoadingPhase::Finished)
	{
		PendingCalls.Complete(CallId, Snapshot.Result, Snapshot);
	}
	else if (bPreparationOnly && Snapshot.bAssetsPrepared)
	{
		PendingCalls.Complete(CallId, FEFResult::Success(TEXT("Loading")), Snapshot);
	}
	else if (PendingCalls.Contains(CallId))
	{
		Waiters.Add(CallId, FWaiter{TransitionId, bPreparationOnly});
	}
	return CallId;
}

bool UEFLoadingScreenSubsystem::CancelLoadingWait(int64 CallId)
{
	FWaiter Waiter;
	if (!Waiters.RemoveAndCopyValue(CallId, Waiter))
	{
		return false;
	}
	FEFLoadingTransition Snapshot;
	FindLoadingTransition(Waiter.TransitionId, Snapshot);
	Snapshot.TransitionId = Waiter.TransitionId;
	return PendingCalls.Complete(CallId, FEFResult::Cancelled(TEXT("Loading")), Snapshot);
}

void UEFLoadingScreenSubsystem::CompleteWaiters(const FEFLoadingTransition& Snapshot, bool bPreparationOnly)
{
	// Remove one at a time: a callback may cancel its sibling, start a new transition or bind a new waiter.
	TArray<int64> Calls;
	for (const TPair<int64, FWaiter>& Pair : Waiters)
	{
		if (Pair.Value.TransitionId == Snapshot.TransitionId && (!bPreparationOnly || Pair.Value.bPreparationOnly))
		{
			Calls.Add(Pair.Key);
		}
	}
	const FEFResult Outcome = bPreparationOnly ? FEFResult::Success(TEXT("Loading")) : Snapshot.Result;
	for (int64 CallId : Calls)
	{
		if (Waiters.Remove(CallId))
		{
			PendingCalls.Complete(CallId, Outcome, Snapshot);
		}
	}
}

void UEFLoadingScreenSubsystem::StartImplicitTransition()
{
	if (ActiveTransition.TransitionId || bShuttingDown)
	{
		return;
	}
	ActiveTransition.TransitionId = ++LastTransitionId;
	ActiveTransition.StartedAtSeconds = FPlatformTime::Seconds();
	ActiveTransition.bAssetsPrepared = true;
	if (const UWorld* World = GetWorld())
	{
		ActiveTransition.SourceMap = MapPackage(World->GetOutermost()->GetName());
	}
}

int64 UEFLoadingScreenSubsystem::BeginLoadingTransition(FName TargetMap, UEFLoadingTransitionProfile* Profile)
{
	return StartTransition(TargetMap, Profile, false);
}

int64 UEFLoadingScreenSubsystem::OpenLoadingLevel(FName TargetMap, UEFLoadingTransitionProfile* Profile)
{
	return StartTransition(TargetMap, Profile, true);
}

int64 UEFLoadingScreenSubsystem::StartTransition(FName TargetMap, UEFLoadingTransitionProfile* Profile, bool bOpenLevel)
{
	if (bShuttingDown)
	{
		return 0;
	}

	if (ActiveTransition.TransitionId)
	{
		const int64 Previous = LastTransitionId;
		FinishTransition(FEFResult::Cancelled(TEXT("Loading")));
		if (Previous != LastTransitionId || bShuttingDown)
		{
			// A listener already started the next transition. Never overwrite its presentation.
			return 0;
		}
	}

	StartImplicitTransition();
	const int64 Id = ActiveTransition.TransitionId;
	bExplicitTransition = true;
	bOpenWhenPrepared = bOpenLevel;
	ActiveProfile = Profile;
	ActiveTransition.bAssetsPrepared = false;
	if (!TargetMap.IsNone())
	{
		ActiveTransition.TargetMap = MapPackage(TargetMap.ToString());
	}
	if (bOpenLevel && (!GetWorld() || GetWorld()->GetNetMode() != NM_Standalone
		|| !FPackageName::IsValidLongPackageName(ActiveTransition.TargetMap, true)))
	{
		FinishTransition(FEFResult::InvalidArgument(TEXT("Loading"),
			TEXT("Open Loading Level requires a standalone world and a long map package name.")));
		return Id;
	}

	StartPolling(EWaitPhase::Preparation);
	SetPhase(EEFLoadingPhase::Preparing);
	if (IsCurrent(Id))
	{
		PrepareTransitionAssets(Id);
	}
	return Id;
}

void UEFLoadingScreenSubsystem::PrepareTransitionAssets(int64 Id)
{
	const bool bTracked = ActiveProfile && ActiveProfile->bUseTrackedAssetLoading;
	TSet<FSoftObjectPath> Seen;
	if (ActiveProfile)
	{
		for (int32 Index = 0; Index < ActiveProfile->RequiredAssets.Num(); ++Index)
		{
			const FSoftObjectPath Path = ActiveProfile->RequiredAssets[Index].ToSoftObjectPath();
			if (!EFLoadingTransitions::ValidAssetPath(Path)
				|| (bTracked && (Path.GetAssetPath().GetAssetName().IsNone() || Path.IsSubobject()
					|| !FPackageName::IsValidObjectPath(Path.ToString()))))
			{
				ActiveTransition.Blockers = { Path.ToString() };
				FinishTransition(FEFResult::InvalidArgument(TEXT("Loading"),
					FString::Printf(TEXT("Invalid required asset at index %d (%s)."), Index, *Path.ToString())));
				return;
			}
			if (!Seen.Contains(Path))
			{
				Seen.Add(Path);
				RequiredPaths.Add(Path);
			}
		}
		// Lanes control scheduling, not admission. Claim any remaining capacity
		// for the travel gate before optional visuals can occupy it.
		if (bTracked && !RequiredPaths.IsEmpty())
		{
			StartTrackedGroup(Id, RequiredPaths, true);
			if (!IsCurrent(Id)) return;
		}
		if (CanPresent())
		{
			TArray<FSoftObjectPath> Visuals;
			auto AddVisual = [&](const FSoftObjectPath& Path)
			{
				if (!Seen.Contains(Path) && EFLoadingTransitions::ValidAssetPath(Path))
				{
					Seen.Add(Path);
					Visuals.Add(Path);
				}
			};
			for (const TSoftObjectPtr<UObject>& Asset : ActiveProfile->OptionalVisuals)
			{
				AddVisual(Asset.ToSoftObjectPath());
			}
			AddVisual(ActiveProfile->LoadingTipFont.ToSoftObjectPath());
			if (!ActiveProfile->bHighContrast)
			{
				AddVisual(ActiveProfile->BackgroundImage.ToSoftObjectPath());
				if (!ActiveProfile->bReduceMotion)
				{
					for (const FEFLoadingScreenMaterialLayer& Layer : ActiveProfile->MaterialLayers)
					{
						AddVisual(Layer.Material.ToSoftObjectPath());
					}
				}
			}
			if (bTracked)
			{
				if (!Visuals.IsEmpty()) StartTrackedGroup(Id, Visuals, false);
				if (!IsCurrent(Id)) return;
			}
			else
			{
				TSharedPtr<FStreamableHandle> Visual = EFAssets::Preload(MoveTemp(Visuals));
				if (!IsCurrent(Id)) return;
				VisualHandle = MoveTemp(Visual);
			}
		}
	}

	// Preserve inline readiness even though the tracked loader always defers delivery.
	// A preparation listener can replace this transition before returning.
	if (RequiredPaths.IsEmpty())
	{
		RequiredAssetsLoaded(Id);
		return;
	}
	if (!bTracked)
	{
		const TWeakObjectPtr<UEFLoadingScreenSubsystem> WeakThis(this);
		TSharedPtr<FStreamableHandle> Handle = EFAssets::Preload(RequiredPaths, [WeakThis, Id]()
		{
			if (UEFLoadingScreenSubsystem* Screen = WeakThis.Get())
			{
				Screen->RequiredAssetsLoaded(Id);
			}
		});
		if (!IsCurrent(Id)) return;
		RequiredHandle = MoveTemp(Handle);
		if (!RequiredHandle && !ActiveTransition.bAssetsPrepared)
		{
			RequiredAssetsLoaded(Id);
			return;
		}
	}
	if (IsCurrent(Id) && !ActiveTransition.bAssetsPrepared && IsFastPresentation() && CanPresent()
		&& GetGameInstance()->GetGameViewportClient())
	{
		PrepareLoadingSession();
		if (IsCurrent(Id)) ShowViewportLoadingScreen();
		if (IsCurrent(Id))
		{
			SetPhase(EEFLoadingPhase::Preparing);
		}
	}
}

void UEFLoadingScreenSubsystem::FTrackedAssetGroup::Retire() const
{
	if (UEFAssetLoadSubsystem* Assets = Loader.Get())
	{
		if (Request.IsValid()) Assets->CancelRequest(Request);
		if (Lease.IsValid()) Assets->ReleaseLease(Lease);
	}
}

void UEFLoadingScreenSubsystem::StartTrackedGroup(int64 Id, const TArray<FSoftObjectPath>& Paths, bool bRequired)
{
	UEFAssetLoadSubsystem* Assets = GetGameInstance()->GetSubsystem<UEFAssetLoadSubsystem>();
	if (!Assets)
	{
		if (bRequired) FinishTransition(FEFResult::NotAvailable(TEXT("Loading"), TEXT("Asset loader")));
		return;
	}

	TArray<FEFAssetItem> Items;
	Items.Reserve(Paths.Num());
	for (const FSoftObjectPath& Path : Paths)
	{
		FEFAssetItem& Item = Items.AddDefaulted_GetRef();
		Item.Path = Path;
		Item.bRequired = bRequired;
	}
	FEFAssetRequestOptions Options;
	Options.Group = bRequired ? TEXT("Loading.Required") : TEXT("Loading.Visuals");
	Options.Scope = EEFAssetLoadScope::GameInstance;
	Options.Lane = bRequired ? EEFAssetLoadLane::Critical : EEFAssetLoadLane::Background;
	Options.TransitionId = Id;
	const TWeakObjectPtr<UEFLoadingScreenSubsystem> WeakThis(this);
	const TWeakObjectPtr<UEFAssetLoadSubsystem> WeakLoader(Assets);
	const FEFAssetRequestId Request = Assets->RequestAssets(this, Items, Options,
		[WeakThis, WeakLoader, Id, bRequired](const FEFAssetBatchResult& Batch)
		{
			UEFLoadingScreenSubsystem* Screen = WeakThis.Get();
			if (Screen && Screen->IsCurrent(Id))
			{
				FTrackedAssetGroup& Group = bRequired ? Screen->TrackedRequired : Screen->TrackedVisuals;
				if (Group.Request == Batch.RequestId)
				{
					Group.Request = {};
					Group.Lease = Batch.Lease;
					if (bRequired) Screen->RequiredAssetsLoaded(Id, &Batch);
					return;
				}
			}
			if (Batch.Lease.IsValid() && WeakLoader.IsValid()) WeakLoader->ReleaseLease(Batch.Lease);
		});
	if (!IsCurrent(Id))
	{
		if (Request.IsValid() && WeakLoader.IsValid()) WeakLoader->CancelRequest(Request);
		return;
	}
	if (!Request.IsValid())
	{
		if (bRequired) FinishTransition(FEFResult::NotAvailable(TEXT("Loading"), TEXT("Asset request")));
		return;
	}
	FTrackedAssetGroup& Group = bRequired ? TrackedRequired : TrackedVisuals;
	Group.Loader = WeakLoader;
	Group.Request = Request;
}

void UEFLoadingScreenSubsystem::RequiredAssetsLoaded(int64 Id, const FEFAssetBatchResult* Batch)
{
	if (!IsCurrent(Id) || ActiveTransition.bAssetsPrepared)
	{
		return;
	}
	ActiveTransition.PreparationSeconds = FPlatformTime::Seconds() - ActiveTransition.StartedAtSeconds;
	if (Batch && Batch->Result.IsCancelled())
	{
		FinishTransition(FEFResult::Cancelled(TEXT("Loading")));
		return;
	}
	for (int32 Index = 0; Index < RequiredPaths.Num(); ++Index)
	{
		const FSoftObjectPath& Path = RequiredPaths[Index];
		if ((Batch && (!Batch->Items.IsValidIndex(Index) || !Batch->Items[Index].Result.IsSuccess()))
			|| !IsValid(Path.ResolveObject()))
		{
			ActiveTransition.Blockers = { Path.ToString() };
			if (Batch)
			{
				const FEFResult& Reason = Batch->Items.IsValidIndex(Index) ? Batch->Items[Index].Result : Batch->Result;
				if (Reason.HasCode(EFResultCodes::NotAvailable) || Reason.IsTimedOut())
				{
					// A saturated queue or missing handle says nothing about the file.
					FinishTransition(FEFResult::Failure(TEXT("Loading"), Reason.Code, Reason.Message, Reason.bRetryable));
					return;
				}
			}
			FinishTransition(FEFResult::Failure(TEXT("Loading"), TEXT("MissingRequiredAsset"),
				FString::Printf(TEXT("Required asset could not be loaded: %s"), *Path.ToString())));
			return;
		}
	}
	ActiveTransition.bAssetsPrepared = true;
	if (CanPresent() && GetGameInstance()->GetGameViewportClient() && !bLoadingScreenRequested)
	{
		PrepareLoadingSession();
		if (IsCurrent(Id)) ShowViewportLoadingScreen();
	}
	if (IsCurrent(Id) && WaitPhase == EWaitPhase::Preparation)
	{
		PreparedAtSeconds = FPlatformTime::Seconds();
		SetPhase(ActiveTransition.TargetMap.IsEmpty() ? EEFLoadingPhase::WaitingForWorld : EEFLoadingPhase::ReadyForTravel);
	}
	if (IsCurrent(Id))
	{
		const FEFLoadingTransition Snapshot = GetActiveLoadingTransition();
		CompleteWaiters(Snapshot, true);
	}
}

bool UEFLoadingScreenSubsystem::PollPreparation(double Now)
{
	const int64 Id = ActiveTransition.TransitionId;
	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (ActiveTransition.bAssetsPrepared)
	{
		if (ActiveTransition.TargetMap.IsEmpty())
		{
			BeginWorldReadinessWait(GetWorld());
			return false;
		}
		if (bOpenWhenPrepared && Now - PreparedAtSeconds >= GetMapTravelDelay())
		{
			if (!GetWorld() || GetWorld()->GetNetMode() != NM_Standalone
				|| !FPackageName::DoesPackageExist(ActiveTransition.TargetMap))
			{
				FinishTransition(FEFResult::Failure(TEXT("Loading"), TEXT("TravelFailed"),
					TEXT("The standalone destination is not available.")));
				return false;
			}
			ClearPolling();
			bOpenWhenPrepared = false;
			bAwaitingPostLoadMap = true;
			bOtherInstanceFailedDuringTravel = false;
			SetPhase(EEFLoadingPhase::LoadingMap);
			// A phase listener may have performed the hand-off, even while the same id remains active.
			if (IsCurrent(Id) && bAwaitingPostLoadMap && MapStartedAtSeconds < 0.0)
			{
				bOpenDispatched = true;
				UGameplayStatics::OpenLevel(GetWorld(), FName(*ActiveTransition.TargetMap));
			}
			return false;
		}
	}
	const float Timeout = Settings->WorldReadinessMaxWaitTime;
	if (Timeout > 0.f && Now - WaitStartedAtSeconds >= Timeout)
	{
		ActiveTransition.Blockers = { ActiveTransition.bAssetsPrepared ? TEXT("travel not started") : TEXT("required assets") };
		AppendHoldReasons(ActiveTransition.Blockers);
		FinishTransition(FEFResult::TimedOut(TEXT("Loading"), Timeout));
		return false;
	}
	return true;
}

bool UEFLoadingScreenSubsystem::CompleteLoadingTravel(int64 TransitionId)
{
	UWorld* World = GetWorld();
	if (!IsCurrent(TransitionId) || HandlingPostLoadId == TransitionId || !World || !ActiveTransition.bAssetsPrepared
		|| (WaitPhase != EWaitPhase::Preparation && !bAwaitingPostLoadMap)
		|| (!ActiveTransition.TargetMap.IsEmpty() && !MatchesMap(ActiveTransition.TargetMap, World->GetOutermost()->GetName())))
	{
		return false;
	}
	bAwaitingPostLoadMap = true;
	UE_LOG(LogEFLoadingScreen, Verbose, TEXT("Loading screen: transition %lld manually handed off to the current world."), TransitionId);
	HandlePostLoadMap(World);
	return true;
}

bool UEFLoadingScreenSubsystem::CancelLoadingTransition(int64 TransitionId)
{
	if (!IsCurrent(TransitionId))
	{
		return false;
	}
	FinishTransition(FEFResult::Cancelled(TEXT("Loading")));
	return true;
}

int32 UEFLoadingScreenSubsystem::RequestTransitionHold(int64 TransitionId, FName Reason)
{
	return IsCurrent(TransitionId) ? RequestLoadingScreenHold(Reason) : 0;
}

void UEFLoadingScreenSubsystem::SetPhase(EEFLoadingPhase Phase)
{
	if (!ActiveTransition.TransitionId)
	{
		return;
	}
	const bool bVisible = IsLoadingScreenVisible();
	if (ActiveTransition.Phase == Phase && ActiveTransition.bScreenVisible == bVisible)
	{
		return;
	}
	ActiveTransition.bScreenVisible = bVisible;
	ActiveTransition.Phase = Phase;
	ActiveTransition.ProgressText = EFLoadingTransitions::PhaseText(Phase);
	if (TSharedPtr<SEFLoadingScreenWidget> Widget = DefaultViewportWidget.Pin())
	{
		Widget->SetProgressText(ActiveTransition.ProgressText);
	}
	const FEFLoadingTransition Snapshot = ActiveTransition;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFLoadingTransitions::Publish(this, EFFrameworkMessages::LoadingPhaseChanged, Snapshot);
	if (!IsCurrent(Snapshot.TransitionId) || ActiveTransition.Phase != Phase
		|| ActiveTransition.bScreenVisible != Snapshot.bScreenVisible) return;
#endif
	OnLoadingPhaseChangedNative.Broadcast(Snapshot);
	if (IsCurrent(Snapshot.TransitionId) && ActiveTransition.Phase == Phase
		&& ActiveTransition.bScreenVisible == Snapshot.bScreenVisible)
	{
		OnLoadingPhaseChanged.Broadcast(Snapshot);
	}
}

void UEFLoadingScreenSubsystem::SetReadiness(bool bReady, TArray<FString> Blockers, TArray<FEFLoadingQueryCheck> Checks)
{
	ActiveTransition.bWorldReady = bReady;
	ActiveTransition.Blockers = MoveTemp(Blockers);
	ActiveTransition.Queries = MoveTemp(Checks);
	SetPhase(bReady ? EEFLoadingPhase::Settling :
		(WaitPhase == EWaitPhase::Holds ? EEFLoadingPhase::WaitingForHolds : EEFLoadingPhase::WaitingForWorld));
}

void UEFLoadingScreenSubsystem::FinishTransition(const FEFResult& Result, bool bKeepHolds)
{
	FEFLoadingTransition Done = MoveTemp(ActiveTransition);
	ActiveTransition = FEFLoadingTransition();
	Done.FinishedAtSeconds = FPlatformTime::Seconds();
	if (MapStartedAtSeconds >= 0.0)
	{
		Done.MapLoadingSeconds = Done.FinishedAtSeconds - MapStartedAtSeconds;
	}
	MapStartedAtSeconds = -1.0;
	if (bOpenDispatched && Result.IsCancelled())
	{
		DetachedOpenTarget = Done.TargetMap;
	}
	bExplicitTransition = false;
	bOpenWhenPrepared = false;
	bOpenDispatched = false;
	bAwaitingPostLoadMap = false;
	if (!bKeepHolds)
	{
		for (auto It = HoldOwners.CreateIterator(); It; ++It)
		{
			if (It.Value() == Done.TransitionId)
			{
				ActiveHolds.Remove(It.Key());
				It.RemoveCurrent();
			}
		}
	}
	ActiveProfile = nullptr;
	RequiredPaths.Reset();
	RequiredHandle.Reset();
	VisualHandle.Reset();
	// StopPresentation can run project code. Retire only the groups we detached.
	const FTrackedAssetGroup OldRequired = TrackedRequired;
	const FTrackedAssetGroup OldVisuals = TrackedVisuals;
	TrackedRequired = {};
	TrackedVisuals = {};
	StopPresentation();
	OldRequired.Retire();
	OldVisuals.Retire();

	if (!Done.TransitionId)
	{
		return;
	}
	Done.bScreenVisible = false;
	Done.Phase = EEFLoadingPhase::Finished;
	Done.ProgressText = FText::GetEmpty();
	Done.Result = Result;
	if (History.Num() >= HistorySize)
	{
		History.RemoveAt(0);
	}
	History.Add(Done);

	// No writes to current state after this point. Any of these listeners may start the next map.
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFLoadingTransitions::Publish(this, EFFrameworkMessages::LoadingPhaseChanged, Done);
	EFLoadingTransitions::Publish(this, EFFrameworkMessages::LoadingFinished, Done);
#endif
	OnLoadingPhaseChangedNative.Broadcast(Done);
	OnLoadingPhaseChanged.Broadcast(Done);
	OnLoadingTransitionFinishedNative.Broadcast(Done);
	OnLoadingTransitionFinished.Broadcast(Done);
	CompleteWaiters(Done, false);
}

#undef LOCTEXT_NAMESPACE
