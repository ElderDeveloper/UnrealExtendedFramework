// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Systems/Loading/Data/EFLoadingScreenSettings.h"
#include "Systems/Loading/EFLoadingScreenSubsystem.h"
#include "Testing/EFTestHelpers.h"
#include "Widgets/Layout/SBox.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLoadingScreenWaitTest, "UnrealExtendedFramework.LoadingScreen.HoldsAndReadiness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLoadingScreenWaitTest::RunTest(const FString& Parameters)
{
	UEFLoadingScreenSettings* Settings = GetMutableDefault<UEFLoadingScreenSettings>();
	TGuardValue<float> Timeout(Settings->WorldReadinessMaxWaitTime, 1.f);
	TGuardValue<float> Interval(Settings->WorldReadinessPollInterval, 0.1f);
	TGuardValue<float> Delay(Settings->HideDelayAfterWorldReady, 0.f);
	TGuardValue<bool> AutoShow(Settings->bShowAutomaticallyOnMapTravel, false);
	TGuardValue<bool> Streaming(Settings->bWaitForWorldPartitionBeforeHiding, false);

	EFTest::FScopedGameInstance Game;
	UEFLoadingScreenSubsystem* Screen = Game.GetSubsystem<UEFLoadingScreenSubsystem>();
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("game has a loading screen"), Screen) || !TestNotNull(TEXT("game has a world"), World))
	{
		return false;
	}
	World->InitializeActorsForPlay(FURL());
	if (!TestTrue(TEXT("the world starts ready"), Screen->IsWorldReadyToHideLoadingScreen(World)))
	{
		return false;
	}

	// The test game has no viewport. Stand in for an attached overlay without touching the
	// editor's MoviePlayer. Drive the actual poll with real-time timestamps, never world timers.
	using EPhase = UEFLoadingScreenSubsystem::EWaitPhase;
	const auto AttachOverlay = [Screen]()
	{
		Screen->ViewportLoadingScreenWidget = SNew(SBox);
		Screen->ShowViewportLoadingScreen();
		Screen->EnsureHoldWait();
	};
	const auto IsIdle = [Screen]()
	{
		return Screen->WaitPhase == EPhase::Idle && !Screen->WaitTickerHandle.IsValid();
	};

	const int32 Early = Screen->RequestLoadingScreenHold(TEXT("Boot"));
	TestFalse(TEXT("no viewport means no visible timer"), Screen->IsLoadingScreenVisible());
	TestTrue(TEXT("no ticker without a viewport"), IsIdle());
	TestFalse(TEXT("the invisible hold still vetoes readiness"), Screen->IsWorldReadyToHideLoadingScreen(World));
	Screen->ReleaseLoadingScreenHold(Early);

	AttachOverlay();
	TestTrue(TEXT("a manual overlay alone has no timer"), IsIdle());
	const int32 First = Screen->RequestLoadingScreenHold(TEXT("InventorySync"));
	TestTrue(TEXT("a hold on an existing overlay starts the ticker"),
		Screen->WaitPhase == EPhase::Holds && Screen->WaitTickerHandle.IsValid() && Screen->IsLoadingScreenVisible());
	const double Start = Screen->WaitStartedAtSeconds;
	TestTrue(TEXT("a standalone hold reports its own timeout origin"),
		Screen->GetActiveLoadingTransition().ReadinessStartedAtSeconds == Start && Start > 0.0);
	TestTrue(TEXT("still waiting after 0.6 s"), Screen->PollWait(Start + 0.6));
	const int32 Second = Screen->RequestLoadingScreenHold(TEXT("ProfileReady"));
	Screen->ReleaseLoadingScreenHold(First);
	Screen->EnsureHoldWait();
	TestTrue(TEXT("another hold and a partial release preserve the start"), Screen->WaitStartedAtSeconds == Start);
	TestTrue(TEXT("no early timeout"), Screen->PollWait(Start + 0.999));
	AddExpectedMessage(TEXT("hold wait timed out"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("timeout wins at the deadline"), Screen->PollWait(Start + 1.0));
	TestTrue(TEXT("timeout cleared the ticker, overlay and holds"),
		IsIdle() && !Screen->IsLoadingScreenVisible() && !Screen->HasLoadingScreenHolds());

	AttachOverlay();
	const int32 Third = Screen->RequestLoadingScreenHold(TEXT("Retry"));
	Screen->ReleaseLoadingScreenHold(Second);
	TestTrue(TEXT("late release cannot remove the retry"), Screen->HasLoadingScreenHolds());
	// Release processed before the deadline poll must close immediately, with no timeout warning.
	const double Deadline = Screen->WaitStartedAtSeconds + 1.0;
	Screen->ReleaseLoadingScreenHold(Third);
	TestTrue(TEXT("last release closes immediately on a ready world"), IsIdle() && !Screen->IsLoadingScreenVisible());
	TestFalse(TEXT("the deadline poll has no further work"), Screen->PollWait(Deadline));
	Screen->ReleaseLoadingScreenHold(Third);

	AttachOverlay();
	const int32 Retained = Screen->RequestLoadingScreenHold(TEXT("ManualHide"));
	Screen->HideAllLoadingScreens();
	TestTrue(TEXT("manual hide keeps holds without polling"), IsIdle() && Screen->HasLoadingScreenHolds());
	AttachOverlay();
	{
		TGuardValue<float> Unlimited(Settings->WorldReadinessMaxWaitTime, 0.f);
		TestTrue(TEXT("zero disables the timeout after reshow"), Screen->PollWait(Screen->WaitStartedAtSeconds + 3600.0));
	}
	Screen->ReleaseLoadingScreenHold(Retained);
	TestTrue(TEXT("unlimited hold still releases"), IsIdle());

	// PreLoadMap owns the hand-off even with automatic display disabled.
	FWorldContext* Context = GEngine->GetWorldContextFromWorld(World);
	if (!TestNotNull(TEXT("standalone world has a travel context"), Context))
	{
		return false;
	}
	AttachOverlay();
	Screen->RequestLoadingScreenHold(TEXT("InventorySync"));
	Screen->HandlePreLoadMap(*Context, TEXT("L_Harbor"));
	TestTrue(TEXT("travel suspends the hold deadline"), IsIdle() && Screen->HasLoadingScreenHolds());
	TestTrue(TEXT("the hold deadline is not reused during travel"),
		Screen->GetActiveLoadingTransition().ReadinessStartedAtSeconds == 0.0);
	const int32 DuringTravel = Screen->RequestLoadingScreenHold(TEXT("Travel"));
	TestTrue(TEXT("a second request during travel cannot arm a timer"), IsIdle());
	Screen->HandlePostLoadMap(World);
	TestTrue(TEXT("the map starts one world wait"), Screen->WaitPhase == EPhase::World && Screen->WaitTickerHandle.IsValid());
	const double LoadedAt = Screen->WaitStartedAtSeconds;
	const int64 TravelId = Screen->GetActiveLoadingTransition().TransitionId;
	Screen->ReleaseLoadingScreenHold(DuringTravel);
	TestTrue(TEXT("full post-load budget"), Screen->PollWait(LoadedAt + 0.9));
	Screen->RequestLoadingScreenHold(TEXT("Late"));
	AddExpectedMessage(TEXT("readiness wait timed out"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("new hold cannot extend world deadline"), Screen->PollWait(LoadedAt + 1.0));
	FEFLoadingTransition TimedOut;
	TestTrue(TEXT("the terminal record uses the exact post-load timeout origin"),
		Screen->FindLoadingTransition(TravelId, TimedOut) && TimedOut.ReadinessStartedAtSeconds == LoadedAt && LoadedAt > 0.0);
	TestTrue(TEXT("post-load timeout removed every hold"), IsIdle() && !Screen->HasLoadingScreenHolds());

	AttachOverlay();
	bool bReady = false;
	int32 QueryCalls = 0;
	const FDelegateHandle Query = Screen->RegisterReadinessQuery(FEFLoadingScreenReadinessQuery::CreateLambda(
		[&](const UWorld*) { ++QueryCalls; return bReady; }));
	const int32 Final = Screen->RequestLoadingScreenHold(TEXT("Last"));
	Screen->ReleaseLoadingScreenHold(Final);
	TestEqual(TEXT("diagnostics use the same readiness result"), QueryCalls, 1);
	TestTrue(TEXT("query veto survives disabling streaming checks"), Screen->WaitPhase == EPhase::World);
	Settings->HideDelayAfterWorldReady = 0.25f;
	const double ReleasedAt = Screen->WaitStartedAtSeconds;
	bReady = true;
	TestTrue(TEXT("first ready observation starts settling"), Screen->PollWait(ReleasedAt + 0.125));
	const int32 Brief = Screen->RequestLoadingScreenHold(TEXT("BetweenPolls"));
	Screen->ReleaseLoadingScreenHold(Brief);
	TestTrue(TEXT("a short hold restarts the delay"), Screen->PollWait(ReleasedAt + 0.375));
	TestFalse(TEXT("a continuous ready period closes the screen"), Screen->PollWait(ReleasedAt + 0.625));
	Screen->UnregisterReadinessQuery(Query);

	// A ready world starts its delay at the initial observation, even with no intervening poll.
	AttachOverlay();
	Screen->BeginWorldReadinessWait(World);
	TestFalse(TEXT("initial readiness does not cost an extra ticker interval"),
		Screen->PollWait(Screen->WaitStartedAtSeconds + 0.25));

	// One callback can unregister a sibling before it runs, e.g. when the sibling's owner is torn down.
	FDelegateHandle Removed;
	int32 RemovedCalls = 0;
	const FDelegateHandle Remover = Screen->RegisterReadinessQuery(FEFLoadingScreenReadinessQuery::CreateLambda(
		[&](const UWorld*) { Screen->UnregisterReadinessQuery(Removed); return true; }));
	Removed = Screen->RegisterReadinessQuery(FEFLoadingScreenReadinessQuery::CreateLambda(
		[&](const UWorld*) { ++RemovedCalls; return false; }));
	TestTrue(TEXT("removed readiness callback is not invoked from a stale snapshot"),
		Screen->IsWorldReadyToHideLoadingScreen(World) && RemovedCalls == 0);
	Screen->UnregisterReadinessQuery(Remover);
	Screen->UnregisterReadinessQuery(Removed);

	Settings->HideDelayAfterWorldReady = 0.f;
	AttachOverlay();
	Screen->RequestLoadingScreenHold(TEXT("LostWorld"));
	Screen->BeginWorldReadinessWait(World);
	Screen->PendingLoadedWorld.Reset(); // Simulate GC of this wait's world without destroying the fixture.
	AddExpectedMessage(TEXT("world being waited on is gone"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("poll stops when its world is gone"), Screen->PollWait(Screen->WaitStartedAtSeconds + 0.1));
	TestTrue(TEXT("failed world cannot strand a hold in the next session"), IsIdle() && !Screen->HasLoadingScreenHolds());

	// Even a callback that starts a new travel must not let the previous poll close the new screen.
	AttachOverlay();
	int32 Checks = 0;
	const FDelegateHandle ReentrantQuery = Screen->RegisterReadinessQuery(FEFLoadingScreenReadinessQuery::CreateLambda(
		[&](const UWorld*)
		{
			if (++Checks == 1)
			{
				return false;
			}
			Screen->HandlePreLoadMap(*Context, TEXT("L_Menu"));
			return true;
		}));
	Screen->BeginWorldReadinessWait(World);
	TestFalse(TEXT("superseded poll ends"), Screen->PollWait(Screen->WaitStartedAtSeconds + 1.0));
	TestTrue(TEXT("new load still owns the overlay"), IsIdle() && Screen->bAwaitingPostLoadMap && Screen->IsLoadingScreenVisible());
	Screen->UnregisterReadinessQuery(ReentrantQuery);
	Screen->HandlePostLoadMap(World);
	TestTrue(TEXT("all resources released"), IsIdle() && !Screen->IsLoadingScreenVisible());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLoadingScreenTravelFailureTest, "UnrealExtendedFramework.LoadingScreen.TravelFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLoadingScreenTravelFailureTest::RunTest(const FString& Parameters)
{
	TGuardValue<bool> AutoShow(GetMutableDefault<UEFLoadingScreenSettings>()->bShowAutomaticallyOnMapTravel, false);
	EFTest::FScopedGameInstance Game;
	UEFLoadingScreenSubsystem* Screen = Game.GetSubsystem<UEFLoadingScreenSubsystem>();
	UWorld* World = Game.GetWorld();
	FWorldContext* Context = World ? GEngine->GetWorldContextFromWorld(World) : nullptr;
	if (!TestNotNull(TEXT("first screen"), Screen) || !TestNotNull(TEXT("first travel context"), Context))
	{
		return false;
	}

	const int32 Boot = Screen->RequestLoadingScreenHold(TEXT("Boot"));
	Screen->HandleScopedTravelFailure(World);
	TestTrue(TEXT("a failure outside travel leaves the hold alone"), Screen->HasLoadingScreenHolds());
	// The editor may already have unrelated PIE clients running.
	const bool bSolo = Screen->IsOnlyGameInstance();
	AddExpectedMessage(TEXT("map travel failed, discarding"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, bSolo ? 3 : 2, false);
	if (bSolo)
	{
		Screen->HandlePreLoadMap(*Context, TEXT("L_Missing"));
		Screen->HandleScopedTravelFailure(nullptr);
		TestTrue(TEXT("a failure without an owner is ignored"), Screen->bAwaitingPostLoadMap);
		Screen->HandlePostLoadMap(nullptr);
		TestTrue(TEXT("an unambiguous null map clears even a headless hold"),
			!Screen->bAwaitingPostLoadMap && !Screen->HasLoadingScreenHolds());
	}
	Screen->ReleaseLoadingScreenHold(Boot);

	Screen->ViewportLoadingScreenWidget = SNew(SBox);
	Screen->ShowViewportLoadingScreen();
	Screen->RequestLoadingScreenHold(TEXT("InventorySync"));
	Screen->HandlePreLoadMap(*Context, TEXT("L_Harbor"));
	{
		EFTest::FScopedGameInstance Other;
		UEFLoadingScreenSubsystem* OtherScreen = Other.GetSubsystem<UEFLoadingScreenSubsystem>();
		UWorld* OtherWorld = Other.GetWorld();
		FWorldContext* OtherContext = OtherWorld ? GEngine->GetWorldContextFromWorld(OtherWorld) : nullptr;
		if (!TestNotNull(TEXT("second screen"), OtherScreen) || !TestNotNull(TEXT("second travel context"), OtherContext))
		{
			return false;
		}
		OtherScreen->RequestLoadingScreenHold(TEXT("Profile"));
		OtherScreen->HandlePreLoadMap(*OtherContext, TEXT("L_Missing"));
		Screen->HandlePostLoadMap(nullptr);
		OtherScreen->HandlePostLoadMap(nullptr);
		TestTrue(TEXT("a global null cannot identify either client"),
			Screen->bAwaitingPostLoadMap && OtherScreen->bAwaitingPostLoadMap && OtherScreen->HasLoadingScreenHolds());

		// Deliver to both listeners without broadcasting a fake engine error to the editor.
		Screen->HandleScopedTravelFailure(OtherWorld);
		OtherScreen->HandleScopedTravelFailure(OtherWorld);
		TestTrue(TEXT("the failed client discards its hold without a viewport"),
			!OtherScreen->bAwaitingPostLoadMap && !OtherScreen->HasLoadingScreenHolds());
	}
	Screen->HandlePostLoadMap(nullptr);
	TestTrue(TEXT("a late null from the destroyed client cannot dismiss the survivor"),
		Screen->bAwaitingPostLoadMap && Screen->IsLoadingScreenVisible() && Screen->HasLoadingScreenHolds());
	Screen->HandlePostLoadMap(World);
	TestTrue(TEXT("the survivor accepts its own map"),
		!Screen->bAwaitingPostLoadMap && Screen->WaitTickerHandle.IsValid() && Screen->HasLoadingScreenHolds());
	Screen->HandlePreLoadMap(*Context, TEXT("L_Missing"));
	Screen->ViewportLoadingScreenWidget = SNew(SBox);
	Screen->ShowViewportLoadingScreen();
	Screen->RequestLoadingScreenHold(TEXT("Retry"));
	Screen->HandleScopedTravelFailure(World);
	TestTrue(TEXT("a matching failure clears the overlay, wait and holds"),
		!Screen->bAwaitingPostLoadMap && !Screen->WaitTickerHandle.IsValid()
		&& !Screen->IsLoadingScreenVisible() && !Screen->HasLoadingScreenHolds());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
