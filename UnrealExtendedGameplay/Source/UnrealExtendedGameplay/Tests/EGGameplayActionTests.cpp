// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "UnrealExtendedGameplay/Systems/Minigames/Chess/Table/EGChessTableActor.h"
#include "UnrealExtendedGameplay/Animation/Events/EGAnimEventComponent.h"
#include "UnrealExtendedGameplay/Combat/EGMeleeDamagePolicy.h"
#include "UnrealExtendedGameplay/Combat/EGMeleeTraceComponent.h"
#include "UnrealExtendedGameplay/EGGameplayMessages.h"
#include "Components/SkeletalMeshComponent.h"
#endif
#include "Components/SceneComponent.h"
#include "EGActionTestInteractable.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFMessageSubsystem.h"
#include "NativeGameplayTags.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/StrongObjectPtr.h"
#include "UnrealExtendedGameplay/InteractionSystem/EGInteractionProviderComponent.h"
#include "UnrealExtendedGameplay/InteractionSystem/EGInteractionSystemComponent.h"
#include "UnrealExtendedGameplay/InteractionSystem/Interactions/EGInteraction_ProviderEvent.h"
#include "UnrealExtendedGameplay/Systems/Placement/Session/EGPlacementCommitHandler.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGActionTestInteraction, "Extended.Gameplay.Test.Action.Interaction");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGActionTestMode, "Extended.Gameplay.Test.Action.Mode");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGInteractionActionTest,
	"UnrealExtendedGameplay.Actions.InteractionCompleted",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGInteractionActionTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	UEFMessageSubsystem* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Messages"), Bus)) return false;
	World->SetGameInstance(Game.Get());

	AActor* Interactor = World->SpawnActor<AActor>();
	AActor* Target = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Interactor"), Interactor) || !TestNotNull(TEXT("Target"), Target)) return false;
	UEGInteractionSystemComponent* System = NewObject<UEGInteractionSystemComponent>(Interactor);
	System->RegisterComponent();
	UEGInteractionProviderComponent* Provider = NewObject<UEGInteractionProviderComponent>(Target);
	Provider->RegisterComponent();
	FEGInteractionSpec Spec;
	Spec.Provider = Provider;
	Spec.Id = TAG_EGActionTestInteraction;
	UEGInteraction_ProviderEvent* Interaction = NewObject<UEGInteraction_ProviderEvent>(System);
	Interaction->InitInteraction(System, Spec);

	TArray<FEFGameplayAction> Actions;
	FEFMessageListenerHandle Listener = Bus->RegisterListener<FEFGameplayAction>(EFGameplayActions::Channel,
		[&Actions, System, Interaction](FGameplayTag, const FEFGameplayAction& Action)
		{
			Actions.Add(Action);
			// A listener reporting the same completion cannot credit it a second time.
			if (Actions.Num() == 1) System->NotifyInteractionEnded(Interaction, false, false);
		});

	System->NotifyInteractionStarted(Interaction);
	System->NotifyInteractionEnded(Interaction, true, false);
	Interaction->NetPolicy = EEGInteractionNetPolicy::LocalOnly;
	Interaction->BeginActivation(1, false);
	Interaction->NetPolicy = EEGInteractionNetPolicy::LocalPredicted;
	Interaction->BeginActivation(2, true);
	Interaction->HandleServerEnded(false);
	TestTrue(TEXT("Cancellation, local-only, prediction and client acknowledgement give no credit"), Actions.IsEmpty());

	Interaction->NetPolicy = EEGInteractionNetPolicy::ServerOnly;
	Interaction->BeginActivation(3, false);
	TestEqual(TEXT("One confirmed interaction"), Actions.Num(), 1);
	Interaction->OnEndedNative.AddLambda([Interaction](bool)
	{
		if (Interaction->GetActivationId() == 4) Interaction->BeginActivation(5, false);
	});
	Interaction->BeginActivation(4, false);
	Listener.Unregister();
	if (!TestEqual(TEXT("A nested activation preserves both completions"), Actions.Num(), 3)) return false;
	const FEFGameplayAction& Action = Actions[0];
	TestTrue(TEXT("Interaction channel payload"), Action.ActionTag == EFGameplayActions::InteractionCompleted);
	TestTrue(TEXT("Interactor and target retained"), Action.Instigator == Interactor && Action.Target == Target);
	TestTrue(TEXT("Interaction ID included"), Action.SourceTags.HasTagExact(Spec.Id));
	TestEqual(TEXT("Interaction context"), Action.ContextName, Spec.Id.GetTagName());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGLegacyInteractionMessageTest, "UnrealExtendedGameplay.Actions.LegacyInteraction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGLegacyInteractionMessageTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus || !World) return false;
	World->SetGameInstance(Game.Get());
	auto* Target = World->SpawnActor<AEGActionTestInteractable>();
	auto* Interactor = World->SpawnActor<AActor>();
	if (!Target || !Interactor) return false;
	TArray<FEFGameplayAction> Actions;
	auto Listener = Bus->RegisterListener<FEFGameplayAction>(EFGameplayActions::Channel,
		[&](FGameplayTag, const FEFGameplayAction& Action) { Actions.Add(Action); });
	const auto Start = [&]() { IEGInteractableInterface::Execute_InteractionStart(Target, Interactor); };
	Start();
	TestTrue(TEXT("A rejected Interact gives no credit"), Actions.IsEmpty());
	Target->bAccept = true;
	Start();
	TestTrue(TEXT("A successful press publishes once"), Actions.Num() == 1 &&
		Actions[0].ActionTag == EFGameplayActions::InteractionCompleted && Actions[0].Target == Target &&
		Actions[0].Instigator == Interactor && Actions[0].ContextName == Target->GetClass()->GetFName());
	Target->UseHold();
	Start();
	IEGInteractableInterface::Execute_InteractionTick(Target, Interactor, .5f);
	IEGInteractableInterface::Execute_InteractionEnd(Target, Interactor);
	TestEqual(TEXT("A cancelled hold gives no credit"), Actions.Num(), 1);
	Start();
	IEGInteractableInterface::Execute_InteractionTick(Target, Interactor, 1.f);
	IEGInteractableInterface::Execute_InteractionTick(Target, Interactor, 1.f);
	Listener.Unregister();
	TestEqual(TEXT("Only crossing the hold threshold completes"), Actions.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGPlacementActionTest,
	"UnrealExtendedGameplay.Actions.PlacementApplied",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGPlacementActionTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		EFTest::FScopedGameInstance Game;
		TStrongObjectPtr<UEGPlacementCommit_MoveActor> Handler;
		FEFMessageListenerHandle Listener;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UWorld* World = State->Game.GetWorld();
	UEFMessageSubsystem* Bus = State->Game.GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Messages"), Bus)) return false;
	World->SetGameInstance(State->Game.Get());
	AActor* Requester = World->SpawnActor<AActor>();
	AActor* Target = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Requester"), Requester) || !TestNotNull(TEXT("Target"), Target)) return false;
	USceneComponent* Root = NewObject<USceneComponent>(Target);
	Target->SetRootComponent(Root);
	Root->RegisterComponent();
	State->Handler.Reset(NewObject<UEGPlacementCommit_MoveActor>());
	const TSharedRef<TArray<FEFGameplayAction>> Actions = MakeShared<TArray<FEFGameplayAction>>();
	State->Listener = Bus->RegisterListener<FEFGameplayAction>(EFGameplayActions::Channel,
		[Actions](FGameplayTag, const FEFGameplayAction& Action) { Actions->Add(Action); });

	FEGPlacementCommitRequest Request;
	Request.Requester = Requester;
	Request.ModeTag = TAG_EGActionTestMode;
	TestEqual(TEXT("Missing actor refused"), State->Handler->Commit(Request, {}).Dispatch, EEGPlacementDispatch::Refused);
	Request.MovedActor = Target;
	TestEqual(TEXT("First move dispatched"), State->Handler->Commit(Request, {}).Dispatch, EEGPlacementDispatch::Dispatched);
	State->Handler->CancelPendingCommits();
	// A rootless actor cannot move. Its dispatched failure must not credit the quest.
	Request.MovedActor = Requester;
	TestEqual(TEXT("Rootless move dispatched"), State->Handler->Commit(Request, {}).Dispatch, EEGPlacementDispatch::Dispatched);
	Request.MovedActor = Target;
	Request.Evaluation.Pose.SetLocation(FVector(100, 0, 0));
	TestEqual(TEXT("Second move dispatched"), State->Handler->Commit(Request, {}).Dispatch, EEGPlacementDispatch::Dispatched);
	TestTrue(TEXT("Second move applied"), Target->GetActorLocation().Equals(Request.Evaluation.Pose.GetLocation()));
	Request.ModeTag = FGameplayTag();
	TestTrue(TEXT("Refusal, cancellation and dispatch alone give no credit"), Actions->IsEmpty());

	// The native handler reports its synchronous result on the next core ticker pass.
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Move completion"),
		[State]() { return State->Handler->GetNumPendingCommits() == 0; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, Actions, Requester, Target]()
	{
		State->Listener.Unregister();
		if (!TestEqual(TEXT("One applied placement"), Actions->Num(), 1)) return;
		const FEFGameplayAction& Action = (*Actions)[0];
		TestTrue(TEXT("Placement channel payload"), Action.ActionTag == EFGameplayActions::PlacementApplied);
		TestTrue(TEXT("Requester and moved actor retained"), Action.Instigator == Requester && Action.Target == Target);
		TestTrue(TEXT("Original mode included"), Action.SourceTags.HasTagExact(TAG_EGActionTestMode));
		TestEqual(TEXT("Placement context"), Action.ContextName, TAG_EGActionTestMode.GetTag().GetTagName());
	}));
	return true;
}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGAnimationAndMeleeMessageTest, "UnrealExtendedGameplay.Actions.AnimationAndMelee",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGAnimationAndMeleeMessageTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!World || !Bus) return false;
	World->SetGameInstance(Game.Get());
	auto* Attacker = World->SpawnActor<AActor>();
	auto* Victim = World->SpawnActor<AActor>();
	if (!Attacker || !Victim) return false;
	auto* Mesh = NewObject<USkeletalMeshComponent>(Attacker);
	auto* A = NewObject<UEGAnimEventComponent>(Attacker);
	auto* B = NewObject<UEGAnimEventComponent>(Attacker);
	A->RegisterComponent();
	B->RegisterComponent();
	TArray<FEGAnimNotifyMessage> Notices;
	auto Notified = Bus->RegisterListener<FEGAnimNotifyMessage>(EGGameplayMessages::AnimNotify,
		[&](FGameplayTag, const FEGAnimNotifyMessage& Message) { Notices.Add(Message); });
	FEGAnimEvent Event;
	Event.Mesh = Mesh;
	Event.Tag = TAG_EGActionTestMode;
	Event.WindowId = EGAnimEvents::NewWindowId();
	Event.Phase = EEGAnimEventPhase::Begin;
	EGAnimEvents::Dispatch(Event);
	TestTrue(TEXT("Both receivers handled the same window"), A->IsWindowActive(Event.Tag) && B->IsWindowActive(Event.Tag));
	Event.Phase = EEGAnimEventPhase::Tick;
	EGAnimEvents::Dispatch(Event);
	Event.Phase = EEGAnimEventPhase::End;
	EGAnimEvents::Dispatch(Event);
	Notified.Unregister();
	TestTrue(TEXT("One shared notice per boundary, no ticks"), Notices.Num() == 2 && Notices[0].Owner == Attacker &&
		Notices[0].Phase == EEGAnimEventPhase::Begin && Notices[1].Phase == EEGAnimEventPhase::End &&
		Notices[1].WindowId == Event.WindowId && !A->IsWindowActive(Event.Tag));

	auto* Trace = NewObject<UEGMeleeTraceComponent>(Attacker);
	Trace->DamagePolicy = nullptr;
	TArray<FEGMeleeHitMessage> Contacts;
	auto HitListener = Bus->RegisterListener<FEGMeleeHitMessage>(EGGameplayMessages::MeleeHit,
		[&](FGameplayTag, const FEGMeleeHitMessage& Message) { Contacts.Add(Message); });
	FEGMeleeHit Hit;
	Hit.WindowId = Event.WindowId;
	Hit.WindowTag = Event.Tag;
	Hit.Target = Victim;
	Hit.bAuthoritative = false;
	Trace->DeliverHits({Hit});
	Hit.bAuthoritative = true;
	Attacker->SetRole(ROLE_AutonomousProxy);
	Trace->DeliverHits({Hit});
	Attacker->SetRole(ROLE_Authority);
	Trace->DeliverHits({Hit});
	HitListener.Unregister();
	TestTrue(TEXT("Contact requires an authoritative sweep and owner"), Contacts.Num() == 1 &&
		Contacts[0].Attacker == Attacker && Contacts[0].Target.Get() == Victim && Contacts[0].WindowId == Event.WindowId);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGChessMessageTest, "UnrealExtendedGameplay.Actions.ChessGameEnded",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGChessMessageTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	UWorld* World = Game.GetWorld();
	if (!Bus || !World) return false;
	World->SetGameInstance(Game.Get());
	auto* Table = World->SpawnActor<AEGChessTableActor>();
	if (!Table) return false;
	Table->GameIndex = 12;
	Table->Phase = EEGChessPhase::Playing;
	TArray<FEGChessGameEndedMessage> Endings;
	int32 Actions = 0;
	auto Listener = Bus->RegisterListener<FEGChessGameEndedMessage>(EGChessMessages::GameEnded,
		[&](FGameplayTag, const FEGChessGameEndedMessage& Message)
		{
			TestTrue(TEXT("Table already finished"), Table->GetPhase() == EEGChessPhase::GameOver);
			Endings.Add(Message);
		});
	auto Action = Bus->RegisterListener<FEFGameplayAction>(EFGameplayActions::Channel,
		[&](FGameplayTag, const FEFGameplayAction&) { ++Actions; });
	FEGChessResult Draw;
	Draw.Result = EEGChessGameResult::Draw;
	Draw.Reason = EEGChessEndReason::Agreement;
	Table->EndGame(Draw);
	Table->OnRep_Result();
	Table->EndGame(Draw);
	Listener.Unregister();
	Action.Unregister();
	TestTrue(TEXT("Replication and redundant finish cannot duplicate a match outcome"), Endings.Num() == 1 &&
		Endings[0].Table == Table && Endings[0].GameIndex == 12 && Endings[0].Plies == 0 &&
		Endings[0].Result.IsDraw() && Endings[0].Result.Reason == EEGChessEndReason::Agreement);
	TestEqual(TEXT("No synthetic player action"), Actions, 0);
	return true;
}
#endif

#endif // WITH_DEV_AUTOMATION_TESTS
