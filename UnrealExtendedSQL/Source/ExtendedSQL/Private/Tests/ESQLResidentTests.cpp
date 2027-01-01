// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLRead.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLResident.h"
#include "Misc/AutomationTest.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLFrameCostTest, "UnrealExtendedSQL.Contracts.FrameCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLFrameCostTest::RunTest(const FString&)
{
	const FString Sql = TEXT("SELECT id AS item FROM stock WHERE lane=:lane ORDER BY id");
	const FString Contract = TEXT(R"({"version":1,"mode":"read","id":"items","cardinality":"many",
		"budget":{"class":"frame","max_rows":100,"max_steps":1500,"fixtures":[{"lane":{"type":"integer","value":"5"}}]},
		"parameters":[{"id":"in_01","name":"lane","type":"int64"}],
		"columns":[{"id":"field_01","alias":"item","type":"int64"}]})");
	const auto Inputs = UESQLRead::BindInteger(TEXT("lane"), 5);
	TArray<TArray<FESQLValue>> Expected;
	int64 Before = 0, After = 0;
	for (bool bIndexed : {false, true})
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("cost");
		Profile.Limits.MaxReadSteps = 500000;
		Profile.Limits.ReadTimeoutMs = 5000;
		Profile.InitialSchema = TEXT("CREATE TABLE stock(id INTEGER PRIMARY KEY,lane INTEGER NOT NULL) STRICT;")
			TEXT("WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<50000) ")
			TEXT("INSERT INTO stock SELECT i,i%500 FROM n;");
		if (bIndexed) Profile.InitialSchema += TEXT("CREATE INDEX stock_lane ON stock(lane);");
		TSharedPtr<FESQLSession> Session;
		if (!TestTrue(TEXT("Create 50,000 rows"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
		TestFalse(TEXT("Frame forbids JSON"), Session->LoadContract(
			TEXT("SELECT json_extract('[]','$') AS item WHERE :lane = 0"), Contract).IsSuccess());
		TestFalse(TEXT("Cannot raise the frame step cap"), Session->LoadContract(Sql,
			Contract.Replace(TEXT("1500"), TEXT("1501"))).IsSuccess());
		TestFalse(TEXT("A misspelled budget must not silently use the default"), Session->LoadContract(Sql,
			Contract.Replace(TEXT("max_steps"), TEXT("max_step"))).IsSuccess());
		TestFalse(TEXT("Frame queries require a fixture"), Session->LoadContract(Sql,
			Contract.Replace(TEXT(R"([{"lane":{"type":"integer","value":"5"}}])"), TEXT("[]"))).IsSuccess());
		if (!TestTrue(TEXT("Frame query registered"), Session->LoadContract(Sql, Contract).IsSuccess())) return false;
		auto Frame = Session->ReadFrame(TEXT("items"), Inputs);
		if (!bIndexed)
		{
			TestTrue(TEXT("Expensive frame read refused atomically"), Frame.Status == EESQLStatus::TimedOut &&
				Frame.Rows.IsEmpty() && Frame.Steps >= 1500);
			const FString Baseline = Contract.Replace(TEXT("items"), TEXT("baseline")).Replace(TEXT("frame"), TEXT("interaction"))
				.Replace(TEXT("1500"), TEXT("500000"));
			if (!TestTrue(TEXT("Measure full scan"), Session->LoadContract(Sql, Baseline).IsSuccess())) return false;
			Session->ReadNamed(TEXT("baseline"), Inputs, [&](FESQLResult Result)
			{
				TestTrue(TEXT("Whole scan measured"), Result.IsSuccess() && Result.Rows.Num() == 100);
				Before = Result.Steps;
				Expected = MoveTemp(Result.Rows);
			});
			TestTrue(TEXT("Never wait for a worker or skip a queued answer"),
				Session->ReadFrame(TEXT("items"), Inputs).Status == EESQLStatus::Busy);
		}
		else
		{
			After = Frame.Steps;
			TestTrue(TEXT("Index restores identical ordered results within budget"), Frame.IsSuccess() && Frame.Rows == Expected &&
				Frame.Rows.Num() == 100 && After > 0 && After <= 1500 && Before > 1500);
			if (!TestTrue(TEXT("Alias change"), Session->LoadContract(Sql.Replace(TEXT("AS item"), TEXT("AS stock_id")),
				Contract.Replace(TEXT("items"), TEXT("renamed")).Replace(TEXT("\"item\""), TEXT("\"stock_id\""))).IsSuccess())) return false;
			const auto Renamed = Session->ReadFrame(TEXT("renamed"), Inputs);
			TestTrue(TEXT("Stable binding survives alias rename"), Renamed.IsSuccess() && Renamed.Rows == Frame.Rows &&
				Renamed.PinIds.Num() == 1 && Renamed.PinIds == Frame.PinIds && Renamed.PinIds[0] == TEXT("field_01"));
		}
		Session->Close();
	}
	AddInfo(FString::Printf(TEXT("SQLiteCore fixture=50000 rows=100 scan=%lld indexed=%lld limit=1500"), Before, After));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLResidentTest, "UnrealExtendedSQL.Session.LiveReads",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLResidentTest::RunTest(const FString&)
{
	const FString Json = TEXT(R"({"format":1,"id":"live","databases":{"world":{"storage":"memory","tables":["slot"]}},
		"resident":[{"table":"world.slot","lists":["owner"]}],"budgets":{"resident_mb":1}})");
	FESQLProfile Profile;
	if (!TestTrue(TEXT("Read resident declarations"), FESQLProfile::FromJson(Json, TEXT("world"), Profile).IsSuccess() &&
		Profile.MaxResidentBytes == 1048576 && Profile.Resident.Num() == 1)) return false;
	Profile.InitialSchema = TEXT("CREATE TABLE slot(id TEXT PRIMARY KEY,owner TEXT NOT NULL,v INTEGER NOT NULL) STRICT;")
		TEXT("INSERT INTO slot VALUES ('A','left',1), ('a','left',2);");
	TSharedPtr<FESQLSession> World;
	if (!TestTrue(TEXT("Initial load"), FESQLSession::Open(Profile, World).IsSuccess())) return false;
	const FESQLKey A({FESQLValue::Text(TEXT("A"))});
	const FESQLKey Lower({FESQLValue::Text(TEXT("a"))});
	const FESQLKey Invalid({FESQLValue::Real(std::numeric_limits<double>::quiet_NaN())});
	const FESQLKey Integer({FESQLValue::Integer(MIN_int64)});
	TestTrue(TEXT("Invalid real input cannot match an integer key"), !(Invalid == Integer) && !(Integer == Invalid));
	const auto Left = FESQLValue::Text(TEXT("left")), Right = FESQLValue::Text(TEXT("right"));
	TArray<FESQLKey> Keys;
	TestTrue(TEXT("Case-sensitive keys and ordered list"), World->ListKeys(TEXT("slot"), TEXT("owner"), Left, Keys) &&
		Keys.Num() == 2 && Keys[0] == A && Keys[1] == Lower && !(A == Lower));
	const int64 Bytes = World->ResidentBytes();
	TestTrue(TEXT("Tracked memory"), Bytes > 0 && Bytes < Profile.MaxResidentBytes);
	int32 RowCalls = 0, ListCalls = 0, Callbacks = 0;
	bool bNext = false;
	int64 RowHandle = World->WatchRow(TEXT("slot"), A, [&](int64 Revision, TConstArrayView<FESQLDelta> Changes)
	{
		TestTrue(TEXT("Row visible before watcher"), World->GetRevision() == Revision && Revision == 1 &&
			Changes.Num() == 1 && Changes[0].Mask == 6 && Changes[0].Before[2].IntegerValue == 1 &&
			Changes[0].After[2].IntegerValue == 4 && World->FindRow(TEXT("slot"), A)->Last().IntegerValue == 4);
		TestTrue(TEXT("Both lists updated first"), World->ListKeys(TEXT("slot"), TEXT("owner"), Left, Keys) &&
			Keys.Num() == 1 && Keys[0] == Lower && World->ListKeys(TEXT("slot"), TEXT("owner"), Right, Keys) &&
			Keys.Num() == 1 && Keys[0] == A);
		TestTrue(TEXT("Self removal is safe"), World->Unwatch(RowHandle));
		++RowCalls;
		FESQLStatement Read;
		Read.Sql = TEXT("SELECT v FROM slot WHERE id='A'");
		World->Read(Read, [&](FESQLResult Result)
		{
			bNext = Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0][0].IntegerValue == 4;
		});
		World->Update();
		TestFalse(TEXT("No recursive delivery"), bNext);
	});
	World->WatchList(TEXT("slot"), TEXT("owner"), Left, [&](int64, TConstArrayView<FESQLDelta> Changes)
	{
		TestTrue(TEXT("List departure projected as removal"), Changes.Num() == 1 && Changes[0].After.IsEmpty() &&
			Changes[0].Before[1] == Left);
		++ListCalls;
	});
	FESQLCommand Move;
	Move.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE slot SET v=3 WHERE id='A'");
	Move.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE slot SET owner='right',v=4 WHERE id='A'");
	World->Write(Move, [&](FESQLResult Result)
	{
		TestTrue(TEXT("Watchers before callback"), Result.IsSuccess() && Result.Revision == 1 &&
			RowCalls == 1 && ListCalls == 1 && !bNext);
		++Callbacks;
	});
	TestTrue(TEXT("No early publication"), World->FindRow(TEXT("slot"), A)->Last().IntegerValue == 1);
	const double Deadline = FPlatformTime::Seconds() + 10;
	while (!Callbacks && FPlatformTime::Seconds() < Deadline)
	{
		World->Update();
		FPlatformProcess::SleepNoStats(0);
	}
	TestTrue(TEXT("Follow-up waits until the next update"), Callbacks == 1 && !bNext);
	World->Close();
	if (!TestTrue(TEXT("Drain once"), bNext && Callbacks == 1 && World->ResidentBytes() == 0)) return false;
	World.Reset();
	Profile.MaxResidentBytes = Bytes;
	if (!TestTrue(TEXT("Exact-size budget"), FESQLSession::Open(Profile, World).IsSuccess())) return false;
	FESQLCommand TooBig;
	TooBig.Statements.AddDefaulted_GetRef().Sql = TEXT("INSERT INTO slot VALUES('B','left',2)");
	bool bBounded = false;
	World->Write(TooBig, [&](FESQLResult R)
	{
		bBounded = R.Status == EESQLStatus::TooLarge && !World->FindRow(TEXT("slot"), FESQLKey({FESQLValue::Text(TEXT("B"))})) &&
			World->ResidentBytes() == Bytes;
	});
	World->Close();
	return TestTrue(TEXT("No eviction or partial state on overflow"), bBounded);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWatcherScaleTest, "UnrealExtendedSQL.Session.WatcherDispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWatcherScaleTest::RunTest(const FString&)
{
	const auto Int = [](int64 N) { return FESQLValue::Integer(N); };
	const auto Real = [](double N) { return FESQLValue::Real(N); };
	TSet<uint32> Buckets;
	for (int32 I = 0; I < 8192; ++I)
		Buckets.Add(GetTypeHash(FESQLKey({Int(I / 256), Int(I % 256)})) & 1023);
	TestTrue(TEXT("Sequential composite keys spread across low map bits"), Buckets.Num() > 900);
	for (int64 N : TArray<int64>{0, -1, 1, 1234567, MIN_int64, 9007199254740992LL})
	{
		const FESQLKey A({Int(N)}), B({Real(double(N))});
		TestTrue(TEXT("Equivalent numbers share a bucket"), A == B && GetTypeHash(A) == GetTypeHash(B));
	}
	TestFalse(TEXT("A rounded real cannot stand for an adjacent integer"),
		FESQLKey({Int(9007199254740993LL)}) == FESQLKey({Real(9007199254740992.)}));

	ESQL::Resident::FStore Store;
	const FString Name = TEXT("slots");
	TArray<FESQLTableImage> Images{{Name, {TEXT("id"), TEXT("lane")}, {TEXT("id")}, {{Int(1), Int(7)}, {Int(2), Int(7)}}}};
	Store.Open({{Name, {TEXT("lane")}, false}}, Images);
	TArray<int32> Order;
	int64 Removed = 0;
	Store.Watch(Name, FESQLKey({Real(1)}), {}, [&](int64, TConstArrayView<FESQLDelta> Rows)
	{
		Order.Add(1);
		TestTrue(TEXT("Coalesced numeric row"), Rows.Num() == 1 && Rows[0].After[1] == Real(7));
		Store.Unwatch(Removed);
		Store.Watch(Name, FESQLKey({Int(7)}), TEXT("lane"), [&](int64, TConstArrayView<FESQLDelta>){ Order.Add(9); });
	});
	Removed = Store.Watch(Name, FESQLKey({Int(7)}), TEXT("lane"), [&](int64, TConstArrayView<FESQLDelta>){ Order.Add(8); });
	for (int32 I = 2; I <= 3; ++I)
	{
		Store.Watch(Name, FESQLKey({Real(7)}), TEXT("lane"), [&, I](int64, TConstArrayView<FESQLDelta> Rows)
		{
			Order.Add(I);
			TestTrue(TEXT("Retained, leaving and entering rows projected in first-change order"),
				Rows.Num() == 3 && Rows[0].Before.Num() == 2 && Rows[0].After.Num() == 2 &&
				Rows[1].After.IsEmpty() && Rows[1].Before[0] == Int(2) &&
				Rows[2].Before.IsEmpty() && Rows[2].After[0] == Int(3));
		});
	}
	Store.Publish(1, {
		{Name, {Int(1)}, {Int(1), Int(7)}, {Int(1), Int(8)}},
		{Name, {Int(2)}, {Int(2), Int(7)}, {Int(2), Int(9)}},
		{Name, {Int(1)}, {Int(1), Int(8)}, {Int(1), Real(7)}},
		{Name, {Int(3)}, {}, {Int(3), Int(7)}}
	});
	TestTrue(TEXT("Remove immediately and defer new watchers to the next publication"), Order == TArray<int32>({1,2,3}));
	return !HasAnyErrors();
}
#endif
