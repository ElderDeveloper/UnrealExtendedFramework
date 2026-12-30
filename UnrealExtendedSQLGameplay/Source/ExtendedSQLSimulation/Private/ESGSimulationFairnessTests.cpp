// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"
#include "ESGSimulationPlaces.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationChance, "UnrealExtendedSQLGameplay.Simulation.ChanceBelongsToTheThing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationChance::RunTest(const FString&)
{
	using namespace ESG;
	// Sixteen jobs win or cost money, and nobody has any. Being refused must not draw again until everybody has won.
	Simulation::Kit::FTown J(*this);
	for (int32 I = 0; I < 16; ++I)
		J.Do(FString::Printf(TEXT(R"({"do":[{"do":"simulation_register","agent":"a%d"},{"do":"simulation_offer","job":"j%d","duty":"dig","duration":1000,"auto":true,"actions":[{"when":{"chance":0.5},
			"then":[{"do":"rule_change","key":"purse","amount":-5}],"else":[{"do":"rule_change","key":"won","amount":1}]}]},{"do":"simulation_assign_job","agent":"a%d","offers":{"j%d":{"reachable":true}}}]})"), I, I, I, I));
	J.Settle(1000);
	const int64 Won = J.Fact(TEXT("won"));
	TestTrue(TEXT("Some win and some do not"), Won > 0 && Won < 16);
	for (int64 At = 2000; At <= 256000; At *= 2) J.Settle(At);
	J.Is(TEXT("Asking again is no second draw"), J.Fact(TEXT("won")), Won);

	// The same for steps that stay owed after a wait ran out.
	Simulation::Kit::FTown W(*this);
	for (int32 I = 0; I < 16; ++I)
		W.Do(FString::Printf(TEXT(R"({"do":[{"do":"simulation_resource","resource":"d%d","capacity":1},{"do":"simulation_ticket","ticket":"in%d","holder":"x","costs":{"d%d":1},"wait":10,"ttl":9000000},{"do":"simulation_tick"},
			{"do":"simulation_ticket","ticket":"t%d","holder":"y","costs":{"d%d":1},"wait":1000,"ttl":1000,"fallback":[{"when":{"chance":0.5},"then":[{"do":"rule_change","key":"purse","amount":-5}],"else":[{"do":"rule_change","key":"won","amount":1}]}]}]})"), I, I, I, I, I));
	W.Settle(1000);
	const int64 Lucky = W.Fact(TEXT("won"));
	TestTrue(TEXT("Different people, different luck"), Lucky > 0 && Lucky < 16);
	for (int64 At = 2000; At <= 256000; At *= 2) W.Settle(At);
	W.Is(TEXT("Owed steps keep their draw"), W.Fact(TEXT("won")), Lucky);

	// Sixteen people come in together. Each has a chance of its own for the seat at the window.
	Simulation::Kit::FTown H(*this);
	FString Plan = TEXT(R"({"do":[{"do":"simulation_resource","resource":"hall","capacity":16,"claim":[{"when":{"chance":0.5},"then":[{"do":"rule_change","key":"window","amount":1}]}]})");
	for (int32 I = 0; I < 16; ++I) Plan += FString::Printf(TEXT(R"(,{"do":"simulation_ticket","ticket":"t%d","holder":"h%d","costs":{"hall":1},"wait":100,"ttl":100})"), I, I);
	H.Do(Plan + TEXT("]}"));
	H.Settle(0);
	TestTrue(TEXT("Not all of them sit at the window, and not none"), H.Fact(TEXT("window")) > 0 && H.Fact(TEXT("window")) < 16);

	// The bag is full, and a bad prize would have to go into it. Another name for the operation brings no better prize.
	Simulation::Kit::FTown P(*this);
	Ensure(*P.State, TEXT("rules")).SetNumberField(TEXT("secret"), 4711);
	P.Do(TEXT(R"({"do":"simulation_production","resource":"box","action":"open","unit":"prize","balance":64})"));
	auto Take = [](int32 Prize, int32 Name)
	{
		return FString::Printf(TEXT(R"({"do":"simulation_production","resource":"box","action":"withdraw","operation":"p%d_%d","applied":0,"through":0,"amount":1,"recipient":"kim","actions":[
			{"when":{"chance":0.5},"then":[{"do":"rule_change","key":"room","amount":-1}],"else":[{"do":"rule_change","key":"good","amount":1}]}]})"), Prize, Name);
	};
	int32 Good = 0, Bad = 0;
	for (int32 Prize = 0; Prize < 24; ++Prize)
	{
		if (P.Try(Take(Prize, 0))) { ++Good; continue; }
		++Bad;
		for (int32 Name = 1; Name < 6; ++Name) TestFalse(TEXT("Still the bad prize"), P.Try(Take(Prize, Name)));
		// With room for it the box goes on.
		P.Do(TEXT(R"({"do":"rule_change","owner":"kim","key":"room","amount":1})"));
		P.Do(Take(Prize, 9));
	}
	TestTrue(FString::Printf(TEXT("Good and bad prizes: %d %d"), Good, Bad), Good > 4 && Bad > 4 && P.Fact(TEXT("good"), TEXT("kim")) == Good && P.Fact(TEXT("room"), TEXT("kim")) == 0);

	// A month of sales, settled in one call or day by day, sells the same.
	TArray<int64> Sold;
	for (const int32 Days : {32, 1})
	{
		Simulation::Kit::FTown S(*this);
		// Two worlds with one secret.
		Ensure(*S.State, TEXT("rules")).SetNumberField(TEXT("secret"), 4711);
		FString Timeline;
		for (int32 Day = 1; Day <= 32; ++Day)
			Timeline += FString::Printf(TEXT(R"(%s{"to":%d,"sale":{"when":{"chance":0.5},"gross":1,"actions":[{"when":{"chance":0.5},"then":[{"do":"rule_change","key":"gift","amount":1}]}]}})"), Day > 1 ? TEXT(",") : TEXT(""), Day * 10);
		for (int32 Day = Days; Day <= 32; Day += Days)
			S.Do(FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"month","from":0,"to":%d,"limit":128,"timeline":[%s]})"), Day * 10, *Timeline), 400);
		Sold.Add(S.Number(TEXT("intervals"), TEXT("month"), TEXT("sales")));
		Sold.Add(S.Fact(TEXT("gift")));
	}
	TestTrue(FString::Printf(TEXT("Any cut gives the same: %lld %lld, %lld %lld"), Sold[0], Sold[1], Sold[2], Sold[3]), Sold[0] == Sold[2] && Sold[1] == Sold[3] && Sold[0] > 0 && Sold[0] < 32 && Sold[1] < Sold[0]);

	// The alternatives of one decision do not stand or fall together.
	Simulation::Kit::FTown D(*this);
	D.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann"},{"do":"simulation_schedule","agent":"ann","duration":10,"routine":[{"a":{"when":{"chance":0.5}},"b":{"when":{"chance":0.5}},"c":{"when":{"chance":0.5}}}]}]})"));
	for (int64 At = 0; At < 200; At += 10) D.Settle(At);
	TMap<int64,TPair<int32,int32>> Draws;
	for (const auto& Pair : Obj(*Obj(*D.State, TEXT("rules")), TEXT("history"))->Values)
	{
		const FJsonObject& Event = *Pair.Value->AsObject();
		if (Str(Event, TEXT("event")) != TEXT("chance_drawn")) continue;
		auto& Count = Draws.FindOrAdd(Int(Event, TEXT("at")));
		++(Bool(Event, TEXT("won")) ? Count.Key : Count.Value);
	}
	int32 Mixed = 0;
	for (const auto& Pair : Draws) Mixed += Pair.Value.Key > 0 && Pair.Value.Value > 0;
	TestTrue(FString::Printf(TEXT("%d of %d decisions had both"), Mixed, Draws.Num()), Draws.Num() == 20 && Mixed > 5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationSlept, "UnrealExtendedSQLGameplay.Simulation.SleptWorldLivesThroughTheDays",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationSlept::RunTest(const FString&)
{
	using namespace ESG;
	// Ann skips the hours that nobody has watched, Bob does not. They share a desk, and a singer has a place in the market.
	TArray<FString> Served;
	for (const int64 Step : {500, 1000, 90000})
	{
		Simulation::Kit::FTown T(*this);
		T.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann","seed":1},{"do":"simulation_register","agent":"bob","seed":2},{"do":"simulation_register","agent":"kim","seed":3},
			{"do":"simulation_schedule","agent":"ann","duration":2000,"missed":"latest","shifts":[{"duty":"serve","post":"desk","from":8000,"until":16000,"every":24000}],"routine":[{"rest":{}}]},
			{"do":"simulation_schedule","agent":"bob","duration":2000,"shifts":[{"duty":"serve","post":"desk","from":16000,"until":24000,"every":24000}],"routine":[{"rest":{}}]},
			{"do":"simulation_define","kind":"scene","id":"song","spec":{"program":[{"step":"wait","for":100}]}},{"do":"simulation_define","kind":"happening","id":"market","spec":{"every":24000,"from":12000,"scenes":{"song":{}},"cast":{"singer":{"person":"kim"}}}},
			{"do":"simulation_schedule","agent":"kim","duration":4000,"duty":"train"},{"do":"simulation_happening","happening":"market"}]})"));
		for (int64 At = 0; At < 90000; At += Step) T.Settle(At, 64);
		T.Settle(90000, 64);
		int32 Bob = 0, Kim = 0;
		for (const auto& Pair : Obj(*Obj(*T.State, TEXT("rules")), TEXT("history"))->Values)
		{
			const FJsonObject& Event = *Pair.Value->AsObject();
			Bob += Str(Event, TEXT("agent")) == TEXT("bob") && Str(Event, TEXT("duty")) == TEXT("serve");
			Kim += Str(Event, TEXT("agent")) == TEXT("kim") && Str(Event, TEXT("duty")) == TEXT("train");
		}
		Served.Add(FString::Printf(TEXT("bob %d %s due %lld, ann %s due %lld"), Bob, *T.Text(TEXT("agents"), TEXT("bob"), TEXT("duty")), T.Number(TEXT("agents"), TEXT("bob"), TEXT("due")),
			*T.Text(TEXT("agents"), TEXT("ann"), TEXT("duty")), T.Number(TEXT("agents"), TEXT("ann"), TEXT("due"))));
		TestTrue(FString::Printf(TEXT("The singer trains between the markets: %d"), Kim), Kim >= 20);
	}
	TestTrue(TEXT("Watched twice: ") + Served[0] + TEXT(" / ") + Served[1], Served[0] == Served[1]);
	TestTrue(TEXT("Watched and slept: ") + Served[0] + TEXT(" / ") + Served[2], Served[0] == Served[2] && Served[0].StartsWith(TEXT("bob 14 ")));
	return true;
}

