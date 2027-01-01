// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFGameplayTrace.h"
#include "Misc/ScopeExit.h"
#include "EGQuestIOTesterTypes.h"
#include "Messages/EFMessageSubsystem.h"
#include "Messages/EFMessageLibrary.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Testing/EFTestHelpers.h"
#include "UnrealExtendedQuest/EGQuestActionRoutes.h"
#include "UnrealExtendedQuest/EGQuestComponent.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "UnrealExtendedQuest/EGQuestMessages.h"
#include "UnrealExtendedQuest/Events/EGQuestGraphEvents.h"
#include "UnrealExtendedQuest/EGQuestPredicate.h"
#endif
#include "UnrealExtendedQuest/EGQuestEdge.h"
#include "UnrealExtendedQuest/EGQuestGraph.h"
#include "UnrealExtendedQuest/EGQuestFactsSubsystem.h"
#include "UnrealExtendedQuest/EGQuestPluginSettings.h"
#include "UnrealExtendedQuest/EGQuestTracker.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_End.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Objective.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Stage.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Start.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGQuestActionStep, "ExtendedQuest.Test.Action.Step");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGQuestActionOre, "ExtendedQuest.Test.Action.Ore");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGQuestActionIron, "ExtendedQuest.Test.Action.Ore.Iron");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGQuestActionRare, "ExtendedQuest.Test.Action.Rare");

namespace
{
	UEGQuestGraph* MakeActionTestGraph()
	{
		UEGQuestGraph* Graph = NewObject<UEGQuestGraph>();
		Graph->RegenerateGUID();
		Graph->SetDefinitionId(TEXT("Tests.ActionGraph"));
		UEGQuestNode_Start* Start = Graph->ConstructQuestNode<UEGQuestNode_Start>();
		UEGQuestNode_Stage* Stage = Graph->ConstructQuestNode<UEGQuestNode_Stage>();
		UEGQuestNode_Objective* Objective = Graph->ConstructQuestNode<UEGQuestNode_Objective>();
		UEGQuestNode_End* End = Graph->ConstructQuestNode<UEGQuestNode_End>();
		for (UEGQuestNode* Node : TArray<UEGQuestNode*>{Start, Stage, Objective, End})
		{
			Node->RegenerateGUID();
		}
		UEGQuestTracker_EventCount* Counter = NewObject<UEGQuestTracker_EventCount>(Objective);
		Counter->ExactEventTag = TAG_EGQuestActionStep;
		Counter->RequiredCount = 10;
		Objective->SetTracker(Counter);
		Graph->SetNodes({Stage, Objective, End});
		Graph->SetStartNodes({Start});
		Start->SetNodeChildren({FEGQuestEdge(0)});
		Stage->SetNodeChildren({FEGQuestEdge(1)});
		Objective->SetNodeChildren({FEGQuestEdge(2)});
		return Graph;
	}

	void AddActionTestRoute(UEGQuestActionRoutes* Routes, FGameplayTag ActionTag, EEGQuestActionAudience Audience,
		FGameplayTag SourceTag = FGameplayTag())
	{
		FEGQuestActionRoute& Route = Routes->Routes.AddDefaulted_GetRef();
		Route.ActionTag = ActionTag;
		Route.SourceTag = SourceTag;
		Route.QuestEventTag = TAG_EGQuestActionStep;
		Route.Audience = Audience;
	}

