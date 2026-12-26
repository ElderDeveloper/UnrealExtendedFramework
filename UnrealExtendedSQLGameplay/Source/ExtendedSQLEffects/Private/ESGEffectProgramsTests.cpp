// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectCompilerSQL, TEXT("UnrealExtendedSQLGameplay.Effects.CompilerSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectCompilerSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":50,\"absorbed_by\":\"ward\"},\"ward\":{\"kind\":\"pool\",\"amount\":6},\"speed\":{\"amount\":10},\"max_health\":{\"amount\":100}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_check\",\"effects\":[{\"effect\":\"one\",\"lifetime\":\"endless\",\"while_active\":[{\"attribute\":\"speed\",\"amount\":{\"curve\":\"unknown\",\"at\":{\"level\":1}}}]},{\"effect\":\"two\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"random\":[3,-1]}}]}]}"));
	TestTrue(TEXT("Independent diagnostics"),!Bool(*Out,TEXT("value")) && Arr(*Out,TEXT("problems")).Num()==2);
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_compile\",\"curves\":{\"boost\":[[0,1,0,0],[10,3,0,0]]},\"sets\":{\"disabled\":[\"sleep\",\"stun\"]},\"effects\":[{\"effect_id\":\"rage\",\"lifetime\":\"endless\",\"while_active\":[{\"attribute\":\"speed\",\"op\":\"multiply\",\"amount\":{\"curve\":\"boost\",\"shape\":\"smooth\",\"at\":{\"number\":5}},\"if\":{\"not\":{\"label\":\"@disabled\"}}}]},{\"effect\":\"sleep\",\"seconds\":1,\"labels\":[\"sleep\"]},{\"effect\":\"ward\",\"lifetime\":\"endless\",\"reacts\":{\"immune_to\":[{\"tags\":{\"any\":[\"@disabled\"]},\"least_level\":2}]}},{\"effect\":\"hex\",\"lifetime\":\"endless\",\"tags\":[\"stun\"]}]}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"rage\"}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 20"),Num(*Out,TEXT("amount"),-999)==20);
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"sleep\"}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 10"),Num(*Out,TEXT("amount"),-999)==10);
	if (!T.Reopen()) return false;
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_advance\"}"), 1000);
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"), 1000);
	TestTrue(TEXT("Amount 20"),Num(*Out,TEXT("amount"),-999)==20);
	Step(TEXT("step_10"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"ward\"}"), 1000);
	Step(TEXT("step_11"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"hex\",\"level\":1}"), 1000);
	Step(TEXT("step_12"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"hex\",\"level\":2}"), 1000, TEXT("immune"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"effect_find\",\"owner\":\"hero\",\"effect\":\"hex\",\"query\":{\"least_level\":2}}"), 1000);
	TestTrue(TEXT("Level filter"),Int(*Out,TEXT("count"))==0);
	Step(TEXT("step_14"), TEXT("{\"do\":\"effect_find\",\"owner\":\"hero\",\"effect\":\"hex\",\"query\":{\"tags\":{\"all\":[\"stun\"],\"none\":[\"blessed\"]}}}"), 1000);
	TestTrue(TEXT("Conjunctive tags"),Int(*Out,TEXT("count"))==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectGuardReportSQL, TEXT("UnrealExtendedSQLGameplay.Effects.GuardReportSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectGuardReportSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":50,\"absorbed_by\":\"ward\"},\"ward\":{\"kind\":\"pool\",\"amount\":6},\"speed\":{\"amount\":10},\"max_health\":{\"amount\":100}}},{\"do\":\"effect_define\",\"effect\":\"armor\",\"lifetime\":\"endless\",\"alters\":[{\"attribute\":\"health\",\"times\":0.5,\"from\":{\"tags\":{\"any\":[\"blade\"]}}}]},{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"armor\"}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_preview\",\"plan\":{\"do\":\"effect_hit\",\"owner\":\"hero\",\"attribute\":\"health\",\"op\":\"set\",\"amount\":30,\"tags\":[\"blade\"]},\"horizon_ms\":0,\"attributes\":[\"health\"]}"));
	TestTrue(TEXT("Preview with fresh armor and shields"),Num(Ensure(*Out,TEXT("values")),TEXT("health"))==46 && Num(Ensure(*Out,TEXT("result")),TEXT("absorbed"))==6);
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 50"),Num(*Out,TEXT("amount"),-999)==50);
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_hit\",\"owner\":\"hero\",\"attribute\":\"health\",\"op\":\"set\",\"amount\":30,\"tags\":[\"blade\"]}"));
	TestTrue(TEXT("Signed report"),Int(*Out,TEXT("requested"))==-20 && Int(*Out,TEXT("guarded"))==-10 && Int(*Out,TEXT("applied"))==-4 && Int(*Out,TEXT("absorbed"))==6);
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"boost\",\"lifetime\":\"endless\",\"alters\":[{\"attribute\":\"health\",\"on\":\"any\",\"times\":2,\"if\":{\"attribute\":\"health\",\"at_least\":40}}]}"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_hit\",\"owner\":\"hero\",\"attribute\":\"health\",\"op\":\"add\",\"amount\":4,\"tags\":[\"blade\"]}"));
	TestTrue(TEXT("Amount 54"),Num(*Out,TEXT("amount"),-999)==54);
	Step(TEXT("step_7"), TEXT("{\"do\":\"effect_hit\",\"owner\":\"hero\",\"attribute\":\"health\",\"op\":\"multiply\",\"amount\":0.5,\"tags\":[\"blade\"]}"));
	TestTrue(TEXT("Amount 27"),Num(*Out,TEXT("amount"),-999)==27);
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_hit\",\"owner\":\"hero\",\"attribute\":\"health\",\"op\":\"divide\",\"amount\":3,\"tags\":[\"blade\"]}"));
	TestTrue(TEXT("Amount 18"),Num(*Out,TEXT("amount"),-999)==18);
	if (!T.Reopen()) return false;
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 18"),Num(*Out,TEXT("amount"),-999)==18);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectActionSQL, TEXT("UnrealExtendedSQLGameplay.Effects.ActionSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectActionSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"magic\":{\"kind\":\"pool\",\"amount\":5,\"whole\":true}}},{\"do\":\"effect_define\",\"effect\":\"running\",\"lifetime\":\"endless\",\"labels\":[\"moving\"]},{\"do\":\"effect_define\",\"effect\":\"permit\",\"lifetime\":\"endless\",\"reacts\":{\"allows\":[\"dash\"]}},{\"do\":\"effect_define\",\"effect\":\"swamp\",\"duration_ms\":150,\"reacts\":{\"blocks\":[\"dash\"],\"cancels\":[\"dash\"]}},{\"do\":\"effect_use_def\",\"use\":\"dash\",\"version\":1,\"cooldown_ms\":100,\"must_be_given\":true,\"only_when\":{\"attribute\":\"magic\",\"at_least\":2},\"costs\":[{\"attribute\":\"magic\",\"amount\":2}],\"effects\":[{\"effect\":\"running\"}]}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_hinders\",\"owner\":\"hero\",\"use\":\"dash\",\"generation\":1,\"version\":1}"));
	TestTrue(TEXT("No permission"),Bool(*Out,TEXT("value")) && Str(*Out,TEXT("status"))==TEXT("not_given"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"permit\"}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_use\",\"owner\":\"hero\",\"use\":\"dash\",\"generation\":1,\"version\":2}"), 0, TEXT("stale_action"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_use\",\"owner\":\"hero\",\"use\":\"dash\",\"generation\":1,\"version\":1,\"costs\":[]}"), 0, TEXT("invalid_action"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_ready\",\"owner\":\"hero\",\"use\":\"dash\",\"generation\":1,\"version\":1}"));
	TestTrue(TEXT("Ready without charging"),Bool(*Out,TEXT("value")));
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"magic\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 5"),Num(*Out,TEXT("amount"),-999)==5);
	Step(TEXT("start"), TEXT("{\"do\":\"effect_use\",\"owner\":\"hero\",\"use\":\"dash\",\"generation\":1,\"version\":1}"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_use\",\"owner\":\"hero\",\"use\":\"dash\",\"generation\":1,\"version\":1}"), 0, TEXT("resting"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"effect_find\",\"owner\":\"hero\",\"effect\":\"running\"}"));
	TestTrue(TEXT("Active dash"),Int(*Out,TEXT("count"))==1);
	Step(TEXT("step_10"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"swamp\"}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"effect_find\",\"owner\":\"hero\",\"effect\":\"running\"}"));
	TestTrue(TEXT("Dash cancelled"),Int(*Out,TEXT("count"))==0);
	if (!T.Reopen()) return false;
	Step(TEXT("step_12"), TEXT("{\"do\":\"effect_use\",\"owner\":\"hero\",\"use\":\"dash\",\"generation\":1,\"version\":1}"), 100, TEXT("blocked"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"magic\",\"owner\":\"hero\"}"), 100);
	TestTrue(TEXT("Amount 3"),Num(*Out,TEXT("amount"),-999)==3);
	Step(TEXT("again"), TEXT("{\"do\":\"effect_use\",\"owner\":\"hero\",\"use\":\"dash\",\"generation\":1,\"version\":1}"), 150);
	if (!T.Reopen()) return false;
	Step(TEXT("again"), TEXT("{\"do\":\"effect_use\",\"owner\":\"hero\",\"use\":\"dash\",\"generation\":1,\"version\":1}"), 150);
	TestTrue(TEXT("No double debit"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_14"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"magic\",\"owner\":\"hero\"}"), 150);
	TestTrue(TEXT("Amount 1"),Num(*Out,TEXT("amount"),-999)==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectPreparedSQL, TEXT("UnrealExtendedSQLGameplay.Effects.PreparedSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectPreparedSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"archer\",\"attributes\":{\"power\":{\"amount\":20}}},{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":50,\"absorbed_by\":\"ward\"},\"ward\":{\"kind\":\"pool\",\"amount\":6},\"speed\":{\"amount\":10},\"max_health\":{\"amount\":100}}},{\"do\":\"effect_define\",\"effect\":\"bolt\",\"tags\":[\"blade\"],\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"attribute\":\"power\",\"of\":\"source\",\"when\":\"start\",\"times\":-1}}]},{\"do\":\"effect_define\",\"effect\":\"armor\",\"lifetime\":\"endless\",\"alters\":[{\"attribute\":\"health\",\"times\":0.5,\"from\":{\"tags\":{\"any\":[\"blade\"]}}}]},{\"do\":\"effect_prepare\",\"preparation\":\"arrow\",\"source\":\"archer\",\"source_generation\":1,\"owner\":\"hero\",\"generation\":2,\"effect\":\"bolt\",\"ttl\":2000}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"attribute_change\",\"owner\":\"archer\",\"attribute\":\"power\",\"amount\":90,\"op\":\"set\"}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_define\",\"effect\":\"bolt\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":-100}]}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"armor\"}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_impact\",\"preparation\":\"arrow\"}"), 100, TEXT("missing_preparation"), TEXT("other"));
	Step(TEXT("land"), TEXT("{\"do\":\"effect_impact\",\"preparation\":\"arrow\"}"), 100);
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"), 100);
	TestTrue(TEXT("Amount 46"),Num(*Out,TEXT("amount"),-999)==46);
	if (!T.Reopen()) return false;
	Step(TEXT("land"), TEXT("{\"do\":\"effect_impact\",\"preparation\":\"arrow\"}"), 100);
	TestTrue(TEXT("Delivery replay"),Result.bReplay);
	Step(TEXT("step_7"), TEXT("{\"do\":\"effect_impact\",\"preparation\":\"arrow\"}"), 100, TEXT("missing_preparation"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_prepare\",\"preparation\":\"expired\",\"source\":\"archer\",\"source_generation\":1,\"owner\":\"hero\",\"generation\":2,\"effect\":\"bolt\",\"ttl\":2000}"), 100);
	Step(TEXT("step_9"), TEXT("{\"do\":\"effect_impact\",\"preparation\":\"expired\"}"), 2100, TEXT("expired_preparation"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectSeededSQL, TEXT("UnrealExtendedSQLGameplay.Effects.SeededSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectSeededSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100}}},{\"do\":\"effect_define\",\"effect\":\"random_dot\",\"duration_ms\":3000,\"period_ms\":1000,\"at_once\":true,\"on_tick\":[{\"attribute\":\"health\",\"amount\":-1,\"only\":\"at_once\"},{\"attribute\":\"health\",\"amount\":{\"random\":[-5,-2],\"whole\":true},\"only\":\"ticks\"}]}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_try\",\"plan\":{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"random_dot\",\"seed\":37},\"horizon_ms\":3000,\"attributes\":[\"health\"]}"));
	TestTrue(TEXT("Timeline complete"),Bool(*Out,TEXT("value")) && Num(Ensure(*Out,TEXT("values")),TEXT("health"))<=95 && Num(Ensure(*Out,TEXT("values")),TEXT("health"))>=89);
	const double Forecast = Num(Ensure(*Out,TEXT("values")),TEXT("health"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 100"),Num(*Out,TEXT("amount"),-999)==100);
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"random_dot\",\"seed\":37}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 99"),Num(*Out,TEXT("amount"),-999)==99);
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_advance\"}"), 1000);
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"effect_advance\"}"), 3000);
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"), 3000);
	TestTrue(TEXT("Batch independent seeded history"),Num(*Out,TEXT("amount"))==Forecast);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectInhibitionSQL, TEXT("UnrealExtendedSQLGameplay.Effects.InhibitionSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectInhibitionSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":50,\"absorbed_by\":\"ward\"},\"ward\":{\"kind\":\"pool\",\"amount\":6},\"speed\":{\"amount\":10},\"max_health\":{\"amount\":100}}},{\"do\":\"attribute_add\",\"owner\":\"ally\",\"attributes\":{\"power\":{\"amount\":5}}},{\"do\":\"effect_define\",\"effect\":\"aid\",\"duration_ms\":1000,\"needs\":{\"to_work\":{\"there\":\"source\"},\"pauses\":[\"time\"]},\"while_active\":[{\"attribute\":\"speed\",\"amount\":{\"attribute\":\"power\",\"of\":\"source\",\"when\":\"always\"}}]},{\"do\":\"effect_apply\",\"owner\":\"hero\",\"effect\":\"aid\",\"source\":\"ally\"}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 15"),Num(*Out,TEXT("amount"),-999)==15);
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_presence\",\"owner\":\"ally\",\"generation\":2,\"present\":false}"), 250);
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"), 250);
	TestTrue(TEXT("Amount 10"),Num(*Out,TEXT("amount"),-999)==10);
	if (!T.Reopen()) return false;
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_find\",\"owner\":\"hero\",\"effect\":\"aid\"}"), 2000);
	TestTrue(TEXT("Time frozen"),Bool(*Out,TEXT("paused")) && Int(*Out,TEXT("remaining"))==750);
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_presence\",\"owner\":\"ally\",\"generation\":2,\"present\":true}"), 2000);
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"), 2000);
	TestTrue(TEXT("Amount 15"),Num(*Out,TEXT("amount"),-999)==15);
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_advance\"}"), 2750);
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"), 2750);
	TestTrue(TEXT("Amount 10"),Num(*Out,TEXT("amount"),-999)==10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectDynamicGrantsSQL, TEXT("UnrealExtendedSQLGameplay.Effects.DynamicGrantsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectDynamicGrantsSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":50,\"absorbed_by\":\"ward\"},\"ward\":{\"kind\":\"pool\",\"amount\":6},\"speed\":{\"amount\":10},\"max_health\":{\"amount\":100}}},{\"do\":\"effect_define\",\"effect\":\"rune_boost\",\"lifetime\":\"endless\",\"stacking\":{\"by\":\"source\"},\"while_active\":[{\"attribute\":\"speed\",\"amount\":{\"level\":1},\"per_copy\":true},{\"attribute\":\"speed\",\"amount\":{\"given\":\"bonus\"}}]},{\"do\":\"item_define\",\"item\":\"rune\",\"max_stack\":10,\"gives\":[{\"as\":\"drive\",\"in\":[\"equipment\"],\"effect\":\"rune_boost\",\"level_from\":\"quality\",\"copies_from\":\"count\",\"inputs_from\":{\"bonus\":\"bonus\"}}]},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"hero\"},{\"do\":\"item_give\",\"item\":\"rune\",\"to\":\"bag\",\"stack\":\"stone\",\"count\":2,\"quality\":3,\"state\":{\"bonus\":2}},{\"do\":\"item_pin\",\"pin\":\"weapon\",\"mode\":\"equipment\",\"stack\":\"stone\",\"owner\":\"hero\"}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 18"),Num(*Out,TEXT("amount"),-999)==18);
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_change\",\"stack\":\"stone\",\"revision\":1,\"quality\":5}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 22"),Num(*Out,TEXT("amount"),-999)==22);
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_take\",\"stack\":\"stone\",\"from\":\"bag\"}"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 17"),Num(*Out,TEXT("amount"),-999)==17);
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_reconcile_grants\"}"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_find\",\"owner\":\"hero\",\"effect\":\"rune_boost\"}"));
	TestTrue(TEXT("Preserved handle"),Int(*Out,TEXT("count"))==1 && Str(*Out,TEXT("handle"))==TEXT("effect_1"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 17"),Num(*Out,TEXT("amount"),-999)==17);
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_pin\",\"pin\":\"weapon\",\"owner\":\"hero\"}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"speed\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 10"),Num(*Out,TEXT("amount"),-999)==10);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectSharedLibrarySQL,TEXT("UnrealExtendedSQLGameplay.Effects.SharedLibrarySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectSharedLibrarySQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	const FString Check=TEXT(R"({"do":"effect_check",
		"curves":{"loop":[{"curve":"loop"},{"curve":"loop"}],"mixed":[[0,1],[1,2,3,4]],"constant":[[1,1],[1,2]],"ease":[[0,0,1,1],[1,1,1,1]]},
		"sets":{"typo":["shield","shield"]},
		"effects":[
			{"effect":"speed","lifetime":"endless","while_active":[{"attribute":"speed","amount":{"curve":"loop","at":{"number":0}}}]},
			{"effect":"hit","on_tick":[{"attribute":"hp","amount":{"curve":"ease","at":{"number":0}}}]},
			{"effect":"sick","lifetime":"endless","starts":[{"on":"applied","effect":"gone","required":true}]},
			{"effect":"cure","lifetime":"endless","starts":[{"on":"applied","effect":"sick","required":true}]},
			{"effect":"newcomer","lifetime":"endless","labels":["new"]}
		]})");
	const auto Output=Parse(T.Send(TEXT("diagnostics"),*Check).Output);
	const auto& Problems=Arr(*Output,TEXT("problems"));
	const TArray<FString> Expected={TEXT("curves/constant"),TEXT("curves/loop"),TEXT("curves/mixed"),TEXT("sets/typo"),
		TEXT("effects/0/while_active/0/amount/curve"),TEXT("effects/1/on_tick/0/amount/curve"),
		TEXT("effects/2/starts"),TEXT("effects/3/starts")};
	if (!TestEqual(TEXT("Every bad declaration and consumer"),Problems.Num(),Expected.Num())) return false;
	for (int32 I=0; I<Expected.Num(); ++I)
		TestEqual(TEXT("Path"),Str(*Problems[I]->AsObject(),TEXT("field")),Expected[I]);
	T.Send(TEXT("invalid"),*Check.Replace(TEXT("effect_check"),TEXT("effect_compile")),0,TEXT("invalid_catalog"));
	if (!T.Reopen()) return false;
	T.Send(TEXT("no_partial"),TEXT(R"({"do":"effect_apply","owner":"hero","effect":"newcomer"})"),0,TEXT("unknown_effect"));
	T.Send(TEXT("fixed"),TEXT(R"({"do":"effect_compile","curves":{"ease":[[0,0,1,1],[1,1,1,1]]},
		"effects":[{"effect":"hit","on_tick":[{"attribute":"hp","amount":{"curve":"ease","shape":"smooth","at":{"number":0.5}}}]}]})"));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectChapterSQL,TEXT("UnrealExtendedSQLGameplay.Effects.ChapterDefinitionsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectChapterSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	// The seven authored programs also exercise references resolved by the project.
	const auto* Programs=TEXT(R"({"do":"effect_compile","effects":[
		{"effect":"prick","on_tick":[{"attribute":"health","amount":{"given":"damage","times":-1}}]},
		{"effect":"exhausted","seconds":1,"labels":["tired"]},
		{"effect_id": "slow", "lifetime": "timed", "seconds": 4,
		 "while_active": [{"attribute": "speed", "op": "multiply", "amount": 0.5}]},
		{"effect_id": "bleed", "lifetime": "timed", "seconds": 6, "period": 1, "final_tick": "tick_first",
		 "on_tick": [{"attribute": "health", "amount": -2, "not_below": 1}],
		 "stacking": {"by": "source", "max": 3, "numbers": "each", "time": "each",
		              "rhythm": "own", "full": "replace"}},
		{"effect_id": "wolf_rage", "lifetime": "endless",
		 "while_active": [{"attribute": "speed", "op": "multiply",
		   "amount": {"curve": [[0, 1.5], [0.5, 1.2], [1, 1]], "at": {"attribute": "health", "read": "share", "when": "always"}}}],
		 "needs": {"to_work": {"not": {"label": "stunned"}}},
		 "reacts": {"immune_to": [{"tags": {"any": ["fear"]}}], "removes": [{"tags": {"any": ["calm"]}, "count": 1}]},
		 "starts": [{"on": "removed", "effect": "exhausted"}]},
		{"effect_id": "armor", "lifetime": "endless",
		 "alters": [{"attribute": "health", "on": "loss", "from": {"tags": {"any": ["blade"]}},
		   "times": {"curve": [[0, 1], [100, 0.4]], "at": {"attribute": "armor"}},
		   "plus": {"attribute": "pierce", "of": "striker"}, "most": {"hit": 1}}]},
		{"effect_id": "thorns", "lifetime": "timed", "seconds": 10,
		 "alters": [{"attribute": "health", "on": "loss", "from": {"not": {"effects": ["prick"]}}}],
		 "starts": [{"on": "altered", "effect": "prick", "whom": "striker", "inputs": {"damage": {"hit": 1, "times": 0.2}}}]},
		{"effect_id": "holy_water",
		 "reacts": {"removes": [{"all": [{"tags": {"any": ["curse"]}}, {"not": {"effects": ["old_curse"]}}], "stacks": 2, "why": "cleansed"}]}},
		{"effect_id": "burning", "lifetime": "timed", "seconds": 5, "period": 1,
		 "on_tick": [{"attribute": "health", "amount": {"random": [-4, -2]}}],
		 "shows": [{"cue": "fire_loop", "lasts": 1, "at": "target", "socket": "spine", "amount": {"level": 1}, "range": [0, 5]},
		           {"cue": "damage_number", "on": "ticked", "amount": {"change": "health"}, "only": "changed", "for": "source"}]}
	]})");
	auto Check=Parse(Programs);
	Check->SetStringField(TEXT("do"),TEXT("effect_check"));
	const auto Diagnostics=T.Send(TEXT("check"),*Json(*Check));
	if (!TestTrue(TEXT("Every program compiled ")+Diagnostics.Output,Bool(*Parse(Diagnostics.Output),TEXT("value")))) return false;
	T.Send(TEXT("catalog"),Programs);
	T.Send(TEXT("setup"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"hero","attributes":{"speed":{"amount":10},"stamina":{"kind":"pool","whole":true,"amount":20}}},
		{"do":"effect_define","effect":"dash_speed","duration_ms":250,"while_active":[{"attribute":"speed","op":"multiply","amount":2}]},
		{"do":"effect_define","effect":"dash_rest","duration_ms":1000,"labels":["resting"]},
		{"do":"effect_apply","owner":"hero","effect":"permission","lifetime":"endless","reacts":{"allows":["dash"]}},
		{"do": "effect_use_def", "use": "dash", "version": 1, "tags": ["move"], "must_be_given": true,
		 "costs": [{"attribute": "stamina", "amount": 12}],
		 "rest_effect": "dash_rest", "effects": [{"effect": "dash_speed"}]}
	]})"));
	const auto* Gate=TEXT(R"({"do":"rule_evaluate","when":{"ask": "effect_ready", "owner": "hero", "use": "dash", "version": 1, "field": "status", "is": "ready"}})");
	TestEqual(TEXT("Offered"),Str(*Parse(T.Send(TEXT("ready"),Gate).Output),TEXT("answer")),FString(TEXT("true")));
	const auto* Dash=TEXT(R"({"do":"effect_use","owner":"hero","use":"dash","version":1})");
	T.Send(TEXT("dash"),Dash);
	if (!T.Reopen()) return false;
	T.Send(TEXT("blocked"),Dash,0,TEXT("resting"));
	TestEqual(TEXT("Offer withdrawn"),Str(*Parse(T.Send(TEXT("after"),Gate).Output),TEXT("answer")),FString(TEXT("false")));
	const auto Stamina=T.Send(TEXT("read"),TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"stamina"})"));
	TestEqual(TEXT("Paid once"),Int(*Parse(Stamina.Output),TEXT("amount")),int64(8));
	return true;
}
#endif
