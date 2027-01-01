// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESQLSession.h"
#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLGameplayFoundationTest, "UnrealExtendedSQL.Stress.GameplayFoundation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLGameplayFoundationTest::RunTest(const FString&)
{
	FESQLProfile Profile;
	Profile.Id = TEXT("foundation");
	Profile.InitialSchema = TEXT("CREATE TABLE sample(id INTEGER PRIMARY KEY);INSERT INTO sample VALUES(1),(2);");
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("open"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	auto Drain = [&]()
	{
		const double Until = FPlatformTime::Seconds() + 5;
		while (Session->NumPending() && FPlatformTime::Seconds() < Until)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
	};
	// Keep the query groups small enough to exercise ordinary result budgets.
	for (const TCHAR* Query : {
		TEXT("SELECT power(2,3)+pow(2,2)+sqrt(9)+ceil(1.3)+ceiling(-1.2)+trunc(-1.9)+floor(1.3) AS answer, sqrt(-1) AS invalid, pow(NULL,2) AS missing"),
		TEXT("SELECT abs(-1),avg(1),char(65),coalesce(1,2),concat('a','b'),concat_ws(' ',1,2),count(*),format('%s',1),glob('*','a'),group_concat(1),hex(1),ifnull(1,2),iif(1,2,3),instr('a','a'),length('a'),like('%','b'),likely(1),likelihood(0,0.5),lower('A'),ltrim(' a'),max(1),min(1),nullif(0,1),octet_length('abc')"),
		TEXT("SELECT printf('%s',1),quote(1),replace('a','a','b'),round(1),rtrim(' '),sign(-2),string_agg(1,','),substr('a',1),substring('b',1),sum(1),total(1),trim(' '),typeof(1),unicode('a'),unhex('12'),unlikely(0),upper('a'),zeroblob(1)"),
		TEXT("SELECT json('{}'),json_array(1),json_array_length('[]'),json_error_position('[]'),json_extract('{}','$'),json_group_array(1),json_group_object('a',1),json_insert('{}','$.a',1),json_object('a',1),json_patch('{}','{}'),json_quote(1),json_remove('{}','$.a'),json_replace('{}','$.a',1),json_set('{}','$.a',1),json_type('{}'),json_valid('{}'),'{}'->'$','{}'->>'$'"),
		TEXT("SELECT row_number() OVER(),rank() OVER(),dense_rank() OVER(),percent_rank() OVER(),cume_dist() OVER(),ntile(1) OVER(),lag(1) OVER(),lead(1) OVER(),first_value(1) OVER(),last_value(1) OVER(),nth_value(1,1) OVER()"),
		TEXT("SELECT date(),time(),datetime(),julianday(),unixepoch(),strftime('%s'),timediff('now','now'),current_date,current_time,current_timestamp,random(),randomblob(1),sqlite_version(),sqlite_source_id()") })
	{
		FESQLStatement Read;
		Read.Sql = Query;
		auto Result = MakeShared<FESQLResult>(FESQLResult::Error(EESQLStatus::Failed, TEXT("no callback")));
		Session->Read(Read, [Result](FESQLResult R){ *Result = MoveTemp(R); });
		Drain();
		if (TestTrue(FString(Query) + TEXT(" ") + Result->Message, Result->IsSuccess() && Result->Rows.Num()==1) &&
			Read.Sql.StartsWith(TEXT("SELECT power")))
		{
			TestEqual(TEXT("rounding and powers"), Result->Rows[0][0].RealValue, 16.0);
			TestTrue(TEXT("invalid arguments"), Result->Rows[0][1].Type == EESQLType::Null && Result->Rows[0][2].Type == EESQLType::Null);
		}
	}
	const FString SQL = TEXT("DELETE FROM sample WHERE id >= :n");
	const FString Contract = TEXT(R"({"id":"remove_sample","version":1,"mode":"write","parameters":[{"id":"in_n","name":"n","type":"int64"}],"expect_rows":[{"min":2}],"refused_as":["too_few"]})");
	if (TestTrue(TEXT("minimum row count"), Session->LoadContract(SQL, Contract).IsSuccess()))
	{
		FESQLCommand Preview;
		FESQLNamedCommand Remove;
		Remove.Command = TEXT("remove_sample");
		Remove.Inputs.Add(TEXT("n"), FESQLValue::Integer(1));
		TestTrue(TEXT("bind preview"), Session->BindBatch({Remove}, Preview).IsSuccess());
		Preview.bPreview = true;
		auto Forecast = MakeShared<FESQLResult>();
		Session->Write(MoveTemp(Preview), [Forecast](FESQLResult R){ *Forecast = MoveTemp(R); });
		Drain();
		TestTrue(TEXT("preview has no revision"), Forecast->IsSuccess() && Forecast->Changes == 2 &&
			Forecast->bPreview && Session->GetRevision() == 0);
		for (int32 N : {2,1})
		{
			auto Answer = MakeShared<FESQLResult>();
			Session->WriteNamed(TEXT("remove_sample"), {{TEXT("n"), FESQLValue::Integer(N)}}, [Answer](FESQLResult R){ *Answer=MoveTemp(R); });
			Drain();
			TestTrue(TEXT("short deletion rolls back"), N==2 ? Answer->Status==EESQLStatus::Refused && Answer->Message==TEXT("too_few") : Answer->IsSuccess() && Answer->Changes==2);
		}
	}
	Session->Close();
	return true;
}
#endif
