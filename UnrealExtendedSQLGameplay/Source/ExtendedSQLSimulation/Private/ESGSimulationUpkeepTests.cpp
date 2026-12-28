// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"
#include "ESGSimulationUpkeep.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationIsolation, "UnrealExtendedSQLGameplay.Simulation.BrokenAgentStopsNobody",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationIsolation::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	// The owner of this attribute has left the world, so nobody can answer the question of the first shift.
	T.Do(TEXT(R"({"do":[
		{"do":"simulation_register","agent":"ann"},{"do":"simulation_register","agent":"bob"},
		{"do":"simulation_schedule","agent":"ann","due":0,"duration":10,"shifts":[
			{"from":0,"duty":"guard","when":{"ask":"rule_world","name":"alarm","version":1,"target":"gate","at_least":1}}]},
		{"do":"simulation_schedule","agent":"bob","due":0,"duration":10,"missed":"latest","duty":"sweep"}]})"));
	T.Do(TEXT(R"({"do":"simulation_dispatch","limit":16})"));
	T.Is(TEXT("Both have decided"), Arr(*T.Result, TEXT("decisions")).Num(), 2);
	T.Is(TEXT("The unanswered shift is not taken"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), TEXT("waiting"));
	T.Is(TEXT("The other one works"), T.Text(TEXT("agents"), TEXT("bob"), TEXT("duty")), TEXT("sweep"));
	T.Do(TEXT(R"({"do":"simulation_explain","agent":"ann"})"));
	TestTrue(TEXT("The reason is on record"), Str(*T.Result, TEXT("reason")) == TEXT("unknown") && Str(*T.Result, TEXT("alternative")) == TEXT("guard"));

	// A schedule that cannot run is refused when it is written, not when it is due.
	for (const TCHAR* Bad : {TEXT(R"("shifts":[{"from":5,"until":5,"duty":"x"}])"), TEXT(R"("shifts":[{"duty":"Bad Id"}])"), TEXT(R"("duty":"Bad Id")"), TEXT(R"("post":null)"),
		TEXT(R"("routine":[{"x":{"weight":-1}}])"), TEXT(R"("step_ids":["a","b"])"), TEXT(R"("routine":[{"x":{"wieght":1}}])"), TEXT(R"("order":["sleep"])")})
	{
		FESGRequest R;
		R.Scope = TEXT("test_world"); R.Issuer = TEXT("alice"); R.Request = TEXT("bad"); R.Now = 1;
		TestFalse(FString(TEXT("Refused: ")) + Bad, Evaluate(R, *Parse(FString::Printf(TEXT(R"({"do":"simulation_schedule","agent":"ann","duration":10,%s})"), Bad)), T.State).bAccepted);
	}

	// The same broken data in a save. The agent steps aside, tries again later and in the end waits for the host.
	auto& Wake = Ensure(Ensure(Ensure(*T.State, TEXT("simulation")), TEXT("wakes")), TEXT("ann"));
	Wake.SetField(TEXT("shifts"), Parse(TEXT(R"({"v":[{"from":9,"until":3,"duty":"guard"}]})"))->TryGetField(TEXT("v")));
	T.Settle(10);
	T.Is(TEXT("Others go on"), T.Number(TEXT("agents"), TEXT("bob"), TEXT("due")), 20);
	T.Is(TEXT("Named reason"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("stalled")), TEXT("bad_shift"));
	TestTrue(TEXT("Tried again later"), T.Number(TEXT("agents"), TEXT("ann"), TEXT("retry_at")) > 500);
	for (int64 At = 2000; At < 1000000; At *= 2) T.Settle(At);
	TestTrue(TEXT("Held for the host"), Bool(T.Row(TEXT("agents"), TEXT("ann")), TEXT("held")));
	T.Do(TEXT(R"({"do":"simulation_pending"})"), 1100000);
	TestTrue(TEXT("The host finds it"), Obj(*T.Result, TEXT("stalled")) && Str(*Obj(*T.Result, TEXT("stalled")), TEXT("agent|ann")) == TEXT("bad_shift"));
	T.Do(TEXT(R"({"do":"simulation_schedule","agent":"ann","duration":10,"duty":"rest"})"), 1100000);
	T.Settle(1100000);
	T.Is(TEXT("A new schedule works again"), T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), TEXT("rest"));
	return true;
}

