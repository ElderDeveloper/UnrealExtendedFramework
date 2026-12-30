// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectTestTools.h"
#include "ESGTransfer.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace ESG::Tests::Effects
{
	/** One request in memory, whatever comes of it. */
	static FESGResult Try(FMemoryWorld& W, const FString& Plan, int64 Now)
	{
		FESGRequest R;
		R.Scope = TEXT("memory");
		R.Issuer = TEXT("alice");
		R.Request = TEXT("r") + LexToString(++W.Requests);
		R.Now = Now;
		R.Input = Plan;
		return Evaluate(R,*Parse(Plan),W.State);
	}
	/** Rows of effects that a plan has changed. */
	static int32 Changed(const FJsonObject& Before, const FJsonObject& After)
	{
		int32 Count = 0;
		const auto* Old = Obj(Before,TEXT("effects"));
		const auto* New = Obj(After,TEXT("effects"));
		for (const auto* Side : {Old,New})
			for (const FString& Family : World::SortedKeys(*Side))
			{
				const auto* L = Obj(*Old,Family);
				const auto* R = Obj(*New,Family);
				const auto* Mine = Obj(*Side,Family);
				if (!Mine || (Side == New && L)) continue;
				TSet<FString> Keys;
				for (const auto* Rows : {L,R}) if (Rows) for (const auto& Pair : Rows->Values) Keys.Add(FString(*Pair.Key));
				for (const FString& Key : Keys)
				{
					const auto A = L ? L->TryGetField(Key) : nullptr, B = R ? R->TryGetField(Key) : nullptr;
					Count += !A || !B || !Same(*A,*B);
				}
			}
		return Count;
	}
	static FString Name(int32 I) { return FString::Printf(TEXT("u_%03d"),I); }

	/** Somebody blessed on every one of so many owners, written as the first release did. */
	static bool FormerWorld(FMemoryWorld& W, int32 Owners)
	{
		W.Send(TEXT(R"({"do":"effect_define","effect":"aura","lifetime":"endless","stacking":{"by":"target"},"while_active":[{"attribute":"speed","amount":1}]})"));
		for (int32 I=0; I<Owners; I+=20)
		{
			FString Steps;
			for (int32 J=I; J<FMath::Min(Owners,I+20); ++J)
				Steps += FString::Printf(TEXT(R"(%s{"do":"attribute_add","owner":"%s","attributes":{"speed":{"amount":10}}},{"do":"effect_apply","owner":"%s","effect":"aura"})"),J > I ? TEXT(",") : TEXT(""),*Name(J),*Name(J));
			W.Send(TEXT(R"({"do":[)") + Steps + TEXT("]}"));
		}
		if (!W.Last.bAccepted) return false;
		const auto Program = Parse(TEXT(R"({"effect":"aura","lifetime":"endless","stacking":{},"while_active":[{"amount":1,"attribute":"speed"}]})"));
		const auto Now = Clone(*W.State);
		auto& Effects = Ensure(*Now,TEXT("effects"));
		auto Old = Parse(TEXT(R"({"catalog":{"aura":{"do":"effect_define","effect":"aura","lifetime":"endless","stacking":{},"while_active":[{"amount":1,"attribute":"speed"}]}},"groups":{},"live":{}})"));
		Old->SetNumberField(TEXT("sequence"),Int(Effects,TEXT("sequence")));
		for (const auto& Pair : Obj(Effects,TEXT("live"))->Values)
		{
			auto M = Clone(*Pair.Value->AsObject());
			M->RemoveField(TEXT("pin"));
			M->SetObjectField(TEXT("program"),Clone(*Program));
			auto Group = MakeShared<FJsonObject>();
			for (const TCHAR* Field : {TEXT("cue_group"),TEXT("effect"),TEXT("generation"),TEXT("owner")}) Group->SetField(Field,M->TryGetField(Field));
			Group->SetArrayField(TEXT("members"),{MakeShared<FJsonValueString>(*Pair.Key)});
			Ensure(*Old,TEXT("groups")).SetObjectField(Str(*M,TEXT("group")),Group);
			Ensure(*Old,TEXT("live")).SetObjectField(Pair.Key,M);
		}
		Now->SetObjectField(TEXT("effects"),Old);
		W.State = Parse(Json(*Now));
		return true;
	}
}

