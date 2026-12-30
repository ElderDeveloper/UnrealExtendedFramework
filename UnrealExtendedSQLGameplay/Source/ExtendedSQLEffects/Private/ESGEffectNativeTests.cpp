// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectFunctions.h"
#include "ESGEffectState.h"
#include "ESGEffectTestTools.h"
#include "ESGTransfer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"

namespace ESG::Tests::Effects
{
	static bool Twice(const FJsonObject& With, const FJsonObject& Settings, FJsonObject& Out)
	{
		if (Num(With,TEXT("x")) < 0) return false;
		Out.SetNumberField(TEXT("value"),Num(With,TEXT("x")) * 2 + Num(Settings,TEXT("plus")));
		Out.SetNumberField(TEXT("steps"),FMath::FloorToDouble(Num(With,TEXT("x"))));
		return true;
	}
	static bool Liar(const FJsonObject&, const FJsonObject&, FJsonObject& Out)
	{
		Out.SetNumberField(TEXT("steps"),.5);
		return true;
	}
	static void Combo(const FJsonObject& Settings, const FJsonObject& Occasion, FJsonObject& State)
	{
		if (!State.HasField(TEXT("hits"))) State.SetNumberField(TEXT("hits"),0);
		if (Str(Occasion,TEXT("moment")) != TEXT("altered")) return;
		const int64 Most = Int(Settings,TEXT("most"),100);
		State.SetNumberField(TEXT("hits"),FMath::Min(Most,Int(State,TEXT("hits")) + 1));
	}
	static bool GrowUp(int32 From, FJsonObject& State)
	{
		if (From != 1) return false;
		State.SetNumberField(TEXT("hits"),Int(State,TEXT("count")));
		State.RemoveField(TEXT("count"));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectNativeFunctions,"UnrealExtendedSQLGameplay.Effects.NativeFunctions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectNativeFunctions::RunTest(const FString&)
{
	using namespace ESG;
	Tests::Effects::FMemoryWorld W{*this};
	TestFalse(TEXT("A type is needed"),Effects::RegisterFunction(TEXT("probe_twice"),1,&Tests::Effects::Twice,TEXT("value")));
	if (!TestTrue(TEXT("Register"),Effects::RegisterFunction(TEXT("probe_twice"),1,&Tests::Effects::Twice,TEXT("value:number steps:whole")) &&
		Effects::RegisterFunction(TEXT("probe_liar"),1,&Tests::Effects::Liar,TEXT("steps:whole")))) return false;
	ON_SCOPE_EXIT
	{
		Effects::UnregisterFunction(TEXT("probe_twice"),1,&Tests::Effects::Twice);
		Effects::UnregisterFunction(TEXT("probe_liar"),1,&Tests::Effects::Liar);
	};
	TestFalse(TEXT("One owner for each version"),Effects::RegisterFunction(TEXT("probe_twice"),1,&Tests::Effects::Liar,TEXT("steps:whole")));
	W.Send(TEXT(R"({"do":[{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","amount":100},"wit":{"amount":3},"speed":{"amount":0}}},
		{"do":"effect_define","effect":"zap","on_tick":[{"attribute":"hp","amount":{"call":"probe_twice","version":1,"out":"value","with":{"x":{"attribute":"wit"}},"settings":{"plus":1},"times":-1}}]},
		{"do":"effect_define","effect":"live","lifetime":"endless","while_active":[{"attribute":"speed","amount":{"call":"probe_twice","version":1,"out":"steps","with":{"x":{"attribute":"wit"}}}}]},
		{"do":"effect_define","effect":"wrong","on_tick":[{"attribute":"hp","amount":{"call":"probe_liar","version":1,"out":"steps"}}]}]})"));
	W.Send(TEXT(R"({"do":"effect_apply","owner":"a","effect":"zap"})"));
	TestEqual(TEXT("Twice three and one"),W.Amount(TEXT("a"),TEXT("hp")),93.);
	W.Send(TEXT(R"({"do":"effect_apply","owner":"a","effect":"live"})"));
	W.Send(TEXT(R"({"do":"attribute_change","owner":"a","attribute":"wit","amount":2})"));
	TestEqual(TEXT("A living amount follows"),W.Amount(TEXT("a"),TEXT("speed")),5.);
	W.Send(TEXT(R"({"do":"effect_apply","owner":"a","effect":"wrong"})"),0,TEXT("missing_number"));
	W.Send(TEXT(R"({"do":"effect_define","effect":"old","on_tick":[{"attribute":"hp","amount":{"call":"probe_twice","version":2,"out":"value"}}]})"),0,TEXT("unknown_calculation"));
	W.Send(TEXT(R"({"do":"effect_define","effect":"old","on_tick":[{"attribute":"hp","amount":{"call":"probe_twice","version":1,"out":"nothing"}}]})"),0,TEXT("invalid_entry"));
	TestEqual(TEXT("The refusal names the place"),W.Last.Where,FString(TEXT("on_tick/0/amount/out")));
	W.Send(TEXT(R"({"do":"effect_compile","effects":[{"effect":"fine"},{"effect":"typo","seconds":1,"needs":{"to_work":{"lable":"x"}}}]})"),0,TEXT("invalid_catalog"));
	TestEqual(TEXT("Also in a list"),W.Last.Where,FString(TEXT("effects/1/needs/to_work/lable")));
	// Conditions can ask a function as well.
	W.Send(TEXT(R"({"do":"effect_apply","owner":"a","effect":"keen","lifetime":"endless","labels":["keen"],"needs":{"to_work":{"call":"probe_twice","version":1,"with":{"x":{"attribute":"wit"}},"out":"value","at_least":11}}})"));
	TestFalse(TEXT("Twice five is less than eleven"),Bool(*W.Send(TEXT(R"({"do":"effect_labels","owner":"a","label":"keen"})")),TEXT("present")));
	// The project was started without this function. What reads it rests and nothing else is refused.
	Effects::UnregisterFunction(TEXT("probe_twice"),1,&Tests::Effects::Twice);
	W.Send(TEXT(R"({"do":"attribute_change","owner":"a","attribute":"wit","amount":2})"));
	TestEqual(TEXT("An unknown amount is no amount"),W.Amount(TEXT("a"),TEXT("speed")),0.);
	Effects::RegisterFunction(TEXT("probe_twice"),1,&Tests::Effects::Twice,TEXT("value:number steps:whole"));
	W.Send(TEXT(R"({"do":"attribute_change","owner":"a","attribute":"wit","amount":1})"));
	TestEqual(TEXT("And comes back"),W.Amount(TEXT("a"),TEXT("speed")),8.);
	TestTrue(TEXT("Twice eight is enough"),Bool(*W.Send(TEXT(R"({"do":"effect_labels","owner":"a","label":"keen"})")),TEXT("present")));
	// Guards, reactions and shows can ask it too.
	W.Send(TEXT(R"({"do":[{"do":"effect_define","effect":"echo","lifetime":"endless","while_active":[{"attribute":"speed","amount":{"level":1}}]},
		{"do":"effect_apply","owner":"a","effect":"ward","lifetime":"endless",
			"alters":[{"attribute":"hp","plus":{"call":"probe_twice","version":1,"with":{"x":{"attribute":"wit"}},"out":"value","times":-1}}],
			"starts":[{"on":"applied","effect":"echo","required":true,"level":{"call":"probe_twice","version":1,"with":{"x":{"attribute":"wit"}},"out":"value"}}],
			"shows":[{"on":"applied","cue":"spark","amount":{"call":"probe_twice","version":1,"with":{"x":{"attribute":"wit"}},"out":"value"}}]}]})"));
	double Shown = 0;
	for (const auto& Event : W.Last.Events) if (Str(*Event->AsObject(),TEXT("event")) == TEXT("effect_cue")) Shown = Num(*Event->AsObject(),TEXT("strength"));
	TestEqual(TEXT("A show"),Shown,16.);
	TestEqual(TEXT("The level of a child"),W.Amount(TEXT("a"),TEXT("speed")),24.);
	W.Send(TEXT(R"({"do":"effect_hit","owner":"a","attribute":"hp","amount":-20})"));
	TestEqual(TEXT("A guard"),W.Amount(TEXT("a"),TEXT("hp")),89.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectRestless,"UnrealExtendedSQLGameplay.Effects.RestlessEffectWaits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectRestless::RunTest(const FString&)
{
	using namespace ESG;
	Tests::Effects::FMemoryWorld W{*this};
	W.Send(TEXT(R"({"do":[{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","amount":100,"maximum":100},"speed":{"amount":10}}},
		{"do":"effect_apply","owner":"a","effect":"flutter","lifetime":"endless","period":1,"on_tick":[{"attribute":"hp","amount":-1}],
			"needs":{"to_work":{"attribute":"hp","at_least":1}},"while_active":[{"attribute":"speed","amount":5}]},
		{"do":"effect_apply","owner":"a","effect":"calm","lifetime":"endless","while_active":[{"attribute":"speed","amount":1}]}]})"));
	// Something outside of this module, such as a provider that answers differently each time, turned it back and forth.
	auto Turn = [&](int64 At)
	{
		auto& M = Ensure(Ensure(Ensure(*W.State,TEXT("effects")),TEXT("live")),TEXT("effect_1"));
		M.SetNumberField(TEXT("turns"),101);
		M.SetNumberField(TEXT("turn_at"),At);
	};
	int64 Now = 1000;
	for (int32 Round=1; Round<=4; ++Round)
	{
		Turn(Now);
		W.Send(TEXT(R"({"do":"effect_advance"})"),Now);
		const FJsonObject* Told = nullptr;
		for (const auto& Event : W.Last.Events)
			if (Str(*Event->AsObject(),TEXT("event")) == TEXT("effect_unstable")) Told = Event->AsObject().Get();
		if (!TestNotNull(TEXT("The host learns of it"),Told)) return false;
		TestEqual(TEXT("With the reason"),Str(*Told,TEXT("reason")),FString(TEXT("oscillation")));
		TestTrue(TEXT("And what it reads"),Arr(*Told,TEXT("path")).Num() == 1 && Arr(*Told,TEXT("path"))[0]->AsString() == TEXT("a/hp"));
		TestEqual(TEXT("Only the other one works"),W.Amount(TEXT("a"),TEXT("speed"),Now),11.);
		W.Send(TEXT(R"({"do":"effect_advance"})"),Now + 9999);
		TestEqual(TEXT("It rests for ten seconds"),W.Amount(TEXT("a"),TEXT("speed"),Now + 9999),11.);
		W.Send(TEXT(R"({"do":"effect_advance"})"),Now + 10000);
		TestEqual(TEXT("After the fourth time it waits for the host"),W.Amount(TEXT("a"),TEXT("speed"),Now + 10000),Round < 4 ? 16. : 11.);
		Now += Round < 4 ? 11000 : 60000;
	}
	W.Send(TEXT(R"({"do":"effect_advance"})"),Now);
	TestEqual(TEXT("However long that takes"),W.Amount(TEXT("a"),TEXT("speed"),Now),11.);
	const auto Shown = W.Send(TEXT(R"({"do":"effect_find","owner":"a","handle":"effect_1"})"),Now);
	W.Send(FString::Printf(TEXT(R"({"do":"effect_keep","owner":"a","handle":"effect_1","revision":%lld,"reason":"@unstable"})"),Int(*Shown,TEXT("revision"))),Now);
	TestEqual(TEXT("The host lets it go on"),W.Amount(TEXT("a"),TEXT("speed"),Now),16.);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectNativeComponents,"UnrealExtendedSQLGameplay.Effects.NativeComponents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectNativeComponents::RunTest(const FString&)
{
	using namespace ESG;
	Tests::Effects::FMemoryWorld W{*this};
	Effects::FComponent Combo;
	Combo.Version = 2;
	Combo.Check = [](const FJsonObject& Settings) { return Int(Settings,TEXT("most"),1) > 0; };
	Combo.Step = &Tests::Effects::Combo;
	Combo.Migrate = &Tests::Effects::GrowUp;
	if (!TestTrue(TEXT("Register"),Effects::RegisterComponent(TEXT("probe_combo"),Combo))) return false;
	ON_SCOPE_EXIT { Effects::UnregisterComponent(TEXT("probe_combo")); };
	W.Send(TEXT(R"({"do":[{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","amount":100},"rage":{"amount":0}}},
		{"do":"effect_define","effect":"point","on_tick":[{"attribute":"rage","amount":{"given":"hits"}}]},
		{"do":"effect_define","effect":"fury","lifetime":"endless","components":[{"component":"probe_combo","settings":{"most":3}}],
		 "alters":[{"attribute":"hp","times":{"component":"probe_combo","out":"hits","times":-0.25,"plus":1}}],
		 "starts":[{"on":"altered","effect":"point","inputs":{"hits":{"component":"probe_combo","out":"hits"}}}]}]})"));
	W.Send(TEXT(R"({"do":"effect_define","effect":"bad","lifetime":"endless","components":[{"component":"probe_combo","settings":{"most":0}}]})"),0,TEXT("invalid_component"));
	W.Send(TEXT(R"({"do":"effect_define","effect":"bad","lifetime":"endless","components":[{"component":"probe_nothing"}]})"),0,TEXT("invalid_component"));
	W.Send(TEXT(R"({"do":"effect_apply","owner":"a","effect":"fury"})"));
	auto Hit = [&](int64 Now) { return Num(*W.Send(TEXT(R"({"do":"effect_hit","owner":"a","attribute":"hp","amount":-8})"),Now),TEXT("guarded")); };
	// A guard reads what was before the blow, its reaction what is after it.
	TestEqual(TEXT("First blow"),Hit(1),-8.);
	TestEqual(TEXT("Second blow"),Hit(1),-6.);
	TestEqual(TEXT("Third blow"),Hit(2),-4.);
	TestEqual(TEXT("Fourth blow, the counter stops at three"),Hit(2),-2.);
	W.Send(TEXT(R"({"do":"effect_advance"})"),2);
	TestEqual(TEXT("One, two, three and three points"),W.Amount(TEXT("a"),TEXT("rage"),2),9.);
	// A save of an earlier build. Its state is brought up to date when the world opens.
	auto Old = Clone(*W.State);
	auto& Part = Ensure(Ensure(Ensure(Ensure(Ensure(*Old,TEXT("effects")),TEXT("live")),TEXT("effect_1")),TEXT("components")),TEXT("probe_combo"));
	Part.SetNumberField(TEXT("version"),1);
	Ensure(Part,TEXT("state")).RemoveField(TEXT("hits"));
	Ensure(Part,TEXT("state")).SetNumberField(TEXT("count"),1);
	W.State = Old;
	W.Send(TEXT(R"({"do":"rule_open","session":"next"})"),3);
	TestEqual(TEXT("The counter goes on"),Hit(4),-6.);
	// A version that nobody can read stays, is reported and leaves the blow alone.
	auto Strange = Clone(*W.State);
	Ensure(Ensure(Ensure(Ensure(Ensure(*Strange,TEXT("effects")),TEXT("live")),TEXT("effect_1")),TEXT("components")),TEXT("probe_combo")).SetNumberField(TEXT("version"),7);
	W.State = Strange;
	const auto Opened = W.Send(TEXT(R"({"do":"rule_open","session":"third"})"),5);
	TestEqual(TEXT("Named in the report"),Arr(*Opened,TEXT("problems")).Num(),1);
	return true;
}