	int32 ActionTestCount(const UEGQuestComponent* Component, FGuid RunId)
	{
		FEGQuestViewSnapshot View;
		return Component->FindQuestSnapshot(RunId, View) && View.ActiveObjectives.Num() == 1
			? View.ActiveObjectives[0].Count : INDEX_NONE;
	}
}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestDirectiveMessageTest, "QuestPlugin.Actions.DirectiveMessages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestDirectiveMessageTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	UWorld* World = Game.GetWorld();
	if (!Bus || !World) return false;
	World->SetGameInstance(Game.Get());
	auto* Router = World->GetSubsystem<UEGQuestDirectiveSubsystem>();
	auto* State = World->SpawnActor<AGameStateBase>();
	if (!Router || !State) return false;
	auto* Component = NewObject<UEGQuestComponent>(State);
	auto* Graph = MakeActionTestGraph();
	auto* Stage = CastChecked<UEGQuestNode_Stage>(Graph->GetNodes()[0]);
	FEGQuestDirective Open;
	Open.DirectiveTag = TAG_EGQuestActionOre;
	Open.RoleNames = {TEXT("Door")};
	Open.Magnitude = 2.f;
	Stage->SetActivateDirectives({Open});
	auto* Enter = NewObject<UEGQuestEvent_GameplayNotify>(Stage);
	Enter->SetNotifyTag(TAG_EGQuestActionStep);
	Enter->SetNotifyMagnitude(3.f);
	Stage->SetNodeEnterEvents({Enter});

	auto* Compatibility = NewObject<UEGQuestTestPlatformSink>();
	Router->OnDirective.AddDynamic(Compatibility, &UEGQuestTestPlatformSink::HandleDirective);
	auto* NotifySink = NewObject<UEGQuestTestGameplayNotifySink>();
	Component->OnQuestGameplayNotify.AddDynamic(NotifySink, &UEGQuestTestGameplayNotifySink::HandleNotify);
	const int32 Before = Bus->CountListeners(EGQuestMessages::Directive);
	int32 Filtered = 0, All = 0;
	FDelegateHandle Once;
	Once = Router->Subscribe(FGameplayTagQuery::MakeQuery_MatchTag(TAG_EGQuestActionOre),
		FEGQuestDirectiveNative::FDelegate::CreateLambda([&](FGuid, const FEGQuestDirective& Item, EEGQuestDirectivePhase)
		{
			++Filtered;
			TestTrue(TEXT("Filtered wrapper retains role names"), Item.RoleNames == Open.RoleNames);
			Router->Unsubscribe(Once);
		}));
	const auto Every = Router->Subscribe(FGameplayTagQuery(),
		FEGQuestDirectiveNative::FDelegate::CreateLambda([&](FGuid, const FEGQuestDirective&, EEGQuestDirectivePhase)
		{
			++All;
			TestEqual(TEXT("Blueprint multicast precedes native subscriptions"), Compatibility->Directives.Num(), All);
		}));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	TestEqual(TEXT("One Blueprint bridge and two native subscriptions"), Bus->CountListeners(EGQuestMessages::Directive), Before + 3);
	FEGQuestDirectiveMessage Foreign;
	Foreign.RunId = FGuid::NewGuid();
	Foreign.Directive = Open;
	Bus->PublishFrom(State, EGQuestMessages::Directive, Foreign);
	TestTrue(TEXT("A foreign authority cannot invoke either compatibility path"),
		All == 0 && Filtered == 0 && Compatibility->Directives.IsEmpty());
