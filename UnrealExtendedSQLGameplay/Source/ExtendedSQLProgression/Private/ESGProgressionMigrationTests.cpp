// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGRebuildTrack, "UnrealExtendedSQLGameplay.Progression.CatalogUpgrade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGRebuildTrack::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("install"),TEXT(R"({"do":[
		{"do":"rule_fact","key":"gold","value":100},
		{"do":"progression_open","track":"craft","nodes":{
			"clay":{"entry":true,"price":10},"pot":{"from":["clay"],"cap":2,"price":6,
				"on_buy":[{"do":"rule_change","key":"tokens","amount":1}]},
			"kiln":{"entry":true}}},
		{"do":"progression_buy","track":"craft","revision":0,"path":["clay","pot","pot"],"costs":[10,6,6],"total":22,"expires":50},
		{"do":"progression_research","track":"craft","revision":1,"source":"study","cost":3,"node":"kiln","duration":20}
	]})"));
	const FString Plan = TEXT(R"({"do":"progression_migrate","track":"craft","revision":2,"catalog_version":2,
		"renames":{"clay":"ore","pot":"mold","kiln":"forge"},
		"nodes":{"ore":{"entry":true,"price":2},"mold":{"from":["ore"],"cap":2,"price":40},"forge":{"entry":true}}})");
	DB.Send(TEXT("merge"),*Plan.Replace(TEXT("\"pot\":\"mold\""),TEXT("\"pot\":\"ore\"")),1,TEXT("rename_collision"));
	DB.Send(TEXT("reduce"),*Plan.Replace(TEXT("\"cap\":2"),TEXT("\"cap\":1")),1,TEXT("rank_over_cap"));
	DB.Send(TEXT("route"),*Plan.Replace(TEXT("[\"ore\"]"),TEXT("[\"forge\"]")),1,TEXT("stranded_rank"));
	DB.Send(TEXT("drop"),*Plan.Replace(TEXT(",\"kiln\":\"forge\""),TEXT("")),1,TEXT("removed_node"));
	DB.Send(TEXT("downgrade"),*Plan.Replace(TEXT("\"catalog_version\":2"),TEXT("\"catalog_version\":1")),1,TEXT("invalid_catalog_version"));
	if (!DB.Reopen()) return false;
	const auto Upgraded = DB.Send(TEXT("apply"),*Plan,2);
	// Three talents got other names, which filters elsewhere follow. Nobody won, lost or paid anything.
	TArray<FString> Told;
	for (const auto& V : Upgraded.Events) Told.Add(Str(*V->AsObject(),TEXT("event")));
	Told.Sort();
	TestEqual(TEXT("only catalog change"),FString::Join(Told,TEXT(" ")) + TEXT(" ") + LexToString(Int(*Parse(Upgraded.Output),TEXT("catalog_version"))),
		FString(TEXT("content_renamed content_renamed content_renamed track_migrated 2")));
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("recover lost upgrade"),DB.Send(TEXT("apply"),*Plan,3).bReplay);
	DB.Send(TEXT("old"),TEXT(R"({"do":"progression_rank","track":"craft","node":"pot"})"),3); // A saved plan may still say pot.
	DB.Send(TEXT("finish"),TEXT(R"({"do":"progression_complete","track":"craft","source":"study","revision":3})"),20);
	DB.Send(TEXT("support"),TEXT(R"({"do":"progression_reset","track":"craft","revision":4,"remove":["ore"],"net":10})"),21,TEXT("stranded_rank"));
	DB.Send(TEXT("refund"),TEXT(R"({"do":"progression_reset","track":"craft","revision":4,"remove":["ore"],"cascade":true,"net":22})"),21);
	DB.Send(TEXT("proof"),TEXT(R"({"when":[{"ask":"rule_read","key":"tokens","is":2},{"ask":"rule_read","key":"gold","is":97},
		{"ask":"progression_rank","track":"craft","node":"forge","is":1},
		{"ask":"progression_rank","track":"craft","node":"mold","is":0}],"do":"rule_read","key":"tokens"})"),22);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGPrestigeCarry, "UnrealExtendedSQLGameplay.Progression.Prestige",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGPrestigeCarry::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("install"),TEXT(R"({"do":[
		{"do":"rule_fact","key":"gold","value":100},
		{"do":"progression_open","track":"route","nodes":{"start":{"entry":true,"price":5},
			"finish":{"from":["start"],"price":10},"side":{"entry":true,"price":8}},
			"collections":{"book":{"unit":"entries","seed":["carp"]}}},
		{"do":"progression_buy","track":"route","revision":0,"path":["start","finish","side"],"total":23,"expires":50},
		{"do":"progression_grant","track":"route","revision":1,"node":"side","at_cap":"convert","reserve":true,"source":"manual"}
	]})"));
	const FString Cycle = TEXT(R"({"do":"progression_prestige","track":"route","revision":2,"generation":0,"carry":["start"],"retire_paid":10})");
	DB.Send(TEXT("bad"),*Cycle.Replace(TEXT("[\"start\"]"),TEXT("[\"finish\"]")).Replace(TEXT("paid\":10"),TEXT("paid\":5")),1,TEXT("stranded_rank"));
	DB.Send(TEXT("under"),*Cycle.Replace(TEXT("paid\":10"),TEXT("paid\":9")),1,TEXT("quote_stale"));
	DB.Send(TEXT("cycle"),*Cycle,1);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("no double retirement"),DB.Send(TEXT("cycle"),*Cycle,2).bReplay);
	DB.Send(TEXT("old"),*Cycle.Replace(TEXT("revision\":2"),TEXT("revision\":3")),2,TEXT("invalid_prestige"));
	DB.Send(TEXT("refund"),TEXT(R"({"do":"progression_refund","track":"route","revision":3,"source":"manual"})"),2);
	DB.Send(TEXT("twice"),TEXT(R"({"do":"progression_refund","track":"route","revision":4,"source":"manual"})"),2,TEXT("no_refund"));
	DB.Send(TEXT("proof"),TEXT(R"({"when":[{"ask":"rule_read","key":"gold","is":85},
		{"ask":"progression_rank","track":"route","node":"start","is":1},
		{"ask":"progression_rank","track":"route","node":"finish","is":0},
		{"ask":"progression_rank","track":"route","node":"side","is":0},
		{"ask":"progression_knowledge","track":"route","collection":"book","entry":"carp","field":"known","is":true}],
		"do":"rule_read","key":"gold"})"),3);
	return true;
}
#endif
