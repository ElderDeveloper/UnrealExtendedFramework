// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsDependenciesSQL, TEXT("UnrealExtendedSQLGameplay.Effects.DependenciesSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsDependenciesSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"speed\":{\"amount\":10},\"defense\":{\"amount\":5}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"lifetime\":\"endless\",\"effect\":\"rage\",\"while_active\":[{\"attribute\":\"speed\",\"op\":\"multiply\",\"amount\":{\"curve\":[[0,2],[0.5,1.5],[1,1]],\"at\":{\"attribute\":\"health\",\"read\":\"share\",\"when\":\"always\"}}}],\"needs\":{\"to_work\":{\"not\":{\"label\":\"stunned\"}}},\"reacts\":{\"immune_to\":[{\"tags\":{\"any\":[\"fear\"]}}]}}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"lifetime\":\"endless\",\"effect\":\"fear\",\"tags\":[\"fear\"]}"), 0, TEXT("immune"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_hit\",\"attribute\":\"health\",\"owner\":\"wolf\",\"amount\":-50}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"));
	TestTrue(TEXT("Health share controls speed"),Int(*Out,TEXT("amount"),-999)==15);
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"lifetime\":\"endless\",\"effect\":\"stun\",\"labels\":[\"stunned\"]}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"));
	TestTrue(TEXT("Inhibited modifier withdrawn"),Int(*Out,TEXT("amount"),-999)==10);
	if (!T.Reopen()) return false;
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"lifetime\":\"endless\",\"effect\":\"fear\",\"tags\":[\"fear\"]}"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"effect_remove\",\"owner\":\"wolf\",\"handle\":\"effect_2\",\"revision\":1}"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"));
	TestTrue(TEXT("Removing stun restores live contribution"),Int(*Out,TEXT("amount"),-999)==15);
	Step(TEXT("step_11"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"lifetime\":\"endless\",\"effect\":\"shell\",\"while_active\":[{\"attribute\":\"defense\",\"amount\":{\"attribute\":\"speed\",\"when\":\"always\"}}]}"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"defense\"}"));
	TestTrue(TEXT("Contribution chain observes speed"),Int(*Out,TEXT("amount"),-999)==20);
	Step(TEXT("step_13"), TEXT("{\"do\":\"effect_hit\",\"attribute\":\"health\",\"owner\":\"wolf\",\"amount\":-50}"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"defense\"}"));
	TestTrue(TEXT("Dependent reads updated in order"),Int(*Out,TEXT("amount"),-999)==25);
	Step(TEXT("step_15"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"lifetime\":\"endless\",\"effect\":\"cycle\",\"while_active\":[{\"attribute\":\"speed\",\"amount\":{\"attribute\":\"defense\",\"when\":\"always\"}}]}"), 0, TEXT("effect_dependency_cycle"));
	Step(TEXT("step_16"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"effect\":\"cleanse\",\"lifetime\":\"instant\",\"reacts\":{\"removes\":[{\"tags\":{\"any\":[\"fear\"]},\"count\":1}]}}"));
	Step(TEXT("step_17"), TEXT("{\"do\":\"effect_find\",\"effect\":\"fear\",\"owner\":\"wolf\"}"));
	TestTrue(TEXT("Explicit cleanse removed the old fear"),Int(*Out,TEXT("count"),-999)==0);
	Step(TEXT("step_18"), TEXT("{\"do\":\"effect_hit\",\"attribute\":\"health\",\"owner\":\"wolf\",\"amount\":100}"));
	Step(TEXT("step_19"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"));
	TestTrue(TEXT("Neutral at full health"),Int(*Out,TEXT("amount"),-999)==10);
	Step(TEXT("step_20"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"lifetime\":\"endless\",\"effect\":\"snapshot\",\"while_active\":[{\"attribute\":\"speed\",\"amount\":{\"attribute\":\"health\",\"when\":\"start\",\"times\":0.1}}]}"));
	Step(TEXT("step_21"), TEXT("{\"do\":\"effect_hit\",\"attribute\":\"health\",\"owner\":\"wolf\",\"amount\":-10}"));
	Step(TEXT("step_22"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"));
	TestTrue(TEXT("Pinned capture retained as dynamic speed changes"),Int(*Out,TEXT("amount"),-999)==22);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsPoliciesSQL, TEXT("UnrealExtendedSQLGameplay.Effects.PoliciesSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsPoliciesSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"speed\":{\"amount\":10},\"defense\":{\"amount\":5}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"focus\",\"owner\":\"wolf\",\"duration_ms\":100,\"stacking\":{\"by\":\"target\",\"numbers\":\"equal\",\"max\":2,\"at_end\":\"one\",\"time\":\"each\"},\"while_active\":[{\"attribute\":\"speed\",\"amount\":2,\"per_stack\":true}]}"), 0, TEXT("invalid_stacking"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"focus\",\"owner\":\"wolf\",\"duration_ms\":100,\"stacking\":{\"by\":\"target\",\"numbers\":\"equal\",\"max\":2,\"at_end\":\"one\"},\"while_active\":[{\"attribute\":\"speed\",\"amount\":2,\"per_stack\":true}]}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"focus\",\"owner\":\"wolf\",\"duration_ms\":100,\"stacking\":{\"by\":\"target\",\"numbers\":\"equal\",\"max\":2,\"at_end\":\"one\"},\"while_active\":[{\"attribute\":\"speed\",\"amount\":2,\"per_stack\":true}],\"level\":2}"), 0, TEXT("different"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"focus\",\"owner\":\"wolf\",\"duration_ms\":100,\"stacking\":{\"by\":\"target\",\"numbers\":\"equal\",\"max\":2,\"at_end\":\"one\"},\"while_active\":[{\"attribute\":\"speed\",\"amount\":2,\"per_stack\":true}]}"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"));
	TestTrue(TEXT("Equal representative scales by eligible count"),Int(*Out,TEXT("amount"),-999)==14);
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"effect_advance\"}"), 150);
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"), 150);
	TestTrue(TEXT("First expiry removes oldest only"),Int(*Out,TEXT("amount"),-999)==12);
	Step(TEXT("step_9"), TEXT("{\"do\":\"effect_find\",\"effect\":\"focus\",\"owner\":\"wolf\"}"), 150);
	TestTrue(TEXT("Survivor restarts at scheduled deadline"),Int(*Out,TEXT("remaining"),-999)==50);
	Step(TEXT("step_10"), TEXT("{\"do\":\"effect_advance\"}"), 200);
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"), 200);
	TestTrue(TEXT("Final expiry removes contribution"),Int(*Out,TEXT("amount"),-999)==10);
	Step(TEXT("step_12"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"focus\",\"owner\":\"wolf\",\"duration_ms\":100,\"stacking\":{\"by\":\"target\",\"numbers\":\"equal\",\"max\":2,\"at_end\":\"renew\",\"full\":\"clear\"},\"while_active\":[{\"attribute\":\"speed\",\"amount\":2,\"per_stack\":true}]}"), 210);
	Step(TEXT("step_13"), TEXT("{\"do\":\"effect_advance\"}"), 450);
	Step(TEXT("step_14"), TEXT("{\"do\":\"effect_find\",\"effect\":\"focus\",\"owner\":\"wolf\"}"), 450);
	TestTrue(TEXT("Renewal spans two late deadlines"),Int(*Out,TEXT("remaining"),-999)==60);
	Step(TEXT("step_15"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"focus\",\"owner\":\"wolf\",\"duration_ms\":100,\"stacking\":{\"by\":\"target\",\"numbers\":\"equal\",\"max\":2,\"at_end\":\"renew\",\"full\":\"clear\"},\"while_active\":[{\"attribute\":\"speed\",\"amount\":2,\"per_stack\":true}]}"), 450);
	Step(TEXT("step_16"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"focus\",\"owner\":\"wolf\",\"duration_ms\":100,\"stacking\":{\"by\":\"target\",\"numbers\":\"equal\",\"max\":2,\"at_end\":\"renew\",\"full\":\"clear\"},\"while_active\":[{\"attribute\":\"speed\",\"amount\":2,\"per_stack\":true}]}"), 450);
	Step(TEXT("step_17"), TEXT("{\"do\":\"effect_find\",\"effect\":\"focus\",\"owner\":\"wolf\"}"), 450);
	TestTrue(TEXT("Clear consumes overflow without admission"),Int(*Out,TEXT("count"),-999)==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsGuardsSQL, TEXT("UnrealExtendedSQLGameplay.Effects.GuardsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsGuardsSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"speed\":{\"amount\":10},\"defense\":{\"amount\":5}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"lifetime\":\"endless\",\"effect\":\"armor\",\"alters\":[{\"attribute\":\"health\",\"times\":0.5},{\"attribute\":\"health\",\"plus\":{\"hit\":0.2}},{\"attribute\":\"health\",\"on\":\"gain\",\"most\":2}]}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_hit\",\"attribute\":\"health\",\"owner\":\"wolf\",\"amount\":-20}"));
	TestTrue(TEXT("Second guard sees the remaining magnitude"),Int(*Out,TEXT("amount"),-999)==88);
	TestTrue(TEXT("Guarded signed result"),Int(*Out,TEXT("guarded"),-999)==-12);
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_hit\",\"attribute\":\"health\",\"owner\":\"wolf\",\"amount\":20}"));
	TestTrue(TEXT("Gain guard clamps recovery"),Int(*Out,TEXT("amount"),-999)==90);
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"lifetime\":\"endless\",\"effect\":\"immune\",\"alters\":[{\"attribute\":\"health\",\"refuse\":true}]}"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_hit\",\"attribute\":\"health\",\"owner\":\"wolf\",\"amount\":-10}"), 0, TEXT("hit_refused"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"bleed\",\"owner\":\"wolf\",\"duration_ms\":300,\"period_ms\":100,\"on_tick\":[{\"attribute\":\"health\",\"amount\":-10}]}"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_advance\"}"), 100);
	if (!T.Reopen()) return false;
	Step(TEXT("step_9"), TEXT("{\"do\":\"effect_find\",\"effect\":\"bleed\",\"owner\":\"wolf\"}"), 100);
	TestTrue(TEXT("Scheduled refusal consumes ordinal"),Int(*Out,TEXT("ordinal"),-999)==1);
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 100);
	TestTrue(TEXT("Refused tick did no damage"),Int(*Out,TEXT("amount"),-999)==90);
	Step(TEXT("step_11"), TEXT("{\"do\":\"effect_remove\",\"owner\":\"wolf\",\"handle\":\"effect_2\",\"revision\":1}"), 120);
	Step(TEXT("step_12"), TEXT("{\"do\":\"effect_advance\"}"), 200);
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 200);
	TestTrue(TEXT("Later tick still runs"),Int(*Out,TEXT("amount"),-999)==84);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsExternalSQL, TEXT("UnrealExtendedSQLGameplay.Effects.ExternalSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsExternalSQL::RunTest(const FString& Parameters)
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
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_effect_provider")); };
	if (!FESGContext::Register(TEXT("fixture_effect_provider"), TEXT("fixture_effect_confirm"), [](FESGContext& C, const FJsonObject& A)
	{
		return C.Run(TEXT("attribute_change"), A);
	})) return false;
	if (!FESGContext::Register(TEXT("fixture_effect_provider"), TEXT("fixture_effect_rebind"), [](FESGContext& C, const FJsonObject& A)
	{
		return C.Run(TEXT("attribute_rebind"), A);
	})) return false;
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"speed\":{\"amount\":10},\"power\":{\"writer\":\"external\",\"provider\":\"fixture_effect_provider\"}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"effect\":\"bleed\",\"duration_ms\":400,\"period_ms\":100,\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"attribute\":\"power\",\"when\":\"tick\",\"times\":-1}}]}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_advance\"}"), 100);
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_find\",\"owner\":\"wolf\",\"effect\":\"bleed\"}"), 100);
	TestTrue(TEXT("Missing confirmed projection parks tick"), Bool(*Out,TEXT("blocked")) && Int(*Out,TEXT("ordinal"))==0);
	if (!T.Reopen()) return false;
	Step(TEXT("step_5"), TEXT("{\"do\":\"fixture_effect_confirm\",\"owner\":\"wolf\",\"attribute\":\"power\",\"amount\":4,\"op\":\"set\",\"revision\":1,\"binding\":1,\"generation\":1}"), 101);
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_advance\"}"), 101);
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 101);
	TestTrue(TEXT("Restored provider unblocks original tick"),Int(*Out,TEXT("amount"),-999)==96);
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"effect\":\"boost\",\"lifetime\":\"endless\",\"while_active\":[{\"attribute\":\"speed\",\"amount\":{\"attribute\":\"power\",\"when\":\"always\"}}]}"), 102);
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"), 102);
	TestTrue(TEXT("Live projection contributes"),Int(*Out,TEXT("amount"),-999)==14);
	Step(TEXT("step_10"), TEXT("{\"do\":\"fixture_effect_rebind\",\"owner\":\"wolf\",\"attribute\":\"power\",\"amount\":4,\"op\":\"set\",\"revision\":1,\"binding\":1,\"generation\":1}"), 150);
	Step(TEXT("step_11"), TEXT("{\"do\":\"effect_advance\"}"), 200);
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"), 200);
	TestTrue(TEXT("Stale live projection withdrawn"),Int(*Out,TEXT("amount"),-999)==10);
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 200);
	TestTrue(TEXT("Stale projection cannot drive damage"),Int(*Out,TEXT("amount"),-999)==96);
	if (!T.Reopen()) return false;
	Step(TEXT("step_14"), TEXT("{\"do\":\"fixture_effect_confirm\",\"owner\":\"wolf\",\"attribute\":\"power\",\"amount\":6,\"op\":\"set\",\"revision\":1,\"binding\":2,\"generation\":1}"), 205);
	Step(TEXT("step_15"), TEXT("{\"do\":\"effect_advance\"}"), 205);
	Step(TEXT("step_16"), TEXT("{\"do\":\"effect_advance\"}"), 205);
	Step(TEXT("step_17"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"), 205);
	TestTrue(TEXT("New provider binding supplies current power"),Int(*Out,TEXT("amount"),-999)==16);
	Step(TEXT("step_18"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 205);
	TestTrue(TEXT("No duplicated tick after recovery"),Int(*Out,TEXT("amount"),-999)==90);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsRecoverySQL, TEXT("UnrealExtendedSQLGameplay.Effects.RecoverySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsRecoverySQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"speed\":{\"amount\":10}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"effect\":\"bleed\",\"duration_ms\":400,\"period_ms\":100,\"on_tick\":[{\"attribute\":\"health\",\"amount\":-5}],\"while_active\":[{\"attribute\":\"speed\",\"amount\":5}]}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_suspend\",\"owner\":\"wolf\",\"handle\":\"effect_1\",\"revision\":1,\"recovery\":\"check\",\"delivery\":\"actor_hit\"}"), 100);
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"), 100);
	TestTrue(TEXT("Suspension withdraws continuous modifiers"),Int(*Out,TEXT("amount"),-999)==10);
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_unresolved\",\"owner\":\"wolf\",\"recovery\":\"check\"}"), 101);
	TestTrue(TEXT("Delivery status visible without payload"),Str(*Out,TEXT("status"))==TEXT("pending") && !Out->HasField(TEXT("member")) && !Out->HasField(TEXT("payload")));
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_recover\",\"owner\":\"wolf\",\"recovery\":\"check\",\"revision\":1}"), 110, TEXT("outcome_unknown"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"effect_advance\"}"), 1000);
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 1000);
	TestTrue(TEXT("Unresolved application does not tick"),Int(*Out,TEXT("amount"),-999)==100);
	Step(TEXT("step_9"), TEXT("{\"do\":\"effect_reconcile\",\"owner\":\"wolf\",\"recovery\":\"check\",\"revision\":1,\"delivery\":\"actor_hit\",\"applied\":true}"), 1000);
	Step(TEXT("restored"), TEXT("{\"do\":\"effect_recover\",\"owner\":\"wolf\",\"recovery\":\"check\",\"revision\":2}"), 1000);
	TestTrue(TEXT("Confirmed ordinal consumed"),Int(*Out,TEXT("ordinal"),-999)==1);
	if (!T.Reopen()) return false;
	Step(TEXT("restored"), TEXT("{\"do\":\"effect_recover\",\"owner\":\"wolf\",\"recovery\":\"check\",\"revision\":2}"), 1001);
	TestTrue(TEXT("Restore receipt replays"),Result.bReplay);
	Step(TEXT("step_10"), TEXT("{\"do\":\"effect_advance\"}"), 1099);
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 1099);
	TestTrue(TEXT("Confirmed hit does not repeat"),Int(*Out,TEXT("amount"),-999)==100);
	Step(TEXT("step_12"), TEXT("{\"do\":\"effect_advance\"}"), 1100);
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 1100);
	TestTrue(TEXT("Next scheduled hit resumes once"),Int(*Out,TEXT("amount"),-999)==95);
	Step(TEXT("step_14"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"speed\"}"), 1100);
	TestTrue(TEXT("Original contribution restored"),Int(*Out,TEXT("amount"),-999)==15);
	Step(TEXT("step_15"), TEXT("{\"do\":\"effect_advance\"}"), 1300);
	Step(TEXT("step_16"), TEXT("{\"do\":\"effect_find\",\"owner\":\"wolf\",\"effect\":\"bleed\"}"), 1300);
	TestTrue(TEXT("Remaining lifetime preserved"),Int(*Out,TEXT("count"),-999)==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsOpaqueSQL, TEXT("UnrealExtendedSQLGameplay.Effects.OpaqueSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsOpaqueSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"speed\":{\"amount\":10}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_import\",\"owner\":\"wolf\",\"payload\":\"opaque_legacy_payload\",\"version\":7,\"generation\":1,\"recovery\":\"legacy\"}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_advance\"}"), 500);
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_find\",\"owner\":\"wolf\",\"effect\":\"bleed\"}"), 500);
	TestTrue(TEXT("Unknown version stays out of alarm"),Int(*Out,TEXT("count"),-999)==0);
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_recover\",\"owner\":\"wolf\",\"recovery\":\"legacy\",\"revision\":1}"), 500, TEXT("migration_required"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_recover\",\"owner\":\"wolf\",\"recovery\":\"legacy\",\"revision\":1,\"version\":7,\"migrated\":{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"effect\":\"bleed\",\"duration_ms\":400,\"period_ms\":100,\"on_tick\":[{\"attribute\":\"health\",\"amount\":-5}],\"remaining\":200,\"next_in_ms\":75,\"ordinal\":2,\"at_once\":true}}"), 501);
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 501);
	TestTrue(TEXT("Migration never repeats admission"),Int(*Out,TEXT("amount"),-999)==100);
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_advance\"}"), 576);
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 576);
	TestTrue(TEXT("Migrated cursor resumes at saved offset"),Int(*Out,TEXT("amount"),-999)==95);
	Step(TEXT("step_10"), TEXT("{\"do\":\"effect_import\",\"owner\":\"wolf\",\"payload\":\"opaque_legacy_payload\",\"version\":7,\"generation\":1,\"recovery\":\"unavailable\"}"), 600);
	Step(TEXT("step_11"), TEXT("{\"do\":\"effect_retire\",\"owner\":\"wolf\",\"generation\":1}"), 601);
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"speed\":{\"amount\":10}}}"), 602);
	if (!T.Reopen()) return false;
	Step(TEXT("step_13"), TEXT("{\"do\":\"effect_recover\",\"owner\":\"wolf\",\"recovery\":\"unavailable\",\"revision\":1,\"version\":7,\"migrated\":{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"effect\":\"bleed\",\"duration_ms\":400,\"period_ms\":100,\"on_tick\":[{\"attribute\":\"health\",\"amount\":-5}],\"remaining\":200,\"next_in_ms\":75}}"), 603, TEXT("stale_owner"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"effect_unresolved\",\"owner\":\"wolf\",\"recovery\":\"unavailable\"}"), 604);
	TestTrue(TEXT("Opaque record survives owner retirement"), Str(*Out,TEXT("status"))==TEXT("suspended"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"effect_discard\",\"owner\":\"wolf\",\"recovery\":\"unavailable\",\"revision\":1,\"reason\":\"retired_owner\"}"), 605);
	return true;
}
#endif
