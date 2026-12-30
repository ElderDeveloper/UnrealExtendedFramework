// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Assets/EFAssetLoading.h"
#include "Assets/EFAssetLoadSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"
#include "UnrealExtendedGameplay/Systems/Placement/Adapters/EGPlacementInputBinder.h"
#include "UnrealExtendedGameplay/Systems/Placement/Core/EGPlacementEvaluator.h"
#include "UnrealExtendedGameplay/Systems/Placement/Preview/EGPlacementPreviewRenderer.h"
#include "UnrealExtendedGameplay/Systems/Placement/Profile/EGPlacementProfile.h"
#include "UnrealExtendedGameplay/Systems/Placement/Rules/EGPlacementRules_Surface.h"
#include "UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementCommitHandler.h"
#include "UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementSessionComponent.h"
#include "UnrealExtendedGameplay/Systems/Placement/Solvers/EGPlacementSolvers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGPlacementInputLifetimeTest,
	"UnrealExtendedGameplay.Placement.InputLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGPlacementInputLifetimeTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;
	World->SetGameInstance(Game.Get());
	auto* Player = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Controller"), Player)) return false;
	auto* Input = NewObject<UEnhancedInputComponent>(Player);
	Player->InputComponent = Input;
	auto* Binder = NewObject<UEGPlacementInputBinder>(Player);
	Binder->ConfirmAction = NewObject<UInputAction>(Binder);
	auto* Session = NewObject<UEGPlacementSessionComponent>(Player);
	Session->RegisterComponent();
	auto* Profile = NewObject<UEGPlacementProfile>(Session);
	auto* Solver = NewObject<UEGPlacementSolver_ExactPose>(Profile);
	Solver->bMeasureSupport = false;
	Profile->Solver = Solver;
	Profile->Rules.Add(NewObject<UEGPlacementRule_Slope>(Profile));
	Session->DefaultModes.AddDefaulted_GetRef().Profile = Profile;
	Session->CommitHandler = NewObject<UEGPlacementCommit_SpawnActor>(Session);
	FEGPlacementSelection Selection;
	Selection.Spec.Shape.Footprint.AddDefaulted();
	Selection.ActorClass = AActor::StaticClass();

	for (const bool bTracked : {false, true})
	{
		Session->bTrackPreviewAssets = bTracked;
		if (!Session->BeginSession(Selection) || !Binder->Bind(Session, Player)) return false;
		TestEqual(TEXT("One action installed"), Input->GetActionEventBindings().Num(), 1);
		Session->OnPreviewWorldCleanup(World, true, true);
		TestFalse(TEXT("Binder detached on silent teardown"), Binder->IsBound());
		TestEqual(TEXT("Binding removed from surviving controller"), Input->GetActionEventBindings().Num(), 0);
	}

	Session->bTrackPreviewAssets = false;
	if (!Session->BeginSession(Selection) || !Binder->Bind(Session, Player)) return false;
	// Supply a valid exact pose without a camera trace. Confirm still runs the real solver and rule.
	Session->CurrentModeIndex = 0;
	Session->bHasPose = true;
	Session->CurrentEvaluation.Status = EEGPlacementStatus::Valid;
	const int64 Before = FEGPlacementStats::Commits;
	Session->OnInternalStateChanged.AddLambda([Session](EEGPlacementSessionState State, bool)
	{
		if (State == EEGPlacementSessionState::AwaitingOutcome) Session->Cancel();
	});
	Session->Confirm();
	TestFalse(TEXT("Listener cancelled before dispatch"), Session->IsPlacing());
	TestFalse(TEXT("Ordinary cancellation detached binder"), Binder->IsBound());
	TestEqual(TEXT("No actor committed after cancellation"), FEGPlacementStats::Commits, Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGPlacementTrackedPreviewTest,
	"UnrealExtendedGameplay.Placement.TrackedPreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGPlacementTrackedPreviewTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	auto* Loader = Game.GetSubsystem<UEFAssetLoadSubsystem>();
	if (!TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Assets"), Loader)) return false;
	World->SetGameInstance(Game.Get());
	AActor* Owner = World->SpawnActor<AActor>();
	auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Owner"), Owner) || !TestNotNull(TEXT("Resident mesh"), Cube)) return false;

	auto* Session = NewObject<UEGPlacementSessionComponent>(Owner);
	Session->RegisterComponent();
	Session->DefaultModes.AddDefaulted();
	FEGPlacementSelection B;
	B.Visual.Meshes.AddDefaulted_GetRef().StaticMesh = Cube;
	TestFalse(TEXT("Tracking is opt-in"), Session->bTrackPreviewAssets);
	TestTrue(TEXT("Legacy session accepted"), Session->BeginSession(B));
	TestTrue(TEXT("Resident legacy path is immediate"), Session->GetState() == EEGPlacementSessionState::Previewing);
	Session->EndSession();

	Session->bTrackPreviewAssets = true;
	auto* Renderer = NewObject<UEGPlacementPreview_ActorClass>(Session);
	Session->PreviewRenderer = Renderer;
	// A missing subobject is rejected before streaming. A sync fallback would still increment Attempts.
	const FSoftObjectPath Missing(TEXT("/Engine/BasicShapes/Cube.Cube:Missing"));
	Renderer->Look.GhostMaterial = TSoftObjectPtr<UMaterialInterface>(Missing);
	B.Visual.Meshes[0].Materials.Add(TSoftObjectPtr<UMaterialInterface>(Missing));
	FEGPlacementSelection A = B;
	A.Scale = 2.f;
	const int64 Attempts = EFAssets::GetSyncStats().Attempts;
	const FEFAssetSnapshot Initial = Loader->GetAssetSnapshot();
	for (int32 Index = 0; Index < 100; ++Index)
	{
		if (!TestTrue(TEXT("Select A"), Session->BeginSession(A)) ||
			!TestTrue(TEXT("Select B before A completes"), Session->BeginSession(B)) ||
			!TestTrue(TEXT("Resident delivery deferred"), Session->GetState() == EEGPlacementSessionState::Preparing)) return false;
		Loader->PumpForTests();
		const FEFAssetSnapshot Active = Loader->GetAssetSnapshot();
		if (!TestTrue(TEXT("Only B starts with optional materials missing"),
				Session->GetState() == EEGPlacementSessionState::Previewing && Session->GetSelectionRef().Scale == B.Scale) ||
			!TestNotNull(TEXT("Geometry built"), Owner->FindComponentByClass<UStaticMeshComponent>()) ||
			!TestEqual(TEXT("B lease only"), Active.ActiveLeases, Initial.ActiveLeases + 1) ||
			!TestEqual(TEXT("Only mesh held"), Active.HeldPaths, Initial.HeldPaths + 1)) return false;
		Session->EndSession();
		const FEFAssetSnapshot Closed = Loader->GetAssetSnapshot();
		if (!TestNull(TEXT("Preview removed"), Owner->FindComponentByClass<UStaticMeshComponent>()) ||
			!TestEqual(TEXT("No outstanding requests"), Closed.PendingRequests, Initial.PendingRequests) ||
			!TestEqual(TEXT("Released leases"), Closed.ActiveLeases, Initial.ActiveLeases) ||
			!TestEqual(TEXT("Released paths"), Closed.HeldPaths, Initial.HeldPaths)) return false;
	}

	// Simulate a surviving controller. Target just this component, never broadcast engine cleanup.
	const int32 Baseline = FEGPlacementStats::ActiveSessions;
	for (const bool bAlreadyPreviewing : {false, true})
	{
		if (!TestTrue(TEXT("Tracked session before travel"), Session->BeginSession(A))) return false;
		if (bAlreadyPreviewing) Loader->PumpForTests();
		TestTrue(TEXT("Original world is observed"), Session->PreviewCleanupHandle.IsValid()
			&& Session->GetState() == (bAlreadyPreviewing ? EEGPlacementSessionState::Previewing : EEGPlacementSessionState::Preparing));
		Session->OnPreviewWorldCleanup(World, true, true);
		Loader->PumpForTests();
		const FEFAssetSnapshot AfterTravel = Loader->GetAssetSnapshot();
		TestTrue(TEXT("Survivor returns to idle and discards the old preview"), !Session->PreviewCleanupHandle.IsValid()
			&& Session->GetState() == EEGPlacementSessionState::Idle && !Session->IsComponentTickEnabled()
			&& !Owner->FindComponentByClass<UStaticMeshComponent>() && FEGPlacementStats::ActiveSessions == Baseline
			&& AfterTravel.PendingRequests == Initial.PendingRequests && AfterTravel.ActiveLeases == Initial.ActiveLeases);
	}

	FEGPlacementSelection Empty;
	Session->BeginSession(Empty);
	Loader->PumpForTests();
	TestTrue(TEXT("Class required without an explicit visual"), Session->GetState() == EEGPlacementSessionState::Idle);
	Empty.ActorClass = AActor::StaticClass();
	Session->BeginSession(Empty);
	Loader->PumpForTests();
	TestTrue(TEXT("Class without geometry rejected"), Session->GetState() == EEGPlacementSessionState::Idle);
	B.Preload.Add(Missing);
	Session->BeginSession(B);
	Loader->PumpForTests();
	TestTrue(TEXT("Required data failure blocks a usable mesh"), Session->GetState() == EEGPlacementSessionState::Idle);
	Session->BeginSession(A);
	Session->Cancel();
	Loader->PumpForTests();
	TestTrue(TEXT("Cancelled selection stays closed"), Session->GetState() == EEGPlacementSessionState::Idle);
	const FEFAssetSnapshot Final = Loader->GetAssetSnapshot();
	TestEqual(TEXT("Pending requests after cancellation"), Final.PendingRequests, Initial.PendingRequests);
	TestEqual(TEXT("No failed preview lease"), Final.ActiveLeases, Initial.ActiveLeases);
	TestEqual(TEXT("No paths retained"), Final.HeldPaths, Initial.HeldPaths);
	TestEqual(TEXT("No sync fallback"), EFAssets::GetSyncStats().Attempts, Attempts);
	return true;
}

#endif
