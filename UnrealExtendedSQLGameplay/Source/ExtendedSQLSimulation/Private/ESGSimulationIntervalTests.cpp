// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"
#include "ESGSimulationProviders.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationLaterStart, "UnrealExtendedSQLGameplay.Simulation.IntervalsBeginAnywhere",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationLaterStart::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	// A press that was placed on day 40.
	static constexpr int64 Day = 86400000, Placed = 40 * Day;
	T.Do(FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"press","from":%lld,"to":%lld,"denominator":3000})"), Placed, Placed + 10000), Placed + 10000);
	TestTrue(TEXT("Three parts and a rest since it was placed"), Int(*T.Result, TEXT("units")) == 3 && Int(*T.Result, TEXT("carry")) == 1000);
	T.Refuse(TEXT("cursor_changed"), FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"press","from":0,"to":%lld,"denominator":3000})"), Placed + 20000), Placed + 20000);
	T.Do(FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"press","from":%lld,"to":%lld,"denominator":3000,"close":true})"), Placed + 10000, Placed + 30 * Day), Placed + 30 * Day);
	T.Is(TEXT("A month in one step, to the last part"), Int(*T.Result, TEXT("units")), 30 * Day / 3000);
	T.Refuse(TEXT("cursor_changed"), FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"press","from":%lld,"to":%lld})"), Placed + 30 * Day, Placed + 31 * Day), Placed + 31 * Day);

	// Day by day. The next day takes the open part, the rest of the work and the unpaid wages.
	T.Do(TEXT(R"({"do":"simulation_interval","interval":"d1","from":0,"to":5,"timeline":[{"to":5,"denominator":3,"gross":5,"due":12}]})"), 5);
	T.Do(TEXT(R"({"do":"simulation_interval","interval":"d2","continues":"d1","from":5,"to":9,"timeline":[{"to":9,"denominator":3,"gross":50,"due":12}]})"), 10);
	TestTrue(TEXT("Rest 2 and 4 ticks are two parts, 50 less 7 and 12"), Int(*T.Result, TEXT("units")) == 2 && Int(*T.Result, TEXT("carry")) == 0 && Int(*T.Result, TEXT("income")) == 31 && Int(*T.Result, TEXT("debt")) == 0);
	T.Is(TEXT("Handed over once"), T.Text(TEXT("intervals"), TEXT("d1"), TEXT("continued_by")), TEXT("d2"));
	T.Refuse(TEXT("cannot_continue"), TEXT(R"({"do":"simulation_interval","interval":"d3","continues":"d1","from":5,"to":9,"timeline":[{"to":9}]})"), 10);
	T.Refuse(TEXT("cursor_changed"), TEXT(R"({"do":"simulation_interval","interval":"d3","continues":"d2","from":8,"to":10,"timeline":[{"to":10}]})"), 10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationIntervalStops, "UnrealExtendedSQLGameplay.Simulation.IntervalsNeverLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationIntervalStops::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	// Sixty boundaries that report five events each do not fit into one plan. The page ends where it is full.
	FString Steps;
	for (int32 I = 1; I <= 60; ++I)
	{
		FString Facts;
		for (int32 K = 0; K < 4; ++K) Facts += FString::Printf(TEXT(R"(%s{"do":"rule_change","key":"k%d","amount":1})"), K ? TEXT(",") : TEXT(""), K);
		Steps += FString::Printf(TEXT(R"(%s{"to":%d,"gross":1,"actions":[%s]})"), I > 1 ? TEXT(",") : TEXT(""), I, *Facts);
	}
	T.Do(FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"busy","from":0,"to":60,"limit":128,"timeline":[%s]})"), *Steps), 60);
	const int64 First = Int(*T.Result, TEXT("cursor"));
	TestTrue(TEXT("A part of it, and more to come"), First > 40 && First < 60 && Bool(*T.Result, TEXT("more")));
	T.Do(TEXT(R"({"do":"simulation_interval","interval":"busy","to":60,"limit":128})"), 60);
	TestTrue(TEXT("Then the rest, each once"), Bool(*T.Result, TEXT("closed")) && T.Fact(TEXT("k0")) == 60 && Int(*T.Result, TEXT("gross")) == 60);
	T.Is(TEXT("The plan has left the save"), T.Count(TEXT("timelines")), 0);

	// Nobody can answer the question of this sale any more. The host decides, and the interval goes on.
	auto Sale = [](const TCHAR* More)
	{
		return FString(TEXT(R"("sale":{"when":{"ask":"rule_world","name":"stock","version":1,"target":"shop","at_least":1},"gross":50,"actions":[{"do":"rule_change","key":"sold","amount":1}])")) + More + TEXT("}");
	};
	T.Do(FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"shop","from":60,"to":65,"timeline":[{"to":70,"gross":10,%s},{"to":80,"gross":1}]})"), *Sale(TEXT(""))), 100);
	T.Refuse(TEXT("unknown"), TEXT(R"({"do":"simulation_interval","interval":"shop","to":80})"), 100);
	T.Do(TEXT(R"({"do":"simulation_interval","interval":"shop","to":80,"resolve":{"ordinal":1,"sold":false}})"), 100);
	TestTrue(TEXT("Decided without a sale"), Bool(*T.Result, TEXT("closed")) && Int(*T.Result, TEXT("gross")) == 11 && T.Fact(TEXT("sold")) == 0);
	T.Do(FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"calm","from":60,"to":80,"timeline":[{"to":70,"gross":10,%s},{"to":80,"gross":1}]})"), *Sale(TEXT(R"(,"on_unknown":"no_sale")"))), 100);
	TestTrue(TEXT("Or the plan says it before"), Bool(*T.Result, TEXT("closed")) && Int(*T.Result, TEXT("gross")) == 11);

	// Time in which the shop was shut is named, not worked.
	T.Do(TEXT(R"({"do":"simulation_interval","interval":"holiday","from":0,"to":40,"timeline":[{"to":50},{"to":100}]})"), 100);
	T.Do(TEXT(R"({"do":"simulation_interval","interval":"holiday","to":90,"mode":"pause"})"), 100);
	T.Do(TEXT(R"({"do":"simulation_interval","interval":"holiday","to":100})"), 100);
	TestTrue(TEXT("Fifty worked, fifty waived"), Int(*T.Result, TEXT("units")) == 50 && Int(*T.Result, TEXT("waived")) == 50);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationEstimates, "UnrealExtendedSQLGameplay.Simulation.EstimatesProveThemselves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationEstimates::RunTest(const FString&)
{
	using namespace ESG;
	// Three customers an hour. The rough estimate rounds each span down, so it loses customers when it is cut up.
	FESGSimulationProvider Good, Rough;
	Good.Answer = [](const FESGContext&, const FJsonObject& Q) -> TOptional<int64> { return Int(Q, TEXT("to")) / 1200 - Int(Q, TEXT("from")) / 1200; };
	Rough.Answer = [](const FESGContext&, const FJsonObject& Q) -> TOptional<int64> { return (Int(Q, TEXT("to")) - Int(Q, TEXT("from"))) / 1200; };
	if (!TestTrue(TEXT("Register"), Simulation::RegisterProvider(TEXT("test_good"), Good) && Simulation::RegisterProvider(TEXT("test_rough"), Rough))) return false;
	ON_SCOPE_EXIT
	{
		Simulation::UnregisterProvider(TEXT("test_good"));
		Simulation::UnregisterProvider(TEXT("test_rough"));
	};
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":"simulation_interval","interval":"good","from":0,"to":360000,"timeline":[{"to":360000,"aggregate":"test_good","step":1000}]})"), 360000);
	TestTrue(TEXT("Proven, so one step for a hundred hours"), Int(*T.Result, TEXT("units")) == 300 && Bool(*T.Result, TEXT("closed")) && Int(*Obj(*T.Result, TEXT("worst_error")), TEXT("test_good")) == 0);
	T.Is(TEXT("It says which version of the estimate it rests on"), Int(*Obj(T.Row(TEXT("intervals"), TEXT("good")), TEXT("providers")), TEXT("test_good")), Good.Version);
	T.Do(TEXT(R"({"do":"simulation_interval","interval":"rough","from":0,"to":32000,"limit":1,"timeline":[{"to":32000,"aggregate":"test_rough","step":1000}]})"), 360000);
	TestTrue(TEXT("Not proven, so only the exact part counts"), Int(*T.Result, TEXT("cursor")) == 16000 && Int(*T.Result, TEXT("units")) == 0 && Int(*Obj(*T.Result, TEXT("worst_error")), TEXT("test_rough")) == 13);
	T.Do(TEXT(R"({"do":"simulation_interval","interval":"allowed","from":0,"to":36000,"timeline":[{"to":36000,"aggregate":"test_rough","step":2400,"tolerance":2}]})"), 360000);
	TestTrue(TEXT("Within the tolerance that the plan allows"), Int(*T.Result, TEXT("units")) == 30 && Bool(*T.Result, TEXT("closed")));
	T.Refuse(TEXT("invalid_timeline"), TEXT(R"({"do":"simulation_interval","interval":"none","from":0,"to":10,"timeline":[{"to":10,"aggregate":"nobody"}]})"), 360000);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationLateHost, "UnrealExtendedSQLGameplay.Simulation.LateHostReadsTheSame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationLateHost::RunTest(const FString&)
{
	using namespace ESG;
	// A host settles the same day in many small steps, in a few large ones, or long afterwards. The records say the same.
	TArray<FString> Said;
	for (const int64 Frame : {8, 330, 5000})
	{
		Simulation::Kit::FTown T(*this);
		T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann","seed":4},{"do":"simulation_resource","resource":"desk","capacity":1},{"do":"simulation_schedule","agent":"ann","duration":90,"until":900,"routine":[{"sweep":{"weight":2},"sit":{}}]},
			{"do":"simulation_ticket","ticket":"seat","holder":"dan","costs":{"desk":1},"wait":50,"ttl":400},{"do":"simulation_register","agent":"bob","seed":5},
			{"do":"simulation_offer","job":"dig","duty":"dig","duration":20,"within":300},{"do":"simulation_assign_job","agent":"bob","offers":{"dig":{"reachable":true}}}]})"));
		for (int64 Now = Frame; ; Now += Frame)
		{
			T.Settle(Now);
			if (Now >= 20 && !T.Text(TEXT("agents"), TEXT("bob"), TEXT("job")).IsEmpty()) T.Do(TEXT(R"({"do":"simulation_work","job":"dig","action":"complete","verified":true})"), Now);
			const int64 To = FMath::Min<int64>(Now, 1000);
			T.Do(FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"day","from":0,"to":%lld,"timeline":[{"to":600,"denominator":7,"gross":9,"due":12},{"to":1000,"rate":2,"denominator":7,"gross":5}]})"), To), Now);
			if (To == 1000) break;
		}
		FString All;
		for (const TCHAR* Record : {TEXT(R"("interval":"day")"), TEXT(R"("agent":"ann")"), TEXT(R"("agent":"bob")"), TEXT(R"("ticket":"seat")"), TEXT(R"("job":"dig")")})
		{
			T.Do(FString::Printf(TEXT(R"({"do":"simulation_read",%s})"), Record), 9000);
			All += Json(*T.Result) + TEXT("\n");
		}
		Said.Add(All);
	}
	TestTrue(TEXT("Many steps and a few: ") + Said[0] + Said[1], Said[0] == Said[1]);
	TestTrue(TEXT("Long afterwards: ") + Said[0] + Said[2], Said[0] == Said[2]);
	return true;
}
#endif
