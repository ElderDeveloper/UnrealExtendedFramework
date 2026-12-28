// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootTestKit.h"
#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootForecastOdds, "UnrealExtendedSQLGameplay.Loot.ForecastOdds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootForecastOdds::RunTest(const FString&)
{
	using namespace ESG;
	ESGLootTests::FKit T(*this);
	const FString Chest = TEXT(R"("seed":47,"gate":0.5,"picks":2,"entries":[
		{"id":"a","weight":2,"actions":[{"do":"rule_change","key":"a","amount":1}]},
		{"id":"b","weight":1,"actions":[{"do":"rule_change","key":"b","amount":1}]},
		{"id":"c","weight":1,"actions":[{"do":"rule_change","key":"c","amount":1}]},
		{"id":"ghost","chance":1e-9,"actions":[{"do":"rule_change","key":"g","amount":1}]}]})");
	T.Execute(TEXT(R"({"do":"loot_forecast","trials":4096,)") + Chest);
	const auto* Odds = Obj(*T.Result,TEXT("odds"));
	if (!TestTrue(TEXT("One pass answers for every entry"),Odds && Odds->Values.Num() == 4)) return false;
	TestTrue(TEXT("Five of twelve"),FMath::Abs(Num(*Obj(*Odds,TEXT("a")),TEXT("chance"))-5./12) < .03);
	TestTrue(TEXT("Half of the chests open"),FMath::Abs(Num(*T.Result,TEXT("gate_rate"))-.5) < .03);
	const auto& Ghost = *Obj(*Odds,TEXT("ghost"));
	TestTrue(TEXT("What never came is reported as uncertain, not as impossible"),Bool(Ghost,TEXT("rare")) && Int(Ghost,TEXT("hits")) == 0 && Num(Ghost,TEXT("high")) > 0);
	TestFalse(TEXT("Many hits are enough"),Bool(*Obj(*Odds,TEXT("a")),TEXT("rare")));
	T.Execute(TEXT(R"({"do":"loot_forecast","trials":4096,"entry":"a",)") + Chest);
	TestTrue(TEXT("Five of six once it is open"),FMath::Abs(Num(*T.Result,TEXT("chance_open"))-5./6) < .03);
	TestTrue(TEXT("Mean with an interval"),Num(*T.Result,TEXT("mean_low")) < Num(*T.Result,TEXT("mean")) && Num(*T.Result,TEXT("mean")) < Num(*T.Result,TEXT("mean_high")));
	// Any single trial can be shown again with its draws and exclusions.
	T.Execute(TEXT(R"({"do":"loot_forecast","trials":20,"entry":"a",)") + Chest);
	const int64 Hits = Int(*T.Result,TEXT("hits"));
	int64 Seen = 0;
	for (int32 I=0; I<20; ++I)
	{
		T.Execute(FString::Printf(TEXT(R"({"do":"loot_forecast","replay":%d,)"),I) + Chest);
		Seen += T.Awards().Contains(TEXT("a*"));
		TestTrue(TEXT("Every draw is listed"),Arr(*T.Result,TEXT("trace")).Num() >= Int(*T.Result,TEXT("draws")));
	}
	TestEqual(TEXT("The single trials add up"),Seen,Hits);
	TestEqual(TEXT("No forecast touches the world"),T.Rows(TEXT("counters")),0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootForecastRefused, "UnrealExtendedSQLGameplay.Loot.ForecastWithShortOffers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootForecastRefused::RunTest(const FString&)
{
	using namespace ESG;
	ESGLootTests::FKit T(*this);
	const FString Offer = TEXT(R"("entry":"a","trials":4096,"seed":1,"choose":1,"entries":[
		{"id":"a","chance":0.5,"actions":[{"do":"rule_change","key":"a","amount":1}]},
		{"id":"b","chance":0.5,"actions":[{"do":"rule_change","key":"b","amount":1}]}]})");
	T.Execute(TEXT(R"({"do":"loot_forecast",)") + Offer);
	const int64 Refused = Int(*T.Result,TEXT("refused"));
	TestTrue(TEXT("A quarter of the chests offer nothing"),FMath::Abs(double(Refused)/4096-.25) < .03);
	TestEqual(TEXT("with the reason"),Int(*Obj(*T.Result,TEXT("reasons")),TEXT("short_offer")),Refused);
	TestTrue(TEXT("Half of them offer a"),FMath::Abs(Num(*T.Result,TEXT("chance"))-.5) < .03);
	// Who takes what is a question of taste, so the forecast has to be told.
	T.Execute(TEXT(R"({"do":"loot_forecast","prefer":["b"],)") + Offer);
	TestTrue(TEXT("Whoever wants b takes a only alone"),FMath::Abs(Num(*T.Result,TEXT("chance"))-.25) < .03);
	T.Execute(TEXT(R"({"do":"loot_forecast","pick":"random",)") + Offer);
	TestTrue(TEXT("Without a preference it is even"),FMath::Abs(Num(*T.Result,TEXT("chance"))-.375) < .03);
	T.Execute(TEXT(R"({"do":"loot_forecast","entry":"a","trials":5,"entries":[{"id":"a","chance":1,"actions":[{"do":"no_such_action"}]}]})"),0,TEXT("alice"),TEXT("missing_provider"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootForecastRuns, "UnrealExtendedSQLGameplay.Loot.ForecastRuns",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootForecastRuns::RunTest(const FString&)
{
	using namespace ESG;
	ESGLootTests::FKit T(*this);
	const FString Egg = TEXT(R"("entry":"egg","entries":[{"id":"egg","chance":1,"scope":"world","most_times":1,"actions":[{"do":"rule_change","key":"egg","amount":1}]}]})");
	T.Execute(TEXT(R"({"do":"loot_forecast","trials":10,)") + Egg);
	TestEqual(TEXT("Ten fresh worlds have an egg each"),Num(*T.Result,TEXT("mean")),1.);
	T.Execute(TEXT(R"({"do":"loot_forecast","runs":200,"trials":10,)") + Egg);
	TestTrue(TEXT("Ten chests in one world yield one egg"),Num(*T.Result,TEXT("mean")) == 1. && Num(*T.Result,TEXT("first")) == 1. && Int(*T.Result,TEXT("without")) == 0);
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"real","entries":[{"id":"egg","chance":1,"scope":"world","most_times":1,"actions":[{"do":"rule_change","key":"egg","amount":1}]}]})"));
	T.Execute(TEXT(R"({"do":"loot_forecast","runs":20,"trials":10,)") + Egg);
	TestEqual(TEXT("From now on this world has none left"),Num(*T.Result,TEXT("mean")),0.);
	T.Execute(TEXT(R"({"do":"loot_forecast","runs":20,"trials":10,"fresh":true,)") + Egg);
	TestEqual(TEXT("A fresh one has"),Num(*T.Result,TEXT("mean")),1.);
	// Pity lives inside a run.
	T.Execute(TEXT(R"({"do":"loot_forecast","runs":50,"trials":6,"entry":"gem","entries":[{"id":"gem","chance":1e-9,"help_after":3,"actions":[{"do":"rule_change","key":"gem","amount":1}]}]})"));
	TestTrue(TEXT("Every run finds it in the fourth chest"),Num(*T.Result,TEXT("first")) == 4. && Int(*T.Result,TEXT("first_half")) == 4 && Int(*T.Result,TEXT("first_most")) == 4);
	T.Execute(TEXT(R"({"do":"loot_forecast","runs":50,"trials":3,"entry":"gem","entries":[{"id":"gem","chance":1e-9,"help_after":3,"actions":[{"do":"rule_change","key":"gem","amount":1}]}]})"));
	TestTrue(TEXT("Three chests are not enough"),Int(*T.Result,TEXT("without")) == 50 && !T.Result->HasField(TEXT("first")) && Bool(*T.Result,TEXT("rare")));
	// The rewards of a run fill the purse of that run.
	T.Execute(TEXT(R"({"do":"loot_forecast","runs":10,"trials":5,"pay":true,"entry":"coin","entries":[{"id":"coin","chance":1,"actions":[{"do":"rule_change","key":"coin","amount":1,"max":3}]}]})"));
	TestTrue(TEXT("Three coins fit, two chests stay blocked"),Num(*T.Result,TEXT("mean")) == 3. && Int(*T.Result,TEXT("blocked")) == 20 && Int(*Obj(*T.Result,TEXT("reasons")),TEXT("limit")) == 20);
	TestEqual(TEXT("The real purse is empty"),T.Fact(TEXT("coin")),int64(0));
	// Rerolls until the wanted option is offered, at most three times.
	T.Execute(TEXT(R"({"do":"loot_forecast","runs":3000,"rerolls":3,"prefer":["want"],"entry":"want","choose":1,"entries":[
		{"id":"want","weight":1,"actions":[{"do":"rule_change","key":"w","amount":1}]},{"id":"junk","weight":1,"actions":[{"do":"rule_change","key":"j","amount":1}]}]})"));
	TestTrue(TEXT("Fifteen of sixteen"),FMath::Abs(Num(*T.Result,TEXT("chance"))-.9375) < .02);
	TestTrue(TEXT("0.875 rerolls on average"),FMath::Abs(double(Int(*T.Result,TEXT("rerolls")))/3000-.875) < .06);
	// A declared sequence with its own tables.
	T.Execute(TEXT(R"({"do":"loot_publish","tables":{
		"mob":{"entries":[{"id":"coin","chance":1,"actions":[{"do":"rule_change","key":"coin","amount":1}]}]},
		"boss":{"entries":[{"id":"coin","chance":1,"count":5,"actions":[{"do":"rule_change","key":"coin","amount":1}]},{"id":"crown","chance":1,"actions":[{"do":"rule_change","key":"crown","amount":1}]}]}}})"));
	T.Execute(TEXT(R"({"do":"loot_forecast","runs":10,"sequence":[{"table":"mob","times":3},{"table":"boss"}]})"));
	const auto* Odds = Obj(*T.Result,TEXT("odds"));
	TestTrue(TEXT("Three mobs and a boss"),Odds && Num(*Obj(*Odds,TEXT("coin")),TEXT("mean")) == 8. && Num(*Obj(*Odds,TEXT("crown")),TEXT("mean")) == 1.);
	T.Execute(TEXT(R"({"do":"loot_forecast","runs":10,"sequence":[{"table":"mob","tmies":3}]})"),0,TEXT("alice"),TEXT("unknown_field"));
	return true;
}
#endif
