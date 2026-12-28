// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationViews, "UnrealExtendedSQLGameplay.Simulation.GuestsSeeTheirOwn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationViews::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"desk","capacity":1},{"do":"simulation_resource","resource":"vault","capacity":3,"visible":"host"},
		{"do":"simulation_ticket","ticket":"mine","holder":"gil","costs":{"desk":1},"wait":100,"ttl":100},{"do":"simulation_ticket","ticket":"other","holder":"hal","costs":{"desk":1},"wait":100,"ttl":100,"grant_when":{"ask":"rule_read","key":"secret_plan","is":0}},{"do":"simulation_advance"},
		{"do":"simulation_register","agent":"ann","seed":77,"skill":9},{"do":"simulation_register","agent":"bob","seed":78},{"do":"simulation_schedule","agent":"ann","duration":500,"duty":"sweep"},{"do":"simulation_schedule","agent":"bob","duration":500,"duty":"steal"},
		{"do":"simulation_publish","agent":"ann","revision":0,"viewers":{"gil":"spectator"}},
		{"do":"simulation_scene","scene":"play","roles":{"hero":{"gil":true},"villain":{"hal":true}},"within":900,"on_done":[{"do":"rule_change","key":"secret_reward","amount":9}],
			"program":[{"step":"signal","wait":"ready","within":300,"late":[{"step":"cue","cue":"secret_ending"}]}]},
		{"do":"simulation_production","resource":"tray","action":"open","unit":"part","balance":3,"owner":"gil"},{"do":"simulation_production","resource":"safe","action":"open","unit":"gold","balance":900,"owner":"hal"}]})"));
	T.Settle(0);
	auto Look = [&](const TCHAR* View, const TCHAR* Who) { T.Execute(FString::Printf(TEXT(R"({"do":"%s"})"), View), 10, Who); return Json(*T.Result); };
	const FString Tickets = Look(TEXT("simulation_ticket_view"), TEXT("gil"));
	const FJsonObject* Mine = Obj(*Obj(*T.Result, TEXT("tickets")), TEXT("mine"));
	TestTrue(TEXT("The own ticket with what the holder needs"), Mine && Str(*Mine, TEXT("state")) == TEXT("reserved") && Int(*Mine, TEXT("fence")) == 1 && Int(*Mine, TEXT("until")) == 100 && !Tickets.Contains(TEXT("other")));
	const FString Others = Look(TEXT("simulation_ticket_view"), TEXT("hal"));
	TestTrue(TEXT("No condition and no place in the line"), !Others.Contains(TEXT("secret_plan")) && !Others.Contains(TEXT("sequence")) && !Others.Contains(TEXT("mine")));
	const FString Scene = Look(TEXT("simulation_scene_view"), TEXT("gil"));
	const FJsonObject* Play = Obj(*Obj(*T.Result, TEXT("scenes")), TEXT("play"));
	TestTrue(TEXT("The own role and the open question"), Play && Str(*Play, TEXT("role")) == TEXT("hero") && Obj(*Obj(*Play, TEXT("waits")), TEXT("ready")) && Int(*Obj(*Obj(*Play, TEXT("waits")), TEXT("ready")), TEXT("until")) == 300);
	TestTrue(TEXT("No other name, no later step, no reward"), !Scene.Contains(TEXT("hal")) && !Scene.Contains(TEXT("secret")) && !Scene.Contains(TEXT("villain")));
	const FString Agents = Look(TEXT("simulation_agent_view"), TEXT("gil"));
	TestTrue(TEXT("Only published people, without their secrets"), Agents.Contains(TEXT("ann")) && !Agents.Contains(TEXT("bob")) && !Agents.Contains(TEXT("seed")) && !Agents.Contains(TEXT("77")) && !Agents.Contains(TEXT("skill")));
	const FString Credits = Look(TEXT("simulation_credit_view"), TEXT("gil"));
	TestTrue(TEXT("Only the own stream"), Credits.Contains(TEXT("tray")) && !Credits.Contains(TEXT("safe")) && !Credits.Contains(TEXT("900")));
	// On the way: a member knows the goal and gets no samples, everybody else a point for each full second.
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"gate","capacity":1},{"do":"simulation_register","agent":"cab"},{"do":"simulation_ticket","ticket":"ride","holder":"cab","costs":{"gate":1},"wait":100,"ttl":90000},
		{"do":"simulation_advance"},{"do":"simulation_travel","agent":"cab","ticket":"ride","route_revision":1,"duration":10000,"origin":{"x":0,"y":0,"z":0},"goal":{"x":10000,"y":0,"z":0},"complete":true,"verified":true},
		{"do":"simulation_publish","agent":"cab","revision":0,"everyone":"spectator","viewers":{"gil":"member"}}]})"), 10);
	auto Cab = [&](const TCHAR* Who, int64 At) { T.Execute(TEXT(R"({"do":"simulation_agent_view","agent":"cab"})"), At, Who); return Json(*Obj(*Obj(*T.Result, TEXT("agents")), TEXT("cab"))); };
	TestTrue(TEXT("The member's row stays the same"), Cab(TEXT("gil"), 1500) == Cab(TEXT("gil"), 3999) && Cab(TEXT("gil"), 2000).Contains(TEXT("goal")));
	const FString Seen = Cab(TEXT("zoe"), 1500);
	TestTrue(TEXT("A point per second without the goal"), Seen == Cab(TEXT("zoe"), 1999) && Seen != Cab(TEXT("zoe"), 2000) && Seen.Contains(TEXT("\"x\":990")) && !Seen.Contains(TEXT("goal")));
	TestFalse(TEXT("A stranger sees that nothing is there"), Look(TEXT("simulation_scene_view"), TEXT("zoe")).Contains(TEXT("play")));

	// The same questions inside a plan that the host has built for a guest.
	auto Guest = [&](const TCHAR* Who, const TCHAR* Plan)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world"); R.Issuer = Who; R.Request = TEXT("guest"); R.Now = 10;
		R.Resolve = [Built = Parse(Plan)](const FJsonObject&, const FJsonObject&) -> TSharedPtr<FJsonObject> { return Built; };
		auto Copy = T.State;
		return Evaluate(R, *Parse(Plan), Copy);
	};
	TestTrue(TEXT("Own ticket"), Guest(TEXT("gil"), TEXT(R"({"do":"simulation_read","ticket":"mine"})")).bAccepted);
	TestEqual(TEXT("Not somebody else's"), Guest(TEXT("gil"), TEXT(R"({"do":"simulation_read","ticket":"other"})")).Reason, FString(TEXT("not_visible")));
	TestEqual(TEXT("A hidden place"), Guest(TEXT("gil"), TEXT(R"({"do":"simulation_capacity","resource":"vault"})")).Reason, FString(TEXT("private")));
	TestTrue(TEXT("An open place"), Guest(TEXT("gil"), TEXT(R"({"do":"simulation_capacity","resource":"desk"})")).bAccepted);
	for (const TCHAR* Plan : {TEXT(R"({"do":"simulation_pending"})"), TEXT(R"({"do":"simulation_explain","agent":"ann"})"), TEXT(R"({"do":"simulation_tick"})"), TEXT(R"({"do":"simulation_resolve","kind":"agent","id":"ann"})"),
		TEXT(R"({"do":"simulation_define","kind":"shift","id":"x","spec":{"duty":"x"}})"), TEXT(R"({"do":"simulation_need","agent":"ann","need":"food"})"), TEXT(R"({"do":"simulation_happen","happening":"x"})"),
		TEXT(R"({"do":"simulation_settings","overload":5})"), TEXT(R"({"do":"simulation_wake","agent":"ann"})")})
		TestFalse(FString(TEXT("Host only: ")) + Plan, Guest(TEXT("gil"), Plan).bAccepted);
	TestEqual(TEXT("Nobody takes the credit of somebody else"), Guest(TEXT("gil"), TEXT(R"({"do":"simulation_credit","recipient":"hal","unit":"gold"})")).Reason, FString(TEXT("wrong_holder")));
	return true;
}
#endif
