// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "Math/RandomStream.h"

// Every feature has tests of its own for what a character takes along. Here they meet. One character with a purse, a bag,
// a worn sword, talents, experience, a wound, a map, a blessing that runs out and a memory of the smith goes back and
// forth between two worlds. Departures are called off, databases close at any moment, and she trades with somebody who
// stays. Sometimes the other world is lost while she is there, and she finds her old visit in it when she comes again.
// A simple model knows what she must have wherever she is.
namespace ESG::Traveller
{
	using EStage = EESGTransferStage;
	struct FLife
	{
		int64 Gold = 1000, Ore = 20, Tokens = 0, Xp = 0, Ranks = 0, Health = 100, Gifts = 0;
		TSet<int32> Places;
		/** World milliseconds of the blessing that are left. */
		int64 Blessed = 0;
		bool bArmed = true;
	};
	struct FPlay
	{
		FAutomationTestBase& Test;
		Tests::FSQLFixture Home, Abroad;
		FESGTransferPolicy Policy;
		FESGResult Luggage, Source;
		FLife Ada;
		int64 Clock[2] = {}, Bob[2] = {5,5}, Writer[2] = {}, Checkpoint = 0;
		int32 Serial = 0, Trip = 0, Talks = 0;
		bool bAbroad = false, bBody = false, bFound = false;
		/** What the last journeys have left out, for a failure that shows only later. */
		TArray<FString> Told;

