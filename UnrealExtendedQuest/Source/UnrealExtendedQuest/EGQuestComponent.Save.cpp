// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "EGQuestComponent.h"

#include "EGQuestContext.h"
#include "EGQuestGraph.h"
#include "EGQuestRunActor.h"
#include "Nodes/EGQuestNode_Objective.h"
#include "Nodes/EGQuestNode_Stage.h"
#include "Nodes/EGQuestNode_Start.h"

bool UEGQuestComponent::ExtractQuestSaveData(FEGQuestSaveData& OutData) const
{
	// Never hand a save system the half-applied state inside an event or a tracker callback.
	if (!HasQuestAuthority() || bProcessingInputQueue) return false;

	FEGQuestSaveData Data;
	Data.CapturedServerTime = GetServerTime();
	if (!FMath::IsFinite(Data.CapturedServerTime)) return false;
	TArray<FGuid> Instances;
	ActiveContexts.GetKeys(Instances);
	Instances.Sort();
	for (const FGuid& Instance : Instances)
	{
		const FEGQuestRunRecord* Record = RunRecords.Find(Instance);
		if (!Record || Record->IsTerminal()) return false;
		Data.Runs.Add(*Record);
		for (const FEGQuestTrackState& Track : Record->Tracks)
		{
			const UEGQuestContext* Context = GetTrackContext(Instance, Track.TrackName);
			if (!Context || !IsValid(Context->GetQuest()) || !Context->GetQuest()->HasGUID()) return false;

			const FEGQuestObjectiveEvaluatorSet* Set = ActiveObjectiveEvaluators.Find(Instance);
			if (Track.TrackType == EEGQuestTrackType::Sentinel)
			{
				const FEGQuestActiveTrackRuntime* Runtime = FindSentinelRuntime(Instance, Track.TrackName);
				if (!Runtime) return false;
				Set = &Runtime->Evaluators;
			}

			FEGQuestTrackCheckpoint& Saved = Data.Tracks.AddDefaulted_GetRef();
			Saved.RunId = Instance;
			Saved.TrackName = Track.TrackName;
			Saved.DefinitionVersion = Context->GetQuest()->GetCheckpointVersion();
			Saved.VisitedNodes = Context->GetVisitedNodeGUIDs();
			for (const FEGQuestSnapshotObjective& Line : Track.ActiveObjectives)
			{
				if (Line.IsResolved()) continue;
				if (!Set) return false;
				const auto* Found = Set->Evaluators.FindByPredicate([&Line](const UEGQuestNode_Objective* Node)
				{
					return IsValid(Node) && Node->GetGUID() == Line.Guid;
				});
				if (!Found) return false;
				TArray<uint8>& Flags = Saved.Pending.Add(Line.Guid).Flags;
				(*Found)->GetTrackerCheckpoint(Flags);
				if (!(*Found)->IsTrackerCheckpointValid(Flags, Line.TrackerEndServerTime)) return false;
			}
		}
	}
	OutData = MoveTemp(Data);
	return true;
}

TArray<FName> UEGQuestComponent::GetSavedQuestDefinitionIds(const FEGQuestSaveData& Data)
{
	TArray<FName> Ids;
	for (const FEGQuestRunRecord& Record : Data.Runs)
		Ids.AddUnique(Record.DefinitionId);
	return Ids;
}

