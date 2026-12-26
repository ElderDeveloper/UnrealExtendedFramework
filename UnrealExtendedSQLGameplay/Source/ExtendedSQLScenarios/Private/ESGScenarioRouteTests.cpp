// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioAuthority.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioTravel, TEXT("UnrealExtendedSQLGameplay.Scenarios.TravelBarrier"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioTravel::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("hold"),TEXT(R"({"do":[
		{"do":"rule_change","key":"ticket","amount":1},
		{"do":"scenario_create","run":"cancel","quote":1,"destination":"shore","load_ms":100,
		 "providers":{"travel":2},"admission":[{"do":"rule_change","key":"fee","amount":1}]},
		{"do":"scenario_join","run":"cancel","participant":"pilot","roster":1,"quote":1,
		 "reserve":[{"do":"rule_change","owner":"alice","key":"ticket","amount":-1}],
		 "release":[{"do":"rule_change","owner":"alice","key":"ticket","amount":1}]},
		{"do":"scenario_ready","run":"cancel","participant":"pilot","roster":2,"quote":1},
		{"do":"scenario_requote","run":"cancel","roster":2,"quote":1}
	]})"));
	const TCHAR* Prepare = TEXT(R"({"do":"scenario_prepare","run":"cancel","roster":2,"quote":2,
		"destination":"shore","elapsed":5000,"sequence":17,"providers":{"travel":2}})");
	SQL.Send(TEXT("consent"),Prepare,0,TEXT("not_ready"));
	SQL.Send(TEXT("new_quote"),TEXT(R"({"do":"scenario_ready","run":"cancel","participant":"pilot","roster":2,"quote":2})"));
	SQL.Send(TEXT("missing"),*FString(Prepare).Replace(TEXT("\"travel\":2"),TEXT("\"travel\":1")),0,TEXT("provider_unavailable"));
	SQL.Send(TEXT("prepare"),Prepare);
	if (!SQL.Reopen()) return false;
	const TCHAR* Release = TEXT(R"({"do":"scenario_start","run":"cancel","roster":2,"generation":1,"destination":"shore","elapsed":5100})");
	SQL.Send(TEXT("early"),*FString(Release).Replace(TEXT("5100"),TEXT("5099")),0,TEXT("still_loading"));
	const auto Cancelled = SQL.Send(TEXT("abort"),Release);
	TestEqual(TEXT("No ready reply still reaches hard deadline"),Str(*Parse(Cancelled.Output),TEXT("state")),FString(TEXT("cancelled")));
	TestTrue(TEXT("No repeated release"),SQL.Send(TEXT("abort"),Release).bReplay);
	TestEqual(TEXT("Hold refunded once"),Int(*Parse(SQL.Send(TEXT("ticket"),TEXT(R"({"do":"rule_read","key":"ticket"})")).Output),TEXT("value")),int64(1));
	TestEqual(TEXT("No entry cost"),Int(*Parse(SQL.Send(TEXT("fee"),TEXT(R"({"do":"rule_read","key":"fee"})")).Output),TEXT("value")),int64(0));
	SQL.Send(TEXT("launch"),TEXT(R"({"do":[
		{"do":"scenario_create","run":"port","seats":2,"quorum":1,"load_ms":100,"first_ms":10,"destination":"dock"},
		{"do":"scenario_join","run":"port","participant":"pilot","roster":1}
	]})"));
	SQL.Send(TEXT("second"),TEXT(R"({"do":[
		{"do":"scenario_join","run":"port","participant":"mate","roster":2},
		{"do":"scenario_ready","run":"port","participant":"mate","roster":3}
	]})"),0,TEXT(""),TEXT("bob"));
	SQL.Send(TEXT("stream"),TEXT(R"({"do":[
		{"do":"scenario_ready","run":"port","participant":"pilot","roster":3},
		{"do":"scenario_prepare","run":"port","roster":3,"destination":"dock","elapsed":40,"sequence":22},
		{"do":"scenario_member","run":"port","action":"disconnect","participant":"pilot","life":1},
		{"do":"scenario_member","run":"port","action":"reconnect","participant":"pilot","life":1}
	]})"));
	const FString Arrive = TEXT(R"({"do":"scenario_arrive","run":"port","participant":"pilot","generation":1,
		"connection":2,"destination":"dock","elapsed":51})");
	SQL.Send(TEXT("old_connection"),*Arrive.Replace(TEXT("\"connection\":2"),TEXT("\"connection\":1")),0,TEXT("stale_arrival"));
	SQL.Send(TEXT("old_destination"),*Arrive.Replace(TEXT("dock"),TEXT("other")),0,TEXT("stale_arrival"));
	SQL.Send(TEXT("old_generation"),*Arrive.Replace(TEXT("\"generation\":1"),TEXT("\"generation\":2")),0,TEXT("stale_arrival"));
	SQL.Send(TEXT("ready"),*Arrive);
	SQL.Send(TEXT("quorum"),TEXT(R"({"do":"scenario_start","run":"port","roster":5,"generation":1,"destination":"dock","elapsed":61})"));
	SQL.Send(TEXT("protected"),TEXT(R"({"do":"scenario_member","run":"port","action":"fall","participant":"mate","life":1})"),0,TEXT("still_loading"));
	const auto Waiting = SQL.Send(TEXT("loading"),TEXT(R"({"do":"scenario_active","run":"port"})"),0,TEXT(""),TEXT("bob"));
	TestFalse(TEXT("No play during arrival"),Bool(*Parse(Waiting.Output),TEXT("value")));
	SQL.Send(TEXT("straggler"),TEXT(R"({"do":"scenario_arrive","run":"port","participant":"mate","generation":1,
		"connection":1,"destination":"dock","elapsed":87,"safe":true,"sequence":30})"),0,TEXT(""),TEXT("bob"));
	const auto Restored = Parse(SQL.Send(TEXT("safe"),TEXT(R"({"do":"scenario_read","run":"port"})"),0,TEXT(""),TEXT("bob")).Output);
	const auto* Member = Obj(*Restored,TEXT("participant"));
	TestTrue(TEXT("Late arrival credited from its safe position"),Member && Int(*Member,TEXT("sequence"))==30 && !Bool(*Member,TEXT("arriving")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioPlan, TEXT("UnrealExtendedSQLGameplay.Scenarios.PhasePlan"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioPlan::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	const TCHAR* Begin = TEXT(R"({"do":[
		{"do":"scenario_create","run":"survey","seed":62,"loops":{"survey":2}},
		{"do":"scenario_join","run":"survey","participant":"pilot","roster":1},
		{"do":"scenario_ready","run":"survey","participant":"pilot","roster":2},
		{"do":"scenario_start","run":"survey","roster":2,"sequence":40}
	]})");
	SQL.Send(TEXT("open"),Begin);
	const FString Phase = TEXT(R"({"do":"scenario_fork","run":"survey","fork":"first","phase":"survey","duration":10,
		"branches":{"north":1,"east":1,"west":2},"required":2,
		"on_success":[{"do":"rule_change","key":"gates","amount":1}],
		"on_failure":[{"do":"rule_change","key":"misses","amount":1}],
		"needs":{"east":{"tags":["any"]},"north":{"tags":["water"]},"west":{"tags":["ore"],"alternate":["old"]}},
		"sites":{"dock":{"tags":["water","any"],"score":9,"cells":["coast"]},"forest":{"tags":["any"]},"ruin":{"tags":["old"]}}})");
	SQL.Send(TEXT("small"),*Phase.Replace(TEXT("\"duration\":10"),TEXT("\"duration\":10,\"checks\":1")),0,TEXT("search_limit"));
	SQL.Send(TEXT("missing"),*Phase.Replace(TEXT("\"old\"]}}}"),TEXT("\"unused\"]}}}")),0,TEXT("no_assignment"));
	const auto Chosen = Parse(SQL.Send(TEXT("first"),*Phase).Output);
	const auto* Branches = Obj(*Chosen,TEXT("branches"));
	if (!TestTrue(TEXT("All branches assigned"),Branches && Obj(*Branches,TEXT("north")) && Obj(*Branches,TEXT("east")) && Obj(*Branches,TEXT("west")))) return false;
	TestTrue(TEXT("Backtracking preserves required site"),Str(*Obj(*Branches,TEXT("north")),TEXT("site"))==TEXT("dock") &&
		Str(*Obj(*Branches,TEXT("east")),TEXT("site"))==TEXT("forest") && Bool(*Obj(*Branches,TEXT("west")),TEXT("alternate")));
	SQL.Send(TEXT("collision"),TEXT(R"({"do":"scenario_fork","run":"survey","fork":"extra","branches":{"only":1},
		"needs":{"only":{}},"sites":{"other":{"cells":["coast"]}}})"),0,TEXT("no_assignment"));
	SQL.Send(TEXT("advance"),TEXT(R"({"do":[
		{"do":"scenario_evidence","run":"survey","fork":"first","branch":"north","attempt":1,"success":true,"cause":41},
		{"do":"scenario_evidence","run":"survey","fork":"first","branch":"west","attempt":1,"success":false,"cause":42}
	]})"),5);
	SQL.Send(TEXT("prior"),TEXT(R"({"do":"scenario_evidence","run":"survey","fork":"first","branch":"west","attempt":1,"success":true,"cause":43})"),6,TEXT("stale_attempt"));
	SQL.Send(TEXT("seal"),TEXT(R"({"do":"scenario_evidence","run":"survey","fork":"first","seal":true,"cause":47})"),10);
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("early_timeout"),TEXT(R"({"do":"scenario_evidence","run":"survey","fork":"first","timeout":true,"drained":46})"),12,TEXT("not_drained"));
	const FString Evidence = TEXT(R"({"do":"scenario_evidence","run":"survey","fork":"first","branch":"east","attempt":1,"success":true,"cause":47})");
	SQL.Send(TEXT("late"),*Evidence.Replace(TEXT("47"),TEXT("48")),13,TEXT("ineligible_evidence"));
	const auto Result = Parse(SQL.Send(TEXT("finish"),*Evidence,15).Output);
	TestEqual(TEXT("Timely cause survives late report"),Str(*Result,TEXT("state")),FString(TEXT("success")));
	TestTrue(TEXT("One committed transition"),SQL.Send(TEXT("finish"),*Evidence,15).bReplay);
	const FString Next = Phase.Replace(TEXT("first"),TEXT("second")).Replace(
		TEXT(R"("forest":{"tags":["any"]},"ruin":{"tags":["old"]})"),
		TEXT(R"("ruin":{"tags":["old"]},"forest":{"tags":["any"]})"));
	const auto Shuffled = Parse(SQL.Send(TEXT("second"),*Next,16).Output);
	TestTrue(TEXT("Same assignment with reordered sites"),Obj(*Shuffled,TEXT("branches")) &&
		Json(*Obj(*Shuffled,TEXT("branches")))==Json(*Branches) && Int(*Shuffled,TEXT("visit"))==2);
	const auto Failure = Parse(SQL.Send(TEXT("impossible"),TEXT(R"({"do":[
		{"do":"scenario_evidence","run":"survey","fork":"second","branch":"north","attempt":1,"success":false,"cause":50},
		{"do":"scenario_evidence","run":"survey","fork":"second","branch":"east","attempt":1,"success":false,"cause":51}
	]})"),17).Output);
	TestEqual(TEXT("Impossible quorum fails immediately"),Str(*Failure,TEXT("state")),FString(TEXT("failed")));
	SQL.Send(TEXT("limit"),*Next.Replace(TEXT("second"),TEXT("third")),18,TEXT("loop_limit"));
	SQL.Send(TEXT("paid"),TEXT(R"({"when":[{"ask":"rule_fact","key":"gates","is":1},{"ask":"rule_fact","key":"misses","is":1}],
		"do":"scenario_read","run":"survey"})"),18);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioSoloTrial, TEXT("UnrealExtendedSQLGameplay.Scenarios.RulesOnlyTrial"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioSoloTrial::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	const FString Open = TEXT(R"({"do":[
		{"do":"scenario_create","run":"trial","trial_ms":100},
		{"do":"scenario_join","run":"trial","participant":"runner","roster":1},
		{"do":"scenario_ready","run":"trial","participant":"runner","roster":2},
		{"do":"scenario_start","run":"trial","roster":2}
	]})");
	const FString Finish = TEXT(R"({"do":"scenario_finish_trial","run":"trial","participant":"runner","life":1,"finish":true})");
	SQL.Send(TEXT("open"),*Open,10);
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("wrong"),*Finish,20,TEXT("not_at_finish"),TEXT("bob"));
	const auto First = Parse(SQL.Send(TEXT("finish"),*Finish,110).Output);
	TestTrue(TEXT("Inclusive finish tick"),Bool(*First,TEXT("success")) && Int(*First,TEXT("elapsed"))==100);
	SQL.Send(TEXT("repeat"),*Finish,111,TEXT("inactive_run"));
	SQL.Send(TEXT("again"),*Open.Replace(TEXT("\"trial\""),TEXT("\"second\"")),120);
	const auto Second = Parse(SQL.Send(TEXT("late"),*Finish.Replace(TEXT("\"trial\""),TEXT("\"second\"")),221).Output);
	TestTrue(TEXT("A different run misses the cutoff"),!Bool(*Second,TEXT("success")) && Int(*Second,TEXT("elapsed"))==101);
	return true;
}
#endif