#endif
	TArray<FEGQuestDirectiveMessage> Directives;
	TArray<FEGQuestGameplayNotifyMessage> Notifications;
	auto DirectiveListener = Bus->RegisterListener<FEGQuestDirectiveMessage>(EGQuestMessages::Directive,
		[&](FGameplayTag, const FEGQuestDirectiveMessage& Message) { Directives.Add(Message); });
	auto NotifyListener = Bus->RegisterListener<FEGQuestGameplayNotifyMessage>(EGQuestMessages::GameplayNotify,
		[&](FGameplayTag, const FEGQuestGameplayNotifyMessage& Message)
		{
			FEGQuestViewSnapshot Projection;
			TestTrue(TEXT("Notification follows projection"), Component->FindQuestSnapshot(Message.RunId, Projection));
			Notifications.Add(Message);
		});
	const auto Id = Component->StartSharedQuest(Graph).RunId;
	Router->Dispatch(Id, {}, EEGQuestDirectivePhase::Activate);
	FEGQuestDirective Other;
	Other.DirectiveTag = TAG_EGQuestActionRare;
	Router->Dispatch(Id, Other, EEGQuestDirectivePhase::Deactivate);
	Router->Dispatch(Id, Open, EEGQuestDirectivePhase::Deactivate);
	Router->Unsubscribe(Every);
	Router->Unsubscribe(Once);
	DirectiveListener.Unregister();
	NotifyListener.Unregister();
	TestTrue(TEXT("Only valid directives and one dispatch per subscription"), Id.IsValid() && All == 3 && Filtered == 1 &&
		Compatibility->Directives.Num() == 3 && Directives.Num() == 3 && Directives[0].RunId == Id &&
		Directives[0].Phase == EEGQuestDirectivePhase::Activate && Directives[0].Directive.Magnitude == 2.f &&
		Directives[2].Phase == EEGQuestDirectivePhase::Deactivate);
	TestTrue(TEXT("One shared and one component notification"), NotifySink->ReceivedInstances.Num() == 1 &&
		Notifications.Num() == 1 && Notifications[0].RunId == Id && Notifications[0].NotifyTag == TAG_EGQuestActionStep &&
		Notifications[0].Magnitude == 3.f);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	TestEqual(TEXT("Only the world-scoped Blueprint bridge remains"), Bus->CountListeners(EGQuestMessages::Directive), Before + 1);
	// Publishing directly from the router exercises the bridge without calling Dispatch.
	Bus->PublishFrom(Router, EGQuestMessages::Directive, Foreign);
	TestTrue(TEXT("Blueprint receives the matching source once after native unsubscribe"),
		Compatibility->Directives.Num() == 4 && Compatibility->DirectiveRuns.Last() == Foreign.RunId && All == 3 && Filtered == 1);
#else
	TestEqual(TEXT("No source-bound handles on legacy Foundation"), Bus->CountListeners(EGQuestMessages::Directive), Before);
