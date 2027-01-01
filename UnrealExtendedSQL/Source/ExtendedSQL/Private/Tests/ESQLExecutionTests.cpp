// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && (ESQL_WITH_WIN32_VFS || (WITH_EDITOR && ESQL_WITH_MEMORY_VFS))

#include "ESQLExecution.h"
#include "ESQLFeed.h"
#include "ESQLFileLayer.h"
#include "IncludeSQLite.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLExecutionTest, "UnrealExtendedSQL.Execution.Contracts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLExecutionTest::RunTest(const FString& Parameters)
{
	using namespace ESQL::Execution;
	sqlite3* Db = nullptr;
	const int OpenCode = sqlite3_open_v2(":memory:", &Db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, ESQL::FileLayer::Name());
	ON_SCOPE_EXIT { sqlite3_close_v2(Db); };
	if (!TestEqual(TEXT("Open memory fixture"), OpenCode, SQLITE_OK)
		|| !TestTrue(TEXT("Configure connection"), ESQL::FileLayer::Configure(Db))) return false;

	const int SchemaCode = sqlite3_exec(Db,
		"PRAGMA foreign_keys=ON; PRAGMA recursive_triggers=ON;"
		"CREATE TABLE account(id INTEGER PRIMARY KEY, amount INTEGER CHECK(amount>=0)) STRICT;"
		"CREATE TABLE parcel(id INTEGER PRIMARY KEY, value ANY, esql_shown INTEGER) STRICT;"
		"CREATE TABLE purchase(id INTEGER PRIMARY KEY, owner INTEGER REFERENCES account(id) DEFERRABLE INITIALLY DEFERRED) STRICT;"
		"CREATE TABLE esql_meta(revision INTEGER);"
		"INSERT INTO account VALUES(1,10);"
		"CREATE TRIGGER abort_group BEFORE INSERT ON purchase WHEN new.id=9 "
		"BEGIN SELECT RAISE(ROLLBACK, 'group abort'); END;", nullptr, nullptr, nullptr);
	if (!TestEqual(TEXT("Create fixture"), SchemaCode, SQLITE_OK)) return false;

	const auto Sql = [](const TCHAR* Text, int64 Expected = -1)
	{
		FESQLStatement Statement;
		Statement.Sql = Text;
		Statement.ExpectedChanges = Expected;
		return Statement;
	};
	TAtomic<bool> Cancelled(false);
	FESQLLimits Limits;
	FESQLStatement Typed = Sql(TEXT("SELECT :i, :d, :t, :b, :n, :empty, :zero, :i+0 AS repeated; -- trailing comment"));
	Typed.Parameters.Add(TEXT("i"), FESQLValue::Integer(MAX_int64));
	Typed.Parameters.Add(TEXT("d"), FESQLValue::Real(1.25));
	const FString Text = TEXT("Trader's \u03a9\r\n");
	Typed.Parameters.Add(TEXT("t"), FESQLValue::Text(Text));
	Typed.Parameters.Add(TEXT("b"), FESQLValue::Blob({ 0, 255, 8 }));
	Typed.Parameters.Add(TEXT("n"), FESQLValue::Null());
	Typed.Parameters.Add(TEXT("empty"), FESQLValue::Text(TEXT("")));
	Typed.Parameters.Add(TEXT("zero"), FESQLValue::Blob({}));
	const FESQLResult Values = Read(Db, Typed, Limits, Cancelled);
	if (!TestTrue(TEXT("Read typed row"), Values.IsSuccess() && Values.Rows.Num() == 1 && Values.Rows[0].Num() == 8))
		return false;
	const TArray<FESQLValue>& Row = Values.Rows[0];
	TestTrue(TEXT("Exact integer and repeated placeholder"), Row[0].IntegerValue == MAX_int64 && Row[7].IntegerValue == MAX_int64);
	TestTrue(TEXT("Real"), Row[1].RealValue == 1.25);
	TestTrue(TEXT("Unicode, quote and line endings"), Row[2].TextValue == Text);
	TestTrue(TEXT("Raw bytes"), Row[3].BlobValue == TArray<uint8>{ 0, 255, 8 });
	TestTrue(TEXT("NULL, empty text and empty blob"), Row[4].Type == EESQLType::Null
		&& Row[5].Type == EESQLType::Text && Row[5].TextValue.IsEmpty()
		&& Row[6].Type == EESQLType::Blob && Row[6].BlobValue.IsEmpty());
	TestTrue(TEXT("VM steps reported"), Values.Steps > 0);
	TestTrue(TEXT("Embedded zeros in SQL text fail round-trip validation"),
		Read(Db, Sql(TEXT("SELECT CAST(x'610062' AS TEXT)")), Limits, Cancelled).Status == EESQLStatus::SchemaMismatch);
	TestTrue(TEXT("Malformed UTF-8 after ASCII is refused"),
		Read(Db, Sql(TEXT("SELECT CAST(x'617fc0af' AS TEXT)")), Limits, Cancelled).Status == EESQLStatus::SchemaMismatch);
	{
		FStatementPool Pool;
		Pool.Capacity = 4;
		Pool.Reset();
		ON_SCOPE_EXIT { Pool.Reset(); };
		FESQLStatement Echo = Sql(TEXT("SELECT :s AS value; -- \u03a9"));
		auto ReadEcho = [&](const FString& Input, const FESQLLimits& Cap)
		{
			Echo.Parameters.Add(TEXT("s"), FESQLValue::Text(Input));
			return Read(Db, Echo, Cap, Cancelled, &Pool);
		};
		auto RoundTrips = [&](const FString& Input, const FESQLLimits& Cap)
		{
			const FESQLResult Result = ReadEcho(Input, Cap);
			return Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0].Num() == 1
				&& Result.Rows[0][0].Type == EESQLType::Text
				&& Result.Rows[0][0].TextValue.Equals(Input, ESearchCase::CaseSensitive);
		};
		const FString Plain = FString::ChrN(4096, TEXT('x')) + TEXT("X\x01\x7f\r\n");
		const FString Mixed = TEXT("\u00e9\u20ac\U0001f680");
		TestTrue(TEXT("Long ASCII and control characters survive"), RoundTrips(Plain, Limits));
		TestTrue(TEXT("Empty string stays text on reuse"), RoundTrips(TEXT(""), Limits));
		FESQLLimits Exact = Limits;
		Exact.MaxSqlBytes = Echo.Sql.Len() + 1; // The trailing omega is two bytes in UTF-8.
		Exact.MaxValueBytes = Exact.MaxResultBytes = 9;
		TestTrue(TEXT("Two, three and four byte characters fit exactly on reuse"), RoundTrips(Mixed, Exact));
		TestTrue(TEXT("Repeated reads hit the prepared statement"), Pool.Hits.Load() == 2);
		--Exact.MaxSqlBytes;
		TestTrue(TEXT("Even cached SQL must fit the current byte limit"),
			ReadEcho(Mixed, Exact).Status == EESQLStatus::TooLarge);
		++Exact.MaxSqlBytes;
		--Exact.MaxValueBytes;
		TestTrue(TEXT("A cached binding must fit the current byte limit"),
			ReadEcho(Mixed, Exact).Status == EESQLStatus::TooLarge);
		FString Broken = TEXT("abc");
		Broken.GetCharArray()[1] = 0;
		TestTrue(TEXT("An embedded zero in bound text is refused"),
			ReadEcho(Broken, Limits).Status == EESQLStatus::InvalidArgument);

		TArray<FESQLCommand> Previews;
		for (const FString* Input : { &Plain, &Mixed })
		{
			auto& Preview = Previews.AddDefaulted_GetRef();
			Preview.bPreview = true;
			auto& Update = Preview.Statements.Add_GetRef(Sql(TEXT("UPDATE account SET amount=0 WHERE id=1 AND amount=10 AND length(:s)=:n"), 1));
			Update.Parameters.Add(TEXT("s"), FESQLValue::Text(*Input));
			Update.Parameters.Add(TEXT("n"), FESQLValue::Integer(Input == &Plain ? Plain.Len() : 3));
		}
		const int64 Before = Pool.Hits.Load();
		const auto Results = WriteGroup(Db, Previews, Limits, false, nullptr, nullptr, false, {}, nullptr, &Pool);
		TestTrue(TEXT("Reused writes bind fresh text and roll back each preview"),
			Results.Num() == 2 && Results[0].IsSuccess() && Results[1].IsSuccess() && Pool.Hits.Load() == Before + 1);
	}
	Typed.Parameters.Remove(TEXT("n"));
	TestTrue(TEXT("Missing binding"), Read(Db, Typed, Limits, Cancelled).Status == EESQLStatus::InvalidArgument);
	for (const TCHAR* Rejected : {
		TEXT("ATTACH ':memory:' AS other"), TEXT("PRAGMA query_only=OFF"), TEXT("SELECT 1; SELECT 2"),
		TEXT("WITH src AS (SELECT 1) DELETE FROM account"), TEXT("SELECT 1 AS a, 2 AS A") })
	{
		TestFalse(Rejected, Read(Db, Sql(Rejected), Limits, Cancelled).IsSuccess());
	}
	TestTrue(TEXT("Explicit integrity read"), Read(Db, Sql(TEXT("PRAGMA quick_check")), Limits, Cancelled).IsSuccess());

	// A full transaction rollback in the middle forces a replay of the successful debit.
	FESQLStatement Debit = Sql(TEXT("UPDATE account SET amount=amount-:price WHERE id=1 AND amount>=:price"), 1);
	Debit.Parameters.Add(TEXT("price"), FESQLValue::Integer(3));
	const TArray<FESQLCommand> Group = {
		{ { Debit, Sql(TEXT("INSERT INTO purchase VALUES(1,1)"), 1) } },
		{ { Debit, Sql(TEXT("INSERT INTO purchase VALUES(9,1)"), 1) } },
		{ { Debit, Sql(TEXT("INSERT INTO purchase VALUES(2,99)"), 1) } },
		{ { Debit, Sql(TEXT("DELETE FROM purchase WHERE id=99"), 1) } },
		{ { Sql(TEXT("UPDATE account SET amount=-1")) } },
		{ { Sql(TEXT("COMMIT")) } },
		{ { Sql(TEXT("INSERT INTO esql_meta VALUES(1)")) } },
		{ { Debit, Sql(TEXT("INSERT INTO purchase VALUES(3,1)"), 1) } }
	};
	const TArray<FESQLResult> GroupResults = WriteGroup(Db, Group, Limits);
	if (!TestEqual(TEXT("One result per command"), GroupResults.Num(), Group.Num())) return false;
	TestTrue(TEXT("First command committed once"), GroupResults[0].IsSuccess() && GroupResults[0].Changes == 2);
	TestTrue(TEXT("Trigger rollback isolated"), GroupResults[1].Status == EESQLStatus::Constraint);
	TestTrue(TEXT("Deferred foreign key isolated"), GroupResults[2].Status == EESQLStatus::Constraint);
	TestTrue(TEXT("Affected-row mismatch"), GroupResults[3].Status == EESQLStatus::Refused);
	TestTrue(TEXT("Check constraint isolated"), GroupResults[4].Status == EESQLStatus::Constraint);
	TestTrue(TEXT("Transaction control denied"), GroupResults[5].Status == EESQLStatus::AccessDenied);
	TestTrue(TEXT("Internal table write denied"), GroupResults[6].Status == EESQLStatus::AccessDenied);
	TestTrue(TEXT("Last command committed"), GroupResults[7].IsSuccess());
	TestTrue(TEXT("Transaction closed"), sqlite3_get_autocommit(Db) != 0);
	const FESQLResult Balance = Read(Db, Sql(TEXT("SELECT amount, count(*) AS bought FROM account JOIN purchase ON account.id=owner GROUP BY account.id")), Limits, Cancelled);
	TestTrue(TEXT("Only two debits and two purchases survived"), Balance.IsSuccess() && Balance.Rows.Num() == 1
		&& Balance.Rows[0].Num() == 2 && Balance.Rows[0][0].IntegerValue == 4 && Balance.Rows[0][1].IntegerValue == 2);

	FESQLLimits Small;
	Small.MaxRows = 1;
	const FESQLResult TooMany = Read(Db, Sql(TEXT("SELECT id FROM purchase")), Small, Cancelled);
	TestTrue(TEXT("No partial result on overflow"), TooMany.Status == EESQLStatus::TooManyRows && TooMany.Rows.IsEmpty());
	Small.MaxResultBytes = 12;
	TestTrue(TEXT("Byte cap"), Read(Db, Sql(TEXT("SELECT zeroblob(13)")), Small, Cancelled).Status == EESQLStatus::TooLarge);
	const FESQLStatement LongRead = Sql(TEXT("WITH RECURSIVE seq(n) AS (VALUES(1) UNION ALL SELECT n+1 FROM seq WHERE n<100000000) SELECT sum(n) FROM seq"));
	Small.MaxReadSteps = 100;
	TestTrue(TEXT("Step cap"), Read(Db, LongRead, Small, Cancelled).Status == EESQLStatus::TimedOut);
	Small.MaxReadSteps = MAX_int32;
	Small.ReadTimeoutMs = 1;
	TestTrue(TEXT("Deadline"), Read(Db, LongRead, Small, Cancelled).Status == EESQLStatus::TimedOut);

	// Cancel only once SQLite has started running the statement. No race with a sleep or scheduler.
	sqlite3_trace_v2(Db, SQLITE_TRACE_STMT, [](unsigned, void* Context, void*, void*)
	{
		static_cast<TAtomic<bool>*>(Context)->Store(true);
		return 0;
	}, &Cancelled);
	const FESQLResult Interrupted = Read(Db, LongRead, Limits, Cancelled);
	sqlite3_trace_v2(Db, 0, nullptr, nullptr);
	TestTrue(TEXT("Active read interrupted"), Interrupted.Status == EESQLStatus::Cancelled
		&& Interrupted.SQLiteCode == SQLITE_INTERRUPT && Interrupted.ToEFResult().IsCancelled());
	Cancelled.Store(false);
	TestTrue(TEXT("Connection reusable after cancellation"), Read(Db, Sql(TEXT("SELECT 1")), Limits, Cancelled).IsSuccess());

	// The second bind fails after the first chunk stepped and reset. A retry
	// must see an empty table and preserve the value types and visibility masks.
	FESQLProfile Profile;
	Profile.Role = EESQLRole::Replica;
	Profile.Resident = {{TEXT("parcel"), {}, false}};
	ESQL::FFeed Feed;
	TArray<FESQLTableImage> Images;
	if (!TestTrue(TEXT("Open parcel feed"), Feed.Open(Db, Profile, Images).IsSuccess())) return false;
	const TArray<FESQLValue> First = {FESQLValue::Integer(1), FESQLValue::Null()};
	const TArray<FESQLValue> Second = {FESQLValue::Integer(2), FESQLValue::Text(TEXT("\u03a9"))};
	ESQL::FReplicaBatch Batch;
	Batch.Rows.Add({First, 1});
	Batch.Rows.Add({Second, 3});
	FESQLCommand Insert;
	Insert.Statements.Add(Sql(TEXT("INSERT INTO parcel VALUES(?,?,?)"), 1));
	TArray<FESQLDelta> Changes;
	const auto Apply = [&](int32 MaxValueBytes)
	{
		FESQLLimits Bounds;
		Bounds.MaxValueBytes = MaxValueBytes;
		return WriteGroup(Db, MakeArrayView(&Insert, 1), Bounds, false, &Feed, &Changes, false, MakeArrayView(&Batch, 1));
	};
	const auto Failed = Apply(1);
	TestTrue(TEXT("A late UTF-8 limit failure discards earlier chunk results"), Failed.Num() == 1 &&
		Failed[0].Status == EESQLStatus::TooLarge && Failed[0].Changes == 0 && Changes.IsEmpty());
	const auto Retried = Apply(2);
	const auto Stored = Read(Db, Sql(TEXT("SELECT id,value,esql_shown FROM parcel ORDER BY id")), Limits, Cancelled);
	TestTrue(TEXT("Exactly two rows after retry, with no stale binding"), Retried.Num() == 1 &&
		Retried[0].IsSuccess() && Retried[0].Changes == 2 && Changes.Num() == 2 && Stored.IsSuccess() &&
		Stored.Rows.Num() == 2 && Stored.Rows[0].Num() == 3 && Stored.Rows[1].Num() == 3 &&
		Stored.Rows[0][1].Type == EESQLType::Null && Stored.Rows[0][2] == FESQLValue::Integer(1) &&
		Stored.Rows[1][1] == Second[1] && Stored.Rows[1][2] == FESQLValue::Integer(3));

	// Two rows per step. The first value repeats, then becomes hidden.
	// The second changes storage class twice without changing its numeric value.
	const TArray<TArray<FESQLValue>> Parcels = {
		{FESQLValue::Integer(3), FESQLValue::Integer(7)},
		{FESQLValue::Integer(4), FESQLValue::Integer(8)},
		{FESQLValue::Integer(5), FESQLValue::Integer(7)},
		{FESQLValue::Integer(6), FESQLValue::Real(8.0)},
		{FESQLValue::Integer(7), FESQLValue::Null()},
		{FESQLValue::Integer(8), FESQLValue::Integer(8)}
	};
	Batch.Rows.Reset();
	for (const auto& Parcel : Parcels) Batch.Rows.Add({Parcel, 3});
	Insert.Statements[0] = Sql(TEXT("INSERT INTO parcel VALUES(?,?,?),(?,?,?)"), 2);
	Batch.Rows[4].Shown = 0;
	const auto BadShape = Apply(64);
	TestTrue(TEXT("An inconsistent chunk rolls back earlier steps"), BadShape.Num() == 1 &&
		BadShape[0].Status == EESQLStatus::InvalidArgument && Changes.IsEmpty());
	Batch.Rows[4].Shown = 1;
	const auto Repeated = Apply(64);
	const auto Checked = Read(Db, Sql(TEXT("SELECT value,esql_shown FROM parcel WHERE id>=3 ORDER BY id")), Limits, Cancelled);
	if (!TestTrue(TEXT("All three chunks committed on retry"), Repeated.Num() == 1 && Repeated[0].IsSuccess() &&
		Repeated[0].Changes == Parcels.Num() && Checked.IsSuccess() && Checked.Rows.Num() == Parcels.Num())) return false;
	for (int32 I = 0; I < Parcels.Num(); ++I)
	{
		const auto& Cells = Checked.Rows[I];
		TestTrue(TEXT("Repeated integer, changed type and visibility mask match each slot"), Cells.Num() == 2 &&
			Cells[0].Type == Parcels[I][1].Type && Cells[0] == Parcels[I][1] &&
			Cells[1] == FESQLValue::Integer(int64(Batch.Rows[I].Shown)));
	}
	return true;
}

#endif
