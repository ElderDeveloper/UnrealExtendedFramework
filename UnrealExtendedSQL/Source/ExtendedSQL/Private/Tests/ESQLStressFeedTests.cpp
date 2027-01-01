// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLFeed.h"
#include "ESQLResidentStress.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLConnection.h"
#include "ESQLExecution.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

namespace ESQL::ResidentStress
{
	/** Every statement that a write group runs, including the feed's own, with the instructions that it took. */
	struct FStatementTrace
	{
		sqlite3* Db;
		int64 Statements = 0, Steps = 0, Scans = 0;

		explicit FStatementTrace(sqlite3* InDb) : Db(InDb)
		{
			sqlite3_trace_v2(Db, SQLITE_TRACE_PROFILE, [](unsigned, void* Context, void* Statement, void*) -> int
			{
				auto& Trace = *static_cast<FStatementTrace*>(Context);
				auto* Prepared = static_cast<sqlite3_stmt*>(Statement);
				++Trace.Statements;
				Trace.Steps += sqlite3_stmt_status(Prepared, SQLITE_STMTSTATUS_VM_STEP, 0);
				Trace.Scans += sqlite3_stmt_status(Prepared, SQLITE_STMTSTATUS_FULLSCAN_STEP, 0);
				return 0;
			}, this);
		}
		~FStatementTrace() { sqlite3_trace_v2(Db, 0, nullptr, nullptr); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressUntouchedTablesTest, "UnrealExtendedSQL.Stress.Feed.UntouchedTables",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressUntouchedTablesTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// A command that changes one row must not pay for the tables that it left alone.
	int64 Alone = 0;
	for (const int32 Count : {1, 60})
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("untouched");
		for (int32 I = 0; I < Count; ++I)
		{
			const FString Name = FString::Printf(TEXT("t%d"), I);
			Profile.InitialSchema += TEXT("CREATE TABLE ") + Name + TEXT("(id INTEGER PRIMARY KEY, a TEXT, b INTEGER, c INTEGER, d TEXT) STRICT; INSERT INTO ") +
				Name + TEXT(" VALUES(1,'a',0,0,'d');");
			Profile.Resident.Add({Name, {}, false});
		}
		ESQL::FConnection Connection;
		ON_SCOPE_EXIT { Connection.Close(); };
		ESQL::FFeed Feed;
		TArray<FESQLTableImage> Initial;
		if (!TestTrue(TEXT("Open"), Connection.Open(Profile).IsSuccess() && Feed.Open(Connection.Get(), Profile, Initial).IsSuccess())) return false;
		TArray<FESQLCommand> Group;
		for (int32 I = 0; I < 32; ++I) Group.Add(Command({TEXT("UPDATE t0 SET b=b+1 WHERE id=1")}));
		TArray<FESQLDelta> Changes;
		int64 Statements = 0;
		{
			FStatementTrace Trace(Connection.Get());
			const auto Results = ESQL::Execution::WriteGroup(Connection.Get(), Group, Profile.Limits, false, &Feed, &Changes);
			Statements = Trace.Statements;
			if (!TestTrue(TEXT("One net change"), Results.Num() == 32 && Results[31].IsSuccess() && Changes.Num() == 1 &&
				Changes[0].After[2].IntegerValue == 32)) return false;
		}
		AddInfo(FString::Printf(TEXT("32 one-row commands beside %d resident tables: %lld statements"), Count, Statements));
		if (Count == 1) Alone = Statements;
		else TestTrue(FString::Printf(TEXT("32 one-row commands run %lld statements with one resident table and %lld with %d"), Alone, Statements, Count),
			Statements <= Alone + 32);
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressReplacementJournalTest, "UnrealExtendedSQL.Stress.Feed.ReplacementJournal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressReplacementJournalTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// A trigger on the guest updates the rows of a dense replacement. The replacement reports their final values once, and
	// nothing of it may reach the next transaction. Refused replacements in between must leave the journals usable.
	FESQLProfile Profile;
	Profile.Id = TEXT("replacement");
	Profile.Limits.ReadTimeoutMs = NoClock;
	Profile.Role = EESQLRole::Replica;
	Profile.Resident = {{TEXT("stock"), {}, false}};
	Profile.InitialSchema = TEXT("CREATE TABLE stock(id INTEGER PRIMARY KEY, amount INTEGER, stamp INTEGER) STRICT;")
		TEXT("CREATE TRIGGER stamped AFTER INSERT ON stock BEGIN UPDATE stock SET stamp=NEW.amount*10 WHERE id=NEW.id; END;");
	ESQL::FConnection Connection;
	ON_SCOPE_EXIT { Connection.Close(); };
	ESQL::FFeed Feed;
	TArray<FESQLTableImage> Initial;
	if (!TestTrue(TEXT("Open"), Connection.Open(Profile).IsSuccess() && Feed.Open(Connection.Get(), Profile, Initial).IsSuccess() &&
		sqlite3_exec(Connection.Get(), "PRAGMA query_only=OFF", nullptr, nullptr, nullptr) == SQLITE_OK)) return false;
	TArray<FESQLDelta> Changes;
	TMap<int64, FRow> Rows;
	const auto Apply = [&](std::initializer_list<FString> Sql, bool bReplace)
	{
		TArray<ESQL::FReplicaBatch> Batches;
		if (bReplace)
		{
			auto Prior = MakeShared<ESQL::FReplicaRows>();
			for (const auto& Pair : Rows)
			{
				auto& Bucket = Prior->Buckets[ESQL::FReplicaRows::BucketFor(IntKey(Pair.Key))];
				auto Copy = Bucket ? MakeShared<ESQL::FReplicaRows::FBucket>(*Bucket) : MakeShared<ESQL::FReplicaRows::FBucket>();
				Copy->Add(IntKey(Pair.Key), Pair.Value);
				Bucket = Copy;
			}
			Prior->Count = Rows.Num();
			Batches.SetNum(int32(Sql.size()));
			Batches[0].ReplacementTable = TEXT("stock");
			Batches[0].ReplacementPrior = Prior;
		}
		const auto Work = Command(Sql);
		Changes.Reset();
		return ESQL::Execution::WriteGroup(Connection.Get(), MakeArrayView(&Work, 1), Profile.Limits, false, &Feed, &Changes, false, Batches)[0].IsSuccess();
	};
	// Compares the changes with a full read, then keeps that read as the next starting point.
	const auto Exactly = [&](const TCHAR* What)
	{
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT * FROM stock");
		const TAtomic<bool> Cancelled(false);
		const auto Now = ESQL::Execution::Read(Connection.Get(), Query, Profile.Limits, Cancelled);
		TMap<int64, FRow> Next;
		for (const auto& Row : Now.Rows) Next.Add(Row[0].IntegerValue, Row);
		TSet<int64> Expected;
		for (const auto* State : {&AsConst(Rows), &AsConst(Next)})
			for (const auto& Pair : *State)
				if (Exact(Rows.FindRef(Pair.Key)) != Exact(Next.FindRef(Pair.Key))) Expected.Add(Pair.Key);
		bool bSame = Now.IsSuccess() && Changes.Num() == Expected.Num();
		for (const auto& Delta : Changes)
			bSame &= Exact(Delta.Before) == Exact(Rows.FindRef(Delta.Key[0].IntegerValue)) && Exact(Delta.After) == Exact(Next.FindRef(Delta.Key[0].IntegerValue));
		Rows = MoveTemp(Next);
		return TestTrue(FString::Printf(TEXT("%s: %d changes, SQL shows %d"), What, Changes.Num(), Expected.Num()), bSame);
	};
	if (!TestTrue(TEXT("First load"), Apply({TEXT("INSERT INTO stock(id,amount) VALUES(1,1),(2,2),(3,3)")}, false)) || !Exactly(TEXT("First load"))) return false;
	for (int32 Round = 1; Round <= 5; ++Round)
	{
		const FString Values = FString::Printf(TEXT("INSERT INTO stock(id,amount) VALUES(1,%d),(2,%d),(%d,7)"), Round * 5, Round % 2, Round + 3);
		TestFalse(TEXT("Refused replacement"), Apply({TEXT("DELETE FROM stock"), Values, TEXT("INSERT INTO stock(id,amount) VALUES(1,0)")}, true));
		if (!TestTrue(TEXT("Replacement"), Apply({TEXT("DELETE FROM stock"), Values}, true)) || !Exactly(TEXT("Replacement"))) return false;
		if (!TestTrue(TEXT("One change"), Apply({TEXT("UPDATE stock SET amount=amount+1 WHERE id=2")}, false)) || !Exactly(TEXT("The change after it"))) return false;
		if (!TestTrue(TEXT("Nothing"), Apply({TEXT("UPDATE stock SET amount=amount")}, false)) || !Exactly(TEXT("No change"))) return false;
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressKeyLookupTest, "UnrealExtendedSQL.Stress.Feed.KeyLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressKeyLookupTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// The feed looks up the final row by its key. Every way to declare that key must lead to its index.
	struct FKeyed { const TCHAR* Columns; const TCHAR* Match; const TCHAR* Id; const TCHAR* Moved; };
	const FKeyed Keys[] = {
		{TEXT("id INTEGER PRIMARY KEY, n INTEGER"), TEXT("id=7"), TEXT("i"), TEXT("100000")},
		{TEXT("id ANY PRIMARY KEY, n INTEGER"), TEXT("id=7"), TEXT("i"), TEXT("'x'")},
		{TEXT("id REAL PRIMARY KEY, n INTEGER"), TEXT("id=7"), TEXT("i"), TEXT("1.5")},
		{TEXT("id TEXT PRIMARY KEY, n INTEGER"), TEXT("id='k7'"), TEXT("'k'||i"), TEXT("'K7'")},
		{TEXT("id TEXT COLLATE NOCASE PRIMARY KEY, n INTEGER"), TEXT("id='k7'"), TEXT("'k'||i"), TEXT("'K7'")},
		{TEXT("id TEXT COLLATE NOCASE, n INTEGER, PRIMARY KEY(id COLLATE BINARY)"), TEXT("id='k7' COLLATE BINARY"), TEXT("'k'||i"), TEXT("'K7'")},
		{TEXT("id TEXT, n INTEGER, PRIMARY KEY(id COLLATE NOCASE)"), TEXT("id='k7' COLLATE NOCASE"), TEXT("'k'||i"), TEXT("'K7'")},
		{TEXT("id TEXT, part INTEGER DEFAULT 1, n INTEGER, PRIMARY KEY(id COLLATE RTRIM, part DESC)"), TEXT("id='k7' COLLATE RTRIM AND part=1"), TEXT("'k'||i"), TEXT("'k7 '")}};
	for (const auto& Key : Keys)
		for (const TCHAR* Rowid : {TEXT(""), TEXT(", WITHOUT ROWID")})
		{
			int64 Small = 0;
			for (const int32 Rows : {64, 4096})
			{
				FESQLProfile Profile;
				Profile.Id = TEXT("lookup");
				Profile.Tracked = {TEXT("stock")};
				Profile.Limits.MaxCommandSteps = 2000000;
				Profile.InitialSchema = FString::Printf(TEXT("CREATE TABLE stock(%s) STRICT%s; WITH RECURSIVE ids(i) AS (VALUES(1) UNION ALL SELECT i+1 FROM ids WHERE i<%d) ")
					TEXT("INSERT INTO stock(id,n) SELECT %s,0 FROM ids;"), Key.Columns, Rowid, Rows, Key.Id);
				ESQL::FConnection Connection;
				ON_SCOPE_EXIT { Connection.Close(); };
				ESQL::FFeed Feed;
				TArray<FESQLTableImage> Initial;
				if (!TestTrue(TEXT("Open"), Connection.Open(Profile).IsSuccess() && Feed.Open(Connection.Get(), Profile, Initial).IsSuccess())) return false;
				// A changed value and a changed key. Neither may read the other rows.
				const auto Edit = Command({FString(TEXT("UPDATE stock SET n=1 WHERE ")) + Key.Match, FString(TEXT("UPDATE stock SET id=")) + Key.Moved + TEXT(" WHERE ") + Key.Match});
				TArray<FESQLDelta> Changes;
				int64 Steps = 0;
				bool bCommitted = false;
				{
					FStatementTrace Trace(Connection.Get());
					bCommitted = ESQL::Execution::WriteGroup(Connection.Get(), MakeArrayView(&Edit, 1), Profile.Limits, false, &Feed, &Changes)[0].IsSuccess();
					Steps = Trace.Steps;
				}
				if (!TestTrue(FString::Printf(TEXT("(%s)%s: the old key leaves and the new one enters"), Key.Columns, Rowid), bCommitted && Changes.Num() == 2)) return false;
				if (Rows == 64) Small = Steps;
				else TestTrue(FString::Printf(TEXT("Changing one row of (%s)%s takes %lld steps beside 64 rows and %lld beside 4,096"), Key.Columns, Rowid, Small, Steps),
					Steps <= Small + 64);
			}
		}
	return !HasAnyErrors();
}

#endif
