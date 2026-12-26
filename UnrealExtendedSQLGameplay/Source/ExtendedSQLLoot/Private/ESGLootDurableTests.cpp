// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootPaidRerollSQL, TEXT("UnrealExtendedSQLGameplay.Loot.PaidRerollSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootPaidRerollSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Execute = [&](const FString& Key, const FString& Input, int64 Now, const FString& Refusal, bool Preview = false)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = Key;
		R.Now = Now;
		R.Input = Input;
		R.bPreview = Preview;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(Key + TEXT(" ") + Result.Reason, Result.bAccepted == Refusal.IsEmpty() && Result.Reason == Refusal);
	};
	Execute(TEXT("step_1"), TEXT(R"({"do":[{"do":"loot_define","table":"child","entries":[{"id":"token","weight":1,"actions":[{"do":"rule_change","key":"tokens","amount":1}],"most_times":1}]},{"do":"loot_roll","roll":"chest","choose":1,"seed":77,"ends_at":100,"reroll":{"currency":"coins","fee":5,"limit":2},"entries":[{"id":"package","chance":1,"table":"child"}]}]})"), 0, TEXT(""));
	Execute(TEXT("step_2"), TEXT(R"({"do":"loot_reroll","roll":"chest","revision":1})"), 1, TEXT("insufficient"));
	Execute(TEXT("step_3"), TEXT(R"({"do":"loot_times","group":"token"})"), 2, TEXT(""));
	TestTrue(TEXT("Failed fee preserves the hold"), Int(*Out,TEXT("reserved"))==1 && Int(*Out,TEXT("issued"))==0);
	Execute(TEXT("step_4"), TEXT(R"({"do":[{"do":"rule_fact","key":"coins","value":12},{"do":"loot_define","table":"child","entries":[{"id":"replacement","weight":1,"actions":[]}]}]})"), 3, TEXT(""));
	Execute(TEXT("paid_once"), TEXT(R"({"do":"loot_reroll","roll":"chest","revision":1})"), 4, TEXT(""));
	TestTrue(TEXT("Replaced once"),Int(*Out,TEXT("revision"))==2 && Int(*Out,TEXT("remaining"))==1);
	if (!T.Reopen()) return false;
	Execute(TEXT("paid_once"), TEXT(R"({"do":"loot_reroll","roll":"chest","revision":1})"), 5, TEXT(""));
	TestTrue(TEXT("Receipt replay skips charge"), Result.bReplay && Result.Events.IsEmpty());
	Execute(TEXT("step_5"), TEXT(R"({"do":"loot_choose","roll":"chest","revision":1,"picked":["option_1"]})"), 6, TEXT("stale_offer"));
	Execute(TEXT("step_6"), TEXT(R"({"do":"loot_times","group":"token"})"), 7, TEXT(""));
	TestTrue(TEXT("Pinned child still has exactly one live hold"), Int(*Out,TEXT("reserved"))==1 && Int(*Out,TEXT("issued"))==0);
	Execute(TEXT("step_7"), TEXT(R"({"do":"loot_choose","roll":"chest","revision":2,"picked":["option_1"]})"), 99, TEXT(""));
	Execute(TEXT("step_8"), TEXT(R"({"do":"loot_reroll","roll":"chest","revision":2})"), 99, TEXT("stale_offer"));
	Execute(TEXT("step_9"), TEXT(R"({"do":"loot_times","group":"token"})"), 100, TEXT(""));
	TestTrue(TEXT("One delivery"), Int(*Out,TEXT("reserved"))==0 && Int(*Out,TEXT("issued"))==1);
	Execute(TEXT("step_10"), TEXT(R"({"do":"rule_read","key":"coins"})"), 101, TEXT(""));
	TestTrue(TEXT("Only successful replacement charged"), Int(*Out,TEXT("value"))==7);
	Execute(TEXT("step_11"), TEXT(R"({"do":[{"do":"loot_define","table":"child","entries":[{"id":"token","weight":1,"actions":[{"do":"rule_change","key":"tokens","amount":1}],"most_times":1}]},{"do":"loot_roll","roll":"second","choose":1,"seed":77,"ends_at":200,"reroll":{"currency":"coins","fee":5,"limit":2},"entries":[{"id":"package","chance":1,"table":"child"}],"holder":"bob"}]})"), 102, TEXT(""));
	Execute(TEXT("step_12"), TEXT(R"({"do":"loot_reroll","roll":"second","revision":1})"), 200, TEXT("expired"));
	Execute(TEXT("step_13"), TEXT(R"({"do":"loot_choose","roll":"second","revision":1,"picked":["option_1"]})"), 200, TEXT("expired"));
	Execute(TEXT("step_14"), TEXT(R"({"do":"loot_expire","roll":"second","revision":1})"), 200, TEXT(""));
	Execute(TEXT("step_15"), TEXT(R"({"do":"loot_times","group":"token","scope":"bob"})"), 201, TEXT(""));
	TestTrue(TEXT("Expiry frees the hold"), Int(*Out,TEXT("reserved"))==0 && Int(*Out,TEXT("issued"))==0);
	Execute(TEXT("step_16"), TEXT(R"({"do":"rule_read","key":"coins"})"), 202, TEXT(""));
	TestTrue(TEXT("Expired offer never charged"), Int(*Out,TEXT("value"))==7);
	return true;
}
#endif
