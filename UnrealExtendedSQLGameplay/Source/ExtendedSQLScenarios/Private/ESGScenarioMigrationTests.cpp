// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ESG::Scenarios::Tests
{
/** Runs as the first release stored them, with everything about a run inside its one record: a voyage in play, a
 * lobby with a reserved seat and a closed run whose member still has to go home. */
static const TCHAR* const FirstRelease = TEXT(R"({"scenarios":{
	"payments":{"d1":"t1","d2":"t2","d3":"t3"},
	"stakes":{
		"t1":{"amount":10,"asset":"gold","attempt":1,"choice":"red","claim":20,"confirmed":true,"debit":"d1","disposition":"prize","participant":"pilot","player":"alice","round":"heat","run":"voyage","stake":"t1","state":"prize_due"},
		"t2":{"amount":5,"asset":"gold","attempt":1,"choice":"red","confirmed":true,"debit":"d2","participant":"pilot","player":"alice","round":"next","run":"voyage","stake":"t2","state":"held"},
		"t3":{"amount":10,"asset":"gold","attempt":1,"choice":"blue","claim":0,"confirmed":true,"debit":"d3","disposition":"loss","participant":"pilot","player":"alice","round":"heat","run":"voyage","stake":"t3","state":"lost"}},
	"runs":{
		"voyage":{"definition":{"do":"scenario_create","home":"town","run":"voyage","seats":2,"seed":7},"epoch":1,"inventory":4,"leader":"pilot","number":1,"objectives":3,"quorum":1,"roster":4,"run":"voyage","seats":2,
			"sequence":0,"start":10,"state":"active",
			"party":{
				"pilot":{"admission":1,"connected":true,"connection":1,"life":1,"participant":"pilot","player":"alice","quote":0,"ready":3,"role":"member","run":"voyage","sequence":0,"state":"standing","team":""},
				"mate":{"admission":2,"connected":false,"connection":1,"life":2,"participant":"mate","player":"bob","quote":0,"ready":3,"role":"member","run":"voyage","sequence":0,"state":"standing","team":"","until":500}},
			"forks":{"gate":{"branches":{"east":{"attempt":1,"cause":3,"limit":1,"state":"success"},"west":{"attempt":2,"cause":4,"limit":2,"state":"open"}},"last_cause":4,"phase":"gate","required":2,"revision":3,"start":0,"state":"open","visit":1}},
			"checkpoint":{"gate":{"branches":{"east":{"attempt":1,"limit":1,"state":"open"},"west":{"attempt":1,"limit":2,"state":"open"}},"phase":"gate","required":2,"revision":1,"start":0,"state":"open","visit":1}},
			"falls":{"mate":{"1":{"at":20,"draw":77,"eligible":{},"life":1,"losses":[]}}},
			"lots":{"ore":{"asset":"ore","beneficiary":"pilot","container":false,"count":3,"kind":"cargo","lot":"ore","origin":"ore","original":"alice","owner":"pilot","run":"voyage","state":"held"}},
			"rounds":{
				"heat":{"asset":"gold","attempt":1,"claims":20,"cutoff":20,"entrants":{"pilot":2},"fee":0,"fee_bps":0,"limit":64,"per_member":64,"retained":0,"revision":4,"round":"heat","run":"voyage","sponsor":0,"stakes":{"t1":true,"t3":true},"state":"settled","total":20,"winner":"red"},
				"next":{"asset":"gold","attempt":1,"cutoff":300,"entrants":{"pilot":1},"fee_bps":0,"limit":64,"per_member":64,"revision":2,"round":"next","run":"voyage","sponsor":0,"stakes":{"t2":true},"state":"open"}}},
		"port":{"definition":{"destination":"dock","do":"scenario_create","run":"port","seats":2},"epoch":1,"holds":{"guest":{"release":[{"amount":1,"do":"rule_change","key":"ticket"}]}},"inventory":1,"leader":"guest","objectives":1,
			"party":{"guest":{"admission":1,"connected":true,"connection":1,"life":1,"participant":"guest","player":"alice","role":"member","run":"port","state":"standing","team":""}},"quorum":1,"roster":2,"run":"port","seats":2,"state":"forming"},
		"done":{"definition":{"do":"scenario_create","home":"town","run":"done"},"destination":"town","end":9,"epoch":1,"inventory":2,"leader":"","objectives":1,
			"party":{"pilot":{"admission":1,"connected":true,"connection":1,"final":true,"life":1,"participant":"pilot","player":"alice","quote":0,"ready":2,"role":"member","run":"done","sequence":0,"state":"extracted","team":""}},
			"quorum":1,"returns":{"alice":{"admission":1,"destination":"town","participant":"pilot","pending":true,"recovery":false}},"roster":3,"run":"done","seats":1,"sequence":0,"start":2,"state":"closed","success":true}}}})");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenariosFirstRelease, TEXT("UnrealExtendedSQLGameplay.Scenarios.FirstRelease"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGScenariosFirstRelease::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.State = Parse(Scenarios::Tests::FirstRelease);
	const auto Rows = [&T](const TCHAR* Name) { const auto* State = Obj(*T.State, TEXT("scenarios")); return State ? Obj(*State, Name) : nullptr; };
	const auto Row = [&Rows](const TCHAR* Name, const TCHAR* Key) { const auto* Family = Rows(Name); return Family ? Obj(*Family, Key) : nullptr; };

	// Views read the record as it is.
	T.Execute(TEXT(R"({"do":"scenario_run_view","run":"voyage"})"), 100);
	const auto* Progress = Obj(*T.Result, TEXT("progress"));
	TestTrue(TEXT("Progress and cargo of the first release"), Progress && Obj(*Progress, TEXT("gate")) && Obj(*T.Result, TEXT("lots")) && Obj(*T.Result, TEXT("lots"))->HasField(TEXT("ore")));
	T.Execute(TEXT(R"({"do":"scenario_runs_view"})"), 100);
	TestTrue(TEXT("The prize is still due"), Obj(*T.Result, TEXT("stakes")) && Obj(*T.Result, TEXT("stakes"))->HasField(TEXT("t1")) && Obj(*T.Result, TEXT("returns"))->HasField(TEXT("done")));
	TestTrue(TEXT("Nothing converted by reading"), !Rows(TEXT("members")) && Row(TEXT("runs"), TEXT("voyage"))->HasField(TEXT("party")));

	// The first change divides this one record and loses nothing of it.
	T.Execute(TEXT(R"({"do":"scenario_member","run":"voyage","participant":"mate","life":2,"action":"reconnect"})"), 100, TEXT("bob"));
	const auto* Head = Row(TEXT("runs"), TEXT("voyage"));
	TestTrue(TEXT("Small head"), Head && !Head->HasField(TEXT("party")) && !Head->HasField(TEXT("definition")) && Row(TEXT("plans"), TEXT("voyage")) &&
		Row(TEXT("members"), TEXT("voyage/pilot")) && Row(TEXT("falls"), TEXT("voyage/mate/1")) && Row(TEXT("rounds"), TEXT("voyage/next")) && Row(TEXT("saved"), TEXT("voyage/gate")));
	TestTrue(TEXT("The lobby is not touched yet"), Row(TEXT("runs"), TEXT("port"))->HasField(TEXT("party")));
	T.Restart();
	T.Execute(TEXT(R"({"do":"scenario_reveal","run":"voyage","participant":"mate","life":1})"), 100, TEXT("bob"));
	TestEqual(TEXT("Draw of an old fall"), Int(*T.Result, TEXT("draw")), int64(77));
	T.Execute(TEXT(R"({"do":"scenario_checkpoint","run":"voyage","resume":true,"number":1})"), 110);
	const auto* Forks = Obj(*T.Result, TEXT("forks"));
	const auto* Gate = Forks ? Obj(*Forks, TEXT("gate")) : nullptr;
	const auto* Branches = Gate ? Obj(*Gate, TEXT("branches")) : nullptr;
	TestTrue(TEXT("Old checkpoint with the later decision"), Branches && Str(*Obj(*Branches, TEXT("east")), TEXT("state")) == TEXT("success") && Int(*Obj(*Branches, TEXT("west")), TEXT("attempt")) == 1);
	T.Execute(TEXT(R"({"do":"scenario_evidence","run":"voyage","epoch":2,"fork":"gate","branch":"west","attempt":1,"cause":5,"success":true})"), 110);
	TestEqual(TEXT("Joined"), Str(*T.Result, TEXT("state")), FString(TEXT("success")));
	T.Execute(TEXT(R"({"do":"scenario_claim","epoch":2,"stake":"t1","asset":"gold","amount":20,"payment":[{"do":"rule_change","key":"gold","amount":20}]})"), 110);

	// The seat of the lobby gives back what the first release reserved for it.
	T.Execute(TEXT(R"({"do":"scenario_depart","run":"port","participant":"guest","roster":2})"), 120);
	T.Execute(TEXT(R"({"do":"rule_read","key":"ticket"})"), 120);
	TestEqual(TEXT("Ticket back"), Int(*T.Result, TEXT("value")), int64(1));

	// A finished run stays one record until somebody needs a part of it.
	T.Execute(TEXT(R"({"do":"scenario_recover"})"), 200, TEXT("host"));
	TestTrue(TEXT("The closed run is still one record"), Row(TEXT("runs"), TEXT("done"))->HasField(TEXT("party")));
	T.Execute(TEXT(R"({"do":"scenario_return","run":"done","participant":"pilot","destination":"town"})"), 200);
	TestFalse(TEXT("The way home has divided it"), Row(TEXT("runs"), TEXT("done"))->HasField(TEXT("party")));
	T.Execute(TEXT(R"({"do":"rule_prune","before":1000,"feature":"scenarios"})"), 2000, TEXT("host"));
	TestTrue(TEXT("Finished records leave"), !Row(TEXT("runs"), TEXT("done")) && !Row(TEXT("stakes"), TEXT("t3")) && !Row(TEXT("stakes"), TEXT("t1")));
	TestTrue(TEXT("The voyage and its open stake stay"), Row(TEXT("runs"), TEXT("voyage")) && Row(TEXT("stakes"), TEXT("t2")) && Row(TEXT("rounds"), TEXT("voyage/next")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenariosOldMissions, TEXT("UnrealExtendedSQLGameplay.Scenarios.OldMissions"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGScenariosOldMissions::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture T{*this};
	// Four hundred evenings with the first release. It kept every finished run, each with all of its parts inside.
	constexpr int32 Count = 400;
	FString Runs;
	for (int32 I = 0; I < Count; ++I)
	{
		FString Lots;
		for (int32 L = 0; L < 24; ++L)
			Lots += FString::Printf(TEXT("%s\"ore_%d\":{\"asset\":\"ore\",\"beneficiary\":\"pilot\",\"container\":false,\"count\":3,\"kind\":\"%s\",\"lot\":\"ore_%d\",\"origin\":\"ore_%d\",\"original\":\"alice\",\"owner\":\"pilot\",\"receipt\":\"ore_%d\",\"run\":\"m%d\",\"state\":\"%s\"}"),
				L ? TEXT(",") : TEXT(""), L, L ? TEXT("cargo") : TEXT("borrowed"), L, L, L, I, L ? TEXT("claimable") : TEXT("return_due"));
		Runs += FString::Printf(TEXT("%s\"m%d\":{\"definition\":{\"do\":\"scenario_create\",\"run\":\"m%d\"},\"end\":%d,\"epoch\":1,\"inventory\":2,\"leader\":\"\",\"objectives\":1,\"lots\":{%s},")
			TEXT("\"party\":{\"pilot\":{\"admission\":1,\"connected\":true,\"connection\":1,\"final\":true,\"life\":1,\"participant\":\"pilot\",\"player\":\"alice\",\"role\":\"member\",\"run\":\"m%d\",\"sequence\":0,\"state\":\"extracted\",\"team\":\"\"}},")
			TEXT("\"quorum\":1,\"roster\":3,\"run\":\"m%d\",\"seats\":1,\"sequence\":0,\"start\":2,\"state\":\"closed\",\"success\":true}"), I ? TEXT(",") : TEXT(""), I, I, 9 + I, *Lots, I, I);
	}
	T.State = Parse(TEXT("{\"scenarios\":{\"runs\":{") + Runs + TEXT("}}}"));
	const auto Family = [&T](const TCHAR* Name) { const auto* State = Obj(*T.State, TEXT("scenarios")); return State ? Obj(*State, Name) : nullptr; };
	int32 Pages = 0;
	do T.Execute(TEXT(R"({"do":"rule_open","session":"new_build"})"), 1000, TEXT("host"));
	while (Bool(*T.Result, TEXT("more")) && ++Pages < 40);
	TestTrue(TEXT("The world opens"), Pages < 40);
	TestTrue(TEXT("Nothing was divided"), Family(TEXT("runs"))->Values.Num() == Count && !Family(TEXT("lots")) && !Family(TEXT("members")));
	// The first release told projects to hand goods over in the plan of the extraction. Nobody gets them once more.
	T.Execute(TEXT(R"({"do":"scenario_runs_view"})"), 1000);
	TestTrue(TEXT("No old goods in the list"), Obj(*T.Result, TEXT("lots"))->Values.IsEmpty());
	T.Execute(TEXT(R"({"do":"scenario_claim_lot","run":"m7","lot":"ore_1"})"), 1000, TEXT("alice"), TEXT("claim_unavailable"));
	T.Execute(TEXT(R"({"do":"scenario_return_lot","run":"m7","lot":"ore_0"})"), 1000, TEXT("alice"), TEXT("claim_unavailable"));
	// A project that paid them later by its own means says so for the runs that it still owes.
	T.Execute(TEXT(R"({"do":"scenario_retry","run":"m8","claims":true})"), 1000, TEXT("host"));
	TestEqual(TEXT("Claims opened"), Int(*T.Result, TEXT("count")), int64(24));
	T.Execute(TEXT(R"({"do":"scenario_claim_lot","run":"m8","lot":"ore_1"})"), 1000);
	T.Execute(TEXT(R"({"do":"scenario_claim_lot","run":"m8","lot":"ore_1"})"), 1000, TEXT("alice"), TEXT("claim_unavailable"));
	T.Execute(TEXT(R"({"do":"scenario_return_lot","run":"m8","lot":"ore_0"})"), 1000);
	// They leave as whole records when the project cleans up. What is still owed stays.
	for (Pages = 0; Pages < 40; ++Pages)
	{
		T.Execute(TEXT(R"({"do":"rule_prune","before":100000,"limit":128,"feature":"scenarios"})"), 200000, TEXT("host"));
		if (!Bool(*T.Result, TEXT("more"))) break;
	}
	TestTrue(TEXT("Only the run with open claims is left"), Pages < 40 && Family(TEXT("runs"))->Values.Num() == 1 && Family(TEXT("runs"))->HasField(TEXT("m8")));
	return true;
}
#endif