// A project with the shipped limits may write about three hundred rows in one commit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectLargeFormerWorld,"UnrealExtendedSQLGameplay.Effects.LargeFormerWorld",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectLargeFormerWorld::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Effects;
	static constexpr int32 Owners = 150;
	for (const bool bOpens : {true,false})
	{
		FMemoryWorld W{*this};
		if (!FormerWorld(W,Owners)) return false;
		const auto Before = Json(*W.State);
		// The project publishes its definitions before the world is opened.
		W.Send(TEXT(R"({"do":[{"do":"effect_define","effect":"spark","seconds":5,"while_active":[{"attribute":"speed","amount":3}]},{"do":"effect_use_def","use":"flash","version":1,"effects":[{"effect":"spark"}]}]})"));
		TestFalse(TEXT("Publishing converts nothing else"),Obj(*W.State,TEXT("effects"))->HasField(TEXT("layout")));
		// A question sees the world as it will be and changes nothing.
		const FString Rows = Json(*W.State);
		TestEqual(TEXT("A question before the conversion"),Int(*W.Send(TEXT(R"({"do":"effect_find","owner":"u_007"})")),TEXT("count")),int64(1));
		TestTrue(TEXT("It leaves the rows alone"),Rows.Equals(Json(*W.State),ESearchCase::CaseSensitive));
		W.Send(TEXT(R"({"do":"effect_apply","owner":"u_007","effect":"spark"})"),0,TEXT("pending_ticks"));
		int32 Pages = 0;
		for (bool bMore = true; bMore && Pages < 100; ++Pages)
		{
			const auto Then = Parse(Json(*W.State));
			const auto Reply = Try(W,bOpens ? TEXT(R"({"do":"rule_open","session":"s1","limit":32})") : TEXT(R"({"do":"effect_advance","limit":32})"),0);
			if (!TestTrue(TEXT("A page ") + Reply.Reason,Reply.bAccepted)) return false;
			bMore = Bool(*Parse(Reply.Output),TEXT("more"));
			const int32 Size = Changed(*Then,*W.State);
			if (Size > 330) AddError(FString::Printf(TEXT("Page %d changes %d rows"),Pages,Size));
			// While a world is opened the database lets nobody else in.
			if (bMore && !bOpens) W.Send(TEXT(R"({"do":"effect_apply","owner":"u_007","effect":"spark"})"),0,TEXT("pending_ticks"));
		}
		TestTrue(TEXT("Several pages"),Pages > 3 && Pages < 100);
		const auto& Effects = *Obj(*W.State,TEXT("effects"));
		TestTrue(TEXT("All of it has the present layout"),Int(Effects,TEXT("layout")) > 2 && !Effects.HasField(TEXT("convert_stage")) && Obj(Effects,TEXT("owners"))->Values.Num() == Owners && Obj(Effects,TEXT("groups"))->Values.Num() == Owners);
		bool bRepair = true;
		bRepair = Bool(*W.Send(TEXT(R"({"do":"effect_alarm","restore":true})")),TEXT("repair"));
		TestFalse(TEXT("Every index is right"),bRepair);
		// An empty policy still means one refreshing effect for each target, and nobody has lost or gained anything.
		TestEqual(TEXT("The value stays"),W.Amount(TEXT("u_149"),TEXT("speed")),11.);
		W.Send(TEXT(R"({"do":[{"do":"effect_apply","owner":"u_149","effect":"aura"},{"do":"effect_apply","owner":"u_149","effect":"spark"}]})"));
		TestEqual(TEXT("One of each"),W.Amount(TEXT("u_149"),TEXT("speed")),14.);
		TestFalse(TEXT("The test began with former rows"),Before.Contains(TEXT("\"layout\"")));
	}
	// The same in a real database whose profile keeps the shipped limit for everybody.
	static TSharedPtr<FJsonObject> Rows;
	FMemoryWorld W{*this};
	if (!FormerWorld(W,Owners)) return false;
	Rows = W.State;
	FESGContext::Register(TEXT("probe_rows"),TEXT("probe_put_rows"),[](FESGContext& C, const FJsonObject&)
	{
		for (const TCHAR* Module : {TEXT("attributes"),TEXT("effects")}) C.Root->SetObjectField(Module,Clone(*Obj(*Rows,Module)));
		return true;
	},TEXT(""));
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("probe_rows")); Rows.Reset(); };
	Tests::FSQLFixture T(*this);
	if (!T.Open() || !T.Send(TEXT("rows"),TEXT(R"({"do":"probe_put_rows"})")).bAccepted) return false;
	T.Profile.Limits.MaxCommandSteps = FESQLLimits().MaxCommandSteps;
	if (!T.Reopen()) return false;
	FESGRequest Early;
	Early.Scope = TEXT("test_world");
	Early.Issuer = TEXT("alice");
	Early.Request = TEXT("too_early");
	Early.Input = TEXT(R"({"do":"effect_apply","owner":"u_007","effect":"aura"})");
	TestEqual(TEXT("A command waits for the conversion"),T.Run(Early).Reason,FString(TEXT("alarm_first")));
	int32 Pages = 0;
	for (bool bMore = true; bMore && Pages < 100; ++Pages)
	{
		const auto Reply = T.Send(*FString::Printf(TEXT("open_%d"),Pages),TEXT(R"({"do":"rule_open","session":"s1","limit":32})"));
		if (!Reply.bAccepted) return false;
		bMore = Bool(*Parse(Reply.Output),TEXT("more"));
	}
	TestTrue(TEXT("Several pages in the database"),Pages > 3 && Pages < 100);
	T.Send(TEXT("again"),TEXT(R"({"do":"effect_apply","owner":"u_007","effect":"aura"})"));
	TestEqual(TEXT("Still one of them"),Int(*Parse(T.Send(TEXT("speed"),TEXT(R"({"do":"attribute_amount","owner":"u_007","attribute":"speed"})")).Output),TEXT("amount")),int64(11));
	return true;
}

