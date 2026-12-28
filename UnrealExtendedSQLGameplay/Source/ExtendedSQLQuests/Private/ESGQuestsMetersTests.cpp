// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsLiveExchangeTest, "UnrealExtendedSQLGameplay.Quests.LiveExchange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsLiveExchangeTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":"quest_start","run":"order","quest_id":"trade","steps":[{
		"quest_step_id":"ore","measure":{"ask":"rule_read","key":"ore"},"target":3,"hand_in":[
			{"do":"rule_change","key":"ore","amount":-3},{"do":"rule_change","key":"tickets","amount":1}]}]})"));
	const TCHAR* Read = TEXT(R"({"do":"quest_wait","run":"order","quest_step_id":"ore"})");
	const TCHAR* Hand = TEXT(R"({"do":"quest_hand_in","run":"order","quest_step_id":"ore","revision":1,"attempt":1})");
	DB.Send(TEXT("reach"), TEXT(R"({"do":"rule_fact","key":"ore","value":3})"));
	TestTrue(TEXT("Live meter ready"), Bool(*Parse(DB.Send(TEXT("check"), Read).Output), TEXT("ready")));
	DB.Send(TEXT("spend"), TEXT(R"({"do":"rule_change","key":"ore","amount":-2})"));
	if (!DB.Reopen()) return false;
	TestEqual(TEXT("Meter falls on resume"), Int(*Parse(DB.Send(TEXT("fall"), Read).Output), TEXT("value")), int64(1));
	DB.Send(TEXT("raced"), Hand, 0, TEXT("insufficient"));
	DB.Send(TEXT("restore"), TEXT(R"({"do":"rule_change","key":"ore","amount":2})"));
	DB.Send(TEXT("accept"), Hand);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Lost response"), DB.Send(TEXT("accept"), Hand).bReplay);
	DB.Send(TEXT("compete"), Hand, 0, TEXT("stale_quest"));
	TestEqual(TEXT("Consume once"), Int(*Parse(DB.Send(TEXT("ore"), TEXT(R"({"do":"rule_read","key":"ore"})")).Output), TEXT("value")), int64(0));
	TestEqual(TEXT("One delivery"), Int(*Parse(DB.Send(TEXT("tickets"), TEXT(R"({"do":"rule_read","key":"tickets"})")).Output), TEXT("value")), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsMomentaryEvidenceTest, "UnrealExtendedSQLGameplay.Quests.MomentaryEvidence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsMomentaryEvidenceTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":"quest_start","run":"balance","quest_id":"observe","steps":[
		{"quest_step_id":"hit","event":"fact_changed","filter":{"key":"ore","value":{"min":3}}},
		{"quest_step_id":"live","measure":{"key":"ore"},"target":3},
		{"quest_step_id":"unknown","measure":{"ask":"item_count","from":"missing","item":"ore"},"optional":true}]})"));
	DB.Send(TEXT("change"), TEXT(R"({"do":[{"do":"rule_fact","key":"ore","value":3},{"do":"rule_fact","key":"ore","value":1}]})"));
	if (!DB.Reopen()) return false;
	const auto State = Parse(DB.Send(TEXT("replay"), TEXT(R"({"do":"quest_advance","run":"balance"})")).Output);
	auto& Steps = Ensure(*State, TEXT("steps"));
	TestEqual(TEXT("Fleeting crossing committed"), Str(Ensure(Steps, TEXT("hit")), TEXT("status")), FString(TEXT("done")));
	TestEqual(TEXT("Current measure remains open"), Str(Ensure(Steps, TEXT("live")), TEXT("status")), FString(TEXT("open")));
	const auto Missing = Parse(DB.Send(TEXT("unknown"), TEXT(R"({"do":"quest_wait","run":"balance","quest_step_id":"unknown"})")).Output);
	TestFalse(TEXT("Missing evidence stays unknown"), Bool(*Missing, TEXT("known"), true) || Missing->HasField(TEXT("value")));
	DB.Send(TEXT("private"), TEXT(R"({"do":"quest_step_count","run":"balance","quest_step_id":"hit"})"), 0, TEXT("quest_private"), TEXT("bo"));
	DB.Send(TEXT("rise"), TEXT(R"({"do":"rule_change","key":"ore","amount":2})"));
	const auto End = DB.Send(TEXT("finish"), TEXT(R"({"do":"quest_advance","run":"balance"})"));
	TestEqual(TEXT("Persistent crossing completes"), Str(*Parse(End.Output), TEXT("status")), FString(TEXT("done")));
	DB.Send(TEXT("loss"), TEXT(R"({"do":"rule_fact","key":"ore","value":0})"));
	const auto View = DB.Send(TEXT("status"), TEXT(R"({"do":"quest_status","run":"balance"})"));
	TestEqual(TEXT("Never revoke settled evidence"), Str(*Parse(View.Output), TEXT("value")), FString(TEXT("done")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsPersonalClockTest, "UnrealExtendedSQLGameplay.Quests.PersonalClock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsPersonalClockTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("hold"), TEXT(R"({"do":"quest_start","run":"gate","quest_id":"guard","personal":true,"deadline":10,
		"steps":[{"quest_step_id":"hold","duration":10,"when_over":"done"}]})"));
	DB.Send(TEXT("pause"), TEXT(R"({"do":"quest_pause","run":"gate","revision":1})"), 3);
	if (!DB.Reopen()) return false;
	const auto Early = Parse(DB.Send(TEXT("old_alarm"), TEXT(R"({"do":"quest_advance","run":"gate","quest_step_id":"hold","due":10,"attempt":1})"), 100).Output);
	TestTrue(TEXT("A timer of the paused attempt has nothing to do"), Bool(*Early, TEXT("stale")) && Int(*Early, TEXT("revision")) == 2);
	const auto Resume = Parse(DB.Send(TEXT("resume"), TEXT(R"({"do":"quest_resume","run":"gate","revision":2})"), 103).Output);
	TestEqual(TEXT("Timer shifted by exactly 100"), Int(*Resume, TEXT("deadline")), int64(110));
	const auto Stale = Parse(DB.Send(TEXT("stale"), TEXT(R"({"do":"quest_advance","run":"gate","quest_step_id":"hold","due":10,"attempt":1})"), 110).Output);
	TestTrue(TEXT("A timer with the old time neither fails nor settles"), Bool(*Stale, TEXT("stale")) && Str(*Stale, TEXT("status")) == TEXT("active"));
	const auto Open = DB.Send(TEXT("at"), TEXT(R"({"do":"quest_advance","run":"gate"})"), 110);
	TestEqual(TEXT("Final instant still open"), Str(*Parse(Open.Output), TEXT("status")), FString(TEXT("active")));
	const auto Done = DB.Send(TEXT("after"), TEXT(R"({"do":"quest_advance","run":"gate","quest_step_id":"hold","due":110,"attempt":1})"), 111);
	TestEqual(TEXT("Equal hold before deadline"), Str(*Parse(Done.Output), TEXT("status")), FString(TEXT("done")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsCalendarSealTest, "UnrealExtendedSQLGameplay.Quests.CalendarSeal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsCalendarSealTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("take"), TEXT(R"({"do":"quest_start","run":"gear","quest_id":"gear","day_ms":10,"first_invalid_day":7,
		"steps":[{"quest_step_id":"sell","event":"sale","target":2,"also":[{"event":"sale_away"}]}]})"), 50);
	DB.Send(TEXT("before"), TEXT(R"({"do":"rule_emit","event":"sale_away"})"), 69);
	DB.Send(TEXT("late"), TEXT(R"({"do":"rule_emit","event":"sale"})"), 70);
	if (!DB.Reopen()) return false;
	const TCHAR* Advance = TEXT(R"({"do":"quest_advance","run":"gear","limit":1})");
	DB.Send(TEXT("first"), Advance, 95);
	DB.Send(TEXT("second"), Advance, 95);
	const auto Final = Parse(DB.Send(TEXT("last"), Advance, 95).Output);
	TestEqual(TEXT("First invalid day fails"), Str(*Final, TEXT("status")), FString(TEXT("failed")));
	TestEqual(TEXT("Seal before invalid event"), Int(*Final, TEXT("cursor")), int64(2));
	TestEqual(TEXT("One qualifying sale"), Int(Ensure(Ensure(*Final, TEXT("steps")), TEXT("sell")), TEXT("count")), int64(1));
	return true;
}
#endif
