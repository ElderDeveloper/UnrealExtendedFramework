// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationLargeOldWorld, "UnrealExtendedSQLGameplay.Simulation.LargeOldWorldSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationLargeOldWorld::RunTest(const FString&)
{
	using namespace ESG;
	// As many schedules as the first release allowed, a town full of places and leases, and thousands of tickets that ended
	// long ago. Every fifth agent did something else after it was scheduled, so its schedule is over.
	static constexpr int32 Agents = 512, Places = 300, Leases = 400, Past = 3000;
	Simulation::Kit::FOldRows Rows;
	FString Buckets, Held;
	for (int32 I = 0; I < Agents; ++I)
	{
		const int32 Due = 1000 + I % 50 * 10;
		Rows.Add(TEXT("agents"), FString::Printf(TEXT("a%d"), I), FString::Printf(TEXT(R"({"agent":"a%d","generation":1,"seed":%d,"token":%d,"version":1,"due":%d,"duty":"serve","post":"%s","logical_at":500,"ordinal":1})"),
			I, I, I % 5 ? 3 : 4, Due, I < 60 ? *FString::Printf(TEXT("post%d"), I) : TEXT("")));
		Rows.Add(TEXT("wakes"), FString::Printf(TEXT("a%d"), I), FString::Printf(TEXT(R"({"do":"simulation_schedule","agent":"a%d","generation":1,"token":3,"due":%d,"duration":5000,"duty":"sweep","owner":"alice","line":"a%d","sequence":%d})"), I, Due, I, I + 1));
		if (I < 60) Rows.Add(TEXT("posts"), FString::Printf(TEXT("post%d"), I), FString::Printf(TEXT(R"("a%d")"), I));
	}
	for (int32 I = 0; I < Places; ++I)
		Buckets += FString::Printf(TEXT(R"(%s"p%d":{"capacity":3,"generation":1,"used":%d,"revision":1})"), I ? TEXT(",") : TEXT(""), I, Leases / Places + (I < Leases % Places));
	for (int32 I = 0; I < Leases; ++I)
	{
		Held += FString::Printf(TEXT(R"(%s"t%d":{"holder":"h%d","until":%d,"fence":%d,"costs":{"p%d":1}})"), I ? TEXT(",") : TEXT(""), I, I, I < 250 ? 900000 : 1200, I + 1, I % Places);
		Rows.Add(TEXT("tickets"), FString::Printf(TEXT("t%d"), I), FString::Printf(TEXT(R"({"ticket":"t%d","holder":"h%d","state":"reserved","priority":0,"enqueued":10,"sequence":%d,"until":%d,"ttl":900,"costs":{"p%d":1},"generations":{"p%d":1},"fence":%d})"),
			I, I, Past + I + 1, I < 250 ? 900000 : 1200, I % Places, I % Places, I + 1));
	}
	for (int32 I = 0; I < Past; ++I)
		Rows.Add(TEXT("tickets"), FString::Printf(TEXT("x%d"), I), FString::Printf(TEXT(R"({"ticket":"x%d","holder":"h","state":"expired","priority":0,"enqueued":1,"sequence":%d,"until":2,"ttl":1,"costs":{"p1":1},"generations":{"p1":1}})"), I, I + 1));
	Rows.Add(TEXT("jobs"), TEXT("done"), TEXT(R"({"job":"done","duty":"dig","duration":5,"remaining":0,"state":"completed","revision":3,"version":1,"issuer":"alice","agent":"a1","generation":1})"));
	Rows.Add(TEXT("jobs"), TEXT("next"), TEXT(R"({"job":"next","duty":"fill","duration":5,"remaining":5,"state":"offered","revision":1,"version":1,"issuer":"alice","requires":["done"]})"));
	Rows.Add(TEXT("bank"), TEXT("buckets"), TEXT("{") + Buckets + TEXT("}"));
	Rows.Add(TEXT("bank"), TEXT("leases"), TEXT("{") + Held + TEXT("}"));
	Rows.Add(TEXT("bank"), TEXT("sequence"), LexToString(Leases));
	TArray<FString> Story[2];
	for (const bool bOpen : {false, true})
	{
		Tests::FSQLFixture DB(*this);
		if (!DB.Open() || !Simulation::Kit::WriteOld(*this, DB, TEXT(R"({"agents":{},"bank":{},"jobs":{},"posts":{},"tickets":{},"wakes":{},"wake_sequence":512})"), {}, 900) || !Rows.Write(*this, DB)) return false;
		int64 MostSteps = 0;
		TArray<double> Seconds;
		// Every request is measured.
		auto Send = [&](const FString& Key, const FString& Plan, int64 At, const TCHAR* Reason = TEXT(""))
		{
			FESGRequest R;
			R.Scope = TEXT("test_world"); R.Issuer = TEXT("alice"); R.Request = Key; R.Input = Plan; R.Now = At; R.bTrace = true;
			const auto Reply = DB.Run(R);
			TestTrue(Key + TEXT(" ") + Reply.Reason, Reply.bTerminal && Reply.bAccepted == !*Reason && Reply.Reason == Reason);
			MostSteps = FMath::Max(MostSteps, Reply.Cost.WriteSteps);
			return Reply;
		};
		auto Families = [&](int64 At)
		{
			const auto Usage = Parse(DB.Send(*FString::Printf(TEXT("usage_%lld"), At), TEXT(R"({"do":"rule_usage"})"), At).Output);
			return Obj(*Usage, TEXT("families")) ? Clone(*Obj(*Usage, TEXT("families"))) : MakeShared<FJsonObject>();
		};
		if (bOpen)
		{
			int32 Pages = 0;
			for (bool bMore = true; bMore && Pages < 400; ++Pages)
			{
				const auto Reply = Send(FString::Printf(TEXT("open_%d"), Pages), TEXT(R"({"do":"rule_open","session":"first"})"), 900);
				if (!Reply.bAccepted) return false;
				bMore = Bool(*Parse(Reply.Output), TEXT("more"));
				Seconds.Add(Reply.Cost.ElapsedMs / 1000.);
				// The place in the work lies in the world. A host that stops here goes on with the next page.
				if (Pages == 5 && !DB.Reopen()) return false;
			}
			const auto Kept = Families(900);
			const FJsonObject& F = *Kept;
			TestTrue(TEXT("Everything lies in rows of its own: ") + Json(F), Int(F, TEXT("simulation/buckets")) == Places && Int(F, TEXT("simulation/leases")) == Leases && Int(F, TEXT("simulation/tickets")) == Leases &&
				Int(F, TEXT("simulation/wakes")) == Agents - (Agents + 4) / 5 && Int(F, TEXT("simulation/ended")) >= 512 && !F.HasField(TEXT("simulation/bank")));
			AddInfo(FString::Printf(TEXT("opened a world of the first release: rows=%d pages=%d most_write_steps=%lld %s"), Rows.List.Num(), Pages, MostSteps, *Simulation::Kit::Pace(Seconds)));
			TestTrue(TEXT("No page comes near the limit of a commit"), MostSteps > 0 && MostSteps < 20000);
			MostSteps = 0;
		}
		// The same town goes on, whichever way its rows lie.
		int32 Serial = 0;
		auto Do = [&](const FString& Plan, int64 At, const TCHAR* Reason = TEXT(""))
		{
			const auto Reply = Send(FString::Printf(TEXT("do_%d"), ++Serial), Plan, At, Reason);
			// A rename counts rows, and they lie differently here.
			Story[bOpen].Add(Reply.Reason + TEXT(" ") + (Plan.Contains(TEXT("simulation_rename")) ? FString() : Reply.Output));
			for (const auto& E : Reply.Events)
			{
				auto Told = Clone(*E->AsObject());
				Told->RemoveField(TEXT("seq"));
				Story[bOpen].Add(Json(*Told));
			}
			return Parse(Reply.Output);
		};
		Do(TEXT(R"({"do":"simulation_next_duty"})"), 900);
		Do(TEXT(R"({"do":"simulation_lease","ticket":"t7","holder":"h7","fence":8,"action":"release"})"), 950);
		Do(TEXT(R"({"do":[{"do":"simulation_ticket","ticket":"new","holder":"n","costs":{"p7":2},"wait":500,"ttl":500},{"do":"simulation_ticket","ticket":"pair","holder":"m","costs":{"p7":1,"p8":1},"wait":500,"ttl":500},{"do":"simulation_advance"}]})"), 960);
		Do(TEXT(R"({"do":"simulation_resource","resource":"p9","capacity":0,"redirect":"p10"})"), 970);
		Do(TEXT(R"({"do":"simulation_rename","kind":"resource","from":"p11","to":"gate"})"), 980);
		Do(TEXT(R"({"do":"simulation_rename","kind":"agent","from":"a3","to":"eve"})"), 980);
		// The schedule of a5 is over, but its row still lies there. The one of a6 holds.
		Do(TEXT(R"({"do":"simulation_assign_duty","agent":"a5","duty":"greet","duration":100,"interrupt":true})"), 990);
		Do(TEXT(R"({"do":"simulation_assign_duty","agent":"a6","duty":"greet","duration":10,"interrupt":true,"keep_schedule":true})"), 990);
		Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"last"},{"do":"simulation_assign_job","agent":"last","offers":{"next":{"reachable":true}}}]})"), 990);
		Do(TEXT(R"({"do":"simulation_assign_duty","agent":"last","duty":"x","post":"post4"})"), 990, TEXT("agent_committed"));
		for (const int64 At : {1000, 1100, 1500})
			for (int32 Page = 0; Page < 200; ++Page)
				if (!Bool(*Do(TEXT(R"({"do":"simulation_tick","limit":32})"), At), TEXT("more"))) break;
		for (int32 Quiet = 0; Quiet < 40; ++Quiet) Do(TEXT(R"({"do":"simulation_tick","limit":32})"), 1500);
		for (const TCHAR* Place : {TEXT("p7"), TEXT("p8"), TEXT("p9"), TEXT("p10"), TEXT("gate"), TEXT("p50")}) Do(FString::Printf(TEXT(R"({"do":"simulation_capacity","resource":"%s"})"), Place), 1500);
		for (const TCHAR* Agent : {TEXT("eve"), TEXT("a5"), TEXT("a6"), TEXT("a10"), TEXT("a511")}) Do(FString::Printf(TEXT(R"({"do":"simulation_read","agent":"%s"})"), Agent), 1500);
		Do(TEXT(R"({"do":"simulation_read","ticket":"new"})"), 1500);
		// What has ended just now is remembered longer than what ended before the update.
		for (const TCHAR* Ticket : {TEXT("t250"), TEXT("t330"), TEXT("t399")}) Do(FString::Printf(TEXT(R"({"do":"simulation_read","ticket":"%s"})"), Ticket), 1500);
		if (!DB.Reopen()) return false;
		const auto Kept = Families(1500);
		const FJsonObject& F = *Kept;
		TestTrue(TEXT("Nobody who is over lies among the living: ") + Json(F), Int(F, TEXT("simulation/tickets")) < Leases && Int(F, TEXT("simulation/jobs")) == 1 && Int(F, TEXT("simulation/ended")) <= 576 &&
			F.HasField(TEXT("simulation/bank")) != bOpen);
		TestTrue(TEXT("The numbers of the queue go on"), Int(*Parse(DB.Send(TEXT("number"), TEXT(R"({"do":[{"do":"simulation_ticket","ticket":"behind","holder":"n","costs":{"p50":1},"wait":500,"ttl":500},{"do":"simulation_read","ticket":"behind"}]})"), 1500).Output), TEXT("sequence")) == Past + Leases + 3);
		AddInfo(FString::Printf(TEXT("%s: most_write_steps=%lld of 30000"), bOpen ? TEXT("opened first") : TEXT("played as it was"), MostSteps));
		TestTrue(TEXT("No plan of the game comes near the limit of a commit"), MostSteps > 0 && MostSteps < 20000);
	}
	for (int32 I = 0; I < FMath::Max(Story[0].Num(), Story[1].Num()); ++I)
		if (!Story[0].IsValidIndex(I) || !Story[1].IsValidIndex(I) || Story[0][I] != Story[1][I])
		{
			AddError(FString::Printf(TEXT("Answer %d differs. As it was: %s  opened: %s"), I, Story[0].IsValidIndex(I) ? *Story[0][I].Left(700) : TEXT("nothing"), Story[1].IsValidIndex(I) ? *Story[1][I].Left(700) : TEXT("nothing")));
			break;
		}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationRenameOldWorld, "UnrealExtendedSQLGameplay.Simulation.RenameIsTheFirstChangeSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationRenameOldWorld::RunTest(const FString&)
{
	using namespace ESG;
	// A host sends its renames before anything else. In a world of the first release all places and all leases still lie in
	// one row each then, posts are plain names, and a schedule has a token of its own.
	const TCHAR* Header = TEXT(R"({"agents":{},"bank":{},"posts":{},"tickets":{},"wakes":{},"intervals":{},"wake_sequence":4})");
	const TArray<Simulation::Kit::FOldRow> Rows = {
		{TEXT("agents"), TEXT("ann"), TEXT(R"({"agent":"ann","generation":1,"seed":0,"token":3,"version":1,"due":150,"duty":"serve","post":"desk","logical_at":50,"ordinal":1})")},
		{TEXT("wakes"), TEXT("ann"), TEXT(R"({"do":"simulation_schedule","agent":"ann","generation":1,"token":3,"due":150,"duration":100,"duty":"serve","post":"desk","owner":"alice","line":"ann","sequence":4})")},
		{TEXT("posts"), TEXT("desk"), TEXT(R"("ann")")},
		{TEXT("bank"), TEXT("buckets"), TEXT(R"({"gate":{"capacity":2,"generation":1,"used":1,"revision":1},"hall":{"capacity":5,"generation":1,"used":0,"revision":1}})")},
		{TEXT("bank"), TEXT("leases"), TEXT(R"({"ride":{"holder":"ann","until":500,"fence":7,"costs":{"gate":1}}})")},
		{TEXT("bank"), TEXT("sequence"), TEXT("7")},
		{TEXT("tickets"), TEXT("ride"), TEXT(R"({"ticket":"ride","holder":"ann","state":"reserved","priority":0,"enqueued":80,"sequence":1,"until":500,"ttl":400,"costs":{"gate":1},"generations":{"gate":1},"fence":7})")},
		{TEXT("tickets"), TEXT("next"), TEXT(R"({"ticket":"next","holder":"bob","state":"waiting","priority":0,"enqueued":90,"sequence":2,"until":900,"ttl":400,"costs":{"gate":2},"generations":{"gate":1}})")},
		{TEXT("intervals"), TEXT("past"), TEXT(R"({"interval":"past","owner":"alice","timeline":[{"to":50,"gross":5}],"version":1,"cursor":50,"closed":true,"debt":0,"overdue":0,"index":1,"units":50,"carry":0,"denominator":1,"gross":5,"income":5})")}};
	struct FCase { const TCHAR* Kind; const TCHAR* From; const TCHAR* To; };
	for (const FCase& Case : {FCase{TEXT("resource"), TEXT("gate"), TEXT("portal")}, FCase{TEXT("agent"), TEXT("ann"), TEXT("eve")}, FCase{TEXT("post"), TEXT("desk"), TEXT("counter")}, FCase{TEXT("duty"), TEXT("serve"), TEXT("sell")}})
	{
		Tests::FSQLFixture DB(*this);
		if (!DB.Open() || !Simulation::Kit::WriteOld(*this, DB, Header, Rows, 100)) return false;
		auto Name = [&](const TCHAR* Kind, const TCHAR* Was) { return FString(FCString::Strcmp(Kind, Case.Kind) == 0 ? Case.To : Was); };
		const FString Gate = Name(TEXT("resource"), TEXT("gate")), Ann = Name(TEXT("agent"), TEXT("ann")), Desk = Name(TEXT("post"), TEXT("desk")), Serve = Name(TEXT("duty"), TEXT("serve"));
		DB.Send(TEXT("rename"), *FString::Printf(TEXT(R"({"do":"simulation_rename","kind":"%s","from":"%s","to":"%s"})"), Case.Kind, Case.From, Case.To), 100);
		if (!DB.Reopen()) return false;
		const auto Seats = Parse(DB.Send(TEXT("gate"), *FString::Printf(TEXT(R"({"do":"simulation_capacity","resource":"%s"})"), *Gate), 100).Output);
		TestTrue(FString(Case.Kind) + TEXT(": the gate and its lease are there"), Int(*Seats, TEXT("capacity")) == 2 && Int(*Seats, TEXT("used")) == 1 && Int(*Seats, TEXT("waiting")) == 2);
		DB.Send(TEXT("hall"), TEXT(R"({"do":"simulation_capacity","resource":"hall"})"), 100);
		DB.Send(TEXT("post"), *FString::Printf(TEXT(R"({"do":[{"do":"simulation_register","agent":"cat"},{"do":"simulation_assign_duty","agent":"cat","duty":"x","post":"%s","duration":5}]})"), *Desk), 100, TEXT("post_taken"));
		DB.Send(TEXT("release"), *FString::Printf(TEXT(R"({"do":"simulation_lease","ticket":"ride","holder":"%s","fence":7,"action":"release"})"), *Ann), 110);
		DB.Send(TEXT("tick"), TEXT(R"({"do":"simulation_tick"})"), 150);
		TestEqual(TEXT("The next one is let in"), Str(*Parse(DB.Send(TEXT("next"), TEXT(R"({"do":"simulation_read","ticket":"next"})"), 150).Output), TEXT("state")), FString(TEXT("reserved")));
		const auto Worker = Parse(DB.Send(TEXT("ann"), *FString::Printf(TEXT(R"({"do":"simulation_read","agent":"%s"})"), *Ann), 150).Output);
		TestTrue(TEXT("The schedule goes on"), Str(*Worker, TEXT("duty")) == Serve && Str(*Worker, TEXT("post")) == Desk && Int(*Worker, TEXT("due")) == 250);
		// Days that were over long ago leave with the first opening, and a repeated call still gets its answer.
		for (int32 Page = 0; Page < 20; ++Page)
			if (!Bool(*Parse(DB.Send(*FString::Printf(TEXT("open_%d"), Page), TEXT(R"({"do":"rule_open","session":"first"})"), 150).Output), TEXT("more"))) break;
		const auto Usage = Parse(DB.Send(TEXT("usage"), TEXT(R"({"do":"rule_usage"})"), 150).Output);
		TestFalse(TEXT("Nothing old among the live days"), Obj(*Usage, TEXT("families"))->HasField(TEXT("simulation/intervals")));
		TestEqual(TEXT("The day has its result"), Int(*Parse(DB.Send(TEXT("past"), TEXT(R"({"do":"simulation_interval","interval":"past","from":0,"to":50,"timeline":[{"to":50,"gross":5}]})"), 150).Output), TEXT("income")), int64(5));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationOldWorld, "UnrealExtendedSQLGameplay.Simulation.OldWorldGoesOnSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationOldWorld::RunTest(const FString&)
{
	using namespace ESG;
	// Rows as the last release has written them: all places in one row, all leases in another one, answers inside
	// the stream, posts as plain names, a wake with its own token, and records that ended long ago.
	const TCHAR* Header = TEXT(R"({"agents":{},"audience":{},"bank":{},"committed":{},"credits":{},"intervals":{},"jobs":{},"posts":{},"production":{},"scenes":{},"tickets":{},"wakes":{},"wake_sequence":4})");
	const TArray<Simulation::Kit::FOldRow> Rows = {
		{TEXT("agents"), TEXT("ann"), TEXT(R"({"agent":"ann","generation":1,"seed":0,"token":3,"version":1,"due":150,"duty":"serve","post":"desk","logical_at":50,"ordinal":1})")},
		{TEXT("agents"), TEXT("bob"), TEXT(R"({"agent":"bob","generation":1,"seed":0,"token":2,"version":1,"due":190,"duty":"travelling","segment":1,"logical_at":90,
			"route":{"origin":{"x":0,"y":0,"z":0},"goal":{"x":100,"y":0,"z":0},"start":90,"end":190,"ticket":"ride","fence":7,"route_revision":1}})")},
		{TEXT("agents"), TEXT("gone"), TEXT(R"({"agent":"gone","generation":3,"seed":0,"token":9,"version":1,"due":0,"retired":true})")},
		{TEXT("wakes"), TEXT("ann"), TEXT(R"({"do":"simulation_schedule","agent":"ann","generation":1,"token":3,"due":150,"duration":100,"duty":"serve","post":"desk","owner":"alice","line":"ann","sequence":4})")},
		{TEXT("posts"), TEXT("desk"), TEXT(R"("ann")")},
		{TEXT("bank"), TEXT("buckets"), TEXT(R"({"gate":{"capacity":2,"generation":1,"used":1,"revision":1},"hall":{"capacity":5,"generation":1,"used":4,"revision":1}})")},
		{TEXT("bank"), TEXT("leases"), TEXT(R"({"ride":{"holder":"bob","until":500,"fence":7,"costs":{"gate":1}}})")},
		{TEXT("bank"), TEXT("sequence"), TEXT("7")},
		{TEXT("tickets"), TEXT("ride"), TEXT(R"({"ticket":"ride","holder":"bob","state":"reserved","priority":0,"enqueued":80,"sequence":2,"until":500,"ttl":400,"costs":{"gate":1},"generations":{"gate":1},"fence":7,"route_agent":"bob","route_revision":1})")},
		{TEXT("tickets"), TEXT("old"), TEXT(R"({"ticket":"old","holder":"x","state":"expired","priority":0,"enqueued":1,"sequence":1,"until":2,"ttl":1,"costs":{"gate":1},"generations":{"gate":1}})")},
		{TEXT("jobs"), TEXT("done"), TEXT(R"({"job":"done","duty":"dig","duration":5,"remaining":0,"state":"completed","revision":3,"version":1,"issuer":"alice","agent":"ann","generation":1,"actions":[{"do":"rule_now"}]})")},
		{TEXT("jobs"), TEXT("next"), TEXT(R"({"job":"next","duty":"fill","duration":5,"remaining":5,"state":"offered","revision":1,"version":1,"issuer":"alice","requires":["done"],"when":{"ask":"rule_read","key":"sun","is":0}})")},
		{TEXT("scenes"), TEXT("talk"), TEXT(R"({"scene":"talk","state":"open","cast":{"a":"dan"},"generation":1,"deadline":900,"quorum":1})")},
		{TEXT("committed"), TEXT("dan"), TEXT(R"("talk")")},
		{TEXT("committed"), TEXT("eve"), TEXT(R"("long_ago")")},
		{TEXT("intervals"), TEXT("shift"), TEXT(R"({"interval":"shift","owner":"alice","timeline":[{"to":100,"denominator":3},{"to":200,"denominator":3}],"version":1,"cursor":100,"debt":0,"overdue":0,"index":1,"units":33,"carry":1,"denominator":3})")},
		{TEXT("intervals"), TEXT("press"), TEXT(R"({"interval":"press","cursor":100,"units":10,"denominator":10,"carry":0,"paid":0,"debt":0,"income":0})")},
		{TEXT("production"), TEXT("tray"), TEXT(R"({"generation":1,"balance":6,"unit":"part","owner":"alice","applied":1,"admitted":2,"pending":3,"revision":4,"journal":{"2":3},"holds":{},
			"receipts":{"make":{"revision":2,"delivered":0,"balance":10,"issuer":"alice","intent":"{\"action\":\"append\"}"},
				"take":{"revision":4,"held":0,"available":6,"display":9,"applied":1,"admitted":2,"balance":6,"pending":3,"delivered":4,"closed":false,"retired":false,"issuer":"alice",
					"intent":"{\"action\":\"withdraw\",\"amount\":4,\"applied\":0,\"do\":\"simulation_production\",\"generation\":1,\"operation\":\"take\",\"recipient\":\"alice\",\"resource\":\"tray\",\"space\":true,\"through\":1}"}}})")},
		{TEXT("credits"), TEXT("alice"), TEXT(R"({"part":4})")},
		{TEXT("agents"), TEXT("wreck"), TEXT(R"("not a row")")},
		{TEXT("tickets"), TEXT("wreck"), TEXT(R"({"ticket":"wreck","state":"reserved","until":300})")}};
	for (const bool bOpen : {true, false})
	{
		// With the opening of the core, or used at once by a host that does not know it.
		Tests::FSQLFixture DB(*this);
		if (!DB.Open() || !Simulation::Kit::WriteOld(*this, DB, Header, Rows, 100)) return false;
		if (bOpen)
		{
			FString Last;
			for (int32 Page = 0; Page < 40; ++Page)
			{
				const auto Reply = DB.Send(*FString::Printf(TEXT("open_%d"), Page), TEXT(R"({"do":"rule_open","session":"first","limit":2})"), 100);
				Last = Reply.Output;
				if (!Reply.bAccepted || !Bool(*Parse(Last), TEXT("more"))) break;
				if (Page == 1 && !DB.Reopen()) return false;
			}
			const auto Report = Parse(Last);
			TestFalse(TEXT("The world is open"), Bool(*Report, TEXT("more"), true));
			TArray<FString> Problems;
			for (const auto& P : Arr(*Report, TEXT("problems"))) Problems.Add(Str(*P->AsObject(), TEXT("record")) + TEXT(" ") + Str(*P->AsObject(), TEXT("reason")));
			TestTrue(TEXT("Damaged and repaired records are named: ") + FString::Join(Problems, TEXT(", ")), Problems.Contains(TEXT("simulation/agents/wreck damaged_row")) &&
				Problems.Contains(TEXT("simulation/tickets/wreck damaged_row")) && Problems.Contains(TEXT("simulation/buckets/hall lease_total")) && Problems.Num() == 3);
			// They do no harm until the host has looked at them, and then it can drop them.
			for (const TCHAR* Kind : {TEXT("agent"), TEXT("ticket")})
				DB.Send(*(FString(TEXT("drop_")) + Kind), *FString::Printf(TEXT(R"({"do":"simulation_resolve","kind":"%s","id":"wreck","action":"drop"})"), Kind), 100);
			const auto Usage = Parse(DB.Send(TEXT("usage"), TEXT(R"({"do":"rule_usage"})"), 100).Output);
			const FJsonObject& Families = *Obj(*Usage, TEXT("families"));
			TestTrue(TEXT("Every place in a row of its own"), Int(Families, TEXT("simulation/buckets")) == 2 && Int(Families, TEXT("simulation/leases")) == 1 && !Families.HasField(TEXT("simulation/bank")));
			TestTrue(TEXT("Ended records have moved"), Int(Families, TEXT("simulation/tickets")) == 1 && Int(Families, TEXT("simulation/jobs")) == 1);
		}
		// The walk ends where it was going to end, and the stream still knows what it has paid.
		DB.Send(TEXT("arrive"), TEXT(R"({"do":"simulation_arrive","agent":"bob","generation":1,"token":2,"segment":1,"ticket":"ride","fence":7,"route_revision":1,"generations":{"gate":1},"verified":true,"complete":true})"), 190);
		const auto Seats = Parse(DB.Send(TEXT("gate"), TEXT(R"({"do":"simulation_capacity","resource":"gate"})"), 190).Output);
		TestTrue(TEXT("One of two places taken"), Int(*Seats, TEXT("occupied")) == 1 && Int(*Seats, TEXT("value")) == 1);
		const auto Take = DB.Send(TEXT("take"), TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"withdraw","operation":"take","amount":4,"applied":0,"through":1,"recipient":"alice","space":true})"), 190);
		TestTrue(TEXT("An old operation is still known"), Int(*Parse(Take.Output), TEXT("delivered")) == 4 && Take.Events.IsEmpty());
		DB.Send(TEXT("flush"), TEXT(R"({"do":"simulation_production","resource":"tray","action":"flush","operation":"flush","applied":1,"through":2})"), 190);
		const auto Tray = Parse(DB.Send(TEXT("tray"), TEXT(R"({"do":"simulation_production","resource":"tray","action":"inspect"})"), 190).Output);
		TestTrue(TEXT("Balance and credit as before"), Int(*Tray, TEXT("balance")) == 9 && Int(*Tray, TEXT("credited")) == 4);
		// The desk is taken until ann is due, then she decides again.
		DB.Send(TEXT("dan"), TEXT(R"({"do":"simulation_register","agent":"new"})"), 190);
		const auto Next = Parse(DB.Send(TEXT("tick"), TEXT(R"({"do":"simulation_dispatch","limit":1})"), 190).Output);
		TestTrue(TEXT("Ann goes on with her schedule"), Arr(*Next, TEXT("decisions")).Num() == 1 && Int(*Arr(*Next, TEXT("decisions"))[0]->AsObject(), TEXT("logical_at")) == 150 && Int(*Next, TEXT("value")) == 250);
		DB.Send(TEXT("job"), TEXT(R"({"do":"simulation_assign_job","agent":"new","offers":{"next":{"revision":1,"reachable":true}}})"), 190);
		DB.Send(TEXT("signal"), TEXT(R"({"do":"simulation_signal","scene":"talk","generation":1,"role":"a","member":"dan"})"), 190);
		DB.Send(TEXT("cast"), TEXT(R"({"do":"simulation_scene","scene":"later","roles":{"a":{"eve":true}},"deadline":900})"), 190);
		const auto Shift = Parse(DB.Send(TEXT("shift"), TEXT(R"({"do":"simulation_interval","interval":"shift","from":100,"to":190})"), 190).Output);
		TestTrue(TEXT("The interval goes on at its boundary"), Int(*Shift, TEXT("units")) == 63 && Int(*Shift, TEXT("carry")) == 1);
		DB.Send(TEXT("press"), TEXT(R"({"do":"simulation_interval","interval":"press","from":100,"to":150,"denominator":10})"), 190);
		DB.Send(TEXT("reuse"), TEXT(R"({"do":"simulation_register","agent":"gone","generation":3})"), 190, TEXT("invalid_agent"));
		DB.Send(TEXT("fresh"), TEXT(R"({"do":"simulation_ticket","ticket":"fresh","holder":"new","costs":{"gate":1},"wait":50,"ttl":50})"), 190);
		const auto Grant = Parse(DB.Send(TEXT("grant"), TEXT(R"({"do":"simulation_advance"})"), 190).Output);
		TestTrue(TEXT("Fences go on counting"), Arr(*Grant, TEXT("grants")).Num() == 1 && Int(*Arr(*Grant, TEXT("grants"))[0]->AsObject(), TEXT("fence")) == 8 && Int(*Arr(*Grant, TEXT("grants"))[0]->AsObject(), TEXT("sequence")) == 3);
		if (!DB.Reopen()) return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationDamage, "UnrealExtendedSQLGameplay.Simulation.DamagedRowsReachNobody",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationDamage::RunTest(const FString&)
{
	using namespace ESG;
	// Every row of a busy world is broken in turn, first as another kind of value, then field by field. Each
	// operation may refuse. None of them may stop the process, and the due work of the others goes on.
	Simulation::Kit::FTown Whole(*this);
	Whole.Do(TEXT(R"({"do":[{"do":"simulation_register","agent":"ann"},{"do":"simulation_register","agent":"bob"},{"do":"simulation_register","agent":"cat"},{"do":"simulation_register","agent":"dan"},
		{"do":"simulation_define","kind":"routine","id":"day","spec":{"steps":[{"walk":{}}]}},{"do":"simulation_schedule","agent":"ann","duration":50,"routine":"day"},
		{"do":"simulation_resource","resource":"gate","capacity":2},{"do":"simulation_ticket","ticket":"one","holder":"bob","costs":{"gate":1},"wait":90,"ttl":90},
		{"do":"simulation_ticket","ticket":"two","holder":"cat","costs":{"gate":2},"wait":90,"ttl":90},{"do":"simulation_advance"},
		{"do":"simulation_travel","agent":"bob","ticket":"one","route_revision":1,"duration":40,"origin":{"x":0,"y":0,"z":0},"goal":{"x":9,"y":0,"z":0},"complete":true,"verified":true,"auto":true},
		{"do":"simulation_offer","job":"dig","duty":"dig","duration":30,"auto":true},{"do":"simulation_assign_job","agent":"cat","offers":{"dig":{"reachable":true}}},
		{"do":"simulation_offer","job":"fill","duty":"fill","duration":30,"requires":["dig"],"deadline":60},
		{"do":"simulation_need","agent":"dan","need":"food","rate":1,"high":1},{"do":"simulation_assign_duty","agent":"dan","duty":"stand","post":"door","duration":70},
		{"do":"simulation_scene","scene":"talk","roles":{"a":{"eve":true}},"within":60,"program":[{"step":"wait","for":30},{"step":"line","role":"a","line":"bye"}]},
		{"do":"simulation_production","resource":"tray","action":"open","unit":"part","balance":5,"owner":"alice"},
		{"do":"simulation_production","resource":"tray","action":"hold","operation":"h","amount":1,"recipient":"alice","ttl":20},
		{"do":"simulation_interval","interval":"shift","from":0,"to":0,"timeline":[{"to":90}]},{"do":"simulation_publish","agent":"ann","revision":0,"viewers":{"alice":"member"}},
		{"do":"simulation_define","kind":"scene","id":"song","spec":{"program":[{"step":"wait","for":5}]}},
		{"do":"simulation_define","kind":"happening","id":"fair","spec":{"every":100,"from":10,"scenes":{"song":{}},"cast":{"a":{"person":"fay"}}}},{"do":"simulation_happening","happening":"fair"}]})"));
	const TCHAR* const Plans[] = {TEXT(R"({"do":"simulation_tick","limit":32})"), TEXT(R"({"do":"simulation_dispatch"})"), TEXT(R"({"do":"simulation_advance"})"), TEXT(R"({"do":"simulation_pending","kind":"ticket"})"),
		TEXT(R"({"do":"simulation_agent_view"})"), TEXT(R"({"do":"simulation_ticket_view"})"), TEXT(R"({"do":"simulation_scene_view"})"), TEXT(R"({"do":"simulation_credit_view"})"),
		TEXT(R"({"do":"simulation_capacity","resource":"gate"})"), TEXT(R"({"do":"simulation_resource","resource":"gate","generation":2,"capacity":1})"),
		TEXT(R"({"do":"simulation_lease","ticket":"one","holder":"bob","fence":1,"action":"release"})"), TEXT(R"({"do":"simulation_agent","agent":"bob","retire":true})"),
		TEXT(R"({"do":"simulation_agent","agent":"cat","retire":true})"), TEXT(R"({"do":"simulation_signal","scene":"talk","cancel":true})"), TEXT(R"({"do":"simulation_work","job":"dig","action":"cancel"})"),
		TEXT(R"({"do":"simulation_assign_duty","agent":"ann","duty":"stand","post":"door","interrupt":true})"), TEXT(R"({"do":"simulation_production","resource":"tray","action":"close","operation":"c","applied":0})"),
		TEXT(R"({"do":"simulation_interval","interval":"shift","to":40})"), TEXT(R"({"do":"simulation_happen","happening":"fair"})"), TEXT(R"({"do":"simulation_census","role":"x","target":0})"),
		TEXT(R"({"do":"simulation_upgrade","agent":"ann"})"), TEXT(R"({"do":"rule_open","session":"again","limit":32})"), TEXT(R"({"do":"simulation_resolve","kind":"agent","id":"bob","action":"drop"})"), TEXT(R"({"do":"simulation_resolve","kind":"scene","id":"talk","action":"drop"})"), TEXT(R"({"do":"rule_prune","before":0})")};
	int32 Cases = 0, Refused = 0, Serial = 0;
	const int32 Every = Simulation::Kit::Rounds(1, 5);
	auto Try = [&](TSharedRef<FJsonObject> State)
	{
		if (++Cases % Every) return;
		for (const TCHAR* Plan : Plans)
			for (const int64 At : {int64(45), int64(400)})
			{
				FESGRequest R;
				R.Scope = TEXT("test_world"); R.Issuer = TEXT("alice"); R.Request = TEXT("d") + LexToString(++Serial); R.Now = At;
				auto Copy = State;
				Refused += !Evaluate(R, *Parse(Plan), Copy).bAccepted;
			}
	};
	const FString Healthy = Json(*Whole.State);
	const auto Junk = Parse(TEXT(R"({"v":["text",7,true,null,[],{}, {"x":1}]})"));
	for (const auto& Family : Obj(*Whole.State, TEXT("simulation"))->Values)
	{
		if (Family.Value->Type != EJson::Object) continue;
		for (const auto& Row : Family.Value->AsObject()->Values)
		{
			auto Broken = [&]() -> TPair<TSharedRef<FJsonObject>,FJsonObject*> { auto Copy = Parse(Healthy); return {Copy, Obj(*Obj(*Copy, TEXT("simulation")), FString(*Family.Key)) ? const_cast<FJsonObject*>(Obj(*Obj(*Copy, TEXT("simulation")), FString(*Family.Key))) : nullptr}; };
			for (const auto& Value : Arr(*Junk, TEXT("v")))
			{
				auto Copy = Broken();
				Copy.Value->SetField(Row.Key, Value);
				Try(Copy.Key);
			}
			if (Row.Value->Type != EJson::Object) continue;
			for (const auto& Field : Row.Value->AsObject()->Values)
				for (int32 I = 0; I < 3; ++I)
				{
					auto Copy = Broken();
					FJsonObject& Target = *const_cast<FJsonObject*>(Obj(*Copy.Value, FString(*Row.Key)));
					if (I == 2) Target.RemoveField(Field.Key);
					else Target.SetField(Field.Key, Arr(*Junk, TEXT("v"))[I ? 5 : 0]);
					Try(Copy.Key);
				}
		}
	}
	TestTrue(TEXT("Many broken worlds were tried"), Cases > 300 && Refused > 0);
	AddInfo(FString::Printf(TEXT("damaged worlds=%d plans=%d refused=%d"), Cases, Serial, Refused));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationForget, "UnrealExtendedSQLGameplay.Simulation.OldRecordsLeave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationForget::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"desk","capacity":1},{"do":"simulation_offer","job":"base","duty":"dig","duration":5},{"do":"simulation_register","agent":"ann"},
		{"do":"simulation_assign_job","agent":"ann","offers":{"base":{"reachable":true}}},{"do":"simulation_work","job":"base","action":"cancel"},
		{"do":"simulation_production","resource":"old_mill","action":"open","unit":"flour","balance":1},{"do":"simulation_production","resource":"old_mill","action":"close","operation":"a","applied":0},
		{"do":"simulation_production","resource":"old_mill","action":"pickup","operation":"b","applied":0,"recipient":"ann","space":true}]})"));
	// Two thousand short visits. The save keeps the newest endings and forgets the rest by itself.
	const int32 Visits = Simulation::Kit::Rounds(2000, 700);
	for (int32 I = 0; I < Visits; ++I)
		T.Repeat(FString::Printf(TEXT(R"({"do":[{"do":"simulation_ticket","ticket":"v%d","holder":"g%d","costs":{"desk":1},"wait":5,"ttl":5},{"do":"simulation_advance"},{"do":"simulation_lease","ticket":"v%d","holder":"g%d","fence":%d,"action":"release"}]})"),
			I, I, I, I, I + 1), I + 10);
	TestTrue(TEXT("No more than their number"), T.Count(TEXT("ended")) <= 576 && T.Count(TEXT("ended")) >= 512 && T.Count(TEXT("tickets")) == 0 && T.Count(TEXT("leases")) == 0);
	TestTrue(TEXT("The newest are still known"), T.Text(TEXT("tickets"), FString::Printf(TEXT("v%d"), Visits - 1), TEXT("state")) == TEXT("released") && T.Text(TEXT("tickets"), TEXT("v3"), TEXT("state")).IsEmpty());
	T.Is(TEXT("The answers of a removed machine leave with it"), T.Count(TEXT("receipts")), 0);
	T.Refuse(TEXT("stale_lease"), FString::Printf(TEXT(R"({"do":"simulation_lease","ticket":"v%d","holder":"g%d","fence":%d,"action":"renew","verified":true})"), Visits - 1, Visits - 1, Visits), 3000);
	// The host may forget earlier. An outcome that an open offer still reads stays.
	T.Do(TEXT(R"({"do":[{"do":"simulation_offer","job":"stone","duty":"dig","duration":5},{"do":"simulation_offer","job":"house","duty":"build","duration":5,"requires":["stone"],"on_blocked":"wait"},{"do":"simulation_work","job":"stone","action":"cancel"}]})"), 3000);
	T.Do(TEXT(R"({"do":"rule_prune","before":4000,"feature":"simulation","limit":1024})"), 4000);
	TestTrue(TEXT("Only what is needed is left"), T.Count(TEXT("ended")) == 1 && T.Text(TEXT("jobs"), TEXT("stone"), TEXT("state")) == TEXT("cancelled"));
	return true;
}
#endif
