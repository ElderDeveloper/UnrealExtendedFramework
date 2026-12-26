// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationFreight,TEXT("UnrealExtendedSQLGameplay.Simulation.FreightJourney"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationFreight::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("launch"),TEXT(R"({"do":[
		{"do":"simulation_register","agent":"train","generation":1,"role":"freight","seed":712},
		{"do":"simulation_publish","agent":"train","generation":1,"revision":0,"viewers":{"alice":"member","bob":"spectator"}},
		{"do":"simulation_resource","resource":"first","generation":1,"capacity":1},
		{"do":"simulation_resource","resource":"second","generation":1,"capacity":1},
		{"do":"simulation_ticket","ticket":"inbound","holder":"train","wait":50,"ttl":100,
		 "costs":{"first":1},"generations":{"first":1},"route_revision":1},
		{"do":"simulation_advance"},
		{"do":"simulation_travel","agent":"train","generation":1,"token":1,"duration":60,"ticket":"inbound","fence":1,
		 "route_revision":1,"origin":{"x":0,"y":0,"z":0},"goal":{"x":600,"y":0,"z":0},"complete":true,"verified":true}
	]})"));
	const TCHAR* View = TEXT(R"({"do":"simulation_work_state","agent":"train","generation":1})");
	auto Sample = [&](const TCHAR* Key,int64 Tick,const TCHAR* Actor)
	{
		return Parse(SQL.Send(Key,View,Tick,TEXT(""),Actor).Output);
	};
	const auto Half = Sample(TEXT("unloaded"),20,TEXT("bob"));
	TestTrue(TEXT("Spectator sees sampled position only"),Obj(*Half,TEXT("position")) && Int(*Obj(*Half,TEXT("position")),TEXT("x"))==200 &&
		!Half->HasField(TEXT("goal")) && !Half->HasField(TEXT("seed")) && !Half->HasField(TEXT("ticket")));
	const auto Member = Sample(TEXT("member"),20,TEXT("alice"));
	TestTrue(TEXT("Participant sees current endpoint"),Obj(*Member,TEXT("goal")) && !Member->HasField(TEXT("route_revision")));
	SQL.Send(TEXT("bad_path"),TEXT(R"({"do":"simulation_travel","agent":"train","generation":1,"token":2,"segment":1,
		"ticket":"inbound","fence":1,"duration":40,"goal":{"x":600,"y":200,"z":0},"route_revision":2,"verified":true})"),20,TEXT("incomplete_route"));
	SQL.Send(TEXT("change"),TEXT(R"({"do":"simulation_travel","agent":"train","generation":1,"token":2,"segment":1,
		"ticket":"inbound","fence":1,"duration":40,"goal":{"x":600,"y":200,"z":0},"route_revision":2,"verified":true,"complete":true})"),20);
	SQL.Send(TEXT("stale_segment"),TEXT(R"({"do":"simulation_work_state","agent":"train","token":2})"),20,TEXT("stale_view"));
	SQL.Send(TEXT("bypass"),TEXT(R"({"do":"simulation_lease","ticket":"inbound","fence":1,"action":"arrive",
		"holder":"train","verified":true,"route_revision":2})"),20,TEXT("route_required"));
	SQL.Send(TEXT("promote"),TEXT(R"({"do":"simulation_publish","agent":"train","generation":1,"revision":1,"viewers":{"bob":"member"}})"),20);
	SQL.Send(TEXT("old_role"),TEXT(R"({"do":"simulation_work_state","agent":"train","revision":1})"),20,TEXT("stale_view"),TEXT("bob"));
	const auto Promoted = Sample(TEXT("late"),30,TEXT("bob"));
	TestTrue(TEXT("Late join samples changed segment"),Obj(*Promoted,TEXT("goal")) && Obj(*Promoted,TEXT("position")) &&
		Int(*Obj(*Promoted,TEXT("position")),TEXT("x"))==300 && Int(*Obj(*Promoted,TEXT("position")),TEXT("y"))==50);
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("close"),TEXT(R"({"do":"simulation_resource","resource":"first","generation":1,"capacity":0})"),40);
	const auto Waiting = Sample(TEXT("hold"),40,TEXT("bob"));
	TestTrue(TEXT("Destination closure pins current point"),Str(*Waiting,TEXT("value"))==TEXT("waiting") &&
		Obj(*Waiting,TEXT("position")) && Int(*Obj(*Waiting,TEXT("position")),TEXT("x"))==400);
	SQL.Send(TEXT("old_arrival"),TEXT(R"({"do":"simulation_arrive","agent":"train","generation":1,"token":3,"segment":2,
		"ticket":"inbound","fence":1,"verified":true,"complete":true,"route_revision":2,"generations":{"first":1}})"),40,TEXT("stale_route"));
	SQL.Send(TEXT("redirect"),TEXT(R"({"do":[
		{"do":"simulation_resource","resource":"first","generation":2,"capacity":1},
		{"do":"simulation_ticket","ticket":"divert","holder":"train","wait":20,"ttl":90,"costs":{"second":1},"generations":{"second":1}},
		{"do":"simulation_advance"},
		{"do":"simulation_travel","agent":"train","generation":1,"token":4,"ticket":"divert","fence":2,
		 "route_revision":3,"goal":{"x":700,"y":100,"z":0},"duration":30,"verified":true,"complete":true},
		{"do":"simulation_scene","scene":"depart","roles":{"driver":{"ada":true},"dispatcher":{"eve":true}},"deadline":75},
		{"do":"simulation_signal","scene":"depart","generation":1,"role":"dispatcher","member":"eve"}
	]})"),40);
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("replacement"),TEXT(R"({"do":"simulation_signal","scene":"depart","generation":1,
		"role":"driver","member":"ada","replacement":"zoe","eligible":true})"),50);
	SQL.Send(TEXT("stale_cast"),TEXT(R"({"do":"simulation_signal","scene":"depart","generation":1,"role":"driver","member":"ada"})"),50,TEXT("stale_wait"));
	const auto Mid = Sample(TEXT("post_restore"),55,TEXT("bob"));
	TestTrue(TEXT("Confirmed reroute origin after reload"),Obj(*Mid,TEXT("position")) && Int(*Obj(*Mid,TEXT("position")),TEXT("x"))==550);
	SQL.Send(TEXT("revoke"),TEXT(R"({"do":"simulation_publish","agent":"train","generation":1,"revision":2,"viewers":{}})"),55);
	SQL.Send(TEXT("unseen"),View,55,TEXT("not_visible"),TEXT("bob"));
	const TCHAR* Arrival = TEXT(R"({"do":"simulation_arrive","agent":"train","generation":1,"token":5,"segment":3,
		"ticket":"divert","fence":2,"verified":true,"complete":true,"route_revision":3,"generations":{"second":1},"actions":[
		{"do":"simulation_signal","scene":"depart","generation":2,"role":"driver","member":"zoe",
		 "actions":[{"do":"rule_change","key":"departures","amount":1}]}]})");
	SQL.Send(TEXT("early"),Arrival,69,TEXT("too_early"));
	const auto Done = SQL.Send(TEXT("arrive"),Arrival,70);
	TestTrue(TEXT("Crew departs after valid arrival"),Done.Events.ContainsByPredicate([](const auto& E)
	{
		return Str(*E->AsObject(),TEXT("event"))==TEXT("scene_resolved");
	}));
	TestTrue(TEXT("Lost reply cannot repeat departure"),SQL.Send(TEXT("arrive"),Arrival,71).bReplay);
	SQL.Send(TEXT("check"),TEXT(R"({"when":[
		{"ask":"simulation_capacity","resource":"first","is":1},{"ask":"simulation_capacity","resource":"second","field":"occupied","is":1},
		{"ask":"rule_fact","key":"departures","is":1}],"do":"simulation_lease","action":"release","holder":"train","ticket":"divert","fence":2})"),71);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationCensus,TEXT("UnrealExtendedSQLGameplay.Simulation.CensusUpgrade"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationCensus::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("add"),TEXT(R"({"do":[
		{"do":"simulation_register","agent":"pilot","generation":1,"role":"porter","profile":"town","hired":true},
		{"do":"simulation_census","role":"porter","target":2,"pool":{"pilot":{},"visitor":{"generation":1}}},
		{"do":"simulation_publish","agent":"visitor","generation":1,"revision":0,"viewers":{"alice":"member"}},
		{"do":"simulation_schedule","agent":"pilot","generation":1,"token":1,"duration":10,"due":0,
		 "routine":[{"move_old":{}},{"rest_old":{}}],"step_ids":["work","break"]},
		{"do":"simulation_dispatch","limit":1}
	]})"));
	const auto Count = Parse(SQL.Send(TEXT("shrink"),TEXT(R"({"do":"simulation_census","role":"porter","target":0})")).Output);
	TestTrue(TEXT("Retire visitor, preserve single hired worker"),Int(*Count,TEXT("count"))==1 &&
		Int(*Count,TEXT("pinned"))==1 && Int(*Count,TEXT("removed"))==1);
	SQL.Send(TEXT("reuse"),TEXT(R"({"do":"simulation_register","agent":"visitor","generation":1})"),0,TEXT("invalid_agent"));
	SQL.Send(TEXT("fresh"),TEXT(R"({"do":"simulation_register","agent":"visitor","generation":2,"role":"porter"})"));
	SQL.Send(TEXT("no_inherited_grant"),TEXT(R"({"do":"simulation_work_state","agent":"visitor"})"),0,TEXT("not_visible"));
	const FString Upgrade = TEXT(R"({"do":"simulation_upgrade","agent":"pilot","generation":1,"token":3,"version":1,"to_version":2,
		"rename":{"move_old":"carry","rest_old":"rest"},"available":["carry","rest"]})");
	SQL.Send(TEXT("missing"),*Upgrade.Replace(TEXT("\"rest_old\":\"rest\""),TEXT("\"other\":\"rest\"")),1,TEXT("missing_step"));
	if (!SQL.Reopen()) return false;
	const auto Prior = Parse(SQL.Send(TEXT("before"),TEXT(R"({"do":"simulation_read","agent":"pilot"})"),1).Output);
	TestTrue(TEXT("Failed migration preserves current duty and continuation"),Str(*Prior,TEXT("duty"))==TEXT("move_old") &&
		Int(*Prior,TEXT("token"))==3 && Int(*Prior,TEXT("version"))==1);
	SQL.Send(TEXT("upgrade"),*Upgrade,1);
	SQL.Send(TEXT("old"),TEXT(R"({"do":"simulation_assign_duty","agent":"pilot","generation":1,"token":3,"duty":"old"})"),1,TEXT("stale_wake"));
	if (!SQL.Reopen()) return false;
	const auto Next = Parse(SQL.Send(TEXT("wake"),TEXT(R"({"do":"simulation_dispatch","limit":1})"),10).Output);
	const auto& Decisions = Arr(*Next,TEXT("decisions"));
	TestTrue(TEXT("Resume second step at its prior boundary"),Decisions.Num()==1 && Str(*Decisions[0]->AsObject(),TEXT("duty"))==TEXT("rest") &&
		Int(*Decisions[0]->AsObject(),TEXT("ordinal"))==2 && Int(*Decisions[0]->AsObject(),TEXT("version"))==2);
	return true;
}
#endif
