// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWrites.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLCounter.h"
#include "ESQLJobs.h"
#include "ESQLSubsystem.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

namespace ESQL::FlowTest
{
	static bool Drain(FESQLSession& Session)
	{
		const double Deadline = FPlatformTime::Seconds() + 5;
		do
		{
			Session.Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		while (Session.NumPending() && FPlatformTime::Seconds() < Deadline);
		return !Session.NumPending();
	}

	static bool ReloadSnapshot(UESQLSubsystem& Owner, FESQLProfile Profile, TSharedPtr<FESQLSession>& Session)
	{
		Profile.InitialSchema.Reset();
		Profile.SnapshotPath = FPaths::Combine(FPlatformProcess::UserTempDir(),
			TEXT("ESQL-Flow-") + FGuid::NewGuid().ToString() + TEXT(".db"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*Profile.SnapshotPath); };
		auto Copied = MakeShared<bool>(false);
		Session->CopyTo(Profile.SnapshotPath, [Copied](FESQLResult R){ *Copied = R.IsSuccess(); });
		if (!Drain(*Session) || !*Copied || !Owner.CloseSession(Profile.Id).IsSuccess()) return false;
		Session.Reset();
		return Owner.OpenSession(Profile, Session).IsSuccess();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWritesTest, "UnrealExtendedSQL.Session.CheckedMutations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLWritesTest::RunTest(const FString&)
{
	using namespace ESQL::FlowTest;
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	auto* Frames = Game.GetSubsystem<UESQLFrameWriter>();
	FESQLProfile Profile;
	Profile.Id = TEXT("mutations");
	Profile.InitialSchema = TEXT("CREATE TABLE docs(id INTEGER PRIMARY KEY,n INTEGER NOT NULL,body TEXT) STRICT;")
		TEXT("INSERT INTO docs VALUES(1,0,'{}');");
	Profile.Resident = {{TEXT("docs"), {}, false}};
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open writer"), Frames && Owner && Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	const FString Increment = TEXT("UPDATE docs SET n=n+1 WHERE id=1 RETURNING n");
	const FString Spec = TEXT(R"({"id":"inc","version":1,"mode":"write","parameters":[],"expect_rows":[1],
		"cardinality":"one","columns":[{"id":"new_value","alias":"n","type":"int64"}]})");
	const FString Value = TEXT(R"({"id":"version","version":1,"mode":"read","parameters":[],"cardinality":"optional",
		"columns":[{"id":"value","alias":"n","type":"int64"}]})");
	auto Load = [&](const FString& Sql, const FString& Contract)
	{
		const auto Result = Session->LoadContract(Sql, Contract);
		return TestTrue(FString(TEXT("Install contract ")) + Result.Message, Result.IsSuccess());
	};
	if (!Load(Increment, Spec) || !Load(Increment, Spec.Replace(TEXT("inc"), TEXT("invalid")).Replace(TEXT("int64"), TEXT("text"))) ||
		!Load(TEXT("SELECT n FROM docs WHERE id=1"), Value) ||
		!Load(TEXT("SELECT n FROM docs WHERE id=2"), Value.Replace(TEXT("\"id\":\"version\""), TEXT("\"id\":\"absent\"")))) return false;
	const FESQLKey Key({FESQLValue::Integer(1)});
	const auto Read = [&](){ return *Session->FindRow(TEXT("docs"), Key); };
	Session->SetProfiling(true);
	FESQLResult Answer;
	const auto Capture = [&](FESQLResult Result){ Answer = MoveTemp(Result); };
	Session->WriteNamed(TEXT("inc"), {}, Capture);
	TestTrue(TEXT("Committed RETURNING with stable pin"), Drain(*Session) && Answer.IsSuccess() && Answer.Changes == 1 &&
		Answer.Rows.Num() == 1 && Answer.Rows[0][0] == FESQLValue::Integer(1) && Answer.PinIds == TArray<FString>{TEXT("new_value")});
	Session->WriteNamed(TEXT("invalid"), {}, Capture);
	TestTrue(TEXT("Invalid result rolls back before publication"), Drain(*Session) && !Answer.IsSuccess() &&
		Answer.Rows.IsEmpty() && Read()[1].IntegerValue == 1);
	FESQLNamedCommand Call;
	Call.Command = TEXT("inc");
	auto Checked = Call;
	auto& Rule = Checked.Preconditions.AddDefaulted_GetRef();
	Rule.Query = TEXT("version");
	Rule.Requirement = EESQLRequirement::ScalarEquals;
	Rule.Expected = FESQLValue::Integer(1);
	Rule.Refusal = TEXT("stale");
	Session->WriteBatch({Call, Checked}, Capture);
	TestTrue(TEXT("Read inside savepoint sees earlier DML and rolls back entire group"), Drain(*Session) &&
		Answer.Status == EESQLStatus::Refused && Answer.Message == TEXT("stale") && Read()[1].IntegerValue == 1);
	Rule.Expected = FESQLValue::Integer(2);
	auto& Missing = Checked.Preconditions.AddDefaulted_GetRef();
	Missing.Query = TEXT("absent");
	Missing.Requirement = EESQLRequirement::Missing;
	Checked.Preconditions.AddDefaulted_GetRef().Query = TEXT("version");
	Session->WriteBatch({Call, Checked}, Capture);
	TestTrue(TEXT("All predicates accepted"), Drain(*Session) && Answer.IsSuccess() && Answer.Changes == 2 &&
		Answer.Rows.Num() == 1 && Answer.Rows[0][0].IntegerValue == 3);
	Session->PatchJSON(TEXT("docs"), Key, TEXT("body"), TEXT(R"({"one":{"x":1},"remove":true})"), Capture);
	Session->PatchJSON(TEXT("docs"), Key, TEXT("body"), TEXT(R"({"one":{"y":2},"remove":null})"), Capture);
	TestTrue(TEXT("Server merge preserves sibling writes"), Drain(*Session) && Answer.IsSuccess() &&
		Read()[2].TextValue == TEXT(R"({"one":{"x":1,"y":2}})"));
	Session->PatchJSON(TEXT("docs"), Key, TEXT("body"), TEXT("[]"), Capture);
	TestTrue(TEXT("Invalid patch refused"), Drain(*Session) && !Answer.IsSuccess());
	TestFalse(TEXT("No identifier injection"), Session->PatchJSON(TEXT("docs"), Key, TEXT("n=0 --"), TEXT("{}"), Capture) != 0);
	TArray<int64> Revisions;
	auto Participant = [&](FESQLResult Result)
	{
		if (Result.IsSuccess() && Result.Changes == 2 && Result.Rows.IsEmpty()) Revisions.Add(Result.Revision);
	};
	Frames->Enqueue(Session.ToSharedRef(), TEXT("group"), {Call}, Participant);
	Frames->Enqueue(Session.ToSharedRef(), TEXT("group"), {Call}, Participant);
	TestEqual(TEXT("No early dispatch"), Session->NumPending(), 0);
	FWorldDelegates::OnWorldPostActorTick.Broadcast(Game.GetWorld(), LEVELTICK_All, .01f);
	TestTrue(TEXT("Shared transaction after ticks"), Drain(*Session) && Revisions.Num() == 2 &&
		Revisions[0] == Revisions[1] && Read()[1].IntegerValue == 5);
	FESQLTraceSample Trace;
	TestTrue(TEXT("Trace counters track delivered calls"), UESQLFrameWriter::GetSQLTraceSample(Game.Get(), Profile.Id, Trace) &&
		Trace.Pending == 0 && Trace.Completed == 8 && Trace.Refused >= 1 && Trace.LastWorkerUs >= 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCountersTest, "UnrealExtendedSQL.Session.RoutedMilestones",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLCountersTest::RunTest(const FString&)
{
	using namespace ESQL::FlowTest;
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("routes");
	Profile.InitialSchema = UESQLConsumeEvents::SQLLedgerSchema() + UESQLConsumeEvents::SQLRoutesSchema() +
		UESQLCountEvents::SQLCounterSchema() +
		TEXT("INSERT INTO sql_event_routes VALUES('a','stats','good'),('b','stats','other'),('c','ui','good');")
		TEXT("CREATE TABLE events(id INTEGER PRIMARY KEY AUTOINCREMENT,type TEXT,subject TEXT,n INTEGER) STRICT;")
		TEXT("INSERT INTO events(type,subject,n) VALUES ('b','x',11),('a','y',12),('a','x',5),('c','x',13);");
	Profile.Resident = {{TEXT("sql_event_routes"), {}, false}, {TEXT("sql_event_counters"), {}, false}};
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open counters"), Owner && Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	FESQLCounterOptions Options;
	Options.Events.Table = TEXT("events");
	Options.Events.Reader = TEXT("counts");
	Options.Events.RoutesTable = TEXT("sql_event_routes");
	Options.Events.Channel = TEXT("stats");
	Options.Events.Category = TEXT("good");
	Options.Events.PageSize = 2;
	Options.AmountColumn = TEXT("n");
	Options.SubjectColumn = TEXT("subject");
	Options.Subject = FESQLValue::Text(TEXT("x"));
	Options.Milestones = {5, 2, 5, 8};
	TArray<int64> Reached;
	auto Start = [&]()
	{
		auto* Counter = UESQLCountEvents::CountEvents(Game.Get(), Profile.Id, Options);
		Counter->OnTotal.AddLambda([&](int64, int64 Threshold){ if (Threshold > 0) Reached.Add(Threshold); });
		Counter->Activate();
		return Counter;
	};
	auto* Reader = Start();
	TestTrue(TEXT("Retained history by route and subject"), Drain(*Session) && Reader->GetSQLCounterTotal() == 5 &&
		Reached == TArray<int64>{2, 5});
	Reader->Cancel();
	if (!TestTrue(TEXT("Load counter snapshot"), ReloadSnapshot(*Owner, Profile, Session))) return false;
	Reader = Start();
	TestTrue(TEXT("Resume total and cursor together"), Drain(*Session) && Reader->GetSQLCounterTotal() == 5 && Reached.Num() == 2);
	FESQLCommand Append;
	Append.Statements.AddDefaulted_GetRef().Sql = TEXT("INSERT INTO events(type,subject,n) VALUES('a','x',3)");
	Session->Write(MoveTemp(Append), [](FESQLResult){});
	TestTrue(TEXT("Live crossing"), Drain(*Session) && Reader->GetSQLCounterTotal() == 8 && Reached == TArray<int64>{2, 5, 8});
	Reader->Cancel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLJobsTest, "UnrealExtendedSQL.Session.TimedJobs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLJobsTest::RunTest(const FString&)
{
	using namespace ESQL::FlowTest;
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("jobs");
	Profile.InitialSchema = UESQLJobQueue::SQLJobSchema() +
		TEXT("CREATE TABLE results(id TEXT NOT NULL PRIMARY KEY,value TEXT) STRICT;")
		TEXT("INSERT INTO results VALUES('first','busy');");
	Profile.Resident = {{TEXT("sql_jobs"), {TEXT("queue_id")}, false}, {TEXT("results"), {}, false}};
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open queue"), Owner && Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	auto Install = [&]()
	{
		return Session->LoadContract(TEXT("INSERT INTO results(id,value) VALUES(:job_id,:payload) ON CONFLICT DO NOTHING"),
		TEXT(R"({"id":"deliver","mode":"write","version":1,"expect_rows":[1],"parameters":[
			{"id":"arg_1","name":"job_id","type":"text"},{"id":"arg_2","name":"payload","type":"text"}]})"));
	};
	if (!TestTrue(TEXT("Install completion command"), Install().IsSuccess())) return false;
	FESQLQueueOptions Options;
	Options.Queue = TEXT("work");
	Options.bManualClock = true;
	Options.CompleteCommand = TEXT("deliver");
	auto Start = [&]()
	{
		auto* Queue = UESQLJobQueue::RunQueue(Game.Get(), Profile.Id, Options);
		Queue->Activate();
		return Queue;
	};
	auto* Queue = Start();
	if (!TestTrue(TEXT("FIFO submission"), Queue->EnqueueSQLJob(TEXT("first"), TEXT("x"), 5) &&
		Queue->EnqueueSQLJob(TEXT("second"), TEXT("y"), 1) && Drain(*Session) && Queue->GetSQLJobs().Num() == 2)) return false;
	Queue->AdvanceSQLJobs(2);
	TestTrue(TEXT("Flush progress before suspend"), Session->Suspend().IsSuccess());
	Queue->AdvanceSQLJobs(1);
	if (!TestTrue(TEXT("Load job snapshot with collected progress"), ReloadSnapshot(*Owner, Profile, Session) &&
		Queue->IsFinished() && Install().IsSuccess())) return false;
	Queue = Start();
	const auto Loaded = Queue->GetSQLJobs();
	TestTrue(TEXT("Restored unfinished head"), Loaded.Num() == 2 && Loaded[0].Elapsed == 3 && Loaded[1].Elapsed == 0);
	Queue->AdvanceSQLJobs(2);
	if (!TestTrue(TEXT("Failed completion retains job"), Drain(*Session) && Queue->GetSQLJobs().Num() == 2 &&
		Queue->GetSQLJobs()[0].Attempts == 1)) return false;
	TestTrue(TEXT("Cancel follower"), Queue->CancelSQLJob(TEXT("second")) && Drain(*Session) && Queue->GetSQLJobs().Num() == 1);
	FESQLCommand Clear;
	Clear.Statements.AddDefaulted_GetRef().Sql = TEXT("DELETE FROM results");
	Session->Write(MoveTemp(Clear), [](FESQLResult){});
	Drain(*Session);
	Queue->AdvanceSQLJobs(1);
	TestTrue(TEXT("Retry delay"), Drain(*Session) && Queue->GetSQLJobs().Num() == 1);
	Queue->AdvanceSQLJobs(1);
	TestTrue(TEXT("Commit effect and dequeue"), Drain(*Session) && Queue->GetSQLJobs().IsEmpty());
	const auto* Row = Session->FindRow(TEXT("results"), FESQLKey({FESQLValue::Text(TEXT("first"))}));
	TestTrue(TEXT("Bound job payload"), Row && (*Row)[1].TextValue == TEXT("x"));
	Queue->Cancel();
	return true;
}
#endif
