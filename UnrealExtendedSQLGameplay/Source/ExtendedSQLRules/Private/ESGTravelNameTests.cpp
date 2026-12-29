// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGBlueprint.h"
#include "ESGTransfer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGContentFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTravelNamesTest, "UnrealExtendedSQLGameplay.Rules.TravelNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTravelNamesTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	// An update comes while ada is away, once to her home and once to the harbour. Her money gets another name, and at
	// home the house becomes something that travels.
	for (const bool bAbroad : {false,true})
	{
		Tests::FSQLFixture Home(*this), Host(*this);
		if (!Home.Open() || !Host.Open()) return false;
		int32 Serial = 0;
		auto Plan = [&](Tests::FSQLFixture& Sql, const FString& Input)
		{
			FESGRequest R;
			R.Scope = &Sql == &Home ? TEXT("home") : TEXT("harbor");
			R.Issuer = TEXT("host");
			R.Request = TEXT("plan_") + LexToString(++Serial);
			R.Input = Input;
			const auto Reply = Sql.Run(R);
			TestTrue(Input.Left(80) + TEXT(" ") + Reply.Reason,Reply.bAccepted);
			return Reply;
		};
		auto Read = [&](Tests::FSQLFixture& Sql, const TCHAR* Key)
		{
			return Int(*Parse(Plan(Sql,FString::Printf(TEXT(R"({"do":"rule_read","owner":"ada","key":"%s"})"),Key)).Output),TEXT("value"));
		};
		const FString Shared = TEXT(R"({"do":"rule_fact_define","key":"gold","revision":0,"travels":"replace"},{"do":"rule_fact_define","key":"luck","revision":0,"travels":"replace"})");
		Plan(Home,TEXT(R"({"do":[)") + Shared + TEXT(R"(,{"do":"rule_fact_define","key":"house","revision":0},{"do":"rule_fact","owner":"ada","key":"house","value":1},
			{"do":"rule_carry_facts","owner":"ada","facts":{"gold":20,"luck":3}}]})"));
		Plan(Host,TEXT(R"({"do":[)") + Shared + TEXT("]}"));
		FESGResult Confirmed;
		FESGTransferPolicy Policy;
		Policy.Trust = [](const FESGTransfer&) { return true; };
		Policy.Disclose = [](const FESGTransfer&) { return true; };
		Policy.CommittedSource = [&Confirmed](const FESGTransfer&, FESGResult& Source) { Source = Confirmed; return true; };
		UseDeclaredTravel(Policy);
		auto Go = [&](Tests::FSQLFixture& Sql, EStage Stage, int64 Checkpoint, int64 Writer, const FString& Payload)
		{
			FESGTransfer T;
			T.Player = TEXT("player_1");
			T.Character = TEXT("ada");
			T.Origin = TEXT("home");
			T.Destination = TEXT("harbor");
			T.TransferId = TEXT("trip");
			T.Catalog = TEXT("catalog_1");
			T.Request = TEXT("trip_") + LexToString(int32(Stage));
			T.Stage = Stage;
			T.Checkpoint = T.ProfileRevision = Checkpoint;
			T.Writer = Writer;
			T.Payload = Payload;
			auto Reply = MakeShared<FESGResult>();
			SubmitTransfer(Sql.Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
			Sql.Drain();
			TestTrue(FString::Printf(TEXT("Stage %d: %s"),int32(Stage),*Reply->Reason),Reply->bAccepted);
			return *Reply;
		};
		auto Writer = [](const FESGResult& Reply) { return Int(*Parse(Reply.Output),TEXT("writer")); };
		auto Payload = [](const FESGResult& Reply) { return Str(*Parse(Reply.Output),TEXT("payload")); };
		Confirmed = Go(Home,EStage::Depart,1,0,{});
		const int64 HomeWriter = Writer(Confirmed);
		const int64 Visitor = Writer(Go(Host,EStage::Admit,1,0,Payload(Confirmed)));
		TestTrue(TEXT("The purse arrives"),Read(Host,TEXT("gold")) == 20 && Read(Host,TEXT("luck")) == 3);
		Plan(Host,TEXT(R"({"do":[{"do":"rule_change","owner":"ada","key":"gold","amount":-8},{"do":"rule_fact","owner":"ada","key":"luck","clear":true}]})"));
		Plan(Home,TEXT(R"({"do":"rule_fact_define","key":"house","revision":1,"travels":"replace"})"));
		Plan(bAbroad ? Host : Home,TEXT(R"({"do":"rule_rename","kind":"fact","from":"gold","to":"coin"})"));
		if (bAbroad) TestEqual(TEXT("She keeps her money under its new name"),Read(Host,TEXT("coin")),int64(12));
		Confirmed = Go(Host,EStage::Export,2,Visitor,{});
		Go(Home,EStage::Return,2,HomeWriter,Payload(Confirmed));
		TestEqual(TEXT("The purse came home"),Read(Home,bAbroad ? TEXT("gold") : TEXT("coin")),int64(12));
		TestEqual(TEXT("What was cleared abroad is cleared"),Read(Home,TEXT("luck")),int64(0));
		TestEqual(TEXT("Nobody abroad knew the house"),Read(Home,TEXT("house")),int64(1));
	}
	return true;
}

