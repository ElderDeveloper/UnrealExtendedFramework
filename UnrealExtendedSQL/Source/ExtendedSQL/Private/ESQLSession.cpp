// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"

#include "Async/EFPendingCalls.h"
#include "Async/ManualResetEvent.h"
#include "Containers/RingBuffer.h"
#include "ESQLConnection.h"
#include "ESQLContract.h"
#include "ESQLExecution.h"
#include "ESQLFormat.h"
#include "ESQLWrites.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/SaveGame.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ESQLQueryCache.h"
#include "ESQLFeed.h"
#include "ESQLHistoryInternal.h"
#include "ESQLFileLayer.h"
#if ESQL_WITH_LINUX_VFS
#include "ESQLLinuxStorage.h"
#endif
#include "ESQLFunctionsInternal.h"
#if ESQL_WITH_PLATFORM_SAVES
#include "ESQLWorldInternal.h"
#endif
#include "IncludeSQLite.h"
#include "Misc/CoreDelegates.h"
#include "ESQLResident.h"
#include "ESQLReport.h"
#include "ESQLPIEInternal.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Tasks/Pipe.h"
#include "Tasks/Task.h"

TRACE_DECLARE_INT_COUNTER(ESQL_PendingCount, TEXT("Extended SQL/Session queue depth"));
TRACE_DECLARE_FLOAT_COUNTER(ESQL_QueueUs, TEXT("Extended SQL/Queue wait us"));
TRACE_DECLARE_FLOAT_COUNTER(ESQL_WorkUs, TEXT("Extended SQL/Worker group us"));
TRACE_DECLARE_FLOAT_COUNTER(ESQL_PublishUs, TEXT("Extended SQL/Publish us"));
TRACE_DECLARE_FLOAT_COUNTER(ESQL_CallbackUs, TEXT("Extended SQL/Completion us"));

namespace
{
	// Only the game thread opens and closes sessions. The VFS also excludes other
	// processes and aliases that do not have the same normalized spelling.
	TMap<FString, FString> Owners;

	struct FRequest
	{
		enum class EKind : uint8 { Read, Write, ProjectedWrite, Copy, Snapshot, Flush, Catalog, Report };
		explicit FRequest(EKind InKind) : Kind(InKind) {}
		EKind Kind;
		int64 Id = 0;
		FESQLStatement Query;
		TFunction<void(const FESQLResult&)> Project;
		TFunction<bool(const FESQLResult&, FESQLCommand&)> PrepareWrite;
		bool bPrepared = false;
		double ProjectionReadUs = 0;
		TSharedPtr<const ESQL::FContract> Contract;
		FESQLCommand Command;
		FString Destination;
		TUniquePtr<FESQLSlot> SnapshotSlot;
#if ESQL_WITH_PLATFORM_SAVES
		TSharedPtr<TArray<uint8>> PlatformImage;
		TUniquePtr<FESQLWorldPlan> PlatformPlan;
		int32 PlatformBudget = 0;
#endif
		TOptional<FESQLActorSnapshot> Actors;
		bool bStampCollectedRevision = false;
		bool bFrameGroup = false;
		bool bCollected = false;
		TSharedPtr<FESQLGeneration> Generation;
		TSharedPtr<ESQL::FReport> Report;
		FESQLResult Result;
		TArray<FESQLDelta> Deltas;
		TUniquePtr<ESQL::FHistoryBatch> HistoryBatch;
		uint32 HistoryEpoch = 0;
		int32 HistoryCapacity = 0;
		int64 Bytes = 0;
		int32 GroupSize = 1;
		TAtomic<bool> Cancelled{false};
		TAtomic<bool> Ready{false};
		bool bStarted = false;
		double Queued = 0, Start = 0, End = 0;
#if WITH_EDITOR
		TFunction<FESQLResult(ESQL::FConnection&, ESQL::FFeed&, TArray<FESQLDelta>&)> EditorTask;
		FString NewCatalog;
		/** The inspector's own read. */
		bool bInspecting = false;
		double ReadMs = 0;
		double ReadSubmitted = 0, ReadFinished = 0;
#endif
	};

	using FJob = TSharedPtr<FRequest>;
	using EKind = FRequest::EKind;

	// Only the private, non-durable replica connection is ever transferred.
	// Its SQLite handle, feed and attached catalog stay together. An abandoned
	// load can finish and close them without touching its former session.
	struct FReplicaLoad
	{
		ESQL::FConnection Connection;
		ESQL::FFeed Feed;
		ESQL::Resident::FReplicaImage Image;
		// Holds the decoded rows through the game-thread handoff. On failure or
		// disconnect the final reference is released off the game thread.
		ESQL::FBuildReplica Build;
		UE::FManualResetEvent Ready;
		TAtomic<bool> Abandoned{false};
		bool bSuccess = false;
		bool bChanged = false;
		bool bFault = false;
		bool bDeferredObservers = false;
		double WorkerUs = 0;

		TUniquePtr<ESQL::FHistory> PreparedHistory;

		void PrepareHistory(int32 Capacity, int64 Revision)
		{
			if (!Capacity) return;
			PreparedHistory = MakeUnique<ESQL::FHistory>();
			PreparedHistory->Capacity = Capacity;
			const FString Label = TEXT("replica");
			for (const auto& Pair : Image.Tables)
				for (const auto& Delta : Pair.Value.Changes)
					PreparedHistory->Record(Delta, Label, 0, Revision);
		}

		~FReplicaLoad() { Connection.Close(); }
	};

	// Tracked on the game thread so the optional decoder module cannot unload
	// while an abandoned transfer or a large notification buffer is retiring.
	TArray<UE::Tasks::FTask> ReplicaTasks;

	void TrackReplicaTask(UE::Tasks::FTask Task)
	{
		check(IsInGameThread());
		ReplicaTasks.RemoveAllSwap([](const UE::Tasks::FTask& Prior){ return Prior.IsCompleted(); });
		ReplicaTasks.Add(MoveTemp(Task));
	}

	void ReleaseReplica(TSharedPtr<FReplicaLoad> Load)
	{
		// Destruction of per-row arrays and notification indexes is linear too.
		TrackReplicaTask(UE::Tasks::Launch(UE_SOURCE_LOCATION,
			[Load = MoveTemp(Load)]() mutable { Load.Reset(); }, UE::Tasks::ETaskPriority::BackgroundHigh));
	}

	bool CommitReplica(ESQL::FConnection& Connection, ESQL::FFeed& Feed, const FESQLLimits& Limits,
		const FESQLCommand& Command, TConstArrayView<ESQL::FReplicaBatch> Batches,
		TArray<FESQLDelta>& Changes, bool& bFault)
	{
		if (Command.Ledger || Batches.Num() != Command.Statements.Num()) return false;
		auto* Db = Connection.Get();
		if (!Db || sqlite3_exec(Db, "PRAGMA query_only=OFF", nullptr, nullptr, nullptr) != SQLITE_OK) return false;
		auto Results = ESQL::Execution::WriteGroup(Db, MakeArrayView(&Command, 1), Limits, false, &Feed, &Changes, false, Batches);
		bFault = sqlite3_exec(Db, "PRAGMA query_only=ON", nullptr, nullptr, nullptr) != SQLITE_OK;
		return !bFault && Results.Num() == 1 && Results[0].IsSuccess();
	}
}

struct FESQLSession::FImpl
{
	explicit FImpl(const FESQLProfile& Profile)
		: Id(Profile.Id), Limits(Profile.Limits), MaxBufferedBytes(Profile.MaxResidentBytes), bWritable(Profile.Role == EESQLRole::Authority),
		  bDurable(Profile.Storage == EESQLStorage::Durable), bCatalog(!Profile.CatalogPath.IsEmpty()), bReplica(Profile.Role == EESQLRole::Replica)
	{}

	FString Id;
	FString OwnerKey;
	FString WorldId;
	int64 WorldEpoch = 0;
	int64 ClockUs = 0;
	FOnCollect Collect;
	FSimpleMulticastDelegate Updated, Closed;
	ESQL::FHistory History;
	TSharedPtr<FReportPolicy> ReportPolicy;
	ESQL::FDiagnostics Diagnostics;
	FESQLTraceSample Sample;
	bool bProfile = false;
	int32 DeliveryGroups = 0;
	double DeliverySeconds = 0;
	ESQL::Execution::FStatementPool Statements;
	ESQL::FQueryCache Queries;
	bool bReporting = false;
	FDelegateHandle Background;
	bool bCollecting = false;
	bool bSuspending = false;
	FESQLLimits Limits;
	ESQL::FConnection Connection;
	ESQL::FFeed Feed;
	ESQL::Resident::FStore Store;
	TSharedPtr<FReplicaLoad> ReplicaLoad;
	TWeakPtr<uint8> ReplicaHold;
#if WITH_EDITOR
	TUniquePtr<ESQL::FPlay> Play;
#endif
	int64 WorkerRevision = 0;
	int64 Revision = 0;
	const int64 MaxBufferedBytes;
	int64 BufferedBytes = 0; // Under Mutex. Completed reads and deltas can pause the next group until Update.
	TMap<FString, TSharedPtr<const ESQL::FContract>> Contracts;
	bool bWritable;
	bool bDurable;
	const bool bCatalog;
	bool bReplica;
	bool bOpen = false;
	bool bUpdating = false;
#if ESQL_WITH_PLATFORM_SAVES
	bool bDelivering = false;
#endif
	bool bCloseAfterUpdate = false;
	bool bClosing = false;
	bool bFlushingFrames = false;
	TWeakObjectPtr<UESQLFrameWriter> FrameWriter;
	bool bRunning = false;
	bool bFault = false;
	FCriticalSection Mutex;
	UE::Tasks::FPipe Pipe{TEXT("ExtendedSQL writer")};
	UE::Tasks::FTask LastRun; // Under Mutex. The run that was started last, by either thread.
	bool bExpedited = false; // Under Mutex. The game thread waits for the queue, so a normal worker may drain it.
	TEFPendingCalls<FESQLResult> Calls;
	TRingBuffer<FJob> Pending; // Game thread, in submission order.
	TRingBuffer<FJob> Waiting; // Shared only while transferring a bounded group under Mutex.

