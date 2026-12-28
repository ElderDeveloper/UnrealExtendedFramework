// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsTypedTemplatesTest, "UnrealExtendedSQLGameplay.DynamicActions.TypedTemplates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsTypedTemplatesTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("define"), TEXT(R"({"do":"dynamic_define","action":"drill","revision":0,"definition":{
		"templates":{"earn":{"type":"action","inputs":{"amount":{"type":"integer","unit":"ore","min":1}},
			"outputs":{"income":{"field":"value","type":"integer","unit":"ore"}},
			"params":{"do":"rule_change","key":"ore","amount":1}}},
		"root":{"type":"sequence","id":"drill","children":[
			{"id":"choice","type":"branch","when":{"ask":"rule_read","key":"rich","is":1},"children":[
				{"id":"extra","use":"earn","with":{"amount":{"unit":"ore","value":3}}},{"id":"regular","use":"earn"}]},
			{"id":"copy","type":"action","inputs":{"amount":{"type":"integer","unit":"ore"}},
				"params":{"do":"rule_change","key":"score","amount":{"read":"income"}}}]}}})"));
	DB.Send(TEXT("start"), TEXT(R"({"do":"dynamic_start","action":"drill","activation":"swing"})"));
	DB.Send(TEXT("rich"), TEXT(R"({"do":"rule_fact","key":"rich","value":1})"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("swing"), TEXT(R"({"do":"dynamic_settle_pulse","activation":"swing","revision":1,"ordinal":1})"));
	TestEqual(TEXT("Live branch supplies typed input"), Int(*Parse(DB.Send(TEXT("read"), TEXT(R"({"do":"rule_read","key":"score"})")).Output), TEXT("value")), int64(3));
	DB.Send(TEXT("units"), TEXT(R"({"do":"dynamic_define","action":"bad","revision":0,"definition":{
		"templates":{"gain":{"type":"action","inputs":{"amount":{"type":"integer","unit":"ore"}},"params":{"do":"rule_change","key":"ore"}}},
		"root":{"use":"gain","id":"one","with":{"amount":{"unit":"gold","value":1}}}}})"), 0, TEXT("unit_mismatch"));
	DB.Send(TEXT("recursive"), TEXT(R"({"do":"dynamic_define","action":"bad","revision":0,"definition":{
		"templates":{"one":{"use":"two"},"two":{"use":"one"}},"root":{"use":"one","id":"one"}}})"), 0, TEXT("recursive_template"));
	DB.Send(TEXT("provider"), TEXT(R"({"do":"dynamic_define","action":"bad","revision":0,"definition":{
		"root":{"type":"action","id":"one","params":{"do":"missing_provider"}}}})"), 0, TEXT("invalid_graph"));
	DB.Send(TEXT("missing"), TEXT(R"({"do":"dynamic_define","action":"bad","revision":0,"definition":{
		"root":{"type":"sequence","id":"top","children":[
			{"id":"test","type":"branch","when":{"ask":"rule_read","key":"rich","is":1},"children":[
				{"id":"a","type":"action","params":{"do":"rule_read","key":"ore"},"outputs":{"balance":{"type":"integer","field":"value"}}},
				{"id":"b","type":"action","params":{"do":"rule_read","key":"ore"}}]},
			{"id":"copy","type":"action","inputs":{"amount":{"type":"integer"}},
				"params":{"do":"rule_change","key":"score","amount":{"read":"balance"}}}]}}})"), 0, TEXT("invalid_flow"));
	DB.Send(TEXT("bad_reply"), TEXT(R"({"do":"dynamic_start","action":"bad","activation":"bad","immediate":true,"ordinal":1,"definition":{
		"root":{"type":"action","id":"one","params":{"do":"rule_change","key":"score","amount":8},
		"outputs":{"missing":{"type":"integer","field":"count"}}}}})"), 0, TEXT("invalid_output"));
	TestEqual(TEXT("Output failure rolled back payment"), Int(*Parse(DB.Send(TEXT("end"), TEXT(R"({"do":"rule_read","key":"score"})")).Output), TEXT("value")), int64(3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsLiveCatalogTest, "UnrealExtendedSQLGameplay.DynamicActions.LiveCatalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsLiveCatalogTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("define"), TEXT(R"({"do":"dynamic_define","action":"pick","revision":0,"definition":{
		"root":{"type":"action","id":"base","params":{"do":"rule_change","key":"ore","amount":1}},
		"modifiers":{"train":{"ops":[{"op":"stat","target":{"id":"base"},"value":1}]}}}})"));
	auto Check = [&](const TCHAR* Request, int64 Compiles, bool bCurrent)
	{
		const auto Status = Parse(DB.Send(Request, TEXT(R"({"do":"dynamic_build_info","action":"pick"})")).Output);
		TestEqual(TEXT("Compile count"), Int(*Status, TEXT("compiles")), Compiles);
		TestEqual(TEXT("Current"), Bool(*Status, TEXT("value")), bCurrent);
	};
	DB.Send(TEXT("equip"), TEXT(R"({"do":"dynamic_set_source","source":"tool","revision":0,"grants":{"train":1}})"));
	DB.Send(TEXT("upgrade"), TEXT(R"({"do":"dynamic_set_source","source":"tool","revision":1,"grants":{"train":2}})"));
	DB.Send(TEXT("practice"), TEXT(R"({"do":"dynamic_set_source","source":"skill","revision":0,"grants":{"train":3}})"));
	Check(TEXT("before"), 0, false);
	DB.Send(TEXT("stale"), TEXT(R"({"do":"dynamic_start","action":"pick","activation":"early","input_revision":2})"), 0, TEXT("build_changed"));
	DB.Send(TEXT("first"), TEXT(R"({"do":"dynamic_start","action":"pick","activation":"early","input_revision":3})"));
	Check(TEXT("compiled"), 1, true);
	// What a use costs says nothing about the graph, neither as a fact nor as the units of a live checkpoint.
	DB.Send(TEXT("checkpoint"), TEXT(R"({"do":"rule_fact","key":"ammo","value":3})"));
	DB.Send(TEXT("bind"), TEXT(R"({"do":"dynamic_checkpoint_bind","resource":"ammo","source":"tool","revision":7,"window_ms":100,"units":13})"));
	DB.Send(TEXT("flush"), TEXT(R"({"do":"dynamic_checkpoint_write","resource":"ammo","source":"tool","generation":1,"base":7,"revision":8,"units":12})"));
	DB.Send(TEXT("unused"), TEXT(R"({"do":"dynamic_set_source","source":"other","revision":0,"grants":{"dash":9}})"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("again"), TEXT(R"({"do":"dynamic_start","action":"pick","activation":"again","immediate":true,"ordinal":1})"));
	Check(TEXT("reused"), 1, true);
	DB.Send(TEXT("remove"), TEXT(R"({"do":"dynamic_set_source","source":"tool","revision":2,"grants":{}})"));
	Check(TEXT("dirty"), 1, false);
	DB.Send(TEXT("change"), TEXT(R"({"do":"dynamic_define","action":"pick","revision":1,"definition":{
		"root":{"type":"action","id":"base","params":{"do":"rule_change","key":"ore","amount":50}}}})"));
	DB.Send(TEXT("old"), TEXT(R"({"do":"dynamic_start","action":"pick","activation":"new","definition_revision":1})"), 0, TEXT("build_changed"));
	DB.Send(TEXT("new"), TEXT(R"({"do":"dynamic_start","action":"pick","activation":"new","definition_revision":2,"immediate":true,"ordinal":1})"));
	Check(TEXT("rebuilt"), 2, true);
	if (!DB.Reopen()) return false;
	const TCHAR* Resume = TEXT(R"({"do":"dynamic_settle_pulse","activation":"early","revision":1,"ordinal":1})");
	DB.Send(TEXT("resume"), Resume);
	TestTrue(TEXT("Receipt"), DB.Send(TEXT("resume"), Resume).bReplay);
	TestEqual(TEXT("Pinned six twice plus latest fifty"), Int(*Parse(DB.Send(TEXT("total"), TEXT(R"({"do":"rule_read","key":"ore"})")).Output), TEXT("value")), int64(62));
	return true;
}
#endif