// The alarm asks for less after a page that the database has refused. A crowd that shares one moment has to follow.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectSmallPages,"UnrealExtendedSQLGameplay.Effects.SmallPagesDivideACrowd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectSmallPages::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Effects;
	TArray<int32> Counts;
	for (const int32 Limit : {32,8,1})
	{
		FMemoryWorld W{*this};
		W.Send(TEXT(R"({"do":"effect_define","effect":"blessing","seconds":5,"while_active":[{"attribute":"a","amount":1},{"attribute":"b","amount":1},{"attribute":"c","amount":1}]})"));
		for (int32 I=0; I<60; I+=20)
		{
			FString Steps;
			for (int32 J=I; J<I+20; ++J)
				Steps += FString::Printf(TEXT(R"(%s{"do":"attribute_add","owner":"%s","attributes":{"a":{"amount":1},"b":{"amount":1},"c":{"amount":1}}},{"do":"effect_apply","owner":"%s","effect":"blessing"})"),J > I ? TEXT(",") : TEXT(""),*Name(J),*Name(J));
			W.Send(TEXT(R"({"do":[)") + Steps + TEXT("]}"));
		}
		int32 Pages = 0;
		for (bool bMore = true; bMore && Pages < 100; ++Pages) bMore = Bool(*W.Send(FString::Printf(TEXT(R"({"do":"effect_advance","limit":%d})"),Limit),5000),TEXT("more"));
		Counts.Add(Pages);
		TestEqual(TEXT("Nobody keeps anything"),W.Amount(TEXT("u_059"),TEXT("c"),5000),1.);
		TestTrue(TEXT("Nobody runs"),!Obj(*W.State,TEXT("effects"))->HasField(TEXT("live")) || Obj(*Obj(*W.State,TEXT("effects")),TEXT("live"))->Values.IsEmpty());
	}
	TestTrue(FString::Printf(TEXT("Pages: %d, %d, %d"),Counts[0],Counts[1],Counts[2]),Counts[0] > 1 && Counts[1] > Counts[0] && Counts[2] > Counts[1] && Counts[2] < 100);
	return true;
}

namespace ESG::Tests::Effects
{
	/** Two worlds and one character, whose effects travel as the features declare it. */
	struct FJourney
	{
		FAutomationTestBase& Test;
		FSQLFixture Home, Abroad;
		FESGTransferPolicy Policy;
		FESGResult Luggage;
		int64 Writer[2] = {}, Checkpoint = 0;
		int32 Serial = 0;

