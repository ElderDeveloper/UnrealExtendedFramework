// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTermsTest, "UnrealExtendedSQLGameplay.Rules.QuoteOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTermsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture F(*this);
	if (!F.Open()) return false;
	const TCHAR* Rate=TEXT(R"({"do":"rule_setting_read","key":"price"})");
	F.Send(TEXT("shop"),TEXT(R"({"do":[
		{"do":"rule_fact","key":"stock","value":1},{"do":"rule_fact","key":"coins","owner":"bob","value":9},
		{"do":"rule_setting","key":"price","revision":0,"default":4,"min":1,"max":10,"public":true},
		{"do":"rule_schedule","job":"return","duration":20,"actions":[{"do":"rule_change","key":"wage","amount":4}]}
	]})"));
	TestEqual(TEXT("public price"), Int(*Parse(F.Send(TEXT("visible"),Rate,1,TEXT(""),TEXT("bob")).Output),TEXT("value")),int64(4));
	const TCHAR* Forecast=TEXT(R"({"do":"loot_forecast","seed":31,"entry":"fair","trials":8,"gate":1,"picks":1,
		"entries":[{"id":"fair","chance":1,"only_when":{"ask":"rule_setting_read","key":"price","at_most":5},
		"actions":[{"do":"rule_change","key":"award","amount":1}]}]})");
	if (ESG::IsFeatureLoaded(TEXT("loot")))
	{
		auto Before=F.Send(TEXT("before"),Forecast,1,TEXT(""),TEXT("bob"));
		TestEqual(TEXT("public setting enables forecast"),Int(*Parse(Before.Output),TEXT("hits"),-1),int64(8));
	}
	const TCHAR* Quote=TEXT(R"({"do":"rule_quote","quote":"old","revision":0,"parties":["alice","bob"],"expires":10,
		"hold":[{"do":"rule_change","key":"stock","amount":-1}],
		"release":[{"do":"rule_change","key":"stock","amount":1}],
		"settle":[{"do":"rule_change","key":"coins","owner":"bob","amount":-4},{"do":"rule_change","key":"sold","amount":1}]})");
	F.Send(TEXT("reserve"),Quote,1);
	F.Send(TEXT("alice"),TEXT(R"({"do":"rule_consent","quote":"old","revision":1})"),2);
	F.Send(TEXT("hidden"),TEXT(R"({"do":"rule_setting","key":"price","revision":1,"default":6,"public":false})"),3);
	F.Send(TEXT("private"),Rate,3,TEXT("unknown_setting"),TEXT("bob"));
	F.Send(TEXT("bad"),TEXT(R"({"do":"rule_setting","key":"price","revision":2,"default":8})"),3,TEXT("not_writer"),TEXT("bob"));
	if (!F.Reopen()) return false;
	F.Send(TEXT("still_hidden"),Rate,4,TEXT("unknown_setting"),TEXT("bob"));
	if (ESG::IsFeatureLoaded(TEXT("loot")))
	{
		F.Send(TEXT("no_hint"),Forecast,4,TEXT("eligibility_unknown"),TEXT("bob"));
		auto Fresh=F.Send(TEXT("changed"),Forecast,4);
		TestEqual(TEXT("writer forecast sees current private terms"),Int(*Parse(Fresh.Output),TEXT("hits"),-1),int64(0));
	}
	F.Send(TEXT("agree"),TEXT(R"({"do":"rule_consent","quote":"old","revision":1})"),4,TEXT(""),TEXT("bob"));
	F.Send(TEXT("wake"),TEXT(R"({"do":"rule_wake"})"),20);
	F.Send(TEXT("audit"),TEXT(R"({"when":{"all":[{"ask":"rule_read","key":"sold","is":1},
		{"ask":"rule_read","key":"sold","owner":"bob","is":0},{"ask":"rule_read","key":"coins","owner":"bob","is":5},
		{"ask":"rule_read","key":"wage","is":4},{"ask":"rule_setting_read","key":"price","is":6}]},
		"do":"rule_change","key":"stock","amount":1})"),20);

	// Two independent quotes compete for one copy. A service can release only the winning hold.
	TArray<FESGResult> Results;
	for (const auto* Name : {TEXT("tea"),TEXT("cake")})
	{
		FESGRequest R;
		R.Scope=TEXT("test_world"); R.Issuer=TEXT("alice"); R.Request=Name; R.Now=21;
		R.Input=FString(Quote).Replace(TEXT("\"old\""),*(FString(TEXT("\""))+Name+TEXT("\""))).Replace(TEXT(":10,"),TEXT(":25,"));
		Submit(F.Db.ToSharedRef(),MoveTemp(R),[&Results](FESGResult Reply){ Results.Add(MoveTemp(Reply)); });
	}
	F.Drain();
	if (!TestTrue(TEXT("one winner and one business refusal"),Results.Num()==2 && Results[0].bAccepted &&
		Results[1].bTerminal && Results[1].Reason==TEXT("insufficient"))) return false;
	const TCHAR* Expire=TEXT(R"({"do":"rule_expire_quote","quote":"tea","revision":1})");
	F.Send(TEXT("early"),Expire,24,TEXT("not_due"),TEXT("clock"));
	F.Send(TEXT("due"),Expire,25,TEXT(""),TEXT("clock"));
	if (!F.Reopen()) return false;
	TestTrue(TEXT("one release only"),F.Send(TEXT("due"),Expire,26,TEXT(""),TEXT("clock")).bReplay);
	F.Send(TEXT("closed"),Expire,26,TEXT("stale_quote"),TEXT("clock"));
	F.Send(TEXT("verify"),TEXT(R"({"when":{"all":[{"ask":"rule_read","key":"stock","is":1},
		{"ask":"rule_read","owner":"clock","key":"stock","is":0}]},"do":"rule_read","key":"sold"})"),27);
	F.Send(TEXT("publish"),TEXT(R"({"do":"rule_setting","key":"price","revision":2,"override":4,"public":true})"),28);
	if (!F.Reopen()) return false;
	const auto Pin=Parse(F.Send(TEXT("new_public"),Rate,29,TEXT(""),TEXT("bob")).Output);
	TestTrue(TEXT("reconnected observer receives override"),Int(*Pin,TEXT("value"))==4 && !Bool(*Pin,TEXT("inherited")));
	F.Send(TEXT("revert"),TEXT(R"({"do":"rule_setting","key":"price","revision":3,"reset":true})"),30);
	const auto Restored=Parse(F.Send(TEXT("default"),Rate,30,TEXT(""),TEXT("bob")).Output);
	TestTrue(TEXT("same observer sees restored default"),Int(*Restored,TEXT("value"))==6 && Bool(*Restored,TEXT("inherited")));
	return true;
}
#endif
