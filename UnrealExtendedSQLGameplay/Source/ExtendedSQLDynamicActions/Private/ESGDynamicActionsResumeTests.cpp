// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsBoundCallbacksTest, "UnrealExtendedSQLGameplay.DynamicActions.BoundCallbacks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsBoundCallbacksTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","key":"energy","value":10})"));
	DB.Send(TEXT("admit"), TEXT(R"({"do":"dynamic_start","action":"harvest","activation":"first","candidates":{"a":1,"b":2,"c":3},
		"definition":{"targets":true,"target_min":2,"target_limit":2,"lock_ms":1500,"grace_ms":100,
		"wait_for":["left","right"],"callbacks":{"left":{"provider":"station","generation":5,"target":"a"},"right":{"provider":"arm","generation":4}},
		"costs":[{"do":"rule_change","key":"energy","amount":-1}],
		"target_costs":[{"do":"rule_change","key":"energy","amount":-2}],
		"root":{"type":"action","id":"gather","params":{"do":"rule_change","key":"$target","amount":1}}}})"));
	const TCHAR* Right = TEXT(R"({"do":"dynamic_resume","activation":"first","revision":1,"slot":"right","provider":"arm","generation":4})");
	DB.Send(TEXT("right"), Right, 50);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Out-of-order arrival acknowledged once"), DB.Send(TEXT("right"), Right, 50).bReplay);
	DB.Send(TEXT("again"), TEXT(R"({"do":"dynamic_resume","activation":"first","revision":2,"slot":"right","provider":"arm","generation":4})"), 50, TEXT("stale_callback"));
	DB.Send(TEXT("wait"), TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","revision":2,"ordinal":1,"candidates":{"a":1}})"), 100, TEXT("waiting_callback"));
	DB.Send(TEXT("early"), TEXT(R"({"do":"dynamic_resume","activation":"first","revision":2,"slot":"left","provider":"station","generation":5,"candidates":{"a":1}})"), 1400, TEXT("stale_callback"));
	DB.Send(TEXT("lost"), TEXT(R"({"do":"dynamic_update_targets","activation":"first","revision":2,"candidates":{"b":2,"c":3}})"), 1450);
	DB.Send(TEXT("wrong"), TEXT(R"({"do":"dynamic_resume","activation":"first","revision":3,"slot":"left","provider":"station","generation":4,"candidates":{"a":1}})"), 1500, TEXT("stale_callback"));
	DB.Send(TEXT("recycled"), TEXT(R"({"do":"dynamic_resume","activation":"first","revision":3,"slot":"left","provider":"station","generation":5,"candidates":{"a":4}})"), 1500, TEXT("stale_callback"));
	DB.Send(TEXT("left"), TEXT(R"({"do":"dynamic_resume","activation":"first","revision":3,"slot":"left","provider":"station","generation":5,"candidates":{"a":1,"b":2,"c":3}})"), 1500);
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("reused"), TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","revision":4,"ordinal":1,"candidates":{"a":4,"b":2,"c":3}})"), 1510, TEXT("stale_callback"));
	DB.Send(TEXT("short"), TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","revision":4,"ordinal":1,"candidates":{"a":1,"b":5}})"), 1510, TEXT("no_targets"));
	DB.Send(TEXT("settle"), TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","revision":4,"ordinal":1,"candidates":{"c":3,"b":2,"a":1}})"), 1510);
	DB.Send(TEXT("race"), TEXT(R"({"do":"dynamic_cancel","activation":"first","revision":4})"), 1510, TEXT("activation_changed"));
	TestEqual(TEXT("One shared charge plus two individual charges"), Int(*Parse(DB.Send(TEXT("balance"), TEXT(R"({"do":"rule_read","key":"energy"})"), 1510).Output), TEXT("value")), int64(5));
	TestEqual(TEXT("Grace retained first identity"), Int(*Parse(DB.Send(TEXT("one"), TEXT(R"({"do":"rule_read","key":"a"})"), 1510).Output), TEXT("value")), int64(1));
	TestEqual(TEXT("Limit excludes third identity"), Int(*Parse(DB.Send(TEXT("three"), TEXT(R"({"do":"rule_read","key":"c"})"), 1510).Output), TEXT("value")), int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsTriggerRecoveryTest, "UnrealExtendedSQLGameplay.DynamicActions.TriggerRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsTriggerRecoveryTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("grant"), TEXT(R"({"do":"dynamic_set_source","source":"training","revision":0,"grants":{"proc":1}})"));
	DB.Send(TEXT("start"), TEXT(R"({"do":"dynamic_start","action":"mine","activation":"drill","trace":true,"definition":{"pulses":6,
		"root":{"id":"core","type":"action","event":"swing","params":{"do":"rule_change","key":"ore","amount":1}},
		"modifiers":{"proc":{"ops":[{"op":"rule","event":"swing","key":"spark","frequency":2,"cooldown":100,
			"node":{"type":"action","id":"fire","params":{"do":"rule_change","key":"energy","amount":-1}}}]}}}})"));
	auto Pulse = [&](const TCHAR* Key, int32 N, int64 At, const TCHAR* Failure = TEXT(""))
	{
		const FString Plan = FString::Printf(TEXT(R"({"do":"dynamic_settle_pulse","activation":"drill","revision":%d,"ordinal":%d})"), N, N);
		return DB.Send(Key, *Plan, At, Failure);
	};
	auto CheckTrace = [&](const FESGResult& Receipt, int64 N, const TCHAR* Outcome, bool bDraw)
	{
		const auto Result = Parse(Receipt.Output);
		const auto& Trace = Arr(*Result, TEXT("reactions"));
		if (!TestEqual(TEXT("One eligible signal"), Trace.Num(), 1)) return;
		const auto& Row = *Trace[0]->AsObject();
		TestEqual(TEXT("Eligible count"), Int(Row, TEXT("eligible")), N);
		TestEqual(TEXT("Ordered checks"), Str(Row, TEXT("outcome")), FString(Outcome));
		TestEqual(TEXT("No draw before frequency and cooldown"), Row.HasField(TEXT("draw")), bDraw);
	};
	CheckTrace(Pulse(TEXT("one"), 1, 0), 1, TEXT("frequency"), false);
	Pulse(TEXT("poor"), 2, 1, TEXT("insufficient"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","key":"energy","value":3})"), 1);
	CheckTrace(Pulse(TEXT("two"), 2, 1), 2, TEXT("fired"), true);
	Pulse(TEXT("three"), 3, 2);
	CheckTrace(Pulse(TEXT("blocked"), 4, 3), 4, TEXT("cooldown"), false);
	if (!DB.Reopen()) return false;
	Pulse(TEXT("five"), 5, 100);
	CheckTrace(Pulse(TEXT("six"), 6, 101), 6, TEXT("fired"), true);
	TestTrue(TEXT("Receipt preserves settled trigger"), Pulse(TEXT("six"), 6, 101).bReplay);
	TestEqual(TEXT("Only two paid triggers"), Int(*Parse(DB.Send(TEXT("balance"), TEXT(R"({"do":"rule_read","key":"energy"})"), 101).Output), TEXT("value")), int64(1));
	TestEqual(TEXT("Rollback restored counter and yield"), Int(*Parse(DB.Send(TEXT("ore"), TEXT(R"({"do":"rule_read","key":"ore"})"), 101).Output), TEXT("value")), int64(6));
	return true;
}
#endif
