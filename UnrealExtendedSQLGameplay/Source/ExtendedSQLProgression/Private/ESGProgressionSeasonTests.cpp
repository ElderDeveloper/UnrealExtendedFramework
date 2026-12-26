// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionSeasonTest, "UnrealExtendedSQLGameplay.Progression.SeasonRollover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionSeasonTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("bad"), TEXT(R"({"do":"progression_open","track":"cup","nodes":{},
		"season":{"id":"spring","ends_at":100,"late":"guess"}})"), 0, TEXT("invalid_season"));
	DB.Send(TEXT("open"), TEXT(R"({"do":"progression_open","track":"cup","nodes":{},
		"season":{"id":"spring","ends_at":100,"late":"reject"},"collections":{"fish":{"seed":["carp"]}},
		"metrics":{"score":[{"at":2,"actions":[{"do":"rule_change","key":"prizes","amount":1},
		{"do":"rule_change","key":"space","amount":-1}]}]}})"));
	const TCHAR* Rollover = TEXT(R"({"do":"progression_rollover","track":"cup","season":"spring","through":1,
		"revision":0,"next":{"id":"summer","ends_at":200,"late":"reject"}})");
	DB.Send(TEXT("early"), Rollover, 100, TEXT("season_active"));
	DB.Send(TEXT("gap"), Rollover, 101, TEXT("season_gap"));
	DB.Send(TEXT("skip"), TEXT(R"({"do":"progression_add","track":"cup","revision":0,"metric":"score","amount":2,
		"occurrence":"match","season":"spring","sequence":2,"occurred_at":100})"), 101, TEXT("season_gap"));
	DB.Send(TEXT("late"), TEXT(R"({"do":"progression_add","track":"cup","revision":0,"metric":"score","amount":2,
		"occurrence":"match","season":"spring","sequence":1,"occurred_at":101})"), 101, TEXT("outside_season"));
	DB.Send(TEXT("drain"), TEXT(R"({"do":"progression_add","track":"cup","revision":0,"metric":"score","amount":2,
		"occurrence":"match","season":"spring","sequence":1,"occurred_at":100})"), 101);
	DB.Send(TEXT("reuse"), TEXT(R"({"do":"progression_rollover","track":"cup","season":"spring","through":1,
		"revision":1,"next":{"id":"spring","ends_at":200,"late":"reject"}})"), 101, TEXT("season_reused"));
	const TCHAR* Next = TEXT(R"({"do":"progression_rollover","track":"cup","season":"spring","through":1,
		"revision":1,"next":{"id":"summer","ends_at":200,"late":"reject"}})");
	DB.Send(TEXT("close"), Next, 101);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("One transition after lost receipt"), DB.Send(TEXT("close"), Next, 102).bReplay);
	DB.Send(TEXT("stale"), Next, 102, TEXT("quote_stale"));
	DB.Send(TEXT("expired"), TEXT(R"({"do":"progression_add","track":"cup","revision":2,"metric":"score","amount":2,
		"occurrence":"extra","season":"spring","sequence":2,"occurred_at":100})"), 102, TEXT("season_closed"));
	DB.Send(TEXT("backdate"), TEXT(R"({"do":"progression_add","track":"cup","revision":2,"metric":"score","amount":2,
		"occurrence":"extra","season":"summer","sequence":1,"occurred_at":100})"), 102, TEXT("outside_season"));
	const auto Summer = Parse(DB.Send(TEXT("fresh"), TEXT(R"({"do":"progression_season","track":"cup",
		"season":"summer","metric":"score"})"), 102).Output);
	TestEqual(TEXT("Second window starts after cutoff"), Int(*Summer, TEXT("starts_at")), int64(101));
	TestEqual(TEXT("No transferred progress"), Int(*Summer, TEXT("current"), -1), int64(0));
	const TCHAR* Claim = TEXT(R"({"do":"progression_claim","track":"cup","revision":2,"season":"spring","metric":"score","at":2})");
	DB.Send(TEXT("outsider"), Claim, 102, TEXT("track_unavailable"), TEXT("bob"));
	DB.Send(TEXT("full"), Claim, 102, TEXT("insufficient"));
	const TCHAR* Query = TEXT(R"({"do":"progression_season","track":"cup","season":"spring","metric":"score"})");
	const auto Frozen = Parse(DB.Send(TEXT("frozen"), Query, 102).Output);
	TestTrue(TEXT("Closed old window"), Bool(*Frozen, TEXT("closed")));
	TestEqual(TEXT("Unpaid claim preserved"), Int(*Frozen, TEXT("pending")), int64(1));
	DB.Send(TEXT("space"), TEXT(R"({"do":"rule_fact","key":"space","value":2})"), 102);
	DB.Send(TEXT("collect"), Claim, 102);
	DB.Send(TEXT("new_match"), TEXT(R"({"do":"progression_add","track":"cup","revision":3,"metric":"score","amount":2,
		"occurrence":"match","season":"summer","sequence":1,"occurred_at":101})"), 102);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("One payout on retry"), DB.Send(TEXT("collect"), Claim, 103).bReplay);
	DB.Send(TEXT("again"), TEXT(R"({"do":"progression_claim","track":"cup","revision":4,"season":"spring","metric":"score","at":2})"),
		103, TEXT("no_claim"));
	DB.Send(TEXT("summer"), TEXT(R"({"do":"progression_claim","track":"cup","revision":4,"season":"summer","metric":"score","at":2})"), 103);
	const auto Paid = Parse(DB.Send(TEXT("paid"), TEXT(R"({"do":"rule_read","key":"prizes"})"), 103).Output);
	TestEqual(TEXT("Two seasons, two payments"), Int(*Paid, TEXT("value")), int64(2));
	const auto Guide = Parse(DB.Send(TEXT("lifetime"), TEXT(R"({"do":"progression_knowledge","track":"cup",
		"collection":"fish","entry":"carp"})"), 103).Output);
	TestTrue(TEXT("Lifetime knowledge survived"), Bool(*Guide, TEXT("known")));
	return true;
}
#endif
