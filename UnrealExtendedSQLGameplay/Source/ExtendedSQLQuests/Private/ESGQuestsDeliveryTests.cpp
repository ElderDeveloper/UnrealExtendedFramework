// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsAutomaticReceiptTest, "UnrealExtendedSQLGameplay.Quests.AutomaticReceipt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsAutomaticReceiptTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":"quest_start","run":"mail","quest_id":"mail","steps":[{"quest_step_id":"visit","event":"visit"}],
		"rewards":[{"reward_id":"crate","automatic":true,"delay":10,"ready_when":{"ask":"rule_read","key":"space","is":1},
			"actions":[{"do":"rule_change","key":"crates","amount":1}]},
			{"reward_id":"badge","automatic":true,"delay":10,"actions":[{"do":"rule_change","key":"badges","amount":1}]}]})"));
	DB.Send(TEXT("visit"), TEXT(R"({"do":"rule_emit","event":"visit"})"));
	DB.Send(TEXT("earn"), TEXT(R"({"do":"quest_advance","run":"mail"})"));
	const TCHAR* Badge = TEXT(R"({"do":"quest_claim","run":"mail","reward_id":"badge"})");
	const TCHAR* Crate = TEXT(R"({"do":"quest_claim","run":"mail","reward_id":"crate"})");
	DB.Send(TEXT("manual"), Badge, 1);
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("early"), TEXT(R"({"do":"quest_settle"})"), 9);
	TestFalse(TEXT("Nothing is tried before its time"), Parse(DB.Send(TEXT("peek"), TEXT(R"({"do":"quest_rewards","run":"mail"})"), 9).Output)->HasField(TEXT("blocked")));
	DB.Send(TEXT("jobs"), TEXT(R"({"do":"quest_settle"})"), 10);
	const TCHAR* Read = TEXT(R"({"do":"quest_rewards","run":"mail"})");
	auto Due = Parse(DB.Send(TEXT("rewards"), Read, 10).Output);
	TestEqual(TEXT("Blocked entitlement retained"), Int(*Due, TEXT("count")), int64(1));
	TestTrue(TEXT("Known blockage"), Bool(Ensure(*Due, TEXT("blocked")), TEXT("crate")));
	TestEqual(TEXT("Paid by hand before the automatic delivery"), Str(Ensure(*Due, TEXT("receipts")), TEXT("badge")), FString(TEXT("manual")));
	DB.Send(TEXT("blocked"), Crate, 10, TEXT("delivery_blocked"));
	DB.Send(TEXT("room"), TEXT(R"({"do":"rule_fact","key":"space","value":1})"), 11);
	DB.Send(TEXT("deliver"), Crate, 11);
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("new_request"), Crate, 12, TEXT("claim_unavailable"));
	const auto Restored = Parse(DB.Send(TEXT("recover"), Read, 12).Output);
	TestEqual(TEXT("Durable entitlement receipt"), Str(Ensure(*Restored, TEXT("receipts")), TEXT("crate")), FString(TEXT("deliver")));
	TestEqual(TEXT("No duplicate badge"), Int(*Parse(DB.Send(TEXT("balance"), TEXT(R"({"do":"rule_read","key":"badges"})"), 12).Output), TEXT("value")), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsChosenGrantTest, "UnrealExtendedSQLGameplay.Quests.ChosenGrant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsChosenGrantTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("admit"), TEXT(R"({"do":"quest_start","run":"shared","quest_id":"crew","members":["alice","bo"],
		"steps":[{"quest_step_id":"one","event":"arrive"}],"rewards":[{
			"reward_id":"treasure","allocation":"shared","beneficiary":"guild","chooser":"bo","automatic":true,
			"choices":{"silver":{"actions":[{"do":"rule_change","owner":"$recipient","key":"silver","amount":2}]},
				"gold":{"actions":[{"do":"rule_change","owner":"$recipient","key":"gold","amount":3}]}}}]})"));
	DB.Send(TEXT("arrive"), TEXT(R"({"do":"rule_emit","event":"arrive"})"));
	DB.Send(TEXT("advance"), TEXT(R"({"do":"quest_advance","run":"shared"})"));
	const TCHAR* Choose = TEXT(R"({"do":"quest_choose_reward","run":"shared","reward_id":"treasure","choice":"gold","revision":2})");
	DB.Send(TEXT("forged"), Choose, 0, TEXT("choice_unavailable"));
	const auto Offer = Parse(DB.Send(TEXT("options"), TEXT(R"({"do":"quest_rewards","run":"shared"})"), 0, TEXT(""), TEXT("bo")).Output);
	TestEqual(TEXT("Only approved IDs"), Arr(Ensure(*Offer, TEXT("choices")), TEXT("treasure")).Num(), 2);
	TestFalse(TEXT("No provider actions"), Json(*Offer).Contains(TEXT("rule_change")));
	DB.Send(TEXT("choose"), Choose, 0, TEXT(""), TEXT("bo"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("substitute"), TEXT(R"({"do":"quest_choose_reward","run":"shared","reward_id":"treasure","choice":"silver","revision":3})"), 0, TEXT("choice_unavailable"), TEXT("bo"));
	DB.Send(TEXT("auto"), TEXT(R"({"do":"quest_settle"})"), 1);
	DB.Send(TEXT("racer"), TEXT(R"({"do":"quest_claim","run":"shared","reward_id":"treasure"})"), 1, TEXT("claim_unavailable"), TEXT("bo"));
	const auto Gold = DB.Send(TEXT("gold"), TEXT(R"({"do":"rule_read","owner":"guild","key":"gold"})"), 1);
	TestEqual(TEXT("Chosen grant delivered automatically to guild"), Int(*Parse(Gold.Output), TEXT("value")), int64(3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsFailureObligationTest, "UnrealExtendedSQLGameplay.Quests.FailureObligation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsFailureObligationTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const TCHAR* Start = TEXT(R"({"do":"quest_start","run":"first","quest_id":"order","can_give_up":true,"repeats":"after_failure",
		"on_fail":[{"do":"rule_change","key":"fine","amount":-5}],"steps":[
			{"quest_step_id":"sample","event":"sample","optional":true,"rewards":[{"reward_id":"wage","actions":[{"do":"rule_change","key":"wage","amount":1}]}]},
			{"quest_step_id":"finish","event":"finish"}]})");
	DB.Send(TEXT("first"), Start);
	DB.Send(TEXT("work"), TEXT(R"({"do":"rule_emit","event":"sample"})"));
	DB.Send(TEXT("quit"), TEXT(R"({"do":"quest_give_up","run":"first"})"));
	const TCHAR* Settle = TEXT(R"({"do":"quest_settle_failure","run":"first"})");
	DB.Send(TEXT("poor"), Settle, 0, TEXT("insufficient"));
	if (!DB.Reopen()) return false;
	const auto Again = Parse(Start);
	Again->SetStringField(TEXT("run"), TEXT("second"));
	DB.Send(TEXT("avoid"), *Json(*Again), 0, TEXT("unpaid_failure"));
	DB.Send(TEXT("wage"), TEXT(R"({"do":"quest_claim","run":"first","reward_id":"wage"})"));
	DB.Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","key":"fine","value":10})"));
	DB.Send(TEXT("pay"), Settle);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Lost penalty response"), DB.Send(TEXT("pay"), Settle).bReplay);
	DB.Send(TEXT("repeat"), Settle, 0, TEXT("no_obligation"));
	DB.Send(TEXT("second"), *Json(*Again));
	TestEqual(TEXT("One penalty"), Int(*Parse(DB.Send(TEXT("left"), TEXT(R"({"do":"rule_read","key":"fine"})")).Output), TEXT("value")), int64(5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsPriorClaimsTest, "UnrealExtendedSQLGameplay.Quests.PriorClaims",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsPriorClaimsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	for (int32 I = 1; I <= 3; ++I)
	{
		const FString Run = FString::Printf(TEXT("season_%d"), I);
		const FString Open = FString::Printf(TEXT(R"({"do":"quest_start","quest_id":"season","run":"%s","repeats":"always",
			"steps":[{"quest_step_id":"one","event":"finish"}],
			"rewards":[{"reward_id":"letter","actions":[{"do":"rule_change","key":"letters","amount":1}]}]})"), *Run);
		DB.Send(*Run, *Open);
		if (I == 3) break;
		DB.Send(*(TEXT("e_") + Run), TEXT(R"({"do":"rule_emit","event":"finish"})"));
		const FString Advance = FString::Printf(TEXT(R"({"do":"quest_advance","run":"%s"})"), *Run);
		DB.Send(*(TEXT("a_") + Run), *Advance);
	}
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("older"), TEXT(R"({"do":"quest_claim","run":"season_1","reward_id":"letter"})"));
	DB.Send(TEXT("previous"), TEXT(R"({"do":"quest_claim","run":"season_2","reward_id":"letter"})"));
	TestEqual(TEXT("Both older entitlements survive"), Int(*Parse(DB.Send(TEXT("letters"), TEXT(R"({"do":"rule_read","key":"letters"})")).Output), TEXT("value")), int64(2));
	return true;
}
#endif