	int64 SubmitNamed(EKind Kind, const FString& Name, TMap<FString, FESQLValue>& Inputs, FCallback Callback,
		FESQLQueryCacheOptions Options = {})
	{
		check(IsInGameThread());
		const TSharedPtr<const ESQL::FContract> Contract = Contracts.FindRef(Name);
		FESQLCommand Bound;
		FESQLResult Result;
		if (!bOpen) Result = FESQLResult::Error(EESQLStatus::Closed, TEXT("Session is closed."));
		else if (!Contract || !Contract->Id.Equals(Name))
			Result = FESQLResult::Error(EESQLStatus::NotFound, TEXT("Unknown contract."));
		else if (Contract->bWrite != (Kind == EKind::Write))
			Result = FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("Incorrect contract mode."));
		else Result = Contract->Bind(Inputs, Bound);
		if (!Result.IsSuccess())
		{
			Diagnostics.Record(Result, Contract ? &Contract->Id : nullptr, Revision);
			if (Callback) Callback(MoveTemp(Result));
			return 0;
		}
		FJob Job = MakeShared<FRequest>(Kind);
		Job->Contract = Contract;
		if (Contract->bWrite && Contract->Columns.Num()) Bound.Statements.Last().Returning = Contract;
		if (Kind == EKind::Read) Job->Query = MoveTemp(Bound.Statements[0]);
		else Job->Command = MoveTemp(Bound);
		if (Options.Policy != EESQLCachePolicy::None && !Contract->Statements[0].bUsesClock && !bCloseAfterUpdate && !ReplicaLoad &&
			!bCollecting && !bSuspending && (!Pending.IsEmpty() || !bFault))
		{
			TArray<FESQLValue> Arguments;
			for (const auto& Parameter : Contract->Parameters) Arguments.Add(MoveTemp(Inputs.FindChecked(Parameter.Name)));
			return Queries.Request(Name, MoveTemp(Arguments), MoveTemp(Options), Pending.IsEmpty(), Limits.MaxQueueDepth,
				MoveTemp(Callback), [&](FCallback Reply){ return Submit(MoveTemp(Job), MoveTemp(Reply)); });
		}
		return Submit(MoveTemp(Job), MoveTemp(Callback));
	}

	// One collection and its copy are a single queue entry. No other command can
	// change the source between collecting the live values and reading the pages.
	int64 Submit(FJob Job, FCallback Callback)
	{
		check(IsInGameThread());
		const bool bCopy = Job->Kind == EKind::Copy || Job->Kind == EKind::Snapshot ||
			(Job->Report && Job->Report->bIncludeWorld);
		const bool bBarrier = Job->Kind == EKind::Flush;
		EESQLStatus Status = EESQLStatus::Completed;
		if (!bOpen || (bCloseAfterUpdate && !bBarrier && !bFlushingFrames)) Status = EESQLStatus::Closed;
		else if (ReplicaLoad || ReplicaHold.IsValid() || bCollecting || (bSuspending && !bBarrier)) Status = EESQLStatus::Busy;
		else if (Job->Kind == EKind::Snapshot && WorldId.IsEmpty()) Status = EESQLStatus::InvalidProfile;
		else if (Job->Kind != EKind::Read && !bWritable) Status = EESQLStatus::AccessDenied;
		else if ((Job->Kind == EKind::Read || Job->Kind == EKind::ProjectedWrite) && Job->Query.MaxReadSteps < 0)
			Status = EESQLStatus::InvalidArgument;
		else if (Job->Kind == EKind::ProjectedWrite && !Job->PrepareWrite) Status = EESQLStatus::InvalidArgument;
		else if (!bBarrier && Pending.Num() >= Limits.MaxQueueDepth + int32(bCopy)) Status = EESQLStatus::Busy;
		if (Status != EESQLStatus::Completed)
		{
			auto Result = FESQLResult::Error(Status, TEXT("Session refused the request."));
			Diagnostics.Record(Result, Job->Contract ? &Job->Contract->Id : nullptr, Revision);
			if (Callback) Callback(MoveTemp(Result));
			return 0;
		}
		if (bBarrier || bCopy)
		{
			TGuardValue<bool> Guard(bCollecting, true);
			Collect.Broadcast(Job->Command);
			Job->Command.bFullSync = true;
			Job->bCollected = true;
		}
#if WITH_EDITOR
		if (Job->Kind == EKind::Read || Job->Kind == EKind::ProjectedWrite) Job->ReadSubmitted = FPlatformTime::Seconds();
#endif
		const int64 Ticket = Calls.Add(MoveTemp(Callback));
		Job->Command.ClockUs = ClockUs;
		Job->Id = Ticket;
		Job->HistoryEpoch = History.Epoch;
		Job->HistoryCapacity = History.Capacity;
		if (Job->Kind != EKind::Read) Queries.Barrier();
		Pending.Add(Job);
		if (bProfile)
		{
			Job->Queued = FPlatformTime::Seconds();
			TRACE_COUNTER_SET(ESQL_PendingCount, Pending.Num());
		}
		{
			FScopeLock Lock(&Mutex);
			Waiting.Add(MoveTemp(Job));
			TryLaunch();
		}
		return Ticket;
	}

	// Only an idle pipe can start a normal-priority run of bounded lookups.
	// An existing background drain keeps its priority and request order.
	bool InteractiveHead() const
	{
		const auto& Head = Waiting[0];
		if (Head->Kind != EKind::Read) return false;
		if (Head->Contract) return !Head->Contract->bBackground && Head->Contract->MaxSteps <= 1500;
		return Head->Query.MaxReadSteps > 0 && Head->Query.MaxReadSteps <= 1500;
	}

	// Called on the game thread with Mutex held.
	void TryLaunch()
	{
		if (bRunning || Waiting.IsEmpty() || BufferedBytes >= MaxBufferedBytes) return;
		bRunning = true;
		// The last run may still be leaving the pipe. Nobody is woken for its successor, but the worker that leaves takes
		// one of normal priority, whatever class that worker has. The successor hands background work on by itself.
		const bool bInteractive = Pipe.HasWork() || InteractiveHead();
		LastRun = Pipe.Launch(UE_SOURCE_LOCATION, [this, bInteractive] { Run(bInteractive); },
			bInteractive ? UE::Tasks::ETaskPriority::Normal : UE::Tasks::ETaskPriority::BackgroundHigh);
	}

	// Suspend and close hold the game thread until the queue is empty. A run may still wait for a background worker,
	// behind anything that occupies them all. Let a foreground worker take it over unless it has already started.
	void Expedite()
	{
		UE::Tasks::FTask Queued;
		{
			FScopeLock Lock(&Mutex);
			bExpedited = true;
			Queued = LastRun;
		}
		if (!Queued.IsCompleted())
			UE::Tasks::Launch(UE_SOURCE_LOCATION, [Queued]() mutable { Queued.TryRetractAndExecute(); }, UE::Tasks::ETaskPriority::Normal);
	}

	void Run(bool bInteractive)
	{
		for (;;)
		{
			TArray<FJob, TInlineAllocator<1>> Batch;
			{
				FScopeLock Lock(&Mutex);
				if (Waiting.IsEmpty() || BufferedBytes >= MaxBufferedBytes)
				{
					bRunning = false;
					return;
				}
				if (bInteractive && !bExpedited && !InteractiveHead())
				{
					// Background work never runs on a normal worker, but it need not wait for the next update either. The pipe
					// stays busy until a nested task has ended. A successor in the pipe would not wake a background worker.
					LastRun = UE::Tasks::Launch(UE_SOURCE_LOCATION, [this] { Run(false); }, UE::Tasks::ETaskPriority::BackgroundHigh);
					UE::Tasks::AddNested(LastRun);
					return;
				}
				int32 Count = 1;
				if (Waiting[0]->Kind == EKind::Write)
				{
					while (Count < Waiting.Num() && Count < Limits.MaxGroupSize && Waiting[Count]->Kind == EKind::Write) ++Count;
				}
				Batch.Reserve(Count);
				for (int32 Index = 0; Index < Count; ++Index)
				{
					Waiting[Index]->bStarted = true;
					Batch.Add(MoveTemp(Waiting[Index]));
				}
				Waiting.PopFront(Count);
			}

			TRACE_CPUPROFILER_EVENT_SCOPE(ExtendedSQL_WorkerGroup);
			TArray<FESQLCommand> Commands;
			for (const FJob& Job : Batch)
			{
				if (Job->Queued) Job->Start = FPlatformTime::Seconds();
				// Collected values belong to the world. A cancelled copy must not take them along, because
				// their owner may have handed them over for good. The copy itself is dropped below.
				if (Job->Cancelled.Load() && !Job->bCollected)
					Job->Result = FESQLResult::Error(EESQLStatus::Cancelled, TEXT("Request cancelled."));
				else if (bFault && (!Job->Report || Job->Report->bIncludeWorld))
					Job->Result = FESQLResult::Error(EESQLStatus::Closed, TEXT("Reopen after storage failure."));
#if WITH_EDITOR
				else if (Job->EditorTask)
				{
					Statements.Reset();
					Job->Result = Job->EditorTask(Connection, Feed, Job->Deltas);
					for (const auto& Delta : Job->Deltas)
						Job->Bytes += ESQLResidentCost(Delta.Before, Delta.Key.Num(), 0) +
							ESQLResidentCost(Delta.After, Delta.Key.Num(), 0);
				}
#endif
				else if (Job->Kind == EKind::Read || Job->Kind == EKind::ProjectedWrite)
				{
					TRACE_CPUPROFILER_EVENT_SCOPE(ExtendedSQL_Read);
					FESQLLimits Budget = Limits;
					if (Job->Contract)
					{
						Budget.MaxRows = Job->Contract->MaxRows;
						Budget.MaxReadSteps = Job->Contract->MaxSteps;
					}
					else if (Job->Query.MaxReadSteps > 0)
						Budget.MaxReadSteps = FMath::Min(Budget.MaxReadSteps, Job->Query.MaxReadSteps);
#if WITH_EDITOR
					const double Start = FPlatformTime::Seconds();
#endif
					ESQL::Functions::SetClock(Connection.Get(), Job->Command.ClockUs);
					Job->Result = ESQL::Execution::Read(Connection.Get(), Job->Query, Budget, Job->Cancelled, &Statements);
#if WITH_EDITOR
					Job->ReadFinished = FPlatformTime::Seconds();
					Job->ReadMs = (Job->ReadFinished - Start) * 1000.;
					Job->Result.QueuedUs = (Start - Job->ReadSubmitted) * 1e6;
					Job->Result.ExecutionUs = Job->ReadMs * 1000.;
#endif
					if (Job->Contract && Job->Result.IsSuccess())
					{
						FESQLResult Shape = Job->Contract->ValidateRows(Job->Result);
						if (!Shape.IsSuccess()) Job->Result = MoveTemp(Shape);
						else for (const auto& Column : Job->Contract->Columns) Job->Result.PinIds.Add(Column.PinId);
					}
					// The per-query limit alone allows a full result for every pending ticket.
					// Charge each completed read until the game thread takes delivery.
					for (const auto& Row : Job->Result.Rows) Job->Bytes += ESQLResidentCost(Row, 0, 0);
					for (const auto& Label : Job->Result.Columns) Job->Bytes += Label.GetAllocatedSize() + sizeof(FString);
					for (const auto& Pin : Job->Result.PinIds) Job->Bytes += Pin.GetAllocatedSize() + sizeof(FString);
					// Charge the original read even if the worker only hands over a compact projection.
					if (Job->PrepareWrite && Job->Result.IsSuccess())
					{
						// This request is a barrier on both sides. A later job cannot see the
						// read without the command it produced. Preserve the submission clock.
						FESQLCommand Prepared;
						Job->bPrepared = Job->PrepareWrite(Job->Result, Prepared);
						Job->Result.Rows.Empty();
						if (Job->bPrepared)
						{
							Prepared.ClockUs = Job->Command.ClockUs;
							Commands.Add(MoveTemp(Prepared));
						}
						if (Job->Queued) Job->ProjectionReadUs = (FPlatformTime::Seconds() - Job->Start) * 1e6;
					}
					else if (Job->Project && Job->Result.IsSuccess() && !Job->Cancelled.Load())
					{
						Job->Project(Job->Result);
						Job->Result.Rows.Empty();
					}
				}
				else if (Job->Kind == EKind::Copy || Job->Kind == EKind::Snapshot || Job->Kind == EKind::Flush || Job->Report)
				{
					if (!Job->Command.Statements.IsEmpty())
					{
						Commands.Add(MoveTemp(Job->Command));
					}
				}
				else
					Commands.Add(MoveTemp(Job->Command));
			}
			if (!Commands.IsEmpty())
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(ExtendedSQL_WriteGroup);
				auto& Deltas = Batch[0]->Deltas;
				// Capture settings belong to the submission. A reset during a group
				// must not reintroduce old values or change transaction boundaries.
				auto& Trace = Batch[0]->HistoryBatch;
				if (Batch.Last()->HistoryCapacity)
				{
					Trace = MakeUnique<ESQL::FHistoryBatch>();
					Trace->Log.Capacity = Batch.Last()->HistoryCapacity;
					for (const FJob& Job : Batch)
					{
						if (!Job->Result.IsSuccess()) continue;
						const auto& Cmd = Commands[Trace->Sources.Num()];
						FString Label = Job->Contract ? Job->Contract->Id : Cmd.DebugName.Left(96);
						if (Label.IsEmpty()) Label = (Job->Kind == EKind::Write || Job->bPrepared) ? TEXT("write") : TEXT("collect");
						Trace->Sources.Add({MoveTemp(Label), Job->HistoryEpoch == Batch.Last()->HistoryEpoch ? Job->Id : 0});
					}
					Batch[0]->HistoryEpoch = Batch.Last()->HistoryEpoch;
				}
				TArray<FESQLResult> Results = ESQL::Execution::WriteGroup(Connection.Get(), Commands, Limits,
					bDurable, &Feed, &Deltas, !WorldId.IsEmpty(), {}, Trace.Get(), &Statements, true);
				if (Results.Num() < Commands.Num())
				{
					// The rest of a long group waits again in its old place, and can be cancelled again.
					int32 Kept = Batch.Num();
					for (int32 Index = Commands.Num(); Index > Results.Num();)
						if (const FJob& Job = Batch[--Kept]; Job->Result.IsSuccess()) Job->Command = MoveTemp(Commands[--Index]);
					FScopeLock Lock(&Mutex);
					for (int32 Index = Batch.Num() - 1; Index >= Kept; --Index)
					{
						Batch[Index]->bStarted = false;
						Waiting.AddFront(MoveTemp(Batch[Index]));
					}
					Batch.SetNum(Kept);
				}
				if (Trace) Batch[0]->Bytes += Trace->Log.Bytes;
				if (Results.ContainsByPredicate([](const FESQLResult& R){return R.AdvancesRevision();})) ++WorkerRevision;
				for (const auto& Delta : Deltas)
				{
					Batch[0]->Bytes += ESQLResidentCost(Delta.Before, Delta.Key.Num(), 0) +
						ESQLResidentCost(Delta.After, Delta.Key.Num(), 0);
				}
				if (bDurable && !Connection.CheckpointIfNeeded()) bFault = true;
				int32 Index = 0;
				for (const FJob& Job : Batch)
				{
					if (Job->Result.IsSuccess()) Job->Result = MoveTemp(Results[Index++]);
					for (const auto& Row : Job->Result.Rows) Batch[0]->Bytes += ESQLResidentCost(Row, 0, 0);
					for (const auto& Label : Job->Result.Columns) Batch[0]->Bytes += Label.GetAllocatedSize() + sizeof(FString);
					for (const auto& Pin : Job->Result.PinIds) Batch[0]->Bytes += Pin.GetAllocatedSize() + sizeof(FString);
				}
			}
			for (const FJob& Job : Batch)
			{
				const EESQLStatus Status = Job->Result.Status;
				if (!Job->Result.bReceiptReplay && (Status == EESQLStatus::StorageFailed ||
					Status == EESQLStatus::OutcomeUnknown || Status == EESQLStatus::Damaged))
					bFault = true;
				if (Job->Kind == EKind::Flush && bDurable)
				{
					const int Code = sqlite3_wal_checkpoint_v2(Connection.Get(), "main", SQLITE_CHECKPOINT_TRUNCATE, nullptr, nullptr);
					if (Code != SQLITE_OK || bFault)
					{
						bFault = true;
						// The collection before it may have failed already. Its code names the reason, such as a full disk.
						Job->Result = FESQLResult::Error(EESQLStatus::OutcomeUnknown, TEXT("Checkpoint requires recovery."),
							Code != SQLITE_OK ? Code : Job->Result.SQLiteCode);
					}
				}
				if (Job->Result.IsSuccess() && (Job->Kind == EKind::Copy || Job->Kind == EKind::Snapshot || Job->Report))
				{
					if (Job->Cancelled.Load())
						Job->Result = FESQLResult::Error(EESQLStatus::Cancelled, TEXT("Copy cancelled before it started."));
					else if (Job->Report)
						Job->Result = Job->Report->Save(Connection, WorkerRevision);
					else if (Job->Kind == EKind::Copy)
						Job->Result = Connection.CopyTo(Job->Destination, &Job->Cancelled);
#if ESQL_WITH_PLATFORM_SAVES
					else if (Job->PlatformImage)
					{
						Job->Result = CaptureChecked(*Job);
						Job->Bytes += Job->PlatformImage->Num();
					}
#endif
					else
					{
						// This variant admitted no earlier work and collected the SQL and UObject at the same barrier.
						if (Job->bStampCollectedRevision) Job->Actors->Revision = WorkerRevision;
						Job->Result = Job->SnapshotSlot->Publish(Connection, WorldId, WorkerRevision,
							Job->Actors, *Job->Generation, Job->Cancelled, Limits);
					}
				}
				Job->Result.Revision = WorkerRevision;
				if (Job->Queued) Job->End = FPlatformTime::Seconds();
			}
			// Publish the head last. An update can never consume only part of a committed group.
			FScopeLock Lock(&Mutex);
			BufferedBytes += Batch[0]->Bytes;
			Batch[0]->GroupSize = Batch.Num();
			for (int32 I = Batch.Num() - 1; I >= 0; --I) Batch[I]->Ready.Store(true);
		}
	}