#endif
	Router->OnDirective.RemoveDynamic(Compatibility, &UEGQuestTestPlatformSink::HandleDirective);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestFactMessageTest, "QuestPlugin.Actions.FactMessages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestFactMessageTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	UWorld* World = Game.GetWorld();
	if (!Bus || !World) return false;
	World->SetGameInstance(Game.Get());
	auto* Facts = World->GetSubsystem<UEGQuestFactsSubsystem>();
	auto* Player = World->SpawnActor<APlayerState>();
	auto* Other = World->SpawnActor<APlayerState>();
	if (!Facts || !Player || !Other) return false;
	Player->SetPlayerId(11);
	Other->SetPlayerId(22);

	auto* Graph = MakeActionTestGraph();
	auto* Objective = CastChecked<UEGQuestNode_Objective>(Graph->GetNodes()[1]);
	auto* Both = NewObject<UEGQuestTracker_Composite>(Objective);
	auto* Fact = NewObject<UEGQuestTracker_Fact>(Both);
	Fact->FactTag = TAG_EGQuestActionOre;
	Fact->Scope = EEGQuestFactScope::Player;
	auto* Condition = NewObject<UEGQuestTracker_Predicate>(Both);
	auto* Step = NewObject<UEGQuestPredicate_Fact>(Condition);
	Step->FactTag = TAG_EGQuestActionStep;
	Condition->Predicate = Step;
	Both->Children = {Fact, Condition};
	Objective->SetTracker(Both);

	auto* Personal = NewObject<UEGQuestComponent>(Player);
	const int32 Before = Bus->CountListeners(EGQuestMessages::FactChanged);
	const FGuid Id = Personal->StartPrivateQuest(Graph).RunId;
	if (!TestTrue(TEXT("Started private quest"), Id.IsValid())) return false;
	TestEqual(TEXT("Both tracker types subscribed"), Bus->CountListeners(EGQuestMessages::FactChanged), Before + 2);
	TArray<FEGQuestFactChangedMessage> Writes;
	int32 Completions = 0;
	auto Changed = Bus->RegisterListener<FEGQuestFactChangedMessage>(EGQuestMessages::FactChanged,
		[&](FGameplayTag, const FEGQuestFactChangedMessage& Message) { Writes.Add(Message); });
	auto Completed = Bus->RegisterListener<FEGQuestRunChangedMessage>(EGQuestMessages::RunChanged,
		[&](FGameplayTag, const FEGQuestRunChangedMessage& Message)
		{
			if (Message.RunId == Id && Message.LifecycleState == EEGQuestLifecycleState::Completed) ++Completions;
		});
	Facts->SetFact(TAG_EGQuestActionStep, 1);
	Facts->SetFact(TAG_EGQuestActionOre, 1, EEGQuestFactScope::Player, Other);
	Facts->SetFact(TAG_EGQuestActionOre, 1, EEGQuestFactScope::Player, Other);
	TestEqual(TEXT("Another player cannot complete this quest"), Completions, 0);
	Facts->SetFact(TAG_EGQuestActionOre, 1, EEGQuestFactScope::Player, Player);
	Completed.Unregister();
	Changed.Unregister();
	TestTrue(TEXT("Exactly one invalidation per changed fact"), Writes.Num() == 3 && Writes[0].Store == Facts &&
		Writes[0].Scope == EEGQuestFactScope::World && !Writes[0].Player && Writes[1].Player == Other &&
		Writes[2].Scope == EEGQuestFactScope::Player && Writes[2].Player == Player && Writes[2].Tag == TAG_EGQuestActionOre);
	TestEqual(TEXT("One completion from both facts"), Completions, 1);
	TestEqual(TEXT("Completed trackers released their subscriptions"), Bus->CountListeners(EGQuestMessages::FactChanged), Before);
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestActionRoutingTest, "QuestPlugin.Actions.Routing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestActionRoutingTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("Action test world"), World)) return false;
	UEFMessageSubsystem* Messages = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Action bus"), Messages)) return false;
	World->SetGameInstance(Game.Get());
	UEGQuestFactsSubsystem* Facts = World->GetSubsystem<UEGQuestFactsSubsystem>();
	if (!TestNotNull(TEXT("Quest facts"), Facts)) return false;
	TGuardValue<bool> WriteFacts(GetMutableDefault<UEGQuestPluginSettings>()->bGameplayEventsWriteFacts, true);
	AGameStateBase* State = World->SpawnActor<AGameStateBase>();
	APlayerState* Player = World->SpawnActor<APlayerState>();
	APlayerState* OtherPlayer = World->SpawnActor<APlayerState>();
	if (!TestTrue(TEXT("Three quest hosts"), State && Player && OtherPlayer)) return false;
	Player->SetPlayerId(11);
	OtherPlayer->SetPlayerId(22);
	UEGQuestComponent* Personal = NewObject<UEGQuestComponent>(Player);
	UEGQuestComponent* Other = NewObject<UEGQuestComponent>(OtherPlayer);
	UEGQuestComponent* Shared = NewObject<UEGQuestComponent>(State);
	UEGQuestGraph* Graph = MakeActionTestGraph();
	const FGuid PersonalId = Personal->StartPrivateQuest(Graph).RunId;
	const FGuid OtherId = Other->StartPrivateQuest(Graph).RunId;
	const FGuid SharedId = Shared->StartSharedQuest(Graph).RunId;

	FEFGameplayAction Action;
	Action.Instigator = Player;
	Action.Target = OtherPlayer;
	Action.ActionTag = EFGameplayActions::ItemCollected;
	Action.SourceTags.AddTag(TAG_EGQuestActionOre);
	Action.Magnitude = 2;
	TestTrue(TEXT("Publish before opt-in"), Action.Publish());
	TestEqual(TEXT("No route configured"), ActionTestCount(Personal, PersonalId), 0);

	UEGQuestActionRoutes* Routes = NewObject<UEGQuestActionRoutes>();
	AddActionTestRoute(Routes, EFGameplayActions::ItemCollected, EEGQuestActionAudience::Instigator, TAG_EGQuestActionOre);
	AddActionTestRoute(Routes, EFGameplayActions::ItemCollected, EEGQuestActionAudience::Instigator, TAG_EGQuestActionRare);
	AddActionTestRoute(Routes, EFGameplayActions::ItemCollected, EEGQuestActionAudience::Shared, TAG_EGQuestActionRare);
	AddActionTestRoute(Routes, EFGameplayActions::EnemyKilled, EEGQuestActionAudience::Shared);
	Personal->SetGameplayActionRoutes(Routes);
	Personal->SetGameplayActionRoutes(Routes);
	Other->SetGameplayActionRoutes(Routes);
	Shared->SetGameplayActionRoutes(Routes);

	// Generic dispatch must reject an invalid action even on older buses without a catalog.
	FEFGameplayAction Invalid = Action;
	Invalid.Magnitude = 0;
	Messages->BroadcastMessage(EFGameplayActions::Channel, Invalid);
	TestEqual(TEXT("An invalid amount cannot become a completion tick"), ActionTestCount(Personal, PersonalId), 0);

	Action.SourceTags.Reset();
	Action.SourceTags.AddTag(TAG_EGQuestActionIron);
	TestTrue(TEXT("Publish with a child tag"), Action.Publish());
	TestEqual(TEXT("Source match must be exact"), ActionTestCount(Personal, PersonalId), 0);
	Action.SourceTags.AddTag(TAG_EGQuestActionOre);
	Action.SourceTags.AddTag(TAG_EGQuestActionRare);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	TArray<FEGQuestRunChangedMessage> Changes;
	auto Listener = Messages->RegisterListener<FEGQuestRunChangedMessage>(EGQuestMessages::RunChanged,
		[&](FGameplayTag, const FEGQuestRunChangedMessage& Message)
		{
			Changes.Add(Message);
			FEGQuestViewSnapshot View;
			TestTrue(TEXT("Projection already matches the announced revision"), Personal->FindQuestSnapshot(Message.RunId, View) &&
				View.Revision == Message.Revision && ActionTestCount(Personal, Message.RunId) == 2);
		});
	Action.PublisherId = TEXT("Tests.Ore");
	Action.Sequence = 1;
