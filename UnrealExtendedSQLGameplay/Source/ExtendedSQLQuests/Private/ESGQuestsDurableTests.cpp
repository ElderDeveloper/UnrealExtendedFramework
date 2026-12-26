// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsDurableTest, "UnrealExtendedSQLGameplay.Quests.DepotEvidence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsDurableTest::RunTest(const FString&)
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
	for (const int32 Size : {1, 3, 8})
	{
		R.Scope = TEXT("depot_") + LexToString(Size);
		R.Now = 40;
		Send(TEXT("initial"), TEXT(R"({"do":[
			{"do":"rule_emit","event":"delivered","member":true,"actor":"ada","intact":true,"amount":1},
			{"do":"rule_emit","event":"opened","subject":"north"}]})"));
		R.Now = 41;
		Send(TEXT("rail"), TEXT(R"({"do":"rule_emit","event":"rail","actor":"bo","member":true,"intact":true,"amount":3})"));
		R.Now = 42;
		Send(TEXT("again"), TEXT(R"({"do":"rule_emit","event":"opened","subject":"north"})"));
		Send(TEXT("start"), TEXT(R"({"do":"quest_start","run":"order","quest_id":"crates","after":0,
			"begins":[{"event":"opened","subject":"north"}],"deadline":45,"repeats":"always","members":["bo","ada"],
			"steps":[{"quest_step_id":"deliver","event":"delivered","contributors":"members_at_event","counts":"amounts",
				"per_actor":2,"target":3,"filter":{"intact":true},"also":[{"event":"rail","filter":{"intact":true}}]}],
			"rewards":[{"reward_id":"badge","allocation":"credited","actions":[{"do":"rule_change","key":"badge","amount":1}]},
			{"reward_id":"stipend","allocation":"members","actions":[{"do":"rule_change","key":"gold","amount":1}]}]})"));
		Send(TEXT("fault"), TEXT(R"({"do":[{"do":"quest_advance","run":"order","limit":1},{"do":"rule_change","key":"gold","amount":-1}]})"), false);
		if (!DB.Reopen()) return false;
		const auto Restored = Send(TEXT("view"), TEXT(R"({"do":"quest_view","run":"order"})"));
		TestEqual(TEXT("Rolled back credit and cursor"), Int(*Parse(Restored.Output), TEXT("cursor")), int64(2));
		R.Now = 44;
		Send(TEXT("outside"), TEXT(R"({"do":[
			{"do":"rule_emit","event":"delivered","member":false,"actor":"bo","intact":true,"amount":1},
			{"do":"rule_emit","event":"delivered","member":true,"actor":"cam","amount":1}]})"));
		R.Now = 45;
		Send(TEXT("last"), TEXT(R"({"do":"rule_emit","event":"delivered","member":true,"actor":"ada","intact":true,"amount":1})"));
		R.Now = 46;
		Send(TEXT("late"), TEXT(R"({"do":"rule_emit","event":"delivered","member":true,"actor":"cam","intact":true,"amount":1})"));
		FESGResult Page;
		for (int32 N = 1; N <= 8; ++N)
		{
			Page = Send(TEXT("page_") + LexToString(N), FString::Printf(TEXT(R"({"do":"quest_advance","run":"order","limit":%d})"), Size));
			if (Str(*Parse(Page.Output), TEXT("status")) == TEXT("done")) break;
		}
		TestEqual(TEXT("Complete at the same event"), Int(*Parse(Page.Output), TEXT("cursor")), int64(8));
		const TCHAR* Badge = TEXT(R"({"do":"quest_claim","run":"order","reward_id":"badge"})");
		const TCHAR* Stipend = TEXT(R"({"do":"quest_claim","run":"order","reward_id":"stipend"})");
		R.Issuer = TEXT("bo");
		Send(TEXT("wrong"), Badge, false);
		Send(TEXT("stipend"), Stipend);
		R.Issuer = TEXT("ada");
		Send(TEXT("stipend"), Stipend);
		Send(TEXT("badge"), Badge);
		if (!DB.Reopen()) return false;
		TestTrue(TEXT("Recovered award receipt"), Send(TEXT("badge"), Badge).bReplay);
		Send(TEXT("duplicate"), Badge, false);
		Send(TEXT("repeat"), TEXT(R"({"do":"quest_start","run":"other","quest_id":"crates","after":0,"steps":[{"quest_step_id":"deliver","event":"rail"}]})"), false);
	}
	return true;
}
#endif