#if ESQL_WITH_PLATFORM_SAVES
	// An integrity check alone can pass while a release check or a catalog reference
	// makes the world unplayable. Exercise the same loader before rotating either copy.
	FESQLResult CaptureChecked(FRequest& Job)
	{
		auto Result = Connection.CaptureMemory(Job.PlatformBudget, *Job.PlatformImage);
		if (!Result.IsSuccess()) return Result;
		if (Job.Cancelled.Load())
			return FESQLResult::Error(EESQLStatus::Cancelled, TEXT("Platform capture cancelled."));

		const auto& Plan = *Job.PlatformPlan;
		FESQLUpgradeReport Source, Loaded;
		FString SourceCatalog;
		TUniquePtr<ESQL::World::FPrivateWorld> Prepared;
		Result = ESQL::World::BuildMemory(Plan, *Job.PlatformImage, Loaded, Prepared,
			&Source, &SourceCatalog, Limits.MaxValueBytes, &Connection);
		if (!Result.IsSuccess()) return Result;
		if (!Source.WorldId.Equals(WorldId) || Source.Epoch != WorldEpoch || Source.Revision != WorkerRevision ||
			Source.Version != Plan.Releases.Num() || !SourceCatalog.Equals(Prepared->Connection.CatalogFingerprint()) ||
			Loaded.Revision != Source.Revision || Loaded.Epoch != Source.Epoch || Loaded.ClockUs != Source.ClockUs)
			return FESQLResult::Error(EESQLStatus::Refused, TEXT("This snapshot cannot reload at the captured revision."));
		return {};
	}
#endif

	void PublishReplica(ESQL::Resident::FReplicaImage& Image, ESQL::FHistory* Prepared = nullptr)
	{
		if (History.Capacity && Prepared)
		{
			check(Prepared->Capacity == History.Capacity);
			// Once the new batch fills the ring or hits its byte limit, none
			// of the old entries can survive. Retire those on the worker too.
			if (History.Entries.IsEmpty() || Prepared->Entries.Num() == History.Capacity ||
				Prepared->Version > Prepared->Entries.Num())
			{
				Swap(History.Entries, Prepared->Entries);
				Swap(History.Bytes, Prepared->Bytes);
				History.Version += Prepared->Version;
			}
			else
			{
				while (!Prepared->Entries.IsEmpty()) History.Push(Prepared->Entries.PopFrontValue());
			}
		}
		else if (History.Capacity)
			for (const auto& Pair : Image.Tables)
				for (const auto& Delta : Pair.Value.Changes)
					History.Record(Delta, TEXT("replica"), 0, Revision);
		Queries.Clear();
		Store.PublishReplica(Revision, Image);
	}

	void Deliver(int32 Limit = MAX_int32)
	{
		const int64 PriorRevision = Revision;
		int32 Count = 0, Commits = 0;
		int64 Released = 0;
		TArray<FESQLDelta> Changes;
		while (Count < Limit && Count < Pending.Num() && Pending[Count]->Ready.Load())
		{
			auto& Job = Pending[Count++];
			Released += Job->Bytes;
			Revision = Job->Result.Revision;
			if (History.Capacity && History.Epoch == Job->HistoryEpoch)
			{
				if (auto* Trace = Job->HistoryBatch.Get(); Trace && Trace->bCommitted)
				{
					while (!Trace->Log.Entries.IsEmpty())
					{
						auto Item = Trace->Log.Entries.PopFrontValue();
						Item.Entry.Revision = Revision;
						History.Push(MoveTemp(Item));
					}
				}
				else if (Job->Kind == EKind::Catalog)
					for (const auto& Delta : Job->Deltas) History.Record(Delta, TEXT("catalog"), Job->Id, Revision);
			}
			Commits += !Job->Deltas.IsEmpty();
			Changes.Append(MoveTemp(Job->Deltas));
#if WITH_EDITOR
			if (Play && Job->Kind == EKind::Read && Job->EditorTask) Play->bCapturing = false;
			if (Play && !Job->NewCatalog.IsEmpty())
			{
				Play->bSwapping = false;
				if (Job->Result.IsSuccess())
				{
					Play->Catalog = Job->NewCatalog;
					Queries.Clear();
					++Play->Generation;
				}
			}
			if (Play && Job->Kind == EKind::Read && !Job->EditorTask && !Job->bInspecting && !Job->Cancelled.Load())
				Play->Record(Job->Contract ? Job->Contract->Id : Job->Query.Sql.Left(128), Job->ReadMs, Job->Result);
#endif
		}
		// Only delivery makes room again for a worker that stopped at the byte limit.
		if (!Pending.IsEmpty())
		{
			FScopeLock Lock(&Mutex);
			BufferedBytes -= Released;
			TryLaunch();
		}
		if (Count == 0) return;
		TArray<FJob, TInlineAllocator<1>> Delivering;
		Delivering.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index) Delivering.Add(MoveTemp(Pending[Index]));
		Pending.PopFront(Count);
#if ESQL_WITH_PLATFORM_SAVES
		// Pending can already be empty while watchers or later callbacks in this
		// batch still need to bring game objects up to the published SQL revision.
		TGuardValue<bool> DeliveryGuard(bDelivering, true);
#endif
		if (PriorRevision != Revision || Changes.Num()) Queries.Invalidate(Changes);
		const double PublishStart = bProfile ? FPlatformTime::Seconds() : 0;
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(ExtendedSQL_Publish);
			Store.Publish(Revision, MoveTemp(Changes), Commits == 1);
		}
		if (PublishStart)
		{
			Sample.LastPublishUs = (FPlatformTime::Seconds() - PublishStart) * 1e6;
			TRACE_COUNTER_SET(ESQL_PublishUs, Sample.LastPublishUs);
			TRACE_COUNTER_SET(ESQL_PendingCount, Pending.Num());
		}
		for (const FJob& Job : Delivering)
		{
#if ESQL_WITH_PLATFORM_SAVES
			// Suspend can cancel a finished capture that is still waiting for
			// delivery. Unlike a native copy, it has not reached storage yet.
			if (Job->PlatformImage && Job->Cancelled.Load() && Job->Result.IsSuccess())
				Job->Result = FESQLResult::Error(EESQLStatus::Cancelled, TEXT("Platform save cancelled before publication."));
#endif
			if (Job->Kind == EKind::Read && Job->Cancelled.Load())
				Job->Result = FESQLResult::Error(EESQLStatus::Cancelled, TEXT("Read cancelled."));
			if (Job->Kind == EKind::Read || Job->Kind == EKind::ProjectedWrite) ++Diagnostics.Reads;
			if (Job->Kind == EKind::Write || Job->bPrepared) ++Diagnostics.Writes;
			if (Job->Kind == EKind::Copy || Job->Kind == EKind::Snapshot) ++Diagnostics.Copies;
			if (Job->Kind == EKind::Flush) ++Diagnostics.Flushes;
			Diagnostics.Record(Job->Result, Job->Contract ? &Job->Contract->Id : nullptr, Revision);
#if WITH_EDITOR
			if (!Job->bPrepared && Job->ReadFinished > 0)
				Job->Result.DeliveryUs = (FPlatformTime::Seconds() - Job->ReadFinished) * 1e6;
#endif
			TRACE_CPUPROFILER_EVENT_SCOPE(ExtendedSQL_Completion);
			const double Delivery = Job->Queued && bProfile ? FPlatformTime::Seconds() : 0;
			if (Delivery)
			{
				++Sample.Completed;
				if (Job->Result.Status == EESQLStatus::Refused) ++Sample.Refused;
				Sample.LastQueueUs = (Job->Start - Job->Queued) * 1e6;
				Sample.LastWorkerUs = (Job->End - Job->Start) * 1e6;
				Sample.LastProjectionReadUs = Job->ProjectionReadUs;
				TRACE_COUNTER_SET(ESQL_QueueUs, Sample.LastQueueUs);
				TRACE_COUNTER_SET(ESQL_WorkUs, Sample.LastWorkerUs);
			}
			Calls.Complete(Job->Id, MoveTemp(Job->Result));
			if (Delivery)
			{
				Sample.LastCallbackUs = (FPlatformTime::Seconds() - Delivery) * 1e6;
				TRACE_COUNTER_SET(ESQL_CallbackUs, Sample.LastCallbackUs);
			}
		}
	}
};

