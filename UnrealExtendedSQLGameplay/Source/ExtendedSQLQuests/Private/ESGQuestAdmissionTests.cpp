// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestBranchOrderTest, "UnrealExtendedSQLGameplay.Quests.BranchOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestBranchOrderTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":"quest_start","run":"fork","quest_id":"road","needs_steps":2,
		"steps":[{"quest_step_id":"west","event":"signal","priority":3,"closes":["east"]},
		{"quest_step_id":"east","event":"signal","priority":1,"closes":["west"]},
		{"quest_step_id":"optional","event":"signal","optional":true,"rewards":[{"reward_id":"ribbon",
			"actions":[{"do":"rule_change","key":"ribbon","amount":1}]}]},
		{"quest_step_id":"locked","event":"signal","needs":["west"]},
		{"quest_step_id":"join","event":"signal","needs":["west","east"],"needs_count":1}]})"));
	const TCHAR* Signal = TEXT(R"({"do":"rule_emit","event":"signal"})");
	const TCHAR* Advance = TEXT(R"({"do":"quest_advance","run":"fork"})");
	DB.Send(TEXT("one"), Signal);
	const auto First = DB.Send(TEXT("read"), Advance);
	const auto View = Parse(First.Output);
	auto& Steps = Ensure(*View, TEXT("steps"));
	TestEqual(TEXT("Explicit order wins"), Str(Ensure(Steps, TEXT("east")), TEXT("status")), FString(TEXT("done")));
	TestEqual(TEXT("Same event cannot also choose west"), Str(Ensure(Steps, TEXT("west")), TEXT("status")), FString(TEXT("skipped")));
	TestEqual(TEXT("Child becomes impossible"), Str(Ensure(Steps, TEXT("locked")), TEXT("status")), FString(TEXT("skipped")));
	TestEqual(TEXT("Threshold met but same evidence excluded"), Str(Ensure(Steps, TEXT("join")), TEXT("status")), FString(TEXT("open")));
	TestTrue(TEXT("Reward available during active branch"), Ensure(*View, TEXT("claims")).HasField(TEXT("ribbon")));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("gift"), TEXT(R"({"do":"quest_claim","run":"fork","reward_id":"ribbon"})"));
	DB.Send(TEXT("two"), Signal);
	TestEqual(TEXT("Next sequence opens join"), Str(*Parse(DB.Send(TEXT("finish"), Advance).Output), TEXT("status")), FString(TEXT("done")));
	DB.Send(TEXT("blocked"), TEXT(R"({"do":"quest_start","run":"trap","quest_id":"trap",
		"steps":[{"quest_step_id":"left","event":"signal","closes":["right"]},{"quest_step_id":"right","event":"signal"}]})"));
	DB.Send(TEXT("three"), Signal);
	const auto Trap = DB.Send(TEXT("resolve"), TEXT(R"({"do":"quest_advance","run":"trap"})"));
	TestEqual(TEXT("Required skipped step does not lower threshold"), Str(*Parse(Trap.Output), TEXT("status")), FString(TEXT("failed")));
	DB.Send(TEXT("retry"), TEXT(R"({"do":"quest_start","run":"marks","quest_id":"marks","steps":[
		{"quest_step_id":"pair","event":"stamp","counts":"different","target":2,"if_missed":"restart","duration":10}]})"), 20);
	const TCHAR* A = TEXT(R"({"do":"rule_emit","event":"stamp","subject":"a"})");
	DB.Send(TEXT("stamp_a"), A, 30);
	DB.Send(TEXT("stamp_b"), TEXT(R"({"do":"rule_emit","event":"stamp","subject":"b"})"), 31);
	const TCHAR* Read = TEXT(R"({"do":"quest_advance","run":"marks"})");
	const auto Restart = Parse(DB.Send(TEXT("read_restart"), Read, 31).Output);
	auto& Pair = Ensure(Ensure(*Restart, TEXT("steps")), TEXT("pair"));
	TestEqual(TEXT("Second attempt"), Int(Pair, TEXT("attempt")), int64(2));
	TestEqual(TEXT("No carry over"), Int(Pair, TEXT("count")), int64(1));
	TestEqual(TEXT("Cadence preserved"), Int(Pair, TEXT("due")), int64(40));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("stamp_new_a"), A, 40);
	TestEqual(TEXT("Distinct keys cleared"), Str(*Parse(DB.Send(TEXT("pair"), Read, 41).Output), TEXT("status")), FString(TEXT("done")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestAdmissionRaceTest, "UnrealExtendedSQLGameplay.Quests.AdmissionRace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestAdmissionRaceTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("balance"), TEXT(R"({"do":"rule_fact","key":"gold","value":2})"));
	DB.Send(TEXT("board"), TEXT(R"({"do":[{"do":"rule_emit","event":"opened","subject":"south"},{"do":"rule_emit","event":"opened","subject":"north"}]})"), 1);
	auto Replies = MakeShared<TArray<FESGResult>>();
	for (int32 I = 0; I < 2; ++I)
	{
		FESGRequest R;
		R.Request = R.Issuer = I ? TEXT("bob") : TEXT("alice");
		R.Scope = TEXT("test_world");
		R.Now = 2;
		R.Input = FString::Printf(TEXT(R"({"do":"quest_start","run":"post_%d","owner":"alice","quest_id":"board",
			"exclusion":"errands","begins":[{"event":"opened","subject":"north"},{"event":"opened"}],
			"start_when":{"ask":"rule_fact","owner":"alice","key":"gold","at_least":1},
			"on_start":[{"do":"rule_change","owner":"alice","key":"gold","amount":-1}],
			"steps":[{"quest_step_id":"finish","event":"ship"}]})"), I);
		Submit(DB.Db.ToSharedRef(), R, [Replies](FESGResult Outcome){ Replies->Add(MoveTemp(Outcome)); });
	}
	DB.Drain();
	if (!TestEqual(TEXT("Both replied"), Replies->Num(), 2)) return false;
	TestTrue(TEXT("Exactly one admission"), (*Replies)[0].bAccepted != (*Replies)[1].bAccepted);
	const auto& Winning = (*Replies)[(*Replies)[0].bAccepted ? 0 : 1];
	if (!TestTrue(TEXT("Winner emits start"), !Winning.Events.IsEmpty())) return false;
	const FString Run = Str(*Winning.Events[0]->AsObject(), TEXT("run"));
	if (!DB.Reopen()) return false;
	const FString Read = FString::Printf(TEXT(R"({"do":"quest_view","run":"%s"})"), *Run);
	const auto Board = Parse(DB.Send(TEXT("view"), *Read, 3).Output);
	TestEqual(TEXT("Event order before filter priority"), Int(*Board, TEXT("opening")), int64(2));
	TestEqual(TEXT("South matched the second route"), Int(*Board, TEXT("trigger_index")), int64(1));
	const auto Wallet = DB.Send(TEXT("read"), TEXT(R"({"do":"rule_read","key":"gold"})"), 3);
	TestEqual(TEXT("Single admission fee"), Int(*Parse(Wallet.Output), TEXT("value")), int64(1));
	DB.Send(TEXT("other"), TEXT(R"({"do":"quest_start","run":"exclusive","quest_id":"other","exclusion":"errands",
		"steps":[{"quest_step_id":"finish","event":"ship"}]})"), 3, TEXT("slot_occupied"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestRepeatPolicyTest, "UnrealExtendedSQLGameplay.Quests.RepeatPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestRepeatPolicyTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const TCHAR* Open = TEXT(R"({"do":"quest_start","run":"a","quest_id":"race","reuse":"cycle","cycle":"autumn",
		"most_runs":2,"repeats":"always","rest":10,"steps":[{"quest_step_id":"go","event":"finish"}],
		"rewards":[{"reward_id":"medal","actions":[{"do":"rule_change","key":"medals","amount":1}]}]})");
	DB.Send(TEXT("a"), Open);
	DB.Send(TEXT("win"), TEXT(R"({"do":"rule_emit","event":"finish"})"), 1);
	DB.Send(TEXT("one"), TEXT(R"({"do":"quest_advance","run":"a"})"), 2);
	const FString B = FString(Open).Replace(TEXT("\"a\""), TEXT("\"b\""));
	// The rest begins with the winning event at 1, not with the look at 2.
	DB.Send(TEXT("cooldown"), *B, 10, TEXT("quest_cooldown"));
	DB.Send(TEXT("same"), *B, 12, TEXT("cycle_used"));
	const FString Winter = B.Replace(TEXT("autumn"), TEXT("winter"));
	DB.Send(TEXT("b"), *Winter, 12);
	const TCHAR* Go = TEXT(R"({"do":"quest_advance","run":"b"})");
	TestEqual(TEXT("Fresh cycle excludes previous win"), Str(*Parse(DB.Send(TEXT("reader"), Go, 12).Output), TEXT("status")), FString(TEXT("active")));
	DB.Send(TEXT("again"), TEXT(R"({"do":"rule_emit","event":"finish"})"), 13);
	DB.Send(TEXT("two"), Go, 13);
	if (!DB.Reopen()) return false;
	const FString C = Winter.Replace(TEXT("\"b\""), TEXT("\"c\"")).Replace(TEXT("winter"), TEXT("spring"));
	DB.Send(TEXT("third"), *C, 23, TEXT("run_limit"));
	DB.Send(TEXT("pay_a"), TEXT(R"({"do":"quest_claim","run":"a","reward_id":"medal"})"), 23);
	DB.Send(TEXT("pay_b"), TEXT(R"({"do":"quest_claim","run":"b","reward_id":"medal"})"), 23);
	const auto Paid = DB.Send(TEXT("check"), TEXT(R"({"do":"rule_read","key":"medals"})"), 23);
	TestEqual(TEXT("Both old entitlements survived"), Int(*Parse(Paid.Output), TEXT("value")), int64(2));
	DB.Send(TEXT("lifetime"), TEXT(R"({"do":"quest_start","run":"all","quest_id":"lifetime","reuse":"lifetime",
		"steps":[{"quest_step_id":"wins","event":"finish","target":2}]})"), 24);
	const auto All = DB.Send(TEXT("count"), TEXT(R"({"do":"quest_advance","run":"all"})"), 24);
	TestEqual(TEXT("Lifetime evidence recovered"), Str(*Parse(All.Output), TEXT("status")), FString(TEXT("done")));
	return true;
}
#endif
