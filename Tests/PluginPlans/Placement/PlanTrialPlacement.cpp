// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Editor.h"
#include "Engine/GameViewportClient.h"
#include "Engine/TriggerBox.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/StrongObjectPtr.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"
#include "UnrealExtendedGameplay/InteractionSystem/EGInteractionProviderComponent.h"
#include "UnrealExtendedGameplay/InteractionSystem/EGInteractionSystemComponent.h"
#include "UnrealExtendedGameplay/Systems/Placement/Adapters/EGInteraction_PlacementMove.h"
#include "UnrealExtendedGameplay/Systems/Placement/Aim/EGPlacementAimProvider.h"
#include "UnrealExtendedGameplay/Systems/Placement/Core/EGPlacementEvaluator.h"
#include "UnrealExtendedGameplay/Systems/Placement/Preview/EGPlacementDebug.h"
#include "UnrealExtendedGameplay/Systems/Placement/Profile/EGPlacementProfile.h"
#include "UnrealExtendedGameplay/Systems/Placement/Rules/EGPlacementRules_Region.h"
#include "UnrealExtendedGameplay/Systems/Placement/Rules/EGPlacementRules_Surface.h"
#include "UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementCommitHandler.h"
#include "UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementSessionComponent.h"
#include "UnrealExtendedGameplay/Systems/Placement/Solvers/EGPlacementSolvers.h"
#include "UnrealExtendedGameplay/Systems/Placement/Spatial/EGPlacementSpatialSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlanTrialPlacement, "PlanTrial.Placement.PIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

namespace PlanTrialPlacement
{
	// Two rows of real collision surfaces. Only the placement rules change between rows.
	void DrawSurfaces(FAutomationTestBase& Test, UWorld& World)
	{
		const FVector Origin(4000, 0, 2000);
		ACameraActor* Camera = World.SpawnActor<ACameraActor>(Origin - FVector(1050, 0, 0), FRotator::ZeroRotator);
		if (!Test.TestNotNull(TEXT("Surface camera"), Camera)) return;
		Camera->GetCameraComponent()->SetFieldOfView(80.f);
		World.GetFirstPlayerController()->SetViewTarget(Camera);
		Test.TestNotNull(TEXT("HUD for the placement reasons"), World.GetFirstPlayerController()->GetHUD());
		auto* Profile = NewObject<UEGPlacementProfile>(Camera);
		Profile->Solver = NewObject<UEGPlacementSolver_Surface>(Profile);
		Profile->Rules.Add(NewObject<UEGPlacementRule_SurfaceOrientation>(Profile));
		Profile->Rules.Add(NewObject<UEGPlacementRule_Slope>(Profile));
		FEGPlacementContext Context;
		Context.World = &World;
		using EOrientation = EEGPlacementOrientation;
		const FVector Normals[] = {FVector::UpVector, -FVector::ForwardVector, -FVector::UpVector, FVector(0, -.5, FMath::Sqrt(.75))};
		const EOrientation Kinds[] = {EOrientation::Floor, EOrientation::Wall, EOrientation::Ceiling, EOrientation::Floor};
		for (int32 Row = 0; Row < 2; ++Row)
		for (int32 Column = 0; Column < 4; ++Column)
		{
			const FVector Normal = Normals[Column];
			const FVector Contact = Origin + FVector(0, -690 + 380 * Column, 200 - 400 * Row);
			const FQuat Rotation = FRotationMatrix::MakeFromZ(Normal).ToQuat();
			auto* Actor = World.SpawnActor<AActor>();
			if (!Test.TestNotNull(TEXT("Surface actor"), Actor)) return;
			Actor->SetActorLabel(FString::Printf(TEXT("Support %d"), Row * 4 + Column + 1));
			auto* Box = NewObject<UBoxComponent>(Actor);
			Actor->SetRootComponent(Box);
			Box->SetBoxExtent(FVector(100, 100, 5));
			Box->SetCollisionProfileName(TEXT("BlockAll"));
			Box->SetWorldLocationAndRotation(Contact - Normal * 5., Rotation);
			Box->RegisterComponent();
			FEGPlacementSpec Spec;
			Spec.Shape.Footprint.Emplace(FVector(0, 0, 28), FVector(52, 42, 28));
			const EOrientation Other = Column == 0 ? EOrientation::Wall : EOrientation::Floor;
			Spec.AllowedOrientations = int32(Row && Column != 3 ? Other : Kinds[Column]);
			Spec.bOverrideMaxSlope = true;
			Spec.MaxSlopeDegrees = Row ? 10.f : 40.f;
			FEGPlacementIntent Intent;
			Intent.Pose = FTransform(Rotation, Contact);
			Intent.bFreePosition = true;
			const auto Result = EGPlacement::Evaluate(Profile, Spec, Intent, Context);
			Test.TestTrue(*Actor->GetActorLabel(), Result.Support.Component.Get() == Box && Result.Orientation == Kinds[Column]
				&& Result.Pose.GetLocation().Equals(Contact, .1) && Result.Pose.GetRotation().GetUpVector().Equals(Normal, .001)
				&& Result.Status == (Row ? EEGPlacementStatus::Invalid : EEGPlacementStatus::Valid)
				&& Result.Reasons.Num() == Row && (!Row || !Result.Reasons[0].Text.IsEmpty()));
			EGPlacementDebug::DrawOrientedBox(&World, {Box->GetComponentLocation(), Rotation, Box->GetUnscaledBoxExtent()},
				FColor(92, 120, 155), 30.f, .75f);
			EGPlacementDebug::DrawEvaluation(&World, Result, 30.f);
		}
	}
}