FESQLSession::FESQLSession(const FESQLProfile& Profile) : Impl(MakeUnique<FImpl>(Profile)) {}
FESQLSession::~FESQLSession() { Close(); }

#if ESQL_WITH_PLATFORM_SAVES
FESQLResult FESQLSession::Open(const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out)
{
	return OpenInternal(Profile, Out, nullptr);
}

FESQLResult FESQLSession::OpenInternal(const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out, ESQL::FConnection* Prepared)
#else
FESQLResult FESQLSession::Open(const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out)
#endif
{
	check(IsInGameThread());
	if (Out.IsValid()) return FESQLResult::Error(EESQLStatus::InUse, TEXT("Provide an empty session handle."));
#if ESQL_WITH_PLATFORM_SAVES
	FESQLResult Result = Prepared ? Profile.Validate() : Profile.CheckSupport();
#else
	FESQLResult Result = Profile.CheckSupport();
#endif
	if (!Result.IsSuccess()) return Result;
#if ESQL_WITH_LINUX_VFS
	const FString Key = ESQL::LinuxStorage::Key(Profile.Path);
	if (!Profile.SnapshotPath.IsEmpty() && Owners.Contains(ESQL::LinuxStorage::Key(Profile.SnapshotPath)))
		return FESQLResult::Error(EESQLStatus::InUse, TEXT("The snapshot is open as a world."));
	if (!Profile.CatalogPath.IsEmpty() && Owners.Contains(ESQL::LinuxStorage::Key(Profile.CatalogPath)))
#else
	const FString Key = FPaths::ConvertRelativePathToFull(Profile.Path).ToLower();
	if (!Profile.SnapshotPath.IsEmpty() && Owners.Contains(FPaths::ConvertRelativePathToFull(Profile.SnapshotPath).ToLower()))
		return FESQLResult::Error(EESQLStatus::InUse, TEXT("The snapshot is open as a world."));
	if (!Profile.CatalogPath.IsEmpty() && Owners.Contains(FPaths::ConvertRelativePathToFull(Profile.CatalogPath).ToLower()))
#endif
		return FESQLResult::Error(EESQLStatus::InUse, TEXT("The catalog is already open as a world."));
	if (!Profile.Path.IsEmpty())
	{
		if (const FString* Owner = Owners.Find(Key))
			return FESQLResult::Error(EESQLStatus::InUse, FString::Printf(TEXT("Database already owned by %s."), **Owner));
	}
	TSharedPtr<FESQLSession> Session = MakeShareable(new FESQLSession(Profile));
#if ESQL_WITH_PLATFORM_SAVES
	if (Prepared)
	{
		check(Profile.Storage == EESQLStorage::Memory && Profile.bManagedWorld && Profile.Role == EESQLRole::Authority);
		Swap(Session->Impl->Connection, *Prepared);
	}
	else
	{
		Result = Session->Impl->Connection.Open(Profile);
	}
#else
	Result = Session->Impl->Connection.Open(Profile);
#endif
	if (Result.IsSuccess() && Profile.bManagedWorld)
	{
		FESQLUpgradeReport Meta;
		Result = FESQLWorld::ReadMeta(Session->Impl->Connection.Get(), Meta);
		if (Result.IsSuccess() && Profile.RequiredWorldVersion > 0 && Meta.Version != Profile.RequiredWorldVersion)
			Result = FESQLResult::Error(Meta.Version < Profile.RequiredWorldVersion ? EESQLStatus::TooOld : EESQLStatus::TooNew,
				TEXT("The selected world needs another release. Upgrade a copy before opening it."));
		if (Result.IsSuccess() && (!Meta.ProfileId.Equals(Profile.Id) || Meta.WorldId.IsEmpty()))
			Result = FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("World identity does not match profile."));
		if (Result.IsSuccess())
		{
			Session->Impl->Revision = Session->Impl->WorkerRevision = Meta.Revision;
			Session->Impl->WorldId = Meta.WorldId;
			Session->Impl->WorldEpoch = Meta.Epoch;
			Session->Impl->ClockUs = Meta.ClockUs;
		}
	}
	if (Result.IsSuccess() && (!Profile.Resident.IsEmpty() || !Profile.Tracked.IsEmpty()))
	{
		TArray<FESQLTableImage> Images;
		auto* Db = Session->Impl->Connection.Get();
		const bool bReplica = Session->Impl->bReplica;
		if (bReplica && sqlite3_exec(Db, "PRAGMA query_only=OFF", nullptr, nullptr, nullptr) != SQLITE_OK)
			Result = ESQL::Execution::SqlError(sqlite3_errcode(Db));
		if (Result.IsSuccess()) Result = Session->Impl->Feed.Open(Db, Profile, Images);
		if (bReplica && sqlite3_exec(Db, "PRAGMA query_only=ON", nullptr, nullptr, nullptr) != SQLITE_OK)
			Result = ESQL::Execution::SqlError(sqlite3_errcode(Db));
		if (Result.IsSuccess()) Session->Impl->Store.Open(Profile.Resident, Images, bReplica);
		else if (Profile.Storage == EESQLStorage::Durable && Profile.OpenMode == EESQLOpenMode::Create)
			Session->Impl->Connection.Discard();
	}
	if (!Result.IsSuccess())
	{
		Session->Impl->Connection.Close();
		return Result;
	}
	Session->Impl->Connection.StartPlay();
	if (Profile.Storage == EESQLStorage::Durable)
	{
		Owners.Add(Key, Profile.Id);
		Session->Impl->OwnerKey = Key;
	}
	Session->Impl->bOpen = true;
	if (Session->Impl->bWritable)
		Session->Impl->Background = FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddLambda(
			[Weak = Session.ToWeakPtr()](){ if (auto Pinned = Weak.Pin()) Pinned->Suspend(); });
	Out = MoveTemp(Session);
	return {};
}

int64 FESQLSession::Read(FESQLStatement Statement, FCallback Callback)
{
	return ReadProjected(MoveTemp(Statement), {}, MoveTemp(Callback));
}

int64 FESQLSession::ReadProjected(FESQLStatement Statement, TFunction<void(const FESQLResult&)> Project, FCallback Callback)
{
	FJob Job = MakeShared<FRequest>(EKind::Read);
	Job->Query = MoveTemp(Statement);
	Job->Project = MoveTemp(Project);
	return Impl->Submit(MoveTemp(Job), MoveTemp(Callback));
}

int64 FESQLSession::WriteProjected(FESQLStatement Query, TFunction<bool(const FESQLResult&, FESQLCommand&)> Prepare, FCallback Callback)
{
	FJob Job = MakeShared<FRequest>(EKind::ProjectedWrite);
	Job->Query = MoveTemp(Query);
	Job->PrepareWrite = MoveTemp(Prepare);
	return Impl->Submit(MoveTemp(Job), MoveTemp(Callback));
}

int64 FESQLSession::Write(FESQLCommand Command, FCallback Callback)
{
	FJob Job = MakeShared<FRequest>(EKind::Write);
	Job->Command = MoveTemp(Command);
	return Impl->Submit(MoveTemp(Job), MoveTemp(Callback));
}

FESQLResult FESQLSession::LoadContract(const FString& Sql, const FString& ContractJson)
{
	check(IsInGameThread());
	if (!Impl->bOpen) return FESQLResult::Error(EESQLStatus::Closed, TEXT("Session is closed."));
	if (Impl->ReplicaLoad || !Impl->Pending.IsEmpty()) return FESQLResult::Error(EESQLStatus::Busy, TEXT("Load contracts before submitting work."));
	Impl->Pipe.WaitUntilEmpty();
	Impl->Statements.Reset();
	TSharedPtr<ESQL::FContract> Contract = MakeShared<ESQL::FContract>();
	FESQLResult Result = Contract->Load(Impl->Connection.Get(), Impl->Limits, Impl->bWritable, Sql, ContractJson);
	if (!Result.IsSuccess()) return Result;
	if (Impl->Contracts.Contains(Contract->Id))
		return FESQLResult::Error(EESQLStatus::InUse, TEXT("Contract already registered."));
	Impl->Contracts.Add(Contract->Id, Contract);
	return {};
}

bool FESQLSession::ConfigureCaches(int32 StatementCapacity, int32 ResultCapacity, int64 ResultByteLimit)
{
	check(IsInGameThread());
	if (!Impl->bOpen || Impl->ReplicaLoad || !Impl->Pending.IsEmpty() || StatementCapacity < 0 ||
		StatementCapacity > 1024 || ResultCapacity < 0 || ResultCapacity > 4096 || ResultByteLimit < 0) return false;
	Impl->Pipe.WaitUntilEmpty();
	Impl->Statements.Capacity = StatementCapacity;
	Impl->Statements.Reset();
	Impl->Queries.Configure(ResultCapacity, ResultByteLimit);
	return true;
}

void FESQLSession::ClearQueryCache()
{
	check(IsInGameThread());
	Impl->Queries.Clear();
}

FESQLCacheStats FESQLSession::GetCacheStats() const
{
	check(IsInGameThread());
	auto Stats = Impl->Queries.Stats;
	Stats.Statements = Impl->Statements.Count.Load();
	Stats.StatementHits = Impl->Statements.Hits.Load();
	Stats.StatementMisses = Impl->Statements.Misses.Load();
	Stats.StatementEvictions = Impl->Statements.Evictions.Load();
	return Stats;
}

bool FESQLSession::SetDeliveryBudget(int32 MaxGroupsPerUpdate, double MaxMilliseconds)
{
	check(IsInGameThread());
	if (MaxGroupsPerUpdate < 0 || !FMath::IsFinite(MaxMilliseconds) || MaxMilliseconds < 0) return false;
	Impl->DeliveryGroups = MaxGroupsPerUpdate;
	Impl->DeliverySeconds = MaxMilliseconds / 1000.;
	return true;
}

bool FESQLSession::GetQueryDependencies(const FString& Name, FESQLDependencies& Dependencies) const
{
	check(IsInGameThread());
	Dependencies = {};
	const auto Contract = Impl->Contracts.FindRef(Name);
	if (!Impl->bOpen || !Contract || Contract->bWrite || !Contract->Id.Equals(Name)) return false;
	const auto& Layout = Contract->Statements[0];
	Dependencies.WorldTables = Layout.WorldReads;
	Dependencies.CatalogTables = Layout.CatalogReads;
	for (const auto& Table : Layout.WorldReads)
	{
		if (Impl->Store.KeyColumns(Table, true)) Dependencies.Tracked.Add(Table);
		else Dependencies.bAnyCommit = true;
	}
	for (const auto& Table : Layout.CatalogReads)
	{
		if (ResidentColumns(Table) && !Impl->Store.KeyColumns(Table, true)) Dependencies.Tracked.AddUnique(Table);
		else Dependencies.bAnyCommit = true;
	}
	Dependencies.bAnyCommit |= Dependencies.Tracked.IsEmpty();
	return true;
}

