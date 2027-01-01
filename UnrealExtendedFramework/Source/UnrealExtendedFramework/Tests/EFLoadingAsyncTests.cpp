// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Assets/EFAssetLoadSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Systems/Loading/EFAsyncWaitLoadingTransition.h"
#include "Systems/Loading/EFLoadingScreenSubsystem.h"
#include "Systems/Loading/Widget/SEFLoadingScreenWidget.h"
#include "Testing/EFTestHelpers.h"
#include "Tests/EFLoadingTestListener.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "EFFrameworkMessages.h"
#endif

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLoadingMessageTest, "UnrealExtendedFramework.LoadingScreen.Messages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLoadingMessageTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Screen = Game.GetSubsystem<UEFLoadingScreenSubsystem>();
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Screen || !Bus) return false;
	int64 Second = 0;
	TArray<FEFLoadingMessage> Phases, Finished;
	auto PhaseHandle = Bus->RegisterListener<FEFLoadingMessage>(EFFrameworkMessages::LoadingPhaseChanged,
		[&](FGameplayTag, const FEFLoadingMessage& Message) { Phases.Add(Message); });
	auto FinishHandle = Bus->RegisterListener<FEFLoadingMessage>(EFFrameworkMessages::LoadingFinished,
		[&](FGameplayTag, const FEFLoadingMessage& Message)
		{
			Finished.Add(Message);
			if (Finished.Num() == 1) Second = Screen->BeginLoadingTransition(TEXT("L_Second"));
		});
	const int64 First = Screen->BeginLoadingTransition(TEXT("L_First"));
	TestTrue(TEXT("First transition cancelled"), First && Screen->CancelLoadingTransition(First));
	PhaseHandle.Unregister();
	FinishHandle.Unregister();
	TestTrue(TEXT("One cancellation despite both compatibility delegates"), Finished.Num() == 1 &&
		Finished[0].TransitionId == First && Finished[0].bCancelled && Finished[0].Phase == EEFLoadingPhase::Finished);
	TestTrue(TEXT("Second transition remains active"), Second > First && Screen->GetActiveLoadingTransition().TransitionId == Second);
	int32 FirstTerminals = 0;
	for (const auto& Phase : Phases)
		if (Phase.TransitionId == First && Phase.Phase == EEFLoadingPhase::Finished) ++FirstTerminals;
	TestEqual(TEXT("Terminal phase once"), FirstTerminals, 1);
	TestTrue(TEXT("Preparing was first"), Phases.Num() > 0 && Phases[0].TransitionId == First &&
		Phases[0].Phase == EEFLoadingPhase::Preparing);
	Screen->CancelLoadingTransition(Second);
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLoadingProfileTest, "UnrealExtendedFramework.LoadingScreen.Profile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLoadingProfileTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UEFLoadingScreenSubsystem* Screen = Game.GetSubsystem<UEFLoadingScreenSubsystem>();
	if (!TestNotNull(TEXT("loading subsystem"), Screen))
	{
		return false;
	}
	const auto GamePreload = Screen->LoadingScreenAssetsHandle;
	UEFLoadingTransitionProfile* Profile = NewObject<UEFLoadingTransitionProfile>();
	Profile->bFastPresentation = true;
	Profile->RequiredAssets.AddDefaulted();
	const int64 InvalidId = Screen->BeginLoadingTransition(TEXT("L_Invalid"), Profile);
	FEFLoadingTransition Record;
	TestTrue(TEXT("an empty required reference fails before handoff"), Screen->FindLoadingTransition(InvalidId, Record)
		&& Record.Result.HasCode(EFResultCodes::InvalidArgument) && !Screen->WaitTickerHandle.IsValid());
	Profile->RequiredAssets.Reset();
	Profile->OptionalVisuals.AddDefaulted();

	const int64 First = Screen->BeginLoadingTransition(TEXT("L_Fast"), Profile);
	TestTrue(TEXT("empty batch completes inline, no new handle"), Screen->IsCurrent(First)
		&& Screen->ActiveTransition.bAssetsPrepared && !Screen->RequiredHandle && !Screen->VisualHandle);

	// Stand in for a cold cache without asking the streamable manager to load a deliberately missing package.
	Profile->BackgroundImage = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Game/Tests/Absent.Absent")));
	Profile->MaterialLayers.SetNum(3);
	Screen->PrepareLoadingSession();
	TestTrue(TEXT("missing fast visuals use colour and preserve every layer slot"), !Screen->ActiveBackgroundTexture.IsValid()
		&& Screen->ActiveLayerMaterials.Num() == 3 && !Screen->ActiveLayerMaterials[1].IsValid());
	Profile->bReduceMotion = true;
	Profile->bHighContrast = true;
	{
		const TSharedRef<SWidget> Viewport = Screen->CreateLoadingScreenWidget(false);
		const TSharedRef<SWidget> Movie = Screen->CreateLoadingScreenWidget(true);
		TestTrue(TEXT("off-thread copy is distinct from the mutable viewport"), &Viewport.Get() != &Movie.Get());
	}
	Screen->CancelLoadingTransition(First);
	Profile->BackgroundImage.Reset();
	Profile->MaterialLayers.Reset();

	// A real, already-loaded engine asset still takes the streamable manager's asynchronous path.
	UObject* Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	if (!TestNotNull(TEXT("engine fixture texture"), Texture))
	{
		return false;
	}
	Profile->RequiredAssets.Emplace(Texture);
	Profile->RequiredAssets.Emplace(Texture);
	Profile->OptionalVisuals.Emplace(Texture);
	const int64 AsyncId = Screen->BeginLoadingTransition(TEXT("L_Async"), Profile);
	TestTrue(TEXT("duplicate optional and required paths issue one request"), Screen->RequiredPaths.Num() == 1
		&& Screen->RequiredHandle.IsValid() && !Screen->VisualHandle);
	Screen->CancelLoadingTransition(AsyncId);
	const int64 Retry = Screen->BeginLoadingTransition(TEXT("L_Retry"));
	Screen->RequiredAssetsLoaded(AsyncId);
	TestTrue(TEXT("stale completion ignored and game preload retained"), Screen->IsCurrent(Retry)
		&& Screen->LoadingScreenAssetsHandle == GamePreload && !Screen->RequiredHandle && !Screen->VisualHandle);

	// Simulate a missing streamable result, so a failed async load never masquerades as preparation success.
	Screen->ActiveTransition.bAssetsPrepared = false;
	Screen->RequiredPaths.Add(FSoftObjectPath(TEXT("/Game/Tests/Absent.Absent")));
	Screen->RequiredAssetsLoaded(Retry);
	TestTrue(TEXT("missing required asset reports its path"), Screen->FindLoadingTransition(Retry, Record)
		&& Record.Result.HasCode(TEXT("MissingRequiredAsset")) && Record.Result.Message.Contains(TEXT("Absent")));

	const int64 InvalidLevel = Screen->OpenLoadingLevel(TEXT("ShortName"));
	TestTrue(TEXT("short automatic level name rejected without calling OpenLevel"), Screen->FindLoadingTransition(InvalidLevel, Record)
		&& Record.Result.HasCode(EFResultCodes::InvalidArgument));
	const int64 MissingLevel = Screen->OpenLoadingLevel(TEXT("/Game/Tests/Absent"));
	if (Screen->IsCurrent(MissingLevel))
	{
		Screen->PollWait(Screen->WaitStartedAtSeconds + Screen->GetMapTravelDelay() + 1.0);
	}
	TestTrue(TEXT("a missing standalone level does not dispatch"), Screen->FindLoadingTransition(MissingLevel, Record)
		&& Record.Result.HasCode(TEXT("TravelFailed")) && !Screen->bAwaitingPostLoadMap);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLoadingTrackedAssetsTest, "UnrealExtendedFramework.LoadingScreen.TrackedAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLoadingTrackedAssetsTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UEFLoadingScreenSubsystem* Screen = Game.GetSubsystem<UEFLoadingScreenSubsystem>();
	UEFAssetLoadSubsystem* Assets = Game.GetSubsystem<UEFAssetLoadSubsystem>();
	UObject* Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	if (!TestNotNull(TEXT("loading subsystem"), Screen) || !TestNotNull(TEXT("asset loader"), Assets)
		|| !TestNotNull(TEXT("engine fixture texture"), Texture))
	{
		return false;
	}

	const auto GamePreload = Screen->LoadingScreenAssetsHandle;
	UEFLoadingTransitionProfile* Profile = NewObject<UEFLoadingTransitionProfile>();
	TestFalse(TEXT("tracked loading is opt-in"), Profile->bUseTrackedAssetLoading);
	Profile->bUseTrackedAssetLoading = true;
	const FSoftObjectPath Invalid(TEXT("/Game/Tests/Absent.Absent:Subobject"));
	Profile->RequiredAssets.Emplace(Invalid);
	const int64 Bad = Screen->BeginLoadingTransition(TEXT("L_Invalid"), Profile);
	FEFLoadingTransition Record;
	TestTrue(TEXT("invalid paths fail before submission with the blocker"), Screen->FindLoadingTransition(Bad, Record)
		&& Record.Result.HasCode(EFResultCodes::InvalidArgument) && Record.Blockers.Contains(Invalid.ToString())
		&& Assets->GetAssetSnapshot().PendingRequests == 0);

	Profile->RequiredAssets.Reset();
	Profile->OptionalVisuals.Emplace(Texture);
	Profile->OptionalVisuals.Emplace(Invalid);
	const int64 Empty = Screen->BeginLoadingTransition(TEXT("L_Empty"), Profile);
	const bool bVisual = Screen->CanPresent();
	TestTrue(TEXT("empty gate prepares inline while visuals are deferred"), Screen->IsCurrent(Empty)
		&& Screen->ActiveTransition.bAssetsPrepared && Screen->IsFastPresentation()
		&& !Screen->TrackedRequired.Request.IsValid() && Screen->TrackedVisuals.Request.IsValid() == bVisual);
	Assets->PumpForTests();
	TestTrue(TEXT("optional failure does not block, valid visual survives"), Screen->IsCurrent(Empty)
		&& Screen->TrackedVisuals.Lease.IsValid() == bVisual);
	Screen->CancelLoadingTransition(Empty);
	TestEqual(TEXT("visual lease released"), Assets->GetAssetSnapshot().ActiveLeases, 0);

	Profile->RequiredAssets.Emplace(Texture);
	Profile->RequiredAssets.Emplace(Texture);
	Profile->OptionalVisuals.Pop(); // Only the duplicate remains.
	const int64 First = Screen->BeginLoadingTransition(TEXT("L_First"), Profile);
	TestTrue(TEXT("cache hit defers once and wins over duplicate visuals"), !Screen->ActiveTransition.bAssetsPrepared
		&& Screen->TrackedRequired.Request.IsValid() && !Screen->TrackedVisuals.Request.IsValid()
		&& Screen->RequiredPaths.Num() == 1 && !Screen->RequiredHandle && !Screen->VisualHandle);
	const int64 Retry = Screen->BeginLoadingTransition(NAME_None, Profile);
	Assets->PumpForTests();
	TestTrue(TEXT("superseded cancellation cannot affect retry"), Screen->FindLoadingTransition(First, Record)
		&& Record.Result.IsCancelled() && Screen->IsCurrent(Retry) && Screen->ActiveTransition.bAssetsPrepared
		&& Screen->TrackedRequired.Lease.IsValid() && Assets->GetAssetSnapshot().ActiveLeases == 1);
	Screen->RequestTransitionHold(Retry, TEXT("Travel"));
	TestTrue(TEXT("lease survives handoff while a hold remains"), Screen->CompleteLoadingTravel(Retry)
		&& Screen->IsCurrent(Retry) && Assets->GetAssetSnapshot().ActiveLeases == 1);
	Screen->CancelLoadingTransition(Retry);

	Profile->OptionalVisuals.Emplace(FSoftObjectPath(UObject::StaticClass()));
	const int64 Ordered = Screen->BeginLoadingTransition(TEXT("L_Ordered"), Profile);
	TestTrue(TEXT("critical request is admitted before optional visuals"), Screen->IsCurrent(Ordered)
		&& Screen->TrackedRequired.Request.IsValid() && (!bVisual || (Screen->TrackedVisuals.Request.IsValid()
			&& Screen->TrackedRequired.Request.Id < Screen->TrackedVisuals.Request.Id)));
	FEFAssetBatchResult Saturated;
	Saturated.Result = FEFResult::NotAvailable(TEXT("Assets"), TEXT("Asset queue capacity"));
	Saturated.Items.AddDefaulted_GetRef().Result = Saturated.Result;
	Screen->RequiredAssetsLoaded(Ordered, &Saturated);
	Assets->PumpForTests();
	TestTrue(TEXT("capacity is not a missing file"), Screen->FindLoadingTransition(Ordered, Record)
		&& Record.Result.HasCode(EFResultCodes::NotAvailable) && Record.Result.Message == Saturated.Result.Message
		&& Record.Blockers.Contains(FSoftObjectPath(Texture).ToString()));

	const int64 Both = Screen->BeginLoadingTransition(TEXT("L_Separate"), Profile);
	TestTrue(TEXT("Independent required and visual requests"), Screen->TrackedRequired.Request.IsValid() &&
		Screen->TrackedVisuals.Request.IsValid() == bVisual &&
		Screen->TrackedRequired.Request != Screen->TrackedVisuals.Request);
	Assets->PumpForTests();
	TestTrue(TEXT("Both groups retain independently"), Screen->ActiveTransition.bAssetsPrepared &&
		Screen->TrackedRequired.Lease.IsValid() && Screen->TrackedVisuals.Lease.IsValid() == bVisual);
	Screen->CancelLoadingTransition(Both);

