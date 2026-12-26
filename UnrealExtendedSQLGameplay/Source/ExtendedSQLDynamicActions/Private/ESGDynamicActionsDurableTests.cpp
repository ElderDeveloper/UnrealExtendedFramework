// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsDurableTest, "UnrealExtendedSQLGameplay.DynamicActions.HeldSweep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsDurableTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("crew");
	R.Issuer = TEXT("ada");
	auto Send = [&](const FString& Key, const FString& Plan, bool bAccept = true)
	{
		R.Request = Key;
		R.Input = Plan;
		const auto Result = DB.Run(R);
		TestEqual(Key + TEXT(" ") + Result.Reason, Result.bAccepted, bAccept);
		return Result;
	};
	Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","key":"energy","value":1})"));
	Send(TEXT("start"), TEXT(R"({"do":"dynamic_start","activation":"first","action":"sweep","held_until":5000,
		"input_slot":"tool","input_generation":3,"sequence":1,"candidates":{"ada":1,"bo":1,"cam":1,"dee":1},
		"definition":{"targets":true,"lock_ms":1500,"pulses":5,"warmup":1500,"interval":100,
		"costs":[{"do":"rule_change","key":"energy","amount":-1}],
		"root":{"type":"action","id":"heal","shared":true,"params":{"do":"rule_change","owner":"$target","key":"health","amount":10}}}})"));
	R.Now = 1500;
	Send(TEXT("first"), TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","ordinal":1,"revision":1,
		"input_generation":3,"candidates":{"ada":1,"bo":1,"cam":1,"dee":2}})"));
	const auto Ada = Send(TEXT("ada"), TEXT(R"({"do":"rule_read","key":"health"})"));
	const auto Bo = Send(TEXT("bo"), TEXT(R"({"do":"rule_read","key":"health","owner":"bo"})"));
	const auto Cam = Send(TEXT("cam"), TEXT(R"({"do":"rule_read","key":"health","owner":"cam"})"));
	const auto Dee = Send(TEXT("dee"), TEXT(R"({"do":"rule_read","key":"health","owner":"dee"})"));
	TestEqual(TEXT("Remainder to first"), Int(*Parse(Ada.Output), TEXT("value")), int64(4));
	TestEqual(TEXT("Second"), Int(*Parse(Bo.Output), TEXT("value")), int64(3));
	TestEqual(TEXT("Third"), Int(*Parse(Cam.Output), TEXT("value")), int64(3));
	TestEqual(TEXT("Recycled generation gets nothing"), Int(*Parse(Dee.Output), TEXT("value")), int64(0));
	R.Now = 1650;
	const auto Refused = Send(TEXT("poor"), TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","ordinal":2,"revision":2,
		"input_generation":3,"candidates":{"ada":1}})"), false);
	TestEqual(TEXT("Price failed"), Refused.Reason, FString(TEXT("insufficient")));
	const TCHAR* Skip = TEXT(R"({"do":"dynamic_reject_pulse","activation":"first","ordinal":2,"revision":2,"input_generation":3})");
	const auto Denial = Send(TEXT("deny"), Skip);
	TestEqual(TEXT("Keep cadence"), Int(*Parse(Denial.Output), TEXT("due")), int64(1700));
	TestTrue(TEXT("Denial survives lost reply"), Send(TEXT("deny"), Skip).bReplay);
	Send(TEXT("stale"), TEXT(R"({"do":"dynamic_held","activation":"first","revision":3,"input_generation":2,"sequence":2,"until":6000})"), false);
	Send(TEXT("hold"), TEXT(R"({"do":"dynamic_held","activation":"first","revision":3,"input_generation":3,"sequence":2,"until":6000})"));
	Send(TEXT("restore"), TEXT(R"({"do":"rule_change","key":"energy","amount":2})"));
	R.Now = 1700;
	Send(TEXT("third"), TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","ordinal":3,"revision":4,
		"input_generation":3,"candidates":{"ada":1}})"));
	Send(TEXT("release"), TEXT(R"({"do":"dynamic_release","activation":"first","revision":5,"input_generation":3,"sequence":3})"));
	if (!DB.Reopen()) return false;
	R.Now = 1800;
	Send(TEXT("late"), TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","ordinal":4,"revision":6,
		"input_generation":3,"candidates":{"ada":1}})"), false);
	const auto Saved = Send(TEXT("status"), TEXT(R"({"do":"dynamic_status","activation":"first"})"));
	TestEqual(TEXT("Release persisted"), Str(*Parse(Saved.Output), TEXT("phase")), FString(TEXT("released")));
	TestEqual(TEXT("Two paid pulses"), Int(*Parse(Saved.Output), TEXT("settled")), int64(2));
	const auto Wallet = Send(TEXT("wallet"), TEXT(R"({"do":"rule_read","key":"energy"})"));
	TestEqual(TEXT("Preserve committed costs"), Int(*Parse(Wallet.Output), TEXT("value")), int64(1));
	return true;
}
#endif