namespace EGQuestSave
{
	bool MatchesStage(const UEGQuestGraph& Graph, const FEGQuestTrackState& Track,
		const TArray<FEGQuestSnapshotObjective>& Lines, const FEGQuestTrackCheckpoint& Saved)
	{
		const auto* Stage = Cast<UEGQuestNode_Stage>(Graph.GetMutableNodeFromGUID(Track.ActiveNodeGuid));
		if (!IsValid(Stage) || Stage->GetGUID() != Track.ActiveNodeGuid ||
			!Saved.VisitedNodes.Contains(Track.ActiveNodeGuid)) return false;

		// The authored order also determines route arbitration when several objectives fire together.
		int32 LineIndex = 0;
		int32 PendingCount = 0;
		for (const FEGQuestEdge& Edge : Stage->GetNodeChildren())
		{
			const auto* Node = Cast<UEGQuestNode_Objective>(Graph.GetMutableNodeFromIndex(Edge.TargetIndex));
			if (!IsValid(Node) || !Node->HasGUID() || Graph.GetMutableNodeFromGUID(Node->GetGUID()) != Node ||
				!Lines.IsValidIndex(LineIndex)) return false;
			const FEGQuestSnapshotObjective& Line = Lines[LineIndex++];
			if (Line.Guid != Node->GetGUID() || Line.Count < 0 || Line.FailCount < 0 ||
				Line.RequiredCount <= 0 || Line.SequenceIndex < 0 || Line.Outcome > EEGQuestObjectiveOutcome::Expired ||
				!FMath::IsFinite(Line.TrackerEndServerTime) || Line.TrackerEndServerTime < 0.0) return false;
			if (Line.IsResolved()) continue;
			++PendingCount;
			const FEGQuestTrackerCheckpoint* Pending = Saved.Pending.Find(Line.Guid);
			if (!Pending || !Node->IsTrackerCheckpointValid(Pending->Flags, Line.TrackerEndServerTime)) return false;
		}
		return LineIndex == Lines.Num() && PendingCount == Saved.Pending.Num();
	}

	void ShiftDeadline(FEGQuestSnapshotObjective& Line, double Offset)
	{
		// Zero is the uninitialized sentinel. An overdue timer must fire on the next pulse,
		// even if the new world's clock has just started at zero.
		if (Line.TrackerEndServerTime > 0.0)
		{
			Line.TrackerEndServerTime = FMath::Max(UE_DOUBLE_SMALL_NUMBER, Line.TrackerEndServerTime + Offset);
			Line.Progress.EndServerTime = Line.TrackerEndServerTime;
		}
	}
}

