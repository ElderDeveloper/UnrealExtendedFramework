// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TriggerBox.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "ImageUtils.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFMessageSubsystem.h"
#include "Messages/EFPlayerNoticeComponent.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/EFSettingsSession.h"
#include "NativeGameplayTags.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Systems/Input/EFInputDeviceSubsystem.h"
#include "EFFrameworkMessages.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlanTrialNetworkMessages, "PlanTrial.Messages.NetworkPIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

namespace PlanTrialNetwork
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(SplitJoined, "Game.PlanTrial.SplitJoined");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MenuToggle, "Game.PlanTrial.Settings.MenuToggle");

	struct FSession
	{
		TWeakObjectPtr<UWorld> Host;
		TWeakObjectPtr<UWorld> Clients[2];
		TWeakObjectPtr<ULocalPlayer> Split;
		TWeakObjectPtr<APlayerController> FormerPeer;
		int32 Rejoined = INDEX_NONE;
		TArray<FEFMessageListenerHandle> Handles;
		TArray<TWeakObjectPtr<UEFPlayerNoticeComponent>> Receivers;
		TMap<int32, int32> Notices;
		int32 HostActions = 0;
		int32 ClientActions = 0;
	};

	static APlayerController* ServerPeer(UWorld* Server, APlayerController* Local)
	{
		auto* State = Local ? Local->GetPlayerState<APlayerState>() : nullptr;
		if (!State || !Local->IsLocalController()) return nullptr;
		for (auto It = Server->GetPlayerControllerIterator(); It; ++It)
		{
			auto* Player = It->Get();
			auto* PeerState = Player ? Player->GetPlayerState<APlayerState>() : nullptr;
			if (PeerState && PeerState->GetPlayerId() == State->GetPlayerId() &&
				!Player->IsLocalController() && Player->GetNetConnection()) return Player;
		}
		return nullptr;
	}

	static UEFPlayerNoticeComponent* EnableRoute(APlayerController* Player, FGameplayTag Channel)
	{
		// Match a named controller subobject on both ends, without changing the trial's game mode.
		auto* Route = NewObject<UEFPlayerNoticeComponent>(Player, TEXT("PlanTrialOwnerNotice"));
		Route->SetNetAddressable();
		Route->bEnablePlayerNotices = true;
		Route->AllowedChannels.Add(Channel);
		Route->SetIsReplicated(true);
		Route->RegisterComponent();
		return Route;
	}
}

