// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLJobs.h"
#include "Algo/BinarySearch.h"
#include "Engine/World.h"

namespace ESQL::Jobs
{
	static const FString Table = TEXT("sql_jobs");
	static const FString Failed = TEXT("sql_failed_jobs");

	static double Delay(const FESQLQueueOptions& Options, int64 Attempts)
	{
		if (!Attempts) return 0;
		if (Options.RetryMultiplier == 1) return Options.RetrySeconds;
		const double Limit = Options.MaxRetrySeconds > 0 ? Options.MaxRetrySeconds : TNumericLimits<double>::Max();
		const double Seconds = Options.RetrySeconds * FMath::Pow(Options.RetryMultiplier, double(Attempts - 1));
		return FMath::IsFinite(Seconds) ? FMath::Min(Seconds, Limit) : Limit;
	}

	static bool Keys(const FESQLSession& Active, const FString& Queue, TArray<FESQLKey>& Out)
	{
		return Active.ListKeys(Table, TEXT("queue_id"), FESQLValue::Text(Queue), Out);
	}

	static FESQLJob Decode(const TArray<FESQLValue>& Row)
	{
		FESQLJob Job;
		Job.JobId = Row[2].TextValue;
		Job.Payload = Row[3].TextValue;
		Job.Duration = Row[4].RealValue;
		Job.Elapsed = Row[5].RealValue;
		Job.Attempts = Row[6].IntegerValue;
		if (Row.Num() == 11)
		{
			Job.FailureId = Row[0].TextValue;
			Job.FailureKind = Row[7].TextValue;
			Job.FailureReason = Row[8].TextValue;
			Job.SQLiteCode = int32(Row[9].IntegerValue);
			Job.FailedAtUtc = FDateTime(Row[10].IntegerValue);
		}
		return Job;
	}

	static void Identify(FESQLStatement& Step, int64 Sequence, const FString& Queue)
	{
		Step.Parameters.Add(TEXT("seq"), FESQLValue::Integer(Sequence));
		Step.Parameters.Add(TEXT("queue"), FESQLValue::Text(Queue));
	}

	static void RemoveJob(FESQLCommand& Work, int64 Sequence, const FString& Queue, const FESQLJob& Job)
	{
		auto& Remove = Work.Statements.AddDefaulted_GetRef();
		Remove.Sql = TEXT("DELETE FROM main.sql_jobs WHERE seq=:seq AND queue_id=:queue AND job_id=:id AND payload=:payload");
		Identify(Remove, Sequence, Queue);
		Remove.Parameters.Add(TEXT("id"), FESQLValue::Text(Job.JobId));
		Remove.Parameters.Add(TEXT("payload"), FESQLValue::Text(Job.Payload));
		Remove.ExpectedChanges = 1;
	}
}

UESQLJobQueue* UESQLJobQueue::RunQueue(UObject* WorldContextObject, const FString& ProfileId, const FESQLQueueOptions& Options)
{
	auto* Node = NewObject<UESQLJobQueue>();
	Node->InitAsyncAction(WorldContextObject);
	Node->Profile = ProfileId;
	Node->Settings = Options;
	return Node;
}

FString UESQLJobQueue::SQLJobSchema()
{
	return TEXT("CREATE TABLE sql_jobs(seq INTEGER PRIMARY KEY AUTOINCREMENT,queue_id TEXT NOT NULL,")
		TEXT("job_id TEXT NOT NULL,payload TEXT NOT NULL,duration REAL NOT NULL CHECK(duration>=0),")
		TEXT("elapsed REAL NOT NULL DEFAULT 0 CHECK(elapsed BETWEEN 0 AND duration),")
		TEXT("attempts INTEGER NOT NULL DEFAULT 0 CHECK(attempts>=0),UNIQUE(queue_id,job_id)) STRICT;");
}

