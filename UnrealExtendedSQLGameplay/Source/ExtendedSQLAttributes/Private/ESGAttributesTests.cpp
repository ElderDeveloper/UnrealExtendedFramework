// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributesOrdering, TEXT("UnrealExtendedSQLGameplay.Attributes.Ordering"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributesOrdering::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"player\",\"attributes\":{\"max_health\":{\"amount\":100},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\"},\"ward\":{\"kind\":\"pool\",\"amount\":0},\"ammo\":{\"amount\":6,\"kind\":\"pool\",\"whole\":true},\"fame\":{\"amount\":10,\"writer\":\"domain_owned\",\"provider\":\"shop\"}}}"));
	T.Execute(TEXT("{\"do\":\"attribute_settle\",\"steps\":[{\"do\":\"attribute_change\",\"owner\":\"player\",\"attribute\":\"health\",\"amount\":-20},{\"do\":\"attribute_change\",\"owner\":\"player\",\"attribute\":\"max_health\",\"amount\":100}]}"));
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"health\"}"));
	TestTrue(TEXT("Resolved amount 160"), Int(*T.Result, TEXT("amount")) == 160);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"second\",\"attributes\":{\"max_health\":{\"amount\":100},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\"},\"ward\":{\"kind\":\"pool\",\"amount\":0},\"ammo\":{\"amount\":6,\"kind\":\"pool\",\"whole\":true},\"fame\":{\"amount\":10,\"writer\":\"domain_owned\",\"provider\":\"shop\"}}}"));
	T.Execute(TEXT("{\"do\":\"attribute_change\",\"owner\":\"second\",\"attribute\":\"max_health\",\"amount\":100}"));
	T.Execute(TEXT("{\"do\":\"attribute_change\",\"owner\":\"second\",\"attribute\":\"health\",\"amount\":-20}"));
	TestTrue(TEXT("Resolved amount 180"), Int(*T.Result, TEXT("amount")) == 180);
	T.Execute(TEXT("{\"do\":\"attribute_change\",\"owner\":\"player\",\"attribute\":\"fame\",\"amount\":-20}"), 0, TEXT("alice"), TEXT("protected"));
	T.Execute(TEXT("{\"do\":\"attribute_change\",\"owner\":\"player\",\"attribute\":\"absent\",\"amount\":-20}"), 0, TEXT("alice"), TEXT("unheld"));
	T.Execute(TEXT("{\"do\":\"attribute_spend\",\"owner\":\"player\",\"attribute\":\"ammo\",\"amount\":0.4}"), 0, TEXT("alice"), TEXT("invalid_cost"));
	T.Execute(TEXT("{\"do\":\"attribute_spend\",\"owner\":\"player\",\"attribute\":\"ammo\",\"costs\":[{\"attribute\":\"ammo\",\"amount\":4},{\"attribute\":\"ammo\",\"amount\":3}]}"), 0, TEXT("alice"), TEXT("too_expensive"));
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"ammo\"}"));
	TestTrue(TEXT("Resolved amount 6"), Int(*T.Result, TEXT("amount")) == 6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributesShieldsAndSelection, TEXT("UnrealExtendedSQLGameplay.Attributes.ShieldsAndSelection"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributesShieldsAndSelection::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"player\",\"attributes\":{\"max_health\":{\"amount\":100},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"absorbed_by\":\"ward\"},\"ward\":{\"kind\":\"pool\",\"amount\":10},\"ammo\":{\"amount\":6,\"kind\":\"pool\",\"whole\":true},\"fame\":{\"amount\":10,\"writer\":\"domain_owned\",\"provider\":\"shop\"},\"heat\":{\"kind\":\"pool\",\"amount\":-2,\"minimum\":-5,\"maximum\":10},\"guard\":{\"amount\":10,\"selector\":\"strongest\"}}}"));
	T.Execute(TEXT("{\"do\":\"attribute_change\",\"owner\":\"player\",\"attribute\":\"health\",\"amount\":0.5,\"op\":\"multiply\"}"));
	TestTrue(TEXT("Resolved amount 60"), Int(*T.Result, TEXT("amount")) == 60);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"ward\"}"));
	TestTrue(TEXT("Resolved amount 0"), Int(*T.Result, TEXT("amount")) == 0);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"heat\"}"));
	TestTrue(TEXT("Signed share"), FMath::IsNearlyEqual(Num(*T.Result, TEXT("share")), .2, 1.e-8));
	T.Execute(TEXT("{\"do\":\"attribute_modify\",\"owner\":\"player\",\"source\":\"hat\",\"parts\":[{\"attribute\":\"guard\",\"amount\":5,\"op\":\"add\",\"key\":\"bonus\"}]}"));
	T.Execute(TEXT("{\"do\":\"attribute_modify\",\"owner\":\"player\",\"source\":\"ring\",\"parts\":[{\"attribute\":\"guard\",\"amount\":5,\"op\":\"add\",\"key\":\"bonus\"}]}"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"guard\"}"));
	TestTrue(TEXT("Resolved amount 15"), Int(*T.Result, TEXT("amount")) == 15);
	T.Execute(TEXT("{\"do\":\"attribute_reach\",\"owner\":\"player\",\"attribute\":\"guard\",\"amount\":25}"));
	TestTrue(TEXT("Forward checked"), Int(*T.Result,TEXT("delta")) == 10);
	T.Execute(TEXT("{\"do\":\"attribute_modify\",\"owner\":\"player\",\"source\":\"ring\",\"parts\":[{\"attribute\":\"guard\",\"amount\":0,\"op\":\"divide\",\"key\":\"bonus\"}]}"), 0, TEXT("alice"), TEXT("invalid_part"));
	return true;
}
#endif
