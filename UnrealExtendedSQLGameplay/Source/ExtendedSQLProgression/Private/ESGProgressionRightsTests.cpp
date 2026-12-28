// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionConversionTest, "UnrealExtendedSQLGameplay.Progression.Conversion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionConversionTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":"progression_open","track":"ring","wallet_cap":400,
		"nodes":{"trail":{"entry":true,"cap":2,"price":100,"rank_step":4}}})"));
	DB.Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","key":"gold","value":400})"));
	DB.Send(TEXT("buy"), TEXT(R"({"do":"progression_buy","track":"ring","path":["trail","trail"],"revision":0,"total":204,"expires":100})"));
	DB.Send(TEXT("change"), TEXT(R"({"do":"progression_reprice","track":"ring","node":"trail","price":140,"revision":1})"));
	DB.Send(TEXT("fill"), TEXT(R"({"do":"rule_change","key":"gold","amount":10})"));
	const auto Zero = Parse(DB.Send(TEXT("zero"), TEXT(R"({"do":"progression_grant","track":"ring","revision":2,"source":"first",
		"node":"trail","at_cap":"convert_all","refund_policy":"record_zero"})")).Output);
	TestEqual(TEXT("Terminal zero source"), Str(*Zero, TEXT("outcome")), FString(TEXT("zero")));
	const auto View = Parse(DB.Send(TEXT("preview"), TEXT(R"({"do":"progression_preview_grant","track":"ring","source":"second",
		"node":"trail","at_cap":"convert_all","refund_policy":"defer"})")).Output);
	TestEqual(TEXT("Both original prices"), Int(*View, TEXT("refund")), int64(204));
	TestEqual(TEXT("Both rights identified"), Arr(*View, TEXT("purchases")).Num(), 2);
	const auto Queued = Parse(DB.Send(TEXT("queue"), TEXT(R"({"do":"progression_grant","track":"ring","revision":3,"source":"second",
		"node":"trail","at_cap":"convert_all","refund_policy":"defer"})")).Output);
	TestEqual(TEXT("Queued until capacity exists"), Str(*Queued, TEXT("outcome")), FString(TEXT("deferred")));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("space"), TEXT(R"({"do":"rule_change","key":"gold","amount":-10})"));
	DB.Send(TEXT("reset"), TEXT(R"({"do":"progression_reset","track":"ring","revision":4,"remove":["trail"],"net":204})"));
	DB.Send(TEXT("rebuy"), TEXT(R"({"do":"progression_buy","track":"ring","path":["trail","trail"],"revision":5,"total":284,"expires":100})"));
	DB.Send(TEXT("old_queue"), TEXT(R"({"do":"progression_retry_grant","track":"ring","revision":6,"source":"second"})"), 0, TEXT("conversion_changed"));
	const auto Refund = Parse(DB.Send(TEXT("instant"), TEXT(R"({"do":"progression_grant","track":"ring","node":"trail",
		"revision":6,"source":"immediate","at_cap":"convert"})")).Output);
	TestEqual(TEXT("Newest payment returned now"), Int(*Refund, TEXT("refund")), int64(144));
	const auto Reserved = Parse(DB.Send(TEXT("reserve"), TEXT(R"({"do":"progression_grant","track":"ring","node":"trail",
		"revision":7,"source":"voucher","at_cap":"convert","refund_policy":"reserve"})")).Output);
	TestEqual(TEXT("Other source reserves the first leg"), Int(*Reserved, TEXT("refund")), int64(140));
	DB.Send(TEXT("revoke"), TEXT(R"({"do":"progression_revoke","track":"ring","revision":8,"source":"voucher"})"));
	if (!DB.Reopen()) return false;
	const TCHAR* Claim = TEXT(R"({"do":"progression_refund","track":"ring","revision":9,"source":"voucher"})");
	DB.Send(TEXT("collect"), Claim);
	TestTrue(TEXT("Lost refund response"), DB.Send(TEXT("collect"), Claim).bReplay);
	DB.Send(TEXT("again"), TEXT(R"({"do":"progression_refund","track":"ring","revision":10,"source":"voucher"})"), 0, TEXT("no_refund"));
	DB.Send(TEXT("reacquire"), TEXT(R"({"do":"progression_buy","track":"ring","path":["trail"],"revision":10,"total":144,"expires":100})"));
	DB.Send(TEXT("second_reset"), TEXT(R"({"do":"progression_reset","track":"ring","revision":11,"remove":["trail"],"net":144})"));
	DB.Send(TEXT("third_reset"), TEXT(R"({"do":"progression_reset","track":"ring","revision":12,"remove":["trail"],"net":144})"), 0, TEXT("reset_blocked"));
	const auto Wallet = Parse(DB.Send(TEXT("balance"), TEXT(R"({"do":"rule_read","key":"gold"})")).Output);
	TestEqual(TEXT("No duplicate return"), Int(*Wallet, TEXT("value")), int64(400));
	const auto Remaining = Parse(DB.Send(TEXT("rank"), TEXT(R"({"do":"progression_rank","track":"ring","node":"trail"})")).Output);
	TestEqual(TEXT("Independent permanent grant survives"), Int(*Remaining, TEXT("owned")), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionDeferredPaymentTest, "UnrealExtendedSQLGameplay.Progression.DeferredPayment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionDeferredPaymentTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("seed"), TEXT(R"({"do":[{"do":"rule_fact","key":"gold","value":100},
		{"do":"progression_open","track":"ring","wallet_cap":100,"nodes":{"a":{"entry":true,"price":50}}},
		{"do":"progression_buy","track":"ring","revision":0,"path":["a"],"total":50,"expires":30},
		{"do":"rule_change","key":"gold","amount":1},
		{"do":"progression_grant","track":"ring","revision":1,"node":"a","source":"map","at_cap":"convert","refund_policy":"defer"}]})"));
	const TCHAR* Read = TEXT(R"({"do":"progression_rank","track":"ring","node":"a","source":"map"})");
	const auto Before = Parse(DB.Send(TEXT("before"), Read).Output);
	TestEqual(TEXT("Not yet replaced"), Int(*Before, TEXT("purchased")), int64(1));
	DB.Send(TEXT("space"), TEXT(R"({"do":"rule_change","key":"gold","amount":-1})"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("settle"), TEXT(R"({"do":"progression_retry_grant","track":"ring","revision":2,"source":"map"})"));
	DB.Send(TEXT("duplicate"), TEXT(R"({"do":"progression_retry_grant","track":"ring","revision":3,"source":"map"})"), 0, TEXT("conversion_changed"));
	const auto After = Parse(DB.Send(TEXT("after"), Read).Output);
	TestEqual(TEXT("Permanent after payment"), Int(*After, TEXT("owned")), int64(1));
	TestEqual(TEXT("Payment retired"), Int(*After, TEXT("purchased")), int64(0));
	const auto Wallet = Parse(DB.Send(TEXT("wallet"), TEXT(R"({"do":"rule_read","key":"gold"})")).Output);
	TestEqual(TEXT("One return"), Int(*Wallet, TEXT("value")), int64(100));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionIndependentKnowledgeTest, "UnrealExtendedSQLGameplay.Progression.IndependentKnowledge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionIndependentKnowledgeTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const auto Seed = DB.Send(TEXT("guide"), TEXT(R"({"do":"progression_open","track":"guide","nodes":{"pass":{"entry":true}},
		"collections":{"fish":{"unit":"entries","seed":["carp"],"thresholds":[{"at":2,
		"actions":[{"do":"rule_change","key":"space","amount":-1},{"do":"rule_change","key":"badge","amount":1}]}]}}})"));
	TestTrue(TEXT("Seeding is silent"), Seed.Events.IsEmpty());
	DB.Send(TEXT("pass"), TEXT(R"({"do":"progression_grant","track":"guide","revision":0,"node":"pass","source":"permit","until":10})"));
	DB.Send(TEXT("carp"), TEXT(R"({"do":"progression_discover","track":"guide","revision":1,"collection":"fish","entry":"carp","occurrence":"one"})"));
	DB.Send(TEXT("trout"), TEXT(R"({"do":"progression_discover","track":"guide","revision":2,"collection":"fish","entry":"trout","occurrence":"two"})"));
	DB.Send(TEXT("rare"), TEXT(R"({"do":"progression_discover","track":"guide","revision":3,"collection":"fish","entry":"trout","variant":"rare","occurrence":"three"})"));
	DB.Send(TEXT("retry"), TEXT(R"({"do":"progression_discover","track":"guide","revision":4,"collection":"fish","entry":"trout","variant":"rare","occurrence":"three"})"), 0, TEXT("already_credited"));
	const TCHAR* Claim = TEXT(R"({"do":"progression_claim","track":"guide","revision":4,"collection":"fish","at":2})");
	DB.Send(TEXT("blocked"), Claim, 0, TEXT("insufficient"));
	if (!DB.Reopen()) return false;
	const TCHAR* Read = TEXT(R"({"do":"progression_knowledge","track":"guide","collection":"fish","entry":"trout","variant":"rare"})");
	const auto Known = Parse(DB.Send(TEXT("known"), Read, 20).Output);
	TestTrue(TEXT("Known beyond temporary access"), Bool(*Known, TEXT("known")));
	TestEqual(TEXT("Two distinct species"), Int(*Known, TEXT("entries")), int64(2));
	TestEqual(TEXT("Two sightings of trout"), Int(*Known, TEXT("sightings")), int64(2));
	TestEqual(TEXT("One distinct variant"), Int(*Known, TEXT("variants")), int64(1));
	TestFalse(TEXT("Reward pending"), Bool(Ensure(*Known, TEXT("awards")), TEXT("2"), true));
	DB.Send(TEXT("space"), TEXT(R"({"do":"rule_fact","key":"space","value":1})"), 20);
	DB.Send(TEXT("collect"), Claim, 20);
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Receipt survived"), DB.Send(TEXT("collect"), Claim, 21).bReplay);
	DB.Send(TEXT("second"), TEXT(R"({"do":"progression_claim","track":"guide","revision":5,"collection":"fish","at":2})"), 21, TEXT("no_claim"));
	const auto Paid = Parse(DB.Send(TEXT("paid"), Read, 22).Output);
	TestTrue(TEXT("Award settled"), Bool(Ensure(*Paid, TEXT("awards")), TEXT("2")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProgressionHiddenTest, "UnrealExtendedSQLGameplay.Progression.AnAnswerTellsNothingHidden",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGProgressionHiddenTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	// Money, conditions and rewards that only the host may see. The author's part works with them, the answers keep quiet.
	DB.Send(TEXT("open"), TEXT(R"({"do":[{"do":"rule_fact_define","key":"luck","revision":0,"visible":"host"},{"do":"rule_fact_define","key":"merit","revision":0,"visible":"host"},
		{"do":"rule_change","key":"merit","amount":7777},{"do":"progression_open","track":"t","currency":"merit","nodes":{
			"a":{"entry":true,"price":5,"on_gain":[{"do":"rule_change","key":"luck","amount":3}],"on_lose":[{"do":"rule_change","key":"luck","amount":-3}]},
			"b":{"entry":true,"when":{"ask":"rule_read","key":"luck","at_least":2}}}}]})"));
	int32 Serial = 0;
	auto Guest = [&](const TCHAR* Plan)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = FString::Printf(TEXT("guest_%d"), ++Serial);
		R.Input = Plan;
		R.Resolve = [Text = FString(Plan)](const FJsonObject&, const FJsonObject&) { return TSharedPtr<FJsonObject>(Parse(Text)); };
		const auto Reply = DB.Run(R);
		TestTrue(FString(Plan) + TEXT(" => ") + Reply.Reason, Reply.bAccepted);
		for (const TCHAR* Word : {TEXT("luck"), TEXT("balance_after"), TEXT("77")}) TestFalse(FString(Word) + TEXT(" in ") + Reply.Output, Reply.Output.Contains(Word));
		return Parse(Reply.Output);
	};
	const auto Trial = Guest(TEXT(R"({"do":"progression_quote","track":"t","path":["a"],"simulate":true})"));
	TestEqual(TEXT("Only its own rank is worth a word"), Arr(*Trial, TEXT("benefits")).Num(), 1);
	TestTrue(TEXT("It hears that it can pay"), Bool(*Trial, TEXT("affordable")));
	TestEqual(TEXT("A closed node"), Str(*Obj(*Obj(*Guest(TEXT(R"({"do":"progression_view","track":"t"})")), TEXT("nodes")), TEXT("b")), TEXT("why")), FString(TEXT("condition")));
	Guest(TEXT(R"({"do":"progression_buy","track":"t","revision":0,"path":["a"],"total":5,"expires":9000})"));
	Guest(TEXT(R"({"do":"progression_quote","track":"t","node":"b"})"));
	Guest(TEXT(R"({"do":"progression_preview_reset","track":"t","remove":["a"]})"));
	Guest(TEXT(R"({"do":"progression_reset","track":"t","revision":1,"remove":["a"],"net":5})"));
	TestEqual(TEXT("The author's steps have run both ways"), Int(*Parse(DB.Send(TEXT("luck"), TEXT(R"({"do":"rule_read","key":"luck"})")).Output), TEXT("value")), int64(0));
	return true;
}
#endif