FString UESQLJobQueue::SQLFailedJobSchema()
{
	return TEXT("CREATE TABLE sql_failed_jobs(failure_id TEXT PRIMARY KEY,queue_id TEXT NOT NULL,")
		TEXT("job_id TEXT NOT NULL,payload TEXT NOT NULL,duration REAL NOT NULL CHECK(duration>=0),")
		TEXT("elapsed REAL NOT NULL CHECK(elapsed BETWEEN 0 AND duration),attempts INTEGER NOT NULL CHECK(attempts>0),")
		TEXT("failure_kind TEXT NOT NULL,reason TEXT NOT NULL,sqlite_code INTEGER NOT NULL,failed_ticks INTEGER NOT NULL,")
		TEXT("UNIQUE(queue_id,job_id)) STRICT;");
}

void UESQLJobQueue::ExecuteAction()
{
	const auto Active = OpenWatch(Profile);
	if (!Active) return;
	const auto* World = EF::GetWorld(GetWorldContextObject());
	const auto* Columns = Active->ResidentColumns(ESQL::Jobs::Table);
	const TArray<FString> Expected = {TEXT("seq"), TEXT("queue_id"), TEXT("job_id"), TEXT("payload"),
		TEXT("duration"), TEXT("elapsed"), TEXT("attempts")};
	TArray<FESQLKey> Keys;
	const auto* Failures = Active->ResidentColumns(ESQL::Jobs::Failed);
	const TArray<FString> FailedLayout = {TEXT("failure_id"), TEXT("queue_id"), TEXT("job_id"), TEXT("payload"),
		TEXT("duration"), TEXT("elapsed"), TEXT("attempts"), TEXT("failure_kind"), TEXT("reason"), TEXT("sqlite_code"), TEXT("failed_ticks")};
	bFailureStore = Failures && *Failures == FailedLayout && Active->HasResidentKey(ESQL::Jobs::Failed, {TEXT("failure_id")}, true) &&
		Active->ListKeys(ESQL::Jobs::Failed, TEXT("queue_id"), FESQLValue::Text(Settings.Queue), Keys);
	if ((Settings.MaxRetries >= 0 || Failures) && !bFailureStore)
	{
		FailAction(FESQLResult::Error(EESQLStatus::InvalidProfile,
			TEXT("Use SQL Failed Job Schema and declare sql_failed_jobs resident with a queue_id list.")).ToEFResult());
		return;
	}
	if (!World || World->GetNetMode() == NM_Client || Settings.Queue.IsEmpty() || Settings.CompleteCommand.IsEmpty() ||
		!FMath::IsFinite(Settings.CheckpointSeconds) || Settings.CheckpointSeconds <= 0 ||
		!FMath::IsFinite(Settings.RetrySeconds) || Settings.RetrySeconds <= 0 ||
		Settings.MaxRetries < -1 || !FMath::IsFinite(Settings.RetryMultiplier) || Settings.RetryMultiplier < 1 ||
		!FMath::IsFinite(Settings.MaxRetrySeconds) || (Settings.MaxRetrySeconds != 0 && Settings.MaxRetrySeconds < Settings.RetrySeconds) ||
		!Columns || *Columns != Expected || !Active->HasResidentKey(ESQL::Jobs::Table, {TEXT("seq")}, true) ||
		!ESQL::Jobs::Keys(*Active, Settings.Queue, Keys))
	{
		FailAction(FESQLResult::Error(EESQLStatus::InvalidProfile,
			TEXT("Expected local authority, a named queue and completion command, positive intervals and resident sql_jobs with queue_id list.")).ToEFResult());
		return;
	}
	static TArray<TWeakObjectPtr<UESQLJobQueue>> Owners;
	Owners.RemoveAllSwap([](const auto& Owner){ return !Owner.IsValid() || !Owner->Session.IsValid(); });
	for (const auto& Owner : Owners)
	{
		if (Owner->Session.Pin() == Active && Owner->Settings.Queue.Equals(Settings.Queue))
		{
			FailAction(FESQLResult::Error(EESQLStatus::InUse, TEXT("Queue already running.")).ToEFResult());
			return;
		}
	}
	Owners.Add(this);
	Session = Active;
	// Sort the list once. Later changes only touch their own entries, so a long queue costs no more per job.
	for (const auto& Key : Keys) Order.Add(Key.Parts[0].IntegerValue);
	ListWatch = Active->WatchList(ESQL::Jobs::Table, TEXT("queue_id"), FESQLValue::Text(Settings.Queue),
		MakeWeakCallback<int64, TConstArrayView<FESQLDelta>>([this](int64, TConstArrayView<FESQLDelta> Changes){ Listed(Changes); }));
	if (!ListWatch)
	{
		FailAction(FESQLResult::Error(EESQLStatus::Busy, TEXT("Could not subscribe to the job queue.")).ToEFResult());
		return;
	}
	Updated = Active->OnUpdated().AddUObject(this, &UESQLJobQueue::Pump);
	Collecting = Active->OnCollect().AddUObject(this, &UESQLJobQueue::Collect);
	Closed = Active->OnClosed().AddWeakLambda(this, [this]()
	{
		FailAction(FESQLResult::Error(EESQLStatus::Closed, TEXT("Queue session closed.")).ToEFResult());
	});
	Reload();
	Stamp = FPlatformTime::Seconds();
}

