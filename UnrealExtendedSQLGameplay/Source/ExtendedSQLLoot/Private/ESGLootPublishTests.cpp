// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootTestKit.h"
#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootPublishChecks, "UnrealExtendedSQLGameplay.Loot.PublishChecks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootPublishChecks::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	const FString Pay = TEXT(R"("actions":[{"do":"rule_change","key":"a","amount":1}])");
	struct FCase { const TCHAR* Reason; const TCHAR* Path; FString Table; };
	const FCase Cases[] = {
		{TEXT("too_many_guarantees"),TEXT("t.picks"),TEXT(R"({"picks":1,"entries":[{"id":"a","weight":1,"help_after":3,)") + Pay + TEXT(R"(},{"id":"b","weight":1,"help_after":3,)") + Pay + TEXT("}]}")},
		{TEXT("impossible_guarantee"),TEXT("t"),TEXT(R"({"most_value":5,"entries":[{"id":"a","chance":1,"mandatory":true,"value":10,)") + Pay + TEXT("}]}")},
		{TEXT("impossible_guarantee"),TEXT("t at level 4"),TEXT(R"({"most_value":9,"by_level":{"4":{"most_value":7}},"entries":[{"id":"a","chance":1,"mandatory":true,"count":2,"value":4,)") + Pay + TEXT("}]}")},
		{TEXT("invalid_quality"),TEXT("t.entries.a"),TEXT(R"({"qualities":{"1":1},"entries":[{"id":"a","chance":1,"quality_min":3,"quality_max":4,)") + Pay + TEXT("}]}")},
		{TEXT("missing_provider"),TEXT("t.entries.a"),TEXT(R"({"entries":[{"id":"a","chance":1,"actions":[{"do":"no_such_action"}]}]})")},
		{TEXT("unknown_argument_amuont"),TEXT("t.entries.a.actions[0].amuont"),TEXT(R"({"entries":[{"id":"a","chance":1,"actions":[{"do":"rule_change","key":"a","amuont":1}]}]})")},
		{TEXT("unknown_question"),TEXT("t.entries.a.only_when"),TEXT(R"({"entries":[{"id":"a","chance":1,"only_when":{"ask":"no_such_question"},)") + Pay + TEXT("}]}")},
		{TEXT("unknown_field"),TEXT("t.entries.a.most_time"),TEXT(R"({"entries":[{"id":"a","chance":1,"most_time":1,)") + Pay + TEXT("}]}")},
		{TEXT("invalid_affix"),TEXT("t.entries.a > rewards"),TEXT(R"({"entries":[{"id":"a","chance":1,"affixes":{"table":"rewards"},)") + Pay + TEXT("}]}")},
		{TEXT("short_affix_pool"),TEXT("t.entries.a > words"),TEXT(R"({"entries":[{"id":"a","chance":1,"affixes":{"table":"words","count":3},)") + Pay + TEXT("}]}")},
		{TEXT("invalid_child"),TEXT("t > t"),TEXT(R"({"entries":[{"id":"a","chance":1,"table":"t"}]})")},
		{TEXT("invalid_child"),TEXT("t > nowhere"),TEXT(R"({"entries":[{"id":"a","chance":1,"table":"nowhere"}]})")},
		{TEXT("conflicting_policy"),TEXT("rewards and t: world/ring"),TEXT(R"({"entries":[{"id":"ring","chance":1,"scope":"world","most_times":2,)") + Pay + TEXT("}]}")},
		{TEXT("invalid_level"),TEXT("t.entries.a.by_level.4"),TEXT(R"({"exact_tier":true,"entries":[{"id":"a","chance":1,"min":1,"max":2,"by_level":{"3":{"min":5,"max":9},"4":{"min":3}},)") + Pay + TEXT("}]}")},
		{TEXT("nested_roll"),TEXT("t.entries.a"),TEXT(R"({"entries":[{"id":"a","chance":1,"actions":[{"do":"custom_box","version":1,"key":"inner"}]}]})")},
		{TEXT("invalid_entry"),TEXT("t.entries.a"),TEXT(R"({"entries":[{"id":"a","chance":1,"actions":[{"when":{"ask":"rule_now"},"do":"rule_change"}]}]})")}};
	T.Execute(TEXT(R"({"do":[{"do":"rule_define","name":"custom_box","version":1,"params":{"key":"id"},"actions":[
			{"do":"loot_roll","roll":"$key","seed":3,"entries":[{"id":"x","chance":1,"actions":[]}]}]},
		{"do":"loot_publish","tables":{
			"rewards":{"entries":[{"id":"ring","chance":1,"scope":"world","most_times":1,"actions":[{"do":"rule_change","key":"ring","amount":1}]}]},
			"words":{"entries":[{"id":"bright","weight":1,"actions":[]},{"id":"bold","weight":1,"actions":[]}]}}}]})"));
	for (const auto& Case : Cases)
	{
		const FString Plan = FString::Printf(TEXT(R"("tables":{"t":%s}})"),*Case.Table);
		T.Execute(TEXT(R"({"do":"loot_check",)") + Plan);
		const auto& Problems = ESG::Arr(*T.Result,TEXT("problems"));
		if (!TestTrue(FString(Case.Reason) + TEXT(" is found"),Problems.Num() > 0 && !ESG::Bool(*T.Result,TEXT("value")))) continue;
		TestEqual(TEXT("Reason"),ESG::Str(*Problems[0]->AsObject(),TEXT("reason")),FString(Case.Reason));
		TestEqual(TEXT("Place"),ESG::Str(*Problems[0]->AsObject(),TEXT("path")),FString(Case.Path));
		T.Execute(TEXT(R"({"do":"loot_publish",)") + Plan,0,TEXT("alice"),Case.Reason);
	}
	TestTrue(TEXT("Nothing was installed"),T.Row(TEXT("catalog"),TEXT("rewards")) && !T.Row(TEXT("catalog"),TEXT("t")));
	// A table that is only wrong for exact tiers is found with the same question.
	T.Execute(TEXT(R"({"do":"loot_define","table":"exact","entries":[{"id":"a","chance":1,"min":1,"max":2,"by_level":{"3":{"min":5,"max":9},"4":{"min":3}},)") + Pay + TEXT("}]}"));
	T.Execute(TEXT(R"({"do":"loot_check","table":"exact"})"));
	TestTrue(TEXT("Legal while levels build on each other"),ESG::Bool(*T.Result,TEXT("value")));
	T.Execute(TEXT(R"({"do":"loot_check","table":"exact","exact_tier":true})"));
	TestFalse(TEXT("Illegal alone"),ESG::Bool(*T.Result,TEXT("value")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootPublishTogether, "UnrealExtendedSQLGameplay.Loot.PublishTogether",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootPublishTogether::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	auto Publish = [&](int32 A, int32 B, const TCHAR* Failure = TEXT(""))
	{
		T.Execute(FString::Printf(TEXT(R"({"do":"loot_publish","tables":{
			"parent":{"entries":[{"id":"inner","chance":1,"table":"child"}]},
			"child":{"entries":[{"id":"ring","chance":1,"scope":"world","most_times":%d,"actions":[{"do":"rule_change","key":"ring","amount":1}]}]},
			"other":{"entries":[{"id":"ring","chance":1,"scope":"world","most_times":%d,"actions":[{"do":"rule_change","key":"ring","amount":1}]}]}}})"),A,B),0,TEXT("alice"),Failure);
	};
	Publish(1,1);
	TestEqual(TEXT("Parents may come before children"),ESG::Int(*T.Result,TEXT("count")),int64(3));
	Publish(2,1,TEXT("conflicting_policy"));
	Publish(2,2);
	T.Execute(TEXT(R"({"do":"loot_retire_table","table":"child"})"),0,TEXT("alice"),TEXT("table_in_use"));
	T.Execute(TEXT(R"({"do":"loot_retire_table","table":"parent"})"));
	T.Execute(TEXT(R"({"do":"loot_publish","replace":true,"tables":{"only":{"entries":[{"id":"a","chance":1,"actions":[]}]}}})"));
	TestTrue(TEXT("The rest is gone"),T.Rows(TEXT("catalog")) == 1 && ESG::Int(*T.Result,TEXT("removed")) == 2);
	// A caller can lower the value of a published table. Everything else in it is as published.
	T.Execute(TEXT(R"({"do":"loot_define","table":"rich","entries":[{"id":"gem","chance":1,"value":50,"actions":[{"do":"rule_change","key":"gem","amount":1}]}]})"));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"rich","roll":"a","seed":1,"most_value":10})"));
	T.Expect(TEXT("Too dear"),TEXT(""));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"rich","roll":"b","seed":1,"entries":[{"id":"a","chance":1,"actions":[]}]})"),0,TEXT("alice"),TEXT("bad_roll"));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"rich","roll":"b","seed":1,"picks":2})"),0,TEXT("alice"),TEXT("bad_roll"));
	return true;
}
#endif