/** What one traveller takes along. Everything has two names, and an update of the game exchanges them. */
namespace ESG::Tests
{
	struct FNamedLuggage
	{
		/** Kind, then the two names: how it is called, and how the other one is. */
		static TArray<TTuple<FString, FString, FString>> Pairs()
		{
			return {{TEXT("fact"),TEXT("trust"),TEXT("fear")},{TEXT("item"),TEXT("rope"),TEXT("honey")},{TEXT("container"),TEXT("pouch"),TEXT("crate")},{TEXT("attribute"),TEXT("strength"),TEXT("speed")},
				{TEXT("effect"),TEXT("haste"),TEXT("slow")},{TEXT("use"),TEXT("dash"),TEXT("roll")},{TEXT("quest"),TEXT("errand"),TEXT("feast")},{TEXT("track"),TEXT("fishing"),TEXT("cooking")},{TEXT("modifier"),TEXT("echo"),TEXT("charm")}};
		}
		FAutomationTestBase& Test;
		FSQLFixture Home, Host;
		int32 Serial = 0;
		bool bSwapped[2] = {};
		int64 Edition[2] = {};

		explicit FNamedLuggage(FAutomationTestBase& InTest) : Test(InTest), Home(InTest), Host(InTest) {}
		TSharedRef<FJsonObject> Do(bool bFar, const FString& Input)
		{
			FESGRequest R;
			R.Scope = bFar ? TEXT("harbor") : TEXT("home");
			R.Issuer = TEXT("ada");
			R.Request = TEXT("plan_") + LexToString(++Serial);
			R.Input = Input;
			const auto Reply = (bFar ? Host : Home).Run(R);
			Test.TestTrue(Input.Left(120) + TEXT(" ") + Reply.Reason + TEXT(" ") + Reply.Where,Reply.bAccepted);
			return Parse(Reply.Output);
		}
		bool Begin()
		{
			if (!Home.Open() || !Host.Open()) return false;
			FString Steps;
			auto Both = [&](const TCHAR* Step, const TCHAR* First, const TCHAR* Second)
			{
				for (const TCHAR* Name : {First,Second}) Steps += TEXT(",") + FString(Step).Replace(TEXT("%s"),Name);
			};
			Both(TEXT(R"({"do":"rule_fact_define","key":"%s","revision":0,"travels":"replace"})"),TEXT("trust"),TEXT("fear"));
			Both(TEXT(R"({"do":"item_define","item":"%s","max_stack":9})"),TEXT("rope"),TEXT("honey"));
			Both(TEXT(R"({"do":"item_container_define","kind":"%s","revision":0,"slots":6,"travels":true})"),TEXT("pouch"),TEXT("crate"));
			Both(TEXT(R"({"do":"effect_define","effect":"%s","seconds":600,"travels":true})"),TEXT("haste"),TEXT("slow"));
			Both(TEXT(R"({"do":"effect_use_def","use":"%s","version":1,"cooldown_ms":600000,"effects":[]})"),TEXT("dash"),TEXT("roll"));
			Both(TEXT(R"({"do":"quest_define","quest_id":"%s","version":1,"travels":true,"steps":[{"quest_step_id":"go","event":"seen","target":2}]})"),TEXT("errand"),TEXT("feast"));
			Both(TEXT(R"({"do":"progression_tree","tree":"%s","version":1,"travels":true,"nodes":{"first":{"entry":true,"price":1,"cap":9}}})"),TEXT("fishing"),TEXT("cooking"));
			Both(TEXT(R"({"do":"dynamic_library","kind":"modifier","name":"%s","revision":0,"body":{"applies":{"id":"core"},"ops":[{"op":"stat","target":{"id":"core"},"value":1}]}})"),TEXT("echo"),TEXT("charm"));
			const FString Shared = TEXT(R"({"do":[{"do":"attribute_define","version":1,"definitions":{"strength":{"travels":"replace"},"speed":{"travels":"replace"}},"sets":{"hero":{"amounts":{"strength":5,"speed":5}}}},
				{"do":"attribute_add","owner":"ada","set":"hero"})") + Steps + TEXT("]}");
			Do(false,Shared);
			Do(true,Shared);
			Do(false,TEXT(R"({"do":[{"do":"rule_fact","key":"trust","value":4},{"do":"rule_fact","key":"fear","value":2},
				{"do":"item_container_add","container":"bag","owner":"ada","kind":"pouch"},{"do":"item_give","item":"rope","to":"bag","count":4},{"do":"item_give","item":"honey","to":"bag","count":2},
				{"do":"attribute_change","owner":"ada","attribute":"strength","amount":4},{"do":"attribute_change","owner":"ada","attribute":"speed","amount":2},
				{"do":"effect_apply","effect":"haste","owner":"ada"},{"do":"effect_use","owner":"ada","use":"dash","version":1,"generation":1},
				{"do":"quest_start","run":"old","quest_id":"feast"},{"do":"rule_emit","event":"seen"},{"do":"rule_emit","event":"seen"},
				{"do":"progression_open","track":"fishing","tree":"fishing"},{"do":"progression_grant","track":"fishing","source":"gift","node":"first","count":4},
				{"do":"progression_open","track":"cooking","tree":"cooking"},{"do":"progression_grant","track":"cooking","source":"gift","node":"first","count":2},
				{"do":"dynamic_set_source","kind":"draft","source":"one","revision":0,"grants":{"echo":4,"charm":2},"travels":true}]})"));
			Do(false,TEXT(R"({"do":"quest_settle"})"));
			Do(false,TEXT(R"({"do":[{"do":"quest_start","run":"new","quest_id":"errand"},{"do":"rule_emit","event":"seen"}]})"));
			return true;
		}
		/** An update of this world: all pairs exchange their names. */
		void Swap(bool bFar)
		{
			auto Rename = [&](const FString& Kind, const FString& From, const FString& To)
			{
				if (Kind == TEXT("fact")) Do(bFar,FString::Printf(TEXT(R"({"do":"rule_rename","kind":"fact","from":"%s","to":"%s"})"),*From,*To));
				else if (Kind == TEXT("item")) Do(bFar,FString::Printf(TEXT(R"({"do":"item_migrate","revision":%lld,"updates":[{"item":"%s","renamed":"%s"}]})"),Edition[bFar]++,*From,*To));
				else if (Kind == TEXT("container")) Do(bFar,FString::Printf(TEXT(R"({"do":"item_container_define","was":"%s","kind":"%s"})"),*From,*To));
				else if (Kind == TEXT("use")) Do(bFar,FString::Printf(TEXT(R"({"do":"effect_use_def","was":"%s","use":"%s"})"),*From,*To));
				else if (Kind == TEXT("quest")) Do(bFar,FString::Printf(TEXT(R"({"do":"quest_rename","quest_id":"%s","to":"%s"})"),*From,*To));
				else if (Kind == TEXT("track")) Do(bFar,FString::Printf(TEXT(R"({"do":"progression_rename","track":"%s","to":"%s","tree":true})"),*From,*To));
				else if (Kind == TEXT("modifier")) Do(bFar,FString::Printf(TEXT(R"({"do":"dynamic_rename","modifier":"%s","to":"%s"})"),*From,*To));
				else Do(bFar,FString::Printf(TEXT(R"({"do":"%s_rename","%s":"%s","to":"%s"})"),*Kind,*Kind,*From,*To));
			};
			for (const auto& Pair : Pairs())
			{
				Rename(Pair.Get<0>(),Pair.Get<1>(),TEXT("aside"));
				Rename(Pair.Get<0>(),Pair.Get<2>(),Pair.Get<1>());
				Rename(Pair.Get<0>(),TEXT("aside"),Pair.Get<2>());
			}
			bSwapped[bFar] = !bSwapped[bFar];
		}
		/** How the thing is called in this world today that was called so in the beginning. */
		FString Today(bool bFar, const FString& Name) const
		{
			if (bSwapped[bFar]) for (const auto& Pair : Pairs()) if (Pair.Get<1>() == Name) return Pair.Get<2>(); else if (Pair.Get<2>() == Name) return Pair.Get<1>();
			return Name;
		}
		/** Everything that she has, by the first names of the things. */
		FString Say(bool bFar)
		{
			Do(bFar,TEXT(R"({"do":"quest_settle"})"));
			const auto Rows = RowsOf(bFar ? Host : Home,bFar ? TEXT("harbor") : TEXT("home"));
			auto At = [&](std::initializer_list<const TCHAR*> Path) -> const FJsonObject*
			{
				const FJsonObject* Row = &*Rows;
				for (const TCHAR* Part : Path) if (Row) Row = Obj(*Row,Part);
				return Row;
			};
			auto Count = [&](const FString& Kind, const FString& Name) -> int64
			{
				const FJsonObject Nothing;
				auto In = [&](const FJsonObject* Row) { return Int(Row ? *Row : Nothing,Name); };
				if (Kind == TEXT("fact")) return In(At({TEXT("rules"),TEXT("facts"),TEXT("ada")}));
				if (Kind == TEXT("item")) return Int(*Do(bFar,FString::Printf(TEXT(R"({"do":"item_count","owner":"ada","item":"%s"})"),*Name)),TEXT("count"));
				if (Kind == TEXT("attribute")) return int64(Num(*Do(bFar,FString::Printf(TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"%s"})"),*Name)),TEXT("amount"))) - 5;
				if (Kind == TEXT("effect")) return Int(*Do(bFar,FString::Printf(TEXT(R"({"do":"effect_stacks","owner":"ada","effect":"%s"})"),*Name)),TEXT("count"));
				if (Kind == TEXT("quest"))
				{
					const auto Known = Do(bFar,FString::Printf(TEXT(R"({"do":"quest_status","owner":"ada","quest_id":"%s"})"),*Name));
					return Int(*Known,TEXT("runs")) * 10 + Int(*Known,TEXT("done"));
				}
				if (Kind == TEXT("track")) return Int(*Do(bFar,FString::Printf(TEXT(R"({"do":"progression_rank","track":"%s","node":"first"})"),*Name)),TEXT("rank"));
				if (Kind == TEXT("modifier")) return In(At({TEXT("dynamic_actions"),TEXT("sources"),TEXT("ada|draft|one"),TEXT("grants")}));
				if (Kind == TEXT("use")) return In(At({TEXT("effects"),TEXT("cooldowns"),TEXT("ada"),TEXT("rests")})) > 0;
				int64 Bags = 0;
				if (const auto* All = At({TEXT("items"),TEXT("containers")}))
					for (const auto& Pair : All->Values) Bags += Str(*Pair.Value->AsObject(),TEXT("owner")) == TEXT("ada") && Str(*Pair.Value->AsObject(),TEXT("kind")) == Name;
				return Bags;
			};
			TArray<FString> Out;
			for (const auto& Pair : Pairs())
				for (const FString& Name : {Pair.Get<1>(),Pair.Get<2>()}) Out.Add(FString::Printf(TEXT("%s %lld"),*Name,Count(Pair.Get<0>(),Today(bFar,Name))));
			return FString::Join(Out,TEXT(", "));
		}
	};
}