void UESQLJobQueue::Listed(TConstArrayView<FESQLDelta> Changes)
{
	for (const auto& Change : Changes)
	{
		const int64 Sequence = Change.Key[0].IntegerValue;
		const int32 Index = Algo::LowerBound(Order, Sequence);
		const bool bKnown = Order.IsValidIndex(Index) && Order[Index] == Sequence;
		if (Change.After.IsEmpty())
		{
			if (bKnown) Order.RemoveAt(Index, 1, EAllowShrinking::No);
		}
		else if (!bKnown) Order.Insert(Sequence, Index);
		else if (Sequence == Head) bEdited = true;
	}
}

void UESQLJobQueue::Reload()
{
	const auto Active = Session.Pin();
	const int64 Next = Order.IsEmpty() ? 0 : Order[0];
	const bool bSame = Next == Head;
	if (!Active || (bSame && !bEdited)) return;
	bEdited = false;
	const FESQLJob Prior = MoveTemp(Current);
	Head = Next;
	Current = Head ? ESQL::Jobs::Decode(*Active->FindRow(ESQL::Jobs::Table, FESQLKey({FESQLValue::Integer(Head)}))) : FESQLJob{};
	Persisted = Current.Elapsed;
	if (bSame)
	{
		// A project command can hurry, extend or replace the running job. Keep the progress its row has not seen.
		Current.Elapsed = FMath::Min(Current.Duration, FMath::Max(Current.Elapsed, Prior.Elapsed));
		Current.Attempts = FMath::Max(Current.Attempts, Prior.Attempts);
		Current.RetryRemainingSeconds = Prior.RetryRemainingSeconds;
		return;
	}
	Current.RetryRemainingSeconds = ESQL::Jobs::Delay(Settings, Current.Attempts);
	Stamp = FPlatformTime::Seconds();
}

TArray<FESQLJob> UESQLJobQueue::GetSQLJobs() const
{
	TArray<FESQLJob> Result;
	const auto Active = Session.Pin();
	TArray<FESQLKey> Keys;
	if (Active && ESQL::Jobs::Keys(*Active, Settings.Queue, Keys))
		for (const auto& Key : Keys)
			Result.Add(Key.Parts[0].IntegerValue == Head ? Current : ESQL::Jobs::Decode(*Active->FindRow(ESQL::Jobs::Table, Key)));
	return Result;
}