int64 FESQLSession::ReadCached(const FString& Name, TMap<FString, FESQLValue> Inputs,
	FESQLQueryCacheOptions Options, FCallback Callback)
{
	check(IsInGameThread());
	if (Options.Policy != EESQLCachePolicy::UntilChanged) Options.Tables.Reset();
	else if (Options.bAutomaticDependencies)
	{
		FESQLDependencies Dependencies;
		if (!GetQueryDependencies(Name, Dependencies) || Dependencies.bAnyCommit) Options.Tables.Reset();
		else for (const auto& Table : Dependencies.Tracked) Options.Tables.AddUnique(Table);
	}
	if (Options.Policy != EESQLCachePolicy::Timed) Options.Seconds = 0;
	if (Options.Policy > EESQLCachePolicy::Session || !FMath::IsFinite(Options.Seconds) ||
		(Options.Policy == EESQLCachePolicy::Timed && Options.Seconds <= 0) ||
		(Impl->bOpen && Options.Tables.ContainsByPredicate([&](const FString& Table){ return !ChangeColumns(Table); })))
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid cache policy, lifetime or untracked dependency.")));
		return 0;
	}
	Options.Tables.Sort();
	return Impl->SubmitNamed(EKind::Read, Name, Inputs, MoveTemp(Callback), MoveTemp(Options));
}

int64 FESQLSession::ReadNamed(const FString& Name, TMap<FString, FESQLValue> Inputs, FCallback Callback)
{
	return Impl->SubmitNamed(EKind::Read, Name, Inputs, MoveTemp(Callback));
}

int64 FESQLSession::WriteNamed(const FString& Name, TMap<FString, FESQLValue> Inputs, FCallback Callback)
{
	return Impl->SubmitNamed(EKind::Write, Name, Inputs, MoveTemp(Callback));
}

bool FESQLSession::DescribeContract(const FString& Name, FESQLContractInfo& Out) const
{
	check(IsInGameThread());
	Out = {};
	const auto Contract = Impl->Contracts.FindRef(Name);
	if (!Impl->bOpen || !Contract || !Contract->Id.Equals(Name)) return false;
	Out.Version = Contract->SchemaVersion;
	Out.SourceRevision = Contract->SourceRevision;
	Out.bWrite = Contract->bWrite;
	Out.MaxSteps = Contract->MaxSteps;
	Out.bScalar = !Out.bWrite && Contract->MinRows == 1 && Contract->MaxRows == 1 && Contract->Columns.Num() == 1;
	for (const auto& Field : Contract->Parameters)
	{
		Out.bOptional |= Field.bNullable || Field.Default.IsSet();
		Out.Parameters.Add(Field.Name,Field.Type);
	}
	for (const auto& Field : Contract->Columns)
	{
		Out.bOptional |= Field.bNullable;
		Out.Columns.Add(Field.Name,Field.Type);
	}
	return true;
}

FESQLResult FESQLSession::BindPrecondition(FESQLPrecondition Rule, FESQLStatement& Statement) const
{
	check(IsInGameThread());
	Statement = {};
	if (!Impl->bOpen) return FESQLResult::Error(EESQLStatus::Closed, TEXT("Session is closed."));
	if (!Impl->bWritable) return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("A precondition requires a writer."));
	const auto Read = Impl->Contracts.FindRef(Rule.Query);
	if (!Read || !Read->Id.Equals(Rule.Query) || Read->bWrite || Rule.Requirement > EESQLRequirement::ScalarEquals ||
		(Rule.Requirement == EESQLRequirement::ScalarEquals && Read->Columns.Num() != 1))
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected a named read for the SQL precondition."));
	FESQLCommand Query;
	auto Checked = Read->Bind(Rule.Inputs, Query);
	if (!Checked.IsSuccess()) return Checked;
	Statement = MoveTemp(Query.Statements[0]);
	Statement.Guard = MakeShared<ESQL::FBoundGuard>(ESQL::FBoundGuard{Read, Rule.Requirement, MoveTemp(Rule.Expected)});
	Statement.RefusalReason = MoveTemp(Rule.Refusal);
	Statement.BeginCommandBudget = Read->MaxSteps;
	return {};
}

FESQLResult FESQLSession::BindBatch(TArray<FESQLNamedCommand> Calls, FESQLCommand& Out) const
{
	check(IsInGameThread());
	Out = {};
	if (!Impl->bOpen) return FESQLResult::Error(EESQLStatus::Closed, TEXT("Session is closed."));
	if (!Impl->bWritable) return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("A batch requires a writer."));
	if (Calls.IsEmpty() || Calls.Num() > Impl->Limits.MaxStatements)
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid SQL batch size."));
	FESQLCommand Batch;
	Batch.DebugName = TEXT("atomic_batch");
	for (auto& Call : Calls)
	{
		const auto Contract = Impl->Contracts.FindRef(Call.Command);
		if (!Contract || !Contract->Id.Equals(Call.Command))
			return FESQLResult::Error(EESQLStatus::NotFound, TEXT("Unknown SQL batch command."));
		if (!Contract->bWrite)
			return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("Only write commands can join a batch."));
		if (Call.Preconditions.Num() >= Impl->Limits.MaxStatements - Batch.Statements.Num())
			return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("Too many SQL preconditions."));
		for (auto& Rule : Call.Preconditions)
		{
			auto Checked = BindPrecondition(MoveTemp(Rule), Batch.Statements.AddDefaulted_GetRef());
			if (!Checked.IsSuccess()) return Checked;
		}
		FESQLCommand Bound;
		auto Result = Contract->Bind(Call.Inputs, Bound);
		if (!Result.IsSuccess()) return Result;
		if (Bound.Statements.IsEmpty() || Bound.Statements.Num() > Impl->Limits.MaxStatements - Batch.Statements.Num())
			return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("SQL batch exceeds the statement budget."));
		Bound.Statements[0].BeginCommandBudget = Bound.MaxSteps;
		if (!Contract->Columns.IsEmpty()) Bound.Statements.Last().Returning = Contract;
		Batch.Statements.Append(MoveTemp(Bound.Statements));
	}
	Out = MoveTemp(Batch);
	return {};
}

int64 FESQLSession::WriteBatch(TArray<FESQLNamedCommand> Calls, FCallback Callback)
{
	return SubmitBatch(MoveTemp(Calls), MoveTemp(Callback), false);
}

int64 FESQLSession::SubmitBatch(TArray<FESQLNamedCommand> Calls, FCallback Callback, bool bFrameGroup)
{
	FJob Job = MakeShared<FRequest>(EKind::Write);
	Job->bFrameGroup = bFrameGroup;
	auto Result = BindBatch(MoveTemp(Calls), Job->Command);
	if (Result.IsSuccess()) return Impl->Submit(MoveTemp(Job), MoveTemp(Callback));
	if (Callback) Callback(MoveTemp(Result));
	return 0;
}

void FESQLSession::SetProfiling(bool bEnabled)
{
	check(IsInGameThread());
	Impl->bProfile = bEnabled;
	Impl->Sample = {};
}

FESQLTraceSample FESQLSession::GetTraceSample() const
{
	check(IsInGameThread());
	auto Sample = Impl->Sample;
	Sample.Pending = NumPending();
	return Sample;
}

int64 FESQLSession::PatchJSON(const FString& Table, const FESQLKey& Key, const FString& Column, FString Patch, FCallback Callback)
{
	check(IsInGameThread());
	// A closed session has no tables left to check the arguments against.
	if (!Impl->bOpen) return Write({}, MoveTemp(Callback));
	const auto* Keys = Impl->Store.KeyColumns(Table, true);
	const auto* Columns = ChangeColumns(Table);
	const auto Invalid = [&]()
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected a tracked world row, complete key and non-key JSON column.")));
		return int64(0);
	};
	if (!Keys || !Columns || Keys->IsEmpty() || Keys->Num() != Key.Parts.Num() ||
		!ESQL::Format::ValidName(Table) || !ESQL::Format::ValidName(Column) || Keys->Contains(Column) ||
		!Columns->Contains(Column) || Patch.IsEmpty() || Patch.Len() != FCString::Strlen(*Patch)) return Invalid();
	FESQLCommand Command;
	Command.DebugName = TEXT("patch_json");
	auto& Step = Command.Statements.AddDefaulted_GetRef();
	Step.Sql = FString::Printf(TEXT("UPDATE main.\"%s\" SET \"%s\"=json_patch(coalesce(\"%s\",'{}'),:patch) ")
		TEXT("WHERE json_type(:patch)='object' AND json_type(coalesce(\"%s\",'{}'))='object'"), *Table, *Column, *Column, *Column);
	Step.Parameters.Add(TEXT("patch"), FESQLValue::Text(MoveTemp(Patch)));
	for (int32 I = 0; I < Keys->Num(); ++I)
	{
		const FString& Name = (*Keys)[I];
		if (!ESQL::Format::ValidName(Name)) return Invalid();
		const FString Parameter = FString::Printf(TEXT("key%d"), I);
		Step.Sql += FString::Printf(TEXT(" AND \"%s\"=:%s"), *Name, *Parameter);
		Step.Parameters.Add(Parameter, Key.Parts[I]);
	}
	Step.ExpectedChanges = 1;
	Step.RefusalReason = TEXT("Missing row or non-object JSON.");
	return Write(MoveTemp(Command), MoveTemp(Callback));
}

FESQLResult FESQLSession::ReadFrame(const FString& Name, TMap<FString, FESQLValue> Inputs) const
{
	check(IsInGameThread());
	auto Result = RunFrameQuery(Name, Inputs);
	++Impl->Diagnostics.Reads;
	const auto Contract = Result.IsSuccess() ? nullptr : Impl->Contracts.FindRef(Name);
	Impl->Diagnostics.Record(Result, Contract ? &Contract->Id : nullptr, Impl->Revision);
	return Result;
}

FESQLResult FESQLSession::RunFrameQuery(const FString& Name, TMap<FString, FESQLValue>& Inputs) const
{
	check(IsInGameThread());
	if (!Impl->bOpen) return FESQLResult::Error(EESQLStatus::Closed, TEXT("Session is closed."));
	const auto Contract = Impl->Contracts.FindRef(Name);
	if (!Contract || !Contract->Id.Equals(Name)) return FESQLResult::Error(EESQLStatus::NotFound, TEXT("Unknown frame query."));
	if (!Contract->bFrame || Impl->bDurable) return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("Use the queued read path."));
	// Submission is game-thread only. A pending worker must never block a calling frame
	// or expose a newer revision than the game-thread indexes.
	{
		FScopeLock Lock(&Impl->Mutex);
		if (Impl->ReplicaLoad || !Impl->Pending.IsEmpty() || Impl->bRunning)
			return FESQLResult::Error(EESQLStatus::Busy, TEXT("The local connection has pending work."));
		if (Impl->bFault) return FESQLResult::Error(EESQLStatus::Closed, TEXT("Reopen the session."));
	}
	FESQLCommand Bound;
	auto Result = Contract->Bind(Inputs, Bound);
	if (!Result.IsSuccess()) return Result;
	FESQLLimits Budget = Impl->Limits;
	Budget.MaxReadSteps = Contract->MaxSteps;
	Budget.MaxRows = Contract->MaxRows;
	const TAtomic<bool> Cancelled{false};
#if WITH_EDITOR
	const double Start = FPlatformTime::Seconds();
#endif
	ESQL::Functions::SetClock(Impl->Connection.Get(), Impl->ClockUs);
	Result = ESQL::Execution::Read(Impl->Connection.Get(), Bound.Statements[0], Budget, Cancelled, &Impl->Statements);
#if WITH_EDITOR
	if (Impl->Play) Impl->Play->Record(Name, (FPlatformTime::Seconds() - Start) * 1000., Result);
#endif
	if (Result.IsSuccess())
	{
		auto Shape = Contract->ValidateRows(Result);
		if (!Shape.IsSuccess()) return Shape;
		for (const auto& Column : Contract->Columns) Result.PinIds.Add(Column.PinId);
	}
	Result.Revision = Impl->Revision;
	return Result;
}

bool FESQLSession::CaptureResidents(const TArray<FString>& Tables, TArray<FESQLTableImage>& Images) const
{
	check(IsInGameThread());
	Images.Reset();
	return Impl->bOpen && Impl->Store.Capture(Tables, Images);
}

