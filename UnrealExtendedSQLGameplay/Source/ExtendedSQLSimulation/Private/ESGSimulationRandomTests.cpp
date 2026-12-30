// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"

/** A small town in which everything happens at once: hours, needs, posts, two queues, jobs that need each other, scenes
 * with a walk, a market that starts them, and a tray with a hold. */
static TArray<FString> RandomTown(int32 Seed)
{
	FRandomStream Dice(Seed);
	auto R = [&](int32 From, int32 To) { return Dice.RandRange(From, To); };
	auto Luck = [&](int32 Percent) { return Dice.RandRange(1, 100) <= Percent; };
	auto Any = [&](std::initializer_list<const TCHAR*> From) { return FString(*(From.begin() + Dice.RandRange(0, int32(From.size()) - 1))); };
	TArray<FString> Do;
	Do.Add(FString::Printf(TEXT(R"({"do":"simulation_define","kind":"activity","id":"sleep","spec":{"needs":{"tired":-%d}}})"), R(2, 9)));
	for (const TCHAR* Duty : {TEXT("sweep"), TEXT("serve"), TEXT("watch"), TEXT("load"), TEXT("dig"), TEXT("rest"), TEXT("nap"), TEXT("talk")})
		Do.Add(FString::Printf(TEXT(R"({"do":"simulation_define","kind":"activity","id":"%s","spec":{"needs":{"tired":%d}}})"), Duty, R(0, 5)));
	Do.Add(FString::Printf(TEXT(R"({"do":"simulation_define","kind":"scene","id":"chat","spec":{"program":[{"step":"line","role":"a","line":"hi","for":%d},{"step":"parallel","need":1,"branches":[
		[{"step":"wait","for":%d}],[{"step":"work","role":"b","duty":"talk","for":%d}]]},{"step":"act","actions":[{"do":"rule_change","key":"chats","amount":1}]}]}})"), R(50, 900), R(50, 900), R(50, 900)));
	Do.Add(FString::Printf(TEXT(R"({"do":"simulation_define","kind":"scene","id":"walk","spec":{"program":[{"step":"travel","role":"a","origin":{"x":0,"y":0,"z":0},"goal":{"x":100,"y":0,"z":0},"duration":%d,
		"costs":{"hall":1},"wait":%d,"ttl":3000,"late":[{"step":"cue","cue":"late"}]},{"step":"wait","for":%d}]}})"), R(200, 1500), R(500, 4000), R(10, 700)));
	for (int32 I = 0; I < 7; ++I)
		Do.Add(FString::Printf(TEXT(R"({"do":"simulation_register","agent":"p%d","role":"%s","seed":%d,"skill":%d})"), I, I % 2 ? TEXT("guard") : TEXT("porter"), R(1, 9999), R(0, 5)));
	for (int32 I = 0; I < 5; ++I)
	{
		FString Shifts, Routine, Ids;
		for (int32 N = Luck(70) ? R(1, 3) : 0; N > 0; --N)
		{
			const int32 From = R(0, 6000), Hours = R(300, 3000);
			Shifts += FString::Printf(TEXT(R"(%s{"duty":"%s","post":"%s","from":%d,"until":%d,"every":%d,"priority":%d})"), Shifts.IsEmpty() ? TEXT("") : TEXT(","), *Any({TEXT("serve"), TEXT("watch")}),
				*Any({TEXT("desk"), TEXT("gate"), TEXT("bench")}), From, From + Hours, R(4000, 9000), R(0, 3));
		}
		const int32 Steps = R(1, 3);
		for (int32 N = 0; N < Steps; ++N)
		{
			TMap<FString,FString> Choices;
			for (int32 K = R(1, 3); K > 0; --K)
				Choices.Add(Any({TEXT("sweep"), TEXT("dig"), TEXT("rest"), TEXT("sleep"), TEXT("nap")}), FString::Printf(TEXT(R"({"weight":%d%s%s%s})"), R(1, 4),
					*(Luck(30) ? FString::Printf(TEXT(R"(,"post":"%s")"), *Any({TEXT("desk"), TEXT("gate"), TEXT("bench")})) : FString()),
					*(Luck(40) ? FString::Printf(TEXT(R"(,"chance":%d)"), R(200000, 1000000)) : FString()), *(Luck(40) ? FString::Printf(TEXT(R"(,"duration":%d)"), R(100, 3000)) : FString())));
			FString Group;
			for (const auto& Pair : Choices) Group += FString::Printf(TEXT(R"(%s"%s":%s)"), Group.IsEmpty() ? TEXT("") : TEXT(","), *Pair.Key, *Pair.Value);
			Routine += FString::Printf(TEXT("%s{%s}"), N ? TEXT(",") : TEXT(""), *Group);
			Ids += FString::Printf(TEXT(R"(%s"s%d")"), N ? TEXT(",") : TEXT(""), N);
		}
		Do.Add(FString::Printf(TEXT(R"({"do":"simulation_schedule","agent":"p%d","duration":%d,"priority":%d,"shifts":[%s],"routine":[%s],"step_ids":[%s],"order":[%s]})"), I, R(300, 4000), R(0, 3), *Shifts, *Routine, *Ids,
			*Any({TEXT("\"shift\",\"routine\""), TEXT("\"shift\",\"jobs\",\"routine\""), TEXT("\"jobs\",\"shift\",\"routine\"")})));
	}
	for (int32 I = 0; I < 6; ++I)
		Do.Add(FString::Printf(TEXT(R"({"do":"simulation_need","agent":"p%d","need":"tired","value":%d,"max":100,"rate":%d,"per":%s,"high":%d,"low":%d,"interrupt":%s})"), I, R(0, 20), R(1, 4),
			*Any({TEXT("100"), TEXT("300"), TEXT("1000")}), R(40, 90), R(1, 15), Luck(50) ? TEXT("true") : TEXT("false")));
	for (const TCHAR* Place : {TEXT("hall"), TEXT("yard")}) Do.Add(FString::Printf(TEXT(R"({"do":"simulation_resource","resource":"%s","capacity":%d})"), Place, R(2, 3)));
	for (int32 I = R(5, 14); I > 0; --I)
		Do.Add(FString::Printf(TEXT(R"({"do":"simulation_ticket","ticket":"t%d","holder":"h%d","costs":{%s},"wait":%d,"ttl":%d,"priority":%d,"fallback":[{"do":"rule_change","key":"turned","amount":1}]})"), I, I,
			*(Luck(20) ? FString(TEXT(R"("hall":1,"yard":1)")) : FString::Printf(TEXT(R"("%s":%d)"), *Any({TEXT("hall"), TEXT("yard")}), R(1, 2))), R(500, 30000), R(100, 4000), R(0, 5)));
	const int32 Jobs = R(3, 10);
	for (int32 I = 0; I < Jobs; ++I)
		Do.Add(FString::Printf(TEXT(R"({"do":"simulation_offer","job":"j%d","duty":"%s","duration":%d,"priority":%d,"auto":true,"actions":[{"do":"rule_change","owner":"@agent","key":"wages","amount":%d}],
			"compensate":[{"do":"rule_change","key":"lost","amount":1}]%s%s%s})"), I, *Any({TEXT("load"), TEXT("dig")}), R(100, 3000), R(0, 4), R(1, 9),
			*(Luck(50) ? FString::Printf(TEXT(R"(,"within":%d)"), R(1000, 30000)) : FString()), *(Luck(30) ? FString::Printf(TEXT(R"(,"units":%d)"), R(2, 3)) : FString()),
			*(I && Luck(30) ? FString::Printf(TEXT(R"(,"requires":["j%d"])"), R(0, I - 1)) : FString())));
	Do.Add(FString::Printf(TEXT(R"({"do":"simulation_define","kind":"happening","id":"market","spec":{"every":%d,"from":%d,"missed":"replay","concurrency":2,"cooldown":%d,"chance":%d,"within":5000,
		"scenes":{"chat":{"weight":2},"walk":{"weight":1}},"cast":{"a":{"role":"guard"},"b":{"role":"porter"}}}})"), R(1500, 7000), R(0, 2000), R(0, 3000), R(300000, 1000000)));
	Do.Add(TEXT(R"({"do":"simulation_happening","happening":"market"})"));
	Do.Add(TEXT(R"({"do":"simulation_production","resource":"tray","action":"open","unit":"part","balance":50})"));
	Do.Add(FString::Printf(TEXT(R"({"do":"simulation_production","resource":"tray","action":"hold","operation":"h1","amount":3,"recipient":"x","ttl":%d})"), R(100, 20000)));
	TArray<FString> Plans;
	for (int32 First = 0; First < Do.Num(); First += 16)
	{
		FString Page;
		for (int32 I = First; I < FMath::Min(First + 16, Do.Num()); ++I) Page += (I > First ? TEXT(",") : TEXT("")) + Do[I];
		Plans.Add(TEXT("{\"do\":[") + Page + TEXT("]}"));
	}
	return Plans;
}