bool UESQLJobQueue::EnqueueSQLJob(const FString& JobId, const FString& Payload, double Duration)
{
	const auto Active = Session.Pin();
	if (!Active || JobId.IsEmpty() || !FMath::IsFinite(Duration) || Duration < 0) return false;
	FESQLCommand Command;
	auto& Step = Command.Statements.AddDefaulted_GetRef();
	Step.Sql = TEXT("INSERT INTO main.sql_jobs(queue_id,job_id,payload,duration) SELECT :queue,:id,:payload,:duration");
	if (bFailureStore)
		Step.Sql += TEXT(" WHERE NOT EXISTS(SELECT 1 FROM main.sql_failed_jobs WHERE queue_id=:queue AND job_id=:id)");
	Step.Parameters.Add(TEXT("queue"), FESQLValue::Text(Settings.Queue));
	Step.Parameters.Add(TEXT("id"), FESQLValue::Text(JobId));
	Step.Parameters.Add(TEXT("payload"), FESQLValue::Text(Payload));
	Step.Parameters.Add(TEXT("duration"), FESQLValue::Real(Duration));
	Step.ExpectedChanges = 1;
	FESQLJob Job;
	Job.JobId = JobId;
	Job.Payload = Payload;
	Job.Duration = Duration;
	return Active->Write(MoveTemp(Command), MakeWeakCallback<FESQLResult>([this, Job](FESQLResult R)
	{
		Reload();
		Notify(R.IsSuccess() ? EESQLJobEvent::Queued : EESQLJobEvent::Rejected, Job, R.ToEFResult());
	})) != 0;
}

bool UESQLJobQueue::CancelSQLJob(const FString& JobId)
{
	const auto Active = Session.Pin();
	TArray<FESQLKey> Keys;
	if (!Active || bBusy || !ESQL::Jobs::Keys(*Active, Settings.Queue, Keys)) return false;
	for (const auto& Key : Keys)
	{
		const auto& Row = *Active->FindRow(ESQL::Jobs::Table, Key);
		if (!Row[2].TextValue.Equals(JobId)) continue;
		const int64 Sequence = Key.Parts[0].IntegerValue;
		FinishJob(Sequence == Head ? Current : ESQL::Jobs::Decode(Row), Sequence, true);
		return true;
	}
	return false;
}

void UESQLJobQueue::FinishJob(FESQLJob Job, int64 Sequence, bool bCancel)
{
	const auto Active = Session.Pin();
	if (!Active) return;
	FESQLCommand Work;
	const FString& Action = bCancel ? Settings.CancelCommand : Settings.CompleteCommand;
	if (!Action.IsEmpty())
	{
		FESQLNamedCommand Call;
		Call.Command = Action;
		Call.Inputs.Add(TEXT("job_id"), FESQLValue::Text(Job.JobId));
		Call.Inputs.Add(TEXT("payload"), FESQLValue::Text(Job.Payload));
		auto Bound = Active->BindBatch({MoveTemp(Call)}, Work);
		if (!Bound.IsSuccess())
		{
			if (bCancel) Notify(EESQLJobEvent::Rejected, Job, Bound.ToEFResult());
			else FailAction(Bound.ToEFResult());
			return;
		}
	}
	// A stale completion must roll back all project effects too.
	ESQL::Jobs::RemoveJob(Work, Sequence, Settings.Queue, Job);
	bBusy = true;
	bSubmitting = true;
	Active->Write(MoveTemp(Work), MakeWeakCallback<FESQLResult>([this, Job, bCancel, Sequence](FESQLResult R)
	{
		bBusy = false;
		Reload();
		if (R.IsSuccess()) Notify(bCancel ? EESQLJobEvent::Cancelled : EESQLJobEvent::Completed, Job, R.ToEFResult());
		else if (bCancel) Notify(EESQLJobEvent::Rejected, Job, R.ToEFResult());
		// A full queue or a suspend refused the attempt before it started. The job stays due.
		else if (bSubmitting && R.Status == EESQLStatus::Busy) return;
		// Another command took this job first and the effects rolled back. Go on with the next one.
		else if (Head != Sequence) return;
		else if (R.Status == EESQLStatus::Refused || R.Status == EESQLStatus::Constraint || R.Status == EESQLStatus::Busy)
		{
			if (Settings.MaxRetries >= 0 && Current.Attempts >= Settings.MaxRetries)
				return ArchiveFailure(Current, Sequence, R);
			if (Current.Attempts < MAX_int64) ++Current.Attempts;
			Current.RetryRemainingSeconds = ESQL::Jobs::Delay(Settings, Current.Attempts);
			Stamp = FPlatformTime::Seconds();
			SaveProgress(true);
			if (!IsFinished()) Notify(EESQLJobEvent::Retrying, Current, R.ToEFResult());
		}
		else FailAction(R.ToEFResult());
	}));
	bSubmitting = false;
}