TSharedPtr<const FESQLResidentCut> FESQLSession::PinResidents(const TArray<FString>& Tables) const
{
	check(IsInGameThread());
	return Impl->bOpen ? Impl->Store.Pin(Tables) : nullptr;
}

bool FESQLSession::CanApplyReplica() const
{
	check(IsInGameThread());
	if (!Impl->bReplica || !Impl->bOpen || Impl->bUpdating || Impl->ReplicaLoad) return false;
	FScopeLock Lock(&Impl->Mutex);
	return Impl->Pending.IsEmpty() && !Impl->bRunning && !Impl->bFault;
}

TSharedPtr<uint8> FESQLSession::HoldReplicaReads()
{
	check(IsInGameThread());
	// Queued reads finish by themselves. An apply that its caller abandoned does not, so never wait for that.
	if (!Impl->bReplica || !Impl->bOpen || Impl->bFault || Impl->ReplicaLoad) return nullptr;
	auto Token = Impl->ReplicaHold.Pin();
	if (!Token) Impl->ReplicaHold = Token = MakeShared<uint8>(uint8(0));
	return Token;
}

ESQL::FReplicaView FESQLSession::ReplicaView() const
{
	check(IsInGameThread());
	check(Impl->bOpen && Impl->bReplica);
	return Impl->Store.Snapshot();
}

void FESQLSession::LaunchStreamTask(TUniqueFunction<void()> Work, bool bInteractive)
{
	check(IsInGameThread());
	// Only the game thread admits work. A join burst must not fill the
	// normal-priority queue with a projection for every connected viewer.
	static TAtomic<int32> InteractiveJobs{0};
	const bool bNormal = bInteractive && InteractiveJobs.Load() < 2;
	if (bNormal) ++InteractiveJobs;
	TrackReplicaTask(UE::Tasks::Launch(UE_SOURCE_LOCATION, [Work = MoveTemp(Work), bNormal]() mutable
	{
		Work();
		if (bNormal) --InteractiveJobs;
	}, bNormal ? UE::Tasks::ETaskPriority::Normal : UE::Tasks::ETaskPriority::BackgroundHigh));
}

void FESQLSession::DrainReplicaLoads()
{
	// A retracted job may enqueue disposal of an unused slot reservation.
	// Remove the handle before waiting so no array reference spans a launch.
	while (!ReplicaTasks.IsEmpty())
	{
		auto Task = ReplicaTasks.Pop(EAllowShrinking::No);
		Task.Wait();
	}
	ReplicaTasks.Empty();
}

bool FESQLSession::BeginReplicaApply(ESQL::FBuildReplica Build)
{
	if (!CanApplyReplica() || !Build || Impl->bDurable) return false;
	auto Load = MakeShared<FReplicaLoad>();
	Load->Image.Prior = ReplicaView();
	Impl->Statements.Reset();
	Swap(Load->Connection, Impl->Connection);
	Swap(Load->Feed, Impl->Feed);
	Load->Build = MoveTemp(Build);
	Impl->ReplicaLoad = Load;
	LaunchStreamTask(
		[Load, Limits = Impl->Limits, bUnwatched = !Impl->Store.HasWatchers(),
			Capacity = Impl->History.Capacity, Revision = Impl->Revision + 1]()
		{
			const double Start = FPlatformTime::Seconds();
			{
				FESQLCommand Command;
				TArray<ESQL::FReplicaBatch> Batches;
				TArray<FESQLDelta> Changes;
				// Shutdown can retract a queued task onto the draining thread.
				// Complete as a failed apply before decoding or executing SQL there.
				if (!IsInGameThread() && !Load->Abandoned.Load() &&
					Load->Build(Load->Image.Prior, Command, Batches, bUnwatched && !Capacity) &&
					!Load->Abandoned.Load())
				{
					Load->bChanged = !Command.Statements.IsEmpty();
					// Only the validated single-table rewrite covers the entire
					// resident budget and accounts for every prior key.
					if (bUnwatched && !Capacity && Load->Image.Prior.Num() == 1 && Batches.Num() > 1 &&
						Batches[0].NumMatched() > 0)
					{
						// Late observers compare both images bucket by bucket.
						Load->Feed.MatchedDestination = MakeShared<ESQL::FReplicaRows>();
						Load->Feed.MatchedDestination->Buckets.SetNum(Batches[0].ReplacementPrior->Buckets.Num());
					}
					Load->bSuccess = !Load->bChanged || CommitReplica(Load->Connection, Load->Feed,
						Limits, Command, Batches, Changes, Load->bFault);
					auto Next = MoveTemp(Load->Feed.MatchedDestination);
					if (Load->bSuccess && !Load->Abandoned.Load())
					{
						Load->Image.Bytes = Load->Feed.ResidentBytes();
						if (Next)
						{
							check(Changes.IsEmpty() && Next->Count == Batches[0].NumMatched());
							Load->Image.Tables.Add(Batches[0].ReplacementTable).Rows = MoveTemp(Next);
							Load->bDeferredObservers = true;
						}
						else Load->Image.Build(MoveTemp(Changes));
						if (Load->bChanged) Load->PrepareHistory(Capacity, Revision);
					}
				}
			}
			if (!IsInGameThread()) Load->WorkerUs = (FPlatformTime::Seconds() - Start) * 1e6;
			Load->Ready.Notify();
		}, true);
	return true;
}

bool FESQLSession::FinishReplicaApply(double& WorkerUs, TFunctionRef<void()> TakeProjection)
{
	check(IsInGameThread());
	if (Impl->bUpdating) return false;
	if (!Impl->ReplicaLoad) return true;
	if (!Impl->ReplicaLoad->Ready.IsNotified()) return false;
	const int32 Capacity = Impl->History.Capacity;
	const auto& Prepared = Impl->ReplicaLoad->PreparedHistory;
	const bool bHistoryChanged = Capacity && Impl->ReplicaLoad->bChanged && Impl->ReplicaLoad->bSuccess &&
		(!Prepared || Prepared->Capacity != Capacity);
	const bool bNotify = Impl->ReplicaLoad->bDeferredObservers && (Impl->Store.HasWatchers() || Capacity);
	if (bNotify || bHistoryChanged)
	{
		// Keep the connection private and the old cut visible until pending
		// subscriptions can be served. Never walk the rows during a pump.
		Impl->ReplicaLoad->bDeferredObservers = false;
		Impl->ReplicaLoad->Ready.Reset();
		LaunchStreamTask([Pending = Impl->ReplicaLoad, bNotify, Capacity, Revision = Impl->Revision + 1]()
		{
			const double Start = FPlatformTime::Seconds();
			if (!Pending->Abandoned.Load())
			{
				if (bNotify) Pending->Image.PrepareMatchedNotifications();
				Pending->PrepareHistory(Capacity, Revision);
			}
			Pending->WorkerUs += (FPlatformTime::Seconds() - Start) * 1e6;
			Pending->Ready.Notify();
		}, true);
		return false;
	}
	const auto KeepAlive = AsShared();
	auto Load = MoveTemp(Impl->ReplicaLoad);
	WorkerUs = Load->WorkerUs;
	Swap(Load->Connection, Impl->Connection);
	Swap(Load->Feed, Impl->Feed);
	if (Load->bFault)
	{
		Impl->bFault = true;
		Close();
	}
	else if (Load->bSuccess)
	{
		if (Load->bChanged)
		{
			TGuardValue<bool> Guard(Impl->bUpdating, true);
			Impl->Revision = ++Impl->WorkerRevision;
			Impl->PublishReplica(Load->Image, Load->PreparedHistory.Get());
		}
		if (Impl->bCloseAfterUpdate) Close();
		if (Impl->bOpen) TakeProjection();
	}
	ReleaseReplica(MoveTemp(Load));
	return true;
}

bool FESQLSession::ApplyReplica(const FESQLCommand& Command, TConstArrayView<ESQL::FReplicaBatch> Batches)
{
	if (!CanApplyReplica()) return false;
	Impl->Statements.Reset();
	TArray<FESQLDelta> Changes;
	if (!CommitReplica(Impl->Connection, Impl->Feed, Impl->Limits, Command, Batches, Changes, Impl->bFault))
	{
		if (Impl->bFault) Close();
		return false;
	}
	const auto KeepAlive = AsShared();
	{
		TGuardValue<bool> Guard(Impl->bUpdating, true);
		Impl->Revision = ++Impl->WorkerRevision;
		ESQL::Resident::FReplicaImage Image;
		Image.Prior = ReplicaView();
		Image.Bytes = Impl->Feed.ResidentBytes();
		Image.Build(MoveTemp(Changes));
		Impl->PublishReplica(Image);
	}
	if (Impl->bCloseAfterUpdate) Close();
	return Impl->bOpen;
}

int64 FESQLSession::ResidentBytes() const { return Impl->Store.Bytes; }
int64 FESQLSession::GetRevision() const { return Impl->Revision; }
FESQLLimits FESQLSession::GetLimits() const { return Impl->Limits; }
bool FESQLSession::SetWorldTimeUs(int64 Microseconds)
{
	check(IsInGameThread());
	if (!Impl->bOpen || !Impl->bWritable || Impl->bSuspending || Impl->bCollecting || Microseconds < Impl->ClockUs) return false;
	Impl->ClockUs = Microseconds;
	return true;
}

int64 FESQLSession::GetWorldTimeUs() const
{
	check(IsInGameThread());
	return Impl->ClockUs;
}

const TArray<FESQLValue>* FESQLSession::FindRow(const FString& Table, const FESQLKey& Key) const
{
	return Impl->Store.Find(Table, Key);
}

const TArray<FString>* FESQLSession::ResidentColumns(const FString& Table) const
{
	return Impl->Store.Columns(Table);
}

bool FESQLSession::HasResidentKey(const FString& Table, const TArray<FString>& Key, bool bRequireWritable) const
{
	if (bRequireWritable && !Impl->bWritable) return false;
	const auto* Names = Impl->Store.KeyColumns(Table, bRequireWritable);
	return Names && ResidentColumns(Table) && *Names == Key;
}

bool FESQLSession::ListKeys(const FString& Table, const FString& Column, const FESQLValue& Value, TArray<FESQLKey>& Out) const
{
	return Impl->Store.ListKeys(Table, Column, Value, Out);
}

const TArray<FString>* FESQLSession::ChangeColumns(const FString& Table) const
{
	return Impl->Store.Columns(Table, false);
}

int64 FESQLSession::WatchAll(FWatcher Handler)
{
	check(IsInGameThread());
	return Impl->bOpen ? Impl->Store.Watch({}, {}, {}, MoveTemp(Handler)) : 0;
}

int64 FESQLSession::WatchTable(const FString& Table, FWatcher Handler)
{
	check(IsInGameThread());
	return Impl->bOpen && !Table.IsEmpty() ? Impl->Store.Watch(Table, {}, {}, MoveTemp(Handler)) : 0;
}

int64 FESQLSession::WatchRow(const FString& Table, FESQLKey Key, FWatcher Handler)
{
	check(IsInGameThread());
	return Impl->bOpen && !Key.Parts.IsEmpty() ? Impl->Store.Watch(Table, MoveTemp(Key), {}, MoveTemp(Handler)) : 0;
}

int64 FESQLSession::WatchList(const FString& Table, const FString& Column, FESQLValue Value, FWatcher Handler)
{
	check(IsInGameThread());
	return Impl->bOpen && !Column.IsEmpty() ? Impl->Store.Watch(Table, FESQLKey({MoveTemp(Value)}), Column, MoveTemp(Handler)) : 0;
}

bool FESQLSession::Unwatch(int64 Handle)
{
	check(IsInGameThread());
	return Impl->Store.Unwatch(Handle);
}

bool FESQLSession::SetHistoryCapacity(int32 MaxEntries)
{
	check(IsInGameThread());
	if (!Impl->bOpen || MaxEntries < 0 || MaxEntries > ESQL::FHistory::MaxCapacity) return false;
	Impl->History.Clear();
	Impl->History.Capacity = MaxEntries;
	return true;
}

