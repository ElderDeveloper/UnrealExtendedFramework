// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEconomyTest, "UnrealExtendedSQLGameplay.Rules.IncomeAndQuotes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESGEconomyTest::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT(R"({"do":"rule_obligation","debt":"loan","owner":"alice","beneficiary":"bank","asset":"gold","priority":2,"due":1,"balance":50})"));
	T.Execute(TEXT(R"({"do":"rule_obligation","debt":"rent","owner":"alice","beneficiary":"landlord","asset":"gold","priority":1,"due":1,"balance":30})"));
	T.Execute(TEXT(R"({"do":"rule_quote_settlement","income":"day_one","gross":45,"asset":"gold"})"),1);
	auto Quote = Json(*T.Result);
	T.Execute(TEXT(R"({"do":"rule_settle","income":"day_one","gross":45,"asset":"gold"})"),1);
	auto Payments = Obj(*T.Result,TEXT("payments"));
	TestTrue(TEXT("priority and partial payment"),Payments && Int(*Payments,TEXT("rent"))==30 && Int(*Payments,TEXT("loan"))==15);
	TestEqual(TEXT("quote"),Json(*T.Result),Quote);
	T.Execute(TEXT(R"({"do":"rule_settle","income":"day_two","gross":40,"asset":"gold"})"),2);
	TestEqual(TEXT("remaining loan"),Int(*T.Result,TEXT("net")),5LL);
	T.Restart();
	T.Execute(TEXT(R"({"do":"rule_settle","income":"day_one","gross":45,"asset":"gold"})"),3);
	TestEqual(TEXT("same income after rollover"),Json(*T.Result),Quote);
	T.Execute(TEXT(R"({"do":"rule_setting","key":"rate","revision":0,"default":5,"override":5})"));
	T.Execute(TEXT(R"({"do":"rule_setting","key":"rate","revision":1,"default":7})"));
	TestTrue(TEXT("explicit override"),Int(*T.Result,TEXT("value"))==5 && !Bool(*T.Result,TEXT("inherited")));
	T.Execute(TEXT(R"({"do":"rule_setting","key":"rate","revision":2,"reset":true})"));
	TestTrue(TEXT("inheritance"),Int(*T.Result,TEXT("value"))==7 && Bool(*T.Result,TEXT("inherited")));
	T.Execute(TEXT(R"({"do":"rule_quote","quote":"gem","revision":0,"parties":["alice","bob"],"expires":10,"settle":[{"do":"rule_change","key":"gold","owner":"alice","amount":-4}]})"));
	T.Execute(TEXT(R"({"do":"rule_consent","quote":"gem","revision":1})"),1);
	T.Execute(TEXT(R"({"do":"rule_quote","quote":"gem","revision":1,"parties":["alice","bob"],"expires":10,"settle":[{"do":"rule_change","key":"gold","owner":"alice","amount":-5}]})"),2);
	T.Execute(TEXT(R"({"do":"rule_consent","quote":"gem","revision":1})"),3,TEXT("bob"),TEXT("stale_quote"));
	T.Execute(TEXT(R"({"do":"rule_consent","quote":"gem","revision":2})"),4,TEXT("bob"));
	TestTrue(TEXT("consent invalidated"),Str(*T.Result,TEXT("status"))==TEXT("open"));
	T.Execute(TEXT(R"({"do":"rule_consent","quote":"gem","revision":2})"),5);
	TestTrue(TEXT("settled once"),Str(*T.Result,TEXT("status"))==TEXT("settled"));
	T.Execute(TEXT(R"({"do":"rule_read","owner":"alice","key":"gold"})"),6);
	TestTrue(TEXT("new price"), Int(*T.Result,TEXT("value"),-1)==0);
	return true;
}
#endif
