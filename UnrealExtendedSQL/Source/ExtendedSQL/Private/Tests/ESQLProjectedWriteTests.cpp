// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLProjectedWriteTest, "UnrealExtendedSQL.Session.ProjectedWrite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLProjectedWriteTest::RunTest(const FString&)
{
	FESQLProfile Profile;
	Profile.Id = TEXT("projected_write");
	Profile.InitialSchema = TEXT("CREATE TABLE counter(id INTEGER PRIMARY KEY, amount INTEGER NOT NULL) STRICT;"
		"INSERT INTO counter VALUES(1,9);");
	Profile.Resident = {{TEXT("counter"), {}}};
	Profile.Limits.MaxRows = 1;
	Profile.Limits.MaxQueueDepth = 4;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open authority"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;

	FESQLStatement Read, Guard;
	Read.Sql = TEXT("SELECT amount FROM counter WHERE id=1");
	const FString Contract = TEXT(R"({"id":"counter_value","version":1,"mode":"read","parameters":[],"cardinality":"one",
		"columns":[{"id":"value","alias":"amount","type":"int64"}]})");
	if (!TestTrue(TEXT("Register guard read"), Session->LoadContract(Read.Sql, Contract).IsSuccess())) return false;
	FESQLPrecondition Rule;
	Rule.Query = TEXT("counter_value");
	Rule.Requirement = EESQLRequirement::ScalarEquals;
	Rule.Expected = FESQLValue::Integer(14);
	Rule.Refusal = TEXT("stale_counter");
	if (!TestTrue(TEXT("Bind guard on game thread"), Session->BindPrecondition(Rule, Guard).IsSuccess())) return false;

	const FESQLKey Key({FESQLValue::Integer(1)});
	const auto Visible = [&]()
	{
		const auto* Row = Session->FindRow(TEXT("counter"), Key);
		return Row && Row->Num() == 2 ? (*Row)[1].IntegerValue : int64(-1);
	};
	const auto Amount = [](const FESQLResult& Data)
	{
		return Data.IsSuccess() && Data.Rows.Num() == 1 && Data.Rows[0].Num() == 1
			? Data.Rows[0][0].IntegerValue : int64(-1);
	};
	const auto Change = [](int64 Value)
	{
		FESQLStatement Step;
		Step.Sql = TEXT("UPDATE counter SET amount=:value WHERE id=1");
		Step.Parameters.Add(TEXT("value"), FESQLValue::Integer(Value));
		Step.ExpectedChanges = 1;
		return Step;
	};
	int32 Publications = 0;
	TArray<FESQLResult> Answers;
	const auto Capture = [&](FESQLResult Reply)
	{
		TestTrue(TEXT("Game thread delivery"), IsInGameThread());
		Answers.Add(MoveTemp(Reply));
	};
	Session->WatchTable(TEXT("counter"), [&](int64 Revision, TConstArrayView<FESQLDelta> Changes)
	{
		++Publications;
		TestTrue(TEXT("Publish committed delta before callbacks"), IsInGameThread() && Answers.IsEmpty() &&
			Revision == 1 && Session->GetRevision() == 1 && Visible() == 14 && Changes.Num() == 1 &&
			Changes[0].Before.Num() == 2 && Changes[0].Before[1].IntegerValue == 9 &&
			Changes[0].After.Num() == 2 && Changes[0].After[1].IntegerValue == 14);
	});

	TAtomic<int32> Builders{0}, Unexpected{0};
	TAtomic<int64> Observed{-2}, DeclinedSteps{0};
	const int64 First = Session->WriteProjected(Read, [&](const FESQLResult& Data, FESQLCommand& Out)
	{
		++Builders;
		if (IsInGameThread() || Amount(Data) != 9) return false;
		Out.Statements.Add(Change(Amount(Data) + 5));
		return true;
	}, Capture);
	const int64 Next = Session->ReadProjected(Read, [&](const FESQLResult& Data)
	{
		Observed.Store(Amount(Data));
	}, Capture);

	// Wait for the next worker read without pumping delivery. Splitting the read and
	// generated write across two tickets would let this read see the old amount.
	const double Deadline = FPlatformTime::Seconds() + 10.0;
	while (Observed.Load() == -2 && FPlatformTime::Seconds() < Deadline)
		FPlatformProcess::SleepNoStats(0.001f);
	TestTrue(TEXT("Next worker read sees committed amount"), First > 0 && Next > 0 && First != Next &&
		Observed.Load() == 14 && Builders.Load() == 1 && Session->NumPending() == 2);
	TestTrue(TEXT("Delivery waits for Update"), Answers.IsEmpty() && Publications == 0 &&
		Session->GetRevision() == 0 && Visible() == 9);
	TestFalse(TEXT("A committed write cannot be cancelled"), Session->Cancel(First));
	const double DeliveryDeadline = FPlatformTime::Seconds() + 10.0;
	while (Session->NumPending() && FPlatformTime::Seconds() < DeliveryDeadline)
	{
		Session->Update();
		FPlatformProcess::SleepNoStats(0.001f);
	}
	TestTrue(TEXT("One write result followed by one compact read"), Answers.Num() == 2 && Publications == 1 &&
		Answers[0].IsSuccess() && Answers[0].Revision == 1 && Answers[0].Changes == 1 && Answers[0].Rows.IsEmpty() &&
		Answers[1].IsSuccess() && Answers[1].Revision == 1 && Answers[1].Changes == 0 && Answers[1].Rows.IsEmpty());

	Session->WriteProjected(Read, [&](const FESQLResult& Data, FESQLCommand& Out)
	{
		++Builders;
		if (Amount(Data) == 14) DeclinedSteps.Store(Data.Steps);
		Out.Statements.Add(Change(99));
		return false;
	}, Capture);
	const auto Reject = [&](const FESQLResult&, FESQLCommand&) { ++Unexpected; return false; };
	FESQLStatement Oversize;
	Oversize.Sql = TEXT("SELECT 1 UNION ALL SELECT 2");
	Session->WriteProjected(Oversize, Reject, Capture);
	Session->WriteProjected(Read, [&](const FESQLResult& Data, FESQLCommand& Out)
	{
		++Builders;
		// The guard sees the preceding update in the same savepoint and must undo it.
		Out.Statements.Add(Change(Amount(Data) + 1));
		Out.Statements.Add(Guard);
		return true;
	}, Capture);
	Session->Read(Read, Capture);
	TestEqual(TEXT("Four pending tickets"), Session->NumPending(), 4);
	TestTrue(TEXT("Drain remaining callbacks"), Session->Close().IsSuccess());
	if (!TestEqual(TEXT("Exactly one callback per ticket"), Answers.Num(), 6)) return false;
	TestTrue(TEXT("Declining discards DML and preserves compact read cost"), Answers[2].IsSuccess() &&
		Answers[2].Steps == DeclinedSteps.Load() && Answers[2].Steps > 0 && Answers[2].Rows.IsEmpty() &&
		Answers[2].Changes == 0 && Answers[2].Revision == 1);
	TestTrue(TEXT("Read failure skips builder"), Answers[3].Status == EESQLStatus::TooManyRows &&
		Answers[3].Rows.IsEmpty() && Answers[3].Revision == 1 && Unexpected.Load() == 0);
	TestTrue(TEXT("Guard refusal propagates"), Answers[4].Status == EESQLStatus::Refused &&
		Answers[4].Message == Rule.Refusal && Answers[4].Revision == 1);
	TestTrue(TEXT("Rollback leaves SQL and publication unchanged"), Amount(Answers[5]) == 14 &&
		Answers[5].Revision == 1 && Publications == 1 && Builders.Load() == 3);

	Session.Reset();
	Profile.Role = EESQLRole::Replica;
	if (!TestTrue(TEXT("Open replica"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	const int64 Denied = Session->WriteProjected(Read, Reject, Capture);
	TestTrue(TEXT("Replica refuses projected writes immediately"), Denied == 0 && Answers.Num() == 7 &&
		Answers.Last().Status == EESQLStatus::AccessDenied);
	Session->Close();
	TestTrue(TEXT("Denied request never ran or delivered twice"), Unexpected.Load() == 0 && Answers.Num() == 7);
	return true;
}
#endif
