// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionTest, "UnrealExtendedSQLGameplay.Progression.Basics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionTest::RunTest(const FString&)
{
	using namespace ESG;
	FESGContext C;
	C.Issuer = TEXT("ada");
	C.Scope = TEXT("crew");
	C.Request = TEXT("test");
	auto Run = [&](const TCHAR* Name, const TCHAR* Args) { C.Error.Reset(); return C.Run(Name, *Parse(Args)); };
	TestTrue(TEXT("Fund"), Run(TEXT("rule_fact"), TEXT(R"({"do":"rule_fact","owner":"ada","key":"gold","value":400})")));
	if (!TestTrue(TEXT("Open"), Run(TEXT("progression_open"), TEXT(R"({"track":"atlas","nodes":{
		"expensive":{"entry":true,"price":220},"cheap":{"entry":true,"price":80},
		"target":{"from":["cheap","expensive"],"cap":2,"price":100,"rank_step":4}}})")))) return false;
	TestTrue(TEXT("Find cheapest connected route"), Run(TEXT("progression_quote"), TEXT(R"({"track":"atlas","node":"target","rank":2})")));
	TestEqual(TEXT("Categories reprice each step"), Int(*C.Output, TEXT("total")), int64(284));
	const TCHAR* Buy = TEXT(R"({"track":"atlas","revision":0,"path":["cheap","target","target"],"total":284,"expires":30})");
	TestTrue(TEXT("Buy"), Run(TEXT("progression_buy"), Buy));
	TestFalse(TEXT("Guard old revision"), Run(TEXT("progression_buy"), Buy));
	TestTrue(TEXT("Convert"), Run(TEXT("progression_grant"), TEXT(R"({"track":"atlas","node":"target","revision":1,"count":2,"source":"book","at_cap":"convert","reserve":true})")));
	TestEqual(TEXT("Historical refund"), Int(*C.Output, TEXT("refund")), int64(204));
	TestTrue(TEXT("Collect"), Run(TEXT("progression_refund"), TEXT(R"({"track":"atlas","revision":2,"source":"book"})")));
	TestFalse(TEXT("Never collect twice"), Run(TEXT("progression_refund"), TEXT(R"({"track":"atlas","revision":3,"source":"book"})")));
	TestTrue(TEXT("Read wallet"), Run(TEXT("rule_read"), TEXT(R"({"owner":"ada","key":"gold"})")));
	TestEqual(TEXT("Only the entry remains paid"), Int(*C.Output, TEXT("value")), int64(320));
	TestTrue(TEXT("Read rank"), Run(TEXT("progression_rank"), TEXT(R"({"track":"atlas","node":"target"})")));
	TestEqual(TEXT("No purchased ranks"), Int(*C.Output, TEXT("purchased")), int64(0));
	TestEqual(TEXT("Still permanent"), Int(*C.Output, TEXT("owned")), int64(2));
	return true;
}
#endif
