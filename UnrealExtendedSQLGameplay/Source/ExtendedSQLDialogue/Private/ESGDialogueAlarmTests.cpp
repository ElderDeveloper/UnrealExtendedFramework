// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueAlarmTest, "UnrealExtendedSQLGameplay.Dialogue.NextLook",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** The alarm asks after every commit when a talk wants to be looked at. It must find every change that concerns an
 * offer, name a time that stands still until something happens, and not read a talk again that nothing concerns. */
bool FESGDialogueAlarmTest::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture F{*this};
	F.Execute(TEXT(R"({"do":[{"do":"rule_fact","owner":"dock","key":"fare","value":5},{"do":"rule_fact","owner":"bo","key":"pass","value":1},{"do":"rule_group","group":"crew","member":"bo","joined":true},
		{"do":"dialogue_start","session":"s","membership":"a","members":[{"player":"bo","membership":"b"}],"nodes":{"start":{"type":"start","next":"m"},
		"m":{"type":"line","text":"q","decides":"vote","timeout":5000,"late":"x","actor":"town","words":{"n":{"key":"fare","owner":"dock"}},"options":["o","p","r"],
			"interrupts":[{"priority":1,"when":{"ask":"rule_read","key":"bell","is":1},"to":"x"}]},
		"o":{"type":"option","button":"a","guard":{"key":"pass"},"next":"x"},"p":{"type":"option","button":"b","next":"x"},
		"r":{"type":"option","button":"c","when":{"ask":"rule_count","event":"horn","at_least":1},"next":"x"},"x":{"type":"end"}}}]})"), 100);
	auto Next = [&](int64 Now) { return Dialogue::NextLook(*F.State, Now); };
	TestEqual(TEXT("Only the deadline"), Next(100), int64(5100));
	// Two looks at one state are one answer, also after work that has nothing to do with the talk.
	F.Execute(TEXT(R"({"do":"rule_change","owner":"market","key":"apples","amount":1})"), 150);
	TestEqual(TEXT("Nothing changed for the talk"), Next(150), int64(5100));
	struct FCase { const TCHAR* What; const TCHAR* Plan; };
	const FCase Cases[] = {
		{TEXT("a word of the question"), TEXT(R"({"do":"rule_fact","owner":"dock","key":"fare","value":7})")},
		{TEXT("a guard of one member"), TEXT(R"({"do":"rule_fact","owner":"bo","key":"pass","value":0})")},
		{TEXT("a question about events"), TEXT(R"({"do":"rule_emit","event":"horn"})")}};
	int64 Now = 200;
	for (const auto& Case : Cases)
	{
		const int64 Before = Next(Now);
		F.Execute(Case.Plan, Now += 100, TEXT("host"));
		const int64 Due = Next(Now);
		TestTrue(FString(TEXT("Due at once: ")) + Case.What, Before == 5100 && Due >= 0 && Due < Now);
		TestEqual(FString(TEXT("The time stands still: ")) + Case.What, Next(Now + 50), Due);
		F.Execute(TEXT(R"({"do":"dialogue_advance"})"), Now, TEXT("alarm"));
		TestEqual(FString(TEXT("Settled: ")) + Case.What, Int(*F.Result, TEXT("count")), int64(1));
		TestEqual(FString(TEXT("Quiet again: ")) + Case.What, Next(Now), int64(5100));
		F.Execute(TEXT(R"({"do":"dialogue_advance"})"), Now, TEXT("alarm"));
		TestEqual(FString(TEXT("Nothing left: ")) + Case.What, Int(*F.Result, TEXT("count")), int64(0));
	}
	// The interrupt is about somebody who is no member.
	F.Execute(TEXT(R"({"do":"rule_fact","owner":"town","key":"bell","value":1})"), Now += 100, TEXT("host"));
	TestTrue(TEXT("Due at once: an interrupt"), Next(Now) < Now);
	F.Execute(TEXT(R"({"do":"dialogue_advance"})"), Now, TEXT("alarm"));
	TestEqual(TEXT("No open talk, no alarm"), Next(Now), int64(-1));

	// An author put a running clock into the words. The offers change with every look, but not without an end.
	F.Execute(TEXT(R"({"do":"dialogue_start","session":"clock","membership":"c","nodes":{"start":{"type":"start","next":"m"},
		"m":{"type":"line","text":"q","words":{"n":{"key":"tick","owner":"dock"}},"options":["o"]},"o":{"type":"option","button":"a","next":"x"},"x":{"type":"end"}}})"), Now);
	int32 Renewed = 0;
	for (int32 I = 1; I <= 40; ++I)
	{
		F.Execute(FString::Printf(TEXT(R"({"do":"rule_fact","owner":"dock","key":"tick","value":%d})"), I), ++Now, TEXT("host"));
		if (const int64 Due = Next(Now); Due < 0 || Due > Now) continue;
		F.Execute(TEXT(R"({"do":"dialogue_advance"})"), Now, TEXT("alarm"));
		++Renewed;
	}
	TestEqual(TEXT("Eight new offers within a second"), Renewed, 8);
	TestTrue(TEXT("The next one waits for the next second"), Next(Now) > Now && Next(Now) <= Now + 1000);
	TestTrue(TEXT("Then it is due"), Next(Now + 1000) <= Now + 1000);
	F.Execute(TEXT(R"({"do":"dialogue_end","session":"clock"})"), Now, TEXT("host"));

	// Two other ways to name a fact, a value of the talk that stands for its owner, and somebody of a group that does not
	// exist yet. Each time something else happens first, so that the last look is remembered.
	const TCHAR* Bells[] = {TEXT(R"({"ask":"rule_fact","fact":"bell","owner":"church","is":1})"), TEXT(R"({"ask":"rule_word","fact":"bell","owner":"church","is":"rings"})"),
		TEXT(R"({"ask":"rule_read","key":"bell","owner":{"local":"tower"},"is":1})"), TEXT(R"({"each":{"ask":"rule_read","key":"bell","owner":"@member","is":1},"group":"ringers","at_least":1})")};
	const TCHAR* Rings[] = {TEXT(R"({"do":"rule_fact","owner":"church","key":"bell","value":1})"), TEXT(R"({"do":"rule_word","owner":"church","key":"bell","value":"rings"})"),
		TEXT(R"({"do":"rule_fact","owner":"church","key":"bell","value":1})"), TEXT(R"({"do":[{"do":"rule_group","group":"ringers","member":"church","joined":true},{"do":"rule_fact","owner":"church","key":"bell","value":1}]})")};
	for (int32 I = 0; I < 4; ++I)
	{
		World::FFixture Town{*this};
		Town.Execute(FString::Printf(TEXT(R"({"do":"dialogue_start","session":"s","membership":"a","args":{"tower":"church"},"nodes":{"start":{"type":"start","inputs":{"tower":"id"},"next":"l"},
			"l":{"type":"line","text":"quiet","next":"x","interrupts":[{"priority":1,"when":%s,"to":"x"}]},"x":{"type":"end"}}})"), Bells[I]), 10);
		auto Due = [&] { return Dialogue::NextLook(*Town.State, 100); };
		TestEqual(FString(TEXT("Quiet: ")) + Bells[I], Due(), int64(-1));
		Town.Execute(TEXT(R"({"do":"rule_change","owner":"market","key":"apples","amount":1})"), 20);
		TestEqual(FString(TEXT("Still quiet: ")) + Bells[I], Due(), int64(-1));
		Town.Execute(Rings[I], 30);
		TestEqual(FString(TEXT("Heard: ")) + Bells[I], Due(), int64(10));
	}

	// Loose lines leave their queue when their time is over, and at once when they were heard often enough.
	World::FFixture Street{*this};
	auto Leaves = [&](int64 At) { return Dialogue::NextLook(*Street.State, At); };
	Street.Execute(TEXT(R"({"do":[{"do":"dialogue_say_line","occurrence":"o1","text":"horn","key":"horn"},{"do":"dialogue_say_line","occurrence":"o2","text":"bell","key":"bell","ttl":500},{"do":"dialogue_say_line","occurrence":"o3","text":"bell","key":"bell","ttl":900}]})"), 100);
	TestEqual(TEXT("The first that runs out"), Leaves(100), int64(600));
	Street.Execute(TEXT(R"({"do":"dialogue_deliver","occurrence":"o2"})"), 200);
	TestEqual(TEXT("Then the next"), Leaves(200), int64(1000));
	Street.Execute(TEXT(R"({"do":"dialogue_advance"})"), 1000, TEXT("alarm"));
	TestEqual(TEXT("One is gone"), Int(*Street.Result, TEXT("count")), int64(1));
	TestEqual(TEXT("One may wait for ever"), Leaves(1000), int64(-1));
	Street.Execute(TEXT(R"({"do":[{"do":"dialogue_say_line","occurrence":"o4","text":"once","key":"once","cap":1},{"do":"dialogue_say_line","occurrence":"o5","text":"once","key":"once","cap":1}]})"), 1100);
	TestEqual(TEXT("Both can still be heard"), Leaves(1100), int64(-1));
	Street.Execute(TEXT(R"({"do":"dialogue_deliver","occurrence":"o4"})"), 1200);
	TestEqual(TEXT("The other one never will"), Leaves(1200), int64(1100));
	Street.Execute(TEXT(R"({"do":"dialogue_lines"})"), 1200);
	TestTrue(TEXT("Nobody is asked to play it"), Obj(*Street.Result, TEXT("lines"))->HasField(TEXT("o1")) && !Obj(*Street.Result, TEXT("lines"))->HasField(TEXT("o5")));
	Street.Execute(TEXT(R"({"do":"dialogue_advance"})"), 1200, TEXT("alarm"));
	TestEqual(TEXT("Quiet street"), Leaves(1200), int64(-1));
	return true;
}
#endif