/** The step of another feature that has to settle its own due work first. The fact "busy" says whether it still has some. */
static bool StrikeWhenReady(FESGContext& C, const FJsonObject&)
{
	const FJsonObject* Rules = ESG::Obj(*C.Root, TEXT("rules"));
	const FJsonObject* Facts = Rules ? ESG::Obj(*Rules, TEXT("facts")) : nullptr;
	const FJsonObject* Own = Facts ? ESG::Obj(*Facts, TEXT("alice")) : nullptr;
	return !Own || !ESG::Int(*Own, TEXT("busy")) || C.Fail(TEXT("alarm_first"));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationOthersFirst, "UnrealExtendedSQLGameplay.Simulation.WorkWaitsForDueEffects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationOthersFirst::RunTest(const FString&)
{
	using namespace ESG;
	if (!TestTrue(TEXT("A step of another feature"), FESGContext::Register(TEXT("simulation_fixture"), TEXT("fixture_strike"), &StrikeWhenReady, TEXT("> value:int?")))) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("simulation_fixture")); };
	const FString Steps = TEXT(R"([{"do":"fixture_strike"},{"do":"rule_change","key":"paid","amount":1}])");
	// Every kind of work that runs steps of an author, due at tick 100.
	const TPair<const TCHAR*,const TCHAR*> Kinds[] = {
		{TEXT("job"), TEXT(R"({"do":"simulation_register","agent":"ann"},{"do":"simulation_offer","job":"x","duty":"load","duration":100,"auto":true,"actions":STEPS},{"do":"simulation_assign_job","agent":"ann","offers":{"x":{"reachable":true}}})")},
		{TEXT("offer"), TEXT(R"({"do":"simulation_offer","job":"x","duty":"load","duration":100,"within":100,"compensate":STEPS})")},
		{TEXT("scene"), TEXT(R"({"do":"simulation_scene","scene":"x","within":900000,"roles":{"a":{"ann":true}},"program":[{"step":"wait","for":100},{"step":"act","actions":STEPS}]})")},
		{TEXT("seat"), TEXT(R"({"do":"simulation_resource","resource":"gate","capacity":1,"claim":STEPS},{"do":"simulation_ticket","ticket":"first","holder":"h","costs":{"gate":1},"wait":10,"ttl":100},{"do":"simulation_advance"},{"do":"simulation_ticket","ticket":"x","holder":"n","costs":{"gate":1},"wait":900000,"ttl":500})")},
		{TEXT("fallback"), TEXT(R"({"do":"simulation_resource","resource":"gate","capacity":1},{"do":"simulation_ticket","ticket":"first","holder":"h","costs":{"gate":1},"wait":10,"ttl":9000000},{"do":"simulation_advance"},{"do":"simulation_ticket","ticket":"x","holder":"n","costs":{"gate":1},"wait":100,"ttl":500,"fallback":STEPS})")},
		{TEXT("journey"), TEXT(R"({"do":"simulation_register","agent":"ann"},{"do":"simulation_resource","resource":"gate","capacity":1},{"do":"simulation_ticket","ticket":"x","holder":"ann","costs":{"gate":1},"wait":10,"ttl":900000},{"do":"simulation_advance"},
			{"do":"simulation_travel","agent":"ann","ticket":"x","route_revision":1,"duration":100,"origin":{"x":0,"y":0,"z":0},"goal":{"x":9,"y":0,"z":0},"complete":true,"verified":true,"auto":true,"actions":STEPS})")},
		{TEXT("happening"), TEXT(R"({"do":"simulation_define","kind":"scene","id":"song","spec":{"within":900000,"program":[{"step":"act","actions":STEPS}]}},{"do":"simulation_define","kind":"happening","id":"fair","spec":{"every":1000000,"from":100,"scenes":{"song":{}},"cast":{"singer":{"person":"kim"}}}},{"do":"simulation_happening","happening":"fair"})")}};
	const auto Tick = TEXT(R"({"do":"simulation_tick","limit":32})");
	const auto Text = [](const FJsonObject* Row) { return Row ? Json(*Row) : FString(TEXT("nothing")); };
	for (const auto& Kind : Kinds)
	{
		auto Says = [&](const TCHAR* What) { return FString(Kind.Key) + TEXT(": ") + What; };
		const FString Plan = FString(TEXT("{\"do\":[")) + FString(Kind.Value).Replace(TEXT("STEPS"), *Steps) + TEXT("]}");
		for (const bool bAtOnce : {true, false})
		{
			Simulation::Kit::FTown T(*this);
			T.Do(Plan);
			T.Settle(99);
			const int64 Before = T.Fact(TEXT("paid"));
			T.Do(TEXT(R"({"do":"rule_fact","key":"busy","value":1})"), 99);
			// The page ends, says that there is more, and nobody takes it for a fault of the work.
			T.Do(Tick, 100);
			TestTrue(Says(TEXT("The page ends in front of it")), Bool(*T.Result, TEXT("more")) && Int(*T.Result, TEXT("value")) == 100 && !T.Result->HasField(TEXT("stalled")) && T.Fact(TEXT("paid")) == Before);
			if (!bAtOnce)
			{
				// Nobody settles the other work. The host may go on asking without an end, and the pauses grow.
				int32 Pages = 0;
				for (int64 At = 1000; At < 400000; At += 1000) Pages += T.Settle(At);
				TestTrue(Says(TEXT("Rare questions")), Pages < 400 + 20);
				T.Do(TEXT(R"({"do":"simulation_pending"})"), 400000);
				TestTrue(Says(TEXT("The host can see what it waits for")), Kind.Key == FString(TEXT("seat")) ? T.Text(TEXT("tickets"), TEXT("x"), TEXT("reason")) == TEXT("alarm_first") : Text(Obj(*T.Result, TEXT("stalled"))).Contains(TEXT("alarm_first")));
			}
			const FString Rows = Text(Obj(*T.State, TEXT("simulation")));
			TestTrue(Says(TEXT("No failed try is counted")), T.Events(TEXT("simulation_stalled")) == 0 && !Rows.Contains(TEXT("\"tries\"")) && !Rows.Contains(TEXT("\"held\"")));
			const int64 Later = bAtOnce ? 100 : 460000;
			T.Do(TEXT(R"({"do":"rule_fact","key":"busy","value":0})"), bAtOnce ? 100 : 400000);
			T.Settle(Later);
			TestTrue(Says(TEXT("Done once as soon as the way is free")), T.Fact(TEXT("paid")) == Before + 1 && !Text(Obj(*T.State, TEXT("simulation"))).Contains(TEXT("\"delays\"")));
			if (bAtOnce && FString(Kind.Key) == TEXT("job")) T.Is(TEXT("At its own time"), T.Number(TEXT("jobs"), TEXT("x"), TEXT("closed_at")), 100);
		}
	}

	// One person waits for effects that nobody settles. The town goes on without a pause.
	Simulation::Kit::FTown T(*this);
	T.Do(FString(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann"},{"do":"simulation_register","agent":"bob"},{"do":"simulation_register","agent":"cid"},{"do":"simulation_schedule","agent":"cid","duration":50,"duty":"sweep"},
		{"do":"simulation_offer","job":"x","duty":"load","duration":100,"auto":true,"actions":)")) + Steps + TEXT(R"(},{"do":"simulation_offer","job":"y","duty":"dig","duration":120,"auto":true,"actions":[{"do":"rule_change","key":"dug","amount":1}]},
		{"do":"simulation_assign_job","agent":"ann","offers":{"x":{"reachable":true}}},{"do":"simulation_assign_job","agent":"bob","offers":{"y":{"reachable":true}}},{"do":"rule_fact","key":"busy","value":1}]})"));
	for (int64 At = 0; At <= 20000; At += 50)
	{
		T.Settle(At);
		if (T.Number(TEXT("agents"), TEXT("cid"), TEXT("due")) != At + 50) { AddError(FString::Printf(TEXT("The sweeper stands still at %lld"), At)); break; }
	}
	TestTrue(TEXT("Everybody else has done the work"), T.Fact(TEXT("dug")) == 1 && T.Fact(TEXT("paid")) == 0);
	// Called for the line alone, the first in it can only wait. The host gets an answer and no refusal.
	Simulation::Kit::FTown L(*this);
	L.Do(FString(TEXT(R"({"do":[{"do":"rule_fact","key":"busy","value":1},{"do":"simulation_resource","resource":"hall","capacity":4},{"do":"simulation_resource","resource":"gate","capacity":1,"claim":)")) + Steps +
		TEXT(R"(},{"do":"simulation_ticket","ticket":"a","holder":"h","costs":{"hall":1},"wait":100,"ttl":100},{"do":"simulation_ticket","ticket":"b","holder":"h","costs":{"gate":1},"wait":1000,"ttl":100},{"do":"simulation_ticket","ticket":"c","holder":"h","costs":{"hall":1},"wait":100,"ttl":100}]})"));
	L.Do(TEXT(R"({"do":"simulation_advance"})"));
	TestTrue(TEXT("The one before it is served"), Bool(*L.Result, TEXT("more")) && Arr(*L.Result, TEXT("grants")).Num() == 1);
	L.Do(TEXT(R"({"do":"simulation_advance"})"));
	TestTrue(TEXT("Then the one behind it"), !Bool(*L.Result, TEXT("more")) && Arr(*L.Result, TEXT("grants")).Num() == 1 && L.Text(TEXT("tickets"), TEXT("b"), TEXT("reason")) == TEXT("alarm_first"));
	L.Do(TEXT(R"({"do":[{"do":"rule_fact","key":"busy","value":0},{"do":"simulation_advance"}]})"), 100);
	TestTrue(TEXT("Then it gets its place"), Arr(*L.Result, TEXT("grants")).Num() == 1 && L.Fact(TEXT("paid")) == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationCrowdExpiry, "UnrealExtendedSQLGameplay.Simulation.CrowdLosesPlacesTogether",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationCrowdExpiry::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::CheckAgenda(true);
	ON_SCOPE_EXIT { Simulation::CheckAgenda(false); };
	// More travellers than one plan has events lose their places at once: by time, and because the square closes.
	for (const bool bClose : {false, true})
	{
		Simulation::Kit::FTown T(*this);
		T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"square","capacity":400},{"do":"simulation_resource","resource":"well","capacity":1}]})"));
		static constexpr int32 People = 300;
		for (int32 First = 0; First < People; First += 50)
		{
			FString Plan, Go;
			for (int32 I = First; I < First + 50; ++I)
			{
				Plan += FString::Printf(TEXT(R"({"do":"simulation_register","agent":"p%d"},{"do":"simulation_ticket","ticket":"t%d","holder":"p%d","costs":{"square":1},"wait":50,"ttl":1000},)"), I, I, I);
				Go += FString::Printf(TEXT(R"({"do":"simulation_travel","agent":"p%d","ticket":"t%d","route_revision":1,"duration":900,"origin":{"x":0,"y":0,"z":0},"goal":{"x":900,"y":0,"z":0},"complete":true,"verified":true},)"), I, I);
			}
			T.Do(FString::Printf(TEXT(R"({"do":[%s{"do":"simulation_advance","limit":128}]})"), *Plan));
			T.Do(FString::Printf(TEXT(R"({"do":[%s{"do":"rule_now"}]})"), *Go));
		}
		T.Do(TEXT(R"({"do":"simulation_ticket","ticket":"drink","holder":"p0","costs":{"well":1},"wait":100000,"ttl":100000})"), bClose ? 100 : 0);
		if (bClose)
		{
			T.Do(TEXT(R"({"do":"simulation_resource","resource":"square","generation":2,"capacity":10})"), 100);
			TestTrue(TEXT("The rest follows in pages"), Bool(*T.Result, TEXT("more")));
			T.Refuse(TEXT("stale_destination"), TEXT(R"({"do":"simulation_lease","ticket":"t0","holder":"p0","fence":1,"action":"renew","verified":true,"route_revision":1})"), 100);
		}
		const int32 Pages = T.Settle(bClose ? 100 : 5000);
		TestTrue(TEXT("Several bounded pages"), Pages > 1);
		int32 Waiting = 0;
		for (int32 I = 0; I < People; ++I) Waiting += T.Text(TEXT("agents"), FString::Printf(TEXT("p%d"), I), TEXT("duty")) == TEXT("waiting");
		T.Is(TEXT("Everybody stands still"), Waiting, People);
		T.Is(TEXT("Everybody stopped at the right place"), Int(*Obj(T.Row(TEXT("agents"), TEXT("p7")), TEXT("position")), TEXT("x")), bClose ? 100 : 900);
		T.Is(TEXT("The square is empty"), T.Number(TEXT("buckets"), TEXT("square"), TEXT("used")), 0);
		T.Is(TEXT("Another queue was served meanwhile"), T.Text(TEXT("tickets"), TEXT("drink"), TEXT("state")), TEXT("reserved"));
		T.Do(TEXT(R"({"do":[{"do":"simulation_ticket","ticket":"again","holder":"p1","costs":{"square":2},"wait":50,"ttl":50},{"do":"simulation_advance"}]})"), 5000);
		T.Is(TEXT("The square serves again"), Arr(*T.Result, TEXT("grants")).Num(), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationFlatRows, "UnrealExtendedSQLGameplay.Simulation.TownStaysFlat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationFlatRows::RunTest(const FString&)
{
	using namespace ESG;
	// 32 residents, ten decisions a second. They sweep, talk, queue at the well and finish small jobs.
	TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
	int32 Serial = 0;
	auto Run = [&](const FString& Plan, int64 At, bool bCheck = true)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world"); R.Issuer = TEXT("alice"); R.Request = TEXT("r") + LexToString(++Serial); R.Now = At;
		const auto Reply = Evaluate(R, *Parse(Plan), State);
		if (bCheck) TestTrue(Plan.Left(200) + TEXT(" ") + Reply.Reason, Reply.bAccepted);
		return Reply;
	};
	Run(TEXT(R"({"do":[{"do":"simulation_resource","resource":"well","capacity":2},{"do":"simulation_resource","resource":"desk","capacity":1},
		{"do":"simulation_define","kind":"routine","id":"day","spec":{"step_ids":["work","rest"],"steps":[{"sweep":{"weight":3},"talk":{"weight":2},"desk":{"post":"desk"}},{"sit":{},"walk":{"chance":500000}}]}}]})"), 0);
	FString Plan;
	for (int32 I = 0; I < 32; ++I)
		Plan += FString::Printf(TEXT(R"({"do":"simulation_register","agent":"r%d","role":"resident","seed":%d},{"do":"simulation_schedule","agent":"r%d","due":%d,"duration":3200,"routine":"day","order":["shift","jobs","routine"]},)"), I, I, I, I * 100);
	Run(FString::Printf(TEXT(R"({"do":[%s{"do":"rule_now"}]})"), *Plan), 0);
	auto Rows = [&]
	{
		int32 Total = 0;
		for (const auto& Family : Obj(*State, TEXT("simulation"))->Values) if (Family.Value->Type == EJson::Object) Total += Family.Value->AsObject()->Values.Num();
		return Total;
	};
	const int64 Length = Simulation::Kit::Rounds(480000, 60000);
	int32 AtHalf = 0, Decisions = 0, Ticks = 0;
	TArray<double> Pace;
	for (int64 At = 100; At <= Length; At += 100)
	{
		if (At % 1000 == 0)
		{
			const int64 N = At / 1000;
			Run(FString::Printf(TEXT(R"({"do":[{"do":"simulation_ticket","ticket":"w%lld","holder":"r%lld","costs":{"well":1},"wait":4000,"ttl":1500},
				{"do":"simulation_offer","job":"j%lld","duty":"carry","duration":700,"auto":true,"within":5000,"priority":2,"actions":[{"do":"rule_change","key":"pay","amount":1}]}]})"), N, N % 32, N), At);
		}
		const double Start = FPlatformTime::Seconds();
		const auto Reply = Run(TEXT(R"({"do":"simulation_tick","limit":32})"), At, false);
		Simulation::NextOfCommitted(*State, At);
		Pace.Add(FPlatformTime::Seconds() - Start);
		++Ticks;
		if (!Reply.bAccepted) { AddError(Reply.Reason); return false; }
		for (const auto& E : Reply.Events) Decisions += Str(*E->AsObject(), TEXT("event")) == TEXT("activity_changed");
		// Enough for the ended records to have reached their number.
		if (At == Length * 3 / 4) AtHalf = Rows();
	}
	const int32 AtEnd = Rows();
	Simulation::Kit::CheckNamesOfEvents(*this, *State);
	TestTrue(TEXT("Residents were busy"), Decisions > Ticks * 9 / 10);
	TestTrue(FString::Printf(TEXT("Rows stay flat: %d and %d"), AtHalf, AtEnd), (Length < 480000 || FMath::Abs(AtEnd - AtHalf) <= 80) && AtEnd < 800);
	const auto* Facts = Obj(*Obj(*Obj(*State, TEXT("rules")), TEXT("facts")), TEXT("alice"));
	TestTrue(TEXT("Every job was paid once"), Facts && Int(*Facts, TEXT("pay")) >= Length / 1000 - 10 && Int(*Facts, TEXT("pay")) <= Length / 1000);
	AddInfo(FString::Printf(TEXT("town residents=32 ticks=%d activities=%d rows=%d %s"), Ticks, Decisions, AtEnd, *Simulation::Kit::Pace(Pace)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationCrowdedTown, "UnrealExtendedSQLGameplay.Simulation.CrowdedTownKeepsUp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationCrowdedTown::RunTest(const FString&)
{
	using namespace ESG;
	// Three hundred residents, a thousand people in front of a closed gate and three hundred open offers.
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"gate","capacity":400},{"do":"simulation_resource","resource":"gate","capacity":0},{"do":"simulation_resource","resource":"well","capacity":5},
		{"do":"simulation_define","kind":"routine","id":"day","spec":{"steps":[{"sweep":{"weight":3},"talk":{"weight":2},"sit":{}}]}}]})"));
	for (int32 First = 0; First < 1000; First += 100)
	{
		FString Plan;
		for (int32 I = First; I < First + 100; ++I) Plan += FString::Printf(TEXT(R"({"do":"simulation_ticket","ticket":"t%d","holder":"visitor_%d","costs":{"gate":1},"wait":%d,"ttl":500},)"), I, I, I < 900 ? 900000 : 5000 + I);
		T.Do(FString::Printf(TEXT(R"({"do":[%s{"do":"rule_now"}]})"), *Plan));
	}
	for (int32 First = 0; First < 300; First += 60)
	{
		FString Plan;
		for (int32 I = First; I < First + 60; ++I)
			Plan += FString::Printf(TEXT(R"({"do":"simulation_register","agent":"r%d","seed":%d},{"do":"simulation_schedule","agent":"r%d","due":%d,"duration":3000,"routine":"day"},{"do":"simulation_offer","job":"j%d","duty":"carry","duration":100,"within":%d},)"),
				I, I, I, I * 10, I, I < 250 ? 900000 : 5000 + I);
		T.Do(FString::Printf(TEXT(R"({"do":[%s{"do":"rule_now"}]})"), *Plan));
	}
	// The same ten seconds three times. The best time of each tick is the one that other programs disturbed least.
	const auto Start = T.State;
	TArray<double> Pace;
	int32 Ticks = 0;
	for (int32 Round = 0; Round < Simulation::Kit::Rounds(3, 1); ++Round)
	{
		T.State = Start;
		Ticks = 0;
		bool bOpened = false;
		for (int64 At = 0; At <= 10000; At += Simulation::Kit::Rounds(33, 330), ++Ticks)
		{
			if (!bOpened && At >= 6600) T.Do(TEXT(R"({"do":"simulation_resource","resource":"gate","capacity":400})"), At);
			bOpened |= At >= 6600;
			FESGRequest R;
			R.Scope = TEXT("test_world"); R.Issuer = TEXT("alarm"); R.Request = TEXT("t") + LexToString(Ticks); R.Now = At;
			const auto Plan = Parse(TEXT(R"({"do":"simulation_tick","limit":32})"));
			const double Before = FPlatformTime::Seconds();
			const auto Reply = Evaluate(R, *Plan, T.State);
			// In play the alarm asks for the next tick after every commit.
			const int64 Next = Simulation::NextOfCommitted(*T.State, At);
			const double Took = FPlatformTime::Seconds() - Before;
			if (Pace.IsValidIndex(Ticks)) Pace[Ticks] = FMath::Min(Pace[Ticks], Took);
			else Pace.Add(Took);
			if (!TestTrue(TEXT("Every page is accepted ") + Reply.Reason, Reply.bAccepted) || !TestEqual(TEXT("The alarm knows the next due tick"), Next, Simulation::NextByLooking(*T.State))) return false;
		}
	}
	T.Settle(10000);
	T.Is(TEXT("Everybody goes on deciding"), T.Number(TEXT("agents"), TEXT("r7"), TEXT("ordinal")), 4);
	T.Is(TEXT("Everybody who still waited was let in, the last one at last"), T.Number(TEXT("tickets"), TEXT("t899"), TEXT("fence")), 900);
	T.Is(TEXT("Nobody waits any more"), T.Count(TEXT("tickets")), 0);
	T.Is(TEXT("Offers that ran out have gone"), T.Count(TEXT("jobs")), 250);
	T.Is(TEXT("Nothing is left behind"), Simulation::NextDue(*T.State, 10000) > 10000, true);
	AddInfo(FString::Printf(TEXT("crowded town residents=300 tickets=1000 offers=300 ticks=%d %s"), Ticks, *Simulation::Kit::Pace(Pace)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationFrames, "UnrealExtendedSQLGameplay.Simulation.SameWorldAtAnyFrameRate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationFrames::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::CheckAgenda(true);
	ON_SCOPE_EXIT { Simulation::CheckAgenda(false); };
	// Decisions, jobs, a queue, a journey, a scene and a need. Only the number of updates per second differs.
	TArray<FString> Reference;
	int64 Pay = 0;
	for (const int32 Rate : {120, 60, 30, 15, 2})
	{
		Simulation::Kit::FTown T(*this);
		T.Do(TEXT(R"({"do":[
			{"do":"simulation_resource","resource":"gate","capacity":1},
			{"do":"simulation_define","kind":"activity","id":"carry","spec":{"needs":{"tired":7}}},
			{"do":"simulation_define","kind":"activity","id":"rest","spec":{"needs":{"tired":-20}}},
			{"do":"simulation_define","kind":"activity","id":"walk","spec":{}},
			{"do":"simulation_register","agent":"ann","seed":5,"order":["jobs","routine"]},{"do":"simulation_register","agent":"bob","seed":9},{"do":"simulation_register","agent":"cat","seed":3},
			{"do":"simulation_need","agent":"ann","need":"tired","rate":1,"per":10,"high":300,"interrupt":true},
			{"do":"simulation_schedule","agent":"ann","duration":130,"routine":[{"rest":{"weight":1},"walk":{"weight":1}}]},
			{"do":"simulation_ticket","ticket":"one","holder":"bob","costs":{"gate":1},"wait":100,"ttl":400},
			{"do":"simulation_ticket","ticket":"two","holder":"cat","costs":{"gate":1},"wait":1000,"ttl":300},
			{"do":"simulation_resource","resource":"seat","capacity":1},
			{"do":"simulation_ticket","ticket":"s1","holder":"p1","costs":{"seat":1},"wait":100,"ttl":40},{"do":"simulation_ticket","ticket":"s2","holder":"p2","costs":{"seat":1},"wait":60,"ttl":30},
			{"do":"simulation_ticket","ticket":"s3","holder":"p3","costs":{"seat":1},"wait":65,"ttl":30},
			{"do":"simulation_advance"},
			{"do":"simulation_travel","agent":"bob","ticket":"one","route_revision":1,"duration":170,"origin":{"x":0,"y":0,"z":0},"goal":{"x":170,"y":0,"z":0},"complete":true,"verified":true,"auto":true,
				"actions":[{"do":"rule_change","key":"arrived","amount":1}]},
			{"do":"simulation_scene","scene":"talk","roles":{"a":{"dan":true},"b":{"eve":true}},"within":2000,"program":[
				{"step":"line","line":"hello","role":"a","for":90},{"step":"parallel","branches":[[{"step":"wait","for":210}],[{"step":"cue","cue":"bell","for":70}]]},
				{"step":"act","actions":[{"do":"rule_change","key":"talks","amount":1}]}]}]})"));
		for (int32 I = 0; I < 6; ++I)
			T.Do(FString::Printf(TEXT(R"({"do":"simulation_offer","job":"job_%d","duty":"carry","duration":%d,"auto":true,"priority":%d,"actions":[{"do":"rule_change","key":"pay","amount":1}]})"), I, 60 + 7 * I, I % 3));
		TArray<FString> Trace;
		const int64 First = Int(*Obj(*T.State, TEXT("rules")), TEXT("seq"));
		for (int32 Frame = 1; ; ++Frame)
		{
			const int64 Now = FMath::Min<int64>(2000, Frame * 1000 / Rate);
			T.Settle(Now);
			if (Now == 2000) break;
		}
		const FJsonObject& Log = *Obj(*Obj(*T.State, TEXT("rules")), TEXT("history"));
		for (int64 Seq = First + 1; Seq <= Int(*Obj(*T.State, TEXT("rules")), TEXT("seq")); ++Seq) Trace.Add(Json(*Obj(Log, LexToString(Seq))));
		T.Is(TEXT("Jobs paid"), T.Fact(TEXT("pay")), 6);
		T.Is(TEXT("One arrival"), T.Fact(TEXT("arrived")), 1);
		T.Is(TEXT("One talk"), T.Fact(TEXT("talks")), 1);
		Simulation::Kit::CheckNamesOfEvents(*this, *T.State);
		// The seat became free while the second one was still waiting. A late update must not cost the place.
		T.Is(TEXT("Served in time"), T.Number(TEXT("tickets"), TEXT("s2"), TEXT("fence")) > 0, true);
		T.Is(TEXT("Waited in vain"), T.Number(TEXT("tickets"), TEXT("s3"), TEXT("fence")), -1);
		if (Reference.IsEmpty()) { Reference = Trace; Pay = T.Fact(TEXT("pay")); }
		else if (!TestTrue(FString::Printf(TEXT("The same events at %d updates per second"), Rate), Trace == Reference))
		{
			for (int32 I = 0; I < FMath::Max(Trace.Num(), Reference.Num()); ++I)
				if (!Trace.IsValidIndex(I) || !Reference.IsValidIndex(I) || Trace[I] != Reference[I])
				{
					AddInfo(TEXT("First difference: ") + (Reference.IsValidIndex(I) ? Reference[I] : FString(TEXT("none"))) + TEXT("  against  ") + (Trace.IsValidIndex(I) ? Trace[I] : FString(TEXT("none"))));
					break;
				}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationAlarm, "UnrealExtendedSQLGameplay.Simulation.NextDueMovesOn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationAlarm::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	auto Next = [&](int64 At) { return Simulation::NextDue(*T.State, At); };
	T.Is(TEXT("Nothing in an empty world"), Next(0), -1);
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"desk","capacity":1},{"do":"simulation_ticket","ticket":"one","costs":{"desk":1},"wait":50,"ttl":30}]})"));
	T.Is(TEXT("A free place is due at once"), Next(0), 0);
	T.Settle(0);
	T.Is(TEXT("Then the end of the lease"), Next(0), 30);
	T.Settle(30);
	T.Is(TEXT("Then nothing"), Next(30), -1);
	// A place whose admission belongs to the host never rings.
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"stage","capacity":1,"admission":"host"},{"do":"simulation_ticket","ticket":"two","costs":{"stage":1},"wait":50,"ttl":30}]})"), 40);
	T.Is(TEXT("Only the wait has an end"), Next(40), 90);
	T.Do(TEXT(R"({"do":"simulation_advance"})"), 40);
	T.Is(TEXT("The host grants it"), Arr(*T.Result, TEXT("grants")).Num(), 1);
	// Work that is refused moves its deadline, too.
	T.Do(TEXT(R"({"do":"simulation_offer","job":"late","duty":"wash","duration":5,"within":10,"compensate":[{"do":"rule_change","key":"purse","amount":-3}]})"), 100);
	T.Settle(110);
	T.Is(TEXT("The offer has ended"), T.Text(TEXT("jobs"), TEXT("late"), TEXT("state")), TEXT("offered"));
	TestTrue(TEXT("Tried again later"), Next(110) > 110);
	T.Do(TEXT(R"({"do":[{"do":"rule_fact","key":"purse","value":5},{"do":"simulation_resolve","kind":"job","id":"late"}]})"), 120);
	T.Settle(120);
	T.Is(TEXT("Expired with its consequence"), T.Text(TEXT("jobs"), TEXT("late"), TEXT("state")), TEXT("expired"));
	T.Is(TEXT("Paid once"), T.Fact(TEXT("purse")), 2);
	return true;
}
#endif