/** Everything that two rows say about each other has to agree. */
static TArray<FString> Contradictions(const FJsonObject& Root)
{
	using namespace ESG;
	const FJsonObject& State = *Obj(Root, TEXT("simulation"));
	auto Each = [&](const TCHAR* Family, TFunctionRef<void(const FString&, const FJsonObject&)> Visit)
	{
		if (const FJsonObject* All = Obj(State, Family)) for (const auto& Pair : All->Values) if (Pair.Value->Type == EJson::Object) Visit(FString(*Pair.Key), *Pair.Value->AsObject());
	};
	auto Row = [&](const TCHAR* Family, const FString& Key) -> const FJsonObject* { return Obj(State, Family) ? Obj(*Obj(State, Family), Key) : nullptr; };
	auto IsHeld = [](const FJsonObject* T) { return T && (Str(*T, TEXT("state")) == TEXT("reserved") || Str(*T, TEXT("state")) == TEXT("occupied")); };
	TArray<FString> Out;
	TMap<FString,int64> Used;
	Each(TEXT("leases"), [&](const FString& Key, const FJsonObject& Lease)
	{
		if (!IsHeld(Row(TEXT("tickets"), Key))) Out.Add(TEXT("lease without a ticket ") + Key);
		for (const auto& Cost : Obj(Lease, TEXT("costs"))->Values) Used.FindOrAdd(FString(*Cost.Key)) += int64(Cost.Value->AsNumber());
	});
	Each(TEXT("tickets"), [&](const FString& Key, const FJsonObject& T) { if (IsHeld(&T) && !Row(TEXT("leases"), Key)) Out.Add(TEXT("ticket without a lease ") + Key); });
	Each(TEXT("buckets"), [&](const FString& Key, const FJsonObject& Place)
		{ if (Int(Place, TEXT("used")) != Used.FindRef(Key) || Int(Place, TEXT("used")) > Int(Place, TEXT("capacity"))) Out.Add(TEXT("wrong number of units in ") + Key); });
	if (const FJsonObject* Marks = Obj(State, TEXT("committed")))
		for (const auto& Pair : Marks->Values)
		{
			const FString To = Str(*Marks, FString(*Pair.Key));
			if (To.StartsWith(TEXT("ticket|")) ? !Row(TEXT("tickets"), To.Mid(7)) : !Row(TEXT("scenes"), To)) Out.Add(TEXT("mark of something that is over ") + FString(*Pair.Key));
		}
	Each(TEXT("agents"), [&](const FString& Key, const FJsonObject& W)
	{
		const FString Job = Str(W, TEXT("job")), Scene = Str(W, TEXT("scene")), Post = Str(W, TEXT("post"));
		if (const FJsonObject* J = Row(TEXT("jobs"), Job); !Job.IsEmpty() && (!J || Str(*J, TEXT("state")) != TEXT("running") || Str(*J, TEXT("agent")) != Key)) Out.Add(TEXT("worker without the job ") + Key);
		if (!Scene.IsEmpty() && !Row(TEXT("scenes"), Scene)) Out.Add(TEXT("member of a scene that is over ") + Key);
		if (const FJsonObject* P = Row(TEXT("posts"), Post); !Post.IsEmpty() && (!P || Str(*P, TEXT("agent")) != Key)) Out.Add(TEXT("somebody else has the post of ") + Key);
	});
	Each(TEXT("posts"), [&](const FString& Key, const FJsonObject& P) { if (const FJsonObject* W = Row(TEXT("agents"), Str(P, TEXT("agent"))); !W || Str(*W, TEXT("post")) != Key) Out.Add(TEXT("post without its holder ") + Key); });
	Each(TEXT("jobs"), [&](const FString& Key, const FJsonObject& J)
	{
		if (const FJsonObject* W = Row(TEXT("agents"), Str(J, TEXT("agent"))); Str(J, TEXT("state")) == TEXT("running") && (!W || Str(*W, TEXT("job")) != Key)) Out.Add(TEXT("job without the worker ") + Key);
		if (Str(J, TEXT("state")) == TEXT("taken") && Int(J, TEXT("opened")) == Int(J, TEXT("done")) + Int(J, TEXT("failed"))) Out.Add(TEXT("offer that nobody closes ") + Key);
	});
	return Out;
}