bool FPlanTrialPlacement::RunTest(const FString& Parameters)
{
	if (!TestTrue(TEXT("Idle PlanTrial editor"), GEditor && !GEditor->PlayWorld && !IsRunningCommandlet()
		&& FString(FApp::GetProjectName()) == TEXT("PlanTrial"))) return false;

	FRequestPlaySessionParams Play;
	auto* Settings = NewObject<ULevelEditorPlaySettings>();
	Settings->SetPlayNetMode(PIE_Standalone);
	Settings->SetRunUnderOneProcess(true);
	Settings->SetPlayNumberOfClients(1);
	Settings->bLaunchSeparateServer = false;
	const bool bCapture = FParse::Param(FCommandLine::Get(), TEXT("PlacementDebugShot"));
	if (bCapture)
	{
		if (!TestTrue(TEXT("Rendering is required for the debug shot"), FApp::CanEverRender())) return false;
		Settings->NewWindowWidth = 1600;
		Settings->NewWindowHeight = 900;
	}
	Play.EditorPlaySettings = Settings;
	Play.bAllowOnlineSubsystem = false;
	Play.StartLocation = FVector(0, 0, 100);
	GEditor->RequestPlaySession(Play);
	const auto RunLoop = MakeShared<TFunction<bool()>>();
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Placement world"), [this, RunLoop]()
	{
		UWorld* World = GEditor->PlayWorld;
		if (!World || !World->HasBegunPlay() || !World->GetFirstPlayerController()) return false;
		if (!TestTrue(TEXT("Play world"), World->WorldType == EWorldType::PIE)) return true;
		auto* Owner = World->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("Requester"), Owner)) return true;
		Owner->SetOwner(World->GetFirstPlayerController());
		const FTransform Frame(FRotator(0, 37, 0), FVector(1500, 500, 500));
		const FVector Center = Frame.GetLocation();
		const FVector Axis = Frame.GetRotation().GetForwardVector();
		auto* Profile = NewObject<UEGPlacementProfile>(Owner);
		auto* Exact = NewObject<UEGPlacementSolver_ExactPose>(Profile);
		Exact->bMeasureSupport = false;
		Profile->Solver = Exact;
		Profile->Rules.Add(NewObject<UEGPlacementRule_RegionContainment>(Profile));
		FEGPlacementSelection Selection;
		Selection.Spec.Shape.Footprint.Emplace(FVector::ZeroVector, FVector(12, 8, 5));
		FEGPlacementContext Context;
		Context.World = World;
		for (const double X : {-50., 50.})
		{
			auto* Region = NewObject<UEGPlacementRegionComponent>(Owner);
			Region->SetBoxExtent(FVector(50, 50, 20));
			Region->SetWorldLocationAndRotation(Center + X * Axis, Frame.GetRotation());
			Region->RegisterComponent();
		}
		auto Evaluate = [&](double X)
		{
			FEGPlacementIntent Intent;
			Intent.Pose = FTransform(Frame.GetRotation(), Center + X * Axis);
			return EGPlacement::Evaluate(Profile, Selection.Spec, Intent, Context).Status;
		};
		TestTrue(TEXT("Inside rotated region"), Evaluate(-50.) == EEGPlacementStatus::Valid);
		TestTrue(TEXT("Across coplanar seam"), Evaluate(0.) == EEGPlacementStatus::Valid);
		TestTrue(TEXT("Protrudes beyond edge"), Evaluate(95.) == EEGPlacementStatus::Invalid);
		TestTrue(TEXT("Outside both regions"), Evaluate(150.) == EEGPlacementStatus::Invalid);

		auto* Anchor = NewObject<UEGPlacementAnchorComponent>(Owner);
		Anchor->SetWorldTransform(Frame);
		Anchor->RegisterComponent();
		Profile->Solver = NewObject<UEGPlacementSolver_Anchor>(Profile);
		auto* Session = NewObject<UEGPlacementSessionComponent>(Owner);
		Session->RegisterComponent();
		Session->AfterCommit = EEGPlacementAfterCommit::EndSession;
		auto& Mode = Session->DefaultModes.AddDefaulted_GetRef();
		Mode.Profile = Profile;
		Mode.Aim = NewObject<UEGPlacementAim_AnchorPick>(Session);
		FEGPlacementView View;
		View.Origin = Center - Axis * 200.;
		View.Direction = Axis;
		View.Requester = Owner;
		Selection.ActorClass = ATriggerBox::StaticClass();
		auto CountSpawned = [World, Center]()
		{
			int32 Count = 0;
			for (TActorIterator<ATriggerBox> It(World); It; ++It)
				if (It->GetActorLocation().Equals(Center, 0.01)) ++Count;
			return Count;
		};
		const int32 Before = CountSpawned();
		auto* Moved = World->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("Movable actor"), Moved)) return true;
		Moved->SetRootComponent(NewObject<USceneComponent>(Moved));
		Moved->GetRootComponent()->RegisterComponent();
		auto* System = NewObject<UEGInteractionSystemComponent>(Owner);
		System->RegisterComponent();
		auto* Provider = NewObject<UEGInteractionProviderComponent>(Moved);
		Provider->RegisterComponent();
		FEGInteractionSpec InteractionSpec;
		InteractionSpec.Handle = 1;
		InteractionSpec.Id = FGameplayTag::RequestGameplayTag(TEXT("ExtendedGameplay.Test.Interaction"));
		InteractionSpec.Provider = Provider;
		InteractionSpec.Definition.InitializeAs<FEGInteractionDef_PlacementMove>();
		auto& Definition = InteractionSpec.Definition.GetMutable<FEGInteractionDef_PlacementMove>();
		Definition.Id = InteractionSpec.Id;
		Definition.InputTag = FGameplayTag::RequestGameplayTag(TEXT("ExtendedGameplay.Test.OriginalInput"));
		Definition.InteractionClass = UEGInteraction_PlacementMove::StaticClass();
		Definition.Spec = Selection.Spec;
		Provider->AddDefinition(InteractionSpec.Definition);
		TStrongObjectPtr<UEGInteraction_PlacementMove> Interaction(NewObject<UEGInteraction_PlacementMove>(System));
		Interaction->InitInteraction(System, InteractionSpec);
		// Stock dispatches apply synchronously but report their outcomes on the next ticker.
		*RunLoop = [this, World, Session, View, Frame, Center, Anchor, Moved, Selection, Interaction,
			Provider, Id = InteractionSpec.Id, CountSpawned, Before, Step = 0, bWaiting = false]() mutable
		{
			if (!TestTrue(TEXT("Trial world remains active"), GEditor->PlayWorld == World)) return true;
			const bool bMove = Step >= 3;
			const int32 Attempt = Step % 3;
			const bool bCancel = Attempt == 1;
			const FVector Origin = Center + FVector(0, 0, 100 + Attempt);
			if (!bWaiting)
			{
				if (Step == 0) Session->CommitHandler = NewObject<UEGPlacementCommit_SpawnActor>(Session);
				if (Step == 3)
				{
					auto* Move = NewObject<UEGPlacementCommit_MoveActor>(Session);
					Move->bMoveWhilePreviewing = true;
					Session->CommitHandler = Move;
				}
				Moved->SetActorLocation(Origin);
				if (bMove)
				{
					Interaction->BeginActivation(Attempt + 1, false);
					if (!TestTrue(TEXT("Interaction starts and claims the move"), Interaction->IsActive()
						&& Provider->IsClaimed(Id) && Session->IsPlacing()
						&& Session->GetSelectionRef().MovedActor == Moved)) return true;
				}
				else if (!TestTrue(TEXT("Start placement"), Session->BeginSession(Selection))) return true;
				Session->SetViewOverride(View);
				Anchor->SetAnchorEnabled(false);
				Session->RefreshPreview();
				TestFalse(TEXT("Disabled anchor rejected"), Session->GetEvaluation().IsValid());
				Anchor->SetAnchorEnabled(true);
				Session->RefreshPreview();
				const auto& Evaluation = Session->GetEvaluationRef();
				if (!TestTrue(TEXT("Anchor across seam"), Evaluation.IsValid() && Evaluation.Pose.Equals(Frame, 0.01))) return true;
				if (bMove) TestTrue(TEXT("Moved during preview"), Moved->GetActorLocation().Equals(Center, 0.01));
				if (bCancel) Session->Cancel();
				else
				{
					Session->Confirm();
					if (!TestTrue(TEXT("Awaiting the applied outcome"), Session->GetState() == EEGPlacementSessionState::AwaitingOutcome)) return true;
				}
				bWaiting = true;
				return false;
			}
			if (Session->IsPlacing() || Session->CommitHandler->GetNumPendingCommits()) return false;
			TestFalse(TEXT("Claim and interaction released"), Interaction->IsActive() || Provider->IsClaimed(Id));
			if (bMove) TestTrue(TEXT("Cancel restores only the uncommitted move"),
				Moved->GetActorLocation().Equals(bCancel ? Origin : Center, 0.01));
			TestEqual(TEXT("Only spawn confirmations create actors"), CountSpawned(), Before + (bMove || Attempt == 2 ? 2 : 1));
			bWaiting = false;
			return ++Step == 6;
		};
		return true;
	}, 60.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Spawn and move outcomes"),
		[RunLoop]() { return !*RunLoop || (*RunLoop)(); }, 30.f));
	if (bCapture)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Placement debug screenshot"), [this, Frame = 0]() mutable
		{
			UWorld* World = GEditor->PlayWorld;
			if (!World || !World->GetGameViewport() || !World->GetGameViewport()->Viewport) return false;
			if (Frame++ == 0) PlanTrialPlacement::DrawSurfaces(*this, *World);
			if (Frame < 8) return false;
			// Slate consumes the debug canvas on paint. Redraw it immediately before the capture.
			World->GetGameViewport()->Viewport->Draw(false);
			const auto Widget = World->GetGameViewport()->GetGameViewportWidget();
			FIntVector Size = FIntVector::ZeroValue;
			TArray<FColor> Pixels;
			if (!TestTrue(TEXT("Read rendered PIE viewport"), Widget.IsValid()
				&& FSlateApplication::Get().TakeScreenshot(Widget.ToSharedRef(), Pixels, Size)
				&& Size.X > 0 && Size.Y > 0 && Pixels.Num() == Size.X * Size.Y)) return true;
			for (auto& Pixel : Pixels) Pixel.A = 255;
			const FString File = FPaths::ProjectSavedDir() / TEXT("PlacementDebug.png");
			TestTrue(TEXT("Save placement debug shot"), FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), Size.X, Size.Y)));
			return true;
		}, 45.f));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Stop placement PIE"), []()
	{
		if (GEditor->PlayWorld) GEditor->RequestEndPlayMap();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Placement teardown"), [] { return !GEditor->PlayWorld; }));
	return true;
}

#endif
