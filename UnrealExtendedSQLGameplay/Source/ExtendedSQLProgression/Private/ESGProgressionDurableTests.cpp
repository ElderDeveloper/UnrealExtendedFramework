// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionDurableTest, "UnrealExtendedSQLGameplay.Progression.HistoricalPrices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionDurableTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("crew");
	R.Issuer = TEXT("ada");
	auto Send = [&](const FString& Key, const FString& Plan, bool bAccept = true)
	{
		R.Request = Key;
		R.Input = Plan;
		const auto Result = DB.Run(R);
		TestEqual(Key + TEXT(" ") + Result.Reason, Result.bAccepted, bAccept);
		return Result;
	};
	Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","key":"gold","value":100})"));
	Send(TEXT("track"), TEXT(R"({"do":"progression_open","track":"atlas","nodes":{
		"a":{"entry":true,"price":10,"category":"roads"},"b":{"entry":true,"price":10,"category":"roads"},
		"c":{"from":["a","b"],"price":15,"category":"roads","increase":5,"on_buy":[{"do":"rule_change","key":"badge","amount":1}]},
		"d":{"entry":true,"price":2,"excludes":["a"]}}})"));
	Send(TEXT("budget"), TEXT(R"({"do":"progression_quote","track":"atlas","node":"c","budget":1})"), false);
	const auto Quote = Send(TEXT("quote"), TEXT(R"({"do":"progression_quote","track":"atlas","node":"c"})"));
	const auto Data = Parse(Quote.Output);
	TestEqual(TEXT("Reprice within the path"), Int(*Data, TEXT("total")), int64(30));
	if (!TestEqual(TEXT("Two legs"), Arr(*Data, TEXT("path")).Num(), 2)) return false;
	TestEqual(TEXT("Stable lexical tie"), Arr(*Data, TEXT("path"))[0]->AsString(), FString(TEXT("a")));
	const TCHAR* Buy = TEXT(R"({"do":"progression_buy","track":"atlas","revision":0,"path":["a","c"],"costs":[10,20],"total":30,"expires":100})");
	Send(TEXT("wrong_prices"), TEXT(R"({"do":"progression_buy","track":"atlas","revision":0,"path":["a","c"],"costs":[5,25],"total":30,"expires":100})"), false);
	R.Request = TEXT("buy");
	R.Input = Buy;
	auto Replies = MakeShared<TArray<FESGResult>>();
	for (int32 I = 0; I < 2; ++I)
	{
		Submit(DB.Db.ToSharedRef(), R, [Replies](FESGResult Reply) { Replies->Add(MoveTemp(Reply)); });
		R.Request = TEXT("competitor");
	}
	DB.Drain();
	if (!TestEqual(TEXT("Both replies"), Replies->Num(), 2)) return false;
	TestTrue(TEXT("One writer wins"), (*Replies)[0].bAccepted && !(*Replies)[1].bAccepted);
	if (!DB.Reopen()) return false;
	Send(TEXT("sale"), TEXT(R"({"do":"progression_reprice","track":"atlas","revision":1,"node":"c","price":1})"));
	TestTrue(TEXT("Lost reply returns original quote"), Send(TEXT("buy"), Buy).bReplay);
	Send(TEXT("grant"), TEXT(R"({"do":"progression_grant","track":"atlas","revision":2,"node":"b","source":"map"})"));
	Send(TEXT("reset"), TEXT(R"({"do":"progression_reset","track":"atlas","revision":3,"remove":["a"],"net":10})"));
	Send(TEXT("refund"), TEXT(R"({"do":"progression_reset","track":"atlas","revision":4,"remove":["c"],"net":20})"));
	const auto Survivor = Send(TEXT("rank"), TEXT(R"({"do":"progression_rank","track":"atlas","node":"b"})"));
	TestEqual(TEXT("Permanent source survives"), Int(*Parse(Survivor.Output), TEXT("rank")), int64(1));
	const auto Wallet = Send(TEXT("gold"), TEXT(R"({"do":"rule_read","key":"gold"})"));
	const auto Badge = Send(TEXT("badge"), TEXT(R"({"do":"rule_read","key":"badge"})"));
	TestEqual(TEXT("Both historic payments returned"), Int(*Parse(Wallet.Output), TEXT("value")), int64(100));
	TestEqual(TEXT("One acquisition grant"), Int(*Parse(Badge.Output), TEXT("value")), int64(1));
	return true;
}
#endif