bool FPlanTrialNetworkMessages::RunTest(const FString&)
{
	using namespace PlanTrialNetwork;
	if (!TestTrue(TEXT("Idle PlanTrial editor"), GEditor && !GEditor->PlayWorld && !IsRunningCommandlet()
		&& FString(FApp::GetProjectName()) == TEXT("PlanTrial"))) return false;
	const auto Trial = MakeShared<FSession>();
	const FGameplayTag Channel = FGameplayTag::RequestGameplayTag(TEXT("Extended.Message.PlayerNotice"));
	// The trial provokes each of these refusals. The log names every one once.
	for (const TCHAR* Reason : { TEXT("(ClientCannotPublish)"), TEXT("(InvalidInstigator)"), TEXT("(InvalidTarget)"),
		TEXT("(WrongWorld)"), TEXT("(NoticeRequiresOwnerRoute)") })
		AddExpectedMessage(Reason, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	FRequestPlaySessionParams Play;
	auto* Settings = NewObject<ULevelEditorPlaySettings>();
	Settings->SetPlayNetMode(PIE_ListenServer);
	Settings->SetRunUnderOneProcess(true);
	Settings->SetPlayNumberOfClients(3); // The first viewport is the listen host.
	Settings->bLaunchSeparateServer = false;
	Play.EditorPlaySettings = Settings;
	Play.bAllowOnlineSubsystem = false;
	Play.StartLocation = FVector(0, 0, 100);
	GEditor->RequestPlaySession(Play);

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Listen server and two connected clients"), [this, Trial, Channel]()
	{
		UWorld* Host = nullptr;
		TArray<UWorld*> Clients;
		for (const auto& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::PIE || !World || !World->HasBegunPlay() || !World->GetGameInstance() ||
				!World->GetGameInstance()->GetFirstLocalPlayerController()) continue;
			if (World->GetNetMode() == NM_ListenServer) Host = World;
			if (World->GetNetMode() == NM_Client) Clients.Add(World);
		}
		if (!Host || Clients.Num() != 2 || !Host->GetGameInstance()->GetFirstLocalPlayerController()->GetPlayerState<APlayerState>()) return false;
		auto* First = ServerPeer(Host, Clients[0]->GetGameInstance()->GetFirstLocalPlayerController());
		auto* Second = ServerPeer(Host, Clients[1]->GetGameInstance()->GetFirstLocalPlayerController());
		if (!First || !Second || First == Second) return false;

		for (UWorld* World : { Host, Clients[0], Clients[1] })
		{
			auto* Bus = UEFMessageSubsystem::Get(World);
			if (!TestNotNull(TEXT("Per-instance subsystem"), Bus)) return true;
			Trial->Handles.Add(Bus->RegisterListener<FEFGameplayAction>(EFGameplayActions::Channel,
				[Trial, bHost = World == Host](FGameplayTag, const FEFGameplayAction&)
				{
					if (bHost) ++Trial->HostActions;
					else ++Trial->ClientActions;
				}));
			Trial->Handles.Add(Bus->RegisterListener<FEFPlayerNotice>(Channel,
				[this, Trial, World](FGameplayTag, const FEFPlayerNotice& Notice)
				{
					auto* Player = Notice.Recipient.Get();
					auto* State = IsValid(Player) ? Player->GetPlayerState<APlayerState>() : nullptr;
					if (TestTrue(TEXT("Only the local owner receives its own value"), State && Player->IsLocalController()
						&& Player->GetWorld() == World && State->GetPlayerId() == Notice.Value && Notice.Sequence == 1))
						++Trial->Notices.FindOrAdd(Notice.Value);
				}));
		}
		// A real split join travels through the client's owning connection. Wait for server
		// acceptance and the replicated controller before publishing an authoritative outcome.
		FString Error;
		Trial->Split = Clients[0]->GetGameInstance()->CreateLocalPlayer(-1, Error, true);
		if (!TestNotNull(TEXT("Request split-screen player"), Trial->Split.Get())) { AddError(Error); return true; }
		Trial->Host = Host;
		Trial->Clients[0] = Clients[0];
		Trial->Clients[1] = Clients[1];
		return true;
	}, 75.f));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Validated split join and authority"), [this, Trial, Channel]()
	{
		if (!TestTrue(TEXT("Listen host remains active"), Trial->Host.IsValid())) return true;
		UWorld* Host = Trial->Host.Get();
		if (!Trial->Split.IsValid() || !Trial->Clients[0].IsValid() || !Trial->Clients[1].IsValid()) return false;
		auto* Split = Trial->Split->GetPlayerController(Trial->Clients[0].Get());
		auto* Primary = Trial->Clients[0]->GetGameInstance()->GetFirstLocalPlayerController();
		auto* Other = Trial->Clients[1]->GetGameInstance()->GetFirstLocalPlayerController();
		auto* Accepted = ServerPeer(Host, Split);
		auto* First = ServerPeer(Host, Primary);
		auto* Second = ServerPeer(Host, Other);
		if (!Accepted || !First || !Second || Accepted == First || Accepted == Second || First == Second) return false;
		auto* Local = Host->GetGameInstance()->GetFirstLocalPlayerController();
		auto* HostBus = UEFMessageSubsystem::Get(Host);
		auto* ClientBus = UEFMessageSubsystem::Get(Split);
		if (!TestTrue(TEXT("Separate instances, shared bus only for split players"), Local && Local->IsLocalController() &&
			HostBus && ClientBus && HostBus != ClientBus && UEFMessageSubsystem::Get(Primary) == ClientBus &&
			UEFMessageSubsystem::Get(Other) != ClientBus && UEFMessageSubsystem::Get(Other) != HostBus)) return true;

		// Real split players share machine settings. A different PIE instance can
		// edit the same scope independently. Keep this probe entirely off disk.
		auto* SharedSettings = Primary->GetGameInstance()->GetSubsystem<UEFModularSettingsSubsystem>();
		if (!TestTrue(TEXT("Both client controllers have local players"), Primary->GetLocalPlayer() && Other->GetLocalPlayer())) return true;
		auto* PrimaryDevice = Primary->GetLocalPlayer()->GetSubsystem<UEFInputDeviceSubsystem>();
		auto* SplitDevice = Trial->Split->GetSubsystem<UEFInputDeviceSubsystem>();
		if (!TestTrue(TEXT("Both players have independent detectors"), PrimaryDevice && SplitDevice && PrimaryDevice != SplitDevice)) return true;
		const auto Changes = MakeShared<TArray<FName>>();
		const auto Foreign = MakeShared<int32>(0);
		auto PrimaryHandle = PrimaryDevice->ListenForDeviceChanges(Primary, [Foreign](FName) { ++*Foreign; });
		auto SplitHandle = SplitDevice->ListenForDeviceChanges(Split, [Changes](FName Key) { Changes->Add(Key); });
		TestTrue(TEXT("Both detectors use Foundation"), PrimaryHandle.IsValid() && SplitHandle.IsValid());
		const auto Previous = SplitDevice->GetCurrentInputDevice();
		const auto Next = Previous == EEFInputDeviceType::Touch ? EEFInputDeviceType::KeyboardMouse : EEFInputDeviceType::Touch;
		SplitDevice->ReportInputDevice(Next);
		SplitDevice->ReportInputDevice(Next);
		// A replay with a different source must not update either player's glyphs or bindings.
		FEFInputDeviceChangedMessage Replay;
		Replay.Device = Next;
		ClientBus->BroadcastMessage(EFFrameworkMessages::InputDeviceChanged, Replay);
		TestTrue(TEXT("One transition, only for the split player"),
			*Foreign == 0 && Changes->Num() == 1 && Changes->Last() == SplitDevice->GetDeviceProfileKey());
		PrimaryHandle.Unregister();
		SplitHandle.Unregister();
		SplitDevice->ReportInputDevice(Previous);
		TestEqual(TEXT("Removed observer stays silent"), Changes->Num(), 1);

		auto* FirstMenu = Primary->GetLocalPlayer()->GetSubsystem<UEFSettingsSession>();
		auto* SplitMenu = Trial->Split->GetSubsystem<UEFSettingsSession>();
		auto* OtherMenu = Other->GetLocalPlayer()->GetSubsystem<UEFSettingsSession>();
		if (!TestTrue(TEXT("Each local player has its own settings session"),
			SharedSettings && FirstMenu && SplitMenu && OtherMenu && FirstMenu != SplitMenu && SplitMenu != OtherMenu && FirstMenu != OtherMenu)) return true;
		auto* Toggle = NewObject<UEFModularSettingsBool>(SharedSettings);
		Toggle->SettingTag = MenuToggle;
		Toggle->SetValue(false);
		Toggle->SaveCurrentValue();
		SharedSettings->RegisterSetting(Toggle);
		const FEFSettingsSessionOptions Machine;
		TestTrue(TEXT("Primary player opens the machine page"), FirstMenu->BeginSettingsSession(Machine));
		TestFalse(TEXT("Split player cannot take over that page"), SplitMenu->BeginSettingsSession(Machine));
		TestTrue(TEXT("Second client is independent"), OtherMenu->BeginSettingsSession(Machine));
		TestTrue(TEXT("First client stages a change"), Toggle->RequestChange(TEXT("true")));
		TestTrue(TEXT("Draft is private to this game instance"), FirstMenu->HasPendingChanges() &&
			FirstMenu->GetSettingsDiff().Num() == 1 && !OtherMenu->HasPendingChanges());
		TestTrue(TEXT("Cancel releases the page and clears the draft"), FirstMenu->DiscardChanges() && !Toggle->Value);
		TestTrue(TEXT("Second local player can now open the page"), SplitMenu->BeginSettingsSession(Machine));
		TestTrue(TEXT("Close the split page"), SplitMenu->DiscardChanges());
		TestTrue(TEXT("Close the other game instance's page"), OtherMenu->DiscardChanges());
		SharedSettings->Settings.Remove(MenuToggle);

		FEFGameplayAction Action;
		Action.ActionTag = SplitJoined;
		Action.Instigator = Split;
		TestFalse(TEXT("Predicted completion"), Action.Publish());
		TestTrue(TEXT("Generic API also rejects the client"), ClientBus->PublishFrom(Split, EFGameplayActions::Channel, Action)
			== EEFMessageResult::InvalidAction);
		Action.Instigator = nullptr;
		TestFalse(TEXT("Missing instigator"), Action.Publish());
		Action.Instigator = Accepted;
		Action.Target = Other;
		TestFalse(TEXT("Cross-world target"), Action.Publish());
		Action.Target = First;
		TestTrue(TEXT("Cross-world producer"), HostBus->PublishFrom(Split, EFGameplayActions::Channel, Action)
			== EEFMessageResult::WrongWorld);
		TestEqual(TEXT("Rejected requests made no progress"), Trial->HostActions, 0);
		TestTrue(TEXT("Server confirms the new player"), Action.PublishFrom(Accepted));

		auto* Disabled = NewObject<UEFPlayerNoticeComponent>(Local);
		Disabled->RegisterComponent();
		TestFalse(TEXT("Disabled by default"), Disabled->GetIsReplicated() || Disabled->SendPlayerNotice(Channel, 1, 0));
		TestTrue(TEXT("Generic API cannot forge a notice"), HostBus->PublishFrom(Local, Channel, FEFPlayerNotice())
			== EEFMessageResult::Unauthorized);
		// Use the same sequence on four independent owner routes, including both split players.
		for (APlayerController* Player : { Local, Primary, Split, Other })
		{
			if (!TestNotNull(TEXT("Owner has a player ID"), Player->GetPlayerState<APlayerState>())) return true;
			auto* Recipient = EnableRoute(Player, Channel);
			Trial->Receivers.Add(Recipient);
			auto* Sender = Recipient;
			if (Player != Local)
			{
				TestFalse(TEXT("Client cannot echo"), Recipient->SendPlayerNotice(Channel, 1, 0));
				Sender = EnableRoute(ServerPeer(Host, Player), Channel);
			}
			TestFalse(TEXT("Unlisted route"), Sender->SendPlayerNotice(EFGameplayActions::Channel, 1, 0));
			TestTrue(TEXT("One owner notification"), Sender->SendPlayerNotice(Channel, 1, Player->GetPlayerState<APlayerState>()->GetPlayerId()));
			TestFalse(TEXT("No duplicate send"), Sender->SendPlayerNotice(Channel, 1, 0));
		}
		return true;
	}, 45.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Owner RPCs including split screen"), [this, Trial, Channel]()
	{
		if (!TestEqual(TEXT("All four routes created"), Trial->Receivers.Num(), 4)) return true;
		if (Trial->Notices.Num() != 4) return false;
		for (const auto& Receiver : Trial->Receivers)
			TestTrue(TEXT("OnRep after the same RPC is coalesced"), Receiver.IsValid() && !Receiver->ReceiveReplicatedNotice(Channel, 1, 0));
		for (const auto& Entry : Trial->Notices) TestEqual(TEXT("Exactly once per owner"), Entry.Value, 1);
		TestEqual(TEXT("One authority action"), Trial->HostActions, 1);
		TestEqual(TEXT("Action never mirrored to clients"), Trial->ClientActions, 0);
		// Disconnect the split player's child connection while the primary stays online.
		if (!Trial->Host.IsValid() || !Trial->Split.IsValid() || !Trial->Clients[0].IsValid()) return true;
		auto* Client = Trial->Clients[0].Get();
		Trial->FormerPeer = ServerPeer(Trial->Host.Get(), Trial->Split->GetPlayerController(Client));
		TestTrue(TEXT("Remove split player"), Client->GetGameInstance()->RemoveLocalPlayer(Trial->Split.Get()));
		Trial->Split.Reset();
		Trial->Notices.Reset();
		return true;
	}, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Old child connection closed"), [this, Trial]()
	{
		if (!Trial->Clients[0].IsValid() || !Trial->Host.IsValid()) return true;
		auto* Game = Trial->Clients[0]->GetGameInstance();
		if (Trial->FormerPeer.IsValid() || Game->GetLocalPlayers().Num() != 1) return false;
		FString Error;
		Trial->Split = Game->CreateLocalPlayer(-1, Error, true);
		if (!TestNotNull(TEXT("Rejoin split player"), Trial->Split.Get())) AddError(Error);
		return true;
	}, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Fresh notice sequence after reconnect"), [this, Trial, Channel]()
	{
		if (!Trial->Split.IsValid() || !Trial->Clients[0].IsValid() || !Trial->Host.IsValid()) return false;
		auto* Player = Trial->Split->GetPlayerController(Trial->Clients[0].Get());
		auto* Peer = ServerPeer(Trial->Host.Get(), Player);
		if (!Peer) return false;
		if (Trial->Rejoined == INDEX_NONE)
		{
			TestTrue(TEXT("Late connection has no replay"), Trial->Notices.IsEmpty());
			Trial->Rejoined = Player->GetPlayerState<APlayerState>()->GetPlayerId();
			EnableRoute(Player, Channel);
			auto* Sender = EnableRoute(Peer, Channel);
			TestTrue(TEXT("Sequence restarts with controller"), Sender->SendPlayerNotice(Channel, 1, Trial->Rejoined));
		}
		if (Trial->Notices.IsEmpty()) return false;
		TestTrue(TEXT("Only rejoined owner receives new notice"),
			Trial->Notices.Num() == 1 && Trial->Notices.FindRef(Trial->Rejoined) == 1);
		return true;
	}, 45.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([Trial]()
	{
		for (auto& Handle : Trial->Handles) Handle.Unregister();
		if (GEditor->PlayWorld) GEditor->RequestEndPlayMap();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Network teardown"), [] { return !GEditor->PlayWorld; }));
	return true;
}

#endif
