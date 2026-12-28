// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGFullScopeTest, "UnrealExtendedSQLGameplay.Rules.FullScope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGFullScopeTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture Sql(*this);
	if (!Sql.Open()) return false;
	// One half of the scope are purses, the other half wolves that were hit once and got away. Hardly a row is left.
	static constexpr int32 Purses = 3600, Wolves = 4000;
	int32 Serial = 0, Crowded = 0;
	int64 Steps = 0;
	auto Run = [&](const FString& Input, int64 Now)
	{
		FESGRequest R;
		R.Scope = TEXT("town");
		R.Issuer = TEXT("host");
		R.Request = TEXT("r") + LexToString(++Serial);
		R.Now = Now;
		R.bTrace = true;
		R.Input = Input;
		const auto Reply = Sql.Run(R);
		if (!Reply.bAccepted) AddError(Input.Left(90) + TEXT(" ") + Reply.Reason);
		for (const auto& Event : Reply.Events) Crowded += Str(*Event->AsObject(),TEXT("event")) == TEXT("trigger_crowded");
		Steps = Reply.Cost.WriteSteps;
		return Parse(Reply.Output);
	};
	auto Many = [&](int32 Count, int64 Now, TFunctionRef<FString(int32)> Step, TFunctionRef<void()> After)
	{
		for (int32 From = 0; From < Count; From += 240)
		{
			FString Body;
			for (int32 I = From; I < FMath::Min(Count,From + 240); ++I) Body += (I > From ? TEXT(",") : TEXT("")) + Step(I);
			Run(TEXT(R"({"do":[)") + Body + TEXT("]}"),Now);
			After();
		}
	};
	auto Rows = [&](const TCHAR* Family)
	{
		const auto Usage = Run(TEXT(R"({"do":"rule_usage"})"),10);
		return Family ? Int(*Obj(*Usage,TEXT("families")),Family) : Int(*Usage,TEXT("value"));
	};
	Many(Purses,1,[](int32 I) { return FString::Printf(TEXT(R"({"do":"rule_fact","owner":"p%d","key":"gold","value":%d})"),I,I + 1); },[] {});
	Run(TEXT(R"({"do":"rule_trigger","trigger":"combo","event":"hit","revision":0,"holder":"scope","per":["target"],"count":3,"repeat":"always","actions":[{"do":"rule_change","key":"combo","amount":1}]})"),2);
	Many(Wolves,3,[](int32 I) { return FString::Printf(TEXT(R"({"do":"rule_emit","event":"hit","target":"wolf_%d"})"),I); },[&]
	{
		while (Bool(*Run(TEXT(R"({"do":"rule_wake","limit":32})"),3),TEXT("more"))) if (HasAnyErrors()) return;
	});
	if (HasAnyErrors()) return false;
	TestTrue(TEXT("The scope is nearly full"),Rows(nullptr) > 8000);
	TestEqual(TEXT("Somebody was told when a quarter of it was full of beginnings"),Crowded,1);

	Run(TEXT(R"({"do":"rule_rename","kind":"fact","from":"gold","to":"coin"})"),10);
	TestTrue(FString::Printf(TEXT("A new name for all purses is one commit of %lld steps"),Steps),Steps > PlanSteps);
	TestEqual(TEXT("Nobody uses the old one"),Int(*Run(TEXT(R"({"do":"rule_uses","kind":"fact","id":"gold"})"),10),TEXT("value")),int64(0));
	TestEqual(TEXT("Everybody has the new one"),Int(*Run(TEXT(R"({"do":"rule_uses","kind":"fact","id":"coin"})"),10),TEXT("value")),int64(Purses));

	// The plan that ends the trigger stays small, so it also fits where a commit has only the usual share.
	Run(TEXT(R"({"do":"rule_trigger_stop","trigger":"combo"})"),10);
	TestTrue(FString::Printf(TEXT("%lld steps end the trigger"),Steps),Steps < PlanSteps / 10);
	int32 Pages = 0;
	while (Bool(*Run(TEXT(R"({"do":"rule_wake","limit":32})"),10),TEXT("more")) && ++Pages < 64)
		TestTrue(FString::Printf(TEXT("%lld steps clear a part"),Steps),Steps < PlanSteps);
	TestEqual(TEXT("All of its rows have left"),Rows(TEXT("rules/trigger_progress")),int64(0));
	return true;
}
#endif