void UESQLJobQueue::ArchiveFailure(FESQLJob Job, int64 Sequence, const FESQLResult& Failure)
{
	const auto Active = Session.Pin();
	if (!Active) return;
	const FEFResult Reason = Failure.ToEFResult();
	Job.FailureId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Job.FailureKind = Reason.Code;
	Job.FailureReason = Failure.Message.Left(2048);
	Job.SQLiteCode = Failure.SQLiteCode;
	Job.FailedAtUtc = FDateTime::UtcNow();
	Job.RetryRemainingSeconds = 0;
	if (Job.Attempts < MAX_int64) ++Job.Attempts;
	FESQLCommand Work;
	auto& Store = Work.Statements.AddDefaulted_GetRef();
	Store.Sql = TEXT("INSERT INTO main.sql_failed_jobs(failure_id,queue_id,job_id,payload,duration,elapsed,attempts,")
		TEXT("failure_kind,reason,sqlite_code,failed_ticks) SELECT :failure,queue_id,job_id,payload,duration,min(duration,:done),:tries,")
		TEXT(":kind,:reason,:code,:ticks FROM main.sql_jobs WHERE seq=:seq AND queue_id=:queue AND attempts<=:prior");
	ESQL::Jobs::Identify(Store, Sequence, Settings.Queue);
	Store.Parameters.Add(TEXT("failure"), FESQLValue::Text(Job.FailureId));
	Store.Parameters.Add(TEXT("done"), FESQLValue::Real(Job.Elapsed));
	Store.Parameters.Add(TEXT("tries"), FESQLValue::Integer(Job.Attempts));
	Store.Parameters.Add(TEXT("kind"), FESQLValue::Text(Job.FailureKind));
	Store.Parameters.Add(TEXT("reason"), FESQLValue::Text(Job.FailureReason));
	Store.Parameters.Add(TEXT("code"), FESQLValue::Integer(Job.SQLiteCode));
	Store.Parameters.Add(TEXT("ticks"), FESQLValue::Integer(Job.FailedAtUtc.GetTicks()));
	Store.Parameters.Add(TEXT("prior"), FESQLValue::Integer(Current.Attempts));
	Store.ExpectedChanges = 1;
	// Archiving and removal must both succeed. A storage failure leaves the head in place.
	ESQL::Jobs::RemoveJob(Work, Sequence, Settings.Queue, Job);
	bBusy = true;
	Active->Write(MoveTemp(Work), MakeWeakCallback<FESQLResult>([this, Job, Reason, Sequence](FESQLResult R)
	{
		bBusy = false;
		Reload();
		if (R.IsSuccess()) Notify(EESQLJobEvent::Failed, Job, Reason);
		// Nothing was archived. A job that is still due repeats its last attempt.
		else if (R.Status != EESQLStatus::Busy && Head == Sequence) FailAction(R.ToEFResult());
	}));
}

