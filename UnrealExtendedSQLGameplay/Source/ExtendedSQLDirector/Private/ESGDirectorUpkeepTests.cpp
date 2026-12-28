// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGSQLFixture.h"
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace ESGDirectorTests
{
	struct FRows : ESG::World::FFixture
	{
		explicit FRows(FAutomationTestBase& InTest) : ESG::World::FFixture{InTest} {}
		const FJsonObject* Row(const TCHAR* Family, const FString& Key) const
		{
			const auto* Module = ESG::Obj(*State,TEXT("director"));
			const auto* All = Module ? ESG::Obj(*Module,Family) : nullptr;
			return All ? ESG::Obj(*All,Key) : nullptr;
		}
		int32 Count(const TCHAR* Family) const
		{
			const auto* Module = ESG::Obj(*State,TEXT("director"));
			const auto* All = Module ? ESG::Obj(*Module,Family) : nullptr;
			return All ? All->Values.Num() : 0;
		}
		int64 Source(const FString& Key, const TCHAR* Field) const { return ESG::Int(*Row(TEXT("sources"),Key),Field); }
		/** The events of the last plans, newest last. */
		TArray<const FJsonObject*> Events(const FString& Name) const
		{
			TArray<const FJsonObject*> Out;
			const auto& Rules = *ESG::Obj(*State,TEXT("rules"));
			for (int64 I=1; I<=ESG::Int(Rules,TEXT("seq")); ++I)
				if (const auto* Event = ESG::Obj(*ESG::Obj(Rules,TEXT("history")),LexToString(I)); Event && ESG::Str(*Event,TEXT("event")) == Name) Out.Add(Event);
			return Out;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorAlarmTest, "UnrealExtendedSQLGameplay.Director.EncountersRunByThemselves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorAlarmTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("fair"),TEXT(R"({"do":[{"do":"director_set_capacity","bucket":"room","capacity":9},{"do":"director_set_capacity","bucket":"lane","capacity":1,"permit":true},
		{"do":"director_start","source":"fair","first":1000,"interval":1000,"warning":200,"duration":3500,"actions":{"any":[{"do":"rule_change","key":"fairs","amount":1}]}},
		{"do":"director_start","source":"hunt","event":"slain","threshold":2,"cooldown":500,"actions":{"any":[{"do":"rule_change","key":"hunts","amount":1}]}},
		{"do":"director_acquire_permit","permit":"p","holder":"ada","ttl":700,"costs":{"lane":1}},
		{"do":"director_reserve","source":"hunt","revision":1,"entry":"cave","subject":"bear","kind":"ground","hold_ms":600,"sites":{"den":{"safe":true,"loaded":false}},"costs":{"room":1}}]})"));
	if (!DB.Reopen()) return false;
	const auto Alarm = FESGAlarm::Start(DB.Db.ToSharedRef(),TEXT("test_world"));
	if (!TestTrue(TEXT("Alarm"),Alarm.IsValid())) return false;
	TArray<FString> Stalled;
	Alarm->OnWake.AddLambda([&](const FString& Feature, const FESGResult& Result) { if (!Result.bAccepted) Stalled.Add(Feature + TEXT(" ") + Result.Reason); });
	auto Until = [&](int64 Now, TFunctionRef<bool()> Done)
	{
		DB.Db->SetWorldTimeUs(Now*1000);
		const double End = FPlatformTime::Seconds() + 8;
		while (!Done() && FPlatformTime::Seconds() < End) { DB.Db->Update(); FPlatformProcess::SleepNoStats(.001f); }
		return Done();
	};
	auto Read = [&](const TCHAR* Plan) { return Parse(DB.Send(*FString::Printf(TEXT("read_%s"),*FGuid::NewGuid().ToString(EGuidFormats::DigitsLower)),Plan,DB.Db->GetWorldTimeUs()/1000).Output); };
	TestTrue(TEXT("The hold is the first deadline"),Until(10,[&]{ return Alarm->NextDue() == 600; }));
	TestTrue(TEXT("Then the permit"),Until(650,[&]{ return Alarm->NextDue() == 700; }));
	TestTrue(TEXT("Then the fair"),Until(700,[&]{ return Alarm->NextDue() == 1000; }));
	TestTrue(TEXT("Its warning"),Until(1000,[&]{ return Alarm->NextDue() == 1200; }));
	TestTrue(TEXT("Its opening, then the next one"),Until(1200,[&]{ return Alarm->NextDue() == 2000; }));
	TestEqual(TEXT("One fair"),Int(*Read(TEXT(R"({"do":"rule_read","key":"fairs"})")),TEXT("value")),int64(1));
	// Five kills make two hunts: one at once, the other after the cooldown.
	DB.Send(TEXT("kills"),TEXT(R"({"do":[{"do":"rule_emit","event":"slain","amount":3},{"do":"rule_emit","event":"slain","amount":1},{"do":"rule_emit","event":"noise"}]})"),1300);
	TestTrue(TEXT("The reader wakes at once"),Until(1300,[&]{ return Alarm->NextDue() == 2000; }));
	TestEqual(TEXT("One hunt"),Int(*Read(TEXT(R"({"do":"rule_read","key":"hunts"})")),TEXT("value")),int64(1));
	// A long pause ends in the same place: two more fairs, the stop, and nothing after it.
	TestTrue(TEXT("Everything is over"),Until(60000,[&]{ return Alarm->NextDue() == -1; }));
	TestEqual(TEXT("Three fairs"),Int(*Read(TEXT(R"({"do":"rule_read","key":"fairs"})")),TEXT("value")),int64(3));
	TestEqual(TEXT("The fair is closed"),Str(*Read(TEXT(R"({"do":"director_read","source":"fair"})")),TEXT("state")),FString(TEXT("closed")));
	TestEqual(TEXT("Nothing is held"),Int(*Read(TEXT(R"({"do":"director_load","bucket":"room"})")),TEXT("used")),int64(0));
	TestTrue(TEXT("Nobody stalled ") + FString::Join(Stalled,TEXT(", ")),Stalled.IsEmpty());
	Alarm->Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorLostEvents, "UnrealExtendedSQLGameplay.Director.LostEvents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorLostEvents::RunTest(const FString&)
{
	ESGDirectorTests::FRows T(*this);
	T.Execute(TEXT(R"({"do":[{"do":"director_start","source":"rage","event":"hurt","threshold":2},{"do":"director_start","source":"calm","event":"hurt","threshold":2}]})"));
	T.Execute(TEXT(R"({"do":[{"do":"rule_emit","event":"hurt"},{"do":"rule_emit","event":"hurt"},{"do":"rule_emit","event":"hurt"}]})"),1);
	// An operator has removed a reader that held the scope back.
	auto Rules = ESG::Clone(*ESG::Obj(*T.State,TEXT("rules")));
	ESG::Ensure(*Rules,TEXT("readers")).RemoveField(TEXT("director/rage"));
	T.State->SetObjectField(TEXT("rules"),Rules);
	T.Execute(TEXT(R"({"do":"director_tick"})"),2);
	TestEqual(TEXT("The other reader has counted"),T.Source(TEXT("calm"),TEXT("fires")),int64(1));
	auto Gaps = T.Events(TEXT("encounter_gap"));
	TestTrue(TEXT("The gap is told once"),Gaps.Num() == 1 && ESG::Str(*Gaps[0],TEXT("source")) == TEXT("rage") && ESG::Int(*Gaps[0],TEXT("from")) == 1 && ESG::Int(*Gaps[0],TEXT("to")) == 3 &&
		ESG::Str(*Gaps[0],TEXT("reason")) == TEXT("reader_dropped"));
	TestEqual(TEXT("Nothing of it was counted"),T.Source(TEXT("rage"),TEXT("fires")),int64(0));
	T.Execute(TEXT(R"({"do":[{"do":"rule_emit","event":"hurt"},{"do":"rule_emit","event":"hurt"}]})"),3);
	T.Execute(TEXT(R"({"do":"director_tick"})"),3);
	TestEqual(TEXT("It counts again"),T.Source(TEXT("rage"),TEXT("fires")),int64(1));
	TestEqual(TEXT("without another report"),T.Events(TEXT("encounter_gap")).Num(),1);
	// A damaged file has lost one event in the middle.
	T.Execute(TEXT(R"({"do":[{"do":"rule_emit","event":"hurt"},{"do":"rule_emit","event":"hurt"},{"do":"rule_emit","event":"hurt"}]})"),4);
	Rules = ESG::Clone(*ESG::Obj(*T.State,TEXT("rules")));
	const int64 Lost = ESG::Int(*Rules,TEXT("seq"))-1;
	ESG::Ensure(*Rules,TEXT("history")).RemoveField(LexToString(Lost));
	T.State->SetObjectField(TEXT("rules"),Rules);
	T.Execute(TEXT(R"({"do":"director_tick"})"),5);
	Gaps = T.Events(TEXT("encounter_gap"));
	TestTrue(TEXT("Both readers name the hole"),Gaps.Num() == 3 && ESG::Int(*Gaps[2],TEXT("from")) == Lost && ESG::Int(*Gaps[2],TEXT("to")) == Lost && ESG::Str(*Gaps[2],TEXT("reason")) == TEXT("history_unavailable"));
	TestTrue(TEXT("The events around it count"),T.Source(TEXT("rage"),TEXT("attempts")) == 2 && T.Source(TEXT("calm"),TEXT("missed")) == 1);
	T.Execute(TEXT(R"({"do":"director_tick"})"),6);
	TestTrue(TEXT("Nothing is left to do"),ESG::Int(*T.Result,TEXT("count")) == 0 && ESG::Int(*T.Result,TEXT("next")) == -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorOldRows, "UnrealExtendedSQLGameplay.Director.OldRowsGoOn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorOldRows::RunTest(const FString&)
{
	ESGDirectorTests::FRows T(*this);
	// A world of the last release: decisions inside the source, groups without a frame, no time stamps, one turn for a whole lane.
	T.State = ESG::Parse(TEXT(R"({"director":{
		"sources":{
			"gate":{"definition":{"threshold":2,"seed":4},"lifetime":"durable","session":"one","state":"open","intensity":1000,"started":0,"revision":1,"stream_version":1,"progress":1,"attempts":1,"fires":1,"next":0,
				"decisions":{"door":{"intent":"{\"do\":\"director_trigger\",\"source\":\"gate\",\"session\":\"one\",\"occurrence\":\"door\",\"amount\":3}","attempts":1,"fires":1,"progress":1},
					"timer_1":{"intent":"{}","attempts":1,"fires":0,"progress":0}},
				"warnings":{"fire_1":{"due":0,"fire":"fire_1","context":{"source":"gate","occurrence":"door","amount":3}}}},
			"grove":{"definition":{},"lifetime":"rebuildable","state":"open","intensity":1000,"started":0,"revision":1,"stream_version":1,"spent":{"hill":"oak"}},
			"past":{"definition":{},"lifetime":"durable","state":"closed","intensity":1000,"started":5,"revision":2,"stream_version":1}},
		"entries":{
			"m1":{"entry":"m1","source":"gate","subject":"guard","quantity":1,"participant":"","state":"pending","generation":1,"delivery":1,"revision":1,"fence":1,"destination":"s1","cells":[],"costs":{"room":1},"group":"crew"},
			"m2":{"entry":"m2","source":"gate","subject":"guard","quantity":1,"participant":"","state":"pending","generation":1,"delivery":1,"revision":1,"fence":2,"destination":"s2","cells":[],"costs":{"room":1},"group":"crew"},
			"dead":{"entry":"dead","source":"past","subject":"guard","quantity":1,"participant":"","state":"retired","generation":1,"delivery":1,"revision":1,"destination":"s9","outcome":"slain"}},
		"groups":{"crew":{"m1":"s1","m2":"s2"}},
		"destinations":{"s1":"m1","s2":"m2"},
		"population":{"sequence":2,"buckets":{"room":{"capacity":4,"used":2,"generation":1}},"leases":{"m1":{"holder":"gate","until":9007199254740991,"fence":1,"costs":{"room":1}},"m2":{"holder":"gate","until":9007199254740991,"fence":2,"costs":{"room":1}}}},
		"permits":{"sequence":1,"buckets":{"lane":{"capacity":1,"used":0,"generation":1}},"rotation":{"lane":"ada"}},
		"bindings":{"body":{"generation":3,"entry":"dead"}},
		"outcomes":{"o1":{"issuer":"alice","intent":"{\"do\":\"director_retire\",\"source\":\"past\",\"entry\":\"dead\",\"generation\":1,\"delivery\":1,\"outcome\":\"slain\",\"outcome_id\":\"o1\"}",
			"answer":{"entry":"dead","source":"past","subject":"guard","quantity":1,"participant":"","state":"retired","generation":1,"delivery":1,"revision":1,"destination":"s9","outcome":"slain"}}}}})"));
	T.Execute(TEXT(R"({"do":"rule_open","session":"evening"})"),10);
	TestTrue(TEXT("Nothing had to be repaired"),!T.Result->HasField(TEXT("problems")) || ESG::Arr(*T.Result,TEXT("problems")).IsEmpty());
	const auto* Old = ESG::Obj(*T.Row(TEXT("sources"),TEXT("gate")),TEXT("decisions"));
	TestTrue(TEXT("Only answers that somebody may ask for are kept"),Old && Old->Values.Num() == 1 && Old->HasField(TEXT("door")));
	T.Execute(TEXT(R"({"do":"director_restore","source":"gate","previous":"one","session":"two","revision":1})"),11);
	T.Execute(TEXT(R"({"do":"director_trigger","source":"gate","session":"two","occurrence":"door","amount":3})"),11);
	TestTrue(TEXT("The old decision is found"),ESG::Int(*T.Result,TEXT("fires")) == 1 && ESG::Int(*T.Result,TEXT("progress")) == 1);
	T.Execute(TEXT(R"({"do":"director_trigger","source":"gate","session":"two","occurrence":"door","amount":4})"),11,TEXT("alice"),TEXT("occurrence_conflict"));
	T.Execute(TEXT(R"({"do":"director_reserve","source":"gate","session":"two","revision":2,"fire":"fire_1","entry":"late","subject":"guard","sites":{"s3":{"safe":true}},"costs":{"room":1}})"),12);
	T.Execute(TEXT(R"({"do":"director_confirm_group","source":"gate","session":"two","group":"crew","members":{
		"m1":{"generation":1,"delivery":1,"destination":"s1","safe":true,"binding":"b1"},"m2":{"generation":1,"delivery":1,"destination":"s2","safe":true,"binding":"b2"}}})"),12);
	T.Execute(TEXT(R"({"do":"director_reserve","source":"grove","revision":1,"entry":"seed","subject":"oak","sites":{"hill":{"safe":true}},"costs":{"room":1}})"),13,TEXT("alice"),TEXT("no_safe_destination"));
	T.Execute(TEXT(R"({"do":"director_acquire_permit","lane":"lane","candidates":{"ada":{"permit":"pa","ttl":5,"costs":{"lane":1}},"bo":{"permit":"pb","ttl":5,"costs":{"lane":1}}}})"),13);
	TestEqual(TEXT("ada had the last turn"),ESG::Str(*T.Result,TEXT("holder")),FString(TEXT("bo")));
	T.Execute(TEXT(R"({"do":"director_retire","source":"past","entry":"dead","generation":1,"delivery":1,"outcome":"slain","outcome_id":"o1"})"),13);
	TestEqual(TEXT("The old answer of a retirement"),ESG::Str(*T.Result,TEXT("outcome")),FString(TEXT("slain")));
	// A source of today takes one over. Its reward may name the life that the old row does not have.
	T.Execute(TEXT(R"({"do":[{"do":"director_start","source":"guards","rewards":{"slain":[{"do":"rule_change","key":"@event.life","amount":1}]}},
		{"do":"director_transfer","source":"gate","session":"two","entry":"m1","generation":1,"delivery":1,"receiver":"guards","accepted":true,"costs":{"room":1}}]})"),14);
	T.Execute(TEXT(R"({"do":"director_retire","source":"guards","entry":"m1","generation":2,"delivery":1,"outcome":"slain"})"),14);
	TestTrue(TEXT("The reward has found a life"),ESG::Bool(*T.Result,TEXT("rewarded")) && ESG::Str(*T.Result,TEXT("life")).StartsWith(TEXT("life_")));
	T.Execute(TEXT(R"({"do":"director_retire","source":"gate","session":"two","entry":"m2","generation":1,"delivery":1,"outcome":"slain"})"),14);
	TestTrue(TEXT("The group is over"),T.Row(TEXT("groups"),TEXT("crew"))->HasField(TEXT("closed_at")));
	T.Execute(TEXT(R"({"do":"rule_prune","before":15,"feature":"director"})"),20);
	TestTrue(TEXT("Records without a date leave with what they belonged to"),!T.Row(TEXT("entries"),TEXT("dead")) && !T.Row(TEXT("groups"),TEXT("crew")) && !T.Row(TEXT("bindings"),TEXT("body")) && !T.Row(TEXT("outcomes"),TEXT("o1")));
	TestTrue(TEXT("The waiting one stays"),T.Row(TEXT("entries"),TEXT("late")) && T.Row(TEXT("sources"),TEXT("grove")) && !T.Row(TEXT("sources"),TEXT("past")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorBooks, "UnrealExtendedSQLGameplay.Director.OpeningRepairsCharges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorBooks::RunTest(const FString&)
{
	ESGDirectorTests::FRows T(*this);
	T.Execute(TEXT(R"({"do":[{"do":"director_set_capacity","bucket":"room","capacity":5},{"do":"director_start","source":"gate"},
		{"do":"director_reserve","source":"gate","revision":1,"entry":"a","subject":"guard","sites":{"s1":{"safe":true,"cells":["c1"]}},"costs":{"room":2}},
		{"do":"director_confirm","source":"gate","entry":"a","generation":1,"delivery":1,"destination":"s1","safe":true,"binding":"body"}]})"));
	// Somebody has written to the file: a charge that nobody holds, a lost place, a wrong sum.
	auto Rows = ESG::Clone(*ESG::Obj(*T.State,TEXT("director")));
	auto& Population = ESG::Ensure(*Rows,TEXT("population"));
	ESG::Ensure(ESG::Ensure(Population,TEXT("buckets")),TEXT("room")).SetNumberField(TEXT("used"),5);
	ESG::Ensure(Population,TEXT("leases")).SetObjectField(TEXT("ghost"),ESG::Parse(TEXT(R"({"holder":"gate","until":9007199254740991,"fence":9,"costs":{"room":3}})")));
	ESG::Ensure(*Rows,TEXT("destinations")).RemoveField(TEXT("c1"));
	ESG::Ensure(*Rows,TEXT("destinations")).SetStringField(TEXT("s7"),TEXT("nobody"));
	T.State->SetObjectField(TEXT("director"),Rows);
	T.Execute(TEXT(R"({"do":"rule_open","session":"evening"})"),10);
	const FString Said = ESG::Json(*T.Result);
	TestTrue(TEXT("The host hears what was wrong ") + Said,Said.Contains(TEXT("director/population/ghost")) && Said.Contains(TEXT("director/entries/a/place")) && Said.Contains(TEXT("director/destinations/s7")));
	T.Execute(TEXT(R"({"do":"director_load","bucket":"room"})"),11);
	TestEqual(TEXT("Only what really stands is charged"),ESG::Int(*T.Result,TEXT("used")),int64(2));
	T.Execute(TEXT(R"({"do":"director_reserve","source":"gate","revision":1,"entry":"b","subject":"guard","sites":{"c1":{"safe":true},"s7":{"safe":true}},"costs":{"room":3}})"),11);
	TestEqual(TEXT("The place of the body is taken, the other one is free"),ESG::Str(*T.Result,TEXT("destination")),FString(TEXT("s7")));
	T.Execute(TEXT(R"({"do":"director_retire","source":"gate","entry":"a","generation":1,"delivery":1,"outcome":"slain"})"),12);
	T.Execute(TEXT(R"({"do":"director_load","bucket":"room"})"),12);
	TestEqual(TEXT("The books balance"),ESG::Int(*T.Result,TEXT("used")),int64(3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorManyEntries, "UnrealExtendedSQLGameplay.Director.ManyEntries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorManyEntries::RunTest(const FString&)
{
	// A crowded world: 1,200 bodies that live, and the records of as many that are gone.
	TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
	int32 Step = 0;
	FString Output;
	auto Do = [&](const FString& Plan, int64 At)
	{
		FESGRequest Request;
		Request.Scope = TEXT("test_world");
		Request.Issuer = TEXT("host");
		Request.Request = TEXT("many_") + LexToString(++Step);
		Request.Now = At;
		const FESGResult Result = ESG::Evaluate(Request,*ESG::Parse(Plan),State);
		Output = Result.Output;
		return Result.bAccepted || TestTrue(Plan.Left(200) + TEXT(" ") + Result.Reason,false);
	};
	Do(TEXT(R"({"do":[{"do":"director_set_capacity","bucket":"field","capacity":5000},{"do":"director_start","source":"horde","interval":60000,"seed":1}]})"),0);
	constexpr int32 Bodies = 2400, Page = 40;
	for (int32 First=0; First<Bodies; First+=Page)
	{
		FString Plans;
		for (int32 I=First; I<First+Page; ++I)
		{
			Plans += FString::Printf(TEXT(R"(%s{"do":"director_reserve","source":"horde","revision":1,"entry":"e%d","subject":"wolf","participant":"ada","sites":{"p%d":{"safe":true}},"costs":{"field":1}},
				{"do":"director_confirm","source":"horde","entry":"e%d","generation":1,"delivery":1,"destination":"p%d","safe":true,"binding":"b%d"})"),I>First ? TEXT(",") : TEXT(""),I,I,I,I,I);
			if (I%2) Plans += FString::Printf(TEXT(R"(,{"do":"director_retire","source":"horde","entry":"e%d","generation":1,"delivery":1,"outcome":"slain"})"),I);
		}
		if (!Do(TEXT(R"({"do":[)") + Plans + TEXT("]}"),1)) return false;
	}
	auto Average = [&](const TCHAR* Plan)
	{
		const double Begin = FPlatformTime::Seconds();
		for (int32 I=0; I<20; ++I) Do(Plan,10+I);
		return (FPlatformTime::Seconds()-Begin)*1000/20;
	};
	const double Idle = Average(TEXT(R"({"do":"director_tick"})"));
	TestTrue(TEXT("Nothing is due"),ESG::Int(*ESG::Parse(Output),TEXT("count"),-1) == 0 && ESG::Int(*ESG::Parse(Output),TEXT("next")) == 60000);
	const double Refill = Average(TEXT(R"({"do":"director_plan","source":"horde","bucket":"field","participant":"ada","target":3000,"mix":{"wolf":{"subject":"wolf","weight":1,"cost":1,"cap":2000}}})"));
	TestTrue(TEXT("Every body is counted"),ESG::Int(*ESG::Parse(Output),TEXT("used")) == Bodies/2 && ESG::Str(*ESG::Parse(Output),TEXT("member")) == TEXT("wolf"));
	const double Listed = Average(TEXT(R"({"do":"director_pending","limit":256})"));
	TestEqual(TEXT("A full page"),ESG::Int(*ESG::Parse(Output),TEXT("count")),int64(256));
	AddInfo(FString::Printf(TEXT("With %d live and %d finished entries: tick %.2f ms, plan %.2f ms, a page of 256 entries %.2f ms."),Bodies/2,Bodies/2,Idle,Refill,Listed));
	return true;
}
#endif
