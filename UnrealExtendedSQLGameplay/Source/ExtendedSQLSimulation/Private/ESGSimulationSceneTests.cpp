// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationCasting, "UnrealExtendedSQLGameplay.Simulation.EveryPossibleCastIsFound",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationCasting::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	// Fifteen guards and a leader who can only be one of the thirty people that every guard could be.
	FString Everybody;
	for (int32 I = 0; I < 30; ++I) Everybody += FString::Printf(TEXT("%s\"p%02d\":true"), I ? TEXT(",") : TEXT(""), I);
	FString Roles;
	for (int32 I = 0; I < 15; ++I) Roles += FString::Printf(TEXT("\"guard_%02d\":{%s},"), I, *Everybody);
	T.Do(FString::Printf(TEXT(R"({"do":"simulation_scene","scene":"watch","deadline":50,"roles":{%s"leader":{"p00":true}}})"), *Roles));
	const FJsonObject& Cast = *Obj(*T.Result, TEXT("cast"));
	TSet<FString> People;
	for (const auto& Pair : Cast.Values) People.Add(Pair.Value->AsString());
	TestTrue(TEXT("Sixteen different people, the leader among them"), People.Num() == 16 && Str(Cast, TEXT("leader")) == TEXT("p00") && Str(Cast, TEXT("guard_00")) == TEXT("p01"));

	// Eight roles and seven people. That is impossible, however long somebody searches.
	FString Few, Eight;
	for (int32 I = 0; I < 7; ++I) Few += FString::Printf(TEXT("%s\"q%d\":true"), I ? TEXT(",") : TEXT(""), I);
	for (int32 I = 0; I < 8; ++I) Eight += FString::Printf(TEXT("%s\"r%d\":{%s}"), I ? TEXT(",") : TEXT(""), I, *Few);
	T.Refuse(TEXT("no_cast"), FString::Printf(TEXT(R"({"do":"simulation_scene","scene":"few","deadline":50,"roles":{%s}})"), *Eight));
	FString Crowd;
	for (int32 I = 0; I < 65; ++I) Crowd += FString::Printf(TEXT("%s\"c%d\":true"), I ? TEXT(",") : TEXT(""), I);
	T.Refuse(TEXT("too_many_candidates"), FString::Printf(TEXT(R"({"do":"simulation_scene","scene":"big","deadline":50,"roles":{"a":{%s}}})"), *Crowd));
	T.Refuse(TEXT("invalid_candidate"), TEXT(R"({"do":"simulation_scene","scene":"odd","deadline":50,"roles":{"a":{"ann":"yes"}}})"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationSceneEnds, "UnrealExtendedSQLGameplay.Simulation.ScenesEndByThemselves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationSceneEnds::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"gate","capacity":1},
		{"do":"simulation_scene","scene":"depart","roles":{"driver":{"ann":true}},"deadline":100,"on_timeout":[{"do":"rule_change","key":"late","amount":1}],
			"reserve":[{"do":"simulation_ticket","ticket":"lane","holder":"ann","costs":{"gate":1},"wait":50,"ttl":500},{"do":"simulation_advance"}]}]})"));
	T.Settle(99);
	T.Is(TEXT("Open until the deadline"), T.Text(TEXT("scenes"), TEXT("depart"), TEXT("state")), TEXT("open"));
	T.Settle(1000);
	TestTrue(TEXT("Ended once, with its step and its place"), T.Text(TEXT("scenes"), TEXT("depart"), TEXT("state")) == TEXT("timeout") && T.Fact(TEXT("late")) == 1 &&
		T.Text(TEXT("tickets"), TEXT("lane"), TEXT("state")) == TEXT("released"));
	T.Refuse(TEXT("stale_wait"), TEXT(R"({"do":"simulation_signal","scene":"depart","generation":1,"role":"driver","member":"ann"})"), 1000);
	// The place of a scene is taken away. The scene ends with it and lets its people go.
	T.Do(TEXT(R"({"do":"simulation_scene","scene":"again","roles":{"driver":{"ann":true}},"deadline":9000,
		"reserve":[{"do":"simulation_ticket","ticket":"lane_two","holder":"ann","costs":{"gate":1},"wait":50,"ttl":5000},{"do":"simulation_advance"}]})"), 1001);
	T.Do(TEXT(R"({"do":"simulation_resource","resource":"gate","capacity":1,"generation":2})"), 1010);
	TestTrue(TEXT("Cancelled with a reason"), T.Text(TEXT("scenes"), TEXT("again"), TEXT("state")) == TEXT("cancelled") && T.Text(TEXT("scenes"), TEXT("again"), TEXT("reason")) == TEXT("place_lost"));
	T.Do(TEXT(R"({"do":"simulation_scene","scene":"free","roles":{"driver":{"ann":true}},"deadline":9000})"), 1011);
	// Somebody leaves for good in the middle of a scene.
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"bob"},{"do":"simulation_scene","scene":"duo","roles":{"a":{"bob":true},"b":{"eve":true}},"deadline":9000},{"do":"simulation_agent","agent":"bob","retire":true}]})"), 1012);
	T.Refuse(TEXT("interrupted"), TEXT(R"({"do":"simulation_signal","scene":"duo","role":"a","member":"bob"})"), 1013);
	T.Do(TEXT(R"({"do":[{"do":"simulation_signal","scene":"duo","role":"a","member":"bob","replacement":"dan","eligible":true},{"do":"simulation_signal","scene":"duo","role":"b","member":"eve"},
		{"do":"simulation_signal","scene":"duo","role":"a","member":"dan"}]})"), 1014);
	T.Is(TEXT("The replacement finishes it"), T.Text(TEXT("scenes"), TEXT("duo"), TEXT("state")), TEXT("answered"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationProgramTest, "UnrealExtendedSQLGameplay.Simulation.SceneProgram",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationProgramTest::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	// A driver walks to the platform while the dispatcher talks and gives the signal.
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"cab","capacity":1},{"do":"simulation_register","agent":"ada"},{"do":"simulation_register","agent":"zoe"},{"do":"simulation_register","agent":"eve"},
		{"do":"simulation_agent","agent":"ada","position":{"x":0,"y":0,"z":0}},{"do":"simulation_agent","agent":"zoe","position":{"x":500,"y":0,"z":0}},
		{"do":"simulation_define","kind":"scene","id":"departure","spec":{"needs":["driver","dispatcher"],"on_done":[{"do":"rule_change","key":"departures","amount":1}],"program":[
			{"step":"cue","cue":"bell","for":50},
			{"step":"parallel","branches":[
				[{"step":"travel","role":"driver","goal":{"x":100,"y":0,"z":0},"duration":200,"costs":{"cab":1},"wait":1000,"ttl":4000}],
				[{"step":"line","role":"dispatcher","line":"rain_warning","when":{"ask":"rule_read","key":"rain","is":1},"for":500},{"step":"line","role":"dispatcher","line":"all_aboard","for":100},
				 {"step":"signal","wait":"ready","roles":["dispatcher"],"within":300,"late":[{"step":"cue","cue":"hurry"}]}]]},
			{"step":"choose","when":{"ask":"rule_read","key":"freight","is":1},"then":[{"step":"work","role":"driver","duty":"load","for":80}],"else":[{"step":"wait","for":10}]}]}},
		{"do":"simulation_scene","scene":"five_past","use":"departure","roles":{"driver":{"ada":true},"dispatcher":{"eve":true}},"within":5000}]})"));
	T.Settle(50);
	TestTrue(TEXT("On the way after the bell"), T.Text(TEXT("agents"), TEXT("ada"), TEXT("duty")) == TEXT("travelling") && T.Number(TEXT("agents"), TEXT("ada"), TEXT("due")) == 250);
	T.Restart();
	T.Settle(100);
	T.Refuse(TEXT("stale_wait"), TEXT(R"({"do":"simulation_signal","scene":"five_past","generation":1,"role":"dispatcher","member":"eve","wait":"ready"})"), 149);
	T.Settle(150);
	// The driver falls ill half way. The signal of the dispatcher stays valid.
	T.Do(TEXT(R"({"do":"simulation_signal","scene":"five_past","generation":1,"role":"dispatcher","member":"eve"})"), 151);
	T.Do(TEXT(R"({"do":"simulation_signal","scene":"five_past","generation":1,"role":"driver","member":"ada","replacement":"zoe","eligible":true})"), 160);
	TestTrue(TEXT("The first driver is free where she stopped"), T.Text(TEXT("agents"), TEXT("ada"), TEXT("duty")) == TEXT("idle") && Int(*Obj(T.Row(TEXT("agents"), TEXT("ada")), TEXT("position")), TEXT("x")) == 55);
	T.Refuse(TEXT("not_cast"), TEXT(R"({"do":"simulation_signal","scene":"five_past","generation":2,"role":"driver","member":"ada"})"), 161);
	T.Settle(160);
	TestTrue(TEXT("The second one starts at her own place"), T.Text(TEXT("agents"), TEXT("zoe"), TEXT("duty")) == TEXT("travelling") && T.Number(TEXT("agents"), TEXT("zoe"), TEXT("due")) == 360);
	T.Do(TEXT(R"({"do":"rule_fact","key":"freight","value":1})"), 170);
	T.Settle(5000);
	TestTrue(TEXT("Loaded and departed once"), T.Text(TEXT("scenes"), TEXT("five_past"), TEXT("state")) == TEXT("answered") && T.Fact(TEXT("departures")) == 1);
	const FJsonObject& Log = *Obj(*Obj(*T.State, TEXT("rules")), TEXT("history"));
	TArray<FString> Story;
	for (int64 Seq = 1; Seq <= Int(*Obj(*T.State, TEXT("rules")), TEXT("seq")); ++Seq)
	{
		const FJsonObject& E = *Obj(Log, LexToString(Seq));
		const FString Name = Str(E, TEXT("event"));
		if (Name == TEXT("simulation_scene_cue")) Story.Add(FString::Printf(TEXT("%s@%lld"), *Str(E, TEXT("cue"), Str(E, TEXT("line"))), Int(E, TEXT("at"))));
		if (Name == TEXT("scene_resolved")) Story.Add(FString::Printf(TEXT("%s@%lld"), *Str(E, TEXT("state")), Int(E, TEXT("at"))));
	}
	TestEqual(TEXT("The story in its times"), FString::Join(Story, TEXT(" ")), FString(TEXT("bell@0 all_aboard@50 answered@440")));

	// Nobody signals. The late steps run instead, and a wait without them ends the scene.
	T.Do(TEXT(R"({"do":[{"do":"simulation_scene","scene":"slow","roles":{"a":{"dan":true}},"within":5000,"program":[
			{"step":"signal","wait":"go","within":100,"late":[{"step":"act","actions":[{"do":"rule_change","key":"hurried","amount":1}]}]},{"step":"signal","wait":"stop","within":100}]}]})"), 6000);
	T.Settle(7000);
	TestTrue(TEXT("Late once, then over"), T.Fact(TEXT("hurried")) == 1 && T.Text(TEXT("scenes"), TEXT("slow"), TEXT("state")) == TEXT("timeout") && T.Number(TEXT("scenes"), TEXT("slow"), TEXT("closed_at")) == 6200);
	// A step that is refused stops only its own scene.
	T.Do(TEXT(R"({"do":[{"do":"simulation_scene","scene":"broke","roles":{"a":{"dan":true}},"within":900000,"program":[{"step":"wait","for":10},{"step":"act","actions":[{"do":"rule_change","key":"purse","amount":-5}]}]},
		{"do":"simulation_scene","scene":"fine","roles":{"a":{"fay":true}},"within":5000,"program":[{"step":"wait","for":20}]}]})"), 8000);
	T.Settle(8100);
	TestTrue(TEXT("The other one ended"), T.Text(TEXT("scenes"), TEXT("fine"), TEXT("state")) == TEXT("answered") && T.Text(TEXT("scenes"), TEXT("broke"), TEXT("stalled")) == TEXT("insufficient"));
	T.Do(TEXT(R"({"do":"rule_fact","key":"purse","value":7})"), 8200);
	T.Settle(12000);
	TestTrue(TEXT("Paid once as soon as there is money"), T.Text(TEXT("scenes"), TEXT("broke"), TEXT("state")) == TEXT("answered") && T.Fact(TEXT("purse")) == 2);
	T.Refuse(TEXT("invalid_scene"), TEXT(R"({"do":"simulation_scene","scene":"bad","roles":{"a":{"gus":true}},"within":50,"program":[{"step":"dance"}]})"), 12000);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationHappeningTest, "UnrealExtendedSQLGameplay.Simulation.HappeningsStartScenes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationHappeningTest::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann","role":"singer"},{"do":"simulation_register","agent":"bob","role":"guard"},{"do":"simulation_register","agent":"cat","role":"guard"},
		{"do":"simulation_define","kind":"scene","id":"song","spec":{"program":[{"step":"line","role":"singer","line":"ballad","for":100}]}},
		{"do":"simulation_define","kind":"scene","id":"parade","spec":{"program":[{"step":"wait","for":50}]}},
		{"do":"simulation_define","kind":"scene","id":"chase","spec":{"program":[{"step":"wait","for":30}],"on_done":[{"do":"rule_change","key":"caught","amount":1}]}},
		{"do":"simulation_define","kind":"happening","id":"market","spec":{"every":1000,"from":200,"until":4000,"cast":{"singer":{"role":"singer"},"left":{"role":"guard"}},"chain":["song","parade"]}},
		{"do":"simulation_define","kind":"happening","id":"theft","spec":{"event":"shop_robbed","filter":{"alarm":true},"per":"shop","cooldown":500,"concurrency":2,
			"cast":{"guard":{"role":"guard"},"thief":{"person":"@event.actor"}},"scenes":{"chase":{"weight":1}}}},
		{"do":"simulation_happening","happening":"market"},{"do":"simulation_happening","happening":"theft"}]})"));
	T.Settle(250);
	T.Is(TEXT("The market day begins with the song"), T.Count(TEXT("scenes")), 1);
	T.Settle(320);
	T.Is(TEXT("The parade follows with the same people"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), TEXT("scene"));
	T.Settle(400);
	T.Is(TEXT("Everybody goes home"), T.Count(TEXT("scenes")), 0);
	// Two thefts in the same shop shortly after each other are one happening. Another shop is another one.
	auto Rob = [&](const TCHAR* Shop, int64 At, const TCHAR* Thief) { T.Execute(FString::Printf(TEXT(R"({"do":"rule_emit","event":"shop_robbed","shop":"%s","alarm":true})"), Shop), At, Thief); T.Do(TEXT(R"({"do":"rule_wake","limit":8})"), At); };
	Rob(TEXT("bakery"), 500, TEXT("kim"));
	Rob(TEXT("bakery"), 510, TEXT("lee"));
	Rob(TEXT("tailor"), 520, TEXT("lee"));
	T.Is(TEXT("Two chases"), T.Count(TEXT("scenes")), 2);
	Rob(TEXT("smithy"), 525, TEXT("mia"));
	T.Settle(600);
	T.Is(TEXT("Both thieves caught"), T.Fact(TEXT("caught")), 2);
	T.Is(TEXT("One rests, one is too many"), T.Events(TEXT("simulation_happening_skipped")), 2);
	// A world that slept over three market days celebrates only the latest one.
	const int64 Before = T.Events(TEXT("scene_resolved"));
	T.Settle(3900);
	T.Is(TEXT("One market day with two scenes"), T.Events(TEXT("scene_resolved")) - Before, 2);
	T.Settle(9000);
	T.Is(TEXT("No market after its last day"), T.Events(TEXT("scene_resolved")) - Before, 2);
	return true;
}
#endif
