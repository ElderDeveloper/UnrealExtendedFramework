// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueLargestVoteTest, "UnrealExtendedSQLGameplay.Dialogue.LargestVote",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** The largest talk that a graph allows: every seat taken, every button with a fact, a question and a word of its own. */
bool FESGDialogueLargestVoteTest::RunTest(const FString&)
{
	using namespace ESG;
	constexpr int32 Voters = 64, Buttons = 32;
	World::FFixture F{*this};
	auto Menu = [&](const TCHAR* Name, const TCHAR* Prefix, const TCHAR* To)
	{
		FString Options, Nodes;
		for (int32 I = 0; I < Buttons; ++I)
		{
			Options += FString::Printf(TEXT("%s\"%s%d\""), I ? TEXT(",") : TEXT(""), Prefix, I);
			Nodes += FString::Printf(TEXT(R"(,"%s%d":{"type":"option","button":"b%d","next":"%s","guard":{"key":"pass","owner":"dock"},"when":{"ask":"rule_read","key":"fare","owner":"dock","at_least":%d},"words":{"n":{"key":"fare","owner":"dock"}}})"), Prefix, I, I, To, I ? 1 : 0);
		}
		return FString::Printf(TEXT(R"("%s":{"type":"line","text":"question","decides":"vote","timeout":1000,"late":"done","words":{"n":{"key":"fare","owner":"dock"}},"options":[%s]}%s)"), Name, *Options, *Nodes);
	};
	FString Members;
	for (int32 I = 1; I < Voters; ++I) Members += FString::Printf(TEXT("%s{\"player\":\"p%d\",\"membership\":\"m%d\"}"), I > 1 ? TEXT(",") : TEXT(""), I, I);
	F.Execute(TEXT(R"({"do":[{"do":"rule_fact","owner":"dock","key":"pass","value":1},{"do":"rule_fact","owner":"dock","key":"fare","value":5}]})"));

	// The times are for the reader of the log. A slow machine is no failure.
	auto Play = [&](const TCHAR* What, const FString& Plan, const FString& Who, int64 Now)
	{
		FESGRequest Request;
		Request.Scope = TEXT("test_world");
		Request.Issuer = Who;
		Request.Request = TEXT("large_") + LexToString(++F.Step);
		Request.Now = Now;
		const auto Input = Parse(Plan);
		const double Start = FPlatformTime::Seconds();
		const auto Out = Evaluate(Request, *Input, F.State);
		const double Spent = (FPlatformTime::Seconds() - Start) * 1000;
		TestTrue(FString(What) + TEXT(" ") + Out.Reason, Out.bAccepted);
		TestTrue(FString(What) + TEXT(" fits into one plan"), Out.Events.Num() <= 256);
		const auto* Rows = Obj(*F.State, TEXT("dialogue"));
		const auto* Open = Rows ? Obj(*Rows, TEXT("sessions")) : nullptr;
		const auto* Talk = Open ? Obj(*Open, TEXT("big")) : nullptr;
		const int32 Size = Talk ? Json(*Talk).Len() : 0;
		TestTrue(FString(What) + TEXT(" fits into its row"), Size < 1048576);
		AddInfo(FString::Printf(TEXT("%s: %.1f ms, %d events, row %d characters"), What, Spent, Out.Events.Num(), Size));
		return Parse(Out.Output);
	};
	Play(TEXT("start"), FString::Printf(TEXT(R"({"do":"dialogue_start","session":"big","membership":"a","members":[%s],"nodes":{"start":{"type":"start","next":"ask"},%s,%s,"done":{"type":"end"}}})"),
		*Members, *Menu(TEXT("ask"), TEXT("o"), TEXT("again")), *Menu(TEXT("again"), TEXT("r"), TEXT("done"))), TEXT("alice"), 1);
	auto Vote = [&](const TCHAR* What, int32 Seat, int32 Step, int32 Offer, const TCHAR* Edge, int64 Now)
	{
		return Play(What, FString::Printf(TEXT(R"({"do":"dialogue_choose","session":"big","membership":"%s","step":%d,"offer":%d,"edge":"%s"})"), Seat ? *FString::Printf(TEXT("m%d"), Seat) : TEXT("a"), Step, Offer, Edge),
			Seat ? FString::Printf(TEXT("p%d"), Seat) : FString(TEXT("alice")), Now);
	};
	Vote(TEXT("first ballot"), 0, 2, 1, TEXT("o0"), 2);
	const auto Shown = Play(TEXT("view"), TEXT(R"({"do":"dialogue_view","session":"big"})"), TEXT("p1"), 2);
	TestEqual(TEXT("Every button is there"), Arr(*Shown, TEXT("options")).Num(), Buttons);
	Play(TEXT("nothing is due"), TEXT(R"({"do":"dialogue_advance"})"), TEXT("alarm"), 2);
	// The fare changes: every offer is another one now, and no ballot counts any more.
	F.Execute(TEXT(R"({"do":"rule_fact","owner":"dock","key":"fare","value":7})"), 3);
	TestEqual(TEXT("The alarm finds the change"), Int(*Play(TEXT("new fare for all"), TEXT(R"({"do":"dialogue_advance"})"), TEXT("alarm"), 3), TEXT("count")), int64(1));
	Play(TEXT("refresh"), TEXT(R"({"do":"dialogue_refresh","session":"big","step":2})"), TEXT("host"), 4);
	Play(TEXT("transfer"), TEXT(R"({"do":"dialogue_transfer","session":"big","membership":"a","step":2,"to":"p1"})"), TEXT("alice"), 5);
	for (int32 I = 0; I < Voters - 1; ++I)
		F.Execute(FString::Printf(TEXT(R"({"do":"dialogue_choose","session":"big","membership":"%s","step":2,"offer":4,"edge":"o%d"})"), I ? *FString::Printf(TEXT("m%d"), I) : TEXT("a"), I % Buttons), 6, I ? FString::Printf(TEXT("p%d"), I) : FString(TEXT("alice")));
	Vote(TEXT("last ballot"), Voters - 1, 2, 4, TEXT("o1"), 7);
	for (int32 I = 0; I < Voters / 2; ++I)
		F.Execute(FString::Printf(TEXT(R"({"do":"dialogue_choose","session":"big","membership":"%s","step":4,"offer":5,"edge":"r%d"})"), I ? *FString::Printf(TEXT("m%d"), I) : TEXT("a"), I), 8, I ? FString::Printf(TEXT("p%d"), I) : FString(TEXT("alice")));
	TestEqual(TEXT("The deadline counts half of them"), Int(*Play(TEXT("deadline"), TEXT(R"({"do":"dialogue_advance"})"), TEXT("alarm"), 2000), TEXT("count")), int64(1));
	F.Execute(TEXT(R"({"do":"dialogue_view","session":"big"})"), 2000, TEXT("p5"));
	TestEqual(TEXT("Everybody was told"), Str(*F.Result, TEXT("outcome")), FString(TEXT("done")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueFinishedTalksTest, "UnrealExtendedSQLGameplay.Dialogue.FinishedTalks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** A town that has talked for years. A talk that is over leaves its texts and its graph behind. */
bool FESGDialogueFinishedTalksTest::RunTest(const FString&)
{
	using namespace ESG;
	constexpr int32 Talks = 300;
	World::FFixture F{*this};
	FString Texts;
	for (int32 I = 0; I < 6; ++I) Texts += FString::Printf(TEXT("%s\"t%d\":{\"en\":\"%s\"}"), I ? TEXT(",") : TEXT(""), I, *FString::ChrN(3900, TEXT('x')));
	int64 Said = 0;
	for (int32 I = 0; I < Talks; ++I)
	{
		const FString Plan = FString::Printf(TEXT(R"({"do":"dialogue_start","session":"talk%d","membership":"m%d","texts":{%s},"nodes":{"start":{"type":"start","next":"e"},"e":{"type":"end","outcome":"ok"}}})"), I, I, *Texts);
		Said += Plan.Len();
		F.Execute(Plan);
	}
	const int64 Kept = Json(*F.State).Len();
	AddInfo(FString::Printf(TEXT("%d finished talks: %lld characters were said, %lld are kept"), Talks, Said, Kept));
	TestTrue(TEXT("More was said than a world can hold"), Said > 4 * 1024 * 1024);
	TestTrue(TEXT("What is left is small"), Kept < Talks * 1024);
	auto Finished = [&]
	{
		F.Execute(TEXT(R"({"do":"rule_usage"})"));
		return Int(*Obj(*F.Result, TEXT("families")), TEXT("dialogue/finished"));
	};
	TestEqual(TEXT("Every talk has a small record"), Finished(), int64(Talks));

	// The host names a date. What was over before it leaves, and its names are free again.
	F.Execute(TEXT(R"({"do":"rule_prune","before":0,"feature":"dialogue"})"));
	TestEqual(TEXT("Nothing is older"), Int(*F.Result, TEXT("count")), int64(0));
	F.Execute(TEXT(R"({"do":"dialogue_start","session":"late","membership":"z","nodes":{"start":{"type":"start","next":"l"},"l":{"type":"line","text":"hi","next":"e"},"e":{"type":"end"}}})"), 1000);
	F.Execute(TEXT(R"({"do":"rule_prune","before":1000,"feature":"dialogue","limit":1000})"), 1000);
	TestEqual(TEXT("All of them leave"), Int(*Obj(*F.Result, TEXT("removed")), TEXT("dialogue/finished")), int64(Talks));
	TestEqual(TEXT("No record is left"), Finished(), int64(0));
	F.Execute(TEXT(R"({"do":"dialogue_view","session":"late"})"), 1000);
	TestEqual(TEXT("An open talk stays"), Str(*F.Result, TEXT("phase")), FString(TEXT("waiting")));
	F.Execute(TEXT(R"({"do":"dialogue_start","session":"talk0","membership":"m0","nodes":{"start":{"type":"start","next":"l"},"l":{"type":"line","text":"hi","next":"e"},"e":{"type":"end"}}})"), 1000, TEXT("bo"));
	return true;
}
#endif
