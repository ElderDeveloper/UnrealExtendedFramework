// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLJobs.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLSubsystem.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJobFailureTest, "UnrealExtendedSQL.Session.JobFailureRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLJobFailureTest::RunTest(const FString&)
{
	const FString Snapshot = FPaths::Combine(FPlatformProcess::UserTempDir(),
		TEXT("ESQL-JobFailure-") + FGuid::NewGuid().ToString() + TEXT(".db"));
	ON_SCOPE_EXIT { IFileManager::Get().Delete(*Snapshot); };
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("job_failure");
	Profile.InitialSchema = UESQLJobQueue::SQLJobSchema() + UESQLJobQueue::SQLFailedJobSchema() +
		TEXT("CREATE TABLE delivered(id TEXT PRIMARY KEY,value TEXT NOT NULL) STRICT;")
		TEXT("INSERT INTO delivered VALUES('one','blocked');");
	Profile.Resident = {{TEXT("sql_jobs"), {TEXT("queue_id")}, false},
		{TEXT("sql_failed_jobs"), {TEXT("queue_id")}, false}, {TEXT("delivered"), {}, false}};
	TSharedPtr<FESQLSession> Session;
	const auto Open = [&]()
	{
		if (!Owner || !Owner->OpenSession(Profile, Session).IsSuccess()) return false;
		return Session->LoadContract(TEXT("INSERT INTO delivered(id,value) VALUES(:job_id,:payload) ON CONFLICT DO NOTHING"),
			TEXT(R"({"id":"deliver","mode":"write","version":1,"expect_rows":[1],"parameters":[
				{"id":"arg_1","name":"job_id","type":"text"},{"id":"arg_2","name":"payload","type":"text"}]})")).IsSuccess();
	};
	if (!TestTrue(TEXT("Open queue with failure store"), Open())) return false;
	const auto Drain = [&]()
	{
		const double Deadline = FPlatformTime::Seconds() + 5;
		do
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		while (Session->NumPending() && FPlatformTime::Seconds() < Deadline);
		return !Session->NumPending();
	};
	FESQLQueueOptions Options;
	Options.Queue = TEXT("work");
	Options.CompleteCommand = TEXT("deliver");
	Options.bManualClock = true;
	Options.MaxRetries = 3;
	Options.RetryMultiplier = 2;
	Options.MaxRetrySeconds = 5;
	int32 Parked = 0, Recovered = 0, Discarded = 0, Rejected = 0;
	auto Start = [&]()
	{
		auto* Node = UESQLJobQueue::RunQueue(Game.Get(), Profile.Id, Options);
		Node->OnJob.AddLambda([&](EESQLJobEvent Event, const FESQLJob&, const FEFResult&)
		{
			if (Event == EESQLJobEvent::Failed) ++Parked;
			if (Event == EESQLJobEvent::Recovered) ++Recovered;
			if (Event == EESQLJobEvent::Discarded) ++Discarded;
			if (Event == EESQLJobEvent::Rejected) ++Rejected;
		});
		Node->Activate();
		return Node;
	};
	auto* Queue = Start();
	for (const auto Name : {TEXT("SQLFailedJobSchema"), TEXT("GetFailedSQLJobs"), TEXT("RetryFailedSQLJob"), TEXT("DiscardFailedSQLJob")})
	{
		const auto* Function = Queue->FindFunction(FName(Name));
		TestTrue(TEXT("Blueprint callable"), Function && Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}
	if (!TestTrue(TEXT("Enqueue jobs"), Queue->EnqueueSQLJob(TEXT("one"), TEXT("saved"), 4) &&
		Queue->EnqueueSQLJob(TEXT("two"), TEXT("next"), 1) && Drain())) return false;
	const auto Advance = [&](double Seconds)
	{
		return Queue->AdvanceSQLJobs(Seconds) && Drain() && !Queue->IsFinished();
	};
	const auto Waiting = [&](int64 Attempts, double Remaining)
	{
		const auto Jobs = Queue->GetSQLJobs();
		return Jobs.Num() == 2 && Jobs[0].Attempts == Attempts && Jobs[0].RetryRemainingSeconds == Remaining;
	};
	TestTrue(TEXT("Exponential retry with cap"), Advance(4) && Waiting(1, 2) && Advance(2) && Waiting(2, 4) &&
		Advance(1) && Waiting(2, 3) && Advance(3) && Waiting(3, 5));
	if (!TestTrue(TEXT("Exhausted head unblocks next job"), Advance(5) && Parked == 1 && Queue->GetSQLJobs().Num() == 1)) return false;
	bool bSaved = false;
	Session->CopyTo(Snapshot, [&bSaved](FESQLResult R){ bSaved = R.IsSuccess(); });
	if (!TestTrue(TEXT("Snapshot the failed item"), Drain() && bSaved && Owner->CloseSession(Profile.Id).IsSuccess())) return false;
	Profile.InitialSchema.Reset();
	Profile.SnapshotPath = Snapshot;
	Session.Reset();
	if (!TestTrue(TEXT("Reopen saved queue"), Open())) return false;
	Queue = Start();
	const auto Failures = Queue->GetFailedSQLJobs();
	if (!TestTrue(TEXT("Inspect persistent failure"), Failures.Num() == 1 && Failures[0].Attempts == 4 &&
		Failures[0].Elapsed == 4 && Failures[0].Payload == TEXT("saved") && Failures[0].FailureKind == TEXT("Refused") &&
		!Failures[0].FailureId.IsEmpty() && Failures[0].FailedAtUtc.GetTicks() > 0)) return false;
	const FString Id = Failures[0].FailureId;
	Options.Queue = TEXT("other");
	auto* Other = Start();
	TestTrue(TEXT("Failure IDs scoped to queue"), Other->GetFailedSQLJobs().IsEmpty() &&
		!Other->RetryFailedSQLJob(Id) && !Other->DiscardFailedSQLJob(Id));
	Other->Cancel();
	Options.Queue = TEXT("work");
	TestTrue(TEXT("Cannot bypass failed record"), Queue->EnqueueSQLJob(TEXT("one"), TEXT("changed"), 0) &&
		Drain() && Rejected == 1 && Queue->GetSQLJobs().Num() == 1);
	if (!TestTrue(TEXT("Retry exactly once"), Queue->RetryFailedSQLJob(Id) && !Queue->DiscardFailedSQLJob(Id) &&
		Drain() && Recovered == 1 && !Queue->RetryFailedSQLJob(Id) && Queue->GetFailedSQLJobs().IsEmpty())) return false;
	const auto Restored = Queue->GetSQLJobs();
	TestTrue(TEXT("Requeue at tail with a new budget"), Restored.Num() == 2 && Restored[0].JobId == TEXT("two") &&
		Restored[1].Attempts == 0 && Restored[1].Elapsed == 4 && Restored[1].Payload == TEXT("saved"));
	FESQLCommand Repair;
	Repair.Statements.AddDefaulted_GetRef().Sql = TEXT("DELETE FROM delivered WHERE id='one'");
	Session->Write(MoveTemp(Repair), [](FESQLResult){});
	if (!TestTrue(TEXT("Repaired job completes"), Drain() && Advance(1) && Advance(0) && Queue->GetSQLJobs().IsEmpty())) return false;
	const auto* Row = Session->FindRow(TEXT("delivered"), FESQLKey({FESQLValue::Text(TEXT("one"))}));
	TestTrue(TEXT("Original payload delivered"), Row && (*Row)[1].TextValue == TEXT("saved"));
	Queue->Cancel();
	Options.MaxRetries = 0;
	Queue = Start();
	if (!TestTrue(TEXT("No retries"), Queue->EnqueueSQLJob(TEXT("one"), TEXT("again"), 1) &&
		Drain() && Advance(1) && Parked == 2 && Queue->GetFailedSQLJobs().Num() == 1)) return false;
	const FString Again = Queue->GetFailedSQLJobs()[0].FailureId;
	if (!TestTrue(TEXT("Restart duration"), Again != Id && !Queue->RetryFailedSQLJob(Id) && Queue->RetryFailedSQLJob(Again, true) &&
		Drain() && Advance(.5) && Queue->GetSQLJobs().Num() == 1 && Advance(.5) && Queue->GetFailedSQLJobs().Num() == 1)) return false;
	TestTrue(TEXT("Manual discard"), Queue->DiscardFailedSQLJob(Queue->GetFailedSQLJobs()[0].FailureId) &&
		Drain() && Discarded == 1 && Queue->GetFailedSQLJobs().IsEmpty());
	Queue->Cancel();
	return true;
}
#endif
