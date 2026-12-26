// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsProductionSQL, TEXT("UnrealExtendedSQLGameplay.Items.ProductionSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsProductionSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Execute = [&](const FString& Key, const FString& Input, int64 Now, const FString& Refusal, bool Preview = false)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = Key;
		R.Now = Now;
		R.Input = Input;
		R.bPreview = Preview;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(Key + TEXT(" ") + Result.Reason, Result.bAccepted == Refusal.IsEmpty() && Result.Reason == Refusal);
	};
	Execute(TEXT("step_1"), TEXT(R"({"do":[{"do":"item_container_add","container":"bag","owner":"alice","slots":2},{"do":"item_container_add","container":"tray","owner":"alice","slots":1},{"do":"item_define","item":"ore","max_stack":10},{"do":"item_define","item":"blade"},{"do":"item_give","item":"ore","stack":"ore_lot","count":5,"to":"bag","cost":17},{"do":"item_give","item":"ore","stack":"blocking","to":"tray"},{"do":"rule_fact","key":"coins","value":20}]})"), 0, TEXT(""));
	Execute(TEXT("step_2"), TEXT(R"({"do":"item_job_start","job":"smelt","lane":"smith","duration":100,"fee":12,"currency":"coins","stacks":[{"stack":"ore_lot","count":2}],"output":{"item":"blade","to":"tray"}})"), 0, TEXT(""));
	Execute(TEXT("step_3"), TEXT(R"({"do":"item_inspect","stack":"ore_lot"})"), 0, TEXT(""));
	TestTrue(TEXT("Original remainder holds exact residual"), Int(*Out,TEXT("count"))==3 && Int(*Out,TEXT("cost"))==11);
	if (!T.Reopen()) return false;
	Execute(TEXT("step_4"), TEXT(R"({"do":"item_take","from":"bag","item":"ore","count":4})"), 50, TEXT("missing"));
	Execute(TEXT("step_5"), TEXT(R"({"do":"item_job_complete","job":"smelt"})"), 100, TEXT(""));
	Execute(TEXT("step_6"), TEXT(R"({"do":"item_job_collect","job":"smelt"})"), 101, TEXT("no_room"));
	if (!T.Reopen()) return false;
	Execute(TEXT("step_7"), TEXT(R"({"do":"item_take","from":"tray","item":"ore"})"), 102, TEXT(""));
	Execute(TEXT("deliver"), TEXT(R"({"do":"item_job_collect","job":"smelt"})"), 103, TEXT(""));
	if (!T.Reopen()) return false;
	Execute(TEXT("deliver"), TEXT(R"({"do":"item_job_collect","job":"smelt"})"), 105, TEXT(""));
	TestTrue(TEXT("Recovered delivery receipt"), Result.bReplay && Result.Events.IsEmpty());
	Execute(TEXT("step_8"), TEXT(R"({"do":"item_job_collect","job":"smelt"})"), 106, TEXT("not_ready"));
	Execute(TEXT("step_9"), TEXT(R"({"do":"item_job_start","job":"cancel_me","lane":"smith","duration":100,"fee":12,"currency":"coins","stacks":[{"stack":"ore_lot","count":2}],"output":{"item":"blade","to":"tray"}})"), 107, TEXT("insufficient"));
	Execute(TEXT("step_10"), TEXT(R"({"do":"rule_change","key":"coins","amount":4})"), 108, TEXT(""));
	Execute(TEXT("step_11"), TEXT(R"({"do":"item_job_start","job":"cancel_me","lane":"smith","duration":100,"fee":12,"currency":"coins","stacks":[{"stack":"ore_lot","count":2}],"output":{"item":"blade","to":"tray"}})"), 109, TEXT(""));
	Execute(TEXT("step_12"), TEXT(R"({"do":"item_job_cancel","job":"cancel_me"})"), 110, TEXT(""));
	Execute(TEXT("step_13"), TEXT(R"({"do":"item_job_cancel","job":"cancel_me"})"), 111, TEXT("not_ready"));
	Execute(TEXT("step_14"), TEXT(R"({"do":"rule_read","key":"coins"})"), 112, TEXT(""));
	TestTrue(TEXT("Cancelled fee returned once"), Int(*Out,TEXT("value"))==12);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsExchangeSQL, TEXT("UnrealExtendedSQLGameplay.Items.ExchangeSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsExchangeSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("prepare"), TEXT(R"({"do":[{"do":"item_define","item":"ore","max_stack":5},{"do":"item_define","item":"sword"},{"do":"item_container_add","owner":"alice","container":"alice","slots":1},{"do":"item_give","item":"ore","to":"alice","count":5},{"do":"item_container_add","owner":"bob","container":"bob","slots":1},{"do":"item_give","item":"ore","to":"bob","count":5},{"do":"item_container_add","container":"chest","shared":true,"owner":"party","slots":1},{"do":"item_open","container":"chest","ttl":100,"verified":true},{"do":"item_give","to":"chest","item":"ore","count":5,"verified":true,"access":{"chest":1}}]})"));
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("alice");
	R.Request = TEXT("expired");
	R.Input = TEXT(R"({"do":[{"do":"item_take","from":"chest","item":"ore","count":5,"verified":true,"access":{"chest":1}},{"do":"item_give","to":"chest","item":"sword","verified":true,"access":{"chest":1}},{"do":"rule_change","key":"fame","owner":"party","amount":1}]})");
	R.Now = 99;
	R.bPreview = true;
	TestTrue(TEXT("Valid smith quote"), T.Run(R).bAccepted);
	R.bPreview = false;
	R.Now = 100;
	TestTrue(TEXT("Expired binding blocks commit"), T.Run(R).Reason == TEXT("access_expired"));
	const auto Verify = [&](const TCHAR* Key, const TCHAR* Body, int64 At, const TCHAR* Field, int64 Amount)
	{
		const auto Reply = T.Send(Key, Body, At);
		TestTrue(Key, Int(*Parse(Reply.Output), Field, -1) == Amount);
	};
	Verify(TEXT("fame_before"), TEXT(R"({"do":"rule_read","owner":"party","key":"fame"})"), 100, TEXT("value"), 0);
	T.Send(TEXT("renew"), TEXT(R"({"do":"item_open","container":"chest","ttl":100,"verified":true})"), 101);
	T.Send(TEXT("old"), *R.Input, 101, TEXT("access_expired"));
	Verify(TEXT("still_ore"), TEXT(R"({"do":"item_count","from":"chest","item":"ore","verified":true,"access":{"chest":2}})"), 101, TEXT("count"), 5);
	const auto Granted = T.Send(TEXT("other"), TEXT(R"({"do":"item_open","container":"chest","ttl":100,"verified":true})"), 102, TEXT(""), TEXT("bob"));
	R.Request = TEXT("smith");
	R.ExpectedRevision = Granted.Revision;
	R.Input = TEXT(R"({"do":[{"do":"item_take","from":"chest","item":"ore","count":5,"verified":true,"access":{"chest":2}},{"do":"item_give","to":"chest","item":"sword","verified":true,"access":{"chest":2}},{"do":"rule_change","key":"fame","owner":"party","amount":1}]})");
	R.Now = 103;
	auto Other = R;
	Other.Issuer = TEXT("bob");
	Other.Input = TEXT(R"({"do":[{"do":"item_take","from":"chest","item":"ore","count":5,"verified":true,"access":{"chest":3}},{"do":"item_give","to":"chest","item":"sword","verified":true,"access":{"chest":3}},{"do":"rule_change","key":"fame","owner":"party","amount":1}]})");
	TestTrue(TEXT("First purchase wins"), T.Run(R).bAccepted);
	TestTrue(TEXT("Second buyer needs a new quote"), T.Run(Other).Reason == TEXT("stale_revision"));
	Other.Request = TEXT("retry");
	Other.ExpectedRevision = -1;
	TestTrue(TEXT("Private ore cannot cover a chest shortfall"), T.Run(Other).Reason == TEXT("missing"));
	if (!T.Reopen()) return false;
	R.Now = 105;
	const auto Replay = T.Run(R);
	TestTrue(TEXT("Lost answer replayed without duplicate payment"), Replay.bAccepted && Replay.bReplay && Replay.Events.IsEmpty());
	Verify(TEXT("sword"), TEXT(R"({"do":"item_count","from":"chest","item":"sword","verified":true,"access":{"chest":2}})"), 106, TEXT("count"), 1);
	Verify(TEXT("ore"), TEXT(R"({"do":"item_count","from":"chest","item":"ore","verified":true,"access":{"chest":2}})"), 106, TEXT("count"), 0);
	Verify(TEXT("fame_after"), TEXT(R"({"do":"rule_read","owner":"party","key":"fame"})"), 106, TEXT("value"), 1);
	Verify(TEXT("alice_bag"), TEXT(R"({"do":"item_count","from":"alice","item":"ore"})"), 106, TEXT("count"), 5);
	Verify(TEXT("bob_bag"), TEXT(R"({"do":"item_count","from":"bob","item":"ore"})"), 106, TEXT("count"), 5);
	T.Send(TEXT("close"), TEXT(R"({"do":"item_close","container":"chest","generation":2})"), 107);
	T.Send(TEXT("closed"), TEXT(R"({"do":"item_count","from":"chest","verified":true,"access":{"chest":2}})"), 107, TEXT("access_expired"));
	return true;
}
#endif