#if WITH_EDITOR
	// Simulate a dedicated PIE instance without changing the process-wide server flag.
	FWorldContext* Context = GEngine->GetWorldContextFromWorld(Game.GetWorld());
	if (!TestNotNull(TEXT("Game instance context"), Context)) return false;
	const auto PreviousWorldType = Context->WorldType;
	const bool bWasDedicated = Context->RunAsDedicated;
	Context->WorldType = EWorldType::PIE;
	Context->RunAsDedicated = true;
	const int64 Server = Screen->BeginLoadingTransition(TEXT("L_Dedicated"), Profile);
	TestTrue(TEXT("Dedicated server prepares only required assets"), !Screen->CanPresent() &&
		Screen->TrackedRequired.Request.IsValid() && !Screen->TrackedVisuals.Request.IsValid());
	Assets->PumpForTests();
	TestTrue(TEXT("Dedicated server can travel"), Screen->ActiveTransition.bAssetsPrepared &&
		Screen->TrackedRequired.Lease.IsValid() && !Screen->TrackedVisuals.Lease.IsValid());
	Screen->CancelLoadingTransition(Server);
	Context->RunAsDedicated = bWasDedicated;
	Context->WorldType = PreviousWorldType;
#endif
	Profile->OptionalVisuals.Pop();

	// Simulate a missing required result without requesting a nonexistent package from disk.
	const int64 Missing = Screen->BeginLoadingTransition(TEXT("L_Missing"), Profile);
	FEFAssetBatchResult Failed;
	FEFAssetItemResult& Item = Failed.Items.AddDefaulted_GetRef();
	Item.Path = FSoftObjectPath(Texture);
	Item.Result = FEFResult::Failure(TEXT("Assets"), TEXT("NotFound"), TEXT("Missing"));
	Failed.Result = Item.Result;
	Screen->RequiredAssetsLoaded(Missing, &Failed);
	Assets->PumpForTests();
	TestTrue(TEXT("required failure preserves loading error and path"), Screen->FindLoadingTransition(Missing, Record)
		&& Record.Result.HasCode(TEXT("MissingRequiredAsset")) && Record.Blockers.Contains(Item.Path.ToString()));
	const FEFAssetSnapshot Final = Assets->GetAssetSnapshot();
	TestTrue(TEXT("transition work retired without touching startup preload"), !Final.ActiveLeases
		&& !Final.PendingRequests && Screen->LoadingScreenAssetsHandle == GamePreload);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLoadingAsyncTest, "UnrealExtendedFramework.LoadingScreen.BlueprintWait",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLoadingAsyncTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		EFTest::FScopedGameInstance Game;
		TStrongObjectPtr<UEFLoadingTestListener> TimeoutPins;
		TStrongObjectPtr<UEFLoadingTestListener> OwnerPins;
		TStrongObjectPtr<UEFAsyncWaitLoadingTransition> TimeoutNode;
		TStrongObjectPtr<UEFAsyncWaitLoadingTransition> OwnerNode;
		TGuardValue<float> Timeout{GetMutableDefault<UEFLoadingScreenSettings>()->WorldReadinessMaxWaitTime, 0.f};
		int64 Id = 0;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UEFLoadingScreenSubsystem* Screen = State->Game.GetSubsystem<UEFLoadingScreenSubsystem>();
	if (!TestNotNull(TEXT("loading subsystem"), Screen))
	{
		return false;
	}
	UGameInstance* Instance = State->Game.Get();
	State->Id = Screen->BeginLoadingTransition(TEXT("L_Pending"));

	UEFLoadingTestListener* Preparation = NewObject<UEFLoadingTestListener>();
	UEFAsyncWaitLoadingTransition* Ready = UEFAsyncWaitLoadingTransition::WaitForLoadingPreparation(Instance, State->Id);
	Ready->OnSuccess.AddDynamic(Preparation, &UEFLoadingTestListener::Receive);
	TestEqual(TEXT("pins are bound before activation"), Preparation->Calls, 0);
	Ready->Activate();
	Ready->Activate();
	TestTrue(TEXT("inline preparation success once"), Preparation->Calls == 1 && Preparation->LastId == State->Id
		&& Preparation->LastResult.IsSuccess());

	UEFLoadingTestListener* Detached = NewObject<UEFLoadingTestListener>();
	UEFAsyncWaitLoadingTransition* Observer = UEFAsyncWaitLoadingTransition::WaitForLoadingTransition(Instance, State->Id);
	Observer->OnFailure.AddDynamic(Detached, &UEFLoadingTestListener::Receive);
	Observer->Activate();
	Observer->Cancel();
	Observer->Cancel();
	TestTrue(TEXT("one cancelled observer leaves transition running"), Detached->Calls == 1 && Detached->LastResult.IsCancelled()
		&& Screen->GetActiveLoadingTransition().TransitionId == State->Id);

	State->TimeoutPins.Reset(NewObject<UEFLoadingTestListener>());
	State->OwnerPins.Reset(NewObject<UEFLoadingTestListener>());
	State->TimeoutNode.Reset(UEFAsyncWaitLoadingTransition::WaitForLoadingTransition(Instance, State->Id, 0.01f));
	State->OwnerNode.Reset(UEFAsyncWaitLoadingTransition::WaitForLoadingTransition(Instance, State->Id));
	State->TimeoutNode->OnFailure.AddDynamic(State->TimeoutPins.Get(), &UEFLoadingTestListener::Receive);
	State->OwnerNode->OnFailure.AddDynamic(State->OwnerPins.Get(), &UEFLoadingTestListener::Receive);
	State->OwnerNode->Activate();
	State->TimeoutNode->Activate();
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("observer timeout"), [State]()
	{
		return State->TimeoutPins->Calls != 0;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UEFLoadingScreenSubsystem* Owner = State->Game.GetSubsystem<UEFLoadingScreenSubsystem>();
		TestTrue(TEXT("observer timeout did not cancel sibling"), State->TimeoutPins->Calls == 1
			&& State->TimeoutPins->LastResult.IsTimedOut() && State->OwnerNode->IsActive());
		Owner->CancelLoadingTransition(State->Id);
		TestTrue(TEXT("only the remaining node receives the owner result"), State->OwnerPins->Calls == 1
			&& State->OwnerPins->LastId == State->Id && State->OwnerPins->LastResult.IsCancelled() && State->TimeoutPins->Calls == 1);
		UEFAsyncWaitLoadingTransition* Unknown = UEFAsyncWaitLoadingTransition::WaitForLoadingTransition(State->Game.Get(), 0);
		Unknown->OnFailure.AddDynamic(State->OwnerPins.Get(), &UEFLoadingTestListener::Receive);
		Unknown->Activate();
		TestTrue(TEXT("wrong id fails on activation"), State->OwnerPins->Calls == 2
			&& State->OwnerPins->LastResult.HasCode(EFResultCodes::InvalidArgument));
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
