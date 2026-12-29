// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsSevenOperationsTest, "UnrealExtendedSQLGameplay.DynamicActions.SevenOperations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsSevenOperationsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("grants"), TEXT(R"({"do":"dynamic_set_source","source":"rod","revision":0,"grants":{"fish":1,"polish":2}})"));
	const auto Plan = Parse(TEXT(R"({"do":"dynamic_preview","action":"cast","definition":{
		"root":{"type":"weighted","id":"pool","children":[
			{"type":"action","id":"perch","weight":3,"params":{"do":"rule_change","key":"perch","amount":1}}]},
		"modifiers":{
			"fish":{"priority":1,"ops":[
				{"op":"entry","target":{"id":"pool"},"node":{"type":"action","id":"eel","params":{"do":"rule_change","key":"eel","amount":1}}},
				{"op":"weight","target":{"id":"pool"},"entry":"eel","value":3},
				{"op":"weight","target":{"id":"pool"},"entry":"perch","value":0},
				{"op":"replace","target":{"id":"eel"},"node":{"type":"action","id":"eel","weight":3,"event":"catch","params":{"do":"rule_change","key":"eel","amount":2}}},
				{"op":"child","target":{"id":"eel"},"node":{"type":"action","id":"log","params":{"do":"rule_change","key":"logs","amount":1}}},
				{"op":"wrap","target":{"id":"eel"},"node":{"type":"repeat","id":"twice","weight":3,"tags":["fishing"],"params":{"times":2},"children":["$wrapped"]}},
				{"op":"rule","key":"bonus","event":"catch","frequency":2,"node":{"type":"action","id":"gem","params":{"do":"rule_change","key":"gems","amount":1}}}]},
			"polish":{"priority":2,"applies":{"id":"gem"},"ops":[
				{"op":"stat","match":"exact","target":{"id":"eel","path_tags":["fishing"],"without_tags":["hidden"]},"value":{"base":1,"per_stack":1}},
				{"op":"stat","match":"exact","target":{"occurrence":"fish|bonus|gem"},"value":1}]}}}})"));
	const auto Preview = Parse(DB.Send(TEXT("preview"), *Json(*Plan)).Output);
	auto& Polish = Ensure(Ensure(*Preview, TEXT("provenance")), TEXT("polish"));
	TestEqual(TEXT("Evolving rule and wrapped subtree matched"), Int(Polish, TEXT("matches")), int64(2));
	TestEqual(TEXT("Exact source count"), Int(Ensure(Ensure(Polish, TEXT("sources")), TEXT("rod")), TEXT("count")), int64(2));
	Plan->SetStringField(TEXT("do"), TEXT("dynamic_start"));
	Plan->SetStringField(TEXT("activation"), TEXT("cast"));
	Plan->SetBoolField(TEXT("immediate"), true);
	Plan->SetNumberField(TEXT("ordinal"), 1);
	DB.Send(TEXT("cast"), *Json(*Plan));
	TestEqual(TEXT("Formula folded once per swing"), Int(*Parse(DB.Send(TEXT("fish"), TEXT(R"({"do":"rule_read","key":"eel"})")).Output), TEXT("value")), int64(10));
	TestEqual(TEXT("Child twice"), Int(*Parse(DB.Send(TEXT("logs"), TEXT(R"({"do":"rule_read","key":"logs"})")).Output), TEXT("value")), int64(2));
	TestEqual(TEXT("Earlier rule body modified"), Int(*Parse(DB.Send(TEXT("gem"), TEXT(R"({"do":"rule_read","key":"gems"})")).Output), TEXT("value")), int64(3));
	// A step and the one around it can both get a wrapper. The inner one comes first.
	const auto Nested = Parse(DB.Send(TEXT("overlap"), TEXT(R"({"do":"dynamic_preview","action":"cast","definition":{
		"root":{"type":"sequence","id":"root","children":[{"type":"action","id":"log","params":{"do":"rule_read","key":"logs"}}]},
		"modifiers":{"fish":{"ops":[{"op":"wrap","target":{},"node":{"type":"sequence","id":"wrap","children":["$wrapped"]}}]}}}})")).Output);
	TestEqual(TEXT("Both steps are wrapped"), Int(Ensure(Ensure(*Nested, TEXT("provenance")), TEXT("fish")), TEXT("matches")), int64(2));
	DB.Send(TEXT("collision"), TEXT(R"({"do":"dynamic_preview","action":"cast","definition":{
		"root":{"type":"action","id":"log","params":{"do":"rule_read","key":"logs"}},
		"modifiers":{"fish":{"ops":[{"op":"wrap","target":{},"node":{"type":"sequence","id":"wrap","children":["$wrapped","$wrapped"]}}]}}}})"), 0, TEXT("invalid_edit"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsGrowthCapsTest, "UnrealExtendedSQLGameplay.DynamicActions.GrowthCaps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsGrowthCapsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("grant"), TEXT(R"({"do":"dynamic_set_source","source":"training","revision":0,"grants":{"chain":17}})"));
	auto Plan = Parse(TEXT(R"({"do":"dynamic_growth","action":"zap","source":"training","revision":1,"grants":{"chain":18},
		"definition":{"coefficient":1,"root":{"type":"action","id":"hit","event":"spark","params":{"do":"rule_change","key":"damage","amount":2}},
		"modifiers":{"chain":{"ops":[{"op":"rule","key":"jump","event":"spark","chance":{"base":0.15,"per_stack":0.05},
			"frequency":{"base":4,"per_stack":-1},"node":{"type":"action","id":"lightning","params":{"do":"rule_change","key":"hits","amount":1}}}]}}}})"));
	auto Check = [&](const TCHAR* Request, const TCHAR* Expected)
	{
		const auto Reply = Parse(DB.Send(Request, *Json(*Plan)).Output);
		TestEqual(Request, Str(*Reply, TEXT("reason")), FString(Expected));
		TestEqual(TEXT("Proposed source never persisted"), Int(*Reply, TEXT("input_revision")), int64(1));
	};
	Check(TEXT("full"), TEXT("capped"));
	auto& Definition = Ensure(*Plan, TEXT("definition"));
	Definition.SetNumberField(TEXT("coefficient"), .5);
	Check(TEXT("half"), TEXT("changed"));
	Definition.SetNumberField(TEXT("coefficient"), 1.);
	auto& Chain = Ensure(Ensure(Definition, TEXT("modifiers")), TEXT("chain"));
	auto Ops = Arr(Chain, TEXT("ops"));
	Ops.Add(MakeShared<FJsonValueObject>(Parse(TEXT(R"({"op":"stat","target":{"id":"hit"},"value":1})"))));
	Chain.SetArrayField(TEXT("ops"), Ops);
	Check(TEXT("damage"), TEXT("changed"));
	Ops.Add(MakeShared<FJsonValueObject>(Parse(TEXT(R"({"op":"stat","target":{"id":"hit"},"mode":"set","value":1})"))));
	Chain.SetArrayField(TEXT("ops"), Ops);
	Check(TEXT("mask"), TEXT("capped"));
	Ops[0]->AsObject()->SetNumberField(TEXT("chance"), 1.);
	// The reaction already happens every time. More stacks cannot make it more frequent.
	Check(TEXT("frequency"), TEXT("capped"));
	Ops[0]->AsObject()->SetNumberField(TEXT("frequency"), 1.);
	Check(TEXT("same"), TEXT("masked"));
	Chain.SetObjectField(TEXT("applies"), Parse(TEXT(R"({"id":"absent"})")));
	Check(TEXT("ineligible"), TEXT("ineligible"));
	Chain.RemoveField(TEXT("applies"));
	Chain.SetArrayField(TEXT("ops"), {MakeShared<FJsonValueObject>(Parse(TEXT(R"({"op":"stat","target":{"id":"other"},"value":1})")))});
	Check(TEXT("unmatched"), TEXT("no_match"));
	return true;
}
#endif