int32 FESQLSession::GetHistoryCapacity() const { return Impl->History.Capacity; }
int64 FESQLSession::GetHistoryVersion() const { return Impl->History.Version; }

void FESQLSession::ClearHistory()
{
	check(IsInGameThread());
	Impl->History.Clear();
}

TArray<FESQLHistoryEntry> FESQLSession::GetHistory(int32 MaxEntries, const FString& Table) const
{
	check(IsInGameThread());
	return Impl->History.Read(MaxEntries, Table);
}

bool FESQLSession::ConnectFrameWriter(UESQLFrameWriter* Writer)
{
	if (Impl->bFlushingFrames || Impl->bCollecting || Impl->bSuspending || Impl->bCloseAfterUpdate) return false;
	Impl->FrameWriter = Writer;
	return true;
}

bool FESQLSession::FlushFrameWrites()
{
	check(IsInGameThread());
	if (Impl->bFlushingFrames) return false;
	auto* Writer = Impl->FrameWriter.Get();
	if (!Writer) return true;
	TGuardValue<bool> Guard(Impl->bFlushingFrames, true);
	return Writer->FlushForSave(*this);
}

int64 FESQLSession::CopyTo(FString Destination, FCallback Callback)
{
	check(IsInGameThread());
	// A callback or collector may release the last owner during this call.
	const auto KeepAlive = DoesSharedInstanceExist() ? AsShared().ToSharedPtr() : TSharedPtr<FESQLSession>();
	if (!ESQL::FileLayer::IsNativeReady())
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::Unsupported, TEXT("Database copies require native file storage.")));
		return 0;
	}
	if (!FlushFrameWrites())
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::Refused, TEXT("Cannot collect pending frame writes.")));
		return 0;
	}
	FJob Job = MakeShared<FRequest>(EKind::Copy);
	Job->Destination = MoveTemp(Destination);
	return Impl->Submit(MoveTemp(Job), MoveTemp(Callback));
}

void FESQLSession::SetReportPolicy(FReportPolicy Policy)
{
	check(IsInGameThread());
	if (Policy) Impl->ReportPolicy = MakeShared<FReportPolicy>(MoveTemp(Policy));
	else Impl->ReportPolicy.Reset();
}

int64 FESQLSession::Report(FReportCallback Callback, bool bIncludeWorld, EESQLReportSource Source)
{
	check(IsInGameThread());
	const auto KeepAlive = AsShared();
	const auto Policy = Impl->ReportPolicy;
	if (!Impl->bOpen || !Impl->bWritable || !Policy || !(*Policy)(Source, bIncludeWorld))
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("Report access denied.")), {});
		return 0;
	}
	if (!ESQL::FileLayer::IsNativeReady())
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::Unsupported, TEXT("SQL reports require native file storage.")), {});
		return 0;
	}
	if (Impl->bReporting)
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::Busy, TEXT("Report in progress.")), {});
		return 0;
	}
	if (bIncludeWorld && !FlushFrameWrites())
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::Refused, TEXT("Cannot collect pending frame writes.")), {});
		return 0;
	}
	FJob Job = MakeShared<FRequest>(EKind::Report);
	Job->Report = MakeShared<ESQL::FReport>();
	Job->Report->Counters = Impl->Diagnostics;
	Job->Report->PublishedRevision = Impl->Revision;
	Job->Report->Pending = Impl->Pending.Num();
	Job->Report->bIncludeWorld = bIncludeWorld;
	Impl->bReporting = true;
	return Impl->Submit(Job, [this, Data = Job->Report, Reply = MoveTemp(Callback)](FESQLResult Result)
	{
		Impl->bReporting = false;
		if (Reply) Reply(MoveTemp(Result), MoveTemp(Data->Directory));
	});
}

const FString& FESQLSession::GetWorldId() const { return Impl->WorldId; }
int64 FESQLSession::GetWorldEpoch() const { return Impl->WorldEpoch; }
bool FESQLSession::CanSwitchSave() const
{
	check(IsInGameThread());
	if (!Impl->bOpen || Impl->bUpdating || Impl->bCloseAfterUpdate || Impl->bCollecting ||
		Impl->bSuspending || Impl->bFlushingFrames || Impl->ReplicaLoad) return false;
	// Suspend drains both already dispatched frame transactions and this tick's queued groups.
	for (const FJob& Job : Impl->Pending)
		if (!Job->bFrameGroup) return false;
	return true;
}

bool FESQLSession::CheckForeignKeys()
{
	check(IsInGameThread() && Impl->bOpen && Impl->Pending.IsEmpty() && !Impl->ReplicaLoad);
	Impl->Pipe.WaitUntilEmpty();
	return Impl->Connection.CheckForeignKeys();
}

bool FESQLSession::IsManagedAuthority() const
{
	return Impl->bOpen && Impl->bWritable && !Impl->WorldId.IsEmpty();
}
bool FESQLSession::HasCatalog() const { return Impl->bOpen && Impl->bCatalog; }
bool FESQLSession::IsDurableAuthority() const
{
	return IsManagedAuthority() && Impl->bDurable;
}
FESQLSession::FOnCollect& FESQLSession::OnCollect() { return Impl->Collect; }

int64 FESQLSession::SaveSlot(FESQLSlot Slot, TOptional<FESQLActorSnapshot> Actors, FSnapshotCallback Callback)
{
	check(IsInGameThread());
	// A callback or collector may release the last owner during this call.
	const auto KeepAlive = DoesSharedInstanceExist() ? AsShared().ToSharedPtr() : TSharedPtr<FESQLSession>();
	if (!ESQL::FileLayer::IsNativeReady())
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::Unsupported, TEXT("SQL slots require native file storage.")), {});
		return 0;
	}
	if (!FlushFrameWrites())
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::Refused, TEXT("Cannot collect pending frame writes.")), {});
		return 0;
	}
	FJob Job = MakeShared<FRequest>(EKind::Snapshot);
	Job->SnapshotSlot = MakeUnique<FESQLSlot>(MoveTemp(Slot));
	Job->Actors = MoveTemp(Actors);
	Job->Generation = MakeShared<FESQLGeneration>();
	return Impl->Submit(Job, [Generation = Job->Generation, Reply = MoveTemp(Callback)](FESQLResult Result)
	{
		if (Reply) Reply(MoveTemp(Result), MoveTemp(*Generation));
	});
}

int64 FESQLSession::SaveGameSlot(FESQLSlot Slot, USaveGame* Game, FSnapshotCallback Callback)
{
	// A collector may release the last owner while this call still uses the session.
	const auto KeepAlive = DoesSharedInstanceExist() ? AsShared().ToSharedPtr() : TSharedPtr<FESQLSession>();
	check(IsInGameThread());
	auto Refuse = [&](EESQLStatus Status, const TCHAR* Message)
	{
		if (Callback) Callback(FESQLResult::Error(Status, Message), {});
		return int64(0);
	};
	if (!ESQL::FileLayer::IsNativeReady())
		return Refuse(EESQLStatus::Unsupported, TEXT("Paired SQL slots require native file storage."));
	if (!IsManagedAuthority() || !IsValid(Game) || Slot.bSQLOnly || !Slot.Transform.Statements.IsEmpty())
		return Refuse(EESQLStatus::InvalidArgument, TEXT("Paired saves require a managed writer, SaveGame and no SQL-only transform."));
	if (!FlushFrameWrites()) return Refuse(EESQLStatus::Refused, TEXT("Cannot collect pending frame writes."));
	if (NumPending() || Impl->bCollecting || Impl->bSuspending)
		return Refuse(EESQLStatus::Busy, TEXT("Wait for pending SQL before capturing the SaveGame."));
	FJob Job = MakeShared<FRequest>(EKind::Snapshot);
	auto& Data = Job->Actors.Emplace();
	Data.WorldId = GetWorldId();
	Data.Revision = GetRevision();
	{
		TGuardValue<bool> Guard(Impl->bCollecting, true);
		if (!UGameplayStatics::SaveGameToMemory(Game, Data.Bytes)) Data.Bytes.Reset();
	}
	if (Data.Bytes.IsEmpty() || Data.Bytes.Num() > 64 * 1024 * 1024)
		return Refuse(EESQLStatus::InvalidArgument, TEXT("Cannot serialize the SaveGame within the slot limit."));
	Job->bStampCollectedRevision = true;
	Job->SnapshotSlot = MakeUnique<FESQLSlot>(MoveTemp(Slot));
	Job->Generation = MakeShared<FESQLGeneration>();
	return Impl->Submit(Job, [Generation = Job->Generation, Reply = MoveTemp(Callback)](FESQLResult Result)
	{
		if (Reply) Reply(MoveTemp(Result), MoveTemp(*Generation));
	});
}

#if ESQL_WITH_PLATFORM_SAVES
void FESQLSession::CapturePlatform(int32 MaxBytes, const FESQLWorldPlan& Plan, USaveGame* Game, FPlatformCapture Callback)
{
	check(IsInGameThread());
	const auto KeepAlive = AsShared();
	auto Reject = [&](EESQLStatus Status, const TCHAR* Message)
	{
		Callback(FESQLResult::Error(Status, Message), {}, {});
	};
	if (!IsManagedAuthority() || Impl->bDurable)
		return Reject(EESQLStatus::Closed, TEXT("Expected an open managed memory world."));
	if (Game && Impl->bDelivering)
		return Reject(EESQLStatus::Busy, TEXT("Finish delivering SQL results before capturing paired game data."));
	if (Impl->bCollecting || Impl->bClosing || Impl->bSuspending || Impl->bCloseAfterUpdate)
		return Reject(EESQLStatus::Busy, TEXT("A session barrier is already active."));
	if (!FlushFrameWrites())
		return Reject(EESQLStatus::Refused, TEXT("Cannot collect pending frame writes."));
	TArray<uint8> Paired;
	if (Game)
	{
		if (!IsValid(Game)) return Reject(EESQLStatus::InvalidArgument, TEXT("Invalid SaveGame."));
		if (NumPending()) return Reject(EESQLStatus::Busy, TEXT("Drain SQL before capturing a paired save."));
		{
			TGuardValue<bool> Guard(Impl->bCollecting, true);
			if (!UGameplayStatics::SaveGameToMemory(Game, Paired)) Paired.Reset();
		}
		if (Paired.IsEmpty()) return Reject(EESQLStatus::Failed, TEXT("Cannot serialize the paired SaveGame."));
		if (Paired.Num() > 64 * 1024 * 1024 || Paired.Num() >= MaxBytes)
			return Reject(EESQLStatus::TooLarge, TEXT("Paired save exceeds its budget."));
	}
	// Use the existing snapshot barrier so collectors and capture share one writer queue entry.
	FJob Job = MakeShared<FRequest>(EKind::Snapshot);
	Job->PlatformImage = MakeShared<TArray<uint8>>();
	Job->PlatformPlan = MakeUnique<FESQLWorldPlan>(Plan);
	Job->PlatformBudget = FMath::Min(Plan.MaxImageMB * 1024 * 1024, MaxBytes - Paired.Num());
	Impl->Submit(Job, [Image = Job->PlatformImage, Data = MoveTemp(Paired), Reply = MoveTemp(Callback)](FESQLResult Result) mutable
	{
		Reply(MoveTemp(Result), MoveTemp(*Image), MoveTemp(Data));
	});
}
#endif