/** Outcomes and answers of saved steps, each a part of the present answer. */
static bool SameAnswer(FAutomationTestBase& Test, const FJsonObject& Step, const FESGResult& Result)
{
	using namespace ESG;
	const FString Plan = Json(*Obj(Step,TEXT("plan"))).Left(120), Expected = Str(Step,TEXT("expect"));
	bool bSame = Test.TestEqual(Plan + TEXT(" at ") + LexToString(Int(Step,TEXT("at"))),Result.Reason,Expected == TEXT("ok") ? FString() : Expected);
	if (const auto* Wanted = Obj(Step,TEXT("out")))
	{
		const auto Out = Parse(Result.Output);
		for (const auto& Pair : Wanted->Values)
		{
			const auto Value = Out->TryGetField(Pair.Key);
			bSame &= Test.TestTrue(FString::Printf(TEXT("%s at %lld: %s in %s"),*Plan,Int(Step,TEXT("at")),*Pair.Key,*Result.Output.Left(300)),Value && Same(*Value,*Pair.Value));
		}
	}
	return bSame;
}

/** Rows that release 0.5 wrote, and what it answered afterwards. The present code has to go on from there. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectFormerRows,"UnrealExtendedSQLGameplay.Effects.FormerRowsSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectFormerRows::RunTest(const FString&)
{
	using namespace ESG;
	FString Text;
	TSharedPtr<FJsonObject> Saved;
	const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQLGameplay"));
	if (!TestTrue(TEXT("Read the saved rows"),Plugin && FFileHelper::LoadFileToString(Text,*(Plugin->GetBaseDir() / TEXT("Tests/Records/effects_0_5.json"))) && Decode(Text,Saved))) return false;
	auto State = Clone(*Obj(*Saved,TEXT("state")));
	int32 Count = 0;
	for (const auto& V : Arr(*Saved,TEXT("steps")))
	{
		const auto& Step = *V->AsObject();
		FESGRequest R;
		R.Scope = TEXT("memory");
		R.Issuer = TEXT("alice");
		R.Request = TEXT("r") + LexToString(++Count);
		R.Now = Int(Step,TEXT("at"));
		R.Input = Json(*Obj(Step,TEXT("plan")));
		SameAnswer(*this,Step,Evaluate(R,*Obj(Step,TEXT("plan")),State));
	}
	// The same rows in a real database, closed and opened after every step. The writer of the core stores them as the
	// former release did.
	static TSharedPtr<FJsonObject> Rows;
	Rows = Saved;
	FESGContext::Register(TEXT("probe_rows"),TEXT("probe_put_rows"),[](FESGContext& C, const FJsonObject&)
	{
		for (const TCHAR* Module : {TEXT("attributes"),TEXT("effects")}) C.Root->SetObjectField(Module,Clone(*Obj(*Obj(*Rows,TEXT("state")),Module)));
		return true;
	},TEXT(""));
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("probe_rows")); Rows.Reset(); };
	Tests::FSQLFixture T(*this);
	if (!T.Open() || !T.Send(TEXT("rows"),TEXT(R"({"do":"probe_put_rows"})"),3700).bAccepted || !T.Reopen()) return false;
	for (int32 Page=0; Page<20; ++Page)
	{
		const auto Opened = T.Send(*FString::Printf(TEXT("open_%d"),Page),TEXT(R"({"do":"rule_open","session":"first"})"),3700);
		if (!Opened.bAccepted) return false;
		if (!Bool(*Parse(Opened.Output),TEXT("more"))) break;
	}
	Count = 0;
	for (const auto& V : Arr(*Saved,TEXT("steps")))
	{
		const auto& Step = *V->AsObject();
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = TEXT("later_") + LexToString(++Count);
		R.Now = Int(Step,TEXT("at"));
		R.Input = Json(*Obj(Step,TEXT("plan")));
		if (!SameAnswer(*this,Step,T.Run(R)) || !T.Reopen()) return false;
	}
	return true;
}

/** A blessing goes on in the visited world and at home again. Its time runs where the character is. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectTravellingCharacter,"UnrealExtendedSQLGameplay.Effects.TravellingCharacterSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectTravellingCharacter::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	Tests::FSQLFixture Home(*this), Host(*this);
	if (!Home.Open() || !Host.Open()) return false;
	int32 Serial = 0;
	auto Send = [&](Tests::FSQLFixture& Sql, const TCHAR* Plan, int64 Now)
	{
		FESGRequest R;
		R.Scope = &Sql == &Home ? TEXT("home") : TEXT("harbor");
		R.Issuer = TEXT("host");
		R.Request = TEXT("r") + LexToString(++Serial);
		R.Now = Now;
		R.Input = Plan;
		const auto Reply = Sql.Run(R);
		TestTrue(FString(Plan).Left(90) + TEXT(" ") + Reply.Reason,Reply.bAccepted);
		return Parse(Reply.Output);
	};
	const TCHAR* World = TEXT(R"({"do":[{"do":"attribute_add","owner":"%s","attributes":{"speed":{"amount":10},"score":{"amount":0}}},
		{"do":"effect_define","effect":"tired","on_tick":[{"attribute":"score","amount":1}]},
		{"do":"effect_define","effect":"blessing","seconds":10,"travels":true,"while_active":[{"attribute":"speed","amount":5}],"starts":[{"on":"over","effect":"tired"},{"on":"removed","effect":"tired"}]},
		{"do":"effect_define","effect":"fireside","lifetime":"endless","while_active":[{"attribute":"speed","amount":1}]}]})");
	Send(Host,TEXT(R"({"do":"attribute_add","owner":"somebody","attributes":{"speed":{"amount":1}}})"),0);
	const FString Same = FString(World).Replace(TEXT("%s"),TEXT("ada"));
	Send(Home,*Same,0);
	Send(Host,*Same,50000);
	Send(Home,TEXT(R"({"do":[{"do":"effect_apply","owner":"ada","effect":"blessing"},{"do":"effect_apply","owner":"ada","effect":"fireside"},{"do":"effect_use","owner":"ada","use":"dash","cooldown_ms":9000}]})"),0);
	auto Speed = [&](Tests::FSQLFixture& Sql, int64 Now) { return Num(*Send(Sql,TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"speed"})"),Now),TEXT("amount")); };
	auto Left = [&](Tests::FSQLFixture& Sql, int64 Now) { return Int(*Send(Sql,TEXT(R"({"do":"effect_find","owner":"ada","effect":"blessing"})"),Now),TEXT("remaining"),-7); };
	FESGTransferPolicy Policy;
	Policy.Trust = [](const FESGTransfer&) { return true; };
	Policy.Disclose = [](const FESGTransfer&) { return true; };
	UseDeclaredTravel(Policy);
	auto Go = [&](Tests::FSQLFixture& Sql, EStage Stage, int64 Now, int64 Checkpoint, const FESGResult& Before, int64 Writer)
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
		T.Now = Now;
		T.Checkpoint = T.ProfileRevision = Checkpoint;
		T.Writer = Writer;
		if (Stage == EStage::Admit || Stage == EStage::Return) T.Payload = Str(*Parse(Before.Output),TEXT("payload"));
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Sql.Db.ToSharedRef(),T,Policy,[Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Sql.Drain();
		TestTrue(FString::Printf(TEXT("Stage %d %s"),int32(Stage),*Reply->Reason),Reply->bAccepted);
		return *Reply;
	};
	const auto Departed = Go(Home,EStage::Depart,2000,1,{},0);
	TestEqual(TEXT("Only what is bound to the house stays"),Speed(Home,2000),11.);
	const auto Admitted = Go(Host,EStage::Admit,60000,1,Departed,0);
	TestEqual(TEXT("Blessed abroad"),Speed(Host,60000),15.);
	TestEqual(TEXT("With the time that was left"),Left(Host,60000),int64(8000));
	const auto Rest = Send(Host,TEXT(R"({"do":"effect_ready","owner":"ada","use":"dash"})"),60000);
	TestEqual(TEXT("The rest came along"),Int(*Rest,TEXT("remaining")),int64(7000));
	const auto Exported = Go(Host,EStage::Export,63000,2,{},Int(*Parse(Admitted.Output),TEXT("writer")));
	TestEqual(TEXT("Nothing of it stays abroad"),Speed(Host,63000),10.);
	if (!Home.Reopen()) return false;
	Go(Home,EStage::Return,9000,2,Exported,Int(*Parse(Departed.Output),TEXT("writer")));
	TestEqual(TEXT("At home again"),Speed(Home,9000),16.);
	TestEqual(TEXT("Three seconds older"),Left(Home,9000),int64(5000));
	Send(Home,TEXT(R"({"do":"effect_advance"})"),14000);
	TestEqual(TEXT("It ends once"),Speed(Home,14000),11.);
	const TCHAR* Score = TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"score"})");
	TestEqual(TEXT("And tires once"),Num(*Send(Home,Score,14000),TEXT("amount")) * 10 + Num(*Send(Host,Score,63000),TEXT("amount")),10.);
	return true;
}

/** Many hits at once go past the evaluator as long as no effect reads a pool that they change. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectQuickHits,"UnrealExtendedSQLGameplay.Effects.QuickHitsSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectQuickHits::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	const TCHAR* Pools = TEXT(R"({"health":{"kind":"pool","whole":true,"amount":100,"maximum":100},"speed":{"amount":10},"wit":{"amount":2}})");
	TArray<FString> Steps;
	for (const TCHAR* Owner : {TEXT("plain"),TEXT("burning"),TEXT("clever"),TEXT("raging"),TEXT("linked"),TEXT("far")})
		Steps.Add(FString::Printf(TEXT(R"({"do":"attribute_add","owner":"%s","attributes":%s})"),Owner,Pools));
	Steps.Add(TEXT(R"({"do":"effect_apply","owner":"burning","effect":"burn","seconds":9,"period":1,"on_tick":[{"attribute":"health","amount":-1}],"while_active":[{"attribute":"speed","amount":-2}]})"));
	Steps.Add(TEXT(R"({"do":"effect_apply","owner":"clever","effect":"wits","lifetime":"endless","while_active":[{"attribute":"speed","amount":{"attribute":"wit","when":"always"}}]})"));
	Steps.Add(TEXT(R"({"do":"effect_apply","owner":"raging","effect":"rage","lifetime":"endless","needs":{"to_work":{"attribute":"health","at_most":98}},"while_active":[{"attribute":"speed","amount":5}]})"));
	Steps.Add(TEXT(R"({"do":"effect_apply","owner":"far","origin":"linked","effect":"bond","lifetime":"endless","while_active":[{"attribute":"speed","amount":{"attribute":"health","of":"origin","when":"always","times":0.1}}]})"));
	if (!T.Send(TEXT("start"),*(TEXT(R"({"do":[)") + FString::Join(Steps,TEXT(",")) + TEXT("]}"))).bAccepted) return false;
	int32 Serial = 0;
	auto Hits = [&](const TCHAR* Owner)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = TEXT("hits_") + LexToString(++Serial);
		R.bTrace = true;
		R.Input = FString::Printf(TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"%s","attribute":"health","amount":-1},{"do":"attribute_change","owner":"plain","attribute":"health","amount":-1}]})"),Owner);
		const auto Reply = T.Run(R);
		TestTrue(FString(Owner) + TEXT(" is hit ") + Reply.Reason,Reply.bAccepted);
		return Reply.Cost.bProjected;
	};
	TestTrue(TEXT("Nothing reads this pool"),Hits(TEXT("burning")));
	TestTrue(TEXT("An effect that reads another attribute does not matter"),Hits(TEXT("clever")));
	TestFalse(TEXT("And nobody has to look at it afterwards"),Bool(*Parse(T.Send(TEXT("probe"),TEXT(R"({"do":"effect_alarm","probe":true})")).Output),TEXT("more")));
	TestFalse(TEXT("A condition on the health does"),Hits(TEXT("raging")));
	TestFalse(TEXT("So does a value for somebody else"),Hits(TEXT("linked")));
	Hits(TEXT("raging"));
	auto Speed = [&](const TCHAR* Owner)
	{
		const FString Plan = FString::Printf(TEXT(R"({"do":"attribute_amount","owner":"%s","attribute":"speed"})"),Owner);
		return Num(*Parse(T.Send(*(TEXT("speed_") + LexToString(++Serial)),*Plan).Output),TEXT("amount"));
	};
	TestEqual(TEXT("Two hits woke the rage"),Speed(TEXT("raging")),15.);
	TestEqual(TEXT("One hit reached the friend"),Speed(TEXT("far")),10. + 99 * .1);
	return true;
}

/** A guard answers 2,500 blows with four children each. Nothing of it stays behind. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectManyReactions,"UnrealExtendedSQLGameplay.Effects.TenThousandReactions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectManyReactions::RunTest(const FString&)
{
	using namespace ESG;
	Tests::Effects::FMemoryWorld W{*this};
	W.Send(TEXT(R"({"do":[{"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":1000000}}},{"do":"attribute_add","owner":"hero","attributes":{"health":{"kind":"pool","amount":1000000}}},
		{"do":"effect_define","effect":"prick","on_tick":[{"attribute":"health","amount":-1}]},
		{"do":"effect_apply","owner":"wolf","effect":"thorns","lifetime":"endless","alters":[{"attribute":"health"}],
		 "starts":[{"on":"altered","effect":"prick","whom":"striker"},{"on":"altered","effect":"prick","whom":"striker"},{"on":"altered","effect":"prick","whom":"striker"},{"on":"altered","effect":"prick","whom":"striker"}]}]})"));
	auto Rows = [&]()
	{
		int32 Count = 0;
		for (const auto& Family : Obj(*W.State,TEXT("effects"))->Values) Count += Family.Value->Type == EJson::Object ? Family.Value->AsObject()->Values.Num() : 0;
		return Count;
	};
	const int32 Before = Rows();
	const auto Blow = Parse(TEXT(R"({"do":"effect_hit","owner":"wolf","striker":"hero","attribute":"health","amount":-1})"));
	FESGRequest R;
	R.Scope = TEXT("memory");
	R.Issuer = TEXT("alice");
	int32 Most = 0;
	for (int32 I=0; I<2500; ++I)
	{
		R.Request = TEXT("blow_") + LexToString(I);
		R.Now = I;
		if (!TestTrue(TEXT("Every blow is accepted"),Evaluate(R,*Blow,W.State).bAccepted)) return false;
		Most = FMath::Max(Most,Rows());
	}
	W.Send(TEXT(R"({"do":"effect_advance"})"),2500);
	TestEqual(TEXT("Every reaction arrived"),W.Amount(TEXT("hero"),TEXT("health"),2500),990000.);
	TestEqual(TEXT("No row stays"),Rows(),Before);
	TestTrue(TEXT("And there were never more than those of one blow"),Most <= Before + 5);
	return true;
}

// In the former release a captured number belonged to the text of the node that reads it. It has to be found again, also
// if the attribute has got another name in the same update.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectFormerCaptures,"UnrealExtendedSQLGameplay.Effects.FormerCaptures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectFormerCaptures::RunTest(const FString&)
{
	using namespace ESG;
	FString Text;
	TSharedPtr<FJsonObject> Saved;
	const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQLGameplay"));
	if (!TestTrue(TEXT("Read the saved rows"),Plugin && FFileHelper::LoadFileToString(Text,*(Plugin->GetBaseDir() / TEXT("Tests/Records/effects_0_5.json"))) && Decode(Text,Saved))) return false;
	for (const bool bRenamed : {false,true})
	{
		Tests::Effects::FMemoryWorld W{*this};
		W.State = Clone(*Obj(*Saved,TEXT("state")));
		auto& M = Ensure(Ensure(Ensure(*W.State,TEXT("effects")),TEXT("live")),TEXT("effect_10"));
		const auto Bonus = Parse(TEXT(R"({"attribute":"speed","amount":{"attribute":"wit","when":"start"}})"));
		Ensure(M,TEXT("program")).SetArrayField(TEXT("while_active"),{MakeShared<FJsonValueObject>(Bonus)});
		Ensure(M,TEXT("snapshots")).SetNumberField(Json(*Obj(*Bonus,TEXT("amount"))),5);
		if (bRenamed) W.Send(TEXT(R"({"do":"rule_rename","kind":"attribute","from":"wit","to":"mind"})"),3700);
		TestEqual(TEXT("Today the number is another one"),W.Amount(TEXT("ada"),bRenamed ? TEXT("mind") : TEXT("wit"),3700),3.);
		W.Send(TEXT(R"({"do":"effect_stop","owner":"ada","handle":"effect_10","revision":1})"),3700);
		TestEqual(TEXT("Nothing while it is held"),W.Amount(TEXT("ada"),TEXT("speed"),3700),10.);
		W.Send(TEXT(R"({"do":"effect_keep","owner":"ada","handle":"effect_10","revision":2})"),3700);
		TestEqual(TEXT("The captured number"),W.Amount(TEXT("ada"),TEXT("speed"),3700),15.);
	}
	return true;
}

// Worlds that the first release has saved go on: a stack of equal members takes another one, an action is defined again as
// it was, and a field that had no meaning then has none now.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectFormerWorlds,"UnrealExtendedSQLGameplay.Effects.FormerWorlds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectFormerWorlds::RunTest(const FString&)
{
	using namespace ESG;
	FString Text;
	TSharedPtr<FJsonObject> Saved;
	const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQLGameplay"));
	if (!TestTrue(TEXT("Read the saved rows"),Plugin && FFileHelper::LoadFileToString(Text,*(Plugin->GetBaseDir() / TEXT("Tests/Records/effects_0_5_worlds.json"))) && Decode(Text,Saved))) return false;
	for (const auto& Entry : Arr(*Saved,TEXT("worlds")))
	{
		const auto& Case = *Entry->AsObject();
		Tests::Effects::FMemoryWorld W{*this};
		auto Play = [&](const TCHAR* Part)
		{
			for (const auto& V : Arr(Case,Part))
			{
				const auto& Step = *V->AsObject();
				const auto Output = W.Send(Json(*Obj(Step,TEXT("plan"))),Int(Step,TEXT("at")));
				if (const auto* Wanted = Obj(Step,TEXT("out")))
					for (const auto& Pair : Wanted->Values)
					{
						const auto Value = Output->TryGetField(Pair.Key);
						if (!Value || !Same(*Value,*Pair.Value)) AddError(FString::Printf(TEXT("%s: %s answers another %s: %s"),*Str(Case,TEXT("name")),*Json(*Obj(Step,TEXT("plan"))).Left(160),*Pair.Key,*Json(*Output).Left(300)));
					}
			}
		};
		Play(TEXT("before"));
		W.State->SetObjectField(TEXT("effects"),Clone(*Obj(Case,TEXT("effects"))));
		Play(TEXT("after"));
	}
	return true;
}

// Attributes and effects get other names while effects run, wait, are planned, launched, suspended and granted. After
// that no row may mention a former name, and everything goes on.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectRenamedContent,"UnrealExtendedSQLGameplay.Effects.RenamedContent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectRenamedContent::RunTest(const FString&)
{
	using namespace ESG;
	Tests::Effects::FMemoryWorld W{*this};
	W.Send(TEXT(R"({"do":[{"do":"attribute_define","version":1,"definitions":{"olda_cap":{"minimum":1},"olda_life":{"kind":"pool","cap_id":"olda_cap"},"olda_pace":{},"olda_fuel":{"kind":"pool","maximum":100}},
			"sets":{"hero":{"amounts":{"olda_cap":100,"olda_pace":10,"olda_fuel":50}}}},
		{"do":"attribute_add","owner":"a","set":"hero"},{"do":"attribute_add","owner":"b","set":"hero"},
		{"do":"effect_define","effect":"olde_spark","seconds":2,"while_active":[{"attribute":"olda_pace","amount":{"given":"k","times":0.01}}]},
		{"do":"effect_define","effect":"olde_never","needs":{"to_start":{"attribute":"olda_life","at_least":100000}},"on_tick":[{"attribute":"olda_life","amount":-1}]},
		{"do":"effect_define","effect":"olde_rest","seconds":3},
		{"do":"effect_define","effect":"olde_embers","seconds":50,"period":1,"labels":["lit"],
			"while_active":[{"attribute":"olda_pace","amount":{"curve":[[0,1],[1,2]],"at":{"attribute":"olda_life","read":"share","of":"origin","when":"always"}},"if":{"attribute":"olda_life","at_least":1}}],
			"on_tick":[{"attribute":"olda_life","amount":{"attribute":"olda_pace","times":-0.1},"not_below":1,"if":{"attribute":"olda_fuel","at_least":0}}],
			"needs":{"to_work":{"any":[{"attribute":"olda_life","at_most":1000},{"effect":"olde_rest"}]},"to_last":{"not":{"attribute":"olda_life","at_most":0}}},
			"reacts":{"immune_to":[{"changes":["olda_fuel"]}],"removes":[{"effects":["olde_never"]}]},
			"alters":[{"attribute":"olda_life","on":"loss","plus":1,"most":{"attribute":"olda_pace"}}],
			"starts":[{"on":"ticked","effect":"olde_spark","inputs":{"k":{"attribute":"olda_pace"}},"if":{"attribute":"olda_life","at_least":1}},
				{"on":"applied","effect":"olde_never","inputs":{"k":{"attribute":"olda_pace"},"q":{"attribute":"nowhere"}}}],
			"shows":[{"cue":"pop","on":"ticked","amount":{"change":"olda_life"}},{"cue":"glow","lasts":true,"amount":{"attribute":"olda_life","read":"share","when":"always"}}]},
		{"do":"effect_define","effect":"olde_arrow","on_tick":[{"attribute":"olda_life","amount":{"attribute":"olda_pace","of":"origin","times":-1}}]},
		{"do":"effect_define","effect":"olde_mark","lifetime":"endless","while_active":[{"attribute":"olda_cap","amount":{"attribute":"olda_fuel","when":"start","times":0.1}}]},
		{"do":"effect_define","effect":"olde_aura","lifetime":"endless","while_active":[{"attribute":"olda_pace","amount":1}]},
		{"do":"effect_use_def","use":"dash","version":1,"costs":[{"attribute":"olda_fuel","amount":5}],"only_when":{"attribute":"olda_life","at_least":1},"rest_effect":"olde_rest","effects":[{"effect":"olde_spark","inputs":{"k":1}}]}]})"));
	W.Send(TEXT(R"({"do":[{"do":"effect_apply","owner":"a","origin":"b","effect":"olde_embers"},{"do":"effect_apply","owner":"b","origin":"a","effect":"olde_embers"},
		{"do":"effect_use","owner":"a","use":"dash","version":1},{"do":"effect_schedule","owner":"a","handle":"effect_1","revision":1,"action":"freeze","reason":"cold","due":9000},
		{"do":"effect_prepare","preparation":"shot","ttl":60000,"effect":"olde_arrow","owner":"b","generation":2,"source":"a","source_generation":1,"origin":"a"}]})"));
	const FString Mark = Str(*W.Send(TEXT(R"({"do":"effect_apply","owner":"b","effect":"olde_mark"})")),TEXT("handle"));
	W.Send(FString::Printf(TEXT(R"({"do":"effect_suspend","owner":"b","handle":"%s","revision":1,"recovery":"kept"})"),*Mark));
	W.Send(TEXT(R"({"do":"effect_grants","source":"banner","revision":1,"recipients":[{"owner":"a","generation":1},{"owner":"b","generation":2}],"grants":[{"effect":"olde_aura"}]})"));
	// Luggage of somebody whose body has not come yet.
	W.Send(TEXT(R"({"do":"effect_arrive","owner":"guest","packet":{"version":1,"effects":[{"was":"effect_1","effect":"olde_mark","remaining":90000,"snapshots":{},
		"program":{"effect":"olde_mark","seconds":99,"while_active":[{"attribute":"olda_pace","amount":{"attribute":"olda_fuel","times":0.1,"when":"always"}}],"starts":[{"on":"over","effect":"olde_rest"}]}}]}})"));
	// Definitions of somebody who still runs by the former revision, and a moment that is not finished yet.
	W.Send(TEXT(R"({"do":"effect_define","effect":"olde_mark","lifetime":"endless","while_active":[{"attribute":"olda_cap","amount":7}]})"));
	TestTrue(TEXT("The moment is not finished"),Bool(*W.Send(TEXT(R"({"do":"effect_advance","limit":1})"),1000),TEXT("more")));
	auto Places = [&](const TCHAR* Former)
	{
		TArray<FString> Found;
		const auto& State = *Obj(*W.State,TEXT("effects"));
		for (const FString& Family : World::SortedKeys(State))
			if (const auto* Rows = Obj(State,Family))
				for (const FString& Key : World::SortedKeys(*Rows))
				{
					const auto* Row = Obj(*Rows,Key);
					const FString Text = Key + TEXT(" ") + (Row ? Json(*Row) : FString());
					if (const int32 At = Text.Find(Former); At >= 0) Found.Add(Family + TEXT("/") + Key + TEXT(": ") + Text.Mid(FMath::Max(0,At-60),160));
				}
		return Found;
	};
	TestTrue(TEXT("Attributes are named in many places"),Places(TEXT("olda_")).Num() > 8);
	W.Send(TEXT(R"({"do":[{"do":"attribute_define","version":2,"definitions":{"cap":{"minimum":1,"was":["olda_cap"]},"life":{"kind":"pool","cap_id":"cap","was":["olda_life"]},"pace":{"was":["olda_pace"]},
			"fuel":{"kind":"pool","maximum":100,"was":["olda_fuel"]},"olda_cap":{"retired":true},"olda_life":{"retired":true},"olda_pace":{"retired":true},"olda_fuel":{"retired":true}},
			"sets":{"hero":{"amounts":{"cap":100,"pace":10,"fuel":50}}}},{"do":"rule_open","session":"next"}]})"),1000);
	for (const FString& Place : Places(TEXT("olda_"))) AddError(TEXT("The former attribute stays in ") + Place);
	TestTrue(TEXT("Effects are named in many places"),Places(TEXT("olde_")).Num() > 12);
	for (const TCHAR* Effect : {TEXT("spark"),TEXT("never"),TEXT("rest"),TEXT("embers"),TEXT("arrow"),TEXT("mark"),TEXT("aura")})
		W.Send(FString::Printf(TEXT(R"({"do":"effect_rename","effect":"olde_%s","to":"%s"})"),Effect,Effect),1000);
	for (const FString& Place : Places(TEXT("olde_"))) AddError(TEXT("The former effect stays in ") + Place);
	// The indexes are right as well, and nobody has lost anything. The host is only told of the suspended effect.
	const FString Rows = Json(*Obj(*W.State,TEXT("effects")));
	const auto Opened = W.Send(TEXT(R"({"do":"rule_open","session":"again"})"),1000);
	TestTrue(TEXT("Nothing to repair"),Arr(*Opened,TEXT("problems")).Num() == 1 && Str(*Arr(*Opened,TEXT("problems"))[0]->AsObject(),TEXT("record")) == TEXT("unresolved/kept"));
	TestEqual(TEXT("The rows stay as they are"),Json(*Obj(*W.State,TEXT("effects"))),Rows);
	W.Send(TEXT(R"({"do":"attribute_add","owner":"guest","set":"hero"})"),1000);
	TestEqual(TEXT("The luggage works under the new names"),W.Amount(TEXT("guest"),TEXT("pace"),1000),15.);
	W.Send(TEXT(R"({"do":"effect_impact","preparation":"shot"})"),1000);
	W.Send(TEXT(R"({"do":"effect_recover","owner":"b","recovery":"kept","revision":1})"),1000);
	W.Send(TEXT(R"({"do":"effect_use","owner":"a","use":"dash","version":1})"),1000,TEXT("resting"));
	W.Send(TEXT(R"({"do":"effect_advance"})"),8000);
	W.Send(TEXT(R"({"do":"effect_use","owner":"a","use":"dash","version":1})"),8000);
	TestTrue(TEXT("Embers burn on"),W.Amount(TEXT("a"),TEXT("life"),8000) < 100 && W.Amount(TEXT("b"),TEXT("life"),8000) < 100);
	W.Send(TEXT(R"({"do":[{"do":"effect_grants","source":"banner","revision":2,"revoke":true},{"do":"effect_remove","owner":"a","query":{"effects":["embers"]}},{"do":"effect_remove","owner":"b","query":{"effects":["embers","mark"]}}]})"),8000);
	W.Send(TEXT(R"({"do":"effect_advance"})"),20000);
	TestEqual(TEXT("And leave nothing behind"),W.Amount(TEXT("a"),TEXT("pace"),20000),10.);
	TestEqual(TEXT("Also not on the other one"),W.Amount(TEXT("b"),TEXT("pace"),20000),10.);
	return true;
}

// Two equal effects of one action have luck of their own, with a number of the host and without one.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectSeparateLuck,"UnrealExtendedSQLGameplay.Effects.SeparateLuck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectSeparateLuck::RunTest(const FString&)
{
	using namespace ESG;
	for (const bool bSeeded : {true,false})
	{
		Tests::Effects::FMemoryWorld W{*this};
		W.Send(TEXT(R"({"do":[{"do":"attribute_add","owner":"a","attributes":{"mana":{"kind":"pool","amount":1000}}},{"do":"effect_define","effect":"spark","seconds":0.5,"needs":{"chance":0.5}},
			{"do":"effect_use_def","use":"cast","version":1,"costs":[{"attribute":"mana","amount":1}],"effects":[{"effect":"spark"},{"effect":"spark"}]}]})"));
		int32 Hits[3] = {};
		for (int32 I=0; I<200; ++I)
		{
			W.Send(FString::Printf(TEXT(R"({"do":"effect_use","owner":"a","use":"cast","version":1%s})"),bSeeded ? *FString::Printf(TEXT(",\"seed\":%d"),I) : TEXT("")),I*1000);
			++Hits[FMath::Clamp<int64>(Int(*W.Send(TEXT(R"({"do":"effect_find","owner":"a"})"),I*1000),TEXT("count")),0,2)];
		}
		TestEqual(TEXT("Every cast is paid"),W.Amount(TEXT("a"),TEXT("mana"),200000),800.);
		TestTrue(FString::Printf(TEXT("None %d, one %d, both %d"),Hits[0],Hits[1],Hits[2]),Hits[0] > 25 && Hits[1] > 60 && Hits[2] > 25);
	}
	// The host hears of every effect that has missed, a player only of those that everybody may see.
	Tests::Effects::FMemoryWorld W{*this};
	W.Send(TEXT(R"({"do":[{"do":"attribute_add","owner":"a","attributes":{"mana":{"kind":"pool","amount":9}}},{"do":"effect_define","effect":"curse","seconds":1,"needs":{"chance":0},"seen_by":"server"},
		{"do":"effect_define","effect":"spark","seconds":1,"needs":{"chance":0}},{"do":"effect_use_def","use":"cast","version":1,"effects":[{"effect":"curse"},{"effect":"spark"}]}]})"));
	const FString Cast = TEXT(R"({"do":"effect_use","owner":"a","use":"cast","version":1,"generation":1})");
	TestEqual(TEXT("The host"),Json(*Obj(*W.Send(Cast),TEXT("refused"))),FString(TEXT(R"({"a/curse":"chance","a/spark":"chance"})")));
	FESGRequest R;
	R.Scope = TEXT("memory");
	R.Issuer = TEXT("a");
	R.Request = TEXT("guest");
	R.Input = Cast;
	R.Resolve = [](const FJsonObject& Plan, const FJsonObject&) { return Clone(Plan); };
	const auto Reply = Evaluate(R,*Parse(Cast),W.State);
	const auto Told = Parse(Reply.Output);
	if (TestTrue(TEXT("The player may cast ") + Reply.Reason,Reply.bAccepted && Obj(*Told,TEXT("refused"))))
		TestEqual(TEXT("The player"),Json(*Obj(*Told,TEXT("refused"))),FString(TEXT(R"({"a/spark":"chance"})")));
	return true;
}

// One definition with every field. Each of its values is replaced by values of other types, and each object gets a
// field that nobody knows. Only what has a meaning passes, and nothing is replaced by a default.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectWrongValues,"UnrealExtendedSQLGameplay.Effects.WrongValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectWrongValues::RunTest(const FString&)
{
	using namespace ESG;
	using FValue = TSharedPtr<FJsonValue>;
	Tests::Effects::FMemoryWorld W{*this};
	const FString Whole = TEXT(R"({"do":"effect_define","effect":"full","tags":["t"],"labels":["l"],"seconds":5,"period":1,"at_once":true,"final_tick":"tick_first","protected":false,
		"ends_on_death":true,
		"while_active":[{"attribute":"speed","op":"multiply","amount":{"curve":[[0,1],[1,2]],"shape":"linear","outside":"stay","at":{"attribute":"hp","read":"share","of":"owner","when":"always","times":1,"plus":0,"before":0,"least":0,"most":1}},"layer":0,"per_copy":true,"per_stack":true,"if":{"attribute":"hp","at_least":1}}],
		"on_tick":[{"attribute":"hp","op":"add","amount":{"given":"x"},"not_below":1,"only":"ticks","if":{"label":"l"}}],
		"stacking":{"by":"target","max":3,"numbers":"newest","time":"together","again":"extend","extend_to":9,"rhythm":"keep","full":"refresh","at_end":"all","leaves_first":"oldest","only_equal":true},
		"needs":{"to_start":{"there":"owner"},"to_work":{"not":{"label":"zz"}},"to_last":{"any":[{"attribute":"hp","at_most":9000000000}]},"chance":1,"pauses":["ticks"],"back":"keep"},
		"reacts":{"immune_to":[{"tags":{"any":["q"]}}],"removes":[{"effects":["old"],"count":1,"own":true,"whole":false,"why":"w"}],"blocks":["b"],"allows":["c"],"cancels":["d"]},
		"alters":[{"attribute":"hp","on":"loss","from":{"tags":{"none":["q"]}},"times":1,"plus":0,"least":0,"most":{"hit":1},"refuse":false,"if":{"there":"owner"}}],
		"starts":[{"on":"ended","effect":"kid","whom":"owner","from":"owner","level":{"level":1},"if":{"there":"owner"},"when":{"there":"owner"},"required":false,"retry":true,"about":"x","inputs":{"k":1},"first":true,"others":{"h":"owner"}}],
		"shows":[{"cue":"glow","lasts":true,"if":{"there":"owner"},"amount":{"level":1},"absolute":true,"range":[0,1],"outside":"stay","with":{"n":1},"first":true,"for":"owner","at":"owner","socket":"s","fallback":"skip","reliable":true},{"cue":"pop","on":"ticked","only":"changed"}]})");
	W.Send(TEXT(R"({"do":"effect_define","effect":"kid","seconds":1})"));
	W.Send(Whole);
	const auto Plan = Parse(Whole);
	TArray<FString> Passed;
	int32 Tried = 0;
	auto Ask = [&](const FString& Place)
	{
		FESGRequest R;
		R.Scope = TEXT("memory");
		R.Issuer = TEXT("alice");
		R.Request = FString::Printf(TEXT("w%d"),++Tried);
		R.Input = Json(*Plan);
		const auto Reply = Evaluate(R,*Plan,W.State);
		if (Reply.bAccepted) Passed.Add(Place);
		else if (Reply.Reason.IsEmpty()) AddError(Place + TEXT(" has no reason"));
	};
	const FValue Null = MakeShared<FJsonValueNull>(), Five = MakeShared<FJsonValueNumber>(5), One = MakeShared<FJsonValueNumber>(1), Yes = MakeShared<FJsonValueBoolean>(true),
		Text = MakeShared<FJsonValueString>(TEXT("x")), None = MakeShared<FJsonValueString>(TEXT("")), List = MakeShared<FJsonValueArray>(TArray<FValue>()), Row = MakeShared<FJsonValueObject>(MakeShared<FJsonObject>());
	const TPair<const TCHAR*,FValue> Wrong[] = {{TEXT("null"),Null},{TEXT("5"),Five},{TEXT("1"),One},{TEXT("true"),Yes},{TEXT("x"),Text},{TEXT("nothing"),None},{TEXT("[]"),List},{TEXT("{}"),Row}};
	TFunction<void(FValue&,const FString&)> Visit = [&](FValue& Slot, const FString& Place)
	{
		const FValue Right = Slot;
		for (const auto& Entry : Wrong)
		{
			// An empty text is a text, and one more number is a number.
			if (Entry.Value->Type == Right->Type && Entry.Value != None) continue;
			Slot = Entry.Value;
			Ask(Place + TEXT("=") + Entry.Key);
		}
		Slot = Right;
		if (Right->Type == EJson::Object)
		{
			auto& Fields = *Right->AsObject();
			Fields.SetField(TEXT("zzz"),One);
			Ask(Place + TEXT("+zzz"));
			Fields.RemoveField(TEXT("zzz"));
			for (const FString& Key : World::SortedKeys(Fields)) Visit(Fields.Values.FindChecked(*Key),Place + TEXT("/") + Key);
		}
		else if (Right->Type == EJson::Array)
		{
			int32 Index = 0;
			for (FValue& Entry : const_cast<TArray<FValue>&>(Right->AsArray())) Visit(Entry,Place + TEXT("/") + LexToString(Index++));
		}
	};
	for (const FString& Key : World::SortedKeys(*Plan)) if (Key != TEXT("do")) Visit(Plan->Values.FindChecked(*Key),Key);
	TestTrue(TEXT("Every place was tried"),Tried > 1000);
	// An amount may be a plain number, and a loop may say 1 for true. Inputs and extras have names of their own.
	for (const TCHAR* Place : {TEXT("while_active/0/amount=5"),TEXT("while_active/0/amount=1"),TEXT("while_active/0/amount/at=5"),TEXT("while_active/0/amount/at=1"),TEXT("on_tick/0/amount=5"),TEXT("on_tick/0/amount=1"),
		TEXT("alters/0/most=5"),TEXT("alters/0/most=1"),TEXT("starts/0/level=5"),TEXT("starts/0/level=1"),TEXT("shows/0/amount=5"),TEXT("shows/0/amount=1"),TEXT("shows/0/lasts=1"),TEXT("starts/0/inputs+zzz"),TEXT("shows/0/with+zzz")})
		TestTrue(FString(Place) + TEXT(" has a meaning"),Passed.Remove(Place) == 1);
	for (const FString& Place : Passed) AddError(Place + TEXT(" was accepted"));
	return true;
}

// What was read from a row is remembered with the row. Many worlds with the same names, refused plans and a return to
// an earlier state must not mix.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectWorldsSideBySide,"UnrealExtendedSQLGameplay.Effects.WorldsSideBySide",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectWorldsSideBySide::RunTest(const FString&)
{
	using namespace ESG;
	using FWorld_ = Tests::Effects::FMemoryWorld;
	TArray<TUniquePtr<FWorld_>> Worlds;
	for (int32 I=0; I<6; ++I)
	{
		auto& W = *Worlds.Add_GetRef(MakeUnique<FWorld_>(FWorld_{*this}));
		W.bCommits = true;
		W.Send(TEXT(R"({"do":[{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","amount":100},"speed":{"amount":0}}},{"do":"attribute_add","owner":"b","attributes":{"power":{"amount":0}}},
			{"do":"effect_apply","owner":"a","origin":"b","effect":"link","lifetime":"endless","while_active":[{"attribute":"speed","amount":{"attribute":"power","of":"origin","when":"always"}}]},
			{"do":"effect_apply","owner":"a","effect":"bleed","seconds":100,"period":1,"on_tick":[{"attribute":"hp","amount":-1}]}]})"));
	}
	double Power = 0;
	for (int32 Round=1; Round<=4; ++Round)
	{
		Power += Round;
		for (int32 I=0; I<Worlds.Num(); ++I)
		{
			auto& W = *Worlds[I];
			const int64 Now = Round * 1000 + I;
			W.Send(FString::Printf(TEXT(R"({"do":"attribute_change","owner":"b","attribute":"power","amount":%d})"),Round * (I+1)),Now);
			TestEqual(TEXT("Each world follows its own numbers"),W.Amount(TEXT("a"),TEXT("speed"),Now),Power * (I+1));
			// A plan that fails at its end has changed nothing, also not what is remembered.
			W.Send(TEXT(R"({"do":[{"do":"attribute_change","owner":"b","attribute":"power","amount":500},{"do":"effect_advance"},{"do":"effect_remove","owner":"a","handle":"effect_99","revision":1}]})"),Now,TEXT("ended"));
			TestEqual(TEXT("The refused number is gone"),W.Amount(TEXT("a"),TEXT("speed"),Now),Power * (I+1));
			// Somebody loads the state of a moment ago.
			const auto Before = W.State;
			W.Send(TEXT(R"({"do":"attribute_change","owner":"b","attribute":"power","amount":70})"),Now + 200);
			W.State = Before;
			W.Send(TEXT(R"({"do":"effect_advance"})"),Now + 300);
			TestEqual(TEXT("The earlier state has the earlier number"),W.Amount(TEXT("a"),TEXT("speed"),Now + 300),Power * (I+1));
			TestEqual(TEXT("Each beat has come once"),W.Amount(TEXT("a"),TEXT("hp"),Now + 300),100. - Round);
		}
	}
	return true;
}

// The same work in a small and in a crowded world. The times are only written to the log, because machines differ.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectCost,"UnrealExtendedSQLGameplay.Effects.CostInCrowds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectCost::RunTest(const FString&)
{
	using namespace ESG;
	for (const int32 Crowd : {10,100,400})
	{
		// The strict mode copies and compares the whole world with every plan. It only has to see that nothing differs.
		if (Crowd > 10 && Tests::IsStrict()) break;
		Tests::Effects::FMemoryWorld W{*this};
		W.bCommits = true;
		W.Send(TEXT(R"({"do":[
			{"do":"effect_define","effect":"bleed","seconds":600,"period":1,"stacking":{"max":5},"on_tick":[{"attribute":"hp","amount":-1}],"shows":[{"on":"ticked","cue":"drop"}]},
			{"do":"effect_define","effect":"ward","lifetime":"endless","alters":[{"attribute":"hp","times":0.5}]},
			{"do":"effect_define","effect":"rage","lifetime":"endless","needs":{"to_work":{"attribute":"hp","read":"share","at_most":0.5}},"while_active":[{"attribute":"power","op":"percent","amount":0.2}]},
			{"do":"effect_define","effect":"might","lifetime":"endless","while_active":[{"attribute":"power","amount":{"attribute":"level","times":2}}]},
			{"do":"effect_define","effect":"haste","seconds":5,"stacking":{"max":3,"numbers":"each"},"while_active":[{"attribute":"speed","amount":1}]}]})"));
		for (int32 First=0; First<Crowd; First+=20)
		{
			FString Steps;
			for (int32 I=First; I<FMath::Min(Crowd,First+20); ++I)
			{
				Steps += FString::Printf(TEXT(R"({"do":"attribute_add","owner":"o%d","attributes":{"hp":{"kind":"pool","amount":1000,"maximum":1000},"power":{"amount":10},"speed":{"amount":5},"level":{"amount":3}}},)"),I);
				for (const TCHAR* Effect : {TEXT("bleed"),TEXT("ward"),TEXT("rage"),TEXT("might")})
					Steps += FString::Printf(TEXT(R"({"do":"effect_apply","owner":"o%d","effect":"%s"},)"),I,Effect);
			}
			// Each group starts at a time of its own, as in a game.
			W.Send(TEXT("{\"do\":[") + Steps.LeftChop(1) + TEXT("]}"),First);
		}
		int64 Now = 1000;
		// The alarm looks for the next deadline after every commit.
		double Looks = 0;
		auto Look = [&]()
		{
			const double Start = FPlatformTime::Seconds();
			ESGEffects::NextWake(*W.State,Now);
			Looks += FPlatformTime::Seconds() - Start;
		};
		auto Measure = [&](const TCHAR* What, TFunctionRef<void()> Work)
		{
			constexpr int32 Rounds = 20;
			W.Seconds = Looks = 0;
			for (int32 I=0; I<Rounds; ++I) Work();
			AddInfo(FString::Printf(TEXT("%d owners with %d effects: %s takes %.3f ms, and the look of the alarm %.3f ms"),Crowd,Crowd*4,What,W.Seconds * 1000 / Rounds,Looks * 1000 / Rounds));
		};
		W.Send(TEXT(R"({"do":"effect_advance"})"),Now);
		for (int32 Guard=0; Guard<64 && Bool(*Parse(W.Last.Output),TEXT("more")); ++Guard) W.Send(TEXT(R"({"do":"effect_advance"})"),Now);
		Measure(TEXT("a hit"),[&] { W.Send(TEXT(R"({"do":"effect_hit","owner":"o1","attribute":"hp","amount":-2})"),Now); Look(); });
		Measure(TEXT("an application"),[&] { W.Send(TEXT(R"({"do":"effect_apply","owner":"o2","effect":"haste"})"),Now); Look(); });
		Measure(TEXT("a question"),[&] { W.Send(TEXT(R"({"do":"effect_find","owner":"o3","effect":"bleed"})"),Now); });
		Measure(TEXT("a wake with nothing to do"),[&] { W.Send(TEXT(R"({"do":"effect_advance"})"),Now); Look(); });
		Measure(TEXT("one second of ticks, a wake for every twenty owners,"),[&]
		{
			Now += 1000;
			for (int32 First=0; First<Crowd; First+=20)
			{
				W.Send(TEXT(R"({"do":"effect_advance"})"),Now + First);
				Look();
			}
		});
		TestEqual(TEXT("Everybody lost one point at each tick"),W.Amount(TEXT("o0"),TEXT("hp"),Now + Crowd),1000. - (Now/1000) * .5);
	}
	return true;
}
#endif
