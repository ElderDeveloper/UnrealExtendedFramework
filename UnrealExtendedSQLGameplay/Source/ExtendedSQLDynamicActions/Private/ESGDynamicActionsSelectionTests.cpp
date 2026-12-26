// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsCyclicEdgesTest, "UnrealExtendedSQLGameplay.DynamicActions.CyclicEdges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsCyclicEdgesTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	auto Plan = Parse(TEXT(R"({"do":"dynamic_start","action":"cycle","immediate":true,"ordinal":1,
		"definition":{"root":{"id":"pool","type":"cycle","children":[
			{"type":"action","id":"catch","edge":"first","params":{"do":"rule_change","key":"first","amount":1}},
			{"type":"action","id":"catch","edge":"second","params":{"do":"rule_change","key":"second","amount":1}},
			{"type":"action","id":"catch","edge":"third","params":{"do":"rule_change","key":"third","amount":1}}]}}})"));
	auto Start = [&](const TCHAR* Key, const TCHAR* Failure = TEXT(""))
	{
		Plan->SetStringField(TEXT("activation"), Key);
		DB.Send(Key, *Json(*Plan), 0, Failure);
	};
	Start(TEXT("first"));
	if (!DB.Reopen()) return false;
	auto& Pool = Ensure(Ensure(*Plan, TEXT("definition")), TEXT("root"));
	auto Children = Arr(Pool, TEXT("children"));
	Children[1]->AsObject()->SetStringField(TEXT("edge"), TEXT("new"));
	Pool.SetArrayField(TEXT("children"), Children);
	Start(TEXT("survivor"));
	TestEqual(TEXT("Removed next entry skips to prior successor"), Int(*Parse(DB.Send(TEXT("count"), TEXT(R"({"do":"rule_read","key":"third"})")).Output), TEXT("value")), int64(1));
	Children[0]->AsObject()->SetStringField(TEXT("edge"), TEXT("new"));
	Start(TEXT("duplicate"), TEXT("invalid_graph"));
	Children[0]->AsObject()->SetStringField(TEXT("edge"), TEXT("first"));
	Children[0]->AsObject()->SetObjectField(TEXT("when"), Parse(TEXT(R"({"ask":"rule_read","key":"open","is":1})")));
	Start(TEXT("gated"));
	TestEqual(TEXT("Wrapped past unavailable entry"), Int(*Parse(DB.Send(TEXT("second"), TEXT(R"({"do":"rule_read","key":"second"})")).Output), TEXT("value")), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsWeightedFilterTest, "UnrealExtendedSQLGameplay.DynamicActions.WeightedFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsWeightedFilterTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("define"), TEXT(R"({"do":"dynamic_define","action":"fish","revision":0,"definition":{
		"root":{"type":"weighted","id":"pool","children":[
			{"type":"action","id":"perch","weight":3,"when":{"ask":"rule_read","key":"open","is":1},"params":{"do":"rule_change","key":"perch","amount":1}},
			{"type":"action","id":"eel","weight":0,"params":{"do":"rule_change","key":"eel","amount":1}}]},
		"costs":[{"do":"rule_change","key":"casts","amount":1}]}})"));
	const TCHAR* Cast = TEXT(R"({"do":"dynamic_start","action":"fish","activation":"cast","immediate":true,"ordinal":1})");
	DB.Send(TEXT("closed"), Cast, 0, TEXT("empty_choice"));
	DB.Send(TEXT("open"), TEXT(R"({"do":"rule_fact","key":"open","value":1})"));
	DB.Send(TEXT("allowed"), Cast);
	TestEqual(TEXT("Failed choice does not charge"), Int(*Parse(DB.Send(TEXT("casts"), TEXT(R"({"do":"rule_read","key":"casts"})")).Output), TEXT("value")), int64(1));
	TestEqual(TEXT("Only positive entry selected"), Int(*Parse(DB.Send(TEXT("perch"), TEXT(R"({"do":"rule_read","key":"perch"})")).Output), TEXT("value")), int64(1));
	return true;
}
#endif
