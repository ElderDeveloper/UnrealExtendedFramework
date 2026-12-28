// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAttributeSelectors.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributesFoldSQL, TEXT("UnrealExtendedSQLGameplay.Attributes.FoldSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributesFoldSQL::RunTest(const FString& Parameters)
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
	const Attributes::FSelect Latest = [](TConstArrayView<Attributes::FPart> Group, TArray<int32>& Keep)
	{
		Keep.Add(Group.Num() - 1);
		return true;
	};
	if (!Attributes::RegisterSelector(TEXT("latest_in_test"), 1, Latest)) return false;
	ON_SCOPE_EXIT { Attributes::UnregisterSelector(TEXT("latest_in_test"), 1, Latest); };
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"attack\":{\"amount\":10},\"guard\":{\"amount\":10,\"selector\":\"strongest\"},\"custom\":{\"amount\":10,\"selector\":\"latest_in_test\",\"selector_version\":1},\"jumps\":{\"amount\":1,\"whole\":true}}}"));
	R.bPreview = true;
	Step(TEXT("step_2"), TEXT("{\"do\":[{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"first\",\"parts\":[{\"attribute\":\"attack\",\"op\":\"add\",\"amount\":2,\"layer\":0,\"key\":\"part_0\"},{\"attribute\":\"attack\",\"op\":\"percent\",\"amount\":0.5,\"layer\":0,\"key\":\"part_1\"},{\"attribute\":\"attack\",\"op\":\"percent_less\",\"amount\":0.5,\"layer\":0,\"key\":\"part_2\"},{\"attribute\":\"attack\",\"op\":\"multiply\",\"amount\":3,\"layer\":0,\"key\":\"part_3\"},{\"attribute\":\"attack\",\"op\":\"divide\",\"amount\":2,\"layer\":0,\"key\":\"part_4\"},{\"attribute\":\"attack\",\"op\":\"add_last\",\"amount\":2,\"layer\":0,\"key\":\"part_5\"},{\"attribute\":\"guard\",\"op\":\"add\",\"amount\":5,\"layer\":0,\"key\":\"part_6\"},{\"attribute\":\"custom\",\"op\":\"add\",\"amount\":8,\"layer\":0,\"key\":\"part_7\"}]},{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"second\",\"parts\":[{\"attribute\":\"guard\",\"op\":\"add\",\"amount\":5,\"layer\":0,\"key\":\"part_0\"},{\"attribute\":\"custom\",\"op\":\"add\",\"amount\":3,\"layer\":0,\"key\":\"part_1\"}]},{\"do\":\"attribute_explain\",\"owner\":\"hero\",\"attribute\":\"attack\"}]}"));
	TestTrue(TEXT("Six operations in preview"), Int(*Out,TEXT("amount"),-999)==20);
	const FString Quote = Result.Output;
	R.bPreview = false;
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_explain\",\"owner\":\"hero\",\"attribute\":\"attack\"}"));
	TestTrue(TEXT("Preview left the base intact"), Int(*Out,TEXT("amount"),-999)==10);
	Step(TEXT("step_4"), TEXT("{\"do\":[{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"first\",\"parts\":[{\"attribute\":\"attack\",\"op\":\"add\",\"amount\":2,\"layer\":0,\"key\":\"part_0\"},{\"attribute\":\"attack\",\"op\":\"percent\",\"amount\":0.5,\"layer\":0,\"key\":\"part_1\"},{\"attribute\":\"attack\",\"op\":\"percent_less\",\"amount\":0.5,\"layer\":0,\"key\":\"part_2\"},{\"attribute\":\"attack\",\"op\":\"multiply\",\"amount\":3,\"layer\":0,\"key\":\"part_3\"},{\"attribute\":\"attack\",\"op\":\"divide\",\"amount\":2,\"layer\":0,\"key\":\"part_4\"},{\"attribute\":\"attack\",\"op\":\"add_last\",\"amount\":2,\"layer\":0,\"key\":\"part_5\"},{\"attribute\":\"guard\",\"op\":\"add\",\"amount\":5,\"layer\":0,\"key\":\"part_6\"},{\"attribute\":\"custom\",\"op\":\"add\",\"amount\":8,\"layer\":0,\"key\":\"part_7\"}]},{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"second\",\"parts\":[{\"attribute\":\"guard\",\"op\":\"add\",\"amount\":5,\"layer\":0,\"key\":\"part_0\"},{\"attribute\":\"custom\",\"op\":\"add\",\"amount\":3,\"layer\":0,\"key\":\"part_1\"}]},{\"do\":\"attribute_explain\",\"owner\":\"hero\",\"attribute\":\"attack\"}]}"));
	TestTrue(TEXT("Commit matches preview"),Quote==Result.Output);
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_reach\",\"owner\":\"hero\",\"attribute\":\"attack\",\"amount\":26}"));
	TestTrue(TEXT("Inverse checks the forward fold"), Int(*Out,TEXT("delta"),-999)==4);
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"mask\",\"parts\":[{\"attribute\":\"attack\",\"op\":\"set\",\"amount\":70,\"layer\":1,\"key\":\"part_0\"},{\"attribute\":\"attack\",\"op\":\"set\",\"amount\":80,\"layer\":1,\"key\":\"part_1\"}]}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_explain\",\"owner\":\"hero\",\"attribute\":\"attack\"}"));
	TestTrue(TEXT("Last set overrides prior layers"), Int(*Out,TEXT("amount"),-999)==80);
	TestTrue(TEXT("Both subtotals are retained"), Arr(*Out,TEXT("layers")).Num()==2 && Arr(*Out,TEXT("terms")).Num()==8);
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_explain\",\"owner\":\"hero\",\"attribute\":\"attack\",\"exclude_sources\":[\"mask\"]}"));
	TestTrue(TEXT("Excluding the mask exposes six operations"), Int(*Out,TEXT("amount"),-999)==20);
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_reach\",\"owner\":\"hero\",\"attribute\":\"attack\",\"amount\":26,\"exclude_sources\":[\"mask\"]}"));
	TestTrue(TEXT("Filtered Reach uses the same inputs"), Int(*Out,TEXT("delta"),-999)==4);
	if (!T.Reopen()) return false;
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"custom\"}"));
	TestTrue(TEXT("Versioned selector keeps the last source"), Int(*Out,TEXT("amount"),-999)==13);
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"guard\"}"));
	TestTrue(TEXT("One tied bonus survives"), Int(*Out,TEXT("amount"),-999)==15);
	TestTrue(TEXT("First grant wins"),Arr(*Out,TEXT("terms")).Num()==2 && Bool(*Arr(*Out,TEXT("terms"))[0]->AsObject(),TEXT("accepted")) && !Bool(*Arr(*Out,TEXT("terms"))[1]->AsObject(),TEXT("accepted")));
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_reach_why\",\"owner\":\"hero\",\"attribute\":\"jumps\",\"amount\":1.5}"));
	TestTrue(TEXT("Whole target refusal explained"),Str(*Out,TEXT("why"))==TEXT("rounding"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"bad\",\"parts\":[{\"attribute\":\"attack\",\"op\":\"percent_less\",\"amount\":-1,\"layer\":2,\"key\":\"part_0\"}]}"), 0, TEXT("invalid_magnitude"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"bad\",\"parts\":[{\"attribute\":\"attack\",\"op\":\"divide\",\"amount\":1e-10,\"layer\":0,\"key\":\"part_0\"}]}"), 0, TEXT("invalid_part"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"attribute_explain\",\"owner\":\"hero\",\"attribute\":\"attack\"}"));
	TestTrue(TEXT("Refused arithmetic leaves the previous fold"), Int(*Out,TEXT("amount"),-999)==80);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributesGraphSQL, TEXT("UnrealExtendedSQLGameplay.Attributes.GraphSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributesGraphSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"a\":{\"formula\":{\"attribute\":\"b\"}},\"b\":{\"formula\":{\"attribute\":\"c\"}},\"c\":{\"formula\":{\"attribute\":\"a\"}}}}"), 0, TEXT("bad_dependency"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"hp\":{\"kind\":\"pool\",\"whole\":true,\"cap_id\":\"cap\"},\"cap\":{\"amount\":10}}}"), 0, TEXT("invalid_cap"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"hp\":{\"kind\":\"pool\",\"minimum\":10,\"cap_id\":\"cap\"},\"cap\":{\"amount\":3}}}"), 0, TEXT("invalid_bounds"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"maximum\":100,\"amount\":100},\"speed\":{\"formula\":{\"attribute\":\"health\",\"read\":\"share\",\"times\":100}},\"starting\":{\"formula\":{\"attribute\":\"health\",\"read\":\"share\",\"times\":100,\"timing\":\"snapshot\"}},\"ratio\":{\"formula\":{\"attribute\":\"speed\",\"times\":0.25},\"whole\":true},\"lucky\":{\"formula\":{\"attribute\":\"health\",\"read\":\"share\",\"curve\":[{\"at\":0,\"value\":10},{\"at\":1,\"value\":110}]}},\"idle\":{\"kind\":\"pool\",\"amount\":5}}}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_change\",\"owner\":\"hero\",\"attribute\":\"health\",\"amount\":-50}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"speed\"}"));
	TestTrue(TEXT("Live dependency recomputed"), Int(*Out,TEXT("amount"),-999)==50);
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"starting\"}"));
	TestTrue(TEXT("Snapshot preserved"), Int(*Out,TEXT("amount"),-999)==100);
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"ratio\"}"));
	TestTrue(TEXT("Nested half rounds away from zero"), Int(*Out,TEXT("amount"),-999)==13);
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"lucky\"}"));
	TestTrue(TEXT("Curve interpolates a shared input"), Int(*Out,TEXT("amount"),-999)==60);
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_change\",\"owner\":\"hero\",\"attribute\":\"idle\",\"amount\":-1}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"speed\"}"));
	TestTrue(TEXT("Unrelated pool does not recompute speed"), Int(*Out,TEXT("changes"),-999)==2);
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_change\",\"owner\":\"hero\",\"attribute\":\"health\",\"owner_revision\":1,\"amount\":-1}"), 0, TEXT("stale_attribute"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributesBondsSQL, TEXT("UnrealExtendedSQLGameplay.Attributes.BondsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributesBondsSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_relation_define\",\"relation\":\"trust\",\"initial\":48,\"tiers\":[{\"id\":\"warm\",\"enter\":50,\"exit\":49}],\"decay\":{\"every_ms\":100,\"amount\":2,\"toward\":0}},{\"do\":\"attribute_relation_define\",\"relation\":\"bond\",\"initial\":48,\"tiers\":[{\"id\":\"warm\",\"enter\":50,\"exit\":49}],\"decay\":{\"every_ms\":100,\"amount\":2,\"toward\":0},\"symmetric\":true}]}"));
	Step(TEXT("gift"), TEXT("{\"do\":[{\"do\":\"attribute_relation_change\",\"relation\":\"trust\",\"first\":\"merchant\",\"second\":\"alice\",\"amount\":5,\"cause\":\"private_flower\"},{\"when\":{\"ask\":\"attribute_relation\",\"relation\":\"trust\",\"first\":\"merchant\",\"second\":\"alice\",\"field\":\"tier\",\"is\":\"warm\"},\"then\":[{\"do\":\"rule_change\",\"key\":\"greeting\",\"amount\":1}]}]}"));
	TestTrue(TEXT("Tier crossing and greeting committed together"),Result.Events.Num()==3);
	if (!T.Reopen()) return false;
	Step(TEXT("gift"), TEXT("{\"do\":[{\"do\":\"attribute_relation_change\",\"relation\":\"trust\",\"first\":\"merchant\",\"second\":\"alice\",\"amount\":5,\"cause\":\"private_flower\"},{\"when\":{\"ask\":\"attribute_relation\",\"relation\":\"trust\",\"first\":\"merchant\",\"second\":\"alice\",\"field\":\"tier\",\"is\":\"warm\"},\"then\":[{\"do\":\"rule_change\",\"key\":\"greeting\",\"amount\":1}]}]}"));
	TestTrue(TEXT("A gift is never applied twice"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_2"), TEXT("{\"do\":\"rule_read\",\"key\":\"greeting\"}"));
	TestTrue(TEXT("One warm greeting"), Int(*Out,TEXT("value"),-999)==1);
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_relation\",\"relation\":\"trust\",\"first\":\"merchant\",\"second\":\"alice\"}"));
	TestTrue(TEXT("Gift crosses threshold"), Int(*Out,TEXT("amount"),-999)==53);
	TestTrue(TEXT("Only amount, tier and revision leave the question"), Out->Values.Num()==3 && Str(*Out,TEXT("tier"))==TEXT("warm"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_relation\",\"relation\":\"trust\",\"first\":\"merchant\",\"second\":\"alice\"}"), 0, TEXT("denied"), TEXT("bob"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_relation\",\"relation\":\"trust\",\"first\":\"alice\",\"second\":\"merchant\"}"));
	TestTrue(TEXT("Reverse trust unchanged"), Int(*Out,TEXT("amount"),-999)==48);
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_relation_change\",\"relation\":\"bond\",\"first\":\"merchant\",\"second\":\"alice\",\"amount\":8}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_relation\",\"relation\":\"bond\",\"first\":\"alice\",\"second\":\"merchant\"}"));
	TestTrue(TEXT("Both directions share one bond"), Int(*Out,TEXT("amount"),-999)==56);
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_relation_advance\",\"relation\":\"trust\",\"first\":\"merchant\",\"second\":\"alice\"}"), 250);
	TestTrue(TEXT("Two elapsed intervals"), Int(*Out,TEXT("amount"),-999)==49);
	TestTrue(TEXT("Hysteresis retains the greeting"), Str(*Out,TEXT("tier"))==TEXT("warm"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_relation_advance\",\"relation\":\"trust\",\"first\":\"merchant\",\"second\":\"alice\"}"), 299);
	TestTrue(TEXT("Remainder retained across restart"), Int(*Out,TEXT("amount"),-999)==49);
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_relation_advance\",\"relation\":\"trust\",\"first\":\"merchant\",\"second\":\"alice\"}"), 300);
	TestTrue(TEXT("Cursor advances exactly once"), Int(*Out,TEXT("amount"),-999)==47);
	TestTrue(TEXT("Crossed the exit threshold"),Str(*Out,TEXT("tier"))==TEXT("none"));
	R.Scope=TEXT("other_world");
	Step(TEXT("step_11"), TEXT("{\"do\":[{\"do\":\"attribute_relation_define\",\"relation\":\"trust\",\"initial\":48,\"tiers\":[{\"id\":\"warm\",\"enter\":50,\"exit\":49}],\"decay\":{\"every_ms\":100,\"amount\":2,\"toward\":0}},{\"do\":\"attribute_relation_define\",\"relation\":\"bond\",\"initial\":48,\"tiers\":[{\"id\":\"warm\",\"enter\":50,\"exit\":49}],\"decay\":{\"every_ms\":100,\"amount\":2,\"toward\":0},\"symmetric\":true}]}"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_relation\",\"relation\":\"trust\",\"first\":\"merchant\",\"second\":\"alice\"}"));
	TestTrue(TEXT("Directed link is scope-local"), Int(*Out,TEXT("amount"),-999)==48);
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_relation\",\"relation\":\"bond\",\"first\":\"merchant\",\"second\":\"alice\"}"));
	TestTrue(TEXT("Symmetric link is scope-local"), Int(*Out,TEXT("amount"),-999)==48);
	Step(TEXT("step_14"), TEXT("{\"do\":\"attribute_relation_change\",\"relation\":\"bond\",\"first\":\"alice\",\"second\":\"merchant\",\"amount\":-8}"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"attribute_relation\",\"relation\":\"bond\",\"first\":\"merchant\",\"second\":\"alice\"}"));
	TestTrue(TEXT("Second scope uses opposite insertion order"), Int(*Out,TEXT("amount"),-999)==40);
	R.Scope=TEXT("test_world");
	Step(TEXT("step_16"), TEXT("{\"do\":\"attribute_relation\",\"relation\":\"bond\",\"first\":\"merchant\",\"second\":\"alice\"}"), 300);
	TestTrue(TEXT("First scope keeps its bond, three periods later"), Int(*Out,TEXT("amount"),-999)==50);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributesWritersSQL, TEXT("UnrealExtendedSQLGameplay.Attributes.WritersSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributesWritersSQL::RunTest(const FString& Parameters)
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
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_shop")); };
	if (!FESGContext::Register(TEXT("fixture_shop"), TEXT("fixture_buy"), [](FESGContext& C, const FJsonObject&)
	{
		FJsonObject Cost;
		Cost.SetStringField(TEXT("key"), TEXT("coins"));
		Cost.SetNumberField(TEXT("amount"), -5);
		if (!C.Run(TEXT("rule_change"), Cost)) return false;
		FJsonObject Grant;
		Grant.SetStringField(TEXT("owner"), C.Issuer);
		Grant.SetStringField(TEXT("attribute"), TEXT("permit"));
		Grant.SetNumberField(TEXT("amount"), 1);
		return C.Run(TEXT("attribute_change"), Grant);
	})) return false;
	if (!FESGContext::Register(TEXT("fixture_shop"), TEXT("fixture_import"), [](FESGContext& C, const FJsonObject& A)
	{
		return C.Run(TEXT("attribute_change"), A);
	})) return false;
	if (!FESGContext::Register(TEXT("fixture_shop"), TEXT("fixture_rebind"), [](FESGContext& C, const FJsonObject& A)
	{
		return C.Run(TEXT("attribute_rebind"), A);
	})) return false;
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"alice\",\"attributes\":{\"permit\":{\"writer\":\"domain_owned\",\"provider\":\"fixture_shop\",\"amount\":0},\"gas\":{\"writer\":\"external\",\"provider\":\"fixture_shop\"},\"shown\":{\"formula\":{\"attribute\":\"gas\",\"times\":2}}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"attribute_change\",\"owner\":\"alice\",\"attribute\":\"permit\",\"amount\":1,\"provider\":\"fixture_shop\"}"), 0, TEXT("unknown_argument_provider"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_settle\",\"steps\":[{\"do\":\"attribute_change\",\"owner\":\"alice\",\"attribute\":\"permit\",\"amount\":1,\"provider\":\"fixture_shop\"}]}"), 0, TEXT("unknown_argument_provider"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"alice\",\"source\":\"forged\",\"parts\":[{\"attribute\":\"permit\",\"key\":\"bad\",\"op\":\"add\",\"amount\":10}]}"), 0, TEXT("protected"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"bob\",\"attributes\":{\"hp\":{\"kind\":\"pool\",\"cap_id\":\"permit\"},\"permit\":{\"writer\":\"domain_owned\",\"provider\":\"fixture_shop\",\"amount\":2}}}"), 0, TEXT("invalid_cap"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"rule_fact\",\"key\":\"coins\",\"value\":5}"));
	Step(TEXT("purchase"), TEXT("{\"do\":\"fixture_buy\"}"));
	if (!T.Reopen()) return false;
	Step(TEXT("purchase"), TEXT("{\"do\":\"fixture_buy\"}"));
	TestTrue(TEXT("Protected purchase replay"),Result.bReplay);
	Step(TEXT("step_7"), TEXT("{\"do\":\"fixture_buy\"}"), 0, TEXT("insufficient"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"permit\"}"));
	TestTrue(TEXT("Single paid permit"), Int(*Out,TEXT("amount"),-999)==1);
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"shown\"}"), 0, TEXT("provider_unavailable"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_change\",\"owner\":\"alice\",\"attribute\":\"gas\",\"generation\":1,\"op\":\"set\",\"binding\":1,\"amount\":11,\"revision\":1}"), 0, TEXT("protected"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"fixture_import\",\"owner\":\"alice\",\"attribute\":\"gas\",\"generation\":1,\"op\":\"set\",\"binding\":1,\"amount\":11,\"revision\":1,\"predicted\":true}"), 0, TEXT("stale_external"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"fixture_import\",\"owner\":\"alice\",\"attribute\":\"gas\",\"generation\":1,\"op\":\"set\",\"binding\":1,\"amount\":11,\"revision\":1}"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"shown\"}"));
	TestTrue(TEXT("Confirmed projection reaches dependents"), Int(*Out,TEXT("amount"),-999)==22);
	Step(TEXT("step_14"), TEXT("{\"do\":\"fixture_import\",\"owner\":\"alice\",\"attribute\":\"gas\",\"generation\":1,\"op\":\"set\",\"binding\":1,\"amount\":11,\"revision\":1}"), 0, TEXT("stale_external"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"fixture_rebind\",\"owner\":\"alice\",\"attribute\":\"gas\",\"generation\":1,\"op\":\"set\",\"binding\":1,\"amount\":11,\"revision\":1}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_16"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"shown\"}"), 0, TEXT("provider_unavailable"));
	Step(TEXT("step_17"), TEXT("{\"do\":\"fixture_import\",\"owner\":\"alice\",\"attribute\":\"gas\",\"generation\":1,\"op\":\"set\",\"binding\":1,\"amount\":11,\"revision\":20}"), 0, TEXT("stale_external"));
	Step(TEXT("step_18"), TEXT("{\"do\":\"fixture_import\",\"owner\":\"alice\",\"attribute\":\"gas\",\"generation\":1,\"op\":\"set\",\"binding\":2,\"amount\":15,\"revision\":1}"));
	Step(TEXT("step_19"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"shown\"}"));
	TestTrue(TEXT("Only the new binding can publish"), Int(*Out,TEXT("amount"),-999)==30);
	return true;
}
#endif