		explicit FJourney(FAutomationTestBase& InTest) : Test(InTest), Home(InTest), Abroad(InTest)
		{
			Policy.Trust = [](const FESGTransfer&) { return true; };
			Policy.Disclose = [](const FESGTransfer&) { return true; };
			UseDeclaredTravel(Policy);
		}
		TSharedRef<FJsonObject> Do(bool bFar, int64 Now, const FString& Plan, const FString& Refusal = {})
		{
			FESGRequest R;
			R.Scope = bFar ? TEXT("harbor") : TEXT("home");
			R.Issuer = TEXT("host");
			R.Request = TEXT("step_") + LexToString(++Serial);
			R.Now = Now;
			R.Input = Plan;
			const auto Reply = (bFar ? Abroad : Home).Run(R);
			Test.TestEqual(Plan.Left(160),Reply.Reason,Refusal);
			return Parse(Reply.Output);
		}
		bool Go(EESGTransferStage Stage, int64 Now)
		{
			const bool bFar = Stage == EESGTransferStage::Admit || Stage == EESGTransferStage::Export, bPacks = Stage == EESGTransferStage::Depart || Stage == EESGTransferStage::Export;
			if (bPacks) ++Checkpoint;
			FESGTransfer T;
			T.Player = T.Character = TEXT("ada");
			T.Origin = TEXT("home");
			T.Destination = TEXT("harbor");
			T.TransferId = TEXT("trip_1");
			T.Catalog = TEXT("catalog_1");
			T.Request = TEXT("trip_") + LexToString(++Serial);
			T.Stage = Stage;
			T.Checkpoint = T.ProfileRevision = Checkpoint;
			T.Now = Now;
			T.Writer = Stage == EESGTransferStage::Depart || Stage == EESGTransferStage::Admit ? 0 : Writer[bFar];
			if (!bPacks) T.Payload = Str(*Parse(Luggage.Output),TEXT("payload"));
			auto Reply = MakeShared<FESGResult>();
			auto& World = bFar ? Abroad : Home;
			SubmitTransfer(World.Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
			World.Drain();
			if (!Test.TestTrue(FString::Printf(TEXT("Stage %d "),int32(Stage)) + Reply->Reason + Reply->Where,Reply->bAccepted)) return false;
			if (bPacks) Luggage = *Reply;
			if (Stage == EESGTransferStage::Depart || Stage == EESGTransferStage::Admit) Writer[bFar] = Int(*Parse(Reply->Output),TEXT("writer"));
			return true;
		}
		int64 Left(bool bFar, int64 Now, const TCHAR* Effect) { return Int(*Do(bFar,Now,FString::Printf(TEXT(R"({"do":"effect_left","owner":"ada","effect":"%s"})"),Effect)),TEXT("remaining"),-1); }
		int64 Speed(bool bFar, int64 Now) { return Int(*Do(bFar,Now,TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"speed"})")),TEXT("amount"),-1); }
	};
}

// A game may make the body of a visitor after the arrival, or never, and the body at home after the return.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectJourneyWithoutBody,"UnrealExtendedSQLGameplay.Effects.JourneyWithoutBodySQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectJourneyWithoutBody::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Effects;
	using EStage = EESGTransferStage;
	const TCHAR* Shared = TEXT(R"({"do":[{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":7}}},
		{"do":"effect_define","effect":"blessing","seconds":100,"travels":true,"while_active":[{"attribute":"speed","amount":5}]},
		{"do":"effect_define","effect":"bond","seconds":100,"travels":true,"while_active":[{"attribute":"speed","amount":{"attribute":"power","of":"origin","when":"always"}}]},
		{"do":"effect_define","effect":"burn","seconds":100,"period":10,"travels":true,"on_tick":[{"attribute":"hp","amount":-1}]},
		{"do":"effect_define","effect":"mark","seconds":100,"travels":true,"labels":["marked"]}]})");
	const TCHAR* Body = TEXT(R"({"do":"attribute_add","owner":"ada","attributes":{"speed":{"amount":10},"hp":{"kind":"pool","amount":50}}})");
	for (int32 Case=0; Case<3; ++Case)
	{
		// 0: the body is there before the arrival. 1: it comes afterwards. 2: never.
		FJourney J(*this);
		if (!J.Home.Open() || !J.Abroad.Open()) return false;
		J.Do(false,0,Shared);
		J.Do(false,0,Body);
		// Bob at home has another life than the one who is called like him abroad.
		J.Do(true,1000000,TEXT(R"({"do":"attribute_add","owner":"somebody","attributes":{"power":{"amount":1}}})"));
		J.Do(true,1000000,Shared);
		J.Do(false,0,TEXT(R"({"do":[{"do":"effect_apply","owner":"ada","effect":"blessing"},{"do":"effect_apply","owner":"ada","effect":"bond","origin":"bob"},{"do":"effect_apply","owner":"ada","effect":"burn"},
			{"do":"effect_apply","owner":"ada","effect":"mark"},{"do":"effect_use","owner":"ada","use":"dash","cooldown_ms":90000}]})"));
		TestEqual(TEXT("Everything works at home"),J.Speed(false,0),int64(22));
		if (!J.Go(EStage::Depart,5000)) return false;
		TestEqual(TEXT("Nothing stays"),Int(*J.Do(false,5000,TEXT(R"({"do":"effect_find","owner":"ada"})")),TEXT("count")),int64(0));
		// Meanwhile the world at home goes on without her.
		J.Do(false,60000,TEXT(R"({"do":"effect_advance"})"));
		if (Case == 0) J.Do(true,1000000,Body);
		if (!J.Go(EStage::Admit,1000000)) return false;
		if (Case == 1)
		{
			// The beat at 1005000 finds nobody.
			J.Do(true,1010000,TEXT(R"({"do":"effect_advance"})"));
			J.Do(true,1010000,Body);
		}
		J.Do(true,1020000,TEXT(R"({"do":"effect_advance"})"));
		if (Case < 2)
		{
			TestEqual(TEXT("The blessing works, and nobody who is only called like Bob gives anything"),J.Speed(true,1020000),int64(15));
			TestEqual(TEXT("Its time goes on"),J.Left(true,1020000,TEXT("blessing")),int64(75000));
			TestEqual(TEXT("The bond waits for Bob"),J.Left(true,1020000,TEXT("bond")),int64(75000));
			TestEqual(TEXT("Beats that found nobody are over"),Int(*J.Do(true,1020000,TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"hp"})")),TEXT("amount")),int64(Case ? 49 : 48));
			TestEqual(TEXT("The dash rests"),Str(*J.Do(true,1020000,TEXT(R"({"do":"effect_ready","owner":"ada","use":"dash"})")),TEXT("status")),FString(TEXT("resting")));
		}
		else TestEqual(TEXT("Somebody without a body still has a label"),Bool(*J.Do(true,1020000,TEXT(R"({"do":"effect_labels","owner":"ada","label":"marked"})")),TEXT("present")),true);
		if (!J.Go(EStage::Export,1020000)) return false;
		if (Case) J.Do(false,60000,TEXT(R"({"do":"effect_retire","owner":"ada","generation":2})"));
		if (!J.Go(EStage::Return,60000)) return false;
		if (Case)
		{
			TestEqual(TEXT("Home without a body"),Int(*J.Do(false,60000,TEXT(R"({"do":"effect_find","owner":"ada"})")),TEXT("count")),int64(1));
			J.Do(false,65000,Body);
		}
		J.Do(false,65000,TEXT(R"({"do":"effect_advance"})"));
		TestEqual(TEXT("At home the bond knows Bob again"),J.Speed(false,65000),int64(22));
		for (const TCHAR* Effect : {TEXT("blessing"),TEXT("bond"),TEXT("burn"),TEXT("mark")}) TestEqual(FString(Effect) + TEXT(" has lost its time away and nothing else"),J.Left(false,65000,Effect),int64(70000));
		TestEqual(TEXT("The dash has rested on"),Int(*J.Do(false,65000,TEXT(R"({"do":"effect_ready","owner":"ada","use":"dash"})")),TEXT("remaining")),int64(60000));
		J.Do(false,70000,TEXT(R"({"do":"effect_advance"})"));
		TestEqual(TEXT("The burn keeps its rhythm"),Int(*J.Do(false,70000,TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"hp"})")),TEXT("amount")),int64(49));
		if (HasAnyErrors()) return false;
	}
	return true;
}