FESQLResult FESQLSession::Suspend(double TimeoutSeconds)
{
	check(IsInGameThread());
	if (!Impl->bOpen) return FESQLResult::Error(EESQLStatus::Closed, TEXT("Session is closed."));
	if (Impl->ReplicaLoad || Impl->bUpdating || Impl->bCollecting || Impl->bSuspending)
		return FESQLResult::Error(EESQLStatus::Busy, TEXT("A session barrier is already active."));
	if (!(TimeoutSeconds > 0 && TimeoutSeconds <= 300))
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected a bounded suspend deadline."));
	const auto KeepAlive = AsShared();
	// A refused frame transaction already has its answer. It may not keep the rest of the world from the disk.
	const bool bFrameAccepted = FlushFrameWrites();
	const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
	auto Reply = MakeShared<FESQLResult>();
	{
		TGuardValue<bool> Barrier(Impl->bSuspending, true);
		TGuardValue<bool> Guard(Impl->bUpdating, true);
		ON_SCOPE_EXIT
		{
			FScopeLock Lock(&Impl->Mutex);
			Impl->bExpedited = false;
		};
		for (const FJob& Job : Impl->Pending)
			if (Job->Kind == EKind::Snapshot || Job->Kind == EKind::Copy || Job->Report) Job->Cancelled.Store(true);
		Impl->Submit(MakeShared<FRequest>(EKind::Flush), [Reply](FESQLResult Result){ *Reply = MoveTemp(Result); });
		while (!Impl->Pending.IsEmpty())
		{
			const double Remaining = Deadline - FPlatformTime::Seconds();
			Impl->Expedite();
			if (Remaining <= 0 || !Impl->Pipe.WaitUntilEmpty(FTimespan::FromSeconds(Remaining)))
				return FESQLResult::Error(EESQLStatus::OutcomeUnknown, TEXT("Suspend deadline expired. Check recovery before retry."));
			Impl->Deliver();
		}
	}
	if (Impl->bCloseAfterUpdate) Close();
	if (Reply->IsSuccess() && !bFrameAccepted)
		return FESQLResult::Error(EESQLStatus::Refused, TEXT("Cannot collect pending frame writes."));
	return MoveTemp(*Reply);
}

bool FESQLSession::Cancel(int64 Ticket)
{
	check(IsInGameThread());
	if (Ticket < 0) return Impl->Queries.Cancel(Ticket);
	// Only accepted requests receive consecutive tickets. Delivery removes a prefix,
	// leaving even cancelled entries in order until their callbacks run.
	const auto& Pending = Impl->Pending;
	if (Pending.IsEmpty() || Ticket < Pending.First()->Id || Ticket > Pending.Last()->Id) return false;
	const FJob& Job = Pending[static_cast<int32>(Ticket - Pending.First()->Id)];
	check(Job->Id == Ticket);
	FScopeLock Lock(&Impl->Mutex);
	if (Job->bStarted && Job->Kind != EKind::Read) return false;
	return !Job->Cancelled.Exchange(true);
}

FSimpleMulticastDelegate& FESQLSession::OnUpdated() { return Impl->Updated; }
FSimpleMulticastDelegate& FESQLSession::OnClosed() { return Impl->Closed; }

void FESQLSession::Update()
{
	check(IsInGameThread());
	if (!Impl->bOpen || Impl->bUpdating || Impl->bCollecting) return;
	const auto KeepAlive = AsShared();
	{
		TGuardValue<bool> Guard(Impl->bUpdating, true);
		const int32 MaxGroups = Impl->DeliveryGroups;
		const double Seconds = Impl->DeliverySeconds;
		if (!MaxGroups && !Seconds) Impl->Deliver();
		else
		{
			// Snapshot the ready prefix before invoking user code. A callback may enqueue another job.
			const double Start = FPlatformTime::Seconds();
			int32 Available = 0;
			while (Available < Impl->Pending.Num() && Impl->Pending[Available]->Ready.Load())
				Available += Impl->Pending[Available]->GroupSize;
			if (Available == 0) Impl->Deliver(0);
			if (Available && !Seconds)
			{
				// Nothing is measured between the groups, so publish them together. A watcher still gets one call.
				int32 Count = 0;
				for (int32 Groups = 0; Groups < MaxGroups && Count < Available; ++Groups) Count += Impl->Pending[Count]->GroupSize;
				Impl->Deliver(Count);
				Available = 0;
			}
			for (int32 Groups = 0; Available && (!MaxGroups || Groups < MaxGroups); ++Groups)
			{
				const int32 Size = Impl->Pending.First()->GroupSize;
				Impl->Deliver(Size);
				Available -= Size;
				if (Impl->bCloseAfterUpdate || (Seconds > 0 && FPlatformTime::Seconds() - Start >= Seconds)) break;
			}
		}
		if (!Impl->bCloseAfterUpdate) Impl->Updated.Broadcast();
	}
	if (Impl->bCloseAfterUpdate) Close();
}

FESQLResult FESQLSession::Close()
{
	check(IsInGameThread());
	if (!Impl->bOpen) return {};
	if (Impl->bCollecting || Impl->bFlushingFrames) return FESQLResult::Error(EESQLStatus::Busy, TEXT("Collection in progress."));
	if (Impl->bUpdating)
	{
		Impl->bCloseAfterUpdate = true;
		return {};
	}
	// A completion may release its last external owner or re-enter Close.
	const auto KeepAlive = DoesSharedInstanceExist() ? AsShared().ToSharedPtr() : TSharedPtr<FESQLSession>();
	TGuardValue<bool> Guard(Impl->bClosing, true);
	FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Remove(Impl->Background);
	const bool bFrameAccepted = FlushFrameWrites();
	FESQLResult Collected;
	if (Impl->bWritable && Impl->Collect.IsBound())
		Impl->Submit(MakeShared<FRequest>(EKind::Flush), [&Collected](FESQLResult Result){ Collected = MoveTemp(Result); });
	Impl->bOpen = false;
	if (Impl->ReplicaLoad)
	{
		Impl->ReplicaLoad->Abandoned.Store(true);
		ReleaseReplica(MoveTemp(Impl->ReplicaLoad));
	}
	do
	{
		Impl->Expedite();
		Impl->Pipe.WaitUntilEmpty();
		Impl->Deliver();
	} while (!Impl->Pending.IsEmpty());
	Impl->Pipe.WaitUntilEmpty();
	Impl->Queries.Clear();
	Impl->Statements.Reset();
	// A checksum over a world with a storage fault would vouch for the damage.
	FESQLResult Result = Impl->Connection.Close(!Impl->bFault);
	if (!Impl->OwnerKey.IsEmpty()) Owners.Remove(Impl->OwnerKey);
	Impl->Closed.Broadcast();
	Impl->Closed.Clear();
	Impl->Updated.Clear();
	{
		// A handler may own an object that unsubscribes when it is destroyed. It must not find a store that is half gone.
		const auto Retired = MoveTemp(Impl->Store);
		Impl->Store = {};
	}
	Impl->History.Clear();
	Impl->History.Capacity = 0;
	Impl->Collect.Clear();
	Impl->ReportPolicy.Reset();
	if (!Result.IsSuccess()) return Result;
	if (!bFrameAccepted) return FESQLResult::Error(EESQLStatus::Refused, TEXT("Could not submit all frame groups before close."));
	return Collected;
}

bool FESQLSession::IsOpen() const { return Impl->bOpen; }
bool FESQLSession::HasEnded() const { return !Impl->bOpen && !Impl->bClosing; }
int32 FESQLSession::NumPending() const { return Impl->Pending.Num() + int32(Impl->ReplicaLoad.IsValid()); }
int32 FESQLSession::MaxPending() const { return Impl->Limits.MaxQueueDepth; }
const FString& FESQLSession::GetId() const { return Impl->Id; }

#if WITH_EDITOR
void FESQLPIE::Register(FESQLSession& Session, const FESQLProfile& Profile, int32 Instance)
{
	auto& Play = Session.Impl->Play;
	Play = MakeUnique<ESQL::FPlay>();
	Play->Source = FString::Printf(TEXT("PIE %d · %s"), Instance, *Profile.Id);
	Play->Profile = Profile.Id;
	Play->Instance = Instance;
	Play->bReplica = Profile.Role == EESQLRole::Replica;
	Play->Catalog = Profile.CatalogPath;
	Play->MaxImageMB = Profile.MaxImageMB;
	Play->bManaged = Profile.bManagedWorld;
	for (const auto& Spec : Profile.Resident)
		if (Spec.bCatalog) Play->CatalogTables.Add(Spec);
}

bool FESQLPIE::Describe(const FESQLSession& Session, FESQLPlayInfo& Out)
{
	check(IsInGameThread());
	Out = {};
	const auto& State = *Session.Impl;
	if (!State.bOpen || !State.Play) return false;
	State.Play->Describe(Out);
	Out.Revision = State.Revision;
	Out.Pending = State.Pending.Num();
	Out.Capacity = State.Limits.MaxQueueDepth;
	return true;
}

int64 FESQLPIE::Capture(FESQLSession& Session, FCapture Callback)
{
	check(IsInGameThread());
	auto& State = *Session.Impl;
	auto View = MakeShared<FESQLInspection>();
	if (!Describe(Session, View->Info) || State.Play->bSwapping || State.Play->bCapturing)
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::Busy,
			TEXT("Choose an open PIE session and wait for any earlier capture or swap.")), nullptr);
		return 0;
	}
	View->Limits = State.Limits;
	auto Job = MakeShared<FRequest>(EKind::Read);
	Job->EditorTask = [View, MaxMB = State.Play->MaxImageMB](ESQL::FConnection& Source, ESQL::FFeed&, TArray<FESQLDelta>&)
	{
		// A failed private copy must not fault a healthy play session.
		auto Result = Source.Capture(*View->Copy, MaxMB);
		return Result.IsSuccess() ? Result : FESQLResult::Error(EESQLStatus::Refused, Result.Message, Result.SQLiteCode);
	};
	const int64 Ticket = State.Submit(Job, [View, Done = MoveTemp(Callback)](FESQLResult Result)
	{
		View->Info.Revision = Result.Revision;
		const bool bOk = Result.IsSuccess();
		if (Done) Done(MoveTemp(Result), bOk ? View.ToSharedPtr() : nullptr);
	});
	if (Ticket) State.Play->bCapturing = true;
	return Ticket;
}

int64 FESQLPIE::Read(FESQLSession& Session, FESQLStatement Statement, FESQLSession::FCallback Callback)
{
	check(IsInGameThread());
	auto Job = MakeShared<FRequest>(EKind::Read);
	Job->Query = MoveTemp(Statement);
	Job->bInspecting = true;
	return Session.Impl->Submit(Job, MoveTemp(Callback));
}

int64 FESQLPIE::SwapCatalog(FESQLSession& Session, FString Path, FESQLSession::FCallback Callback)
{
	check(IsInGameThread());
	auto& State = *Session.Impl;
	auto& Play = State.Play;
	if (!State.bOpen || !Play || !State.bWritable || Play->Catalog.IsEmpty() || Play->bManaged ||
		Play->bSwapping || Path.IsEmpty() || FPaths::IsRelative(Path) || Path.Len() != FCString::Strlen(*Path))
	{
		if (Callback) Callback(FESQLResult::Error(EESQLStatus::Refused,
			TEXT("Select an idle PIE authority with a catalog and an absolute image path. Managed saves require a reopen.")));
		return 0;
	}
	FESQLProfile Catalog;
	Catalog.MaxImageMB = Play->MaxImageMB;
	Catalog.Limits = State.Limits;
	Catalog.Resident = Play->CatalogTables;
	Catalog.MaxResidentBytes = State.MaxBufferedBytes;
	auto Job = MakeShared<FRequest>(EKind::Catalog);
	Job->NewCatalog = Path;
	Job->EditorTask = [Path = MoveTemp(Path), Catalog = MoveTemp(Catalog)](
		ESQL::FConnection& Connection, ESQL::FFeed& Feed, TArray<FESQLDelta>& Deltas)
	{
		auto Result = Connection.SwapCatalog(Path, Catalog, Feed, Deltas);
		if (Result.Status == EESQLStatus::Damaged || Result.Status == EESQLStatus::StorageFailed)
			Result.Status = EESQLStatus::Refused;
		return Result;
	};
	// Submit can reject synchronously. Only an accepted job owns the swap reservation.
	const int64 Ticket = State.Submit(Job, MoveTemp(Callback));
	if (Ticket) Play->bSwapping = true;
	return Ticket;
}
#endif
