// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationStalledShiftsTest, "UnrealExtendedSQLGameplay.Simulation.StalledShifts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGSimulationStalledShiftsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":[{"do":"simulation_register","agent":"driver","generation":1,"seed":17},
		{"do":"simulation_register","agent":"other","generation":1},
		{"do":"simulation_schedule","agent":"other","generation":1,"token":1,"line":"a","due":0,"duration":5,"until":10,
			"priority":1,"duty":"temporary","post":"desk"},
		{"do":"simulation_schedule","agent":"driver","generation":1,"token":1,"due":20,"duration":1,"duty":"obsolete"},
		{"do":"simulation_schedule","agent":"driver","generation":1,"token":2,"line":"z","due":0,"duration":10,"until":10,
			"priority":10,"shifts":[{"from":0,"until":5,"priority":1,"duty":"training"},{"from":0,"until":5,
				"priority":2,"duty":"inspect","post":"desk","when":{"ask":"rule_read","key":"alert","is":0}}],
			"step_ids":["idle","work"],"routine":[{"nothing":{"weight":0}},{"sweep":{"weight":2,"chance":1000000}}]}]})"));
	DB.Send(TEXT("obsolete"), TEXT(R"({"do":"simulation_assign_duty","agent":"driver","generation":1,"token":2,"duty":"wrong"})"), 0, TEXT("stale_wake"));
	const TCHAR* Page = TEXT(R"({"do":"simulation_dispatch","limit":1})");
	const TCHAR* Next = TEXT(R"({"do":"simulation_next_duty"})");
	const auto First = Parse(DB.Send(TEXT("first"), Page, 100).Output);
	const auto& Decisions = Arr(*First, TEXT("decisions"));
	if (!TestEqual(TEXT("Bounded page"), Decisions.Num(), 1)) return false;
	const auto& Chosen = *Decisions[0]->AsObject();
	TestEqual(TEXT("Priority precedes line"), Str(Chosen, TEXT("agent")), FString(TEXT("driver")));
	TestEqual(TEXT("Winning shift"), Str(Chosen, TEXT("duty")), FString(TEXT("inspect")));
	TestEqual(TEXT("Split at original shift end"), Int(Chosen, TEXT("due")), int64(5));
	TestEqual(TEXT("Earliest unfinished tick preserved"), Int(*First, TEXT("value")), int64(0));
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Page replay"), DB.Send(TEXT("first"), Page, 100).bReplay);
	const auto Second = Parse(DB.Send(TEXT("second"), Page, 100).Output);
	const auto& Blocked = Arr(*Second, TEXT("decisions"));
	if (!TestEqual(TEXT("Competing assignment"), Blocked.Num(), 1)) return false;
	TestEqual(TEXT("Busy post yields"), Str(*Blocked[0]->AsObject(), TEXT("duty")), FString(TEXT("waiting")));
	TestEqual(TEXT("No drift after stall"), Int(*Parse(DB.Send(TEXT("cursor"), Next, 100).Output), TEXT("value")), int64(5));
	if (!DB.Reopen()) return false;
	const auto Tail = Parse(DB.Send(TEXT("tail"), TEXT(R"({"do":"simulation_dispatch","limit":4})"), 100).Output);
	const auto& List = Arr(*Tail, TEXT("decisions"));
	if (!TestEqual(TEXT("Two steps and two terminal releases"), List.Num(), 4)) return false;
	TestEqual(TEXT("Fall through zero-weight step"), Str(*List[0]->AsObject(), TEXT("duty")), FString(TEXT("sweep")));
	TestEqual(TEXT("Desk freed at original time"), Str(*List[1]->AsObject(), TEXT("duty")), FString(TEXT("temporary")));
	TestEqual(TEXT("No outstanding wake"), Int(*Tail, TEXT("value")), int64(-1));
	TestFalse(TEXT("No catch-up loop"), Bool(*Tail, TEXT("more")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationBlockedRoutineTest, "UnrealExtendedSQLGameplay.Simulation.BlockedRoutine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGSimulationBlockedRoutineTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("register"), TEXT(R"({"do":"simulation_register","agent":"idle","generation":1})"));
	DB.Send(TEXT("bad"), TEXT(R"({"do":"simulation_assign_duty","agent":"idle","generation":1,"token":1,
		"routine":[{"disabled":{"weight":-1}}]})"), 0, TEXT("bad_duty"));
	const auto Reply = Parse(DB.Send(TEXT("blocked"), TEXT(R"({"do":"simulation_assign_duty","agent":"idle","generation":1,"token":1,
		"duration":20,"step_ids":["off","gate","chance"],"routine":[{"disabled":{"weight":0}},
			{"staff":{"when":{"ask":"rule_read","key":"access","is":1}}},{"never":{"chance":0}}]})")).Output);
	TestEqual(TEXT("Full pass skipped"), Str(*Reply, TEXT("duty")), FString(TEXT("waiting")));
	TestEqual(TEXT("Strictly later tick"), Int(*Reply, TEXT("due")), int64(20));
	DB.Send(TEXT("early"), TEXT(R"({"do":"simulation_assign_duty","agent":"idle","generation":1,"token":2,"duty":"run"})"), 19, TEXT("not_due"));
	DB.Send(TEXT("now"), TEXT(R"({"do":"simulation_assign_duty","agent":"idle","generation":1,"token":2,"duty":"run"})"), 20);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationWeightsTest, "UnrealExtendedSQLGameplay.Simulation.WeightsDecideTheShare",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationWeightsTest::RunTest(const FString&)
{
	using namespace ESG;
	// Two and three parts of five, and a rare step that succeeds one time in four. The second town has other residents,
	// who draw for themselves, and somebody who asks for explanations all the time.
	const int32 Days = Simulation::Kit::Rounds(4000, 200);
	TArray<FString> Traces;
	for (const bool bCrowded : {false, true})
	{
		Simulation::Kit::FTown T(*this);
		if (bCrowded) T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"aaa","seed":8},{"do":"simulation_schedule","agent":"aaa","duration":1,"routine":[{"x":{},"y":{}}]}]})"));
		T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann","seed":5},{"do":"simulation_schedule","agent":"ann","duration":1,"step_ids":["share","luck"],
			"routine":[{"three":{"weight":3},"two":{"weight":2}},{"rare":{"chance":250000}}]}]})"));
		FString Trace, Last;
		int32 Two = 0, Three = 0, Rare = 0, Tried = 0;
		for (int32 At = 0; At < Days; ++At)
		{
			T.Repeat(TEXT(R"({"do":"simulation_tick","limit":8})"), At);
			if (bCrowded && At % 16 == 0) T.Repeat(TEXT(R"({"do":"simulation_explain","agent":"ann"})"), At);
			const FJsonObject& Ann = T.Row(TEXT("agents"), TEXT("ann"));
			const FJsonObject& Why = *Obj(Ann, TEXT("decision"));
			const FString Duty = Str(Ann, TEXT("duty"));
			Trace += Duty.Left(2);
			// After the step with two alternatives comes the rare one. If it fails, the first one has its turn again.
			Tried += Last == TEXT("two") || Last == TEXT("three");
			Last = Duty;
			if (Duty == TEXT("rare")) { ++Rare; continue; }
			++(Duty == TEXT("two") ? Two : Three);
			// In the order of the names: a draw of 0, 1 or 2 is "three", 3 or 4 is "two".
			if (Int(Why, TEXT("total")) != 5 || (Int(Why, TEXT("draw")) < 3) != (Duty == TEXT("three"))) { AddError(Json(Ann)); return false; }
		}
		Traces.Add(Trace);
		const double Share = double(Two) / FMath::Max(1, Two + Three), Luck = double(Rare) / FMath::Max(1, Tried);
		TestTrue(FString::Printf(TEXT("Two of five: %.3f, one of four: %.3f of %d"), Share, Luck, Tried), FMath::Abs(Share - .4) < (Days < 4000 ? .12 : .03) && FMath::Abs(Luck - .25) < (Days < 4000 ? .12 : .03));
	}
	TestTrue(TEXT("Nobody else takes a draw away"), Traces[0] == Traces[1]);
	return true;
}
#endif