TArray<FESQLJob> UESQLJobQueue::GetFailedSQLJobs() const
{
	TArray<FESQLJob> Jobs;
	const auto Active = Session.Pin();
	TArray<FESQLKey> Keys;
	if (bFailureStore && Active && Active->ListKeys(ESQL::Jobs::Failed, TEXT("queue_id"), FESQLValue::Text(Settings.Queue), Keys))
	{
		for (const auto& Key : Keys)
			Jobs.Add(ESQL::Jobs::Decode(*Active->FindRow(ESQL::Jobs::Failed, Key)));
		Jobs.Sort([](const FESQLJob& A, const FESQLJob& B)
		{
			return A.FailedAtUtc == B.FailedAtUtc ? A.FailureId < B.FailureId : A.FailedAtUtc < B.FailedAtUtc;
		});
	}
	return Jobs;
}

bool UESQLJobQueue::RetryFailedSQLJob(const FString& FailureId, bool bRestartClock)
{
	return ResolveFailure(FailureId, false, bRestartClock);
}

bool UESQLJobQueue::DiscardFailedSQLJob(const FString& FailureId)
{
	return ResolveFailure(FailureId, true, false);
}

bool UESQLJobQueue::ResolveFailure(const FString& FailureId, bool bDiscard, bool bRestartClock)
{
	const auto Active = Session.Pin();
	if (!Active || !bFailureStore || bBusy || FailureId.IsEmpty()) return false;
	const auto* Row = Active->FindRow(ESQL::Jobs::Failed, FESQLKey({FESQLValue::Text(FailureId)}));
	if (!Row || !(*Row)[1].TextValue.Equals(Settings.Queue, ESearchCase::CaseSensitive)) return false;
	const auto Job = ESQL::Jobs::Decode(*Row);
	FESQLCommand Work;
	const auto Bind = [&](FESQLStatement& Step)
	{
		Step.Parameters.Add(TEXT("failure"), FESQLValue::Text(FailureId));
		Step.Parameters.Add(TEXT("queue"), FESQLValue::Text(Settings.Queue));
		Step.ExpectedChanges = 1;
	};
	if (!bDiscard)
	{
		auto& Restore = Work.Statements.AddDefaulted_GetRef();
		Restore.Sql = TEXT("INSERT INTO main.sql_jobs(queue_id,job_id,payload,duration,elapsed) ")
			TEXT("SELECT queue_id,job_id,payload,duration,CASE WHEN :restart=1 THEN 0.0 ELSE elapsed END ")
			TEXT("FROM main.sql_failed_jobs WHERE failure_id=:failure AND queue_id=:queue");
		Bind(Restore);
		Restore.Parameters.Add(TEXT("restart"), FESQLValue::Integer(bRestartClock ? 1 : 0));
	}
	auto& Remove = Work.Statements.AddDefaulted_GetRef();
	Remove.Sql = TEXT("DELETE FROM main.sql_failed_jobs WHERE failure_id=:failure AND queue_id=:queue AND job_id=:id AND payload=:payload");
	Bind(Remove);
	Remove.Parameters.Add(TEXT("id"), FESQLValue::Text(Job.JobId));
	Remove.Parameters.Add(TEXT("payload"), FESQLValue::Text(Job.Payload));
	bBusy = true;
	return Active->Write(MoveTemp(Work), MakeWeakCallback<FESQLResult>([this, Job, bDiscard](FESQLResult R)
	{
		bBusy = false;
		Reload();
		const auto Event = bDiscard ? EESQLJobEvent::Discarded : EESQLJobEvent::Recovered;
		Notify(R.IsSuccess() ? Event : EESQLJobEvent::Rejected, Job, R.ToEFResult());
	})) != 0;
}

