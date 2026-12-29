// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFMessageSubsystem.h"
#include "Messages/EFMessageLibrary.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Testing/EFTestHelpers.h"
#include "UnrealExtendedQuest/EGQuestActionRoutes.h"
#include "UnrealExtendedQuest/EGQuestComponent.h"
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

	// The generic bus can bypass Publish. The consumer must reject invalid payloads too.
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
	TestTrue(TEXT("Publish rare ore using the Blueprint API"), UEFMessageLibrary::PublishGameplayAction(Action));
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

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