/** All rows in the order of their names. When the host looked is its own business, and a family without rows is none.
 * Everything else has to be the same. */
static void Spell(const FJsonObject& Row, FString& Out)
{
	TArray<FString> Keys;
	ESG::JsonKeys(Row.Values, Keys);
	Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	Out += TEXT("{");
	for (const FString& Key : Keys)
	{
		if (Key == TEXT("freed_at") || Key == TEXT("closed_at") || Key == TEXT("changed_at")) continue;
		const auto& Value = Row.Values.FindChecked(*Key);
		if (Value->Type == EJson::Object && Value->AsObject()->Values.IsEmpty()) continue;
		Out += Key + TEXT(":");
		if (Value->Type == EJson::Object) Spell(*Value->AsObject(), Out);
		else
		{
			FJsonObject One;
			One.SetField(TEXT("v"), Value);
			Out += ESG::Json(One);
		}
		Out += TEXT(" ");
	}
	Out += TEXT("}\n");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationRandomTowns, "UnrealExtendedSQLGameplay.Simulation.RandomTownsAtAnyCadence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationRandomTowns::RunTest(const FString&)
{
	using namespace ESG;
	static constexpr int64 End = 30000;
	// Ten updates a second, one single jump, and a slow host that settles five things at a time.
	struct FCadence { int64 Step; int32 Limit; };
	int32 Events = 0;
	for (int32 Seed = 1; Seed <= Simulation::Kit::Rounds(12, 2); ++Seed)
	{
		const auto Plans = RandomTown(Seed);
		TArray<FString> Reference;
		FString Rows;
		for (const FCadence& Cadence : {FCadence{100, 64}, FCadence{End, 64}, FCadence{3777, 5}})
		{
			auto State = MakeShared<FJsonObject>();
			Ensure(*State, TEXT("rules")).SetNumberField(TEXT("secret"), Seed);
			TArray<FString> Trace;
			int32 Serial = 0;
			auto Run = [&](const FString& Plan, int64 At)
			{
				FESGRequest Q;
				Q.Scope = TEXT("test_world"); Q.Issuer = TEXT("alice"); Q.Request = TEXT("r") + LexToString(++Serial); Q.Now = At;
				const auto Reply = Evaluate(Q, *Parse(Plan), State);
				if (!Reply.bAccepted) AddError(FString::Printf(TEXT("Town %d at %lld: %s in %s"), Seed, At, *Reply.Reason, *Plan.Left(1500)));
				for (const auto& E : Reply.Events) Trace.Add(Json(*E->AsObject()));
				return Reply.bAccepted && Bool(*Parse(Reply.Output), TEXT("more"));
			};
			for (const FString& Plan : Plans) Run(Plan, 0);
			const FString Tick = FString::Printf(TEXT(R"({"do":"simulation_tick","limit":%d})"), Cadence.Limit);
			for (int64 At = 0;; At = FMath::Min(End, At + Cadence.Step))
			{
				int32 Pages = 0;
				while (Run(Tick, At) && ++Pages < 3000) {}
				if (Pages >= 3000) { AddError(FString::Printf(TEXT("Town %d never comes to rest at %lld"), Seed, At)); return false; }
				if (At == End) break;
			}
			if (const auto Wrong = Contradictions(*State); Wrong.Num()) AddError(FString::Printf(TEXT("Town %d: %s"), Seed, *FString::Join(Wrong, TEXT(", "))));
			FString Text;
			Spell(*Obj(*State, TEXT("simulation")), Text);
			Spell(*Obj(*Obj(*State, TEXT("rules")), TEXT("facts")), Text);
			Events += Trace.Num();
			if (Reference.IsEmpty()) { Reference = MoveTemp(Trace); Rows = MoveTemp(Text); continue; }
			int32 Different = 0;
			while (Different < FMath::Min(Trace.Num(), Reference.Num()) && Trace[Different] == Reference[Different]) ++Different;
			if (Trace != Reference)
			{
				AddError(FString::Printf(TEXT("Town %d with steps of %lld: event %d is %s instead of %s"), Seed, Cadence.Step, Different, Trace.IsValidIndex(Different) ? *Trace[Different] : TEXT("missing"),
					Reference.IsValidIndex(Different) ? *Reference[Different] : TEXT("nothing")));
				return false;
			}
			if (Text != Rows)
			{
				int32 At = 0;
				while (At < FMath::Min(Text.Len(), Rows.Len()) && Text[At] == Rows[At]) ++At;
				AddError(FString::Printf(TEXT("Town %d with steps of %lld ends as ...%s instead of ...%s"), Seed, Cadence.Step, *Text.Mid(FMath::Max(0, At - 120), 240), *Rows.Mid(FMath::Max(0, At - 120), 240)));
				return false;
			}
		}
	}
	TestTrue(FString::Printf(TEXT("Much has happened: %d events"), Events), Events > 1000);
	return true;
}
#endif
