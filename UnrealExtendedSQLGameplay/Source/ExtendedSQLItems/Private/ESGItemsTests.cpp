// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsConservation, TEXT("UnrealExtendedSQLGameplay.Items.Conservation"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsConservation::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":10,\"weight\":1}"));
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"bag\",\"slots\":4}"));
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"chest\",\"slots\":1}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"ore\",\"to\":\"bag\",\"stack\":\"iron\",\"count\":5,\"cost\":5,\"slot\":0}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"ore\",\"to\":\"bag\",\"stack\":\"silver\",\"count\":5,\"cost\":45,\"slot\":1}"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"stack\":\"iron\",\"from\":\"bag\",\"to\":\"chest\",\"count\":true}"), 0, TEXT("alice"), TEXT("not_free"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"moves\":[{\"do\":\"item_move\",\"stack\":\"iron\",\"from\":\"bag\",\"to\":\"chest\"},{\"do\":\"item_move\",\"stack\":\"silver\",\"from\":\"bag\",\"to\":\"chest\"}]}"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"item_count\",\"from\":\"chest\"}"));
	TestTrue(TEXT("One slot"), Int(*T.Result,TEXT("count"))==10 && Int(*T.Result,TEXT("weight"))==10);
	const auto& Stacks = Ensure(Ensure(*T.State,TEXT("items")),TEXT("stacks"));
	TestTrue(TEXT("Merged cost"), Stacks.Values.Num()==1 && Obj(Stacks,TEXT("iron")) && Int(*Obj(Stacks,TEXT("iron")),TEXT("cost"))==50);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsCustody, TEXT("UnrealExtendedSQLGameplay.Items.Custody"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsCustody::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":10,\"weight\":1}"));
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"bag\",\"slots\":4}"));
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"chest\",\"slots\":1}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"ore\",\"to\":\"bag\",\"stack\":\"iron\",\"count\":8,\"cost\":5}"));
	T.Execute(TEXT("{\"do\":\"item_container_set\",\"owner\":\"alice\",\"container\":\"bag\",\"slots\":4,\"max_weight\":1}"), 0, TEXT("alice"), TEXT("too_heavy"));
	T.Execute(TEXT("{\"do\":\"item_hold\",\"stacks\":[\"iron\"],\"hold\":\"work\"}"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"stack\":\"iron\",\"from\":\"bag\",\"to\":\"chest\",\"count\":1}"), 0, TEXT("alice"), TEXT("not_free"));
	T.Execute(TEXT("{\"do\":\"item_container_remove\",\"container\":\"bag\"}"), 0, TEXT("alice"), TEXT("not_empty"));
	T.Execute(TEXT("{\"do\":\"item_release\",\"hold\":\"work\",\"generation\":2}"), 0, TEXT("alice"), TEXT("wrong_hold"));
	T.Execute(TEXT("{\"do\":\"item_release\",\"hold\":\"work\",\"generation\":1}"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"stack\":\"iron\",\"from\":\"bag\",\"to\":\"chest\",\"count\":2}"));
	T.Execute(TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}"));
	TestTrue(TEXT("Ordinary split"), Int(*T.Result,TEXT("count"))==6);
	T.Execute(TEXT("{\"do\":\"item_job_start\",\"job\":\"smith\",\"duration\":500,\"stacks\":[\"iron\"],\"output\":{\"item\":\"ore\",\"to\":\"bag\",\"count\":3}}"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"stack\":\"iron\",\"from\":\"bag\",\"to\":\"chest\"}"), 100, TEXT("alice"), TEXT("not_free"));
	T.Execute(TEXT("{\"do\":\"item_job_complete\",\"job\":\"smith\"}"), 500);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"item_job_collect\",\"job\":\"smith\"}"), 600);
	T.Execute(TEXT("{\"do\":\"item_job_collect\",\"job\":\"smith\"}"), 610, TEXT("alice"), TEXT("not_ready"));
	T.Execute(TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}"), 620);
	TestTrue(TEXT("One delivery"), Int(*T.Result,TEXT("count"))==3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsAlternativesAndExpiry, TEXT("UnrealExtendedSQLGameplay.Items.AlternativesAndExpiry"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsAlternativesAndExpiry::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"bag\",\"slots\":4}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"red\"}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"blue\"}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"red\",\"to\":\"bag\"}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"blue\",\"to\":\"bag\"}"));
	T.Execute(TEXT("{\"do\":\"item_take\",\"from\":\"bag\",\"price\":[{\"item\":\"red\",\"count\":1},{\"any\":[\"red\",\"blue\"],\"count\":1}]}"));
	T.Execute(TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}"));
	TestTrue(TEXT("Whole price"), Int(*T.Result,TEXT("count"))==0);
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"egg\",\"lasts\":100,\"turns_into\":\"red\",\"max_stack\":2}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"egg\",\"count\":2,\"to\":\"bag\",\"stack\":\"pair\"}"));
	T.Execute(TEXT("{\"do\":\"item_expire\",\"stack\":\"pair\"}"), 100);
	T.Execute(TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"red\"}"), 100);
	TestTrue(TEXT("Two singles"), Int(*T.Result,TEXT("count"))==2 && Ensure(Ensure(*T.State,TEXT("items")),TEXT("stacks")).Values.Num()==2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsAttempts, TEXT("UnrealExtendedSQLGameplay.Items.Attempts"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsAttempts::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"bag\",\"slots\":8}"));
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"chest\",\"slots\":8}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"part\"}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":4,\"weight\":1}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"to\":\"bag\",\"item\":\"part\",\"stack\":\"part\",\"slot\":0}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"to\":\"bag\",\"item\":\"ore\",\"count\":3}"));
	T.Execute(TEXT("{\"do\":\"item_attempt_start\",\"stack\":\"part\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\",\"count\":1},\"attempt\":\"upgrade\",\"deadline\":1000}"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"from\":\"bag\",\"to\":\"bag\",\"stack\":\"part\",\"slot\":2}"));
	T.Execute(TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"upgrade\",\"score\":1,\"draw\":0.3}"));
	TestTrue(TEXT("Attempt success"), Str(*T.Result,TEXT("status"))==TEXT("success"));
	T.Execute(TEXT("{\"do\":\"item_attempt_start\",\"stack\":\"part\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\",\"count\":1},\"attempt\":\"lost\",\"deadline\":1000}"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"from\":\"bag\",\"to\":\"chest\",\"stack\":\"part\",\"slot\":2}"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"from\":\"chest\",\"to\":\"bag\",\"stack\":\"part\",\"slot\":2}"));
	T.Execute(TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"lost\",\"score\":1,\"draw\":0.3}"));
	TestTrue(TEXT("Attempt forfeited"), Str(*T.Result,TEXT("status"))==TEXT("forfeited"));
	T.Execute(TEXT("{\"do\":\"item_attempt_start\",\"stack\":\"part\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\",\"count\":1},\"attempt\":\"network\",\"deadline\":1000}"));
	T.Execute(TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"network\",\"disconnect\":true}"));
	TestTrue(TEXT("Attempt refund_due"), Str(*T.Result,TEXT("status"))==TEXT("refund_due"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"network\",\"to\":\"bag\"}"));
	TestTrue(TEXT("Attempt refunded"), Str(*T.Result,TEXT("status"))==TEXT("refunded"));
	T.Execute(TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"network\",\"to\":\"bag\"}"), 0, TEXT("alice"), TEXT("settled"));
	T.Execute(TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"ore\"}"));
	TestTrue(TEXT("Refund once"), Int(*T.Result,TEXT("count"))==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsNesting, TEXT("UnrealExtendedSQLGameplay.Items.Nesting"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsNesting::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"bag\",\"slots\":8}"));
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"owner\":\"alice\",\"container\":\"chest\",\"slots\":8}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"part\"}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":4,\"weight\":1}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"to\":\"bag\",\"item\":\"part\",\"stack\":\"part\",\"slot\":0}"));
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"container\":\"inner\",\"parent\":\"part\"}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"to\":\"inner\",\"item\":\"ore\",\"count\":3,\"stack\":\"metal\"}"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"from\":\"bag\",\"to\":\"inner\",\"stack\":\"part\",\"slot\":2}"), 0, TEXT("alice"), TEXT("moving_interior"));
	T.Execute(TEXT("{\"do\":\"item_hold\",\"hold\":\"job\",\"stacks\":[\"metal\"]}"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"from\":\"bag\",\"to\":\"chest\",\"stack\":\"part\",\"slot\":2}"), 0, TEXT("alice"), TEXT("not_free"));
	T.Execute(TEXT("{\"do\":\"item_container_set\",\"container\":\"bag\",\"max_weight\":1}"), 0, TEXT("alice"), TEXT("too_heavy"));
	T.Execute(TEXT("{\"do\":\"item_container_set\",\"container\":\"bag\",\"max_weight\":true}"), 0, TEXT("alice"), TEXT("invalid_limit"));
	T.Execute(TEXT("{\"do\":\"item_take\",\"from\":\"bag\",\"item\":\"ore\"}"), 0, TEXT("alice"), TEXT("missing"));
	T.Execute(TEXT("{\"do\":\"item_weight\",\"from\":\"bag\"}"));
	TestTrue(TEXT("Nested weight counted once"), Int(*T.Result,TEXT("value"))==3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsConsume, TEXT("UnrealExtendedSQLGameplay.Items.Consume"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsConsume::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	if (OwnerOf(TEXT("effect_apply")).IsEmpty()) { AddInfo(TEXT("Requires Effects.")); return true; }
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\"}"));
	T.Execute(TEXT("{\"do\":\"attribute_add\",\"owner\":\"alice\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":10,\"maximum\":100}}}"));
	T.Execute(TEXT("{\"do\":\"effect_define\",\"effect\":\"heal\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"given\":\"power\"}}]}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"tonic\",\"max_stack\":5,\"use\":[{\"do\":\"effect_apply\",\"effect\":\"heal\",\"inputs\":{\"power\":25}}]}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"to\":\"bag\",\"item\":\"tonic\",\"stack\":\"bottle\",\"count\":2}"));
	T.Execute(TEXT("{\"do\":\"item_use\",\"stack\":\"bottle\",\"from\":\"bag\",\"revision\":1}"));
	T.Execute(TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"health\"}"));
	TestTrue(TEXT("Instant healing received by item owner"), Int(*T.Result,TEXT("amount"))==35);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"item_use\",\"stack\":\"bottle\",\"from\":\"bag\",\"revision\":1}"), 0, TEXT("alice"), TEXT("moved_on"));
	T.Execute(TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"tonic\"}"));
	TestTrue(TEXT("Single dose consumed"), Int(*T.Result,TEXT("count"))==1);
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"expired\",\"max_stack\":5,\"use\":[{\"do\":\"effect_apply\",\"effect\":\"heal\"}]}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"to\":\"bag\",\"item\":\"expired\",\"stack\":\"bad\",\"count\":1}"));
	T.Execute(TEXT("{\"do\":\"item_use\",\"stack\":\"bad\",\"from\":\"bag\",\"revision\":1}"), 0, TEXT("alice"), TEXT("missing_number"));
	T.Execute(TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"expired\"}"));
	TestTrue(TEXT("Failed dose rolls back consumption"), Int(*T.Result,TEXT("count"))==1);
	T.Execute(TEXT("{\"do\":\"effect_find\",\"owner\":\"alice\"}"));
	TestTrue(TEXT("No persistent grant"), Int(*T.Result,TEXT("count"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsSpatial, TEXT("UnrealExtendedSQLGameplay.Items.Spatial"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsSpatial::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":6,\"columns\":3}"));
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"container\":\"ground\",\"owner\":\"alice\",\"slots\":6,\"columns\":3,\"joins\":false}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"bow\",\"width\":2,\"rotate\":true}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"gem\",\"width\":1,\"rotate\":true}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"stack\":\"weapon\",\"item\":\"bow\",\"to\":\"bag\",\"slot\":2,\"turn\":true}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"stack\":\"gem_a\",\"item\":\"gem\",\"to\":\"bag\",\"slot\":0,\"turn\":false}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"stack\":\"gem_b\",\"item\":\"gem\",\"to\":\"bag\",\"slot\":5,\"turn\":false}"), 0, TEXT("alice"), TEXT("no_room"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"stack\":\"weapon\",\"from\":\"bag\",\"to\":\"ground\",\"slot\":2}"), 0, TEXT("alice"), TEXT("no_room"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"stack\":\"weapon\",\"from\":\"bag\",\"to\":\"ground\",\"slot\":3}"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"item_inspect\",\"stack\":\"weapon\"}"));
	TestTrue(TEXT("Surviving placed identity"), Str(*T.Result,TEXT("container"))==TEXT("ground") && Int(*T.Result,TEXT("birth"))==1 && Int(*T.Result,TEXT("slot"))==3);
	T.Execute(TEXT("{\"do\":\"item_move\",\"stack\":\"weapon\",\"from\":\"ground\",\"to\":\"bag\",\"slot\":1,\"revision\":2}"));
	T.Execute(TEXT("{\"do\":\"item_inspect\",\"stack\":\"weapon\"}"));
	TestTrue(TEXT("Pickup keeps original identity"), Int(*T.Result,TEXT("birth"))==1 && Int(*T.Result,TEXT("revision"))==3);
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"container\":\"sockets\",\"parent\":\"weapon\"}"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"stack\":\"weapon\",\"from\":\"bag\",\"to\":\"sockets\",\"slot\":3}"), 0, TEXT("alice"), TEXT("moving_interior"));
	T.Execute(TEXT("{\"do\":\"item_move\",\"stack\":\"gem_a\",\"from\":\"bag\",\"to\":\"sockets\"}"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsReservePrefix, TEXT("UnrealExtendedSQLGameplay.Items.ReservePrefix"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsReservePrefix::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":6,\"columns\":3}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":10}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"stack\":\"ore_lot\",\"item\":\"ore\",\"to\":\"bag\",\"count\":5,\"cost\":7,\"state\":{\"grade\":\"silver\"}}"));
	T.Execute(TEXT("{\"do\":\"item_hold\",\"hold\":\"worker\",\"stacks\":[{\"stack\":\"ore_lot\",\"count\":2,\"revision\":1}],\"until\":100}"));
	T.Execute(TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"ore\"}"));
	TestTrue(TEXT("Physical isolation"), Int(*T.Result,TEXT("reserved"))==2 && Int(*T.Result,TEXT("available"))==3);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"item_take\",\"roots\":[\"bag\",\"bag\"],\"price\":[{\"item\":\"ore\",\"count\":4,\"state\":{\"grade\":\"silver\"}}]}"), 50, TEXT("alice"), TEXT("missing"));
	T.Execute(TEXT("{\"do\":\"item_hold_expire\",\"hold\":\"worker\",\"generation\":1}"), 99, TEXT("alice"), TEXT("wrong_hold"));
	T.Execute(TEXT("{\"do\":\"item_hold_expire\",\"hold\":\"worker\",\"generation\":1}"), 100);
	T.Execute(TEXT("{\"do\":\"item_take\",\"roots\":[\"bag\",\"bag\"],\"price\":[{\"item\":\"ore\",\"count\":4,\"state\":{\"grade\":\"copper\"}}]}"), 101, TEXT("alice"), TEXT("missing"));
	T.Execute(TEXT("{\"do\":\"item_take\",\"roots\":[\"bag\",\"bag\"],\"price\":[{\"item\":\"ore\",\"count\":4,\"state\":{\"grade\":\"silver\"}}]}"), 102);
	T.Execute(TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"ore\"}"), 103);
	TestTrue(TEXT("One stack survives"), Int(*T.Result,TEXT("count"))==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsGrid200, TEXT("UnrealExtendedSQLGameplay.Items.Grid200"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsGrid200::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":200,\"columns\":10}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"pearl\"}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"pearl\",\"count\":200,\"to\":\"bag\"}"));
	T.Execute(TEXT("{\"do\":\"item_tidy\",\"container\":\"bag\",\"sort\":\"quality\"}"));
	TSet<int64> Slots;
	const auto& Stacks = Ensure(Ensure(*T.State,TEXT("items")),TEXT("stacks"));
	for (const auto& Row : Stacks.Values) Slots.Add(Int(*Row.Value->AsObject(),TEXT("slot"),-1));
	TestTrue(TEXT("No overlaps"), Slots.Num()==200 && !Slots.Contains(-1));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"pearl\",\"to\":\"bag\"}"), 0, TEXT("alice"), TEXT("no_room"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsIdentityUpgrade, TEXT("UnrealExtendedSQLGameplay.Items.IdentityUpgrade"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsIdentityUpgrade::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":3}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"sword\"}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"crystal\"}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"sword\",\"stack\":\"blade\",\"to\":\"bag\",\"state\":{\"maker\":\"smith\"},\"quality\":1,\"cost\":202}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"crystal\",\"stack\":\"gem\",\"to\":\"bag\"}"));
	T.Execute(TEXT("{\"do\":\"item_job_start\",\"job\":\"polish\",\"duration\":10,\"stacks\":[\"gem\"],\"upgrade\":{\"stack\":\"blade\",\"revision\":1,\"quality\":2}}"));
	T.Execute(TEXT("{\"do\":\"item_take\",\"from\":\"bag\",\"stack\":\"blade\"}"), 5, TEXT("alice"), TEXT("missing"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"item_job_complete\",\"job\":\"polish\"}"), 10);
	T.Execute(TEXT("{\"do\":\"item_inspect\",\"stack\":\"blade\"}"), 11);
	TestTrue(TEXT("Identity, provenance and value survive"), Int(*T.Result,TEXT("birth"))==1 && Int(*T.Result,TEXT("quality"))==2 && Int(*T.Result,TEXT("cost"))==202 && Str(Ensure(*T.Result,TEXT("state")),TEXT("maker"))==TEXT("smith"));
	T.Execute(TEXT("{\"do\":\"item_inspect\",\"stack\":\"gem\"}"), 12, TEXT("alice"), TEXT("missing"));
	T.Execute(TEXT("{\"do\":\"item_job_collect\",\"job\":\"polish\"}"), 13, TEXT("alice"), TEXT("not_ready"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsStorage2000, TEXT("UnrealExtendedSQLGameplay.Items.Storage2000"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsStorage2000::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"item_container_add\",\"container\":\"bank\",\"owner\":\"alice\"}"));
	T.Execute(TEXT("{\"do\":\"item_define\",\"item\":\"scroll\"}"));
	T.Execute(TEXT("{\"do\":\"item_give\",\"item\":\"scroll\",\"to\":\"bank\",\"count\":2000}"));
	T.Execute(TEXT("{\"do\":\"item_take\",\"item\":\"scroll\",\"from\":\"bank\",\"count\":1999}"));
	T.Execute(TEXT("{\"do\":\"item_count\",\"item\":\"scroll\",\"from\":\"bank\"}"));
	TestTrue(TEXT("Single demand consumes a large storage room"), Int(*T.Result,TEXT("count"))==1);
	return true;
}
#endif
