// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueLuckTest, "UnrealExtendedSQLGameplay.Dialogue.Luck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

/** Dice that no player can work out, repeat or throw again, and dice that an author has fixed. */
bool FESGDialogueLuckTest::RunTest(const FString&)
{
	using namespace ESG;
	static const TCHAR* Loop = TEXT(R"("nodes":{"start":{"type":"start","next":"r"},"r":{"type":"roll","die":1000,"reveal":["die"],"yes":"l","no":"l"},
		"l":{"type":"line","text":"again","next":"r"}})");
	auto Rolls = [&](World::FFixture& F, const FString& Session, const FString& More, int64 Now)
	{
		FString Out;
		F.Execute(FString::Printf(TEXT(R"({"do":"dialogue_start","session":"%s","membership":"a",%s%s})"), *Session, *More, Loop), Now);
		for (int32 I = 0; I < 8; ++I)
		{
			const auto* Roll = Obj(*F.Result, TEXT("roll"));
			Out += LexToString(Roll ? Int(*Roll, TEXT("die")) : 0) + TEXT(" ");
			F.Execute(FString::Printf(TEXT(R"({"do":"dialogue_continue","session":"%s","membership":"a","step":%lld,"offer":%lld})"), *Session, Int(*F.Result, TEXT("step")), Int(*F.Result, TEXT("offer"))), Now);
		}
		F.Execute(FString::Printf(TEXT(R"({"do":"dialogue_leave","session":"%s","membership":"a"})"), *Session), Now);
		return Out;
	};
	World::FFixture F{*this};
	const auto First = Rolls(F, TEXT("lucky"), {}, 100);
	F.Execute(TEXT(R"({"do":"rule_prune","before":200,"feature":"dialogue"})"), 300, TEXT("host"));
	TestNotEqual(TEXT("A name that comes back does not bring its luck back"), Rolls(F, TEXT("lucky"), {}, 400), First);
	TestEqual(TEXT("With a seed the dice are always the same"), Rolls(F, TEXT("one"), TEXT("\"seed\":7,"), 500), Rolls(F, TEXT("two"), TEXT("\"seed\":7,"), 600));

	// Whoever is refused behind a die may try again, but the die has fallen.
	F.Execute(TEXT(R"({"do":"dialogue_start","session":"toll","membership":"a","members":[{"player":"bo","membership":"b"}],"nodes":{"start":{"type":"start","next":"m"},
		"m":{"type":"line","text":"q","decides":"anyone","options":["go"]},"go":{"type":"option","button":"go","next":"r"},
		"r":{"type":"roll","die":1000,"threshold":1,"yes":"pay","no":"pay","save_as":"die"},"pay":{"type":"step","actor":"alice","actions":[{"do":"rule_change","key":"gold","amount":-1},{"do":"rule_change","key":"die","amount":{"local":"die"}}],"next":"x"},"x":{"type":"end"}}})"), 700);
	F.Execute(TEXT(R"({"do":"dialogue_choose","session":"toll","membership":"a","step":2,"offer":1,"edge":"go"})"), 700, TEXT("alice"), TEXT("insufficient"));
	F.Execute(TEXT(R"({"do":"rule_change","key":"gold","amount":5})"), 700);
	auto DieOf = [&](const TCHAR* Player, const TCHAR* Membership, int64 Now)
	{
		World::FFixture Copy{*this};
		Copy.State = F.State;
		Copy.Execute(FString::Printf(TEXT(R"({"do":"dialogue_choose","session":"toll","membership":"%s","step":2,"offer":1,"edge":"go"})"), Membership), Now, Player);
		Copy.Execute(TEXT(R"({"do":"rule_read","owner":"alice","key":"die"})"), Now);
		return Int(*Copy.Result, TEXT("value"));
	};
	const int64 Die = DieOf(TEXT("alice"), TEXT("a"), 800);
	TestTrue(TEXT("A die was thrown"), Die >= 1 && Die <= 1000);
	TestEqual(TEXT("Another request throws the same"), DieOf(TEXT("alice"), TEXT("a"), 900), Die);
	TestEqual(TEXT("Another member throws the same"), DieOf(TEXT("bo"), TEXT("b"), 901), Die);

	// A start that was refused has not happened. Under another name and at another time the first die is the same.
	auto FirstDie = [&](const TCHAR* Session, int64 Now)
	{
		World::FFixture Copy{*this};
		Copy.State = F.State;
		Copy.Execute(FString::Printf(TEXT(R"({"do":"dialogue_start","session":"%s","membership":"z",%s})"), Session, Loop), Now, TEXT("cara"));
		return Int(*Obj(*Copy.Result, TEXT("roll")), TEXT("die"));
	};
	TestEqual(TEXT("The luck of the next talk is waiting"), FirstDie(TEXT("try_one"), 950), FirstDie(TEXT("try_two"), 960));

	F.Execute(TEXT(R"({"do":"dialogue_end","session":"toll"})"), 970, TEXT("host"));
	// A chance inside a step hangs on the talk too, not on the name that a player gives it.
	auto Wins = [&](int64 Now)
	{
		FString Out;
		for (int32 I = 0; I < 40; ++I)
		{
			F.Execute(FString::Printf(TEXT(R"({"do":[{"do":"rule_fact","key":"win","value":0},{"do":"dialogue_start","session":"wheel_%d","membership":"a","nodes":{"start":{"type":"start","next":"t"},
				"t":{"type":"step","actions":[{"when":{"chance":0.5},"then":[{"do":"rule_change","key":"win","amount":1}]}],"next":"x"},"x":{"type":"end"}}}]})"), I), Now);
			F.Execute(TEXT(R"({"do":"rule_read","key":"win"})"), Now);
			Out += Int(*F.Result, TEXT("value")) ? TEXT("+") : TEXT("-");
		}
		return Out;
	};
	const FString Before = Wins(1000);
	F.Execute(TEXT(R"({"do":"rule_prune","before":2000,"feature":"dialogue"})"), 3000, TEXT("host"));
	TestNotEqual(TEXT("Forty names have other luck the next time"), Wins(4000), Before);

	// Open talks of the first release. One was started with a seed, the other without, and then every stream began at zero.
	for (const int32 Seed : {77, 0})
	{
		World::FFixture Old{*this};
		FRandomStream Stream(Seed);
		for (int32 I = 0; I < 5; ++I) Stream.RandHelper(20);
		const int32 Saved = Stream.GetCurrentSeed();
		Old.State = Parse(FString::Printf(TEXT(R"({"dialogue":{"sessions":{"s":{"admissions":{"a":"alice"},"after_load":"continue","ends_at":0,"entry":"start","graph_version":1,"leader":"alice","locals":{},
			"members":{"alice":{"edges":[],"joined":1,"joined_at":0,"membership":"a","observer":false,"speech":{"text":"hi"}}},"node":"l",
			"nodes":{"start":{"type":"start","next":"l"},"l":{"type":"line","text":"hi","next":"r"},"r":{"type":"roll","yes":"m","no":"m"},"m":{"type":"line","text":"more","next":"x"},"x":{"type":"end"}},
			"offer":1,"phase":"waiting","seed":%d,"session":"s","step":2,"text":"hi","visits":{"start":1,"l":1}}}}})"), Saved));
		Old.Execute(TEXT(R"({"do":"dialogue_continue","session":"s","membership":"a","step":2,"offer":1})"), 10);
		const auto* Talk = Obj(*Obj(*Obj(*Old.State, TEXT("dialogue")), TEXT("sessions")), TEXT("s"));
		const int64 Fallen = Int(*Obj(*Obj(*Talk, TEXT("rolls")), TEXT("3")), TEXT("die"));
		if (Seed)
		{
			TestEqual(TEXT("The stream of an author goes on"), Fallen, int64(Stream.RandHelper(20) + 1));
			TestEqual(TEXT("And is saved behind the die"), Int(*Talk, TEXT("seed")), int64(Stream.GetCurrentSeed()));
		}
		else TestTrue(TEXT("Nobody follows a stream that begins at zero in every talk"), Fallen >= 1 && Fallen <= 20 && Int(*Talk, TEXT("seed")) == Saved);
	}
	return true;
}
#endif
