// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsRefresh, TEXT("UnrealExtendedSQLGameplay.Effects.Refresh"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsRefresh::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"player\",\"attributes\":{\"max_health\":{\"amount\":100},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\"},\"ward\":{\"kind\":\"pool\",\"amount\":0},\"ammo\":{\"amount\":6,\"kind\":\"pool\",\"whole\":true},\"fame\":{\"amount\":10,\"writer\":\"domain_owned\",\"provider\":\"shop\"},\"speed\":{\"amount\":100}}}"));
	T.Execute(TEXT("{\"do\":\"effect_apply\",\"owner\":\"player\",\"effect\":\"frost\",\"seconds\":2,\"while_active\":[{\"attribute\":\"speed\",\"op\":\"multiply\",\"amount\":0.5}],\"stacking\":{\"by\":\"target\"}}"));
	T.Execute(TEXT("{\"do\":\"effect_apply\",\"owner\":\"player\",\"effect\":\"frost\",\"seconds\":2,\"while_active\":[{\"attribute\":\"speed\",\"op\":\"multiply\",\"amount\":0.5}],\"stacking\":{\"by\":\"target\"}}"), 1500);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"effect_advance\"}"), 2000);
	T.Execute(TEXT("{\"do\":\"effect_find\",\"owner\":\"player\"}"), 2000);
	TestTrue(TEXT("One member with fresh timer"), Int(*T.Result,TEXT("remaining"))==1500 && Int(*T.Result,TEXT("count"))==1);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"speed\"}"), 2000);
	TestTrue(TEXT("Amount 50"), Int(*T.Result, TEXT("amount")) == 50);
	T.Execute(TEXT("{\"do\":\"effect_advance\"}"), 3500);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"speed\"}"), 3500);
	TestTrue(TEXT("Amount 100"), Int(*T.Result, TEXT("amount")) == 100);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsBoundary, TEXT("UnrealExtendedSQLGameplay.Effects.Boundary"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsBoundary::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"player\",\"attributes\":{\"max_health\":{\"amount\":100},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\"},\"ward\":{\"kind\":\"pool\",\"amount\":0},\"ammo\":{\"amount\":6,\"kind\":\"pool\",\"whole\":true},\"fame\":{\"amount\":10,\"writer\":\"domain_owned\",\"provider\":\"shop\"},\"speed\":{\"amount\":100}}}"));
	T.Execute(TEXT("{\"do\":\"effect_apply\",\"owner\":\"player\",\"effect\":\"wound\",\"seconds\":3,\"period\":1,\"on_tick\":[{\"attribute\":\"health\",\"amount\":-10}]}"));
	T.Execute(TEXT("{\"do\":\"effect_apply\",\"owner\":\"player\",\"effect\":\"wound\",\"seconds\":3,\"period\":1,\"on_tick\":[{\"attribute\":\"health\",\"amount\":-10}],\"final_tick\":\"tick_first\"}"));
	T.Execute(TEXT("{\"do\":\"effect_advance\"}"), 2999);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"health\"}"), 2999);
	TestTrue(TEXT("Amount 60"), Int(*T.Result, TEXT("amount")) == 60);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"effect_advance\"}"), 3000);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"health\"}"), 3000);
	TestTrue(TEXT("Amount 50"), Int(*T.Result, TEXT("amount")) == 50);
	T.Execute(TEXT("{\"do\":\"effect_advance\"}"), 4000);
	T.Execute(TEXT("{\"do\":\"effect_find\",\"owner\":\"player\"}"), 4000);
	TestTrue(TEXT("Both retired"), Int(*T.Result,TEXT("count"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsOverlap, TEXT("UnrealExtendedSQLGameplay.Effects.Overlap"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsOverlap::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"player\",\"attributes\":{\"max_health\":{\"amount\":100},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\"},\"ward\":{\"kind\":\"pool\",\"amount\":0},\"ammo\":{\"amount\":6,\"kind\":\"pool\",\"whole\":true},\"fame\":{\"amount\":10,\"writer\":\"domain_owned\",\"provider\":\"shop\"},\"speed\":{\"amount\":100}}}"));
	T.Execute(TEXT("{\"do\":\"effect_apply\",\"owner\":\"player\",\"effect\":\"wound\",\"seconds\":3,\"period\":1,\"on_tick\":[{\"attribute\":\"health\",\"amount\":-10}]}"));
	T.Execute(TEXT("{\"do\":\"effect_stop\",\"owner\":\"player\",\"handle\":\"effect_1\",\"revision\":1}"), 500);
	T.Execute(TEXT("{\"do\":\"effect_stop\",\"owner\":\"player\",\"handle\":\"effect_1\",\"revision\":2,\"reason\":\"stun\"}"), 1000);
	T.Execute(TEXT("{\"do\":\"effect_keep\",\"owner\":\"player\",\"handle\":\"effect_1\",\"revision\":3}"), 2000);
	T.Execute(TEXT("{\"do\":\"effect_keep\",\"owner\":\"player\",\"handle\":\"effect_1\",\"revision\":4,\"reason\":\"stun\"}"), 3000);
	T.Execute(TEXT("{\"do\":\"effect_advance\"}"), 3499);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"health\"}"), 3499);
	TestTrue(TEXT("Amount 100"), Int(*T.Result, TEXT("amount")) == 100);
	T.Execute(TEXT("{\"do\":\"effect_advance\"}"), 3500);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"health\"}"), 3500);
	TestTrue(TEXT("Amount 90"), Int(*T.Result, TEXT("amount")) == 90);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsGuardsAndPrice, TEXT("UnrealExtendedSQLGameplay.Effects.GuardsAndPrice"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsGuardsAndPrice::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"player\",\"attributes\":{\"max_health\":{\"amount\":100},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\"},\"ward\":{\"kind\":\"pool\",\"amount\":0},\"ammo\":{\"amount\":6,\"kind\":\"pool\",\"whole\":true},\"fame\":{\"amount\":10,\"writer\":\"domain_owned\",\"provider\":\"shop\"},\"speed\":{\"amount\":100}}}"));
	T.Execute(TEXT("{\"do\":\"effect_apply\",\"owner\":\"player\",\"effect\":\"armor\",\"lifetime\":\"endless\",\"alters\":[{\"attribute\":\"health\",\"times\":0.5,\"plus\":{\"attribute\":\"pierce\",\"of\":\"striker\"}},{\"attribute\":\"health\",\"plus\":-10}]}"));
	T.Execute(TEXT("{\"do\":\"effect_hit\",\"owner\":\"player\",\"attribute\":\"health\",\"op\":\"multiply\",\"amount\":0.5}"));
	TestTrue(TEXT("Amount 60"), Int(*T.Result, TEXT("amount")) == 60);
	T.Execute(TEXT("{\"do\":\"effect_hit\",\"owner\":\"player\",\"attribute\":\"health\",\"op\":\"multiply\",\"amount\":0.5}"));
	TestTrue(TEXT("Amount 40"), Int(*T.Result, TEXT("amount")) == 40);
	T.Execute(TEXT("{\"do\":\"effect_use\",\"owner\":\"player\",\"use\":\"dash\",\"cooldown_ms\":1000,\"costs\":[{\"attribute\":\"ammo\",\"amount\":4}]}"));
	T.Execute(TEXT("{\"do\":\"effect_use\",\"owner\":\"player\",\"use\":\"dash\",\"cooldown_ms\":1000,\"costs\":[{\"attribute\":\"ammo\",\"amount\":4}]}"), 1, TEXT("alice"), TEXT("resting"));
	T.Execute(TEXT("{\"do\":\"effect_use\",\"owner\":\"player\",\"use\":\"dash\",\"cooldown_ms\":1000,\"costs\":[{\"attribute\":\"ammo\",\"amount\":4}]}"), 1000, TEXT("alice"), TEXT("too_expensive"));
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"ammo\"}"), 1000);
	TestTrue(TEXT("Amount 2"), Int(*T.Result, TEXT("amount")) == 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsParked, TEXT("UnrealExtendedSQLGameplay.Effects.Parked"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsParked::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"player\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"maximum\":100,\"amount\":100}}}"));
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"ready\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"maximum\":100,\"amount\":100}}}"));
	T.Execute(TEXT("{\"do\":\"effect_apply\",\"owner\":\"player\",\"effect\":\"hurt\",\"seconds\":4,\"period\":1,\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"given\":\"change\"}}]}"));
	T.Execute(TEXT("{\"do\":\"effect_apply\",\"owner\":\"ready\",\"effect\":\"hurt\",\"seconds\":4,\"period\":1,\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"given\":\"change\"}}],\"inputs\":{\"change\":-2}}"));
	T.Execute(TEXT("{\"do\":\"effect_advance\",\"limit\":1}"), 1000);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"ready\",\"attribute\":\"health\"}"), 1000);
	TestTrue(TEXT("Ready member runs"), Int(*T.Result,TEXT("amount"))==98);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"health\"}"), 1000);
	TestTrue(TEXT("Missing capture parked"), Int(*T.Result,TEXT("amount"))==100);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"effect_amend\",\"handle\":\"effect_1\",\"owner\":\"player\",\"revision\":3,\"inputs\":{\"change\":-7}}"), 1000, TEXT("alice"), TEXT("changed_already"));
	T.Execute(TEXT("{\"do\":\"effect_amend\",\"handle\":\"effect_1\",\"owner\":\"player\",\"revision\":1,\"inputs\":{\"change\":-7}}"), 1000);
	T.Execute(TEXT("{\"do\":\"effect_advance\",\"limit\":1}"), 1000);
	T.Execute(TEXT("{\"do\":\"effect_advance\",\"limit\":1}"), 1000);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"health\"}"), 1000);
	TestTrue(TEXT("Consumed once"), Int(*T.Result,TEXT("amount"))==93);
	T.Execute(TEXT("{\"do\":\"attribute_remove\",\"owner\":\"player\"}"), 1000, TEXT("alice"), TEXT("active_effects"));
	T.Execute(TEXT("{\"do\":\"effect_retire\",\"owner\":\"player\",\"generation\":1}"), 1000);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"player\",\"attribute\":\"health\"}"), 1000, TEXT("alice"), TEXT("owner_missing"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsRetirement, TEXT("UnrealExtendedSQLGameplay.Effects.Retirement"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsRetirement::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	if (OwnerOf(TEXT("item_give")).IsEmpty()) { AddInfo(TEXT("Requires Items.")); return true; }
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"alice\",\"attributes\":{\"strength\":{\"amount\":10}}}"));
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"bag\"}"));
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"gear\",\"role\":\"gear\"}"));
	T.Execute(TEXT("{\"do\":\"effect_define\",\"effect\":\"power\",\"lifetime\":\"endless\",\"stacking\":{\"by\":\"source\"},\"while_active\":[{\"attribute\":\"strength\",\"amount\":2}]}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"ring\",\"gives\":[{\"as\":\"bonus\",\"effect\":\"power\",\"in\":[\"gear\"]}]}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"ring\",\"to\":\"gear\",\"stack\":\"first\"}"));
	T.Execute(TEXT("{\"do\":\"effect_use\",\"owner\":\"alice\",\"use\":\"dash\",\"cooldown_ms\":1000}"));
	T.Execute(TEXT("{\"do\":\"effect_use\",\"owner\":\"alice\",\"use\":\"dash\",\"cooldown_ms\":1000}"), 1, TEXT("alice"), TEXT("resting"));
	T.Execute(TEXT("{\"do\":\"effect_retire\",\"owner\":\"alice\",\"generation\":1}"), 1, TEXT("alice"), TEXT("active_item_grants"));
	T.Execute(TEXT("{\"do\":\"effect_remove\",\"owner\":\"alice\",\"handle\":\"effect_1\",\"revision\":1}"), 1, TEXT("alice"), TEXT("active_item_grants"));
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"strength\"}"), 1);
	TestTrue(TEXT("Rejected retirement preserves active equipment"), Int(*T.Result,TEXT("amount"))==12);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"item_move\",\"from\":\"gear\",\"to\":\"bag\",\"stack\":\"first\"}"), 1);
	T.Execute(TEXT("{\"do\":\"effect_retire\",\"owner\":\"alice\",\"generation\":1}"), 1);
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"alice\",\"attributes\":{\"strength\":{\"amount\":10}}}"), 2);
	T.Execute(TEXT("{\"do\":\"effect_use\",\"owner\":\"alice\",\"use\":\"dash\",\"cooldown_ms\":1000,\"generation\":1}"), 2, TEXT("alice"), TEXT("stale_owner"));
	T.Execute(TEXT("{\"do\":\"effect_use\",\"owner\":\"alice\",\"use\":\"dash\",\"cooldown_ms\":1000,\"generation\":2}"), 2);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"strength\"}"), 2);
	TestTrue(TEXT("New owner has no old bonuses"), Int(*T.Result,TEXT("amount"))==10);
	T.Execute(TEXT("{\"do\":\"item_move\",\"from\":\"bag\",\"to\":\"gear\",\"stack\":\"first\"}"), 2);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"strength\"}"), 2);
	TestTrue(TEXT("New generation can equip again"), Int(*T.Result,TEXT("amount"))==12);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsExpiryBeforeCapture, TEXT("UnrealExtendedSQLGameplay.Effects.ExpiryBeforeCapture"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsExpiryBeforeCapture::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100}}}"));
	T.Execute(TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"effect\":\"stun\",\"duration_ms\":100,\"labels\":[\"stunned\"]}"));
	T.Execute(TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"effect\":\"wound\",\"duration_ms\":200,\"period_ms\":100,\"needs\":{\"to_work\":{\"not\":{\"label\":\"stunned\"}}},\"on_tick\":[{\"attribute\":\"health\",\"amount\":-5}]}"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"effect_advance\"}"), 100);
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 100);
	TestTrue(TEXT("Expired stun no longer suppresses the boundary tick"),Int(*T.Result,TEXT("amount"))==95);
	return true;
}
#endif
