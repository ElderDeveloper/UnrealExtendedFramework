// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueCalledScenesTest, "UnrealExtendedSQLGameplay.Dialogue.CalledScenes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueCalledScenesTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const TCHAR* Start = TEXT(R"({"do":"dialogue_start","session":"road","membership":"m","seed":44,"args":{"base":5},
		"texts":{"offer":{"en":"Fare {price}","fr":"Tarif {price}"}},
		"nodes":{
			"start":{"type":"start","inputs":{"base":"integer"},"next":"first"},
			"first":{"type":"call","entry":"charm","args":{"price":3},"returns":{"tier":"integer"},"next":"second"},
			"second":{"type":"call","entry":"charm","args":{"price":{"local":"base"}},"returns":{"tier":"integer"},"next":"terms"},
			"charm":{"type":"roll","inputs":{"price":"integer"},"bonus":3,"threshold":12,"yes":"review","no":"review"},
			"review":{"type":"line","text":"offer","words":{"price":{"local":"price"}},"next":"return"},
			"return":{"type":"end","values":{"tier":{"local":"price"}}},
			"terms":{"type":"check","tests":[
				{"priority":20,"when":{"local":"tier","is":5},"to":"reject"},
				{"priority":10,"when":{"local":"tier","is":5},"to":"menu"}],"no":"reject"},
			"menu":{"type":"line","options":["buy"]},
			"buy":{"type":"option","button":"ticket","next":"commit"},
			"commit":{"type":"step","actions":[{"do":"rule_change","key":"price","amount":{"local":"tier"}}],"next":"finish"},
			"finish":{"type":"end","outcome":"crossed","complete":true},"reject":{"type":"end"}
		}})");
	auto CheckRoll = [&](const FESGResult& Reply, int64 Step)
	{
		int32 Count = 0;
		for (const auto& V : Reply.Events)
		{
			const auto& Event = *V->AsObject();
			if (Str(Event, TEXT("event")) != TEXT("dialogue_rolled")) continue;
			++Count;
			TestEqual(TEXT("Draw step"), Int(Event, TEXT("step")), Step);
			const int64 Die = Int(Event, TEXT("die"));
			TestTrue(TEXT("D20 bounds"), Die >= 1 && Die <= 20);
			TestEqual(TEXT("Inclusive threshold"), Bool(Event, TEXT("passed")), Die + 3 >= 12);
		}
		TestEqual(TEXT("One draw per invocation"), Count, 1);
	};
	const auto First = DB.Send(TEXT("first"), Start);
	CheckRoll(First, 3);
	TestEqual(TEXT("First call local"), Str(*Parse(First.Output), TEXT("localized")), FString(TEXT("Fare 3")));
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Start replay never rerolls"), DB.Send(TEXT("first"), Start).bReplay);
	const auto Second = DB.Send(TEXT("next"), TEXT(R"({"do":"dialogue_continue","session":"road","membership":"m","step":4,"offer":1})"));
	CheckRoll(Second, 7);
	TestEqual(TEXT("Second call used restored caller local"), Str(*Parse(Second.Output), TEXT("localized")), FString(TEXT("Fare 5")));
	if (!DB.Reopen()) return false;
	const auto Recovered = DB.Send(TEXT("resume"), TEXT(R"({"do":"dialogue_join","session":"road","membership":"m","culture":"fr"})"));
	TestEqual(TEXT("Resume after culture change"), Str(*Parse(Recovered.Output), TEXT("localized")), FString(TEXT("Tarif 5")));
	const auto Menu = DB.Send(TEXT("menu"), TEXT(R"({"do":"dialogue_continue","session":"road","membership":"m","step":8,"offer":2})"));
	TestEqual(TEXT("Lower priority number wins"), Arr(*Parse(Menu.Output), TEXT("options")).Num(), 1);
	const auto Finish = DB.Send(TEXT("choose"), TEXT(R"({"do":"dialogue_choose","session":"road","membership":"m","step":11,"offer":3,"edge":"buy"})"));
	TestEqual(TEXT("Terminal end alone completes"), Str(*Parse(Finish.Output), TEXT("outcome")), FString(TEXT("crossed")));
	TestEqual(TEXT("Typed return applied"), Int(*Parse(DB.Send(TEXT("read"), TEXT(R"({"do":"rule_read","key":"price"})")).Output), TEXT("value")), int64(5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueInvalidScenesTest, "UnrealExtendedSQLGameplay.Dialogue.InvalidScenes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueInvalidScenesTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("missing"), TEXT(R"({"do":"dialogue_start","session":"a","membership":"m","nodes":{
		"start":{"type":"start","next":"call"},"call":{"type":"call","entry":"page","next":"deleted"},"page":{"type":"end"}}})"), 0, TEXT("invalid_dialogue"));
	DB.Send(TEXT("automatic"), TEXT(R"({"do":"dialogue_start","session":"a","membership":"m","nodes":{
		"start":{"type":"start","next":"menu"},"menu":{"type":"line","options":["go"],"empty":"start"},
		"go":{"type":"option","button":"yes","next":"end","only":"bob"},"end":{"type":"end"}}})"), 0, TEXT("invalid_dialogue"));
	DB.Send(TEXT("mixed"), TEXT(R"({"do":"dialogue_start","session":"a","membership":"m","nodes":{
		"start":{"type":"start","next":"menu"},"menu":{"type":"line","options":["go"],"next":"end"},
		"go":{"type":"option","button":"yes","next":"end"},"end":{"type":"end"}}})"), 0, TEXT("invalid_dialogue"));
	DB.Send(TEXT("tie"), TEXT(R"({"do":"dialogue_start","session":"a","membership":"m","nodes":{
		"start":{"type":"start","next":"check"},"check":{"type":"check","no":"end","tests":[
			{"priority":1,"when":{"ask":"rule_read","key":"gold","is":1},"to":"end"},
			{"priority":1,"when":{"ask":"rule_read","key":"gold","is":2},"to":"end"}]},"end":{"type":"end"}}})"), 0, TEXT("invalid_dialogue"));
	DB.Send(TEXT("inputs"), TEXT(R"({"do":"dialogue_start","session":"a","membership":"m","nodes":{
		"start":{"type":"start","next":"call"},"call":{"type":"call","entry":"page","args":{"x":true},"next":"finish"},
		"page":{"type":"end","inputs":{"x":"integer"}},"finish":{"type":"end"}}})"), 0, TEXT("invalid_dialogue"));
	DB.Send(TEXT("outputs"), TEXT(R"({"do":"dialogue_start","session":"a","membership":"m","nodes":{
		"start":{"type":"start","next":"call"},"call":{"type":"call","entry":"page","returns":{"tier":"integer"},"next":"finish"},
		"page":{"type":"end","values":{"tier":false}},"finish":{"type":"end"}}})"), 0, TEXT("invalid_return"));
	DB.Send(TEXT("unreachable"), TEXT(R"({"do":"dialogue_start","session":"a","membership":"m","nodes":{
		"start":{"type":"start","next":"finish"},"unused":{"type":"end"},"finish":{"type":"end"}}})"), 0, TEXT("invalid_dialogue"));
	DB.Send(TEXT("bad_translation"), TEXT(R"({"do":"dialogue_start","session":"a","membership":"m",
		"texts":{"fare":{"en":"Fare {amount}","fr":"Tarif {price}"}},"nodes":{
		"start":{"type":"start","next":"line"},"line":{"type":"line","text":"fare","words":{"amount":3},"next":"end"},"end":{"type":"end"}}})"), 0, TEXT("invalid_translation"));
	return true;
}
#endif
