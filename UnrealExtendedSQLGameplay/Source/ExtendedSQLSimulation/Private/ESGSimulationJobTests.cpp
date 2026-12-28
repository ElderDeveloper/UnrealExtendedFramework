// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationOffers, "UnrealExtendedSQLGameplay.Simulation.OffersEndOnce",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationOffers::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	// What needs a failed job ends with it. One of them only waits, one can do without.
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann"},{"do":"simulation_offer","job":"quarry","duty":"dig","duration":10},
		{"do":"simulation_offer","job":"wall","duty":"build","duration":10,"requires":["quarry"],"compensate":[{"do":"rule_change","key":"refund","amount":1}]},
		{"do":"simulation_offer","job":"paint","duty":"paint","duration":10,"requires":["wall"],"compensate":[{"do":"rule_change","key":"refund","amount":10}]},
		{"do":"simulation_offer","job":"plan","duty":"draw","duration":10,"requires":["quarry"],"on_blocked":"wait"},
		{"do":"simulation_offer","job":"feast","duty":"cook","duration":10,"requires":["quarry"],"on_blocked":"ignore"},
		{"do":"simulation_work","job":"quarry","action":"cancel"}]})"));
	TestTrue(TEXT("The chain ended"), T.Text(TEXT("jobs"), TEXT("wall"), TEXT("state")) == TEXT("cancelled") && T.Text(TEXT("jobs"), TEXT("paint"), TEXT("state")) == TEXT("cancelled"));
	T.Is(TEXT("Each compensated once"), T.Fact(TEXT("refund")), 11);
	T.Is(TEXT("This one waits for a new plan"), T.Text(TEXT("jobs"), TEXT("plan"), TEXT("state")), TEXT("offered"));
	T.Refuse(TEXT("dependency"), TEXT(R"({"do":"simulation_assign_job","agent":"ann","offers":{"plan":{"reachable":true}}})"));
	T.Do(TEXT(R"({"do":"simulation_assign_job","agent":"ann","offers":{"feast":{"reachable":true}}})"));

	// Nobody took this one in time.
	T.Do(TEXT(R"({"do":"simulation_offer","job":"harvest","duty":"reap","duration":10,"deadline":100,"compensate":[{"do":"rule_change","key":"refund","amount":100}]})"), 20);
	T.Settle(99);
	T.Is(TEXT("Still open"), T.Text(TEXT("jobs"), TEXT("harvest"), TEXT("state")), TEXT("offered"));
	T.Settle(5000);
	T.Settle(5001);
	TestTrue(TEXT("Expired once"), T.Text(TEXT("jobs"), TEXT("harvest"), TEXT("state")) == TEXT("expired") && T.Fact(TEXT("refund")) == 111);

	// A condition of the offer is not a condition of offering it.
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"bob"},{"do":"simulation_offer","job":"mow","duty":"mow","duration":5,"ready_when":{"ask":"rule_read","key":"sun","is":1}},
		{"do":"simulation_offer","job":"odd","duty":"look","duration":5,"priority":5,"ready_when":{"ask":"rule_world","name":"x","version":1,"target":"y","is":1}}]})"), 6000);
	T.Refuse(TEXT("unknown"), TEXT(R"({"do":"simulation_assign_job","agent":"bob","offers":{"mow":{"reachable":true},"odd":{"reachable":true}}})"), 6000);
	T.Do(TEXT(R"({"do":[{"do":"rule_fact","key":"sun","value":1},{"do":"simulation_assign_job","agent":"bob","offers":{"mow":{"reachable":true},"odd":{"reachable":true}}}]})"), 6000);
	T.Is(TEXT("One unanswered offer does not hide the other"), Str(*T.Result, TEXT("job")), TEXT("mow"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationUnits, "UnrealExtendedSQLGameplay.Simulation.SeveralOpenings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationUnits::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann"},{"do":"simulation_register","agent":"bob"},{"do":"simulation_register","agent":"cat"},
		{"do":"simulation_define","kind":"job","id":"carry","spec":{"duty":"carry","duration":10,"units":2,"actions":[{"do":"rule_change","owner":"@agent","key":"pay","amount":5}]}},
		{"do":"simulation_offer","job":"crates","use":"carry"},{"do":"simulation_offer","job":"ship","duty":"sail","duration":5,"requires":["crates"]}]})"));
	auto Take = [](const TCHAR* Agent, const TCHAR* Job) { return FString::Printf(TEXT(R"({"do":"simulation_assign_job","agent":"%s","offers":{"%s":{"reachable":true}}})"), Agent, Job); };
	T.Do(Take(TEXT("ann"), TEXT("crates")));
	const FString First = Str(*T.Result, TEXT("job"));
	T.Do(Take(TEXT("bob"), TEXT("crates")));
	const FString Second = Str(*T.Result, TEXT("job"));
	T.Refuse(TEXT("stale_offer"), Take(TEXT("cat"), TEXT("crates")));
	TestTrue(TEXT("Two people, two jobs"), First != Second && T.Text(TEXT("jobs"), TEXT("crates"), TEXT("state")) == TEXT("taken"));
	auto Work = [](const FString& Job, const TCHAR* Action) { return FString::Printf(TEXT(R"({"do":"simulation_work","job":"%s","action":"%s","verified":true})"), *Job, Action); };
	// Bob goes home after 4 of 10 ticks. The rest goes back on the board.
	T.Do(Work(Second, TEXT("abandon")), 4);
	TestTrue(TEXT("Six ticks are left"), T.Number(TEXT("jobs"), Second, TEXT("remaining")) == 6 && T.Text(TEXT("agents"), TEXT("bob"), TEXT("duty")) == TEXT("idle"));
	T.Do(Take(TEXT("cat"), *Second), 5);
	T.Do(Work(First, TEXT("complete")), 10);
	T.Refuse(TEXT("dependency"), Take(TEXT("ann"), TEXT("ship")), 10);
	T.Do(Work(Second, TEXT("complete")), 11);
	T.Is(TEXT("Both parts are done"), T.Text(TEXT("jobs"), TEXT("crates"), TEXT("state")), TEXT("completed"));
	TestTrue(TEXT("Whoever did the work is paid"), T.Fact(TEXT("pay"), TEXT("ann")) == 5 && T.Fact(TEXT("pay"), TEXT("cat")) == 5 && T.Fact(TEXT("pay"), TEXT("bob")) == 0);
	T.Do(Take(TEXT("ann"), TEXT("ship")), 11);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationLateFrames, "UnrealExtendedSQLGameplay.Simulation.LateFramesCostNoWork",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationLateFrames::RunTest(const FString&)
{
	using namespace ESG;
	// A host that hands out one job after the other. A slow frame reports the end late, but nobody works less.
	TArray<int32> Done;
	for (const int32 Frame : {5, 15})
	{
		Simulation::Kit::FTown T(*this);
		T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann"},{"do":"simulation_offer","job":"day","duty":"hoe","duration":10,"units":8},{"do":"simulation_assign_job","agent":"ann","offers":{"day":{"reachable":true}}}]})"));
		int32 Finished = 0;
		for (int64 Now = Frame; Now <= 60; Now += Frame)
			while (Finished < 8 && T.Number(TEXT("agents"), TEXT("ann"), TEXT("due")) <= Now)
			{
				T.Do(FString::Printf(TEXT(R"({"do":[{"do":"simulation_work","job":"%s","action":"complete","verified":true},{"do":"simulation_assign_job","agent":"ann","offers":{"day":{"reachable":true}}}]})"),
					*T.Text(TEXT("agents"), TEXT("ann"), TEXT("job"))), Now);
				++Finished;
			}
		Done.Add(Finished);
	}
	TestTrue(TEXT("Six jobs of ten ticks in sixty"), Done[0] == 6 && Done[1] == 6);
	return true;
}
#endif