// What a player may not know is no part of the list of what runs either.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectHiddenActions,"UnrealExtendedSQLGameplay.Effects.HiddenActionsStayHidden",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectHiddenActions::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Effects;
	FMemoryWorld W{*this};
	W.Send(TEXT(R"({"do":[{"do":"attribute_add","owner":"ada","attributes":{"hp":{"kind":"pool","amount":10}}},{"do":"attribute_add","owner":"wolf","attributes":{"hp":{"kind":"pool","amount":10}}},
		{"do":"effect_define","effect":"doom","seconds":60,"seen_by":"server"},{"do":"effect_define","effect":"mark","seconds":60},{"do":"effect_define","effect":"itch","seconds":60,"seen_by":"owner"},
		{"do":"effect_use_def","use":"secret_ritual","version":1,"seen_by":"server","effects":[{"effect":"mark"},{"effect":"doom","owner":"wolf"}]},
		{"do":"effect_use_def","use":"curse","version":1,"effects":[{"effect":"doom","owner":"wolf"}]},{"do":"effect_use_def","use":"tickle","version":1,"effects":[{"effect":"itch","owner":"wolf"}]},
		{"do":"effect_use_def","use":"hunt","version":1,"cancellable":true,"effects":[{"effect":"mark","owner":"wolf"}]}]})"));
	for (const TCHAR* Use : {TEXT("secret_ritual"),TEXT("curse"),TEXT("tickle"),TEXT("hunt")}) W.Send(FString::Printf(TEXT(R"({"do":"effect_use","owner":"ada","use":"%s","version":1,"generation":1})"),Use));
	FESGRequest R;
	R.Scope = TEXT("memory");
	R.Issuer = TEXT("ada");
	R.Request = TEXT("look");
	R.bPreview = true;
	R.Input = TEXT(R"({"do":"effect_actions"})");
	R.Resolve = [](const FJsonObject&, const FJsonObject&) { return TSharedPtr<FJsonObject>(Parse(TEXT(R"({"do":"effect_actions"})"))); };
	const auto Seen = Parse(Evaluate(R,*Parse(R.Input),W.State).Output);
	const auto* Running = Obj(*Seen,TEXT("running"));
	if (!TestTrue(TEXT("An answer"),Running != nullptr)) return false;
	TestEqual(TEXT("One action that she may know of"),Running->Values.Num(),1);
	TestTrue(TEXT("It is the hunt"),Obj(*Running,TEXT("4")) && Str(*Obj(*Running,TEXT("4")),TEXT("use")) == TEXT("hunt") && Bool(*Obj(*Running,TEXT("4")),TEXT("cancellable")));
	const FString Text = Json(*Seen);
	TestFalse(TEXT("No hidden name"),Text.Contains(TEXT("ritual")) || Text.Contains(TEXT("doom")));
	return true;
}

