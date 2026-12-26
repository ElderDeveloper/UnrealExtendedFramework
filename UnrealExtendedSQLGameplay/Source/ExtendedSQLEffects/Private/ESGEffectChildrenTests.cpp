// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsChildrenSQL, TEXT("UnrealExtendedSQLGameplay.Effects.ChildrenSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsChildrenSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"ammo\":{\"kind\":\"pool\",\"amount\":6,\"whole\":true}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_define\",\"effect\":\"prick\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"given\":\"damage\",\"times\":-1}}]}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_use\",\"owner\":\"wolf\",\"use\":\"curse\",\"costs\":[{\"attribute\":\"ammo\",\"amount\":2}],\"effects\":[{\"do\":\"effect_apply\",\"effect\":\"started\",\"owner\":\"wolf\",\"duration_ms\":10,\"starts\":[{\"on\":\"applied\",\"required\":true,\"effect\":\"prick\"}]}]}"), 0, TEXT("missing_number"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"ammo\"}"));
	TestTrue(TEXT("Required child failure rolled back payment"),Int(*Out,TEXT("amount"),-999)==6);
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"started\",\"owner\":\"wolf\",\"duration_ms\":10,\"starts\":[{\"on\":\"applied\",\"effect\":\"prick\",\"required\":true,\"inputs\":{\"damage\":2}},{\"on\":\"over\",\"effect\":\"prick\",\"inputs\":{\"damage\":5}}]}"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"));
	TestTrue(TEXT("Admission child joined parent"),Int(*Out,TEXT("amount"),-999)==98);
	Step(TEXT("step_7"), TEXT("{\"do\":\"effect_advance\"}"), 10);
	TestTrue(TEXT("Deferred expiration child queued"),Result.Events.ContainsByPredicate([](const auto& V){return Str(*V->AsObject(),TEXT("event"))==TEXT("effect_child_queued");}));
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_define\",\"effect\":\"prick\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":-90}]}"), 11);
	if (!T.Reopen()) return false;
	Step(TEXT("child_delivery"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_1\"}"), 12);
	if (!T.Reopen()) return false;
	Step(TEXT("child_delivery"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_1\"}"), 13);
	TestTrue(TEXT("Child replay has no events"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_9"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_1\"}"), 14, TEXT("settled"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 14);
	TestTrue(TEXT("Pinned definition and input executed once"),Int(*Out,TEXT("amount"),-999)==93);
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"ammo\":{\"kind\":\"pool\",\"amount\":6,\"whole\":true}}}"), 15);
	Step(TEXT("step_12"), TEXT("{\"do\":\"effect_define\",\"effect\":\"prick\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"given\":\"damage\",\"times\":-1}}]}"), 15);
	Step(TEXT("step_13"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"effect\":\"thorns\",\"lifetime\":\"endless\",\"alters\":[{\"attribute\":\"health\",\"times\":0.5},{\"attribute\":\"health\",\"from\":{\"not\":{\"effects\":[\"prick\"]}}}],\"starts\":[{\"on\":\"altered\",\"effect\":\"prick\",\"whom\":\"striker\",\"inputs\":{\"damage\":{\"hit\":1,\"times\":0.2}}}]}"), 15);
	Step(TEXT("step_14"), TEXT("{\"do\":\"effect_hit\",\"owner\":\"wolf\",\"striker\":\"hero\",\"attribute\":\"health\",\"amount\":-20}"), 16);
	Step(TEXT("step_15"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 16);
	TestTrue(TEXT("Armor ran first"),Int(*Out,TEXT("amount"),-999)==83);
	Step(TEXT("step_16"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_3\"}"), 17);
	Step(TEXT("step_17"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"health\"}"), 17);
	TestTrue(TEXT("Second guard saw ten remaining damage"),Int(*Out,TEXT("amount"),-999)==98);
	Step(TEXT("step_18"), TEXT("{\"do\":\"effect_retire\",\"owner\":\"hero\",\"generation\":2}"), 18);
	Step(TEXT("step_19"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"ammo\":{\"kind\":\"pool\",\"amount\":6,\"whole\":true}}}"), 19);
	Step(TEXT("step_20"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_2\"}"), 20, TEXT("stale_owner"));
	Step(TEXT("step_21"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_2\",\"discard\":true,\"reason\":\"target_retired\"}"), 21);
	Step(TEXT("step_22"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"health\"}"), 21);
	TestTrue(TEXT("Stale target generation never receives the queued hit"),Int(*Out,TEXT("amount"),-999)==100);
	return true;
}
#endif
