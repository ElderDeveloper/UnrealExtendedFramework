// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestHistoricalRecountTest, "UnrealExtendedSQLGameplay.Quests.HistoricalRecount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestHistoricalRecountTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("history"), TEXT(R"({"do":[
		{"do":"rule_emit","event":"cargo","actor":"bob","member":true,"subject":"a","amount":2,"zone":"pier_1"},
		{"do":"rule_emit","event":"cargo","actor":"alice","member":true,"subject":"b","amount":5,"zone":"pier_1"}
	]})"));
	DB.Send(TEXT("start"), TEXT(R"({"do":"quest_start","quest_id":"freight","run":"route","after":0,
		"roles":{"captain":"bob"},"replaceable":["captain"],"steps":[
		{"quest_step_id":"crates","actor_role":"captain","contributors":"members_at_event","event":"cargo",
		 "filter":{"zone":{"prefix":"pier_"}},"counts":"amounts","per_actor":3,"target":5},
		{"quest_step_id":"code","actor_role":"captain","event":"cargo","counts":"in_order","sequence":["a","b","c"]}]})"));
	const TCHAR* Advance = TEXT(R"({"do":"quest_advance","run":"route"})");
	DB.Send(TEXT("backfill"), Advance);
	DB.Send(TEXT("replace"), TEXT(R"({"do":"quest_change","run":"route","revision":2,"roles":{"captain":"alice"}})"), 1);
	DB.Send(TEXT("new_captain"), TEXT(R"({"do":[
		{"do":"rule_emit","event":"cargo","actor":"bob","member":true,"subject":"c","amount":5,"zone":"pier_1"},
		{"do":"rule_emit","event":"cargo","actor":"alice","member":true,"subject":"b","amount":2,"zone":"pier_2"}
	]})"), 2);
	const auto Fixed = Parse(DB.Send(TEXT("advance"), Advance, 2).Output);
	TestEqual(TEXT("Two records per appropriate captain"), Int(Ensure(Ensure(*Fixed, TEXT("steps")), TEXT("crates")), TEXT("count")), int64(4));
	TestEqual(TEXT("Committed high sequence"), Int(*Fixed, TEXT("cursor")), int64(6));
	const auto Partial = Parse(DB.Send(TEXT("page"), TEXT(R"({"do":"quest_recount","run":"route","revision":4,"limit":1})"), 2).Output);
	TestEqual(TEXT("One row rechecked"), Int(*Partial, TEXT("recount_cursor")), int64(1));
	TestEqual(TEXT("No partial publication"), Int(Ensure(Ensure(*Partial, TEXT("steps")), TEXT("code")), TEXT("count")), int64(2));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("later"), TEXT(R"({"do":"rule_emit","event":"cargo","actor":"alice","member":true,"subject":"c","amount":8,"zone":"pier_2"})"), 3);
	DB.Send(TEXT("stall"), Advance, 3, TEXT("recount_pending"));
	DB.Send(TEXT("old_page"), TEXT(R"({"do":"quest_recount","run":"route","revision":4})"), 3, TEXT("stale_quest"));
	const auto Rebuilt = Parse(DB.Send(TEXT("resume"), TEXT(R"({"do":"quest_recount","run":"route","revision":5})"), 3).Output);
	TestEqual(TEXT("Recount stops at sealed sequence"), Int(*Rebuilt, TEXT("recounted_through")), int64(6));
	TestEqual(TEXT("Old and replacement roles pinned"), Int(Ensure(Ensure(*Rebuilt, TEXT("steps")), TEXT("crates")), TEXT("count")), int64(4));
	TestEqual(TEXT("Old role could not advance sequence"), Int(Ensure(Ensure(*Rebuilt, TEXT("steps")), TEXT("code")), TEXT("count")), int64(2));
	const auto Done = Parse(DB.Send(TEXT("finish"), Advance, 3).Output);
	TestEqual(TEXT("Later event processed once"), Int(*Done, TEXT("cursor")), int64(7));
	TestEqual(TEXT("Both conditions reached"), Str(*Done, TEXT("status")), FString(TEXT("done")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestRetainedHistoryTest, "UnrealExtendedSQLGameplay.Quests.RetainedHistory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestRetainedHistoryTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("old"), TEXT(R"({"do":"quest_start","quest_id":"old","run":"old",
		"steps":[{"quest_step_id":"voyage","event":"arrive","target":999}]})"));
	FString Burst = TEXT("{\"do\":[");
	for (int32 I = 0; I < 64; ++I)
	{
		if (I) Burst += TEXT(",");
		Burst += TEXT(R"({"do":"rule_emit","event":"arrive"})");
	}
	Burst += TEXT("]}");
	for (int32 I = 0; I < 9; ++I)
		if (!DB.Send(*FString::Printf(TEXT("burst_%d"), I), *Burst, I).bAccepted) return false;
	if (!DB.Reopen()) return false;
	const TCHAR* Drain = TEXT(R"({"do":"quest_advance","run":"old","limit":128})");
	for (int32 I = 0; I < 4; ++I)
		DB.Send(*FString::Printf(TEXT("read_%d"), I), Drain, 10);
	const auto View = Parse(DB.Send(TEXT("finish"), Drain, 10).Output);
	TestEqual(TEXT("Unread evidence retained beyond normal trim"), Int(Ensure(Ensure(*View, TEXT("steps")), TEXT("voyage")), TEXT("count")), int64(576));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("depleted"), TEXT(R"({"do":"quest_recount","run":"old","revision":6})"), 11, TEXT("history_unavailable"));
	DB.Send(TEXT("missing"), TEXT(R"({"do":"quest_start","quest_id":"stale","run":"stale","reuse":"lifetime",
		"steps":[{"quest_step_id":"voyage","event":"arrive"}]})"), 11, TEXT("history_unavailable"));
	const auto Current = Parse(DB.Send(TEXT("preserved"), TEXT(R"({"do":"quest_view","run":"old"})"), 11).Output);
	TestEqual(TEXT("Refused rebuild preserves progress"), Int(Ensure(Ensure(*Current, TEXT("steps")), TEXT("voyage")), TEXT("count")), int64(576));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestSharedClaimsTest, "UnrealExtendedSQLGameplay.Quests.SharedClaims",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestSharedClaimsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("board"), TEXT(R"({"do":"quest_start","run":"port","quest_id":"port","members":["alice","bob"],
		"allow_roster_change":true,"steps":[{"quest_step_id":"cargo","counts":"amounts","target":3,"event":"cargo",
		"rewards":[{"reward_id":"crate","allocation":"shared","beneficiary":"crew","actions":[
			{"do":"rule_change","owner":"$collector","key":"space","amount":-1},
			{"do":"rule_change","owner":"$recipient","key":"crates","amount":1}]},
		{"reward_id":"wage","allocation":"contributors","split":10,"actions":[
			{"do":"rule_change","owner":"$recipient","key":"gold","amount":"$share"}]}]},
		{"quest_step_id":"wait","duration":100,"when_over":"done"}]})"));
	DB.Send(TEXT("delivery"), TEXT(R"({"do":[{"do":"rule_emit","event":"cargo","amount":1},
		{"do":"rule_emit","event":"cargo","actor":"bob","amount":2}]})"));
	const TCHAR* Advance = TEXT(R"({"do":"quest_advance","run":"port"})");
	DB.Send(TEXT("progress"), Advance);
	DB.Send(TEXT("drain"), Advance);
	DB.Send(TEXT("leave"), TEXT(R"({"do":"quest_change","run":"port","revision":3,"members":["alice","cam"]})"));
	const TCHAR* Crate = TEXT(R"({"do":"quest_claim","run":"port","reward_id":"crate"})");
	const TCHAR* Wage = TEXT(R"({"do":"quest_claim","run":"port","reward_id":"wage"})");
	DB.Send(TEXT("late"), Crate, 0, TEXT("claim_unavailable"), TEXT("cam"));
	DB.Send(TEXT("full"), Crate, 0, TEXT("insufficient"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("room"), TEXT(R"({"do":"rule_fact","owner":"bob","key":"space","value":1})"));
	DB.Send(TEXT("collect"), Crate, 0, TEXT(""), TEXT("bob"));
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Shared receipt replay"), DB.Send(TEXT("collect"), Crate, 0, TEXT(""), TEXT("bob")).bReplay);
	DB.Send(TEXT("new_try"), Crate, 0, TEXT("claim_unavailable"));
	DB.Send(TEXT("wage"), Wage);
	DB.Send(TEXT("wage"), Wage, 0, TEXT(""), TEXT("bob"));
	const auto Deposit = DB.Send(TEXT("crate"), TEXT(R"({"do":"rule_read","owner":"crew","key":"crates"})"));
	const auto Alice = DB.Send(TEXT("alice"), TEXT(R"({"do":"rule_read","key":"gold"})"));
	const auto Bob = DB.Send(TEXT("bob"), TEXT(R"({"do":"rule_read","owner":"bob","key":"gold"})"));
	TestEqual(TEXT("One shared grant"), Int(*Parse(Deposit.Output), TEXT("value")), int64(1));
	TestEqual(TEXT("One third rounds down"), Int(*Parse(Alice.Output), TEXT("value")), int64(3));
	TestEqual(TEXT("Remainder goes to larger fractional share"), Int(*Parse(Bob.Output), TEXT("value")), int64(7));
	DB.Send(TEXT("sponsor"), TEXT(R"({"do":"quest_start","run":"timer","quest_id":"timer",
		"steps":[{"quest_step_id":"wait","duration":1,"when_over":"done"}],
		"rewards":[{"reward_id":"letter","allocation":"credited","fallback":"sponsor",
			"actions":[{"do":"rule_change","key":"mail","amount":1}]}]})"));
	DB.Send(TEXT("timeout"), TEXT(R"({"do":"quest_advance","run":"timer"})"), 2);
	const TCHAR* Letter = TEXT(R"({"do":"quest_claim","run":"timer","reward_id":"letter"})");
	DB.Send(TEXT("not_owner"), Letter, 2, TEXT("claim_unavailable"));
	DB.Send(TEXT("sponsor_paid"), Letter, 2, TEXT(""), TEXT("sponsor"));
	return true;
}
#endif
