// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"

#if WITH_DEV_AUTOMATION_TESTS && (ESQL_WITH_WIN32_VFS || ESQL_WITH_MEMORY_VFS)

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLSessionTest, "UnrealExtendedSQL.Session.ProfileAndLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLSessionTest::RunTest(const FString& Parameters)
{
	{
		FESQLProfile Broken;
		Broken.Id=TEXT("schema_diagnostic");
		Broken.InitialSchema=TEXT("CREATE TABLE t(x UNIQUE);\nCREATE TRIGGER copy_value AFTER INSERT ON t BEGIN\n"
			" SELECT 'one;two'; SELECT 1; END;\nINSERT INTO t VALUES('private_value');\nINSERT INTO t VALUES('private_value');");
		TSharedPtr<FESQLSession> Candidate;
		const auto Conflict=FESQLSession::Open(Broken,Candidate);
		TestTrue(TEXT("Runtime schema failure locates the outer statement"),Conflict.Status==EESQLStatus::SchemaMismatch
			&& Conflict.Message.Contains(TEXT("statement 4 (starting line 5)")));
		TestFalse(TEXT("No seed values in diagnostics"),Conflict.Message.Contains(TEXT("private_value")));
		Broken.InitialSchema=TEXT("CREATE TABLE retry(x);\n  BROKEN private_name;");
		const auto Parse=FESQLSession::Open(Broken,Candidate);
		TestTrue(TEXT("Syntax failure locates the next statement"),Parse.Status==EESQLStatus::SchemaMismatch
			&& Parse.Message.Contains(TEXT("statement 2 (starting line 2)")) && !Parse.Message.Contains(TEXT("private_name")));
		Broken.InitialSchema=TEXT("CREATE TABLE parent(id INTEGER PRIMARY KEY);\n"
			"CREATE TABLE child(id INTEGER REFERENCES parent(id) DEFERRABLE INITIALLY DEFERRED);\n"
			"INSERT INTO child VALUES(7);\nCREATE TABLE unrelated(private_name);\n");
		const auto Deferred=FESQLSession::Open(Broken,Candidate);
		TestTrue(TEXT("A deferred failure belongs to COMMIT, not the last successful statement"),
			Deferred.Status==EESQLStatus::SchemaMismatch && Deferred.Message.Contains(TEXT("COMMIT"))
			&& !Deferred.Message.Contains(TEXT("statement")) && !Deferred.Message.Contains(TEXT("private_name")));
		Broken.InitialSchema=TEXT("CREATE TABLE retry(x); -- trailing comment");
		TestTrue(TEXT("A fresh session can retry"),FESQLSession::Open(Broken,Candidate).IsSuccess());
		if (Candidate) Candidate->Close();
	}
	FESQLProfile Profile;
	const FString Input = TEXT(R"({"format":1,"id":"example","databases":{"world":{"storage":"memory"}},"budgets":{"queue_depth":2,"max_rows":3}})");
	const auto Parse = [&Profile](const FString& Text) { return FESQLProfile::FromJson(Text, TEXT("world"), Profile); };
	TestTrue(TEXT("Read format-1 connection"), Parse(Input).IsSuccess());
	TestTrue(TEXT("Connection quotas"), Profile.Limits.MaxQueueDepth == 2 && Profile.Limits.MaxRows == 3);
	TestFalse(TEXT("Future format"), Parse(Input.Replace(TEXT("format\":1"), TEXT("format\":2"))).IsSuccess());
	TestFalse(TEXT("Missing budget value"), Parse(Input.Replace(TEXT("depth\":2"), TEXT("depth\":0"))).IsSuccess());
	TestFalse(TEXT("Fractional quota"), Parse(Input.Replace(TEXT("depth\":2"), TEXT("depth\":0.5"))).IsSuccess());
	TestFalse(TEXT("Invalid ID"), Parse(Input.Replace(TEXT("example"), TEXT("bad.id"))).IsSuccess());
	TestFalse(TEXT("Wrong role"), Parse(Input.Replace(TEXT("memory"), TEXT("image"))).IsSuccess());
	TestTrue(TEXT("Rejected profiles leave prior state intact"), Profile.Id == TEXT("example") && Profile.Format == 1);
	TSharedPtr<FESQLSession> Session;
	Profile.InitialSchema = TEXT("CREATE TABLE t(id INTEGER PRIMARY KEY) STRICT");
	if (!TestTrue(TEXT("Open in memory"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;

	FESQLStatement Query;
	Query.Sql = TEXT("SELECT 7 AS id");
	int32 AnswerCount = 0;
	bool bFollowUp = false;
	Session->Read(Query, [&](FESQLResult Result)
	{
		TestTrue(TEXT("Read delivered to caller on game thread"), Result.IsSuccess() && IsInGameThread());
		++AnswerCount;
		Session->Read(Query, [&](FESQLResult Extra)
		{
			bFollowUp = Extra.IsSuccess();
			++AnswerCount;
		});
		Session->Update();
		TestFalse(TEXT("No reentrant delivery"), bFollowUp);
	});
	const int64 CancelId = Session->Read(Query, [&](FESQLResult Result)
	{
		TestTrue(TEXT("Cancelled before delivery"), Result.Status == EESQLStatus::Cancelled);
		++AnswerCount;
	});
	int32 BusyCount = 0;
	Session->Read(Query, [&](FESQLResult Result) { if (Result.Status == EESQLStatus::Busy) ++BusyCount; });
	TestEqual(TEXT("Bounded submission"), BusyCount, 1);
	TestTrue(TEXT("Pending read can be cancelled"), Session->Cancel(CancelId));
	TestFalse(TEXT("Second cancellation refused"), Session->Cancel(CancelId));
	const double Deadline = FPlatformTime::Seconds() + 3.0;
	while (!AnswerCount && FPlatformTime::Seconds() < Deadline)
	{
		Session->Update();
		FPlatformProcess::SleepNoStats(0);
	}
	TestFalse(TEXT("Work submitted in completion waits"), bFollowUp);
	Session->Close();
	TestTrue(TEXT("Follow-up drained at close"), bFollowUp);
	TestEqual(TEXT("Exactly one result per accepted call"), AnswerCount, 3);
	TestEqual(TEXT("No pending jobs"), Session->NumPending(), 0);
	Session->Read(Query, [&](FESQLResult Result)
	{
		TestTrue(TEXT("Closed rejects reads"), Result.Status == EESQLStatus::Closed);
		++AnswerCount;
	});
	Session->Close();
	TestEqual(TEXT("Repeated close never repeats callbacks"), AnswerCount, 4);
	Session.Reset();
	Profile.Role = EESQLRole::Replica;
	if (!TestTrue(TEXT("Replica session"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	bool bRefused = false;
	Session->Write({}, [&](FESQLResult Result) { bRefused = Result.Status == EESQLStatus::AccessDenied; });
	TestTrue(TEXT("Replica refuses gameplay writes"), bRefused);
	Session->Close();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLQueuePressureTest, "UnrealExtendedSQL.Session.QueuePressure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLQueuePressureTest::RunTest(const FString&)
{
	// No Update calls during either burst. Each large read should pause the worker
	// before the next write, so the observer can see every increment during drain.
	constexpr int32 Width = 8;
	constexpr int32 Depth = 1024;
	FESQLProfile Profile;
	Profile.Id = TEXT("queue_pressure");
	Profile.InitialSchema = TEXT("CREATE TABLE counter(id INTEGER PRIMARY KEY, amount INTEGER) STRICT;"
		"INSERT INTO counter VALUES(1,0)");
	Profile.Resident = { { TEXT("counter"), {} } };
	Profile.MaxResidentBytes = 16 * 1024;
	Profile.Limits.MaxQueueDepth = Depth;
	Profile.Limits.ReadTimeoutMs = 30000;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open burst fixture"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;

	int32 Published = 0, Delivered = 0, Refused = 0, Cancelled = 0;
	bool bOrdered = true, bResults = true, bAccepted = true, bCancellations = true;
	Session->WatchTable(TEXT("counter"), [&](int64 Revision, TConstArrayView<FESQLDelta> Changes)
	{
		++Published;
		bOrdered &= Revision == Published && Changes.Num() == 1 && Changes[0].After.Num() == 2
			&& Changes[0].After[1] == FESQLValue::Integer(Published);
	});
	FESQLCommand Increment;
	auto& Write = Increment.Statements.AddDefaulted_GetRef();
	Write.Sql = TEXT("UPDATE counter SET amount=amount+1 WHERE id=1");
	Write.ExpectedChanges = 1;
	FESQLStatement Small, Large;
	Small.Sql = TEXT("SELECT 1");
	// Mix bounded lookups with background writes and large reads across
	// backpressure. No request may overtake an earlier ticket.
	Small.MaxReadSteps = 1500;
	Large.Sql = TEXT("SELECT amount,zeroblob(16384) AS payload FROM counter WHERE id=1");
	int64 PreviousTicket = 0;
	for (int32 Burst = 0; Burst < 2; ++Burst)
	{
		TArray<int64> CancelTickets;
		for (int32 I = 0; I < Depth; ++I)
		{
			const int32 Position = Burst * Depth + I;
			const int32 Kind = I % Width;
			auto Reply = [&, Position, Kind](FESQLResult Answer)
			{
				const int32 Expected = 1 + Position / Width;
				bOrdered &= IsInGameThread() && Delivered == Position && Published == Expected;
				++Delivered;
				if (Kind == 0)
					bResults &= Answer.IsSuccess() && Answer.Changes == 1 && Answer.Revision == Expected;
				else if (Kind == Width - 1)
					bResults &= Answer.IsSuccess() && Answer.Revision == Expected && Answer.Rows.Num() == 1
						&& Answer.Rows[0].Num() == 2 && Answer.Rows[0][0] == FESQLValue::Integer(Expected)
						&& Answer.Rows[0][1].BlobValue.Num() == 16384;
				else if (Answer.Status == EESQLStatus::Cancelled) ++Cancelled;
				else bResults = false;
			};
			const int64 Ticket = Kind == 0 ? Session->Write(Increment, Reply)
				: Session->Read(Kind == Width - 1 ? Large : Small, Reply);
			bAccepted &= Ticket > 0;
			if (Kind != 0 && Kind != Width - 1) CancelTickets.Add(Ticket);
		}
		for (int32 I = 0; I < 128; ++I)
		{
			bAccepted &= Session->Read(Small, [&](FESQLResult Answer)
			{
				if (Answer.Status == EESQLStatus::Busy) ++Refused;
			}) == 0;
		}
		TestEqual(TEXT("Full queue keeps all accepted tickets"), Session->NumPending(), Depth);
		bCancellations &= !Session->Cancel(PreviousTicket) && !Session->Cancel(MIN_int64) && !Session->Cancel(MAX_int64);
		for (int32 I = CancelTickets.Num() - 1; I >= 0; --I)
			bCancellations &= Session->Cancel(CancelTickets[I]) && !Session->Cancel(CancelTickets[I]);
		PreviousTicket = CancelTickets.Last();
		if (Burst == 0) TestTrue(TEXT("Suspend drains a full queue"), Session->Suspend(60.0).IsSuccess());
		else TestTrue(TEXT("Close drains another full queue"), Session->Close().IsSuccess());
		TestEqual(TEXT("Drained all results"), Session->NumPending(), 0);
	}
	TestTrue(TEXT("Only excess submissions refused"), bAccepted && Refused == 256);
	TestTrue(TEXT("Cancel exactly once per valid ticket"), bCancellations && Cancelled == 1536);
	TestTrue(TEXT("Read pressure separates publications"), bOrdered && Published == 256);
	TestTrue(TEXT("Every callback and read matches its committed cut"), bResults && Delivered == 2048);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReadBudgetTest, "UnrealExtendedSQL.Session.ReadBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLReadBudgetTest::RunTest(const FString&)
{
	FESQLProfile Profile;
	Profile.Id = TEXT("read_budget");
	Profile.Limits.MaxReadSteps = 3000;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open bounded read fixture"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	FESQLStatement Query;
	Query.Sql = TEXT("SELECT 1");
	Query.MaxReadSteps = -1;
	bool bRejected = false;
	TestEqual(TEXT("Negative limit has no ticket"), Session->Read(Query, [&](FESQLResult Answer)
	{
		bRejected = Answer.Status == EESQLStatus::InvalidArgument;
	}), int64(0));
	TestTrue(TEXT("Reject an invalid budget immediately"), bRejected);
	int32 Delivered = 0;
	bool bOrdered = true;
	auto Check = [&](int32 Position, EESQLStatus Expected)
	{
		return [&, Position, Expected](FESQLResult Answer)
		{
			bOrdered &= IsInGameThread() && Answer.Status == Expected && Position == Delivered;
			++Delivered;
		};
	};
	Query.MaxReadSteps = 1;
	Session->Read(Query, Check(0, EESQLStatus::TimedOut));
	Query.MaxReadSteps = 0;
	Session->Read(Query, Check(1, EESQLStatus::Completed));
	Query.MaxReadSteps = 1500;
	Session->Read(Query, Check(2, EESQLStatus::Completed));
	Query.Sql = TEXT("WITH RECURSIVE t(x) AS (VALUES(1) UNION ALL SELECT x+1 FROM t WHERE x<1000) SELECT sum(x) FROM t");
	Query.MaxReadSteps = 100000;
	Session->Read(Query, Check(3, EESQLStatus::TimedOut));
	Session->Close();
	TestTrue(TEXT("Worker transitions preserve FIFO, per-read and profile limits"), bOrdered && Delivered == 4);
	return true;
}

#if ESQL_WITH_WIN32_VFS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLSnapshotTest, "UnrealExtendedSQL.Session.Snapshots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLSnapshotTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Snapshot-") + FGuid::NewGuid().ToString());
	if (FPaths::DirectoryExists(Root) || !IFileManager::Get().MakeDirectory(*Root)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	FESQLProfile World;
	World.Id = TEXT("writer");
	// Cross the 128-character inline conversion buffer for sidecar probes.
	World.Path = Root / (FString::ChrN(68, TEXT('w')) + TEXT(".db"));
	World.Storage = EESQLStorage::Durable;
	World.InitialSchema = TEXT("CREATE TABLE t(x INTEGER PRIMARY KEY); INSERT INTO t VALUES(17)");
	TSharedPtr<FESQLSession> Session, Inspector, Image;
	FESQLProfile ReadOnly;
	ReadOnly.Id = TEXT("browse");
	ReadOnly.OpenMode = EESQLOpenMode::ReadOnly;
	ReadOnly.Role = EESQLRole::Inspector;
	ReadOnly.Storage = EESQLStorage::Image;
	ReadOnly.Path = World.Path;
	TestTrue(TEXT("Missing database refused"), FESQLSession::Open(ReadOnly, Inspector).Status == EESQLStatus::NotFound);
	TestFalse(TEXT("No implicit file"), FPaths::FileExists(World.Path));
	FESQLProfile Invalid = World;
	Invalid.CatalogPath = Root / TEXT("absent.db");
	TestFalse(TEXT("Refuse missing catalog"), FESQLSession::Open(Invalid, Session).IsSuccess());
	TestFalse(TEXT("Failed attachment leaves no world"), FPaths::FileExists(World.Path));
	Invalid = World;
	Invalid.InitialSchema = TEXT("CREATE TABLE t(x); BROKEN");
	TestTrue(TEXT("Invalid schema"), FESQLSession::Open(Invalid, Session).Status == EESQLStatus::SchemaMismatch);
	TestFalse(TEXT("Failed schema permits retry"), FPaths::FileExists(World.Path));
	if (!TestTrue(TEXT("Create world"), FESQLSession::Open(World, Session).IsSuccess())) return false;
	FESQLProfile Attach;
	Attach.Id = TEXT("attach");
	Attach.CatalogPath = World.Path;
	TestTrue(TEXT("World cannot become a catalog"), FESQLSession::Open(Attach, Image).Status == EESQLStatus::InUse);
	TestTrue(TEXT("Busy owner refused"), FESQLSession::Open(ReadOnly, Inspector).Status == EESQLStatus::InUse);
	ReadOnly.Path = Root / TEXT("copy.db");
	Session->CopyTo(ReadOnly.Path, [&](FESQLResult Result)
	{
		TestTrue(TEXT("Verified independent backup"), Result.IsSuccess());
		if (!Result.IsSuccess()) AddError(Result.Message);
	});
	Session->Close();
	TArray<uint8> Original, Unchanged;
	if (!TestTrue(TEXT("Readable backup"), FFileHelper::LoadFileToArray(Original, *ReadOnly.Path) && Original.Num() >= 100)) return false;
	TestTrue(TEXT("Standalone DELETE header"), Original[18] == 1 && Original[19] == 1);
	if (!TestTrue(TEXT("Inspect private copy"), FESQLSession::Open(ReadOnly, Inspector).IsSuccess())) return false;
	ReadOnly.Role = EESQLRole::Catalog;
	if (!TestTrue(TEXT("Read image"), FESQLSession::Open(ReadOnly, Image).IsSuccess())) return false;
	FESQLProfile Writer = World;
	Writer.InitialSchema.Empty();
	Writer.OpenMode = EESQLOpenMode::OpenExisting;
	Writer.Path = ReadOnly.Path;
	TSharedPtr<FESQLSession> Conflict;
	TestTrue(TEXT("Live catalog cannot become a world"), FESQLSession::Open(Writer, Conflict).Status == EESQLStatus::InUse);
	for (const auto& Reader : { Inspector, Image })
	{
		FESQLStatement Read;
		Read.Sql = TEXT("SELECT x FROM t");
		bool bAnswered = false;
		Reader->Read(Read, [&](FESQLResult Result)
		{
			bAnswered = Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0][0].IntegerValue == 17;
		});
		Reader->Close();
		TestTrue(TEXT("Correct read-only value"), bAnswered);
	}
	TestTrue(TEXT("Original bytes unchanged"), FFileHelper::LoadFileToArray(Unchanged, *ReadOnly.Path) && Original == Unchanged);
	return true;
}
#endif // ESQL_WITH_WIN32_VFS
#endif