/** The rule of the line, written down as plainly as possible: look at every tick, one after another, at everybody, and
 * serve the first one who can be served. */
struct FPlainGrant
{
	int64 At = -1;
	FString Key;
	TArray<FString> Passed;
};
static FPlainGrant PlainWalk(const FJsonObject& Root, int64 Last)
{
	using namespace ESG;
	struct FOne { FString Key; const FJsonObject* T; int64 From, At; bool bRoom, bPossible; };
	const FJsonObject& Known = *Obj(Root, TEXT("simulation"));
	const FJsonObject &Tickets = *Obj(Known, TEXT("tickets")), &Places = *Obj(Known, TEXT("buckets"));
	TSet<int64> Moments;
	TArray<FOne> Line;
	for (const auto& Pair : Tickets.Values)
	{
		const FJsonObject& T = *Pair.Value->AsObject();
		if (Str(T, TEXT("state")) != TEXT("waiting")) continue;
		// Somebody without room has a claim from the arrival on. Whoever has room waits for the last change of the place.
		const int64 From = FMath::Max3(Int(T, TEXT("enqueued")), Int(T, TEXT("from")), Int(T, TEXT("retry_at")));
		FOne One{FString(*Pair.Key), &T, From, From, true, true};
		int64 Changed = 0;
		for (const auto& Cost : Obj(T, TEXT("costs"))->Values)
		{
			const FJsonObject& Place = *Obj(Places, FString(*Cost.Key));
			One.bRoom &= int64(Cost.Value->AsNumber()) <= Int(Place, TEXT("capacity")) - Int(Place, TEXT("used"));
			One.bPossible &= int64(Cost.Value->AsNumber()) <= Int(Place, TEXT("capacity"));
			Changed = FMath::Max(Changed, Int(Place, TEXT("changed_at")));
		}
		if (One.bRoom) One.At = FMath::Max(One.At, Changed);
		Line.Add(One);
		Moments.Add(One.At);
		Moments.Add(FMath::Max(One.At, Int(T, TEXT("enqueued")) + (100 - Int(T, TEXT("priority"))) * 1000));
	}
	Moments.Sort([](int64 L, int64 R) { return L < R; });
	for (const int64 Tick : Moments)
	{
		if (Tick > Last) break;
		auto Score = [&](const FOne& W) { return FMath::Min<int64>(100000, Int(*W.T, TEXT("priority")) * 1000 + Tick - Int(*W.T, TEXT("enqueued"))); };
		Line.Sort([&](const FOne& L, const FOne& R) { return Score(L) == Score(R) ? Int(*L.T, TEXT("sequence")) < Int(*R.T, TEXT("sequence")) : Score(L) > Score(R); });
		TSet<FString> Kept;
		TArray<const FOne*> Before;
		for (const FOne& W : Line)
		{
			if (W.From > Tick || Int(*W.T, TEXT("until")) <= Tick) continue;
			const bool bKeeps = Int(*W.T, TEXT("skips")) >= 3;
			if (W.At > Tick)
			{
				// There was no room for this one yet. After three others it has kept what there was.
				if (bKeeps) for (const auto& Cost : Obj(*W.T, TEXT("costs"))->Values) Kept.Add(FString(*Cost.Key));
				continue;
			}
			bool bKept = false;
			for (const auto& Cost : Obj(*W.T, TEXT("costs"))->Values) bKept |= Kept.Contains(FString(*Cost.Key));
			if (W.bRoom && !bKept)
			{
				FPlainGrant Out{Tick, W.Key};
				for (const FOne* One : Before)
					for (const auto& Cost : Obj(*W.T, TEXT("costs"))->Values) if (Obj(*One->T, TEXT("costs"))->HasField(Cost.Key)) Out.Passed.AddUnique(One->Key);
				return Out;
			}
			if (!W.bPossible) continue;
			Before.Add(&W);
			if (!W.bRoom && bKeeps) for (const auto& Cost : Obj(*W.T, TEXT("costs"))->Values) Kept.Add(FString(*Cost.Key));
		}
	}
	return {};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationPlainWalk, "UnrealExtendedSQLGameplay.Simulation.QueueServesLikeAPlainWalk",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationPlainWalk::RunTest(const FString&)
{
	using namespace ESG;
	int32 Served = 0, Waited = 0, Ceilings = 0;
	for (int32 World = 0; World < Simulation::Kit::Rounds(3000, 300); ++World)
	{
		// Two places, some of them half full, and a line of people with every kind of history.
		FRandomStream Dice(World);
		auto Root = MakeShared<FJsonObject>();
		FJsonObject &State = Ensure(*Root, TEXT("simulation")), &Places = Ensure(State, TEXT("buckets")), &Tickets = Ensure(State, TEXT("tickets"));
		State.SetNumberField(TEXT("layout"), 3);
		for (const TCHAR* Name : {TEXT("hall"), TEXT("yard")})
		{
			FJsonObject& Place = Ensure(Places, Name);
			Place.SetNumberField(TEXT("capacity"), Dice.RandRange(1, 5));
			Place.SetNumberField(TEXT("used"), Dice.RandRange(0, FMath::Min(3, int32(Int(Place, TEXT("capacity"))))));
			Place.SetNumberField(TEXT("changed_at"), Dice.RandRange(0, 60) * 1000);
		}
		// When the first wait ends, the world looks at the line again. Compare the time before it.
		int64 Last = 1000000;
		for (int32 I = Dice.RandRange(1, 12); I > 0; --I)
		{
			FJsonObject& T = Ensure(Tickets, FString::Printf(TEXT("t%d"), I));
			const int64 Enqueued = Dice.RandRange(0, 120) * 500;
			T.SetStringField(TEXT("state"), TEXT("waiting"));
			T.SetNumberField(TEXT("sequence"), I);
			T.SetNumberField(TEXT("enqueued"), Enqueued);
			const int64 Until = Enqueued + Dice.RandRange(60, 400) * 1000;
			T.SetNumberField(TEXT("until"), Until);
			Last = FMath::Min(Last, Until - 1);
			T.SetNumberField(TEXT("priority"), Dice.FRand() < .5f ? 0 : Dice.RandRange(0, 100));
			if (Dice.FRand() < .3f) T.SetNumberField(TEXT("skips"), Dice.RandRange(1, 4));
			if (Dice.FRand() < .2f) T.SetNumberField(TEXT("retry_at"), Enqueued + Dice.RandRange(1, 90) * 500);
			if (Dice.FRand() < .2f) T.SetNumberField(TEXT("from"), Enqueued + Dice.RandRange(1, 90) * 500);
			FJsonObject& Costs = Ensure(T, TEXT("costs"));
			if (Dice.FRand() < .8f) Costs.SetNumberField(TEXT("hall"), Dice.RandRange(1, 5));
			if (Costs.Values.IsEmpty() || Dice.FRand() < .3f) Costs.SetNumberField(TEXT("yard"), Dice.RandRange(1, 5));
		}
		auto Quick = Simulation::LookAtQueue(*Root, 64, Last);
		if (Quick.At > Last) Quick = Simulation::FQueue();
		// Everybody whom one page serves, but with a new look after each of them.
		Simulation::FQueue Plain;
		const auto Line = Clone(*Root);
		for (;;)
		{
			const auto One = PlainWalk(*Line, Last);
			if (One.At < 0 || (Plain.At >= 0 && One.At > Plain.At)) break;
			if (One.At < Plain.At) AddError(FString::Printf(TEXT("World %d: %s should have come first"), World, *One.Key));
			Plain.At = One.At;
			Plain.Grants.Add(One.Key);
			Plain.Passed.Add(One.Passed);
			FJsonObject& Known = Ensure(*Line, TEXT("simulation"));
			for (const auto& Cost : Obj(*Obj(*Obj(Known, TEXT("tickets")), One.Key), TEXT("costs"))->Values)
			{
				FJsonObject& Place = Ensure(Ensure(Known, TEXT("buckets")), FString(*Cost.Key));
				Place.SetNumberField(TEXT("used"), Int(Place, TEXT("used")) + int64(Cost.Value->AsNumber()));
			}
			Ensure(Ensure(Known, TEXT("tickets")), One.Key).SetStringField(TEXT("state"), TEXT("reserved"));
			for (const FString& Earlier : One.Passed)
			{
				FJsonObject& T = Ensure(Ensure(Known, TEXT("tickets")), Earlier);
				T.SetNumberField(TEXT("skips"), Int(T, TEXT("skips")) + 1);
			}
		}
		for (auto& Passed : Plain.Passed) Passed.Sort();
		for (auto& Passed : Quick.Passed) Passed.Sort();
		if (Plain.At != Quick.At || Plain.Grants != Quick.Grants || Plain.Passed != Quick.Passed)
		{
			AddError(FString::Printf(TEXT("World %d: at %lld for %s instead of %lld for %s in %s"), World, Quick.At, *FString::Join(Quick.Grants, TEXT(",")), Plain.At, *FString::Join(Plain.Grants, TEXT(",")), *Json(*Root)));
			return false;
		}
		++(Quick.At >= 0 ? Served : Waited);
		for (const auto& Pair : Tickets.Values) Ceilings += Quick.At == Int(*Pair.Value->AsObject(), TEXT("enqueued")) + (100 - Int(*Pair.Value->AsObject(), TEXT("priority"))) * 1000;
	}
	TestTrue(FString::Printf(TEXT("Lines that move and lines that stand: %d %d, moved by the ceiling: %d"), Served, Waited, Ceilings), Served > 100 && Waited > 10);

	// Six hundred people behind a large request, each of whom came at another time.
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"hall","capacity":10},{"do":"simulation_ticket","ticket":"inside","holder":"i","costs":{"hall":5},"wait":9000000,"ttl":9000000},{"do":"simulation_tick"},
		{"do":"simulation_ticket","ticket":"large","holder":"l","costs":{"hall":8},"wait":9000000,"ttl":1000,"priority":100}]})"));
	for (int32 I = 0; I < 3; ++I) T.Do(FString::Printf(TEXT(R"({"do":[{"do":"simulation_ticket","ticket":"quick%d","holder":"q","costs":{"hall":1},"wait":1000,"ttl":1},{"do":"simulation_tick"}]})"), I), 10 + I * 10);
	T.Settle(100);
	const int32 People = Simulation::Kit::Rounds(600, 100);
	TArray<double> Pace;
	for (int32 I = 0; I < People; ++I)
	{
		T.Repeat(FString::Printf(TEXT(R"({"do":"simulation_ticket","ticket":"p%d","holder":"p%d","costs":{"hall":1},"wait":9000000,"ttl":1000})"), I, I), 1000 + I * 7);
		const double Start = FPlatformTime::Seconds();
		const int64 Next = Simulation::NextOfCommitted(*T.State, 0);
		Pace.Add(FPlatformTime::Seconds() - Start);
		if (Next != 9000000) { AddError(FString::Printf(TEXT("Nobody comes in while the large request waits, but %lld is due"), Next)); return false; }
	}
	AddInfo(FString::Printf(TEXT("line behind a large request people=%d %s"), People, *Simulation::Kit::Pace(Pace)));
	T.Do(TEXT(R"({"do":"simulation_lease","ticket":"inside","holder":"i","fence":1,"action":"release"})"), 10000);
	T.Settle(10000);
	TestTrue(TEXT("The large one first, then the first two of the others"), T.Text(TEXT("tickets"), TEXT("large"), TEXT("state")) == TEXT("reserved") && T.Text(TEXT("tickets"), TEXT("p0"), TEXT("state")) == TEXT("reserved") &&
		T.Text(TEXT("tickets"), TEXT("p1"), TEXT("state")) == TEXT("reserved") && T.Text(TEXT("tickets"), TEXT("p2"), TEXT("state")) == TEXT("waiting") && T.Number(TEXT("tickets"), TEXT("p0"), TEXT("until")) == 11000);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationSameLine, "UnrealExtendedSQLGameplay.Simulation.SameLineAtAnyFrameRate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationSameLine::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::CheckAgenda(true);
	ON_SCOPE_EXIT { Simulation::CheckAgenda(false); };
	// Requests for one place or for several at once, in front of places that are too small for all of them. Whoever was
	// overtaken three times keeps the room of all its places. One world is updated at every tick at which something is
	// due, the others late and in small pages. Everybody gets the same place at the same tick.
	struct FPace { int64 Step; int32 Page; };
	const TCHAR* const Places[] = {TEXT("hall"), TEXT("yard"), TEXT("well")};
	int32 Kept = 0, Served = 0;
	for (int32 World = 0; World < Simulation::Kit::Rounds(160, 24); ++World)
	{
		FString Prompt;
		for (const auto& [Step, Page] : {FPace{0, 64}, FPace{17, 3}, FPace{90, 8}, FPace{5000, 64}, FPace{5000, 1}})
		{
			FRandomStream Dice(World);
			Simulation::Kit::FTown T(*this);
			int32 Sizes[3];
			FString Plan;
			for (int32 I = 0; I < 3; ++I) Plan += FString::Printf(TEXT(R"({"do":"simulation_resource","resource":"%s","capacity":%d},)"), Places[I], Sizes[I] = Dice.RandRange(1, 4));
			int32 Number = 0;
			int64 Clock = 0;
			for (const int64 Arrival : {0, 25, 60, 2000})
			{
				// Live until the next people arrive.
				int32 Updates = 0;
				if (!Step)
					for (int64 Next = Simulation::NextByLooking(*T.State); Next >= 0 && Next < Arrival; Next = Simulation::NextByLooking(*T.State))
					{
						if (++Updates > 2000)
						{
							AddError(FString::Printf(TEXT("World %d stands still at %lld"), World, Next));
							return false;
						}
						T.Settle(Next, Page);
						for (int32 I = 0; I < Number; ++I)
							Kept += T.Text(TEXT("tickets"), FString::Printf(TEXT("t%d"), I), TEXT("state")) == TEXT("waiting") && T.Number(TEXT("tickets"), FString::Printf(TEXT("t%d"), I), TEXT("skips")) >= 3;
					}
				else for (Clock = (Clock / Step + 1) * Step; Clock < Arrival; Clock += Step) T.Settle(Clock, Page);
				Clock = Arrival;
				if (Arrival == 2000) break;
				for (int32 I = Dice.RandRange(3, 7); I > 0; --I, ++Number)
				{
					const int32 First = Dice.RandRange(0, 2), Second = Dice.FRand() < .4f ? (First + Dice.RandRange(1, 2)) % 3 : First;
					FString Costs = FString::Printf(TEXT(R"("%s":%d)"), Places[First], Dice.RandRange(1, Sizes[First]));
					if (Second != First) Costs += FString::Printf(TEXT(R"(,"%s":%d)"), Places[Second], Dice.RandRange(1, Sizes[Second]));
					Plan += FString::Printf(TEXT(R"({"do":"simulation_ticket","ticket":"t%d","holder":"p%d","costs":{%s},"wait":%d,"ttl":%d,"priority":%d},)"), Number, Number, *Costs,
						Dice.RandRange(20, 400), Dice.RandRange(1, 40), Dice.FRand() < .7f ? 0 : Dice.RandRange(0, 3));
				}
				T.Repeat(FString::Printf(TEXT(R"({"do":[%s{"do":"rule_now"}]})"), *Plan), Arrival);
				Plan.Reset();
			}
			T.Settle(2000, Page);
			FString Trace;
			const FJsonObject& Log = *Obj(*Obj(*T.State, TEXT("rules")), TEXT("history"));
			for (int64 Seq = 1; Seq <= Int(*Obj(*T.State, TEXT("rules")), TEXT("seq")); ++Seq)
			{
				const FJsonObject& Event = *Obj(Log, LexToString(Seq));
				Trace += FString::Printf(TEXT("%lld %s %s %lld\n"), Int(Event, TEXT("at")), *Str(Event, TEXT("ticket")), *Str(Event, TEXT("state")), Int(Event, TEXT("until")));
				Served += Str(Event, TEXT("state")) == TEXT("reserved");
			}
			if (!Step) Prompt = Trace;
			else if (Trace != Prompt)
			{
				TArray<FString> Is, Was;
				Trace.ParseIntoArrayLines(Is);
				Prompt.ParseIntoArrayLines(Was);
				int32 I = 0;
				while (Is.IsValidIndex(I) && Was.IsValidIndex(I) && Is[I] == Was[I]) ++I;
				AddError(FString::Printf(TEXT("World %d, updated every %lld in pages of %d: [%s] instead of [%s]"), World, Step, Page, Is.IsValidIndex(I) ? *Is[I] : TEXT("nothing"), Was.IsValidIndex(I) ? *Was[I] : TEXT("nothing")));
				if (World > 20) return false;
			}
		}
	}
	TestTrue(FString::Printf(TEXT("Many were served, and often somebody kept the room: %d %d"), Served, Kept), Served > 1000 && Kept > 50);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationEventNames, "UnrealExtendedSQLGameplay.Simulation.EventsHaveTheirOwnNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationEventNames::RunTest(const FString&)
{
	using namespace ESG;
	// Machines, places and happenings that come back under the same ID, and much that happens twice at one tick.
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_define","kind":"scene","id":"song","spec":{"program":[{"step":"parallel","branches":[[{"step":"cue","cue":"bell"},{"step":"cue","cue":"bell"}],[{"step":"cue","cue":"bell"}]]}]}},
		{"do":"simulation_define","kind":"happening","id":"fair","spec":{"event":"nobody_says_this","scenes":{"song":{}},"cooldown":100,"cast":{"singer":{"person":"kim"}}}},{"do":"simulation_register","agent":"ann"},
		{"do":"simulation_need","agent":"ann","need":"tired","max":100,"high":50}]})"));
	for (int32 Round = 0; Round < 4; ++Round)
	{
		const int64 At = Round * 50;
		T.Do(FString::Printf(TEXT(R"({"do":[{"do":"simulation_resource","resource":"gate","capacity":1},{"do":"simulation_resource","resource":"gate","capacity":2},{"do":"simulation_resource","resource":"gate","capacity":1},
			{"do":"simulation_ticket","ticket":"a%d","holder":"x","costs":{"gate":1},"wait":9,"ttl":9},{"do":"simulation_ticket","ticket":"b%d","holder":"y","costs":{"gate":1},"wait":9,"ttl":9},
			{"do":"simulation_offer","job":"j%d","duty":"dig","duration":5,"auto":true},{"do":"simulation_offer","job":"k%d","duty":"dig","duration":5,"within":7},
			{"do":"simulation_assign_job","agent":"ann","offers":{"j%d":{"reachable":true}}},{"do":"simulation_happening","happening":"fair"}]})"), Round, Round, Round, Round, Round), At);
		T.Do(TEXT(R"({"do":[{"do":"simulation_happen","happening":"fair"},{"do":"simulation_happen","happening":"fair"},{"do":"simulation_need","agent":"ann","need":"tired","value":0},{"do":"simulation_need","agent":"ann","need":"tired","add":60},
			{"do":"simulation_need","agent":"ann","need":"tired","value":0},{"do":"simulation_need","agent":"ann","need":"tired","add":60}]})"), At);
		T.Do(FString::Printf(TEXT(R"({"do":[{"do":"simulation_production","resource":"tray","action":"open","generation":%d,"unit":"part"},{"do":"simulation_production","resource":"tray","generation":%d,"action":"append","operation":"made","amount":9},
			{"do":"simulation_production","resource":"tray","generation":%d,"action":"append","producer":"press","number":1,"amount":1},{"do":"simulation_production","resource":"tray","generation":%d,"action":"append","producer":"press","number":2,"amount":1},
			{"do":"simulation_production","resource":"tray","generation":%d,"action":"withdraw","operation":"take","applied":0,"through":3,"amount":4,"recipient":"kim","space":true},{"do":"simulation_credit","recipient":"kim","unit":"part","amount":2},
			{"do":"simulation_credit","recipient":"kim","unit":"part","amount":2},{"do":"simulation_production","resource":"tray","generation":%d,"action":"hold","operation":"keep","amount":1,"recipient":"kim","ttl":5}]})"),
			Round + 1, Round + 1, Round + 1, Round + 1, Round + 1, Round + 1), At);
		T.Settle(At + 20);
		T.Do(FString::Printf(TEXT(R"({"do":[{"do":"simulation_production","resource":"tray","generation":%d,"action":"close","operation":"end","applied":3},{"do":"simulation_production","resource":"tray","generation":%d,"action":"pickup","operation":"all","applied":3,"recipient":"kim","space":true},
			{"do":"simulation_interval","interval":"day%d","from":0,"to":20,"timeline":[{"to":10,"gross":1},{"to":20,"gross":1}]},{"do":"simulation_interval","interval":"open","from":%d,"to":%d,"gross":1},{"do":"simulation_interval","interval":"open","from":%d,"to":%d,"gross":1}]})"),
			Round + 1, Round + 1, Round, Round * 20, Round * 20 + 10, Round * 20 + 10, Round * 20 + 20), At + 30);
	}
	Simulation::Kit::CheckNamesOfEvents(*this, *T.State);

	// Everything that has ended is forgotten, and the same names begin again. Their events are new ones, and so is their luck.
	Simulation::Kit::FTown Again(*this);
	TSet<FString> Lucky;
	for (int32 Life = 0; Life < 6; ++Life)
	{
		const int64 At = Life * 100;
		FString Prizes;
		for (int32 I = 1; I <= 16; ++I)
			Prizes += FString::Printf(TEXT(R"(,{"do":"simulation_production","resource":"box","action":"withdraw","operation":"p%d","applied":0,"through":0,"amount":1,"recipient":"life%d","actions":[{"when":{"chance":0.5},"then":[{"do":"rule_change","key":"prize%d","amount":1}]}]})"), I, Life, I);
		Again.Do(FString::Printf(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann","seed":5},{"do":"simulation_assign_duty","agent":"ann","duty":"sweep","duration":10},{"do":"simulation_resource","resource":"gate","capacity":1},{"do":"simulation_resource","resource":"gate","capacity":2},
			{"do":"simulation_production","resource":"box","action":"open","unit":"prize","balance":17}%s,{"do":"simulation_interval","interval":"day","from":0,"to":20,"timeline":[{"to":10,"gross":1},{"to":20,"gross":1}]}]})"), *Prizes), At + 20);
		FString Drawn;
		for (int32 I = 1; I <= 16; ++I) Drawn += Again.Fact(*FString::Printf(TEXT("prize%d"), I), *FString::Printf(TEXT("life%d"), Life)) ? TEXT("1") : TEXT("0");
		Lucky.Add(Drawn);
		Again.Do(TEXT(R"({"do":[{"do":"simulation_agent","agent":"ann","retire":true},{"do":"simulation_resource","resource":"gate","remove":true},{"do":"simulation_production","resource":"box","action":"close","operation":"end","applied":0},
			{"do":"simulation_production","resource":"box","action":"pickup","operation":"all","applied":0,"recipient":"kim","space":true}]})"), At + 40);
		Again.Settle(At + 50);
		Again.Do(FString::Printf(TEXT(R"({"do":"rule_prune","before":%lld,"feature":"simulation","limit":1024})"), At + 60), At + 60);
		Again.Is(TEXT("Nothing remembers them"), Again.Count(TEXT("ended")), 0);
	}
	Simulation::Kit::CheckNamesOfEvents(*this, *Again.State);
	TestTrue(FString::Printf(TEXT("%d different series of prizes"), Lucky.Num()), Lucky.Num() >= 5);
	TestTrue(TEXT("Every kind of event was there"), T.Events(TEXT("simulation_happening_skipped")) > 1 && T.Events(TEXT("simulation_scene_cue")) > 5 && T.Events(TEXT("simulation_need_reached")) >= 4 && T.Events(TEXT("simulation_credit_taken")) == 8 &&
		T.Events(TEXT("production_changed")) > 20 && T.Events(TEXT("interval_settled")) == 12 && T.Events(TEXT("simulation_boundary")) >= 8 && T.Events(TEXT("simulation_place_changed")) >= 9 && T.Events(TEXT("simulation_ticket_changed")) >= 8);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationPlaceNumbers, "UnrealExtendedSQLGameplay.Simulation.PlaceNumbersNeverComeBack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationPlaceNumbers::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"gate","capacity":1,"generation":5},{"do":"simulation_resource","resource":"gate","remove":true},{"do":"simulation_resource","resource":"busy","capacity":64}]})"));
	// Hundreds of other things end. The gate has to be remembered longer than a ticket.
	for (int32 Round = 0; Round < 10; ++Round)
	{
		FString Plan;
		for (int32 I = 0; I < 60; ++I) Plan += FString::Printf(TEXT(R"(%s{"do":"simulation_ticket","ticket":"v%d","holder":"h","costs":{"busy":1},"wait":5,"ttl":5})"), I ? TEXT(",") : TEXT(""), Round * 60 + I);
		T.Do(TEXT("{\"do\":[") + Plan + TEXT("]}"), Round * 100);
		T.Settle(Round * 100 + 50, 64);
	}
	T.Is(TEXT("The first tickets are forgotten"), T.Row(TEXT("tickets"), TEXT("v1")).Values.Num(), 0);
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"gate","capacity":1},{"do":"simulation_resource","resource":"door","capacity":1}]})"), 2000);
	T.Is(TEXT("The new gate goes on counting"), T.Number(TEXT("buckets"), TEXT("gate"), TEXT("generation")), 7);
	T.Is(TEXT("A new name begins with one"), T.Number(TEXT("buckets"), TEXT("door"), TEXT("generation")), 1);
	T.Refuse(TEXT("stale_destination"), TEXT(R"({"do":"simulation_ticket","ticket":"old","holder":"h","costs":{"gate":1},"generations":{"gate":1},"wait":5,"ttl":5})"), 2000);
	return true;
}
#endif
