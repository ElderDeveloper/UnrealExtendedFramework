// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Misc/AutomationTest.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "NativeGameplayTags.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Templates/Function.h"
#include "UObject/Class.h"
#include "UnrealExtendedQuest/EGQuestComponent.h"
#include "UnrealExtendedQuest/EGQuestEdge.h"
#include "UnrealExtendedQuest/EGQuestGraph.h"
#include "UnrealExtendedQuest/EGQuestSimulator.h"
#include "UnrealExtendedQuest/EGQuestTracker.h"
#include "UnrealExtendedQuest/EGQuestTypes.h"
#include "UnrealExtendedQuest/Events/EGQuestGraphEvents.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_End.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Objective.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Stage.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode_Start.h"
#include "UnrealExtendedQuest/Tests/EGQuestIOTesterTypes.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGQuestSaveTestStep, "ExtendedQuest.Test.Save.Step");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGQuestSaveTestSecondStep, "ExtendedQuest.Test.Save.SecondStep");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGQuestSaveTestEnter, "ExtendedQuest.Test.Save.Enter");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGQuestSaveTestReward, "ExtendedQuest.Test.Save.Reward");

namespace
{
	UEGQuestGraph* MakeSaveTestGraph(TFunctionRef<void(UEGQuestNode_Objective*)> Configure)
	{
		UEGQuestGraph* Graph = NewObject<UEGQuestGraph>();
		Graph->RegenerateGUID();
		Graph->SetDefinitionId(TEXT("Tests.SaveGraph"));
		UEGQuestNode_Start* Start = Graph->ConstructQuestNode<UEGQuestNode_Start>();
		UEGQuestNode_Stage* Stage = Graph->ConstructQuestNode<UEGQuestNode_Stage>();
		UEGQuestNode_Objective* Objective = Graph->ConstructQuestNode<UEGQuestNode_Objective>();
		UEGQuestNode_End* End = Graph->ConstructQuestNode<UEGQuestNode_End>();
		for (UEGQuestNode* Node : TArray<UEGQuestNode*>{Start, Stage, Objective, End})
		{
			Node->RegenerateGUID();
		}

		Configure(Objective);
		UEGQuestEvent_GameplayNotify* Enter = NewObject<UEGQuestEvent_GameplayNotify>(Stage);
		Enter->SetNotifyTag(TAG_EGQuestSaveTestEnter);
		Stage->SetNodeEnterEvents({Enter});
		UEGQuestEvent_GameplayNotify* Reward = NewObject<UEGQuestEvent_GameplayNotify>(Objective);
		Reward->SetNotifyTag(TAG_EGQuestSaveTestReward);
		Objective->SetSuccessEvents({Reward});

		Graph->SetNodes({Stage, Objective, End});
		Graph->SetStartNodes({Start});
		Start->SetNodeChildren({FEGQuestEdge(0)});
		Stage->SetNodeChildren({FEGQuestEdge(1)});
		Objective->SetNodeChildren({FEGQuestEdge(2)});
		return Graph;
	}

	void ConfigureSaveCounter(UEGQuestNode_Objective* Objective)
	{
		UEGQuestTracker_EventCount* Counter = NewObject<UEGQuestTracker_EventCount>(Objective);
		Counter->ExactEventTag = TAG_EGQuestSaveTestStep;
		Counter->RequiredCount = 3;
		Objective->SetTracker(Counter);
	}

