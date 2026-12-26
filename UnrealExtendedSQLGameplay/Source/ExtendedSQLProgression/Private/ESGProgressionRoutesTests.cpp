// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionRingResetTest, "UnrealExtendedSQLGameplay.Progression.RingReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionRingResetTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":"progression_open","track":"ring","reset_fee":100,"nodes":{
		"a":{"entry":true,"price":100,"increase":4},
		"b":{"from":["a","cap"],"price":100,"increase":4},
		"shortcut":{"entry":true,"price":400,"increase":16},
		"cap":{"from":["b","shortcut"],"price":1200,"increase":48}}})"));
	const TCHAR* Quote = TEXT(R"({"do":"progression_quote","track":"ring","node":"cap"})");
	const auto Price = Parse(DB.Send(TEXT("quote"), Quote).Output);
	TestEqual(TEXT("Longer path wins"), Int(*Price, TEXT("total")), int64(1500));
	TestEqual(TEXT("Three legs"), Arr(*Price, TEXT("path")).Num(), 3);
	TestFalse(TEXT("Reachable without funds"), Bool(*Price, TEXT("affordable")));
	DB.Send(TEXT("poor"), TEXT(R"({"do":"progression_quote","track":"ring","node":"cap","affordable_only":true})"), 0, TEXT("no_affordable_route"));
	DB.Send(TEXT("exhaust"), TEXT(R"({"do":"progression_quote","track":"ring","node":"cap","budget":1})"), 0, TEXT("search_budget"));
	DB.Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","key":"gold","value":1948})"));
	DB.Send(TEXT("buy"), TEXT(R"({"do":"progression_buy","track":"ring","revision":0,"path":["a","b","cap","shortcut"],
		"total":1948,"costs":[100,104,1296,448],"expires":30000})"));
	DB.Send(TEXT("cut_a"), TEXT(R"({"do":"progression_reset","track":"ring","revision":1,"remove":["a"],"net":0})"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("cut_shortcut"), TEXT(R"({"do":"progression_reset","track":"ring","revision":2,"remove":["shortcut"],"net":348})"),
		0, TEXT("stranded_rank"));
	const auto Cascade = Parse(DB.Send(TEXT("cascade"), TEXT(R"({"do":"progression_reset","track":"ring","revision":2,
		"remove":["shortcut"],"cascade":true,"net":1548})")).Output);
	TestEqual(TEXT("Remove disconnected cycle"), Arr(*Cascade, TEXT("removed")).Num(), 3);
	const auto Again = Parse(DB.Send(TEXT("again"), Quote).Output);
	TestEqual(TEXT("Next price starts over"), Int(*Again, TEXT("total")), int64(1500));
	DB.Send(TEXT("free"), TEXT(R"({"do":"progression_open","track":"pass","reset_fee":100,"nodes":{
		"trail":{"entry":true},"camp":{"from":["trail"],"price":1200,"increase":48}}})"));
	const auto Free = Parse(DB.Send(TEXT("free_path"), TEXT(R"({"do":"progression_quote","track":"pass","node":"camp"})")).Output);
	TestEqual(TEXT("Free step leaves paid count unchanged"), Int(*Free, TEXT("total")), int64(1200));
	DB.Send(TEXT("pass"), TEXT(R"({"do":"progression_buy","track":"pass","revision":0,"path":["trail"],"total":0,"expires":30})"));
	const auto Reset = Parse(DB.Send(TEXT("fee"), TEXT(R"({"do":"progression_preview_reset","track":"pass","remove":["trail"]})")).Output);
	TestEqual(TEXT("Free purchase still has fee"), Int(*Reset, TEXT("net")), int64(-100));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionExpiryTest, "UnrealExtendedSQLGameplay.Progression.Expiry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionExpiryTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":"progression_open","track":"book","nodes":{
		"license":{"entry":true,"price":10},"service":{"entry":true,"price":15,"effective_requires":{"license":1}}}})"));
	DB.Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","key":"gold","value":100})"));
	DB.Send(TEXT("rental"), TEXT(R"({"do":"progression_grant","track":"book","revision":0,"node":"license","source":"rental","until":10})"));
	const auto Quote = Parse(DB.Send(TEXT("quote"), TEXT(R"({"do":"progression_quote","track":"book","node":"service"})"), 9).Output);
	TestEqual(TEXT("Quote limited by temporary source"), Int(*Quote, TEXT("expires")), int64(10));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("expired"), TEXT(R"({"do":"progression_buy","track":"book","revision":1,"path":["service"],"total":15,"expires":100})"),
		10, TEXT("rank_blocked"));
	const auto After = Parse(DB.Send(TEXT("status"), TEXT(R"({"do":"progression_rank","track":"book","node":"license","source":"rental"})"), 10).Output);
	TestEqual(TEXT("Expired even before cleanup"), Str(*After, TEXT("source_status")), FString(TEXT("expired")));
	DB.Send(TEXT("second"), TEXT(R"({"do":"progression_grant","track":"book","revision":1,"node":"license","source":"pass","until":20})"), 10);
	DB.Send(TEXT("permanent"), TEXT(R"({"do":"progression_buy","track":"book","revision":2,"path":["license"],"total":10,"expires":20})"), 11);
	const TCHAR* Read = TEXT(R"({"do":"progression_rank","track":"book","node":"license","basis":"effective"})");
	const auto Both = Parse(DB.Send(TEXT("both"), Read, 12).Output);
	TestEqual(TEXT("Effective cap"), Int(*Both, TEXT("rank")), int64(1));
	TestEqual(TEXT("Purchase recorded despite masking"), Int(*Both, TEXT("purchased")), int64(1));
	const auto Permanent = Parse(DB.Send(TEXT("reveal"), Read, 20).Output);
	TestEqual(TEXT("Owned rank survives expiry"), Int(*Permanent, TEXT("rank")), int64(1));
	TestEqual(TEXT("Temporary contribution gone"), Int(*Permanent, TEXT("temporary")), int64(0));
	const auto Wallet = Parse(DB.Send(TEXT("wallet"), TEXT(R"({"do":"rule_read","key":"gold"})"), 20).Output);
	TestEqual(TEXT("Expired support did not cause a debit"), Int(*Wallet, TEXT("value")), int64(90));
	return true;
}
#endif