#endif
	TestTrue(TEXT("Publish rare ore using the Blueprint API"), UEFMessageLibrary::PublishGameplayAction(Action));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	TestTrue(TEXT("Repeat dispatch reaches the route"), Action.Publish());
	Listener.Unregister();
	TestTrue(TEXT("One committed private revision despite sequence replay"), Changes.Num() == 1 &&
		Changes[0].RunId == PersonalId && Changes[0].bPrivate && Changes[0].LifecycleState == EEGQuestLifecycleState::Active);
	Action.PublisherId = NAME_None;
	Action.Sequence = 0;
#endif
	TestEqual(TEXT("Overlapping routes and repeated binding deliver once"), ActionTestCount(Personal, PersonalId), 2);
	TestEqual(TEXT("The target gets no private credit"), ActionTestCount(Other, OtherId), 0);
	TestEqual(TEXT("The first match also selects the audience"), ActionTestCount(Shared, SharedId), 0);
	TestEqual(TEXT("Private write goes to the player"), Facts->GetFact(TAG_EGQuestActionStep, EEGQuestFactScope::Player, Player), 2);
	TestEqual(TEXT("Other player's fact untouched"), Facts->GetFact(TAG_EGQuestActionStep, EEGQuestFactScope::Player, OtherPlayer), 0);
	TestEqual(TEXT("No private write to world facts"), Facts->GetFact(TAG_EGQuestActionStep), 0);

	Personal->SetGameplayActionRoutes(nullptr);
	TestTrue(TEXT("Publish with private route unbound"), Action.Publish());
	TestEqual(TEXT("Unbinding stops delivery"), ActionTestCount(Personal, PersonalId), 2);
	Personal->SetGameplayActionRoutes(Routes);
	TestTrue(TEXT("Publish after rebinding"), Action.Publish());
	TestEqual(TEXT("Rebinding restores one delivery"), ActionTestCount(Personal, PersonalId), 4);
	Action.ActionTag = EFGameplayActions::EnemyKilled;
	Action.Magnitude = 1;
	TestTrue(TEXT("Publish shared action"), Action.Publish());
	TestEqual(TEXT("Shared action advances the game state"), ActionTestCount(Shared, SharedId), 1);
	TestEqual(TEXT("One write to the world fact"), Facts->GetFact(TAG_EGQuestActionStep), 1);
	TestEqual(TEXT("Shared action skips private runs"), ActionTestCount(Personal, PersonalId), 4);

	EFTest::FScopedGameInstance OtherGame;
	if (!TestNotNull(TEXT("Second world"), OtherGame.GetWorld())) return false;
	Action.Instigator = OtherGame.GetWorld()->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("Foreign instigator"), Action.Instigator.Get())) return false;
	Action.Target = nullptr;
	Messages->BroadcastMessage(EFGameplayActions::Channel, Action);
	TestEqual(TEXT("Shared credit cannot cross worlds"), ActionTestCount(Shared, SharedId), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestActionRestoreTest, "QuestPlugin.Actions.Restore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestActionRestoreTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	if (!TestNotNull(TEXT("Restore test world"), Game.GetWorld())) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	APlayerState* Player = Game.GetWorld()->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("Private quest host"), Player)) return false;
	UEGQuestGraph* Graph = MakeActionTestGraph();
	UEGQuestActionRoutes* Routes = NewObject<UEGQuestActionRoutes>();
	AddActionTestRoute(Routes, EFGameplayActions::ItemCollected, EEGQuestActionAudience::Instigator);
	UEGQuestComponent* Source = NewObject<UEGQuestComponent>(Player);
	Source->SetGameplayActionRoutes(Routes);
	const FGuid RunId = Source->StartPrivateQuest(Graph).RunId;

	FEFGameplayAction Action;
	Action.ActionTag = EFGameplayActions::ItemCollected;
	Action.Instigator = Player;
	Action.Sequence = 7;
	TestFalse(TEXT("A sequence needs a publisher"), Action.Publish());
	Action.PublisherId = TEXT("Tests.Inventory");
	Action.Sequence = 0;
	TestFalse(TEXT("A publisher needs a positive sequence"), Action.Publish());
	TestEqual(TEXT("Malformed actions do not progress the quest"), ActionTestCount(Source, RunId), 0);
	Action.Sequence = 7;
	TestTrue(TEXT("Publish inventory event"), Action.Publish());
	TestEqual(TEXT("Initial delivery"), ActionTestCount(Source, RunId), 1);

	FEGQuestSaveData Saved;
	if (!TestTrue(TEXT("Extract active run"), Source->ExtractQuestSaveData(Saved))) return false;
	Source->SetGameplayActionRoutes(nullptr);
	UEGQuestComponent* Resumed = NewObject<UEGQuestComponent>(Player);
	if (!TestTrue(TEXT("Restore active run"), Resumed->RestoreQuestSaveData(Saved, {Graph}).WasApplied())) return false;
	Resumed->SetGameplayActionRoutes(Routes);
	TestTrue(TEXT("Republish the saved action"), Action.Publish());
	TestEqual(TEXT("The saved publisher cursor rejects replay"), ActionTestCount(Resumed, RunId), 1);
	++Action.Sequence;
	Action.Publish();
	TestEqual(TEXT("The next sequence progresses normally"), ActionTestCount(Resumed, RunId), 2);
	return true;
}