	// Exercise tagged properties with the same name/object proxy used by SaveGameToMemory.
	bool RoundTripQuestSave(FEGQuestSaveData& InData, FEGQuestSaveData& OutData)
	{
		TArray<uint8> Bytes;
		{
			FMemoryWriter Writer(Bytes, true);
			FObjectAndNameAsStringProxyArchive Archive(Writer, false);
			FEGQuestSaveData::StaticStruct()->SerializeItem(Archive, &InData, nullptr);
			if (Archive.IsError()) return false;
		}
		FMemoryReader Reader(Bytes, true);
		FObjectAndNameAsStringProxyArchive Archive(Reader, false);
		FEGQuestSaveData::StaticStruct()->SerializeItem(Archive, &OutData, nullptr);
		return !Archive.IsError() && Reader.AtEnd();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestSaveResumeTest,
	"QuestPlugin.Save.ResumeCounter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestSaveResumeTest::RunTest(const FString& Parameters)
{
	UEGQuestGraph* Graph = MakeSaveTestGraph(&ConfigureSaveCounter);
	const FGuid StageId = Graph->GetNodeGUIDForIndex(0);
	const FGuid ObjectiveId = Graph->GetNodeGUIDForIndex(1);
	if (!TestEqual(TEXT("Stage GUID resolves to its index"), Graph->GetNodeIndexForGUID(StageId), 0)) return false;
	if (!TestEqual(TEXT("Objective GUID resolves to its index"), Graph->GetNodeIndexForGUID(ObjectiveId), 1)) return false;
	UEGQuestComponent* Source = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	UEGQuestTestGameplayNotifySink* Sink = NewObject<UEGQuestTestGameplayNotifySink>();
	Source->OnQuestGameplayNotify.AddDynamic(Sink, &UEGQuestTestGameplayNotifySink::HandleNotify);
	const FEGQuestOperationResult Start = Source->StartSharedQuest(Graph);
	if (!TestTrue(TEXT("Counter quest started"), Start.IsValid())) return false;
	TestTrue(TEXT("Fresh start fires stage entry"), Sink->ReceivedTags.Contains(TAG_EGQuestSaveTestEnter));

	FEGQuestGameplayEvent Step;
	Step.EventTag = TAG_EGQuestSaveTestStep;
	Step.PublisherId = TEXT("Tests.Counter");
	Step.Sequence = 1;
	TestTrue(TEXT("First event applied"), Source->NotifyGameplayEvent(Step).WasApplied());
	Step.Sequence = 2;
	TestTrue(TEXT("Second event applied"), Source->NotifyGameplayEvent(Step).WasApplied());

	FEGQuestSaveData Saved;
	FEGQuestSaveData Loaded;
	if (!TestTrue(TEXT("Extract active quest"), Source->ExtractQuestSaveData(Saved))) return false;
	if (!TestTrue(TEXT("Serialize and deserialize quest state"), RoundTripQuestSave(Saved, Loaded))) return false;
	if (!TestEqual(TEXT("One persisted run"), Loaded.Runs.Num(), 1)) return false;
	TestEqual(TEXT("Run identity survived serialization"), Loaded.Runs[0].QuestInstanceGuid, Start.RunId);
	const TArray<FName> Definitions = UEGQuestComponent::GetSavedQuestDefinitionIds(Loaded);
	if (!TestEqual(TEXT("One definition to resolve"), Definitions.Num(), 1)) return false;
	TestEqual(TEXT("Resolve the saved definition by ID"), Definitions[0], Graph->GetDefinitionId());

	UEGQuestComponent* Resumed = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	Resumed->OnQuestGameplayNotify.AddDynamic(Sink, &UEGQuestTestGameplayNotifySink::HandleNotify);
	Resumed->OnQuestStarted.AddDynamic(Sink, &UEGQuestTestGameplayNotifySink::HandleStarted);
	Resumed->OnQuestRestored.AddDynamic(Sink, &UEGQuestTestGameplayNotifySink::HandleRestored);
	if (!TestTrue(TEXT("Restore on fresh authority"), Resumed->RestoreQuestSaveData(Loaded, {Graph}).WasApplied())) return false;
	TestEqual(TEXT("Restoration did not replay stage entry"), Sink->ReceivedTags.Num(), 1);
	TestTrue(TEXT("No authority start on resume"), Sink->StartedRuns.IsEmpty());
	if (!TestEqual(TEXT("One restore event"), Sink->RestoredRuns.Num(), 1)) return false;
	TestEqual(TEXT("Restore event identifies the run"), Sink->RestoredRuns[0], Start.RunId);
	FEGQuestViewSnapshot View;
	if (!TestTrue(TEXT("Original run is visible"), Resumed->FindQuestSnapshot(Start.RunId, View))) return false;
	if (!TestEqual(TEXT("One restored objective"), View.ActiveObjectives.Num(), 1)) return false;
	TestEqual(TEXT("Restored stage matches the definition"), View.ActiveNodeGuid, StageId);
	TestEqual(TEXT("First objective matches the definition"), View.ActiveObjectives[0].Guid, ObjectiveId);
	TestEqual(TEXT("Restored progress"), View.ActiveObjectives[0].Count, 2);
	TestEqual(TEXT("Restored target"), View.ActiveObjectives[0].RequiredCount, 3);
	const int32 Revision = View.Revision;

	TestEqual(TEXT("Replaying sequence two is a no-op"), Resumed->NotifyGameplayEvent(Step).Status,
		EEGQuestOperationStatus::AcceptedNoChange);
	if (!TestTrue(TEXT("Run retained after replay"), Resumed->FindQuestSnapshot(Start.RunId, View))) return false;
	TestEqual(TEXT("Replay preserves revision"), View.Revision, Revision);
	if (!TestEqual(TEXT("Replay leaves objective active"), View.ActiveObjectives.Num(), 1)) return false;
	TestEqual(TEXT("Replay preserves progress"), View.ActiveObjectives[0].Count, 2);
	TestEqual(TEXT("Replay issues no reward"), Sink->ReceivedTags.Num(), 1);

	Step.Sequence = 3;
	TestTrue(TEXT("Next sequence applied"), Resumed->NotifyGameplayEvent(Step).WasApplied());
	if (!TestTrue(TEXT("Completed run remains queryable"), Resumed->FindQuestSnapshot(Start.RunId, View))) return false;
	TestEqual(TEXT("Third event completes quest"), View.LifecycleState, EEGQuestLifecycleState::Completed);
	TestTrue(TEXT("Resumed evaluator issues reward"), Sink->ReceivedTags.Contains(TAG_EGQuestSaveTestReward));
	Resumed->NotifyGameplayEvent(Step);
	TestEqual(TEXT("Only the initial entry and one reward fired"), Sink->ReceivedTags.Num(), 2);
	TestTrue(TEXT("Extract after completion"), Resumed->ExtractQuestSaveData(Saved));
	TestTrue(TEXT("Terminal history is excluded from the active save"), Saved.Runs.IsEmpty());
	TestTrue(TEXT("Terminal tracks are excluded too"), Saved.Tracks.IsEmpty());
	UEGQuestComponent* Empty = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	TestEqual(TEXT("An empty save is a no-op"), Empty->RestoreQuestSaveData(Saved, {}).Status,
		EEGQuestOperationStatus::AcceptedNoChange);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestSaveValidationTest,
	"QuestPlugin.Save.ValidateBeforeRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestSaveValidationTest::RunTest(const FString& Parameters)
{
	UEGQuestGraph* Graph = MakeSaveTestGraph(&ConfigureSaveCounter);
	UEGQuestComponent* Source = NewObject<UEGQuestComponent>(NewObject<APlayerState>());
	const FEGQuestOperationResult Start = Source->StartPrivateQuest(Graph);
	if (!TestTrue(TEXT("Private counter started"), Start.IsValid())) return false;
	FEGQuestSaveData Data;
	if (!TestTrue(TEXT("Extract private run"), Source->ExtractQuestSaveData(Data))) return false;
	if (!TestEqual(TEXT("One private run saved"), Data.Runs.Num(), 1)) return false;

	UEGQuestComponent* Shared = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	TestFalse(TEXT("A shared host cannot import a private run"), Shared->RestoreQuestSaveData(Data, {Graph}).IsSuccess());
	TestTrue(TEXT("No private state published"), Shared->GetSharedQuestSnapshots().IsEmpty());

	UEGQuestComponent* Target = NewObject<UEGQuestComponent>(NewObject<APlayerState>());
	FEGQuestSaveData Invalid = Data;
	++Invalid.Version;
	TestFalse(TEXT("Unknown schema rejected"), Target->RestoreQuestSaveData(Invalid, {Graph}).IsSuccess());
	const FEGQuestOperationResult Missing = Target->RestoreQuestSaveData(Data, {});
	TestEqual(TEXT("Missing definition rejected"), Missing.Status, EEGQuestOperationStatus::Rejected);
	TestEqual(TEXT("Missing definition reported"), Missing.Diagnostic, FName(TEXT("MissingDefinition")));
	Invalid = Data;
	{
		FEGQuestRunRecord& Run = Invalid.Runs[0];
		Run.ActiveNodeGuid = FGuid::NewGuid();
		for (FEGQuestTrackState& Track : Run.Tracks)
		{
			if (Track.TrackType == EEGQuestTrackType::Main) Track.ActiveNodeGuid = Run.ActiveNodeGuid;
		}
	}
	TestFalse(TEXT("Unknown active stage rejected"), Target->RestoreQuestSaveData(Invalid, {Graph}).IsSuccess());
	Invalid = Data;
	Invalid.Runs.Add(Data.Runs[0]);
	TestFalse(TEXT("Duplicate run IDs rejected"), Target->RestoreQuestSaveData(Invalid, {Graph}).IsSuccess());
	Invalid = Data;
	if (!TestEqual(TEXT("Single main track"), Invalid.Tracks.Num(), 1)) return false;
	++Invalid.Tracks[0].DefinitionVersion;
	const FEGQuestOperationResult Mismatch = Target->RestoreQuestSaveData(Invalid, {Graph});
	TestEqual(TEXT("Incompatible graph version rejected"), Mismatch.Status, EEGQuestOperationStatus::Rejected);
	TestEqual(TEXT("Graph version mismatch reported"), Mismatch.Diagnostic, FName(TEXT("IncompatibleDefinition")));
	Invalid = Data;
	const FGuid ObjectiveId = Graph->GetNodeGUIDForIndex(1);
	FEGQuestTrackerCheckpoint* State = Invalid.Tracks[0].Pending.Find(ObjectiveId);
	if (!TestNotNull(TEXT("Pending tracker state"), State)) return false;
	State->Flags = {2};
	TestFalse(TEXT("Invalid tracker flag rejected"), Target->RestoreQuestSaveData(Invalid, {Graph}).IsSuccess());
	State->Flags = {1};
	TestFalse(TEXT("A pending objective cannot have a satisfied root"), Target->RestoreQuestSaveData(Invalid, {Graph}).IsSuccess());
	State->Flags.Reset();
	TestFalse(TEXT("Truncated tracker flags rejected"), Target->RestoreQuestSaveData(Invalid, {Graph}).IsSuccess());
	TestTrue(TEXT("Failed batch publishes no partial run"), Target->GetPrivateQuestSnapshots().IsEmpty());
	const FEGQuestOperationResult Retry = Target->RestoreQuestSaveData(Data, {Graph});
	TestTrue(TEXT("Valid retry succeeds"), Retry.WasApplied());
	TestTrue(TEXT("Restore reports the affected run"), Retry.AffectedElementGuids.Contains(Start.RunId));
	TestEqual(TEXT("Private projection contains one run"), Target->GetPrivateQuestSnapshots().Num(), 1);
	TestTrue(TEXT("No shared projection"), Target->GetSharedQuestSnapshots().IsEmpty());

	UEGQuestComponent* Busy = NewObject<UEGQuestComponent>(NewObject<APlayerState>());
	const FEGQuestOperationResult Existing = Busy->StartPrivateQuest(Graph);
	if (!TestTrue(TEXT("Unrelated run started"), Existing.IsValid())) return false;
	TestFalse(TEXT("Restore requires an empty target"), Busy->RestoreQuestSaveData(Data, {Graph}).IsSuccess());
	FEGQuestViewSnapshot View;
	TestTrue(TEXT("Original run remains visible"), Busy->FindQuestSnapshot(Existing.RunId, View));
	TestFalse(TEXT("Incoming run is absent"), Busy->FindQuestSnapshot(Start.RunId, View));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestSaveTimerTest,
	"QuestPlugin.Save.RemainingTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestSaveTimerTest::RunTest(const FString& Parameters)
{
	UEGQuestGraph* Graph = MakeSaveTestGraph([](UEGQuestNode_Objective* Objective)
	{
		UEGQuestTracker_Timer* Timer = NewObject<UEGQuestTracker_Timer>(Objective);
		Timer->DurationSeconds = 5.0;
		Objective->SetTracker(Timer);
	});
	UEGQuestComponent* Source = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	const TSharedPtr<FEGQuestSimulationClock> OldClock = MakeShared<FEGQuestSimulationClock>(100.0);
	Source->SetQuestClock(OldClock);
	const FEGQuestOperationResult Start = Source->StartSharedQuest(Graph);
	if (!TestTrue(TEXT("Timed quest started"), Start.IsValid())) return false;
	OldClock->Advance(2.0);
	FEGQuestSaveData Saved;
	if (!TestTrue(TEXT("Save with three seconds remaining"), Source->ExtractQuestSaveData(Saved))) return false;

	UEGQuestComponent* Resumed = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	const TSharedPtr<FEGQuestSimulationClock> NewClock = MakeShared<FEGQuestSimulationClock>(10.0);
	Resumed->SetQuestClock(NewClock);
	FEGQuestSaveData Invalid = Saved;
	if (!TestEqual(TEXT("One timed quest"), Invalid.Runs.Num(), 1)) return false;
	FEGQuestRunRecord& Run = Invalid.Runs[0];
	if (!TestEqual(TEXT("One timer objective"), Run.ActiveObjectives.Num(), 1)) return false;
	TestEqual(TEXT("Deadline was captured"), Run.ActiveObjectives[0].TrackerEndServerTime, 105.0);
	Run.ActiveObjectives[0].TrackerEndServerTime = 0.0;
	for (FEGQuestTrackState& Track : Run.Tracks)
	{
		for (FEGQuestSnapshotObjective& Line : Track.ActiveObjectives) Line.TrackerEndServerTime = 0.0;
	}
	TestFalse(TEXT("A timer cannot resume without a deadline"), Resumed->RestoreQuestSaveData(Invalid, {Graph}).IsSuccess());
	if (!TestTrue(TEXT("Restore into a new clock"), Resumed->RestoreQuestSaveData(Saved, {Graph}).WasApplied())) return false;
	FEGQuestViewSnapshot View;
	NewClock->Set(12.5);
	Resumed->PulseActiveTrackers();
	if (!TestTrue(TEXT("Timer run is visible"), Resumed->FindQuestSnapshot(Start.RunId, View))) return false;
	TestEqual(TEXT("Timer has half a second left"), View.LifecycleState, EEGQuestLifecycleState::Active);
	NewClock->Set(13.0);
	Resumed->PulseActiveTrackers();
	if (!TestTrue(TEXT("Timer result is visible"), Resumed->FindQuestSnapshot(Start.RunId, View))) return false;
	TestEqual(TEXT("Only the remaining duration elapses"), View.LifecycleState, EEGQuestLifecycleState::Completed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestSaveCompositeTest,
	"QuestPlugin.Save.CompositeChildren",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestSaveCompositeTest::RunTest(const FString& Parameters)
{
	UEGQuestGraph* Graph = MakeSaveTestGraph([](UEGQuestNode_Objective* Objective)
	{
		UEGQuestTracker_Composite* All = NewObject<UEGQuestTracker_Composite>(Objective);
		All->Mode = EEGQuestCompositeMode::All;
		UEGQuestTracker_EventCount* First = NewObject<UEGQuestTracker_EventCount>(All);
		First->ExactEventTag = TAG_EGQuestSaveTestStep;
		UEGQuestTracker_EventCount* Second = NewObject<UEGQuestTracker_EventCount>(All);
		Second->ExactEventTag = TAG_EGQuestSaveTestSecondStep;
		All->Children = {First, Second};
		Objective->SetTracker(All);
	});
	UEGQuestComponent* Source = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	const FEGQuestOperationResult Start = Source->StartSharedQuest(Graph);
	if (!TestTrue(TEXT("Composite quest started"), Start.IsValid())) return false;
	FEGQuestGameplayEvent Event;
	Event.EventTag = TAG_EGQuestSaveTestStep;
	TestTrue(TEXT("First child satisfied"), Source->NotifyGameplayEvent(Event).WasApplied());
	FEGQuestSaveData Saved;
	FEGQuestSaveData Loaded;
	if (!TestTrue(TEXT("Extract composite"), Source->ExtractQuestSaveData(Saved))) return false;
	if (!TestTrue(TEXT("Serialize composite"), RoundTripQuestSave(Saved, Loaded))) return false;

	UEGQuestComponent* Target = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	if (!TestTrue(TEXT("Resume partial composite"), Target->RestoreQuestSaveData(Loaded, {Graph}).WasApplied())) return false;
	// Sequence is zero. Only the restored child state can suppress this repeat.
	TestEqual(TEXT("Satisfied child ignores repeat"), Target->NotifyGameplayEvent(Event).Status,
		EEGQuestOperationStatus::AcceptedNoChange);
	Event.EventTag = TAG_EGQuestSaveTestSecondStep;
	TestTrue(TEXT("Second child accepts its event"), Target->NotifyGameplayEvent(Event).WasApplied());
	FEGQuestViewSnapshot View;
	if (!TestTrue(TEXT("Composite result is visible"), Target->FindQuestSnapshot(Start.RunId, View))) return false;
	TestEqual(TEXT("Both children satisfied across save and load"), View.LifecycleState, EEGQuestLifecycleState::Completed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestSaveSentinelTest,
	"QuestPlugin.Save.MainAndSentinel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestSaveSentinelTest::RunTest(const FString& Parameters)
{
	UEGQuestGraph* Graph = MakeSaveTestGraph(&ConfigureSaveCounter);
	// The main track needs three events. Two alarms on the sentinel fail the whole quest.
	UEGQuestNode_Start* Watcher = Graph->ConstructQuestNode<UEGQuestNode_Start>();
	UEGQuestNode_Stage* Stage = Graph->ConstructQuestNode<UEGQuestNode_Stage>();
	UEGQuestNode_Objective* Objective = Graph->ConstructQuestNode<UEGQuestNode_Objective>();
	UEGQuestNode_End* End = Graph->ConstructQuestNode<UEGQuestNode_End>();
	for (UEGQuestNode* Node : TArray<UEGQuestNode*>{Watcher, Stage, Objective, End})
	{
		Node->RegenerateGUID();
	}
	Watcher->SetTrackType(EEGQuestTrackType::Sentinel);
	Watcher->SetTrackName(TEXT("Watcher"));
	Watcher->SetEntryPriority(1);
	UEGQuestTracker_EventCount* Alarm = NewObject<UEGQuestTracker_EventCount>(Objective);
	Alarm->ExactEventTag = TAG_EGQuestSaveTestSecondStep;
	Alarm->RequiredCount = 2;
	Alarm->OutcomeOnSatisfied = EEGQuestObjectiveOutcome::Failed;
	Objective->SetFailureTracker(Alarm);
	End->SetQuestResult(EEGQuestResult::Failed);
	TArray<UEGQuestNode*> Nodes = Graph->GetNodes();
	Watcher->SetNodeChildren({FEGQuestEdge(Nodes.Add(Stage))});
	Stage->SetNodeChildren({FEGQuestEdge(Nodes.Add(Objective))});
	FEGQuestEdge Fail(Nodes.Add(End));
	Fail.Outcome = EEGQuestArrowOutcome::Fail;
	Objective->SetNodeChildren({Fail});
	Graph->SetNodes(Nodes);
	Graph->SetStartNodes({Graph->GetStartNodes()[0], Watcher});

	UEGQuestComponent* Source = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	const FEGQuestOperationResult Start = Source->StartSharedQuest(Graph);
	if (!TestTrue(TEXT("Multi-track quest started"), Start.IsValid())) return false;
	FEGQuestGameplayEvent Step;
	Step.EventTag = TAG_EGQuestSaveTestStep;
	FEGQuestGameplayEvent Alert;
	Alert.EventTag = TAG_EGQuestSaveTestSecondStep;
	TestTrue(TEXT("Main progress recorded"), Source->NotifyGameplayEvent(Step).WasApplied());
	TestTrue(TEXT("First alarm recorded"), Source->NotifyGameplayEvent(Alert).WasApplied());
	FEGQuestSaveData Saved;
	if (!TestTrue(TEXT("Capture both tracks"), Source->ExtractQuestSaveData(Saved))) return false;
	TestEqual(TEXT("One checkpoint per track"), Saved.Tracks.Num(), 2);

	UEGQuestComponent* Target = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	if (!TestTrue(TEXT("Restore both tracks"), Target->RestoreQuestSaveData(Saved, {Graph}).WasApplied())) return false;
	TestTrue(TEXT("Main evaluator resumes"), Target->NotifyGameplayEvent(Step).WasApplied());
	FEGQuestViewSnapshot View;
	if (!TestTrue(TEXT("Resumed quest is visible"), Target->FindQuestSnapshot(Start.RunId, View))) return false;
	if (!TestEqual(TEXT("Both tracks present"), View.Tracks.Num(), 2)) return false;
	if (!TestEqual(TEXT("One main objective"), View.Tracks[0].ActiveObjectives.Num(), 1)) return false;
	if (!TestEqual(TEXT("One sentinel objective"), View.Tracks[1].ActiveObjectives.Num(), 1)) return false;
	TestEqual(TEXT("Main resumed at prior count"), View.Tracks[0].ActiveObjectives[0].Count, 2);
	TestEqual(TEXT("Sentinel retains its independent alarm count"), View.Tracks[1].ActiveObjectives[0].FailCount, 1);
	TestTrue(TEXT("Second alarm accepted"), Target->NotifyGameplayEvent(Alert).WasApplied());
	if (!TestTrue(TEXT("Final result available"), Target->FindQuestSnapshot(Start.RunId, View))) return false;
	TestEqual(TEXT("The restored sentinel ends the whole quest"), View.LifecycleState, EEGQuestLifecycleState::Failed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestSaveBatchTest,
	"QuestPlugin.Save.BatchAndVisibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestSaveBatchTest::RunTest(const FString& Parameters)
{
	UEGQuestGraph* First = MakeSaveTestGraph(&ConfigureSaveCounter);
	UEGQuestGraph* Second = MakeSaveTestGraph(&ConfigureSaveCounter);
	Second->SetDefinitionId(TEXT("Tests.HiddenGraph"));
	UEGQuestComponent* Source = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	const FEGQuestOperationResult A = Source->StartSharedQuest(First);
	const FEGQuestOperationResult B = Source->StartSharedQuest(Second);
	if (!TestTrue(TEXT("Both runs started"), A.IsValid() && B.IsValid())) return false;
	FEGQuestSaveData Saved;
	if (!TestTrue(TEXT("Capture batch"), Source->ExtractQuestSaveData(Saved))) return false;
	if (!TestEqual(TEXT("Two runs saved"), Saved.Runs.Num(), 2)) return false;

	// An author hid this row since the last save. The shared journal must use today's policy.
	CastChecked<UEGQuestNode_Objective>(Second->GetMutableNodeFromIndex(1))->SetHidden(true);
	UEGQuestComponent* Target = NewObject<UEGQuestComponent>(NewObject<AGameStateBase>());
	UEGQuestTestGameplayNotifySink* Sink = NewObject<UEGQuestTestGameplayNotifySink>();
	Target->OnQuestRestored.AddDynamic(Sink, &UEGQuestTestGameplayNotifySink::HandleRestored);
	FEGQuestSaveData Invalid = Saved;
	Invalid.Runs[1].GraphGuid = FGuid::NewGuid();
	TestEqual(TEXT("Second run rejected"), Target->RestoreQuestSaveData(Invalid, {First, Second}).Status,
		EEGQuestOperationStatus::Rejected);
	TestTrue(TEXT("No callback for first run"), Sink->RestoredRuns.IsEmpty());
	TestTrue(TEXT("No partial journal"), Target->GetSharedQuestSnapshots().IsEmpty());

	const FEGQuestOperationResult Result = Target->RestoreQuestSaveData(Saved, {Second, First});
	if (!TestTrue(TEXT("Batch restored in a single operation"), Result.WasApplied())) return false;
	TestEqual(TEXT("Both runs announced"), Sink->RestoredRuns.Num(), 2);
	FEGQuestViewSnapshot View;
	if (!TestTrue(TEXT("First run present"), Target->FindQuestSnapshot(A.RunId, View))) return false;
	TestEqual(TEXT("First row stays public"), View.ActiveObjectives.Num(), 1);
	if (!TestTrue(TEXT("Second run present"), Target->FindQuestSnapshot(B.RunId, View))) return false;
	TestTrue(TEXT("Hidden row omitted from summary"), View.ActiveObjectives.IsEmpty());
	if (!TestEqual(TEXT("One main track"), View.Tracks.Num(), 1)) return false;
	TestTrue(TEXT("Hidden row omitted from track"), View.Tracks[0].ActiveObjectives.IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
