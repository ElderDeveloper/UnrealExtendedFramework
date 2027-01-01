// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWatch.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLReactive.h"
#include "ESQLSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWatchTest, "UnrealExtendedSQL.Session.Subscriptions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLWatchTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	if (!TestNotNull(TEXT("Game instance SQL owner"), Owner)) return false;
	FESQLProfile Profile;
	Profile.Id = TEXT("watch_test");
	Profile.InitialSchema = TEXT("CREATE TABLE stock(id INTEGER PRIMARY KEY,lane INTEGER NOT NULL) STRICT;")
		TEXT("CREATE TABLE price(id INTEGER PRIMARY KEY,cost INTEGER NOT NULL) STRICT;")
		TEXT("INSERT INTO stock VALUES(1,7); INSERT INTO price VALUES(1,10);");
	Profile.Resident.Add({TEXT("stock"), {TEXT("lane")}, false});
	Profile.Tracked.Add(TEXT("price"));
	Profile.Limits.MaxQueueDepth = 2;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Memory session"), Owner->OpenSession(Profile, Session).IsSuccess())) return false;
	const FString Query = TEXT("lookup");
	const FString Contract = TEXT(R"({"version":1,"mode":"read","id":"lookup","cardinality":"one",
		"parameters":[{"id":"p","name":"id","type":"int64"}],
		"columns":[{"id":"amount","alias":"cost","type":"int64"}]})");
	if (!TestTrue(TEXT("Named read"), Session->LoadContract(
		TEXT("SELECT cost FROM price WHERE id=:id"), Contract).IsSuccess())) return false;
	if (!TestTrue(TEXT("Checked command"), Session->LoadContract(TEXT("UPDATE price SET cost=cost+1 WHERE id=:id"),
		TEXT(R"({"version":1,"mode":"write","id":"raise_cost","expect_rows":[1],
			"parameters":[{"id":"p","name":"id","type":"int64"}]})")).IsSuccess())) return false;
	const auto Inputs = UESQLRead::BindInteger(TEXT("id"), 1);
	const auto Write = [&](const TCHAR* Sql)
	{
		FESQLCommand Command;
		Command.Statements.AddDefaulted_GetRef().Sql = Sql;
		Session->Write(MoveTemp(Command), [this](FESQLResult Result)
		{
			TestTrue(TEXT("Write committed"), Result.IsSuccess());
		});
	};
	const auto Pump = [&]
	{
		const double End = FPlatformTime::Seconds() + 5;
		do
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0);
		} while (Session->NumPending() && FPlatformTime::Seconds() < End);
		TestEqual(TEXT("Session settled"), Session->NumPending(), 0);
	};

	int32 Failures = 0;
	const auto Failed = [&](FESQLResult Result) { if (!Result.IsSuccess()) ++Failures; };
	TestFalse(TEXT("Bad dependencies fail inline"), FESQLReactiveQuery::Subscribe(Session.ToSharedRef(), Query,
		Inputs, {TEXT("price"), TEXT("missing")}, Failed).IsValid());
	TestFalse(TEXT("Bad query fails inline"), FESQLReactiveQuery::Subscribe(Session.ToSharedRef(), TEXT("unknown"),
		Inputs, {}, Failed).IsValid());
	TestEqual(TEXT("One reply per refusal"), Failures, 2);

	// First read is refused while both queue slots are occupied. Its retry must
	// use the final price and fire once even if a dependency was supplied twice.
	Write(TEXT("UPDATE price SET cost=11"));
	Write(TEXT("UPDATE price SET cost=12"));
	TArray<int64> Costs;
	int32 Ends = 0;
	auto Live = FESQLReactiveQuery::Subscribe(Session.ToSharedRef(), Query, Inputs, {TEXT("price"), TEXT("price")},
		[&](FESQLResult Result)
	{
		if (!Result.IsSuccess())
		{
			TestTrue(TEXT("Session closed"), Result.Status == EESQLStatus::Closed);
			++Ends;
			return;
		}
		auto Rows = UESQLRead::TakeRecords(Result);
		FESQLValue Amount;
		if (TestTrue(TEXT("Pin ID retained"), Rows.Num() == 1 && UESQLRead::ReadField(Rows[0], TEXT("amount"), Amount)))
			Costs.Add(Amount.IntegerValue);
	});
	if (!TestTrue(TEXT("Full queue defers subscription"), Live.IsValid() && Costs.IsEmpty())) return false;
	Pump();
	TestTrue(TEXT("One initial read"), Costs == TArray<int64>{12});

	auto* All = UESQLWatch::WatchAll(Game.Get(), Profile.Id, true);
	auto* Row = UESQLWatch::WatchRow(Game.Get(), Profile.Id, TEXT("price"), FESQLKey({FESQLValue::Integer(1)}), true);
	auto* Table = UESQLWatch::WatchTable(Game.Get(), Profile.Id, TEXT("price"));
	auto* List = UESQLWatch::WatchList(Game.Get(), Profile.Id, TEXT("stock"), TEXT("lane"), FESQLValue::Integer(7), true);
	auto* Bad = UESQLWatch::WatchRow(Game.Get(), Profile.Id, TEXT("price"), {});
	for (auto* Node : {All, Row, Table, List, Bad}) Node->Activate();
	TestTrue(TEXT("BP subscriptions accepted"), All->IsActive() && Row->IsActive() && Table->IsActive() && List->IsActive());
	TestTrue(TEXT("BP invalid key refused"), Bad->IsFinished());
	Write(TEXT("UPDATE stock SET lane=8"));
	Pump();
	TestTrue(TEXT("Filtered publication"), All->IsFinished() && List->IsFinished() && Row->IsActive() && Costs.Num() == 1);
	Table->Cancel();
	TestTrue(TEXT("BP persistent watch cancelled"), Table->IsFinished());

	auto* Blueprint = UESQLWatchQuery::WatchNamed(Game.Get(), Profile.Id, Query, Inputs, {TEXT("price")});
	Blueprint->Activate();
	TestTrue(TEXT("BP named query accepted"), Blueprint->IsActive());
	auto* Raise = UESQLExecute::ExecuteNamed(Game.Get(), Profile.Id, TEXT("raise_cost"), Inputs);
	Raise->Activate();
	TestTrue(TEXT("BP command accepted"), Raise->IsActive());
	TestTrue(TEXT("Suspend drains a read and a dependent write"), Session->Suspend().IsSuccess());
	Pump();
	TestTrue(TEXT("Exactly one refresh after resume"), Costs == TArray<int64>({12, 13}) &&
		Row->IsFinished() && Blueprint->IsActive() && Raise->IsFinished());
	auto* Invalid = UESQLExecute::ExecuteNamed(Game.Get(), Profile.Id, Query, Inputs);
	Invalid->Activate();
	TestTrue(TEXT("BP commands cannot execute a read"), Invalid->IsFinished());

	TSharedPtr<FESQLReactiveQuery> Self;
	int32 Delivered = 0;
	Self = FESQLReactiveQuery::Subscribe(Session.ToSharedRef(), Query, Inputs, {}, [&](FESQLResult Result)
	{
		if (!TestTrue(TEXT("Current result only"), Result.IsSuccess() && Result.Revision == Session->GetRevision())) return;
		if (++Delivered == 2 && Self) Self->Cancel();
	});
	Pump();
	Write(TEXT("UPDATE stock SET lane=9"));
	Pump();
	Write(TEXT("UPDATE stock SET lane=10"));
	Pump();
	TestTrue(TEXT("All tracked tables invalidate and self-cancel is safe"), Delivered == 2 && Self && !Self->IsActive());
	auto Cancelled = FESQLReactiveQuery::Subscribe(Session.ToSharedRef(), Query, Inputs, {}, Failed);
	Cancelled.Reset();
	Pump();
	TestEqual(TEXT("Dropping a pending subscription is silent"), Failures, 2);
	Owner->CloseSession(Profile.Id);
	TestTrue(TEXT("Close releases subscriptions"), !Live->IsActive() && Ends == 1 && Blueprint->IsFinished());
	return !HasAnyErrors();
}
#endif
