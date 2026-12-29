// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Systems/Loading/EFAsyncWaitLoadingTransition.h"
#include "Systems/Loading/EFLoadingScreenSubsystem.h"
#include "Systems/Loading/Widget/SEFLoadingScreenWidget.h"
#include "Testing/EFTestHelpers.h"
#include "Tests/EFLoadingTestListener.h"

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
