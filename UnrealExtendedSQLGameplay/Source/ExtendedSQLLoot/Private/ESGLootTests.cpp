// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootStreams, TEXT("UnrealExtendedSQLGameplay.Loot.Streams"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootStreams::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"loot_roll\",\"roll\":\"chest\",\"seed\":42,\"party\":4,\"fortune\":100,\"entries\":[{\"id\":\"rune\",\"chance\":0.03,\"actions\":[{\"do\":\"rule_change\",\"key\":\"rune\",\"amount\":1}],\"sort\":1,\"help_step\":0.001,\"party_step\":0.5},{\"id\":\"orb\",\"chance\":0.12,\"actions\":[{\"do\":\"rule_change\",\"key\":\"orb\",\"amount\":1}],\"sort\":2,\"party_step\":0.5}]}"));
	TestTrue(TEXT("Two hits, two draws"), Arr(*T.Result,TEXT("options")).Num()==2 && Int(*T.Result,TEXT("stream"))==905216364);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"loot_roll\",\"roll\":\"chest\",\"seed\":42,\"party\":4,\"fortune\":100,\"entries\":[{\"id\":\"rune\",\"chance\":0.03,\"actions\":[{\"do\":\"rule_change\",\"key\":\"rune\",\"amount\":1}],\"sort\":1,\"help_step\":0.001,\"party_step\":0.5},{\"id\":\"orb\",\"chance\":0.12,\"actions\":[{\"do\":\"rule_change\",\"key\":\"orb\",\"amount\":1}],\"sort\":2,\"party_step\":0.5}]}"));
	T.Execute(TEXT("{\"do\":\"loot_times\",\"group\":\"rune\"}"));
	TestTrue(TEXT("One issuance"), Int(*T.Result,TEXT("issued"))==1);
	T.Execute(TEXT("{\"do\":\"loot_roll\",\"roll\":\"next_chest\",\"seed\":1,\"party\":4,\"fortune\":100,\"entries\":[{\"id\":\"rune\",\"chance\":0.03,\"actions\":[{\"do\":\"rule_change\",\"key\":\"rune\",\"amount\":1}],\"sort\":1,\"help_step\":0.001,\"party_step\":0.5},{\"id\":\"orb\",\"chance\":0.12,\"actions\":[{\"do\":\"rule_change\",\"key\":\"orb\",\"amount\":1}],\"sort\":2,\"party_step\":0.5}]}"));
	TestTrue(TEXT("Orb only"), Arr(*T.Result,TEXT("options")).Num()==1 && Int(*T.Result,TEXT("stream"))==1372837771);
	T.Execute(TEXT("{\"do\":\"loot_times\",\"group\":\"rune\"}"));
	TestTrue(TEXT("Pity advances"), Int(*T.Result,TEXT("misses"))==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootOffer, TEXT("UnrealExtendedSQLGameplay.Loot.Offer"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootOffer::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"loot_roll\",\"roll\":\"egg_chest\",\"seed\":10,\"choose\":1,\"entries\":[{\"id\":\"egg\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"egg\",\"amount\":1}],\"most_times\":1},{\"id\":\"silver\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"silver\",\"amount\":1}]}]}"));
	T.Execute(TEXT("{\"do\":\"loot_times\",\"group\":\"egg\"}"));
	TestTrue(TEXT("Prize held"), Int(*T.Result,TEXT("reserved"))==1 && Int(*T.Result,TEXT("issued"))==0);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"loot_choose\",\"roll\":\"egg_chest\",\"revision\":1,\"picked\":[\"fake\"]}"), 0, TEXT("alice"), TEXT("bad_choice"));
	T.Execute(TEXT("{\"do\":\"loot_choose\",\"roll\":\"egg_chest\",\"revision\":1,\"picked\":[\"option_1\"]}"), 0, TEXT("bob"), TEXT("denied"));
	T.Execute(TEXT("{\"do\":\"loot_choose\",\"roll\":\"egg_chest\",\"revision\":1,\"picked\":[\"option_1\"]}"));
	T.Execute(TEXT("{\"do\":\"loot_choose\",\"roll\":\"egg_chest\",\"revision\":1,\"picked\":[\"option_1\"]}"), 0, TEXT("alice"), TEXT("stale_offer"));
	T.Execute(TEXT("{\"do\":\"loot_times\",\"group\":\"egg\"}"));
	TestTrue(TEXT("Hold converted"), Int(*T.Result,TEXT("reserved"))==0 && Int(*T.Result,TEXT("issued"))==1);
	T.Execute(TEXT("{\"do\":\"loot_roll\",\"roll\":\"second\",\"seed\":10,\"choose\":1,\"entries\":[{\"id\":\"egg\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"egg\",\"amount\":1}],\"most_times\":1},{\"id\":\"silver\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"silver\",\"amount\":1}]}]}"));
	TestTrue(TEXT("Sold out egg"), Arr(*T.Result,TEXT("options")).Num()==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootForecast, TEXT("UnrealExtendedSQLGameplay.Loot.Forecast"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootForecast::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"loot_forecast\",\"seed\":47,\"entry\":\"a\",\"gate\":0.5,\"trials\":1024,\"picks\":2,\"entries\":[{\"id\":\"a\",\"weight\":2,\"actions\":[{\"do\":\"rule_change\",\"key\":\"a\",\"amount\":1}]},{\"id\":\"b\",\"weight\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"b\",\"amount\":1}]},{\"id\":\"c\",\"weight\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"c\",\"amount\":1}]}]}"));
	TestTrue(TEXT("Two picks behind a 50% gate"), FMath::Abs(Num(*T.Result,TEXT("chance"))-5./12)<.06);
	T.Execute(TEXT("{\"do\":\"loot_forecast\",\"seed\":47,\"entry\":\"egg\",\"gate\":1,\"trials\":10,\"picks\":2,\"entries\":[{\"id\":\"egg\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"egg\",\"amount\":1}],\"most_times\":1}],\"carry\":true}"));
	TestTrue(TEXT("World unique across ten attempts"), FMath::IsNearlyEqual(Num(*T.Result,TEXT("mean")),.1,1.e-8));
	T.Execute(TEXT("{\"do\":\"loot_times\",\"group\":\"egg\"}"));
	TestTrue(TEXT("No real holds"), Int(*T.Result,TEXT("reserved"))==0 && Int(*T.Result,TEXT("issued"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootDeadline, TEXT("UnrealExtendedSQLGameplay.Loot.Deadline"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootDeadline::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"loot_define\",\"table\":\"chest\",\"entries\":[{\"id\":\"best\",\"chance\":1,\"table\":\"chest\"}]}"), 0, TEXT("alice"), TEXT("invalid_child"));
	T.Execute(TEXT("{\"do\":\"loot_roll\",\"roll\":\"choice\",\"choose\":true,\"ends_at\":1000,\"seed\":5,\"entries\":[{\"id\":\"best\",\"chance\":1,\"most_times\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}]}]}"), 0, TEXT("alice"), TEXT("bad_roll"));
	T.Execute(TEXT("{\"do\":\"loot_roll\",\"roll\":\"choice\",\"choose\":1,\"ends_at\":1000,\"seed\":5,\"entries\":[{\"id\":\"best\",\"chance\":1,\"most_times\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}]}]}"));
	T.Execute(TEXT("{\"do\":\"loot_choose\",\"roll\":\"choice\",\"revision\":1,\"picked\":[\"option_1\"]}"), 1000, TEXT("alice"), TEXT("expired"));
	T.Execute(TEXT("{\"do\":\"loot_expire\",\"roll\":\"choice\",\"revision\":1}"), 1000);
	T.Execute(TEXT("{\"do\":\"loot_times\",\"group\":\"best\"}"), 1000);
	TestTrue(TEXT("Expiry releases hold"), Int(*T.Result,TEXT("reserved"))==0 && Int(*T.Result,TEXT("issued"))==0);
	return true;
}

// Weighted two-of-three control. Probability error tolerance is fixed before running the experiment.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootSeededForecast, TEXT("UnrealExtendedSQLGameplay.Loot.Seeded100k"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootSeededForecast::RunTest(const FString& Parameters)
{
	using namespace ESG;
	constexpr int32 Pages = 25, Trials = 4000, Total = Pages * Trials;
	constexpr double Tolerance = 0.005;
	FESGContext C;
	C.Issuer = TEXT("alice");
	auto Query = Parse(TEXT(R"({"entry":"a","gate":0.5,"picks":2,"entries":[
		{"id":"a","weight":2,"actions":[{"do":"rule_change","key":"a","amount":1}]},
		{"id":"b","weight":1,"actions":[{"do":"rule_change","key":"b","amount":1}]},
		{"id":"c","weight":1,"actions":[{"do":"rule_change","key":"c","amount":1}]}
	]})"));
	Query->SetNumberField(TEXT("trials"), Trials);
	Query->SetNumberField(TEXT("seed"), 47);
	// Independent reference: hash loot_forecast|47|i using World::Draw v1, then take
	// the high 23 bits of each LCG step. Gate < 1/2 and (pick1 < 1/2 or pick2 < 2/3).
	constexpr int32 Expected[Pages] = { 1683, 1630, 1660, 1626, 1665, 1668, 1695, 1634, 1697, 1722, 1688, 1647, 1634, 1666, 1669, 1691, 1631, 1688, 1647, 1682, 1685, 1632, 1731, 1662, 1644 };
	int32 Hits = 0;
	for (int32 Page = 0; Page < Pages; ++Page)
	{
		Query->SetNumberField(TEXT("offset"), Page * Trials);
		if (!TestTrue(TEXT("Forecast page"), C.Run(TEXT("loot_forecast"), *Query))) return false;
		const int32 Observed = FMath::RoundToInt(Num(*C.Output, TEXT("chance")) * Trials);
		TestEqual(TEXT("Seeded hit count agrees with independent decisions"), Observed, Expected[Page]);
		Hits += Observed;
	}
	AddInfo(FString::Printf(TEXT("Seed 47, %d/%d hits, expected 5/12, absolute tolerance %.3f"), Hits, Total, Tolerance));
	TestTrue(TEXT("Within 0.5 percentage points of exact hit probability"), FMath::Abs(double(Hits) / Total - 5.0 / 12.0) <= Tolerance);
	const auto* State = Obj(*C.Root, TEXT("loot"));
	TestTrue(TEXT("Forecast isolated counters"), State && Obj(*State, TEXT("counters")) && Obj(*State, TEXT("counters"))->Values.IsEmpty());
	return true;
}
#endif
