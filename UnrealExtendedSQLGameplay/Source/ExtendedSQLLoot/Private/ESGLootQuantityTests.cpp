// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootTestKit.h"
#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootTypedCount, "UnrealExtendedSQLGameplay.Loot.TypedCount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootTypedCount::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	if (!ESG::IsFeatureLoaded(TEXT("items"))) { AddInfo(TEXT("Requires Items.")); return true; }
	T.Execute(TEXT(R"({"do":[{"do":"item_define","item":"gold","max_stack":1000},{"do":"item_container_add","container":"bag","owner":"alice","slots":9}]})"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"sure","seed":42,"entries":[
		{"id":"gold","chance":1,"actions":[{"do":"item_give","item":"gold","to":"bag","count":{"roll":[5,5]}}]}]})"));
	T.Expect(TEXT("The count of the item is the quantity"),TEXT("gold*5"));
	TestEqual(TEXT("A certain number needs no draw"),ESG::Int(*T.Result,TEXT("draws")),int64(0));
	TestEqual(TEXT("Five arrive"),T.Items(TEXT("gold")),int64(5));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"many","seed":42,"amount_multiplier":3,"entries":[
		{"id":"gold","chance":1,"actions":[{"do":"item_give","item":"gold","to":"bag","count":{"roll":[7,7]}}]}]})"));
	TestEqual(TEXT("The multiplier reaches it"),T.Items(TEXT("gold")),int64(26));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"range","seed":42,"entries":[
		{"id":"gold","chance":1,"actions":[{"do":"item_give","item":"gold","to":"bag","count":{"roll":[5,9]}}]}]})"));
	const auto& Award = *ESG::Arr(*T.Result,TEXT("options"))[0]->AsObject();
	const int64 Rolled = ESG::Int(Award,TEXT("count"));
	TestTrue(TEXT("One draw inside the range"),Rolled >= 5 && Rolled <= 9 && ESG::Int(*T.Result,TEXT("draws")) == 1);
	TestEqual(TEXT("The bag has what the receipt says"),T.Items(TEXT("gold")),26 + Rolled);
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"trimmed","seed":42,"most_value":3,"entries":[
		{"id":"gold","chance":1,"value":1,"divisible":true,"actions":[{"do":"item_give","item":"gold","to":"bag","count":8}]}]})"));
	T.Expect(TEXT("A budget trims it"),TEXT("gold*3"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootBundleQuantity, "UnrealExtendedSQLGameplay.Loot.BundleQuantity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootBundleQuantity::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	if (!ESG::IsFeatureLoaded(TEXT("items"))) { AddInfo(TEXT("Requires Items.")); return true; }
	T.Execute(TEXT(R"({"do":[{"do":"item_define","item":"sword","max_stack":1},{"do":"item_define","item":"arrow","max_stack":100},
		{"do":"item_container_add","container":"bag","owner":"alice","slots":9}]})"));
	const FString Kit = TEXT(R"("actions":[{"do":"item_give","item":"sword","to":"bag","count":1},{"do":"item_give","item":"arrow","to":"bag","count":20}])");
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"two","seed":42,"entries":[{"id":"kit","chance":1,"count":2,)") + Kit + TEXT("}]}"));
	TestEqual(TEXT("Two kits have two swords"),T.Items(TEXT("sword")),int64(2));
	TestEqual(TEXT("and forty arrows"),T.Items(TEXT("arrow")),int64(40));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"three","seed":42,"amount_multiplier":3,"entries":[{"id":"kit","chance":1,)") + Kit + TEXT("}]}"));
	T.Expect(TEXT("The multiplier counts kits"),TEXT("kit*3"));
	TestEqual(TEXT("Three more swords"),T.Items(TEXT("sword")),int64(5));
	TestEqual(TEXT("Sixty more arrows"),T.Items(TEXT("arrow")),int64(100));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootFactQuantity, "UnrealExtendedSQLGameplay.Loot.FactQuantity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootFactQuantity::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"purse","seed":42,"entries":[
		{"id":"coins","chance":1,"count":5,"actions":[{"do":"rule_change","key":"coins","amount":1,"use_count":true}]},
		{"id":"tribute","chance":1,"count":4,"actions":[{"do":"rule_change","key":"silver","amount":3}]},
		{"id":"fame","chance":1,"count":4,"actions":[{"do":"rule_change","key":"fame","amount":3,"use_count":false}]}]})"));
	TestEqual(TEXT("Five coins"),T.Fact(TEXT("coins")),int64(5));
	TestEqual(TEXT("Four times three"),T.Fact(TEXT("silver")),int64(12));
	TestEqual(TEXT("A step can stay out of the quantity"),T.Fact(TEXT("fame")),int64(3));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"sack","seed":42,"entries":[
		{"id":"sack","chance":1,"count":6,"actions":[{"do":"rule_emit","event":"sack_dropped","weight":2,"use_count":"weight"}]}]})"));
	const auto* Rules = ESG::Obj(*T.State,TEXT("rules"));
	const auto* History = Rules ? ESG::Obj(*Rules,TEXT("history")) : nullptr;
	bool bFound = false;
	if (History) for (const auto& Pair : History->Values)
	{
		const auto& E = *Pair.Value->AsObject();
		bFound |= ESG::Str(E,TEXT("event")) == TEXT("sack_dropped") && ESG::Int(E,TEXT("weight")) == 12 && !E.HasField(TEXT("use_count"));
	}
	TestTrue(TEXT("The step names the number that grows"),bFound);
	// Units of a limit are the units that arrive.
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"rest","seed":42,"entries":[
		{"id":"ore","chance":1,"count":5,"divisible":true,"scope":"world","limit_by":"units","most_times":3,"actions":[{"do":"rule_change","key":"ore","amount":1}]}]})"));
	TestEqual(TEXT("Three were left"),T.Fact(TEXT("ore")),int64(3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootBranchReward, "UnrealExtendedSQLGameplay.Loot.BranchReward",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootBranchReward::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	const FString Gift = TEXT(R"("seed":42,"entries":[{"id":"gift","chance":1,"count":2,"actions":[
		{"when":{"ask":"rule_read","key":"knight","is":1},
		 "then":[{"do":"rule_change","key":"honour","amount":1}],
		 "else":[{"do":"rule_change","key":"coins","amount":10}]}]}]})");
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"first",)") + Gift);
	TestEqual(TEXT("The other answer pays"),T.Fact(TEXT("coins")),int64(20));
	T.Execute(TEXT(R"({"do":"rule_fact","key":"knight","value":1})"));
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"second",)") + Gift);
	TestEqual(TEXT("The first answer pays"),T.Fact(TEXT("honour")),int64(2));
	TestEqual(TEXT("and only that"),T.Fact(TEXT("coins")),int64(20));
	return true;
}
#endif
