// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestGuardedRecoveryTest, "UnrealExtendedSQLGameplay.Quests.GuardedRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestGuardedRecoveryTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("admit"), TEXT(R"({"do":"quest_start","quest_id":"book","run":"book","steps":[
		{"quest_step_id":"scroll","event":"present","recovery":{"alternate":"ask_scribe",
			"when":[{"ask":"rule_fact","key":"learned","is":0},{"ask":"rule_fact","key":"scroll","is":0}],
			"actions":[{"do":"rule_change","key":"gold","amount":-1},{"do":"rule_change","key":"scroll","amount":1}]}}]})"));
	const TCHAR* Advance = TEXT(R"({"do":"quest_advance","run":"book"})");
	const TCHAR* Recover = TEXT(R"({"do":"quest_recover","run":"book","quest_step_id":"scroll","attempt":1})");
	DB.Send(TEXT("sync"), Advance);
	DB.Send(TEXT("blocked"), Recover, 0, TEXT("insufficient"));
	DB.Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","key":"gold","value":2})"));
	DB.Send(TEXT("catch_up"), Advance);
	DB.Send(TEXT("replacement"), Recover);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Recover lost receipt"), DB.Send(TEXT("replacement"), Recover).bReplay);
	DB.Send(TEXT("lost"), TEXT(R"({"do":"rule_fact","key":"scroll","value":0})"));
	DB.Send(TEXT("second_sync"), Advance);
	DB.Send(TEXT("repeat"), Recover, 0, TEXT("recovery_unavailable"));
	const auto Entries = Parse(DB.Send(TEXT("journal"), TEXT(R"({"do":"quest_journal"})")).Output);
	auto& Book = Ensure(Ensure(*Entries, TEXT("journal")), TEXT("book"));
	auto& Scroll = Ensure(Ensure(Book, TEXT("steps")), TEXT("scroll"));
	TestTrue(TEXT("Journal preserves prior replacement"), Bool(Scroll, TEXT("replaced")));
	TestEqual(TEXT("Alternate route survives"), Str(Scroll, TEXT("alternate")), FString(TEXT("ask_scribe")));
	const auto Wallet = DB.Send(TEXT("wallet"), TEXT(R"({"do":"rule_read","key":"gold"})"));
	TestEqual(TEXT("Only one fee"), Int(*Parse(Wallet.Output), TEXT("value")), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestJournalProjectionTest, "UnrealExtendedSQLGameplay.Quests.JournalProjection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestJournalProjectionTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("admit"), TEXT(R"({"do":"quest_start","run":"shared","quest_id":"town",
		"roles":{"guide":"clerk"},"members":["bob"],"share":true,"allow_roster_change":true,
		"steps":[{"quest_step_id":"meet","event":"meet","show_role":"guide","fallback_poi":"square"},
		{"quest_step_id":"shop","event":"buy","poi":"market"},
		{"quest_step_id":"quiet","event":"hear","quiet":true,"poi":"gate"},
		{"quest_step_id":"secret","event":"see","hidden":true,"poi":"vault"}]})"));
	DB.Send(TEXT("personal"), TEXT(R"({"do":"quest_start","run":"personal","quest_id":"private","steps":[
		{"quest_step_id":"other","event":"finish","poi":"loft"}]})"));
	DB.Send(TEXT("track"), TEXT(R"({"do":"quest_track","run":"shared","shared":true,"focus":"shop"})"));
	const TCHAR* First = TEXT(R"({"do":"quest_journal","travel":1,"locations":{"clerk":"market"}})");
	const auto Bob = Parse(DB.Send(TEXT("view"), First, 0, TEXT(""), TEXT("bob")).Output);
	auto& Entries = Ensure(*Bob, TEXT("journal"));
	TestFalse(TEXT("No private journal entries"), Entries.HasField(TEXT("personal")));
	auto& Detail = Ensure(Ensure(Entries, TEXT("shared")), TEXT("steps"));
	TestFalse(TEXT("No quiet or secret markers"), Detail.HasField(TEXT("quiet")) || Detail.HasField(TEXT("secret")));
	auto& Market = Ensure(Ensure(*Bob, TEXT("markers")), TEXT("market"));
	TestEqual(TEXT("Merged destination"), Int(Market, TEXT("count")), int64(2));
	TestEqual(TEXT("Focus wins marker"), Str(Market, TEXT("step")), FString(TEXT("shop")));
	DB.Send(TEXT("optout"), TEXT(R"({"do":"quest_track","run":"shared","follow":false})"), 0, TEXT(""), TEXT("bob"));
	if (!DB.Reopen()) return false;
	const auto Untracked = Parse(DB.Send(TEXT("rejoin"), First, 0, TEXT(""), TEXT("bob")).Output);
	TestTrue(TEXT("Still in journal"), Ensure(*Untracked, TEXT("journal")).HasField(TEXT("shared")));
	TestEqual(TEXT("Personal preference survived"), Ensure(*Untracked, TEXT("markers")).Values.Num(), 0);
	DB.Send(TEXT("finish"), TEXT(R"({"do":"rule_emit","event":"buy"})"));
	const TCHAR* Read = TEXT(R"({"do":"quest_advance","run":"shared"})");
	DB.Send(TEXT("refresh"), Read);
	const auto Restored = Parse(DB.Send(TEXT("restore"), First).Output);
	TestEqual(TEXT("Next marker restored"), Str(Ensure(Ensure(*Restored, TEXT("markers")), TEXT("market")), TEXT("step")), FString(TEXT("meet")));
	const auto Travel = Parse(DB.Send(TEXT("travel"), TEXT(R"({"do":"quest_journal","travel":2})")).Output);
	auto& Locations = Ensure(*Travel, TEXT("markers"));
	TestTrue(TEXT("Replace stale location with fallback"), Locations.HasField(TEXT("square")) && !Locations.HasField(TEXT("market")));
	TestEqual(TEXT("New travel fence"), Int(*Travel, TEXT("travel")), int64(2));
	const auto Drained = Parse(DB.Send(TEXT("drain"), Read).Output);
	const FString Revoke = FString::Printf(TEXT(R"({"do":"quest_change","run":"shared","revision":%lld,"members":[]})"), Int(*Drained, TEXT("revision")));
	DB.Send(TEXT("revoke"), *Revoke);
	const auto Revoked = Parse(DB.Send(TEXT("revoked"), First, 0, TEXT(""), TEXT("bob")).Output);
	TestEqual(TEXT("Membership removal hides journal"), Ensure(*Revoked, TEXT("journal")).Values.Num(), 0);
	return true;
}
#endif