// A trial shows what can happen and never what will. Only a seed of the host is known beforehand.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectTrialLuck,"UnrealExtendedSQLGameplay.Effects.TrialForetellsNothing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectTrialLuck::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Effects;
	for (const bool bSeed : {false,true})
	{
		FMemoryWorld W{*this};
		W.Send(TEXT(R"({"do":[{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","amount":100000}}},{"do":"effect_define","effect":"nop","seconds":1},
			{"do":"effect_define","effect":"burn","seconds":60,"period":1,"on_tick":[{"attribute":"hp","amount":{"random":[-1000,-1],"whole":true}}]}]})"));
		W.Send(FString::Printf(TEXT(R"({"do":"effect_apply","owner":"a","effect":"burn"%s})"),bSeed ? TEXT(R"(,"seed":11)") : TEXT("")));
		const FString Rows = Json(*W.State);
		const auto Seen = W.Send(TEXT(R"({"do":"effect_try","plan":{"do":"effect_apply","owner":"a","effect":"nop"},"attributes":["hp"],"horizon_ms":8000})"));
		TestTrue(TEXT("A trial changes nothing"),Rows.Equals(Json(*W.State),ESearchCase::CaseSensitive));
		const double Forecast = Num(*Obj(*Seen,TEXT("values")),TEXT("hp"));
		TestTrue(TEXT("It rolls"),Forecast < 99993 && Forecast >= 92000);
		W.Send(TEXT(R"({"do":"effect_advance"})"),8000);
		TestEqual(TEXT("The same as in the trial"),W.Amount(TEXT("a"),TEXT("hp"),8000) == Forecast,bSeed);
	}
	return true;
}
#endif
