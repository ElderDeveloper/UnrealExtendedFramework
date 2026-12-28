// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootTestKit.h"
#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootEmptyWinner, "UnrealExtendedSQLGameplay.Loot.EmptyWinnerCounts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootEmptyWinner::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	const FString Table = TEXT(R"("entries":[
		{"id":"egg","weight":0.00001,"help_after":3,"actions":[{"do":"rule_change","key":"egg","amount":1}]},
		{"id":"nothing","weight":1000000,"actions":[]}]})");
	for (int32 I=1; I<=3; ++I)
	{
		T.Execute(FString::Printf(TEXT(R"({"do":"loot_roll","roll":"r%d","seed":42,)"),I) + Table);
		T.Expect(TEXT("Nothing wins"),TEXT(""));
		TestEqual(TEXT("The egg has lost once more"),T.Count(TEXT("misses"),TEXT("egg")),int64(I));
	}
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"r4","seed":42,)") + Table);
	T.Expect(TEXT("The fourth attempt must succeed"),TEXT("egg*1"));
	TestEqual(TEXT("and starts the count again"),T.Count(TEXT("misses"),TEXT("egg")),int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootNestedGuarantee, "UnrealExtendedSQLGameplay.Loot.NestedGuarantee",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootNestedGuarantee::RunTest(const FString&)
{
	const TCHAR* Kinds[] = {
		TEXT(R"("entries":[{"id":"legend","weight":0.00001,"table":"legends","help_after":3},
			{"id":"junk","weight":1000000,"actions":[{"do":"rule_change","key":"junk","amount":1}]}]})"),
		TEXT(R"("entries":[{"id":"legend","chance":1e-7,"table":"legends","help_after":3}]})")};
	for (const TCHAR* Kind : Kinds)
	{
		ESGLootTests::FKit T(*this);
		T.Execute(TEXT(R"({"do":"loot_define","table":"legends","entries":[
			{"id":"blade","weight":1,"actions":[{"do":"rule_change","key":"blade","amount":1}]}]})"));
		for (int32 I=1; I<=4; ++I)
		{
			T.Execute(FString::Printf(TEXT(R"({"do":"loot_roll","roll":"w%d","seed":42,)"),I) + Kind);
			TestEqual(TEXT("Misses of the whole table"),T.Count(TEXT("misses"),TEXT("legend")),int64(I%4));
		}
		TestEqual(TEXT("The table came on the fourth attempt"),T.Fact(TEXT("blade")),int64(1));
	}
	// In an offer the guarantee of the table is held by each of its options and spent by the one that is picked.
	ESGLootTests::FKit T(*this);
	T.Execute(TEXT(R"({"do":"loot_define","table":"legends","picks":2,"entries":[
		{"id":"blade","weight":1,"actions":[{"do":"rule_change","key":"blade","amount":1}]},
		{"id":"crown","weight":1,"actions":[{"do":"rule_change","key":"crown","amount":1}]}]})"));
	const TCHAR* Offer = TEXT(R"("choose":1,"entries":[{"id":"legend","chance":1e-7,"table":"legends","help_after":1},
		{"id":"coin","chance":1,"actions":[{"do":"rule_change","key":"coin","amount":1}]}]})");
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"miss","seed":42,"entries":[{"id":"legend","chance":1e-7,"table":"legends","help_after":1}]})"));
	T.Execute(FString(TEXT(R"({"do":"loot_roll","roll":"first","seed":42,)")) + Offer);
	T.Expect(TEXT("Both legends are offered"),ESG::Arr(*T.Result,TEXT("options")).Num() == 3 ? T.Awards() : FString(TEXT("three options")));
	TestTrue(TEXT("The guarantee is held"),T.Count(TEXT("pending"),TEXT("legend")) > 0);
	T.Execute(TEXT(R"({"do":"loot_choose","roll":"first","revision":1,"picked":["option_1"]})"));
	TestEqual(TEXT("The coin leaves it unspent"),T.Count(TEXT("misses"),TEXT("legend")),int64(1));
	TestEqual(TEXT("and free"),T.Count(TEXT("pending"),TEXT("legend")),int64(0));
	T.Execute(FString(TEXT(R"({"do":"loot_roll","roll":"second","seed":42,)")) + Offer);
	T.Execute(TEXT(R"({"do":"loot_choose","roll":"second","revision":1,"picked":["option_2"]})"));
	TestEqual(TEXT("A legend spends it"),T.Count(TEXT("misses"),TEXT("legend")),int64(0));
	TestEqual(TEXT("One legend"),T.Fact(TEXT("blade")) + T.Fact(TEXT("crown")),int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootScopesOfRoll, "UnrealExtendedSQLGameplay.Loot.ScopesOfTheRoll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootScopesOfRoll::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	// The world limits the supply, every player has misses of their own.
	T.Execute(TEXT(R"({"do":"loot_define","table":"boss","entries":[{"id":"egg","chance":1e-7,"help_after":3,"scope":"world","most_times":5,
		"pity_scope":"holder","actions":[{"do":"rule_change","key":"egg","amount":1}]}]})"));
	for (int32 I=1; I<=3; ++I) T.Execute(FString::Printf(TEXT(R"({"do":"loot_roll","table":"boss","roll":"a%d","seed":42})"),I));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"boss","roll":"b1","seed":42})"),0,TEXT("bob"));
	T.Expect(TEXT("Bob does not inherit the misses of Alice"),TEXT(""));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"boss","roll":"a4","seed":42})"));
	T.Expect(TEXT("Alice has waited long enough"),TEXT("egg*1"));
	TestEqual(TEXT("The world counts the egg"),T.Count(TEXT("issued"),TEXT("egg"),TEXT("world")),int64(1));
	// One table for every party. The caller says which party this is.
	T.Execute(TEXT(R"({"do":"loot_define","table":"camp","entries":[{"id":"gem","chance":1e-7,"help_after":2,"group":"gem","pity_scope":"party",
		"actions":[{"do":"rule_change","key":"gem","amount":1}]}]})"));
	auto Open = [&](const TCHAR* Roll, const TCHAR* Party, const TCHAR* Player)
	{
		T.Execute(FString::Printf(TEXT(R"({"do":"loot_roll","table":"camp","roll":"%s","seed":42,"scopes":{"party":"%s"}})"),Roll,Party),0,Player);
	};
	Open(TEXT("p1"),TEXT("red"),TEXT("alice"));
	Open(TEXT("p2"),TEXT("red"),TEXT("bob"));
	Open(TEXT("p3"),TEXT("blue"),TEXT("carol"));
	T.Expect(TEXT("Another party starts from zero"),TEXT(""));
	Open(TEXT("p4"),TEXT("red"),TEXT("bob"));
	T.Expect(TEXT("Alice and Bob missed together"),TEXT("gem*1"));
	TestEqual(TEXT("The gem belongs to Bob"),T.Fact(TEXT("gem"),0,TEXT("bob")),int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootSameNames, "UnrealExtendedSQLGameplay.Loot.SameNamesInTwoTables",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootSameNames::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	T.Execute(TEXT(R"({"do":"loot_publish","tables":{
		"vault":{"entries":[{"id":"ring","chance":1,"most_times":1,"actions":[{"do":"rule_change","key":"royal_ring","amount":1}]}]},
		"stall":{"entries":[{"id":"coin","chance":1,"actions":[{"do":"rule_change","key":"coin","amount":1}]},
			{"id":"ring","chance":1,"actions":[{"do":"rule_change","key":"tin_ring","amount":1}]}]},
		"boss":{"entries":[{"id":"gold","chance":1e-7,"help_after":3,"actions":[{"do":"rule_change","key":"hoard","amount":1}]}]},
		"rat":{"entries":[{"id":"gold","chance":1,"actions":[{"do":"rule_change","key":"penny","amount":1}]}]}}})"));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"vault","roll":"v1","seed":42})"));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"stall","roll":"s1","seed":42})"));
	T.Expect(TEXT("The unique ring does not empty the stall"),TEXT("coin*1 ring*1"));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"vault","roll":"v2","seed":42})"));
	T.Expect(TEXT("The unique ring stays unique"),TEXT(""));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"boss","roll":"b1","seed":42})"));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"boss","roll":"b2","seed":42})"));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"rat","roll":"r1","seed":42})"));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"boss","roll":"b3","seed":42})"));
	TestEqual(TEXT("The gold of a rat is another gold"),T.Read(TEXT(R"({"do":"loot_times","table":"boss","group":"gold"})"),TEXT("misses")),int64(3));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"boss","roll":"b4","seed":42})"));
	T.Expect(TEXT("The boss pays on the fourth attempt"),TEXT("gold*1"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootOldCounter, "UnrealExtendedSQLGameplay.Loot.OldCountersContinue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootOldCounter::RunTest(const FString&)
{
	// A world of an earlier release counted every entry only by its name, and left empty rows behind.
	ESGLootTests::FKit T(*this);
	T.State = ESG::Parse(TEXT(R"({"loot":{"counters":{"alice/egg":{"generation":1,"revision":5,"misses":2,"reserved":0,"issued":4,"limit_by":"awards"},"alice/coin":{}}}})"));
	T.Execute(TEXT(R"({"do":"loot_define","table":"nest","entries":[{"id":"egg","chance":1e-7,"help_after":3,"actions":[{"do":"rule_change","key":"egg","amount":1}]}]})"));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"nest","roll":"n1","seed":42})"));
	TestEqual(TEXT("Two old misses and a new one"),T.Read(TEXT(R"({"do":"loot_times","table":"nest","group":"egg"})"),TEXT("misses")),int64(3));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"nest","roll":"n2","seed":42})"));
	T.Expect(TEXT("Nobody has to begin again"),TEXT("egg*1"));
	TestEqual(TEXT("The awards go on too"),T.Read(TEXT(R"({"do":"loot_times","table":"nest","group":"egg"})"),TEXT("issued")),int64(5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootChangedLimit, "UnrealExtendedSQLGameplay.Loot.ChangedLimit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootChangedLimit::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	auto Define = [&](const TCHAR* Limit)
	{
		T.Execute(FString::Printf(TEXT(R"({"do":"loot_define","table":"chest","entries":[
			{"id":"coin","chance":1,"actions":[{"do":"rule_change","key":"coin","amount":1}]},
			{"id":"ring","scope":"world","chance":1,%s,"actions":[{"do":"rule_change","key":"ring","amount":1}]}]})"),Limit));
	};
	auto Open = [&](const TCHAR* Roll, const TCHAR* Wanted)
	{
		T.Execute(FString::Printf(TEXT(R"({"do":"loot_roll","table":"chest","roll":"%s","seed":1})"),Roll));
		T.Expect(Roll,Wanted);
	};
	Define(TEXT(R"("most_times":1)"));
	Open(TEXT("a"),TEXT("coin*1 ring*1"));
	Open(TEXT("b"),TEXT("coin*1"));
	Define(TEXT(R"("most_times":2)"));
	Open(TEXT("c"),TEXT("coin*1 ring*1"));
	Open(TEXT("d"),TEXT("coin*1"));
	Define(TEXT(R"("most_times":3,"limit_by":"units")"));
	Open(TEXT("e"),TEXT("coin*1 ring*1"));
	Define(TEXT(R"("most_times":1)"));
	Open(TEXT("f"),TEXT("coin*1"));
	TestEqual(TEXT("Nothing was forgotten"),T.Count(TEXT("issued"),TEXT("ring"),TEXT("world")),int64(3));
	// An offer keeps what it has reserved, even if the limit falls below it.
	Define(TEXT(R"("most_times":4)"));
	T.Execute(TEXT(R"({"do":"loot_roll","table":"chest","roll":"offer","seed":1,"choose":1})"));
	Define(TEXT(R"("most_times":2)"));
	T.Execute(TEXT(R"({"do":"loot_choose","roll":"offer","revision":1,"picked":["option_2"]})"));
	TestEqual(TEXT("The held ring is paid"),T.Fact(TEXT("ring")),int64(4));
	return true;
}
#endif