#if !UE_BUILD_SHIPPING
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestActionTraceTest, "QuestPlugin.Actions.Trace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestActionTraceTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("Trace world"), World)) return false;
	World->SetGameInstance(Game.Get());
	APlayerState* Player = World->SpawnActor<APlayerState>();
	APlayerState* OtherPlayer = World->SpawnActor<APlayerState>();
	if (!TestTrue(TEXT("Trace players"), Player && OtherPlayer)) return false;
	UEGQuestComponent* Host = NewObject<UEGQuestComponent>(Player);
	UEGQuestComponent* Other = NewObject<UEGQuestComponent>(OtherPlayer);
	UEGQuestActionRoutes* Routes = NewObject<UEGQuestActionRoutes>();
	AddActionTestRoute(Routes, EFGameplayActions::ItemCollected, EEGQuestActionAudience::Instigator, TAG_EGQuestActionOre);
	AddActionTestRoute(Routes, EFGameplayActions::ItemCollected, EEGQuestActionAudience::Instigator);
	Host->SetGameplayActionRoutes(Routes);
	Other->SetGameplayActionRoutes(Routes);

	TArray<FEFGameplayTraceEntry> Entries;
	const FDelegateHandle Handle = EFGameplayTrace::OnRecord().AddLambda(
		[&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Entry)
		{
			if (Owner == Game.Get()) Entries.Add(Entry);
		});
	ON_SCOPE_EXIT { EFGameplayTrace::OnRecord().Remove(Handle); };
	const auto FindId = [&](const TCHAR* Stage, EEFTraceOutcome Outcome, const FString& Detail) -> uint64
	{
		for (const FEFGameplayTraceEntry& Entry : Entries)
			if (Entry.Stage == Stage && Entry.Outcome == Outcome && Entry.Detail.Contains(Detail)) return Entry.Id;
		return 0;
	};

	FEFGameplayAction Action;
	Action.Instigator = Player;
	Action.ActionTag = EFGameplayActions::EnemyKilled;
	Action.SourceTags.AddTag(TAG_EGQuestActionOre);
	Action.PublisherId = TEXT("Tests.Inspector");
	Action.Sequence = 1;
	Action.Publish();
	TestTrue(TEXT("No matching rule"), FindId(TEXT("Quest.Route"), EEFTraceOutcome::Rejected, TEXT("NoMatchingRoute")) != 0);
	Entries.Reset();
	Action.ActionTag = EFGameplayActions::ItemCollected;
	Action.Publish();
	TestTrue(TEXT("No active run"), FindId(TEXT("Quest.Result"), EEFTraceOutcome::Skipped, TEXT("NoEligibleRuns")) != 0);
	TestFalse(TEXT("No run means no cursor comparison"), Entries.ContainsByPredicate(
		[](const FEFGameplayTraceEntry& Entry) { return Entry.Outcome == EEFTraceOutcome::Duplicate; }));

	const FGuid RunId = Host->StartPrivateQuest(MakeActionTestGraph()).RunId;
	if (!TestTrue(TEXT("Trace quest started"), RunId.IsValid())) return false;
	UEGQuestTestReentrySink* Sink = NewObject<UEGQuestTestReentrySink>();
	uint64 FirstCallback = 0, QueuedCallback = 0;
	Sink->PublishOnce = [Action, Sink, &FirstCallback, &QueuedCallback]() mutable
	{
		FirstCallback = EFGameplayTrace::Capture().Id;
		Sink->PublishOnce = [&QueuedCallback]() { QueuedCallback = EFGameplayTrace::Capture().Id; };
		Action.Sequence = 2;
		Action.Publish();
	};
	Host->OnGameplayEventAccepted.AddDynamic(Sink, &UEGQuestTestReentrySink::HandleAcceptedEvent);
	Entries.Reset();
	Action.Publish();
	Host->OnGameplayEventAccepted.RemoveDynamic(Sink, &UEGQuestTestReentrySink::HandleAcceptedEvent);
	TestEqual(TEXT("Both dispatches count exactly once"), ActionTestCount(Host, RunId), 2);
	const uint64 First = FindId(TEXT("Quest.Event"), EEFTraceOutcome::Info, TEXT("Sequence=1"));
	const uint64 Second = FindId(TEXT("Quest.Queue"), EEFTraceOutcome::Info, TEXT("Sequence=2"));
	TestTrue(TEXT("Nested publish has a distinct queue ID"), First && Second && First != Second);
	TestEqual(TEXT("Post-commit work inherits the first action"), FirstCallback, First);
	TestEqual(TEXT("Queued post-commit work inherits the nested action"), QueuedCallback, Second);
	TestEqual(TEXT("Dispatch context restored after draining"), EFGameplayTrace::CurrentId(), uint64(0));
	TestEqual(TEXT("Specific row wins"), FindId(TEXT("Quest.Route"), EEFTraceOutcome::Info, TEXT("Routes[0]")), First);
	TestEqual(TEXT("Competing row explained"), FindId(TEXT("Quest.Route"), EEFTraceOutcome::Info, TEXT("shadowed Routes[1]")), First);
	TestTrue(TEXT("Wrong owner cannot count"), FindId(TEXT("Quest.Route"), EEFTraceOutcome::Rejected, TEXT("WrongPlayer")) != 0);
	TestEqual(TEXT("First progress"), FindId(TEXT("Quest.Objective"), EEFTraceOutcome::Changed, TEXT("Count=0 -> 1 / 10")), First);
	TestEqual(TEXT("Queued progress keeps original ID"), FindId(TEXT("Quest.Objective"), EEFTraceOutcome::Changed, TEXT("Count=1 -> 2 / 10")), Second);
	TestEqual(TEXT("Run identity"), FindId(TEXT("Quest.Run"), EEFTraceOutcome::Accepted, RunId.ToString()), First);

	Entries.Reset();
	Action.Publish();
	TestTrue(TEXT("Stale event shows publisher cursor"), FindId(TEXT("Quest.Run"), EEFTraceOutcome::Duplicate, TEXT("Sequence=1 Cursor=2")) != 0);
	TestEqual(TEXT("Replay leaves progress alone"), ActionTestCount(Host, RunId), 2);
	Entries.Reset();
	FEGQuestGameplayEvent Unrelated;
	Unrelated.EventTag = TAG_EGQuestActionRare;
	uint64 DirectCallback = 0;
	Sink->PublishOnce = [&DirectCallback]() { DirectCallback = EFGameplayTrace::Capture().Id; };
	Host->OnGameplayEventAccepted.AddDynamic(Sink, &UEGQuestTestReentrySink::HandleAcceptedEvent);
	Host->NotifyGameplayEvent(Unrelated);
	Host->OnGameplayEventAccepted.RemoveDynamic(Sink, &UEGQuestTestReentrySink::HandleAcceptedEvent);
	TestTrue(TEXT("Direct post-commit work inherits its explicit event ID"), DirectCallback &&
		DirectCallback == FindId(TEXT("Quest.Event"), EEFTraceOutcome::Info, TEXT("Evaluate")));
	TestTrue(TEXT("Direct event has its own no-op trace"), FindId(TEXT("Quest.Run"), EEFTraceOutcome::Skipped, TEXT("NoMatchingObjective")) != 0);

	Entries.Reset();
	Action.Sequence = 3;
	Action.Magnitude = 8;
	Action.Publish();
	const uint64 Final = FindId(TEXT("Quest.Objective"), EEFTraceOutcome::Changed, TEXT("Count=2 -> 10 / 10"));
	TestTrue(TEXT("Final tick survives settlement"), Final != 0);
	TestEqual(TEXT("Completion shares final dispatch ID"), FindId(TEXT("Quest.Run"), EEFTraceOutcome::Accepted, TEXT("State=Completed")), Final);
	TestFalse(TEXT("Authority removal is not a client receipt"), Entries.ContainsByPredicate(
		[](const FEFGameplayTraceEntry& Entry) { return Entry.Stage == TEXT("Quest.Replication"); }));
	return true;
}

#endif // !UE_BUILD_SHIPPING

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
