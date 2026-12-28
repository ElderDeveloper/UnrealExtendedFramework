// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"
#include "ESGSimulationProviders.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationPosts, "UnrealExtendedSQLGameplay.Simulation.PostsEndWithTheDuty",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationPosts::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann"},{"do":"simulation_register","agent":"bob"},
		{"do":"simulation_assign_duty","agent":"ann","duty":"serve","post":"desk","duration":10}]})"));
	// The next shift of ann begins much later. The desk is free in between.
	T.Do(TEXT(R"({"do":"simulation_schedule","agent":"ann","due":1000,"duration":10,"duty":"serve","post":"desk"})"), 5);
	T.Refuse(TEXT("post_taken"), TEXT(R"({"do":"simulation_assign_duty","agent":"bob","duty":"serve","post":"desk","duration":20})"), 9);
	T.Do(TEXT(R"({"do":"simulation_assign_duty","agent":"bob","duty":"serve","post":"desk","duration":20})"), 10);
	TestTrue(TEXT("Only one of them claims the desk"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("post")).IsEmpty() && T.Text(TEXT("agents"), TEXT("bob"), TEXT("post")) == TEXT("desk"));
	// Time at the desk is over for bob, so the job board may have him.
	T.Do(TEXT(R"({"do":[{"do":"simulation_offer","job":"crate","duty":"load","duration":5},{"do":"simulation_assign_job","agent":"bob","offers":{"crate":{"revision":1,"reachable":true}}}]})"), 30);
	T.Is(TEXT("Works without the old post"), T.Text(TEXT("agents"), TEXT("bob"), TEXT("post")), TEXT(""));

	// An assigned duty whose post is taken gives way to the routine.
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"cat"},{"do":"simulation_register","agent":"dan"},{"do":"simulation_assign_duty","agent":"cat","duty":"guard","post":"gate","duration":500},
		{"do":"simulation_schedule","agent":"dan","duration":10,"duty":"guard","post":"gate","routine":[{"walk":{"post":"park"}}]}]})"), 40);
	T.Settle(40);
	T.Is(TEXT("Walks instead of waiting"), T.Text(TEXT("agents"), TEXT("dan"), TEXT("duty")), TEXT("walk"));
	T.Do(TEXT(R"({"do":"simulation_explain","agent":"dan"})"), 40);
	TestTrue(TEXT("And the record says why"), Str(*T.Result, TEXT("source")) == TEXT("routine") && Str(*T.Result, TEXT("alternative")) == TEXT("guard") && Str(*T.Result, TEXT("reason")) == TEXT("post_taken"));

	// The example of the guide: a scoped agent, nothing else.
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"driver_7"},{"do":"simulation_assign_duty","agent":"driver_7","duty":"freight_shift"}]})"), 50);
	T.Is(TEXT("Bound without a token"), T.Text(TEXT("agents"), TEXT("driver_7"), TEXT("duty")), TEXT("freight_shift"));
	T.Refuse(TEXT("stale_wake"), TEXT(R"({"do":"simulation_assign_duty","agent":"driver_7","duty":"rest","token":1})"), 60);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationOneThing, "UnrealExtendedSQLGameplay.Simulation.OnePersonOneCommitment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationOneThing::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann","role":"crew"},{"do":"simulation_register","agent":"bob","role":"crew"},{"do":"simulation_register","agent":"old","role":"past"},{"do":"simulation_census","role":"past","target":0},
		{"do":"simulation_offer","job":"crate","duty":"load","duration":100},{"do":"simulation_offer","job":"box","duty":"load","duration":100},
		{"do":"simulation_assign_job","agent":"ann","offers":{"crate":{"revision":1,"reachable":true}}},
		{"do":"simulation_schedule","agent":"bob","duration":10,"duty":"sweep"}]})"));
	T.Settle(0);
	T.Refuse(TEXT("no_cast"), TEXT(R"({"do":"simulation_scene","scene":"one","roles":{"a":{"ann":true}},"deadline":50})"), 1);
	T.Refuse(TEXT("no_cast"), TEXT(R"({"do":"simulation_scene","scene":"one","roles":{"a":{"old":true}},"deadline":50})"), 1);
	T.Do(TEXT(R"({"do":"simulation_scene","scene":"two","roles":{"a":{"bob":true}},"deadline":50})"), 5);
	T.Refuse(TEXT("agent_committed"), TEXT(R"({"do":"simulation_assign_job","agent":"bob","offers":{"box":{"revision":1,"reachable":true}}})"), 6);
	T.Refuse(TEXT("agent_committed"), TEXT(R"({"do":"simulation_assign_duty","agent":"bob","duty":"rest","interrupt":true})"), 6);
	const int64 Before = T.Events(TEXT("activity_changed"));
	T.Settle(49);
	T.Is(TEXT("The schedule sleeps during the scene"), T.Events(TEXT("activity_changed")) - Before, 0);
	T.Settle(75);
	TestTrue(TEXT("And goes on from its end, not from its own old time"), T.Text(TEXT("agents"), TEXT("bob"), TEXT("duty")) == TEXT("sweep") && T.Number(TEXT("agents"), TEXT("bob"), TEXT("logical_at")) == 70);
	// A voice on the radio is another lane.
	T.Do(TEXT(R"({"do":"simulation_scene","scene":"radio","lane":"voice","roles":{"a":{"ann":true}},"deadline":200})"), 80);
	T.Is(TEXT("Ann carries on with the crate"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("job")), TEXT("crate"));
	T.Refuse(TEXT("no_cast"), TEXT(R"({"do":"simulation_scene","scene":"radio_two","lane":"voice","roles":{"a":{"ann":true}},"deadline":200})"), 80);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationHire, "UnrealExtendedSQLGameplay.Simulation.HiresChangeAndLeave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationHire::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann","role":"smith","skill":1,"hired":true},{"do":"simulation_offer","job":"blade","duty":"forge","duration":50,"skill":4},
		{"do":"simulation_resource","resource":"anvil","capacity":1},{"do":"simulation_ticket","ticket":"spot","holder":"ann","costs":{"anvil":1},"wait":100,"ttl":1000},{"do":"simulation_advance"}]})"));
	T.Refuse(TEXT("unqualified"), TEXT(R"({"do":"simulation_assign_job","agent":"ann","offers":{"blade":{"revision":1,"reachable":true}}})"));
	T.Do(TEXT(R"({"do":[{"do":"simulation_agent","agent":"ann","skill":5},{"do":"simulation_assign_job","agent":"ann","offers":{"blade":{"revision":1,"reachable":true}}}]})"));
	T.Do(TEXT(R"({"do":"simulation_census","role":"smith","target":0})"), 10);
	T.Is(TEXT("A hire stays"), Int(*T.Result, TEXT("count")), 1);
	T.Do(TEXT(R"({"do":"simulation_agent","agent":"ann","retire":true})"), 20);
	TestTrue(TEXT("The dismissed smith gives everything back"), T.Text(TEXT("jobs"), TEXT("blade"), TEXT("state")) == TEXT("offered") && T.Number(TEXT("jobs"), TEXT("blade"), TEXT("remaining")) == 30 &&
		T.Text(TEXT("tickets"), TEXT("spot"), TEXT("state")) == TEXT("released") && T.Count(TEXT("agents")) == 0);
	T.Refuse(TEXT("invalid_agent"), TEXT(R"({"do":"simulation_register","agent":"ann","role":"smith"})"), 21);
	T.Do(TEXT(R"({"do":"simulation_census","role":"smith","target":2,"pool":{"ann":{},"new":{"skill":2},"odd":{"when":{"ask":"rule_world","name":"x","version":1,"target":"y","is":1}},"best":{"preference":5}}})"), 21);
	const FJsonObject* Rejected = Obj(*T.Result, TEXT("rejected"));
	TestTrue(TEXT("One stale and one unanswered candidate do not stop the others"), Int(*T.Result, TEXT("count")) == 2 && Int(*T.Result, TEXT("added")) == 2 && Rejected && Str(*Rejected, TEXT("ann")) == TEXT("old_generation"));
	TestTrue(TEXT("The preferred one came first"), T.Number(TEXT("agents"), TEXT("best"), TEXT("generation")) == 1);
	T.Do(TEXT(R"({"do":"simulation_register","agent":"ann","generation":2,"role":"smith","skill":5})"), 22);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationNeeds, "UnrealExtendedSQLGameplay.Simulation.NeedsReachThresholds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationNeeds::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[
		{"do":"simulation_define","kind":"activity","id":"dig","spec":{"duration":10000,"needs":{"tired":3}}},
		{"do":"simulation_define","kind":"activity","id":"sleep","spec":{"duration":10000,"needs":{"tired":-7}}},
		{"do":"simulation_define","kind":"profile","id":"miner","spec":{"role":"miner","needs":{"tired":{"max":100,"rate":1,"per":10,"high":90,"low":0,"interrupt":true}},
			"schedule":{"duration":10000,"shifts":[{"duty":"sleep","priority":5,"when":{"ask":"simulation_need_value","agent":"max","need":"tired","at_least":90}}],"duty":"dig"}}},
		{"do":"simulation_register","agent":"max","profile":"miner"}]})"));
	T.Settle(0);
	T.Is(TEXT("Begins to dig"), T.Text(TEXT("agents"), TEXT("max"), TEXT("duty")), TEXT("dig"));
	T.Do(TEXT(R"({"do":"simulation_need_value","agent":"max","need":"tired"})"), 105);
	TestTrue(TEXT("Three units in ten ticks, whole units only"), Int(*T.Result, TEXT("value")) == 31 && Int(*T.Result, TEXT("due")) == 300);
	// Asked once or a thousand times, the threshold comes at the same tick.
	T.Settle(299);
	T.Is(TEXT("Still digging"), T.Text(TEXT("agents"), TEXT("max"), TEXT("duty")), TEXT("dig"));
	T.Settle(2000);
	T.Is(TEXT("Reached twice"), T.Events(TEXT("simulation_need_reached")) >= 2, true);
	const FJsonObject& Log = *Obj(*Obj(*T.State, TEXT("rules")), TEXT("history"));
	TArray<int64> Ticks;
	for (int64 Seq = 1; Seq <= Int(*Obj(*T.State, TEXT("rules")), TEXT("seq")); ++Seq)
		if (const FJsonObject* E = Obj(Log, LexToString(Seq)); E && Str(*E, TEXT("event")) == TEXT("simulation_need_reached")) Ticks.Add(Int(*E, TEXT("at")));
	// Up 3 per 10 ticks from 0 to 90, then down 7 per 10 ticks. It reads 0 as soon as it is below 1: 89.0 / 0.7 = 128 ticks.
	TestTrue(TEXT("Exact ticks"), Ticks.Num() >= 3 && Ticks[0] == 300 && Ticks[1] == 428);
	// Two thresholds that overlap would report each other without an end.
	T.Refuse(TEXT("bad_need"), TEXT(R"({"do":"simulation_need","agent":"max","need":"thirst","value":15,"high":10,"low":20})"), 2000);
	T.Do(TEXT(R"({"do":"simulation_need","agent":"max","need":"thirst","value":15,"high":20,"low":10})"), 2000);
	T.Refuse(TEXT("bad_need"), TEXT(R"({"do":"simulation_need","agent":"max","need":"thirst","high":5})"), 2000);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationHours, "UnrealExtendedSQLGameplay.Simulation.DailyHoursAndMissedDays",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationHours::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	// A day has 100 ticks. The shop is open from 20 to 60 on every day.
	T.Do(TEXT(R"({"do":[{"do":"simulation_define","kind":"shift","id":"open_hours","spec":{"duty":"serve","post":"counter","from":20,"until":60,"every":100}},
		{"do":"simulation_register","agent":"ann"},{"do":"simulation_schedule","agent":"ann","duration":1000,"shifts":["open_hours"],"duty":"home"},
		{"do":"simulation_publish","agent":"ann","revision":0,"everyone":"spectator","schedule":true}]})"));
	T.Settle(10);
	T.Is(TEXT("At home before"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), TEXT("home"));
	T.Settle(25);
	T.Is(TEXT("Open"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), TEXT("serve"));
	T.Settle(330);
	TestTrue(TEXT("The same hours on the fourth day"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")) == TEXT("serve") && T.Number(TEXT("agents"), TEXT("ann"), TEXT("due")) == 360);
	T.Execute(TEXT(R"({"do":"simulation_agent_view"})"), 370, TEXT("guest"));
	const FJsonObject* Ann = Obj(*Obj(*T.Result, TEXT("agents")), TEXT("ann"));
	TestTrue(TEXT("Everybody may know the hours"), Ann && Arr(*Ann, TEXT("hours")).Num() == 1 && Int(*Arr(*Ann, TEXT("hours"))[0]->AsObject(), TEXT("from")) == 420);

	// A town that nobody watched for a day does not live through every step again.
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"bob"},{"do":"simulation_schedule","agent":"bob","duration":10,"missed":"latest","duty":"stroll"}]})"), 400);
	const int64 Before = T.Events(TEXT("activity_changed"));
	T.Do(TEXT(R"({"do":"simulation_dispatch","limit":1})"), 8405);
	T.Do(TEXT(R"({"do":"simulation_read","agent":"bob"})"), 8405);
	TestTrue(TEXT("One decision at the last tick that would have been due"), T.Number(TEXT("agents"), TEXT("bob"), TEXT("logical_at")) == 8400 || T.Text(TEXT("agents"), TEXT("bob"), TEXT("duty")) != TEXT("stroll"));
	T.Settle(8405);
	TestTrue(TEXT("Bob needed one"), T.Number(TEXT("agents"), TEXT("bob"), TEXT("ordinal")) == 1 && T.Number(TEXT("agents"), TEXT("bob"), TEXT("due")) == 8410);
	TestTrue(TEXT("Ann kept her days"), T.Number(TEXT("agents"), TEXT("ann"), TEXT("due")) > 8405 && T.Events(TEXT("activity_changed")) > Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationInterest, "UnrealExtendedSQLGameplay.Simulation.ChangesWakeTheRightAgent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationInterest::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"guard"},{"do":"simulation_register","agent":"cook"},
		{"do":"simulation_schedule","agent":"guard","duration":1000,"shifts":[{"duty":"alarm","priority":2,"when":{"ask":"rule_read","key":"fire","is":1}}],"duty":"watch",
			"wake_on":[{"event":"fact_changed","filter":{"owner":"alice","key":"fire"},"interrupt":true}]},
		{"do":"simulation_schedule","agent":"cook","duration":1000,"shifts":[{"duty":"alarm","priority":2,"when":{"ask":"rule_read","key":"fire","is":1}}],"duty":"cook"}]})"));
	T.Settle(0);
	T.Do(TEXT(R"({"do":[{"do":"rule_fact","key":"smoke","value":1},{"do":"rule_fact","key":"fire","value":1}]})"), 100);
	T.Do(TEXT(R"({"do":"rule_wake","limit":8})"), 101);
	T.Settle(101);
	TestTrue(TEXT("The guard reacts at once, the cook at the next decision"), T.Text(TEXT("agents"), TEXT("guard"), TEXT("duty")) == TEXT("alarm") && T.Text(TEXT("agents"), TEXT("cook"), TEXT("duty")) == TEXT("cook"));
	T.Is(TEXT("One decision for one cause"), T.Number(TEXT("agents"), TEXT("guard"), TEXT("ordinal")), 2);
	T.Do(TEXT(R"({"do":"simulation_explain","agent":"guard"})"), 101);
	TestTrue(TEXT("The cause is on record"), Arr(*T.Result, TEXT("causes")).Num() == 1);
	// A new schedule no longer listens to the old changes.
	T.Do(TEXT(R"({"do":"simulation_schedule","agent":"guard","due":5000,"duration":1000,"duty":"watch","interrupt":true})"), 200);
	T.Do(TEXT(R"({"do":"rule_fact","key":"fire","value":0})"), 210);
	T.Do(TEXT(R"({"do":"rule_wake","limit":8})"), 211);
	T.Settle(211);
	T.Is(TEXT("Not woken"), T.Number(TEXT("agents"), TEXT("guard"), TEXT("due")), 5000);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationDefinitionsTest, "UnrealExtendedSQLGameplay.Simulation.DefinitionsKeepTheirVersion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationDefinitionsTest::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	const TCHAR* First = TEXT(R"({"do":"simulation_define","kind":"routine","id":"day","spec":{"step_ids":["work","break"],"steps":[{"move_old":{}},{"rest":{}}]}})");
	T.Do(First);
	T.Do(First);
	TestFalse(TEXT("The same content again is no change"), Bool(*T.Result, TEXT("changed")));
	T.Refuse(TEXT("definition_changed"), TEXT(R"({"do":"simulation_define","kind":"routine","id":"day","spec":{"steps":[{"rest":{}}]}})"));
	T.Refuse(TEXT("bad_duty"), TEXT(R"({"do":"simulation_define","kind":"routine","id":"bad","spec":{"steps":[{"rest":{"weigth":1}}]}})"));
	T.Refuse(TEXT("unknown_definition"), TEXT(R"({"do":"simulation_define","kind":"profile","id":"bad","spec":{"schedule":{"duration":1,"routine":"missing"}}})"));
	T.Refuse(TEXT("missing_handler_item_lost"), TEXT(R"({"do":"simulation_define","kind":"job","id":"bad","spec":{"duty":"x","duration":5,"actions":[{"do":"item_lost"}]}})"));
	T.Refuse(TEXT("missing_provider"), TEXT(R"({"do":"simulation_define","kind":"job","id":"bad","spec":{"duty":"x","duration":5,"path":"nobody"}})"));
	T.Do(TEXT(R"({"do":[{"do":"simulation_define","kind":"profile","id":"porter","spec":{"role":"porter","skill":3,"schedule":{"duration":10,"routine":"day"}}},
		{"do":"simulation_register","agent":"ann","profile":"porter"}]})"));
	T.Settle(0);
	TestTrue(TEXT("Profile, routine and schedule in one step"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")) == TEXT("move_old") && T.Number(TEXT("agents"), TEXT("ann"), TEXT("skill")) == 3);
	T.Do(TEXT(R"({"do":[{"do":"simulation_define","kind":"routine","id":"day","version":2,"spec":{"step_ids":["wash","work","break"],"steps":[{"wash":{}},{"carry":{}},{"rest":{}}]}},
		{"do":"simulation_define","kind":"profile","id":"porter","version":2,"spec":{"role":"porter","schedule":{"duration":10,"routine":"day"}},"rename":{"move_old":"carry"}}]})"), 5);
	T.Settle(10);
	T.Is(TEXT("Bound to the version that it began with"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), TEXT("rest"));
	T.Settle(20);
	T.Is(TEXT("Still the old routine"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), TEXT("move_old"));
	T.Do(TEXT(R"({"do":"simulation_upgrade","agent":"ann"})"), 21);
	TestTrue(TEXT("The running duty has its new name"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")) == TEXT("carry") && T.Number(TEXT("agents"), TEXT("ann"), TEXT("version")) == 2);
	T.Settle(30);
	T.Is(TEXT("The next step keeps its identity"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), TEXT("rest"));
	T.Settle(40);
	T.Is(TEXT("Then the new step"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), TEXT("wash"));
	T.Is(TEXT("Nobody needs the first version any more"), T.Family(TEXT("definitions"))->HasField(TEXT("routine|day|1")), true);
	T.Do(TEXT(R"({"do":"simulation_define","kind":"routine","id":"day","version":3,"spec":{"steps":[{"rest":{}}]}})"), 41);
	TestFalse(TEXT("And it leaves with the next one"), T.Family(TEXT("definitions"))->HasField(TEXT("routine|day|1")));
	// Open offers take a new name of a duty without anybody holding them.
	T.Do(TEXT(R"({"do":[{"do":"simulation_offer","job":"old","duty":"move_old","duration":5},{"do":"simulation_upgrade","jobs":true,"rename":{"move_old":"carry"}}]})"), 42);
	T.Is(TEXT("Renamed offer"), T.Text(TEXT("jobs"), TEXT("old"), TEXT("duty")), TEXT("carry"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationProvidersTest, "UnrealExtendedSQLGameplay.Simulation.ProvidersDecide",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationProvidersTest::RunTest(const FString&)
{
	using namespace ESG;
	// The way to the mill is short, the way to the mine long, and nobody knows where the ruin is.
	FESGSimulationProvider Way, Taste;
	Way.Answer = [](const FESGContext&, const FJsonObject& Q) -> TOptional<int64>
	{
		const FString Job = Str(Q, TEXT("job"));
		if (Job == TEXT("ruin")) return {};
		return Job == TEXT("mill") ? 10 : 9000;
	};
	Taste.Version = 3;
	Taste.Answer = [](const FESGContext&, const FJsonObject& Q) -> TOptional<int64> { return Str(Q, TEXT("choice")) == TEXT("fish") ? 7 : 0; };
	if (!TestTrue(TEXT("Register"), Simulation::RegisterProvider(TEXT("test_way"), Way) && Simulation::RegisterProvider(TEXT("test_taste"), Taste))) return false;
	ON_SCOPE_EXIT
	{
		Simulation::UnregisterProvider(TEXT("test_way"));
		Simulation::UnregisterProvider(TEXT("test_taste"));
	};
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann","order":["jobs","routine"]},
		{"do":"simulation_offer","job":"mine","duty":"dig","duration":10,"priority":1,"path":"test_way","auto":true},{"do":"simulation_offer","job":"mill","duty":"grind","duration":10,"priority":1,"path":"test_way","auto":true},
		{"do":"simulation_offer","job":"ruin","duty":"search","duration":10,"priority":9,"path":"test_way","auto":true},
		{"do":"simulation_schedule","agent":"ann","duration":50,"routine":[{"fish":{"utility":"test_taste"},"swim":{"utility":"test_taste"}}]}]})"));
	T.Settle(0);
	T.Do(TEXT(R"({"do":"simulation_explain","agent":"ann"})"));
	TestTrue(TEXT("The near one of two equal jobs"), Str(*T.Result, TEXT("job")) == TEXT("mill") && Int(*T.Result, TEXT("score")) == 999990 && Str(*T.Result, TEXT("alternative")) == TEXT("ruin") &&
		Str(*T.Result, TEXT("reason")) == TEXT("unknown"));
	T.Settle(10);
	T.Is(TEXT("Then the far one"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), TEXT("dig"));
	T.Settle(20);
	T.Do(TEXT(R"({"do":"simulation_explain","agent":"ann"})"), 20);
	TestTrue(TEXT("Then what she likes, with the version of the judgement"), Str(*T.Result, TEXT("value")) == TEXT("fish") && Int(*T.Result, TEXT("utility")) == 3);
	return true;
}
#endif
