// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueFrozenSpeechTest, "UnrealExtendedSQLGameplay.Dialogue.FrozenSpeech",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueFrozenSpeechTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("cash"), TEXT(R"({"do":"rule_fact","owner":"bo","key":"gold","value":7})"));
	const auto Start = DB.Send(TEXT("lobby"), TEXT(R"({"do":"dialogue_start","session":"lobby","membership":"a","role":"leader",
		"members":[{"player":"bo","membership":"b","role":"payer"}],
		"texts":{"hello":{"en":"Welcome"},"terms":{"en":"Balance {gold}","fr":"Solde {gold}"}},
		"nodes":{"start":{"type":"start","next":"talk"},"talk":{"type":"line","text":"hello","speaker":"guide","memory":"visit",
		"by_role":{"payer":{"text":"terms","words":{"gold":{"key":"gold"}}}},"next":"end"},"end":{"type":"end"}}})"));
	TestFalse(TEXT("No private words for leader"), Parse(Start.Output)->HasField(TEXT("words")));
	const TCHAR* Replay = TEXT(R"({"do":"dialogue_replay","session":"lobby","membership":"b","step":2,"culture":"fr"})");
	DB.Send(TEXT("unheard"), Replay, 0, TEXT("unknown_line"), TEXT("bo"));
	const TCHAR* Deliver = TEXT(R"({"do":"dialogue_deliver","session":"lobby","membership":"b","step":2,"listener":"bo"})");
	const auto Heard = DB.Send(TEXT("heard"), Deliver);
	TestEqual(TEXT("Role-specific text"), Str(*Parse(Heard.Output), TEXT("localized")), FString(TEXT("Balance 7")));
	DB.Send(TEXT("change"), TEXT(R"({"do":"rule_fact","owner":"bo","key":"gold","value":19})"));
	DB.Send(TEXT("continue"), TEXT(R"({"do":"dialogue_continue","session":"lobby","membership":"a","step":2,"offer":1})"));
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Delivery receipt"), DB.Send(TEXT("heard"), Deliver).bReplay);
	DB.Send(TEXT("late"), Deliver, 0, TEXT("unknown_line"));
	DB.Send(TEXT("borrowed"), Replay, 0, TEXT("not_member"));
	const auto Again = DB.Send(TEXT("replay"), Replay, 0, TEXT(""), TEXT("bo"));
	TestEqual(TEXT("Replay original words in another culture"), Str(*Parse(Again.Output), TEXT("localized")), FString(TEXT("Solde 7")));
	const auto Count = DB.Send(TEXT("times"), TEXT(R"({"do":"dialogue_times","key":"visit"})"), 0, TEXT(""), TEXT("bo"));
	TestEqual(TEXT("One authorized hearing"), Int(*Parse(Count.Output), TEXT("count")), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueAmbientShuffleTest, "UnrealExtendedSQLGameplay.Dialogue.AmbientShuffle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueAmbientShuffleTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	auto Say = [&](const TCHAR* Key, int64 Time, const TCHAR* Failure = TEXT(""))
	{
		const FString Plan = FString::Printf(TEXT(R"({"do":"dialogue_say_line","occurrence":"%s","key":"welcome","variants":["dawn","day"],
			"texts":{"dawn":{"en":"Dawn","fr":"Matin"},"day":{"en":"Day","fr":"Jour"}},"cooldown":10,"cap":2})"), Key);
		return DB.Send(Key, *Plan, Time, Failure);
	};
	const auto First = Say(TEXT("one"), 0);
	const auto Count = DB.Send(TEXT("none"), TEXT(R"({"do":"dialogue_times","key":"welcome"})"));
	TestEqual(TEXT("Scheduling is silent"), Int(*Parse(Count.Output), TEXT("count")), int64(0));
	DB.Send(TEXT("deliver"), TEXT(R"({"do":"dialogue_deliver","occurrence":"one"})"));
	Say(TEXT("early"), 9, TEXT("line_unavailable"));
	if (!DB.Reopen()) return false;
	const auto Second = Say(TEXT("two"), 10);
	TestTrue(TEXT("Deck persists and failed schedule does not consume"), Str(*Parse(First.Output), TEXT("text")) != Str(*Parse(Second.Output), TEXT("text")));
	DB.Send(TEXT("deliver_two"), TEXT(R"({"do":"dialogue_deliver","occurrence":"two"})"), 10);
	Say(TEXT("capped"), 20, TEXT("line_unavailable"));
	DB.Send(TEXT("dupe"), TEXT(R"({"do":"dialogue_deliver","occurrence":"one"})"), 20, TEXT("line_unavailable"));
	const auto Old = DB.Send(TEXT("culture"), TEXT(R"({"do":"dialogue_replay","occurrence":"one","culture":"fr"})"), 20);
	TestEqual(TEXT("Archived translation"), Str(*Parse(Old.Output), TEXT("localized")),
		Str(*Parse(First.Output), TEXT("text")) == TEXT("day") ? FString(TEXT("Jour")) : FString(TEXT("Matin")));
	TestEqual(TEXT("One delivery per occurrence"), Int(*Parse(DB.Send(TEXT("final"), TEXT(R"({"do":"dialogue_times","key":"welcome"})"), 20).Output), TEXT("count")), int64(2));
	return true;
}
#endif
