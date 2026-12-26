// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootGrowthFilterSQL, TEXT("UnrealExtendedSQLGameplay.Loot.GrowthFilterSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootGrowthFilterSQL::RunTest(const FString& Parameters)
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
	if (OwnerOf(TEXT("dynamic_growth")).IsEmpty()) { AddInfo(TEXT("Filter requires Dynamic Actions.")); return true; }
	Step(TEXT("step_1"), TEXT("{\"do\":\"dynamic_set_source\",\"source\":\"training\",\"revision\":0,\"grants\":{\"chain\":17}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"growth\",\"choose\":1,\"seed\":42,\"preflight\":true,\"entries\":[{\"id\":\"capped\",\"weight\":1,\"actions\":[{\"do\":\"dynamic_set_source\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18}}],\"only_when\":{\"ask\":\"dynamic_growth\",\"field\":\"reason\",\"is\":\"changed\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18},\"action\":\"zap\",\"definition\":{\"coefficient\":1,\"root\":{\"type\":\"action\",\"id\":\"hit\",\"event\":\"spark\",\"params\":{\"do\":\"rule_change\",\"key\":\"damage\",\"amount\":2}},\"modifiers\":{\"chain\":{\"ops\":[{\"op\":\"rule\",\"key\":\"jump\",\"event\":\"spark\",\"chance\":{\"base\":0.15,\"per_stack\":0.05},\"frequency\":{\"base\":4,\"per_stack\":-1},\"node\":{\"type\":\"action\",\"id\":\"lightning\",\"params\":{\"do\":\"rule_change\",\"key\":\"hits\",\"amount\":1}}}]}}}}},{\"id\":\"masked\",\"weight\":1,\"actions\":[{\"do\":\"dynamic_set_source\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18}}],\"only_when\":{\"ask\":\"dynamic_growth\",\"field\":\"reason\",\"is\":\"changed\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18},\"action\":\"zap\",\"definition\":{\"coefficient\":1,\"root\":{\"type\":\"action\",\"id\":\"hit\",\"event\":\"spark\",\"params\":{\"do\":\"rule_change\",\"key\":\"damage\",\"amount\":2}},\"modifiers\":{\"chain\":{\"ops\":[{\"op\":\"rule\",\"key\":\"jump\",\"event\":\"spark\",\"chance\":1,\"frequency\":{\"base\":4,\"per_stack\":-1},\"node\":{\"type\":\"action\",\"id\":\"lightning\",\"params\":{\"do\":\"rule_change\",\"key\":\"hits\",\"amount\":1}}},{\"op\":\"stat\",\"target\":{\"id\":\"hit\"},\"value\":1},{\"op\":\"stat\",\"target\":{\"id\":\"hit\"},\"value\":1,\"mode\":\"set\"}]}}}}},{\"id\":\"damage\",\"weight\":1,\"actions\":[{\"do\":\"dynamic_set_source\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18}}],\"only_when\":{\"ask\":\"dynamic_growth\",\"field\":\"reason\",\"is\":\"changed\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18},\"action\":\"zap\",\"definition\":{\"coefficient\":1,\"root\":{\"type\":\"action\",\"id\":\"hit\",\"event\":\"spark\",\"params\":{\"do\":\"rule_change\",\"key\":\"damage\",\"amount\":2}},\"modifiers\":{\"chain\":{\"ops\":[{\"op\":\"rule\",\"key\":\"jump\",\"event\":\"spark\",\"chance\":{\"base\":0.15,\"per_stack\":0.05},\"frequency\":{\"base\":4,\"per_stack\":-1},\"node\":{\"type\":\"action\",\"id\":\"lightning\",\"params\":{\"do\":\"rule_change\",\"key\":\"hits\",\"amount\":1}}},{\"op\":\"stat\",\"target\":{\"id\":\"hit\"},\"value\":1}]}}}}}]}"));
	TestTrue(TEXT("Only increased damage remains"),Arr(*Out,TEXT("options")).Num()==1 && Str(*Arr(*Out,TEXT("options"))[0]->AsObject(),TEXT("entry"))==TEXT("damage") && Int(*Out,TEXT("draws"))==1);
	Step(TEXT("step_3"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"second\",\"choose\":1,\"seed\":42,\"preflight\":true,\"entries\":[{\"id\":\"capped\",\"weight\":1,\"actions\":[{\"do\":\"dynamic_set_source\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18}}],\"only_when\":{\"ask\":\"dynamic_growth\",\"field\":\"reason\",\"is\":\"changed\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18},\"action\":\"zap\",\"definition\":{\"coefficient\":1,\"root\":{\"type\":\"action\",\"id\":\"hit\",\"event\":\"spark\",\"params\":{\"do\":\"rule_change\",\"key\":\"damage\",\"amount\":2}},\"modifiers\":{\"chain\":{\"ops\":[{\"op\":\"rule\",\"key\":\"jump\",\"event\":\"spark\",\"chance\":{\"base\":0.15,\"per_stack\":0.05},\"frequency\":{\"base\":4,\"per_stack\":-1},\"node\":{\"type\":\"action\",\"id\":\"lightning\",\"params\":{\"do\":\"rule_change\",\"key\":\"hits\",\"amount\":1}}}]}}}}},{\"id\":\"masked\",\"weight\":1,\"actions\":[{\"do\":\"dynamic_set_source\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18}}],\"only_when\":{\"ask\":\"dynamic_growth\",\"field\":\"reason\",\"is\":\"changed\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18},\"action\":\"zap\",\"definition\":{\"coefficient\":1,\"root\":{\"type\":\"action\",\"id\":\"hit\",\"event\":\"spark\",\"params\":{\"do\":\"rule_change\",\"key\":\"damage\",\"amount\":2}},\"modifiers\":{\"chain\":{\"ops\":[{\"op\":\"rule\",\"key\":\"jump\",\"event\":\"spark\",\"chance\":1,\"frequency\":{\"base\":4,\"per_stack\":-1},\"node\":{\"type\":\"action\",\"id\":\"lightning\",\"params\":{\"do\":\"rule_change\",\"key\":\"hits\",\"amount\":1}}},{\"op\":\"stat\",\"target\":{\"id\":\"hit\"},\"value\":1},{\"op\":\"stat\",\"target\":{\"id\":\"hit\"},\"value\":1,\"mode\":\"set\"}]}}}}},{\"id\":\"damage\",\"weight\":1,\"actions\":[{\"do\":\"dynamic_set_source\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18}}],\"only_when\":{\"ask\":\"dynamic_growth\",\"field\":\"reason\",\"is\":\"changed\",\"source\":\"training\",\"revision\":1,\"grants\":{\"chain\":18},\"action\":\"zap\",\"definition\":{\"coefficient\":1,\"root\":{\"type\":\"action\",\"id\":\"hit\",\"event\":\"spark\",\"params\":{\"do\":\"rule_change\",\"key\":\"damage\",\"amount\":2}},\"modifiers\":{\"chain\":{\"ops\":[{\"op\":\"rule\",\"key\":\"jump\",\"event\":\"spark\",\"chance\":{\"base\":0.15,\"per_stack\":0.05},\"frequency\":{\"base\":4,\"per_stack\":-1},\"node\":{\"type\":\"action\",\"id\":\"lightning\",\"params\":{\"do\":\"rule_change\",\"key\":\"hits\",\"amount\":1}}},{\"op\":\"stat\",\"target\":{\"id\":\"hit\"},\"value\":1}]}}}}}]}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_4"), TEXT("{\"do\":\"loot_choose\",\"roll\":\"growth\",\"revision\":1,\"picked\":[\"option_1\"]}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"loot_choose\",\"roll\":\"second\",\"revision\":1,\"picked\":[\"option_1\"]}"), 0, TEXT("eligibility_unknown"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"loot_times\",\"group\":\"damage\"}"));
	TestTrue(TEXT("One issue, another option still held"),Int(*Out,TEXT("issued"))==1 && Int(*Out,TEXT("reserved"))==1);
	return true;
}
#endif
