// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLFeed.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLConnection.h"
#include "ESQLExecution.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLReplicaFeedTest, "UnrealExtendedSQL.Execution.ReplicaFeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLReplicaFeedTest::RunTest(const FString&)
{
	FESQLProfile Profile;
	Profile.Id = TEXT("replica_feed");
	Profile.Role = EESQLRole::Replica;
	Profile.Resident = {{TEXT("stock"), {}}, {TEXT("mirror"), {}}};
	Profile.InitialSchema = TEXT(
		"CREATE TABLE stock(id ANY PRIMARY KEY, amount INTEGER) STRICT;"
		"CREATE TABLE mirror(id INTEGER PRIMARY KEY, amount INTEGER) STRICT;"
		"CREATE TRIGGER copy_amount AFTER INSERT ON stock BEGIN "
		"INSERT INTO mirror VALUES(NEW.id, NEW.amount*2) ON CONFLICT(id) DO UPDATE SET amount=excluded.amount; END;");
	ESQL::FConnection Connection;
	ON_SCOPE_EXIT { Connection.Close(); };
	if (!TestTrue(TEXT("Open replica"), Connection.Open(Profile).IsSuccess())) return false;
	sqlite3* Db = Connection.Get();
	ESQL::FFeed Feed;
	TArray<FESQLTableImage> Images;
	if (!TestTrue(TEXT("Open empty feed"), Feed.Open(Db, Profile, Images).IsSuccess())) return false;
	const auto Exec = [Db](const char* Sql) { return sqlite3_exec(Db, Sql, nullptr, nullptr, nullptr) == SQLITE_OK; };
	if (!TestTrue(TEXT("Enable local apply"), Exec("PRAGMA query_only=OFF"))) return false;
	Feed.BeginGroup();
	if (!TestTrue(TEXT("Roll back after initial data and journal installation"),
		Exec("BEGIN; INSERT INTO stock VALUES(1,3)") && Feed.Stage(Db).IsSuccess() && Exec("ROLLBACK"))) return false;
	Feed.BeginGroup();
	if (!TestTrue(TEXT("Retry with different data"),
		Exec("BEGIN; INSERT INTO stock VALUES(2,7)") && Feed.Stage(Db).IsSuccess() && Exec("COMMIT"))) return false;
	TArray<FESQLDelta> Changes;
	Feed.Committed(&Changes);
	TestTrue(TEXT("Only retried rows and trigger effects are visible"), Changes.Num() == 2 &&
		Changes[0].Table == TEXT("stock") && Changes[0].Before.IsEmpty() && Changes[0].After.Num() == 2 &&
		Changes[0].After[0].IntegerValue == 2 && Changes[1].Table == TEXT("mirror") &&
		Changes[1].Before.IsEmpty() && Changes[1].After.Num() == 2 && Changes[1].After[1].IntegerValue == 14);
	Changes.Reset();
	Feed.BeginGroup();
	if (!TestTrue(TEXT("Commit an incremental change"),
		Exec("BEGIN; UPDATE mirror SET amount=15 WHERE id=2") && Feed.Stage(Db).IsSuccess() && Exec("COMMIT"))) return false;
	Feed.Committed(&Changes);
	if (!TestTrue(TEXT("Reinstalled journal retained the preimage"), Changes.Num() == 1 &&
		Changes[0].Before.Num() == 2 && Changes[0].Before[1].IntegerValue == 14 &&
		Changes[0].After.Num() == 2 && Changes[0].After[1].IntegerValue == 15 && Changes[0].Mask == 2)) return false;

	const auto Replace = [&](bool bFail)
	{
		const FESQLKey Key({FESQLValue::Integer(2)});
		auto Prior = MakeShared<ESQL::FReplicaRows>();
		auto Bucket = MakeShared<ESQL::FReplicaRows::FBucket>();
		Bucket->Add(Key, TArray<FESQLValue>{FESQLValue::Integer(2), FESQLValue::Integer(7)});
		Prior->Buckets[ESQL::FReplicaRows::BucketFor(Key)] = Bucket;
		Prior->Count = 1;
		FESQLCommand Command;
		Command.Statements.AddDefaulted_GetRef().Sql = TEXT("DELETE FROM stock");
		Command.Statements.AddDefaulted_GetRef().Sql = TEXT("INSERT INTO stock VALUES(2.0,7),(3,5)");
		if (bFail) Command.Statements.AddDefaulted_GetRef().Sql = TEXT("INSERT INTO stock VALUES(3,1)");
		TArray<ESQL::FReplicaBatch> Batches;
		Batches.SetNum(Command.Statements.Num());
		Batches[0].ReplacementTable = TEXT("stock");
		Batches[0].ReplacementPrior = Prior;
		return ESQL::Execution::WriteGroup(Db, MakeArrayView(&Command, 1), Profile.Limits,
			false, &Feed, &Changes, false, Batches)[0].IsSuccess();
	};
	if (!TestTrue(TEXT("Late failure rolls back replacement and cross-table effects"),
		!Replace(true) && Changes.IsEmpty())) return false;
	// A second detach can only succeed if the savepoint restored all three triggers.
	if (!TestTrue(TEXT("Replacement and journal effects publish together"),
		Replace(false) && Changes.Num() == 4)) return false;
	const auto* Updated = Changes.FindByPredicate([](const FESQLDelta& Delta)
		{ return Delta.Table == TEXT("stock") && !Delta.Before.IsEmpty(); });
	const auto* Mirrored = Changes.FindByPredicate([](const FESQLDelta& Delta)
		{ return Delta.Table == TEXT("mirror") && !Delta.Before.IsEmpty(); });
	if (!TestTrue(TEXT("A storage class change keeps numeric identity and uses the stored key"),
		Updated && Updated->Key.Num() == 1 && Updated->Key[0].Type == EESQLType::Real && Updated->Mask == 1 &&
		Mirrored && Mirrored->Before.Num() == 2 && Mirrored->Before[1].IntegerValue == 15 &&
		Mirrored->After.Num() == 2 && Mirrored->After[1].IntegerValue == 14)) return false;
	Changes.Reset();
	Feed.BeginGroup();
	if (!TestTrue(TEXT("Incremental update after dense replacement"),
		Exec("BEGIN; UPDATE stock SET amount=6 WHERE id=3") && Feed.Stage(Db).IsSuccess() && Exec("COMMIT"))) return false;
	Feed.Committed(&Changes);
	return TestTrue(TEXT("Dense replacement restored the incremental journal"), Changes.Num() == 1 &&
		Changes[0].Before.Num() == 2 && Changes[0].Before[1].IntegerValue == 5 &&
		Changes[0].After.Num() == 2 && Changes[0].After[1].IntegerValue == 6 && Changes[0].Mask == 2);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLFeedTest, "UnrealExtendedSQL.Execution.CommittedFeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLFeedTest::RunTest(const FString&)
{
	FESQLProfile Profile;
	Profile.Id = TEXT("feed");
	Profile.Resident = {
		{ TEXT("holder"), {} },
		{ TEXT("item"), { TEXT("owner") } },
		{ TEXT("wide"), {} },
		{ TEXT("mixed"), {} }
	};
	Profile.MaxResidentBytes = 96 * 1024;
	Profile.InitialSchema = TEXT(
		"CREATE TABLE holder(id INTEGER PRIMARY KEY, label TEXT COLLATE NOCASE UNIQUE) STRICT;"
		"CREATE TABLE item(slot TEXT COLLATE NOCASE, owner INTEGER REFERENCES holder(id) "
		"ON UPDATE CASCADE ON DELETE CASCADE DEFERRABLE INITIALLY DEFERRED, amount INTEGER, payload ANY,"
		"doubled INTEGER AS (amount * 2) STORED, next INTEGER AS (amount + 1) VIRTUAL, "
		"PRIMARY KEY(owner,slot)) STRICT, WITHOUT ROWID;"
		"INSERT INTO holder VALUES(1,'orion'),(2,'lyra');"
		"INSERT INTO item VALUES('A',1,3,'0001');"
		"CREATE TRIGGER fail_group AFTER UPDATE OF amount ON item WHEN NEW.amount=999 "
		"BEGIN SELECT RAISE(ROLLBACK,'retry survivors'); END;"
		"CREATE TABLE loose(id TEXT PRIMARY KEY);"
		"CREATE TABLE mixed(id ANY PRIMARY KEY, value TEXT) STRICT;"
		"INSERT INTO mixed VALUES(1,'a');"
		"CREATE TABLE wide(id INTEGER PRIMARY KEY");
	for (int32 I = 1; I <= 66; ++I)
		Profile.InitialSchema += FString::Printf(TEXT(",c%d INTEGER"), I);
	Profile.InitialSchema += TEXT(") STRICT; INSERT INTO wide(id) VALUES(8);");

	ESQL::FConnection Connection;
	ON_SCOPE_EXIT { Connection.Close(); };
	if (!TestTrue(TEXT("Create fixture"), Connection.Open(Profile).IsSuccess())) return false;
	sqlite3* Db = Connection.Get();
	ESQL::FFeed Feed;
	TArray<FESQLTableImage> Initial;
	auto Invalid = Profile;
	Invalid.Resident = { { TEXT("loose"), {} } };
	TestTrue(TEXT("Reject non-STRICT resident table"), ESQL::FFeed().Open(Db, Invalid, Initial).Status == EESQLStatus::SchemaMismatch);
	Invalid = Profile;
	Invalid.MaxResidentBytes = 32;
	TestTrue(TEXT("No partial initial snapshot"), ESQL::FFeed().Open(Db, Invalid, Initial).Status == EESQLStatus::TooLarge && Initial.IsEmpty());
	const auto Loaded = Feed.Open(Db, Profile, Initial);
	if (!TestTrue(TEXT("Install feed"), Loaded.IsSuccess())) { AddError(Loaded.Message); return false; }
	if (!TestTrue(TEXT("Tuple key follows declared order"), Initial.Num() == 4 && Initial[1].Rows.Num() == 1 &&
		Initial[1].Keys == TArray<FString>({TEXT("owner"), TEXT("slot")}) && Initial[1].Rows[0].Num() == 6)) return false;

	const auto Command = [](const TCHAR* Sql, int64 Expected = -1)
	{
		FESQLStatement Statement;
		Statement.Sql = Sql;
		Statement.ExpectedChanges = Expected;
		FESQLCommand Result;
		Result.Statements.Add(MoveTemp(Statement));
		return Result;
	};
	TArray<FESQLDelta> Changes;
	const auto Write = [&](TArray<FESQLCommand> Commands)
	{
		return ESQL::Execution::WriteGroup(Db, Commands, Profile.Limits, false, &Feed, &Changes);
	};
	const auto Check = [&](const TCHAR* Sql)
	{
		const auto Results = Write({Command(Sql)});
		if (Results[0].IsSuccess()) return true;
		AddError(FString(Sql) + TEXT(" failed. ") + Results[0].Message);
		return false;
	};
	const auto Find = [&](const TCHAR* Name, TArray<FESQLValue> Key)
	{
		return Changes.FindByPredicate([&](const FESQLDelta& D){ return D.Table == Name && D.Key == Key; });
	};
	const TArray<FESQLValue> OriginalKey = {FESQLValue::Integer(1), FESQLValue::Text(TEXT("A"))};

	auto Repeated = Command(TEXT("UPDATE item SET amount=5"));
	Repeated.Statements.Append(Command(TEXT("UPDATE item SET amount=6")).Statements);
	const auto Results = Write({
		Repeated,
		Command(TEXT("UPDATE item SET amount=42"), 2),
		Command(TEXT("UPDATE item SET amount=999")),
		Command(TEXT("UPDATE item SET owner=44")),
		Command(TEXT("UPDATE item SET amount=7"))
	});
	if (!TestTrue(TEXT("Savepoint and whole-group rollback preserve survivors"), Results[0].IsSuccess() &&
		Results[1].Status == EESQLStatus::Refused && Results[2].Status == EESQLStatus::Constraint &&
		Results[3].Status == EESQLStatus::Constraint && Results[4].IsSuccess())) return false;
	const FESQLDelta* Item = Find(TEXT("item"), OriginalKey);
	if (!TestTrue(TEXT("Coalesced first and last row images"), Changes.Num() == 1 && Item &&
		Item->Before == Initial[1].Rows[0] && Item->After.Num() == 6)) return false;
	TestTrue(TEXT("Stored and virtual generated masks"), Item->After[2].IntegerValue == 7 &&
		Item->After[4].IntegerValue == 14 && Item->After[5].IntegerValue == 8 && Item->Mask == 52);
	TestTrue(TEXT("STRICT ANY preserved exact text"), Item->After[3] == FESQLValue::Text(TEXT("0001")));
	if (!Check(TEXT("UPDATE holder SET label='ORION' WHERE id=1"))) return false;
	TestTrue(TEXT("Binary comparison for NOCASE field"), Changes.Num() == 1 && Changes[0].Mask == 2);
	if (!Check(TEXT("UPDATE item SET slot='a'"))) return false;
	const TArray<FESQLValue> Renamed = {FESQLValue::Integer(1), FESQLValue::Text(TEXT("a"))};
	Item = Find(TEXT("item"), Renamed);
	const FESQLDelta* Removed = Find(TEXT("item"), OriginalKey);
	TestTrue(TEXT("Case-only key change removes old key and adds new key"), Changes.Num() == 2 && Item &&
		Item->Before.IsEmpty() && Removed && Removed->After.IsEmpty());

	if (!Check(TEXT("UPDATE holder SET _rowid_=4 WHERE rowid=1"))) return false;
	Item = Find(TEXT("item"), {FESQLValue::Integer(4), FESQLValue::Text(TEXT("a"))});
	TestTrue(TEXT("Integer key alias and cascaded composite keys"), Changes.Num() == 4 &&
		Find(TEXT("holder"), {FESQLValue::Integer(1)}) && Find(TEXT("holder"), {FESQLValue::Integer(4)}) &&
		Find(TEXT("item"), Renamed) && Item && Item->Before.IsEmpty() && Item->After[2].IntegerValue == 7);

	if (!Check(TEXT("INSERT OR REPLACE INTO holder VALUES(7,'orion')"))) return false;
	Removed = Find(TEXT("holder"), {FESQLValue::Integer(4)});
	Item = Find(TEXT("item"), {FESQLValue::Integer(4), FESQLValue::Text(TEXT("a"))});
	TestTrue(TEXT("REPLACE captures victim and cascading deletion"), Changes.Num() == 3 &&
		Removed && Removed->After.IsEmpty() && Item && Item->After.IsEmpty() &&
		Find(TEXT("holder"), {FESQLValue::Integer(7)}));
	if (!Check(TEXT("INSERT OR REPLACE INTO holder VALUES(7,'new')"))) return false;
	TestTrue(TEXT("Same-key REPLACE preserves preimage"), Changes.Num() == 1 && Changes[0].Mask == 2 &&
		Changes[0].Before[1] == FESQLValue::Text(TEXT("orion")) && Changes[0].After[1] == FESQLValue::Text(TEXT("new")));
	if (!Check(TEXT("UPDATE wide SET c1=5,c64=3,c66=8"))) return false;
	TestTrue(TEXT("Extra columns share the high bit"), Changes.Num() == 1 && Changes[0].Mask == ((uint64(1) << 63) | 2));
	auto NoOp = Command(TEXT("INSERT INTO holder VALUES(8,'tmp')"));
	NoOp.Statements.Append(Command(TEXT("DELETE FROM holder WHERE id=8")).Statements);
	const auto Unchanged = Write({ NoOp, Command(TEXT("UPDATE wide SET c1=6")), Command(TEXT("UPDATE wide SET c1=5")) });
	TestTrue(TEXT("Drop zero-mask updates and transient rows"), Changes.IsEmpty() &&
		!Unchanged.ContainsByPredicate([](const auto& R){ return !R.IsSuccess(); }));

	const auto Mixed = Write({ Command(TEXT("UPDATE mixed SET value='b'")), Command(TEXT("UPDATE mixed SET id=1.0")) });
	TestTrue(TEXT("ANY retains the final numeric key type under coalescing"), Mixed[0].IsSuccess() &&
		Mixed[1].IsSuccess() && Changes.Num() == 1 && Changes[0].Key[0].Type == EESQLType::Real &&
		Changes[0].Before[0].Type == EESQLType::Integer && Changes[0].After[0].Type == EESQLType::Real);

	auto Limited = Command(TEXT("UPDATE mixed SET value=value"));
	const auto Measured = Write({ Limited });
	if (!TestTrue(TEXT("Measured command VM steps"), Measured[0].IsSuccess() && Measured[0].Steps > 1)) return false;
	Limited.MaxSteps = static_cast<int32>(Measured[0].Steps);
	Limited.Statements.Append(Command(TEXT("UPDATE mixed SET value='rejected'")).Statements);
	const auto Exhausted = Write({ Limited });
	TestTrue(TEXT("Whole-command cap stops before the next statement"), Changes.IsEmpty() &&
		Exhausted[0].Status == EESQLStatus::Refused && Exhausted[0].Steps == Measured[0].Steps);
	Limited.MaxSteps = 1;
	const auto Early = Write({ Limited });
	TestTrue(TEXT("Sub-interval budget checked against exact VM steps"), Changes.IsEmpty() &&
		Early[0].Status == EESQLStatus::Refused && Early[0].Steps > 1);

	const auto Budget = Write({Command(TEXT("INSERT INTO item VALUES('A',7,1,zeroblob(70000))")),
		Command(TEXT("INSERT INTO item VALUES('A',7,2,X'00FF')"))});
	TestTrue(TEXT("Oversize write rolls back before sibling and feeds no phantom"),
		Budget[0].Status == EESQLStatus::TooLarge && Budget[1].IsSuccess() && Changes.Num() == 1 &&
		Changes[0].Before.IsEmpty() && Changes[0].After[3] == FESQLValue::Blob({0,255}));
	const auto Forged = Write({Command(TEXT("DELETE FROM temp.esql_feed_0")),
		Command(TEXT("INSERT INTO temp.esql_feed_0 VALUES(1,42,'fake')"))});
	TestTrue(TEXT("Cannot forge or clear journal entries"), Changes.IsEmpty() &&
		Forged[0].Status == EESQLStatus::AccessDenied && Forged[1].Status == EESQLStatus::AccessDenied);
	const TAtomic<bool> Cancelled(false);
	TestTrue(TEXT("Journal is private"), ESQL::Execution::Read(Db, Command(TEXT("SELECT * FROM temp.esql_feed_0")).Statements[0],
		Profile.Limits, Cancelled).Status == EESQLStatus::AccessDenied);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLFeedScaleTest, "UnrealExtendedSQL.Execution.IndexedJournal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLFeedScaleTest::RunTest(const FString&)
{
	FESQLProfile Profile;
	Profile.Id = TEXT("journal_scale");
	Profile.Resident.Add({TEXT("stock"), {}, false});
	Profile.InitialSchema = TEXT("CREATE TABLE stock(id INTEGER PRIMARY KEY, n INTEGER NOT NULL) STRICT;")
		TEXT("WITH RECURSIVE ids(i) AS (VALUES(0) UNION ALL SELECT i+1 FROM ids WHERE i<1023) ")
		TEXT("INSERT INTO stock SELECT i,0 FROM ids;");
	ESQL::FConnection Connection;
	ON_SCOPE_EXIT { Connection.Close(); };
	ESQL::FFeed Feed;
	TArray<FESQLTableImage> Initial;
	if (!TestTrue(TEXT("Open 1024 numeric keys"), Connection.Open(Profile).IsSuccess() &&
		Feed.Open(Connection.Get(), Profile, Initial).IsSuccess() && Initial.Num() == 1 && Initial[0].Rows.Num() == 1024))
		return false;
	int64 FirstSteps = 0;
	for (int32 Count : {256, 1024})
	{
		FESQLCommand Edit;
		auto& Part = Edit.Statements.AddDefaulted_GetRef();
		Part.Sql = TEXT("UPDATE stock SET n=n+1 WHERE id<:count");
		Part.Parameters.Add(TEXT("count"), FESQLValue::Integer(Count));
		Part.ExpectedChanges = Count;
		TArray<FESQLDelta> Changes;
		auto Limits = Profile.Limits;
		if (Count == 1024) Limits.MaxCommandSteps *= 4;
		const auto Reports = ESQL::Execution::WriteGroup(Connection.Get(), MakeArrayView(&Edit, 1), Limits, false, &Feed, &Changes);
		if (!TestTrue(TEXT("One change per key within the instruction budget"), Reports.Num() == 1 &&
			Reports[0].IsSuccess() && Changes.Num() == Count && Reports[0].Steps > 0)) return false;
		if (Count == 256) FirstSteps = Reports[0].Steps;
		else TestTrue(TEXT("Four times the keys stays below five times the work"), Reports[0].Steps < 5 * FirstSteps);
		for (const auto& Delta : Changes)
		{
			if (Delta.Key.Num() != 1 || Delta.Before.Num() != 2 || Delta.After.Num() != 2 || Delta.Mask != 2 ||
				Delta.Before[1].IntegerValue != int64(Count == 1024 && Delta.Key[0].IntegerValue < 256) ||
				Delta.After[1].IntegerValue != Delta.Before[1].IntegerValue + 1)
				return TestTrue(TEXT("Incorrect journal preimage or result"), false);
		}
	}
	return !HasAnyErrors();
}
#endif