		explicit FPlay(FAutomationTestBase& InTest) : Test(InTest), Home(InTest), Abroad(InTest)
		{
			Policy.Trust = [](const FESGTransfer&) { return true; };
			Policy.Disclose = [](const FESGTransfer&) { return true; };
			Policy.AllowCancel = [](const FESGTransfer&, FString& Evidence) { Evidence = TEXT("never_admitted"); return true; };
			Policy.CommittedSource = [this](const FESGTransfer&, FESGResult& Out) { Out = Source; return true; };
			UseDeclaredTravel(Policy);
		}
		Tests::FSQLFixture& World(bool bFar) { return bFar ? Abroad : Home; }
		TSharedRef<FJsonObject> Do(bool bFar, const FString& Plan, const TCHAR* Issuer = TEXT("ada"), const TCHAR* Refusal = TEXT(""), bool bLook = false)
		{
			FESGRequest R;
			R.Scope = bFar ? TEXT("harbor") : TEXT("home");
			R.Issuer = Issuer;
			R.Request = TEXT("step_") + LexToString(++Serial);
			R.Now = Clock[bFar];
			R.bPreview = bLook;
			R.Input = Plan;
			const auto Reply = World(bFar).Run(R);
			if (Reply.Reason != Refusal) Test.AddError(FString::Printf(TEXT("Step %d, trip %d: %s => %s %s, expected %s"),Serial,Trip,*Plan.Left(220),*Reply.Reason,*Reply.Where,Refusal));
			return Parse(Reply.Output);
		}
		int64 Ask(bool bFar, const TCHAR* Question, const TCHAR* Field = TEXT("value")) { return Int(*Do(bFar,Question,TEXT("ada"),TEXT(""),true),Field,-1); }
		/** Her container with this role. Abroad it has a name that nobody knows beforehand. */
		FString Bag(bool bFar, const TCHAR* Role)
		{
			const auto Seen = Do(bFar,TEXT(R"({"do":"item_bags"})"),TEXT("ada"),TEXT(""),true);
			for (const auto& Pair : Obj(*Seen,TEXT("bags"))->Values)
				if (Str(*Pair.Value->AsObject(),TEXT("role")) == Role) return FString(*Pair.Key);
			return {};
		}
		/** Move so many of one item from one container to another, whatever the stacks are called. */
		void Move(bool bFar, const TCHAR* Item, int64 Count, const FString& From, const FString& To)
		{
			FString Lines;
			const auto Seen = Do(bFar,FString::Printf(TEXT(R"({"do":"item_contents","container":"%s","limit":256})"),*From),From == TEXT("bob_chest") ? TEXT("bob") : TEXT("ada"),TEXT(""),true);
			if (const auto* Stacks = Obj(*Seen,TEXT("contents")))
				for (const auto& Pair : Stacks->Values)
				{
					const auto& Stack = *Pair.Value->AsObject();
					const int64 Taken = Str(Stack,TEXT("item")) == Item ? FMath::Min(Count,Int(Stack,TEXT("count"))) : 0;
					if (Taken <= 0) continue;
					Lines += FString::Printf(TEXT(R"(%s{"stack":"%s","from":"%s","to":"%s","count":%lld})"),Lines.IsEmpty() ? TEXT("") : TEXT(","),*Pair.Key,*From,*To,Taken);
					Count -= Taken;
				}
			Do(bFar,FString::Printf(TEXT(R"({"do":"item_move","moves":[%s]})"),*Lines),TEXT("host"));
		}
		void Pass(bool bFar, int64 Time)
		{
			Clock[bFar] += Time;
			if (bFar == bAbroad) Ada.Blessed = FMath::Max<int64>(0,Ada.Blessed - Time);
			Do(bFar,TEXT(R"({"do":[{"do":"effect_advance"},{"do":"quest_settle"},{"do":"rule_wake","limit":16}]})"),TEXT("host"));
		}
		void Compare(const TCHAR* When)
		{
			const bool bFar = bAbroad;
			const int64 Speed = 100 + 10 * int32(Ada.bArmed) + 5 * int32(Ada.Blessed > 0), Attack = 10 + 5 * Ada.Ranks;
			const FString Want = FString::Printf(TEXT("gold %lld, ore %lld, tokens %lld, speed %lld, attack %lld, health %lld, ranks %lld, xp %lld, places %d, gifts %lld, blessed %lld, bob %lld"),
				Ada.Gold,Ada.Ore,Ada.Tokens,Speed,Attack,Ada.Health,Ada.Ranks,Ada.Xp,Ada.Places.Num(),Ada.Gifts,Ada.Blessed,Bob[bFar]);
			auto Units = [&](const TCHAR* Item) { return Ask(bFar,*FString::Printf(TEXT(R"({"do":"item_count","owner":"ada","roles":["storage"],"item":"%s"})"),Item),TEXT("count")); };
			auto Amount = [&](const TCHAR* Name) { return Ask(bFar,*FString::Printf(TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"%s"})"),Name),TEXT("amount")); };
			const auto Quest = Do(bFar,TEXT(R"({"do":"quest_view","run":"map"})"),TEXT("ada"),TEXT(""),true);
			const auto* Steps = Obj(*Quest,TEXT("steps"));
			const FString Got = FString::Printf(TEXT("gold %lld, ore %lld, tokens %lld, speed %lld, attack %lld, health %lld, ranks %lld, xp %lld, places %d, gifts %lld, blessed %lld, bob %lld"),
				Ask(bFar,TEXT(R"({"do":"rule_read","key":"gold"})")),Units(TEXT("ore")),Ask(bFar,TEXT(R"({"do":"rule_read","key":"tokens"})")),Amount(TEXT("speed")),Amount(TEXT("attack")),Amount(TEXT("health")),
				Ask(bFar,TEXT(R"({"do":"progression_rank","track":"talents","of":"ada","node":"power","basis":"owned"})"),TEXT("rank")),
				Ask(bFar,TEXT(R"({"do":"progression_meter","track":"talents","of":"ada","metric":"xp"})"),TEXT("current")),
				Steps && Obj(*Steps,TEXT("chart")) ? int32(Int(*Obj(*Steps,TEXT("chart")),TEXT("count"))) : -1,
				Ask(bFar,TEXT(R"({"do":"dialogue_times","key":"gift","event":"answered","per":"relationship","speaker":"smith_7"})"),TEXT("count")),
				Ada.Blessed > 0 ? Ask(bFar,TEXT(R"({"do":"effect_left","owner":"ada","effect":"blessing"})"),TEXT("remaining")) : 0,
				Ask(bFar,TEXT(R"({"do":"item_count","from":"bob_chest","item":"ore"})"),TEXT("count")));
			if (Got != Want) Test.AddError(FString::Printf(TEXT("%s, step %d, trip %d, %s\n is   %s\n want %s\n %s"),When,Serial,Trip,bFar ? TEXT("abroad") : TEXT("at home"),*Got,*Want,*FString::Join(TArrayView<const FString>(Told).Right(12),TEXT("\n "))));
		}
		bool Go(EStage Stage, const TCHAR* Refusal = TEXT(""))
		{
			const bool bFar = Stage == EStage::Admit || Stage == EStage::Export;
			if (Stage != EStage::Admit && Stage != EStage::Return) ++Checkpoint;
			FESGTransfer T;
			T.Player = T.Character = TEXT("ada");
			T.Origin = TEXT("home");
			T.Destination = TEXT("harbor");
			T.TransferId = TEXT("trip_") + LexToString(Trip);
			T.Catalog = TEXT("catalog_1");
			T.Request = FString::Printf(TEXT("trip_%d_%d_%d"),Trip,int32(Stage),++Serial);
			T.Stage = Stage;
			T.Checkpoint = T.ProfileRevision = Checkpoint;
			T.Now = Clock[bFar];
			T.Writer = Stage == EStage::Depart || Stage == EStage::Admit ? 0 : Writer[bFar];
			if (Stage != EStage::Depart && Stage != EStage::Export) T.Payload = Str(*Parse(Luggage.Output),TEXT("payload"));
			// The home world is asked about this moment. The way back is vouched for by the export itself.
			if (Stage == EStage::Return) Source = Luggage;
			if (Stage == EStage::Admit)
			{
				auto Ask = T;
				Ask.Stage = EStage::Inspect;
				Ask.AtOrigin = true;
				Ask.Request += TEXT("_ask");
				Ask.Payload.Reset();
				Ask.Now = Clock[false];
				SubmitTransfer(Home.Db.ToSharedRef(),Ask,Policy,[this](FESGResult Result) { Source = MoveTemp(Result); });
				Home.Drain();
				bFound = false;
			}
			auto Reply = MakeShared<FESGResult>();
			SubmitTransfer(World(bFar).Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
			World(bFar).Drain();
			if (Reply->Reason != Refusal) Test.AddError(FString::Printf(TEXT("Stage %d of trip %d: %s %s"),int32(Stage),Trip,*Reply->Reason,*Reply->Where));
			if (!Reply->bAccepted) return false;
			Told.Add(FString::Printf(TEXT("Trip %d, stage %d"),Trip,int32(Stage)));
			for (const auto& E : Reply->Events)
				if (const auto& Event = *E->AsObject(); Event.HasField(TEXT("void")) || Event.HasField(TEXT("kept")) || Str(Event,TEXT("event")) == TEXT("transfer_left_out") || Event.HasField(TEXT("ended_by")))
					Told.Last() += TEXT(" ") + Json(Event).Left(400);
			if (Stage == EStage::Depart || Stage == EStage::Export) Luggage = *Reply;
			if (Stage == EStage::Depart || Stage == EStage::Admit) Writer[bFar] = Int(*Parse(Reply->Output),TEXT("writer"));
			return true;
		}
		/** Something that a game does with her where she is. */
		void Live(FRandomStream& Dice)
		{
			const bool bFar = bAbroad;
			const int64 N = Dice.RandRange(1,6);
			auto Revision = [&] { return Ask(bFar,TEXT(R"({"do":"progression_rank","track":"talents","of":"ada","node":"power"})"),TEXT("revision")); };
			switch (Dice.RandRange(0,12))
			{
			case 0: Do(bFar,FString::Printf(TEXT(R"({"do":"rule_change","key":"gold","amount":%lld})"),N)); Ada.Gold += N; break;
			case 1: if (Ada.Gold >= N) { Do(bFar,FString::Printf(TEXT(R"({"do":"rule_change","key":"gold","amount":-%lld})"),N)); Ada.Gold -= N; } break;
			case 2: Do(bFar,FString::Printf(TEXT(R"({"do":"item_give","item":"ore","count":%lld,"to":"%s"})"),N,*Bag(bFar,TEXT("storage")))); Ada.Ore += N; bFound = true; break;
			case 3: if (Ada.Ore >= N) { Do(bFar,FString::Printf(TEXT(R"({"do":"item_take","item":"ore","count":%lld,"owner":"ada","roles":["storage"]})"),N)); Ada.Ore -= N; } break;
			case 4:
				if (Ada.Gold < 10 || Ada.Ranks >= 40) break;
				Do(bFar,FString::Printf(TEXT(R"({"do":"progression_buy","track":"talents","of":"ada","revision":%lld,"path":["power"],"total":10,"expires":900000000})"),Revision()));
				Ada.Gold -= 10; ++Ada.Ranks;
				break;
			case 5: Do(bFar,FString::Printf(TEXT(R"({"do":"progression_add","track":"talents","of":"ada","revision":%lld,"metric":"xp","amount":%lld,"occurrence":"kill_%d"})"),Revision(),N,Serial),TEXT("host")); Ada.Xp += N; break;
			case 6: Do(bFar,FString::Printf(TEXT(R"({"do":"attribute_change","owner":"ada","attribute":"health","amount":-%lld})"),N * 5),TEXT("host")); Ada.Health = FMath::Max<int64>(0,Ada.Health - N * 5); break;
			case 7: Do(bFar,FString::Printf(TEXT(R"({"do":"attribute_change","owner":"ada","attribute":"health","amount":%lld})"),N * 4),TEXT("host")); Ada.Health = FMath::Min<int64>(100,Ada.Health + N * 4); break;
			case 8:
			{
				const int32 Place = Dice.RandRange(1,40);
				Do(bFar,FString::Printf(TEXT(R"({"do":"rule_emit","event":"charted","place":"place_%d"})"),Place));
				Do(bFar,TEXT(R"({"do":"quest_settle"})"));
				Ada.Places.Add(Place);
				break;
			}
			case 9: if (Ada.Blessed <= 0) { Do(bFar,TEXT(R"({"do":"effect_apply","effect":"blessing","owner":"ada","source":"priest"})"),TEXT("host")); Ada.Blessed = 10000; } break;
			case 10:
			{
				if (Ada.Gifts >= 5) break;
				const FString Talk = TEXT("talk_") + LexToString(++Talks);
				Do(bFar,FString::Printf(TEXT(R"({"do":"dialogue_start","session":"%s","dialogue":"smith","membership":"m","speakers":{"smith":{"id":"smith_7"}}})"),*Talk));
				Do(bFar,FString::Printf(TEXT(R"({"do":"dialogue_choose","session":"%s","membership":"m","step":2,"offer":1,"edge":"gift"})"),*Talk));
				++Ada.Gifts; ++Ada.Tokens;
				break;
			}
			case 11:
			{
				const FString From = Bag(bFar,Ada.bArmed ? TEXT("equipment") : TEXT("storage")), To = Bag(bFar,Ada.bArmed ? TEXT("storage") : TEXT("equipment"));
				Move(bFar,TEXT("sword"),1,From,To);
				Ada.bArmed = !Ada.bArmed;
				break;
			}
			default:
			{
				// Bob keeps his chest, whoever visits.
				const bool bSells = Dice.FRand() < .5f;
				if (bSells ? Ada.Ore < N : Bob[bFar] < N) break;
				const FString Mine = Bag(bFar,TEXT("storage"));
				Move(bFar,TEXT("ore"),N,bSells ? Mine : TEXT("bob_chest"),bSells ? TEXT("bob_chest") : Mine);
				Ada.Ore += bSells ? -N : N; Bob[bFar] += bSells ? N : -N;
				bFound = true;
				break;
			}
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTravellerTest, "UnrealExtendedSQLGameplay.Journeys.TravellerWithEverything",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGTravellerTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Traveller;
	for (const TCHAR* Needed : {TEXT("item_give"),TEXT("effect_apply"),TEXT("progression_buy"),TEXT("quest_settle"),TEXT("dialogue_start")})
		if (OwnerOf(Needed).IsEmpty()) return true;
	const TCHAR* Shared = TEXT(R"({"do":[{"do":"rule_fact_define","key":"gold","revision":0,"min":0,"travels":"replace"},{"do":"rule_fact_define","key":"tokens","revision":0,"travels":"replace"},
		{"do":"attribute_define","version":1,"definitions":{"speed":{"minimum":0},"attack":{"minimum":0},"health":{"kind":"pool","maximum":100,"amount":100,"travels":"replace"}},"sets":{"hero":{"amounts":{"speed":100,"attack":10,"health":100}}}},
		{"do":"effect_define","effect":"light","lifetime":"endless","stacking":{"by":"source"},"while_active":[{"attribute":"speed","amount":10}]},
		{"do":"effect_define","effect":"blessing","seconds":10,"travels":true,"while_active":[{"attribute":"speed","amount":5}]},
		{"do":"item_define","item":"ore","max_stack":10},{"do":"item_define","item":"sword","gives":[{"effect":"light","in":["equipment"]}]},
		{"do":"progression_tree","tree":"talents","version":1,"travels":true,"nodes":{"power":{"entry":true,"price":10,"cap":50,"gives":[{"attribute":"attack","amount":5}]}},"metrics":{"xp":[{"at":1000000,"actions":[{"do":"rule_change","key":"gold","amount":1}]}]}},
		{"do":"quest_define","quest_id":"map","version":1,"travels":true,"steps":[{"quest_step_id":"chart","event":"charted","counts":"different","count_key":"place","target":1000}]},
		{"do":"dialogue_define","dialogue":"smith","nodes":{"start":{"type":"start","next":"hello"},"hello":{"type":"line","text":"hello","speaker":"smith","options":["gift","bye"]},
			"gift":{"type":"option","button":"gift","memory":"gift","per":"relationship","cap":5,"travels":true,"next":"hand_over"},"bye":{"type":"option","button":"bye","next":"done"},
			"hand_over":{"type":"step","actions":[{"do":"rule_change","key":"tokens","amount":1}],"next":"done"},"done":{"type":"end"}}},
		{"do":"item_container_add","container":"bob_chest","owner":"bob","slots":200},{"do":"item_give","item":"ore","to":"bob_chest","count":5}]})");
	int32 Trials = 3;
	const bool bEarlyBody = FParse::Param(FCommandLine::Get(),TEXT("ESGTravelEarlyBody"));
	FParse::Value(FCommandLine::Get(),TEXT("ESGTravelTrials="),Trials);
	for (int32 Trial = 0; Trial < Trials && !HasAnyErrors(); ++Trial)
	{
		FRandomStream Dice(7100 + Trial);
		FPlay Play(*this);
		if (!Play.Home.Open() || !Play.Abroad.Open()) return false;
		Play.Do(false,Shared,TEXT("host"));
		Play.Do(true,Shared,TEXT("host"));
		Play.Clock[true] = 5000000;
		Play.Do(false,TEXT(R"({"do":[{"do":"attribute_add","owner":"ada","set":"hero"},{"do":"rule_change","key":"gold","amount":1000},
			{"do":"item_container_add","container":"bag","owner":"ada","slots":200,"travels":true},{"do":"item_container_add","container":"gear","owner":"ada","role":"equipment","slots":3,"travels":true},
			{"do":"item_give","item":"ore","to":"bag","count":20},{"do":"item_give","item":"sword","to":"gear"},{"do":"progression_open","track":"talents","tree":"talents","of":"ada"},{"do":"quest_start","run":"map","quest_id":"map"}]})"));
		Play.Compare(TEXT("At the start"));
		auto Crash = [&](bool bFar)
		{
			if (Dice.FRand() > .25f) return;
			Play.World(bFar).Reopen();
			Play.Do(bFar,FString::Printf(TEXT(R"({"do":"rule_open","session":"start_%d","limit":64})"),++Play.Serial),TEXT("host"));
		};
		for (Play.Trip = 1; Play.Trip <= 12 && !HasAnyErrors(); ++Play.Trip)
		{
			for (int32 I = Dice.RandRange(3,12); I > 0; --I) { Play.Live(Dice); if (Dice.FRand() < .3f) Play.Pass(Play.bAbroad,Dice.RandRange(1,4000)); }
			Play.Compare(TEXT("Before the departure"));
			const FLife AtHome = Play.Ada;
			Crash(false);
			if (!Play.Go(EStage::Depart)) break;
			Play.Do(false,TEXT(R"({"do":"progression_buy","track":"talents","of":"ada","revision":0,"path":["power"],"total":10,"expires":900000000})"),TEXT("ada"),TEXT("track_away"));
			TestEqual(TEXT("Nothing of hers can be used at home"),Play.Ask(false,TEXT(R"({"do":"item_count","owner":"ada","roles":["storage","equipment"]})"),TEXT("count")),int64(0));
			// The world at home goes on without her.
			Play.bAbroad = true;
			Play.Clock[false] += Dice.RandRange(0,60000);
			Play.Do(false,TEXT(R"({"do":[{"do":"rule_emit","event":"charted","place":"nowhere"},{"do":"effect_advance"},{"do":"quest_settle"},{"do":"rule_wake","limit":16}]})"));
			Crash(false);
			if (Dice.FRand() < .25f)
			{
				Play.bAbroad = false;
				if (!Play.Go(EStage::Cancel)) break;
				Play.Compare(TEXT("Called off"));
				continue;
			}
			// A game makes her body before or after the arrival, and sometimes it has kept the one of the last visit.
			auto Body = [&] { if (!Play.bBody) Play.Do(true,TEXT(R"({"do":"attribute_add","owner":"ada","set":"hero"})"),TEXT("host")); Play.bBody = true; };
			if (bEarlyBody || Dice.FRand() < .5f) Body();
			if (!Play.Go(EStage::Admit)) break;
			Body();
			Play.Compare(TEXT("On arrival"));
			for (int32 I = Dice.RandRange(0,15); I > 0; --I) { Play.Live(Dice); if (Dice.FRand() < .3f) Play.Pass(true,Dice.RandRange(1,4000)); }
			Crash(true);
			Play.Compare(TEXT("Before the way home"));
			if (Dice.FRand() < .3f && !Play.bFound)
			{
				// The harbor does not answer any more. She goes on at home as she has left it, and nobody ends her visit. What
				// she had found or sold there needs a model of every unit, so another test looks at that.
				Play.bAbroad = false;
				Play.Ada = AtHome;
				if (!Play.Go(EStage::Cancel)) break;
				Play.Compare(TEXT("Back from a world that is lost"));
				continue;
			}
			if (!Play.Go(EStage::Export)) break;
			TestTrue(TEXT("Nothing of hers stays abroad"),Play.Bag(true,TEXT("storage")).IsEmpty() && Play.Bag(true,TEXT("equipment")).IsEmpty() && Play.Ask(true,TEXT(R"({"do":"rule_read","key":"gold"})")) == 0);
			if (Dice.FRand() < .5f) 
			{
				Play.Do(true,FString::Printf(TEXT(R"({"do":"effect_retire","owner":"ada","generation":%lld})"),Play.Ask(true,TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"speed"})"),TEXT("generation"))),TEXT("host"));
				Play.bBody = false;
			}
			Crash(false);
			Crash(true);
			Play.bAbroad = false;
			if (!Play.Go(EStage::Return)) break;
			Play.Compare(TEXT("Home again"));
		}
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLostWorldTest, "UnrealExtendedSQLGameplay.Journeys.LostWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGLostWorldTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Traveller;
	if (OwnerOf(TEXT("item_give")).IsEmpty()) return true;
	FPlay Play(*this);
	if (!Play.Home.Open() || !Play.Abroad.Open()) return false;
	for (const bool bFar : {false,true}) Play.Do(bFar,TEXT(R"({"do":[{"do":"item_define","item":"ore","max_stack":10},{"do":"item_define","item":"crown"},{"do":"item_define","item":"ring"}]})"),TEXT("host"));
	Play.Do(false,TEXT(R"({"do":[{"do":"item_container_add","container":"bag","owner":"ada","slots":50,"travels":true},{"do":"item_give","item":"ore","to":"bag","count":25}]})"));
	auto Has = [&](bool bFar, const TCHAR* Who = TEXT("ada"))
	{
		// Her bag leaves the harbor with her.
		if (Who == FString(TEXT("ada")) && Play.Bag(bFar,TEXT("storage")).IsEmpty()) return FString(TEXT("no bag"));
		FString Out;
		for (const TCHAR* Item : {TEXT("ore"),TEXT("crown"),TEXT("ring")})
			Out += FString::Printf(TEXT("%lld "),Int(*Play.Do(bFar,FString::Printf(TEXT(R"({"do":"item_count","owner":"%s","roles":["storage"],"item":"%s"})"),Who,Item),Who,TEXT(""),true),TEXT("count"),-1));
		return Out;
	};
	auto Find = [&](const TCHAR* Item, int64 Count) { Play.Do(true,FString::Printf(TEXT(R"({"do":"item_give","item":"%s","count":%lld,"to":"%s"})"),Item,Count,*Play.Bag(true,TEXT("storage")))); };
	auto Trip = [&](std::initializer_list<EStage> Stages) { for (const EStage Stage : Stages) Play.Go(Stage); };

	// The harbor crashes after she has found something, and she calls the journey off. The harbor comes back from its last save.
	Play.Trip = 1;
	Trip({EStage::Depart,EStage::Admit});
	Find(TEXT("ore"),7);
	Find(TEXT("crown"),1);
	Play.Go(EStage::Cancel);
	TestEqual(TEXT("At home she has what she had"),Has(false),FString(TEXT("25 0 0 ")));
	Play.Trip = 2;
	Trip({EStage::Depart,EStage::Admit});
	TestEqual(TEXT("Hers once, and what she had found"),Has(true),FString(TEXT("32 1 0 ")));
	Trip({EStage::Export,EStage::Return});
	TestEqual(TEXT("Now it comes home"),Has(false),FString(TEXT("32 1 0 ")));
	TestEqual(TEXT("Nothing of it stays"),Has(true),FString(TEXT("no bag")));

	// She brings a ring home. Then the harbor goes back to the moment before, in which she still has it there.
	Play.Trip = 3;
	Trip({EStage::Depart,EStage::Admit});
	Find(TEXT("ring"),1);
	if (!Play.Abroad.Save()) return false;
	Trip({EStage::Export,EStage::Return});
	if (!Play.Abroad.Load(0)) return false;
	TestTrue(TEXT("One at home and one there"),Has(false) == TEXT("32 1 1 ") && Has(true) == TEXT("32 1 1 "));
	Play.Trip = 4;
	Trip({EStage::Depart,EStage::Admit});
	TestEqual(TEXT("When she comes, there is only hers"),Has(true),FString(TEXT("32 1 1 ")));
	Trip({EStage::Export,EStage::Return});
	TestEqual(TEXT("And at home as well"),Has(false),FString(TEXT("32 1 1 ")));

	// Carl lives in the harbor. She gives him her crown and four ore, which join three of his own, and calls the journey
	// off. Then he brings everything to her home.
	Play.Trip = 5;
	Trip({EStage::Depart,EStage::Admit});
	Play.Do(true,TEXT(R"({"do":[{"do":"item_container_add","container":"carls","owner":"carl","slots":9,"travels":true},{"do":"item_give","item":"ore","to":"carls","count":3}]})"),TEXT("host"));
	Play.Move(true,TEXT("crown"),1,Play.Bag(true,TEXT("storage")),TEXT("carls"));
	Play.Move(true,TEXT("ore"),4,Play.Bag(true,TEXT("storage")),TEXT("carls"));
	TestEqual(TEXT("Now he has them"),Has(true,TEXT("carl")),FString(TEXT("7 1 0 ")));
	Play.Go(EStage::Cancel);
	TestEqual(TEXT("And she at home"),Has(false),FString(TEXT("32 1 1 ")));
	for (const EStage Stage : {EStage::Depart,EStage::Admit})
	{
		FESGTransfer T;
		T.Player = T.Character = TEXT("carl");
		T.Origin = TEXT("harbor");
		T.Destination = TEXT("home");
		T.TransferId = TEXT("trip_of_carl");
		T.Catalog = TEXT("catalog_1");
		T.Request = TEXT("carl_") + LexToString(int32(Stage));
		T.Stage = Stage;
		T.Checkpoint = T.ProfileRevision = 1;
		if (Stage == EStage::Admit) T.Payload = Str(*Parse(Play.Source.Output),TEXT("payload"));
		auto& Side = Play.World(Stage == EStage::Depart);
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Side.Db.ToSharedRef(),T,Play.Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Side.Drain();
		TestEqual(TEXT("Carl visits her"),Reply->Reason,FString());
		Play.Source = *Reply;
	}
	TestEqual(TEXT("Only his own ore comes in"),Has(false,TEXT("carl")),FString(TEXT("3 0 0 ")));
	TestEqual(TEXT("Her things are there once"),Has(false),FString(TEXT("32 1 1 ")));
	return !HasAnyErrors();
}
#endif