FEGQuestOperationResult UEGQuestComponent::RestoreQuestSaveData(
	const FEGQuestSaveData& Data, const TArray<UEGQuestGraph*>& Definitions)
{
	const auto Reject = [](FName Reason)
	{
		return FEGQuestOperationResult::Rejected(FGuid(), 0, Reason);
	};
	if (!HasQuestAuthority()) return Reject(TEXT("NoAuthority"));
	if (bProcessingInputQueue) return Reject(TEXT("TransactionInProgress"));
	if (!RunRecords.IsEmpty()) return Reject(TEXT("HostNotEmpty"));
	if (Data.Version != FEGQuestSaveData::CurrentVersion) return Reject(TEXT("UnsupportedSaveVersion"));
	const double Offset = GetServerTime() - Data.CapturedServerTime;
	if (!FMath::IsFinite(Offset)) return Reject(TEXT("InvalidClock"));

	// Resolve only the game's supplied definitions. Never load an arbitrary path from a save.
	TMap<FGuid, UEGQuestGraph*> Graphs;
	for (UEGQuestGraph* Graph : Definitions)
	{
		if (!IsValid(Graph) || !Graph->HasGUID()) return Reject(TEXT("InvalidGraph"));
		UEGQuestGraph*& Entry = Graphs.FindOrAdd(Graph->GetGUID());
		if (Entry && Entry != Graph) return Reject(TEXT("AmbiguousGraph"));
		Entry = Graph;
	}

	// ExecuteOrQueue rolls back records, but contexts, actors and callbacks are live objects.
	// Validate the whole batch before creating any of them.
	int32 TrackIndex = 0;
	TSet<FGuid> Instances;
	bool bHasTrackedRun = false;
	for (const FEGQuestRunRecord& Record : Data.Runs)
	{
		const FGuid Instance = Record.QuestInstanceGuid;
		const UEGQuestGraph* Graph = Graphs.FindRef(Record.GraphGuid);
		if (!Graph || Graph->GetDefinitionId() != Record.DefinitionId) return Reject(TEXT("MissingDefinition"));
		if (Record.bPrivate ? !CanHostPrivateQuests() : !CanHostSharedQuests()) return Reject(TEXT("WrongHost"));
		if (!Instance.IsValid() || Instances.Contains(Instance) || Record.LifecycleState != EEGQuestLifecycleState::Active ||
			Record.Revision < 1 || !FMath::IsFinite(Record.StartServerTime + Offset) ||
			(bHasTrackedRun && Record.bTracked) || Record.Tracks.IsEmpty()) return Reject(TEXT("InvalidRun"));
		Instances.Add(Instance);
		bHasTrackedRun |= Record.bTracked;

		TSet<FName> Tracks;
		for (const FEGQuestTrackState& Track : Record.Tracks)
		{
			const bool bMain = Tracks.IsEmpty();
			if (Track.TrackName.IsNone() || Tracks.Contains(Track.TrackName) || !Data.Tracks.IsValidIndex(TrackIndex))
				return Reject(TEXT("InvalidTrack"));
			if (bMain)
			{
				if (Track.TrackName != TEXT("Main") || Track.TrackType != EEGQuestTrackType::Main ||
					Track.ActiveNodeGuid != Record.ActiveNodeGuid) return Reject(TEXT("InvalidMainTrack"));
			}
			else
			{
				if (Track.TrackType != EEGQuestTrackType::Sentinel ||
					!Graph->GetStartNodes().ContainsByPredicate([&Track](const UEGQuestNode* Node)
					{
						const auto* Start = Cast<UEGQuestNode_Start>(Node);
						return Start && Start->GetTrackType() == EEGQuestTrackType::Sentinel &&
							Start->GetTrackName() == Track.TrackName;
					})) return Reject(TEXT("MissingSentinel"));
			}
			Tracks.Add(Track.TrackName);
			const FEGQuestTrackCheckpoint& Saved = Data.Tracks[TrackIndex++];
			if (Saved.DefinitionVersion != Graph->GetCheckpointVersion()) return Reject(TEXT("IncompatibleDefinition"));
			const auto& Lines = bMain ? Record.ActiveObjectives : Track.ActiveObjectives;
			if (Saved.RunId != Instance || Saved.TrackName != Track.TrackName ||
				!EGQuestSave::MatchesStage(*Graph, Track, Lines, Saved)) return Reject(TEXT("IncompatibleStage"));
			for (const FEGQuestSnapshotObjective& Line : Lines)
			{
				const auto* Objective = CastChecked<UEGQuestNode_Objective>(Graph->GetMutableNodeFromGUID(Line.Guid));
				if (ResolveRequiredCount(Record, *Objective) != Line.RequiredCount) return Reject(TEXT("ChangedTarget"));
			}
		}
	}
	if (TrackIndex != Data.Tracks.Num()) return Reject(TEXT("UnexpectedTrack"));
	if (Data.Runs.IsEmpty()) return FEGQuestOperationResult::NoChange(FGuid(), 0);

	// Re-entry is refused above, so this input executes synchronously.
	return ExecuteOrQueue([this, &Data, &Graphs, Offset]()
	{
		int32 Index = 0;
		for (const FEGQuestRunRecord& Source : Data.Runs)
		{
			const FGuid Instance = Source.QuestInstanceGuid;
			UEGQuestGraph* Graph = Graphs.FindChecked(Source.GraphGuid);
			FEGQuestRunRecord& Record = TransactionRunRecords.Add(Instance, Source);
			Record.QuestGraph = Graph;
			Record.QuestAssetId = Graph->GetPrimaryAssetId();
			Record.StartServerTime += Offset;
			FEGQuestActiveTrackRuntimeSet& Sentinels = ActiveSentinelTracks.Add(Instance);
			for (FEGQuestTrackState& Track : Record.Tracks)
			{
				const FEGQuestTrackCheckpoint& Saved = Data.Tracks[Index++];
				const bool bMain = Track.TrackType == EEGQuestTrackType::Main;
				UEGQuestContext* Context = NewObject<UEGQuestContext>(this);
				Context->SetRoleContext(this, Instance);
				BindContextDelegates(Instance, *Context);
				FEGQuestActiveTrackRuntime* Sentinel = nullptr;
				if (bMain)
				{
					ActiveContexts.Add(Instance, Context);
				}
				else
				{
					Sentinel = &Sentinels.Tracks.AddDefaulted_GetRef();
					Sentinel->TrackName = Track.TrackName;
					Sentinel->Context = Context;
				}

				FEGQuestHistory History;
				History.VisitedNodeGUIDs = Saved.VisitedNodes;
				// The GUID lookup was checked against this exact graph before the transaction.
				verify(Context->StartWithContextFromNode(TEXT("Restore"), Graph, INDEX_NONE, Track.ActiveNodeGuid, History, false));
				const auto* Stage = CastChecked<UEGQuestNode_Stage>(Context->GetActiveNode());
				Track.StageTitle = Stage->GetTitle();
				const FText* Text = Context->GetConstructedNodeText(Track.ActiveNodeGuid);
				Track.StageDescription = Text ? *Text : Stage->GetDescription();
				if (bMain)
				{
					Record.ActiveStageId = Stage->GetStageId();
					Record.ActiveStageTitle = Track.StageTitle;
					Record.ActiveStageDescription = Track.StageDescription;
				}
				for (FEGQuestSnapshotObjective& Past : Track.ObjectiveHistory)
				{
					EGQuestSave::ShiftDeadline(Past, Offset);
					const auto* Node = Cast<UEGQuestNode_Objective>(Graph->GetMutableNodeFromGUID(Past.Guid));
					Past.bHidden = !IsValid(Node) || Node->IsHidden();
				}
				auto& Lines = bMain ? Record.ActiveObjectives : Track.ActiveObjectives;
				for (FEGQuestSnapshotObjective& Line : Lines)
				{
					EGQuestSave::ShiftDeadline(Line, Offset);
					const auto* Node = CastChecked<UEGQuestNode_Objective>(Graph->GetMutableNodeFromGUID(Line.Guid));
					RefreshObjectivePresentation(Instance, Track.TrackName, Line, *Node);
				}

				// Creation queues activation for after projection. Seed the copies before those callbacks run.
				if (bMain) CreateObjectiveEvaluators(Instance, EEGQuestActivationReason::Restored);
				else CreateTrackEvaluators(Instance, Track.TrackName, EEGQuestActivationReason::Restored);
				const auto& Set = bMain ? ActiveObjectiveEvaluators.FindChecked(Instance) : Sentinel->Evaluators;
				for (UEGQuestNode_Objective* Evaluator : Set.Evaluators)
				{
					verify(Evaluator->ApplyTrackerCheckpoint(Saved.Pending.FindChecked(Evaluator->GetGUID()).Flags));
				}
			}
			MarkRunDirty(Instance);
			QueuePostCommit([this, Instance]()
			{
				const FEGQuestRunRecord& Restored = RunRecords.FindChecked(Instance);
				CreateRunActor(Instance, *ActiveContexts.FindChecked(Instance)->GetQuest(), Restored.bPrivate);
				if (AEGQuestRunActor* Actor = GetRunActor(Instance))
					Actor->HandleQuestRestored(Restored.ActiveNodeGuid, Restored.ActiveStageId);
				OnQuestRestored.Broadcast(Instance);
			});
		}
		QueuePostCommit([this]() { OnQuestSnapshotsChanged.Broadcast(); });
		FEGQuestOperationResult Result = FEGQuestOperationResult::Applied(FGuid(), 0, 0);
		for (const FEGQuestRunRecord& Source : Data.Runs)
			Result.AffectedElementGuids.Add(Source.QuestInstanceGuid);
		return Result;
	});
}