// The game gets an update while she is away: at home, in the world that she visits, in both, or between her departure and her
// arrival. All that she has exchanges its names in pairs, so an old name always means something else. She comes home with what
// she has, whichever of the two worlds has the update, and also if she never arrives.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTravelContentNamesTest, "UnrealExtendedSQLGameplay.Rules.TravelContentNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTravelContentNamesTest::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	for (const TCHAR* Name : {TEXT("attributes"),TEXT("items"),TEXT("effects"),TEXT("dynamic_actions"),TEXT("progression"),TEXT("quests")})
		if (!UESGBlueprint::IsGameplayFeatureLoaded(Name)) { AddInfo(FString::Printf(TEXT("Skipped, because %s is not loaded."),Name)); return true; }
	struct FCase { const TCHAR* Name; bool bBefore, bHome, bHost, bCancelled; };
	for (const FCase& Case : {FCase{TEXT("no update"),false,false,false,false},{TEXT("at home"),false,true,false,false},{TEXT("abroad"),false,false,true,false},{TEXT("in both"),false,true,true,false},
		{TEXT("before the arrival"),true,false,false,false},{TEXT("before the arrival and once more at home"),true,true,false,false},{TEXT("before the arrival and once more in both"),true,true,true,false},{TEXT("at home, and she never arrives"),false,true,false,true}})
	{
		Tests::FNamedLuggage Ada(*this);
		if (!Ada.Begin()) return false;
		FESGResult Confirmed;
		FESGTransferPolicy Policy;
		Policy.Trust = [](const FESGTransfer&) { return true; };
		Policy.Disclose = [](const FESGTransfer&) { return true; };
		Policy.AllowCancel = [](const FESGTransfer&, FString& Evidence) { Evidence = TEXT("never_admitted"); return true; };
		Policy.CommittedSource = [&Confirmed](const FESGTransfer&, FESGResult& Source) { Source = Confirmed; return true; };
		UseDeclaredTravel(Policy);
		int32 Asked = 0;
		auto Go = [&](bool bFar, EStage Stage, int64 Checkpoint, int64 Writer, const FString& Payload)
		{
			FESGTransfer T;
			T.Player = T.Character = TEXT("ada");
			T.Origin = TEXT("home");
			T.Destination = TEXT("harbor");
			T.TransferId = TEXT("trip");
			T.Catalog = TEXT("catalog_1");
			T.Request = TEXT("trip_") + LexToString(++Asked);
			T.Stage = Stage;
			T.Checkpoint = T.ProfileRevision = Checkpoint;
			T.Writer = Writer;
			T.Payload = Payload;
			auto Reply = MakeShared<FESGResult>();
			SubmitTransfer((bFar ? Ada.Host : Ada.Home).Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
			(bFar ? Ada.Host : Ada.Home).Drain();
			TestTrue(FString::Printf(TEXT("%s, stage %d: %s %s"),Case.Name,int32(Stage),*Reply->Reason,*Reply->Where),Reply->bAccepted);
			return *Reply;
		};
		auto Writer = [](const FESGResult& Reply) { return Int(*Parse(Reply.Output),TEXT("writer")); };
		auto Payload = [](const FESGResult& Reply) { return Str(*Parse(Reply.Output),TEXT("payload")); };
		const FString Before = Ada.Say(false);
		TestEqual(TEXT("What she has"),Before,FString(TEXT("trust 4, fear 2, rope 4, honey 2, pouch 1, crate 0, strength 4, speed 2, haste 1, slow 0, dash 1, roll 0, errand 10, feast 11, fishing 4, cooking 2, echo 4, charm 2")));
		Confirmed = Go(false,EStage::Depart,1,0,{});
		const int64 HomeWriter = Writer(Confirmed);
		if (Case.bBefore)
		{
			// Both worlds are up to date when she arrives, and home answers once more.
			Ada.Swap(false);
			Ada.Swap(true);
			Confirmed = Go(false,EStage::Depart,1,0,{});
		}
		if (Case.bCancelled)
		{
			Ada.Swap(false);
			Go(false,EStage::Cancel,2,HomeWriter,{});
			TestEqual(Case.Name,Ada.Say(false),Before);
			continue;
		}
		const int64 Visitor = Writer(Go(true,EStage::Admit,1,0,Payload(Confirmed)));
		TestEqual(FString(Case.Name) + TEXT(": she arrives"),Ada.Say(true),Before);
		if (Case.bHost) Ada.Swap(true);
		const auto Name = [&](const TCHAR* First) { return Ada.Today(true,First); };
		Ada.Do(true,FString::Printf(TEXT(R"({"do":[{"do":"rule_change","key":"%s","amount":1},{"do":"item_take","owner":"ada","item":"%s","count":1},{"do":"attribute_change","owner":"ada","attribute":"%s","amount":1},
			{"do":"progression_grant","track":"%s","source":"abroad","node":"first","count":1},{"do":"rule_emit","event":"seen"}]})"),
			*Name(TEXT("fear")),*Name(TEXT("honey")),*Name(TEXT("speed")),*Name(TEXT("cooking"))));
		Confirmed = Go(true,EStage::Export,2,Visitor,{});
		if (Case.bHome) Ada.Swap(false);
		Go(false,EStage::Return,2,HomeWriter,Payload(Confirmed));
		TestEqual(FString(Case.Name) + TEXT(": she is home"),Ada.Say(false),
			FString(TEXT("trust 4, fear 3, rope 4, honey 1, pouch 1, crate 0, strength 4, speed 3, haste 1, slow 0, dash 1, roll 0, errand 11, feast 11, fishing 4, cooking 3, echo 4, charm 2")));
	}
	return true;
}
#endif