void UESQLJobQueue::Collect(FESQLCommand& Command)
{
	if (!Head || (Persisted == Current.Elapsed && !Current.Attempts)) return;
	// One command collects the whole world for a save, and its statements are limited. All queues share one.
	static const FString Tail = TEXT(") AS p WHERE seq=p.column1");
	auto* Step = Command.Statements.FindByPredicate([](const FESQLStatement& S){ return S.Sql.EndsWith(Tail, ESearchCase::CaseSensitive); });
	const FString Index = FString::FromInt(Step ? Step->Parameters.Num() / 3 : 0);
	FString Row = FString::Printf(TEXT("(:seq%s,:done%s,:tries%s)"), *Index, *Index, *Index);
	if (Step) Step->Sql.InsertAt(Step->Sql.Len() - Tail.Len(), TEXT(",") + Row);
	else
	{
		Step = &Command.Statements.AddDefaulted_GetRef();
		Step->Sql = TEXT("UPDATE main.sql_jobs SET elapsed=min(duration,max(elapsed,p.column2)),attempts=max(attempts,p.column3) FROM (VALUES") + Row + Tail;
	}
	Step->Parameters.Add(TEXT("seq") + Index, FESQLValue::Integer(Head));
	Step->Parameters.Add(TEXT("done") + Index, FESQLValue::Real(Current.Elapsed));
	Step->Parameters.Add(TEXT("tries") + Index, FESQLValue::Integer(Current.Attempts));
}

void UESQLJobQueue::SaveProgress(bool bRetry)
{
	const auto Active = Session.Pin();
	if (!Active) return;
	FESQLCommand Work;
	Collect(Work);
	if (Work.Statements.IsEmpty()) return;
	bBusy = true;
	Active->Write(MoveTemp(Work), MakeWeakCallback<FESQLResult>([this, Job = Current, Sequence = Head, bRetry](FESQLResult R)
	{
		bBusy = false;
		if (R.Status == EESQLStatus::Busy) return; // Still in memory. The next checkpoint or save stores it.
		if (!R.IsSuccess()) { FailAction(R.ToEFResult()); return; }
		if (Head == Sequence) Persisted = Job.Elapsed;
		if (!bRetry) Notify(EESQLJobEvent::Progress, Job, R.ToEFResult());
	}));
}

void UESQLJobQueue::Pump()
{
	Reload();
	if (bBusy) return; // Time spent on a slow write still counts afterwards.
	const double Now = FPlatformTime::Seconds();
	const double Delta = Now - Stamp;
	Stamp = Now;
	if (!Settings.bManualClock) Advance(Delta);
}

void UESQLJobQueue::PauseSQLJobs(bool bPaused)
{
	bHalted = bPaused;
	Stamp = FPlatformTime::Seconds();
}

bool UESQLJobQueue::AdvanceSQLJobs(double Seconds)
{
	if (!Settings.bManualClock || !Session.IsValid() || bHalted || bBusy || !FMath::IsFinite(Seconds) || Seconds < 0) return false;
	Reload();
	Advance(Seconds);
	return true;
}

void UESQLJobQueue::Advance(double Seconds)
{
	if (!Head || bHalted || bBusy) return;
	Current.Elapsed = FMath::Min(Current.Duration, Current.Elapsed + Seconds);
	Current.RetryRemainingSeconds = FMath::Max(0., Current.RetryRemainingSeconds - Seconds);
	if (Current.Elapsed >= Current.Duration && Current.RetryRemainingSeconds <= 0) FinishJob(Current, Head, false);
	else if (Current.Elapsed - Persisted >= Settings.CheckpointSeconds) SaveProgress(false);
}

void UESQLJobQueue::Notify(EESQLJobEvent Event, FESQLJob Job, const FEFResult& Result)
{
	OnJob.Broadcast(Event, Job, Result);
	if (!IsFinished()) OnEvent.Broadcast(Event, Job, Result);
}

void UESQLJobQueue::CancelWork()
{
	if (const auto Active = Session.Pin())
	{
		Active->OnUpdated().Remove(Updated);
		if (ListWatch) Active->Unwatch(ListWatch);
		Active->OnCollect().Remove(Collecting);
		Active->OnClosed().Remove(Closed);
	}
	Session.Reset();
}

void UESQLJobQueue::BroadcastFailure(const FEFResult& Result)
{
	CancelWork();
	OnJob.Broadcast(EESQLJobEvent::Stopped, Current, Result);
	OnFailure.Broadcast(EESQLJobEvent::Stopped, Current, Result);
}
