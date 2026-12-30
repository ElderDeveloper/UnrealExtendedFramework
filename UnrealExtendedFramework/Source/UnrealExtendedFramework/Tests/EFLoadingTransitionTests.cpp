// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Systems/Loading/EFLoadingScreenSubsystem.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Package.h"
#include "Widgets/Layout/SBox.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLoadingTransitionTest, "UnrealExtendedFramework.LoadingScreen.TransitionLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLoadingTransitionTest::RunTest(const FString& Parameters)
{
	UEFLoadingScreenSettings* Settings = GetMutableDefault<UEFLoadingScreenSettings>();
	TGuardValue<bool> AutoShow(Settings->bShowAutomaticallyOnMapTravel, false);
	TGuardValue<bool> Streaming(Settings->bWaitForWorldPartitionBeforeHiding, false);
	TGuardValue<float> Timeout(Settings->WorldReadinessMaxWaitTime, 1.f);
	TGuardValue<float> Delay(Settings->HideDelayAfterWorldReady, 2.f);
	EFTest::FScopedGameInstance Game;
	UEFLoadingScreenSubsystem* Screen = Game.GetSubsystem<UEFLoadingScreenSubsystem>();
	UWorld* World = Game.GetWorld();
	FWorldContext* Context = World ? GEngine->GetWorldContextFromWorld(World) : nullptr;
	if (!TestNotNull(TEXT("loading subsystem"), Screen) || !TestNotNull(TEXT("world context"), Context))
	{
		return false;
	}
	World->InitializeActorsForPlay(FURL());
	const FString Map = World->GetOutermost()->GetName();
	const int64 Id = Screen->BeginLoadingTransition(FName(*Map));
	FEFLoadingTransition Snapshot;
	TestTrue(TEXT("empty asset batch is ready on return"), Id > 0 && Screen->FindLoadingTransition(Id, Snapshot)
		&& Snapshot.Phase == EEFLoadingPhase::ReadyForTravel && Snapshot.bAssetsPrepared && !Snapshot.SourceMap.IsEmpty());
	int32 Immediate = 0;
	Screen->WaitForLoadingTransition(Id, [&](const FEFResult& Result, const FEFLoadingTransition& Record)
	{
		if (Result.IsSuccess() && Record.TransitionId == Id) ++Immediate;
	}, true);
	TestEqual(TEXT("prepared observer immediately receives success"), Immediate, 1);

	Screen->ViewportLoadingScreenWidget = SNew(SBox);
	Screen->ShowViewportLoadingScreen();
	const int32 Hold = Screen->RequestTransitionHold(Id, TEXT("InventorySync"));
	const int64 Detached = Screen->WaitForLoadingTransition(Id, [&](const FEFResult& Result, const FEFLoadingTransition&)
	{
		if (Result.IsCancelled()) ++Immediate;
	});
	int32 Completions = 0;
	Screen->WaitForLoadingTransition(Id, [&](const FEFResult& Result, const FEFLoadingTransition& Record)
	{
		if (Record.TransitionId == Id && Result.IsSuccess() && Record.bWorldReady && !Record.bScreenVisible
			&& !Screen->WaitTickerHandle.IsValid() && !Screen->IsLoadingScreenVisible())
		{
			++Completions;
		}
	});
	TestTrue(TEXT("detach one observer only"), Screen->CancelLoadingWait(Detached) && !Screen->CancelLoadingWait(Detached));
	TestEqual(TEXT("observer cancelled once"), Immediate, 2);

	int32 FirstChecks = 0;
	int32 SecondChecks = 0;
	bool bAccept = false;
	const FDelegateHandle QueryA = Screen->RegisterReadinessQuery(FEFLoadingScreenReadinessQuery::CreateLambda(
		[&](const UWorld*) { ++FirstChecks; return bAccept; }), TEXT("Pool"));
	const FDelegateHandle QueryB = Screen->RegisterReadinessQuery(FEFLoadingScreenReadinessQuery::CreateLambda(
		[&](const UWorld*) { ++SecondChecks; return true; }), TEXT("Party"));

	Screen->HandlePreLoadMap(*Context, Map);
	TestTrue(TEXT("matching pre-load adopts manual id"), Screen->IsCurrent(Id)
		&& Screen->GetActiveLoadingTransition().Phase == EEFLoadingPhase::LoadingMap);
	Screen->HandlePostLoadMap(World);
	Snapshot = Screen->GetActiveLoadingTransition();
	TestTrue(TEXT("hold blocks both queries"), Snapshot.TransitionId == Id && Snapshot.Queries.Num() == 2
		&& Snapshot.Queries[0].State == EEFLoadingQueryState::NotEvaluated && FirstChecks == 0 && SecondChecks == 0);
	Screen->ReleaseLoadingScreenHold(Hold);
	const double Start = Screen->WaitStartedAtSeconds;
	Screen->PollWait(Start + 0.1);
	Snapshot = Screen->GetActiveLoadingTransition();
	TestTrue(TEXT("only the first veto ran and is named"), FirstChecks == 1 && SecondChecks == 0
		&& Snapshot.Queries.Num() == 2 && Snapshot.Queries[0].State == EEFLoadingQueryState::Blocked
		&& Snapshot.Queries[0].Name == FName(TEXT("Pool")) && Snapshot.Queries[1].State == EEFLoadingQueryState::NotEvaluated);
	bAccept = true;
	Screen->PollWait(Start + 0.2);
	Snapshot = Screen->GetActiveLoadingTransition();
	TestTrue(TEXT("world ready and visible during delay"), Snapshot.bWorldReady && Snapshot.bScreenVisible
		&& Snapshot.Phase == EEFLoadingPhase::Settling && Snapshot.Blockers.IsEmpty() && FirstChecks == 2 && SecondChecks == 1);
	TestFalse(TEXT("deadline cutting only the delay ends polling"), Screen->PollWait(Start + 1.0));
	TestEqual(TEXT("transition observer received success once after cleanup"), Completions, 1);
	Screen->UnregisterReadinessQuery(QueryA);
	Screen->UnregisterReadinessQuery(QueryB);
	Screen->WaitForLoadingTransition(Id, [&](const FEFResult& Result, const FEFLoadingTransition& Record)
	{
		if (Result.IsSuccess() && Record.Phase == EEFLoadingPhase::Finished) ++Completions;
	});
	TestEqual(TEXT("late subscriber receives cached result"), Completions, 2);

	const int64 Handoff = Screen->BeginLoadingTransition(FName(*Map));
	bool bNestedAccepted = false;
	int32 HandoffNotifications = 0;
	const FDelegateHandle Arriving = Screen->OnLoadingPhaseChangedNative.AddLambda([&](const FEFLoadingTransition& Event)
	{
		if (Event.TransitionId == Handoff && Event.Phase == EEFLoadingPhase::WaitingForWorld)
		{
			++HandoffNotifications;
			bNestedAccepted = Screen->CompleteLoadingTravel(Handoff);
		}
	});
	TestTrue(TEXT("manual arrival accepted"), Screen->CompleteLoadingTravel(Handoff));
	Screen->OnLoadingPhaseChangedNative.Remove(Arriving);
	TestTrue(TEXT("arrival listener cannot repeat the hand-off"), !bNestedAccepted && HandoffNotifications == 1
		&& Screen->IsCurrent(Handoff) && Screen->ActiveTransition.Phase == EEFLoadingPhase::Settling);
	Screen->CancelLoadingTransition(Handoff);

	const int64 Building = Screen->BeginLoadingTransition(TEXT("L_Building"));
	Screen->ActiveLoadingTip = FText::FromString(TEXT("Original"));
	int64 FromFactory = 0;
	bool bTipPreserved = false;
	Screen->SetWidgetFactory([&](UTexture2D*, const FText& Tip, bool) -> TSharedPtr<SWidget>
	{
		Screen->SetWidgetFactory({});
		FromFactory = Screen->BeginLoadingTransition(TEXT("L_Replacement"));
		bTipPreserved = Tip.ToString() == TEXT("Original");
		return nullptr;
	});
	Screen->CreateLoadingScreenWidget();
	TestTrue(TEXT("a factory can detach and supersede itself without writing into the next screen"),
		FromFactory > Building && Screen->IsCurrent(FromFactory) && bTipPreserved
		&& Screen->ActiveTransition.WidgetCreationSeconds == 0.0 && !Screen->DefaultViewportWidget.IsValid());
	Screen->CancelLoadingTransition(FromFactory);

	const int32 Preserved = Screen->RequestLoadingScreenHold(TEXT("External"));
	Screen->HideLoadingScreen();
	const int64 Old = Screen->BeginLoadingTransition(TEXT("L_Menu"));
	Screen->RequestTransitionHold(Old, TEXT("Owner"));
	const int64 NewId = Screen->BeginLoadingTransition(TEXT("L_Harbor"));
	TestTrue(TEXT("supersession removes only old owned holds"), NewId > Old && Screen->FindLoadingTransition(Old, Snapshot)
		&& Snapshot.Result.IsCancelled() && Screen->ActiveHolds.Num() == 1 && Screen->ActiveHolds.Contains(Preserved));
	TestTrue(TEXT("late callbacks cannot affect a retry"), !Screen->CancelLoadingTransition(Old)
		&& Screen->RequestTransitionHold(Old, TEXT("Late")) == 0 && !Screen->CompleteLoadingTravel(Old));
	Screen->ReleaseLoadingScreenHold(Preserved);
	TestFalse(TEXT("a different map is not a successful manual handoff"), Screen->CompleteLoadingTravel(NewId));
	Screen->HandlePreLoadMap(*Context, TEXT("L_Harbor"));
	Screen->RequestTransitionHold(NewId, TEXT("Travel"));
	TestTrue(TEXT("owner can leave a pending engine travel"), Screen->CancelLoadingTransition(NewId));
	Screen->HandlePostLoadMap(World);
	TestTrue(TEXT("late post cannot alter a cancelled result"), Screen->FindLoadingTransition(NewId, Snapshot)
		&& Snapshot.Result.IsCancelled() && !Screen->HasLoadingScreenHolds() && !Screen->WaitTickerHandle.IsValid());

	const int64 InPlace = Screen->BeginLoadingTransition(NAME_None);
	Screen->RequestTransitionHold(InPlace, TEXT("InventorySync"));
	TestTrue(TEXT("same-world handoff accepted"), Screen->CompleteLoadingTravel(InPlace));
	AddExpectedMessage(TEXT("readiness wait timed out"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	Screen->PollWait(Screen->WaitStartedAtSeconds + 1.0);
	TestTrue(TEXT("timeout history retains blocker and empty target"), Screen->FindLoadingTransition(InPlace, Snapshot)
		&& Snapshot.Result.IsTimedOut() && Snapshot.TargetMap.IsEmpty() && !Snapshot.Blockers.IsEmpty() && !Screen->HasLoadingScreenHolds());

	int64 Reentered = 0;
	const int64 Cancelled = Screen->BeginLoadingTransition(TEXT("L_Menu"));
	const FDelegateHandle Listener = Screen->OnLoadingTransitionFinishedNative.AddLambda([&](const FEFLoadingTransition& Done)
	{
		if (Done.TransitionId == Cancelled)
		{
			Reentered = Screen->BeginLoadingTransition(TEXT("L_Listener"));
			Screen->RequestTransitionHold(Reentered, TEXT("Listener"));
		}
	});
	Screen->BeginLoadingTransition(TEXT("L_Supersede"));
	Screen->OnLoadingTransitionFinishedNative.Remove(Listener);
	TestTrue(TEXT("reentrant listener keeps its new wait"), Reentered > Cancelled && Screen->IsCurrent(Reentered)
		&& Screen->HasLoadingScreenHolds() && Screen->WaitTickerHandle.IsValid());
	Screen->CancelLoadingTransition(Reentered);
	for (int32 Index = 0; Index < Screen->HistorySize; ++Index)
	{
		Screen->CancelLoadingTransition(Screen->BeginLoadingTransition(NAME_None));
	}
	int32 Unknown = 0;
	for (int64 Missing : {Id, int64(0), int64(99999)})
	{
		Screen->WaitForLoadingTransition(Missing, [&](const FEFResult& Result, const FEFLoadingTransition& Record)
		{
			if (Result.HasCode(EFResultCodes::InvalidArgument) && Record.TransitionId == Missing) ++Unknown;
		});
	}
	TestTrue(TEXT("evicted and invalid ids fail immediately"), Unknown == 3 && Screen->History.Num() == Screen->HistorySize
		&& Screen->PendingCalls.Num() == 0 && Screen->Waiters.IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
