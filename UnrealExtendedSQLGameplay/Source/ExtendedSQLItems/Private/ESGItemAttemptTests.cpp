// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsPaidTargetsSQL, TEXT("UnrealExtendedSQLGameplay.Items.PaidTargetsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsPaidTargetsSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":6},{\"do\":\"item_container_add\",\"container\":\"tray\",\"owner\":\"alice\",\"slots\":2},{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":20},{\"do\":\"item_define\",\"item\":\"part\"},{\"do\":\"item_define\",\"item\":\"seal\"},{\"do\":\"item_give\",\"item\":\"part\",\"stack\":\"blade\",\"to\":\"bag\",\"slot\":0,\"quality\":1},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"lot\",\"to\":\"bag\",\"count\":10}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_attempt_start\",\"attempt\":\"rearrange\",\"deadline\":1000,\"stack\":\"blade\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\"},\"seed\":42,\"requires\":3}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_move\",\"stack\":\"blade\",\"from\":\"bag\",\"to\":\"bag\",\"slot\":4}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"rearrange\",\"score\":4,\"draw\":0.8}"), 0, TEXT("invalid_attempt"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"rearrange\"}"), 0, TEXT("invalid_score"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"rearrange\",\"score\":4}"));
	TestTrue(TEXT("success"),Str(*Out,TEXT("status"))==TEXT("success") && Out->HasField(TEXT("draw")));
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"blade\"}"));
	TestTrue(TEXT("Reorder allows upgrade"),Int(*Out,TEXT("quality"))==2 && Int(*Out,TEXT("revision"))==3);
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_attempt_start\",\"attempt\":\"travel\",\"deadline\":1000,\"stack\":\"blade\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\"}}"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_move\",\"stack\":\"blade\",\"from\":\"bag\",\"to\":\"tray\"}"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_move\",\"stack\":\"blade\",\"from\":\"tray\",\"to\":\"bag\"}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"travel\"}"));
	TestTrue(TEXT("forfeited"),Str(*Out,TEXT("status"))==TEXT("forfeited") && !Out->HasField(TEXT("draw")));
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_attempt_start\",\"attempt\":\"upgrade\",\"deadline\":1000,\"stack\":\"blade\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\"}}"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"item_change\",\"stack\":\"blade\",\"revision\":5,\"quality\":3}"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"item_change\",\"stack\":\"blade\",\"revision\":6,\"quality\":2}"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"upgrade\"}"));
	TestTrue(TEXT("forfeited"),Str(*Out,TEXT("status"))==TEXT("forfeited") && !Out->HasField(TEXT("draw")));
	Step(TEXT("step_16"), TEXT("{\"do\":\"item_attempt_start\",\"attempt\":\"removed\",\"deadline\":1000,\"stack\":\"blade\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\"}}"));
	Step(TEXT("step_17"), TEXT("{\"do\":\"item_take\",\"stack\":\"blade\",\"from\":\"bag\"}"));
	Step(TEXT("step_18"), TEXT("{\"do\":\"item_give\",\"item\":\"part\",\"stack\":\"blade\",\"to\":\"bag\",\"quality\":2}"));
	Step(TEXT("step_19"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"removed\"}"));
	TestTrue(TEXT("forfeited"),Str(*Out,TEXT("status"))==TEXT("forfeited") && !Out->HasField(TEXT("draw")));
	Step(TEXT("step_20"), TEXT("{\"do\":\"item_attempt_start\",\"attempt\":\"damage\",\"deadline\":1000,\"stack\":\"blade\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\"},\"chance\":0,\"failure\":\"damage\"}"));
	Step(TEXT("step_21"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"damage\",\"draw\":0.01}"));
	TestTrue(TEXT("damaged"),Str(*Out,TEXT("status"))==TEXT("damaged") && Out->HasField(TEXT("draw")));
	Step(TEXT("step_22"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"blade\"}"));
	TestTrue(TEXT("Failure lowers grade"),Int(*Out,TEXT("quality"))==1);
	Step(TEXT("step_23"), TEXT("{\"do\":\"item_give\",\"item\":\"seal\",\"stack\":\"ward\",\"to\":\"bag\"}"));
	Step(TEXT("step_24"), TEXT("{\"do\":\"item_attempt_start\",\"attempt\":\"guard\",\"deadline\":1000,\"stack\":\"blade\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\"},\"failure\":\"destroy\",\"protection\":{\"item\":\"seal\",\"from\":\"bag\"},\"requires\":4}"));
	Step(TEXT("step_25"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"guard\",\"score\":3}"));
	TestTrue(TEXT("protected"),Str(*Out,TEXT("status"))==TEXT("protected") && !Out->HasField(TEXT("draw")));
	Step(TEXT("step_26"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"seal\"}"));
	TestTrue(TEXT("Protection spent once"),Int(*Out,TEXT("count"))==0);
	Step(TEXT("step_27"), TEXT("{\"do\":\"item_attempt_start\",\"attempt\":\"timeout\",\"deadline\":1000,\"stack\":\"blade\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\"}}"));
	Step(TEXT("step_28"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"timeout\",\"disconnect\":true}"), 1000);
	TestTrue(TEXT("forfeited"),Str(*Out,TEXT("status"))==TEXT("forfeited") && !Out->HasField(TEXT("draw")));
	TestTrue(TEXT("Deadline is exclusive"),Str(*Out,TEXT("reason"))==TEXT("timeout"));
	Step(TEXT("step_29"), TEXT("{\"do\":\"item_attempt_status\",\"attempt\":\"timeout\"}"), 1000, TEXT("invalid_attempt"), TEXT("bob"));
	Step(TEXT("step_30"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"ore\"}"), 1000);
	TestTrue(TEXT("Seven fees paid"),Int(*Out,TEXT("count"))==3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsNestedAttemptSQL, TEXT("UnrealExtendedSQLGameplay.Items.NestedAttemptSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsNestedAttemptSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":6},{\"do\":\"item_container_add\",\"container\":\"tray\",\"owner\":\"alice\",\"slots\":2},{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":20},{\"do\":\"item_define\",\"item\":\"part\"},{\"do\":\"item_define\",\"item\":\"seal\"},{\"do\":\"item_give\",\"item\":\"part\",\"stack\":\"blade\",\"to\":\"bag\",\"slot\":0,\"quality\":1},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"lot\",\"to\":\"bag\"},{\"do\":\"item_define\",\"item\":\"pouch\"},{\"do\":\"item_give\",\"item\":\"pouch\",\"stack\":\"satchel\",\"to\":\"bag\"},{\"do\":\"item_container_add\",\"container\":\"inside\",\"parent\":\"satchel\",\"slots\":2},{\"do\":\"item_move\",\"stack\":\"blade\",\"from\":\"bag\",\"to\":\"inside\"}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_attempt_start\",\"attempt\":\"trip\",\"deadline\":1000,\"stack\":\"blade\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\"},\"container\":\"inside\"}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_move\",\"stack\":\"satchel\",\"from\":\"bag\",\"to\":\"tray\"}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_move\",\"stack\":\"satchel\",\"from\":\"tray\",\"to\":\"bag\"}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"trip\"}"));
	TestTrue(TEXT("forfeited"),Str(*Out,TEXT("status"))==TEXT("forfeited") && !Out->HasField(TEXT("draw")));
	TestTrue(TEXT("Ancestor ABA is a real transfer"),Str(*Out,TEXT("reason"))==TEXT("target_changed"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsAttemptRefundSQL, TEXT("UnrealExtendedSQLGameplay.Items.AttemptRefundSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsAttemptRefundSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":6},{\"do\":\"item_container_add\",\"container\":\"tray\",\"owner\":\"alice\",\"slots\":2},{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":20},{\"do\":\"item_define\",\"item\":\"part\"},{\"do\":\"item_define\",\"item\":\"seal\"},{\"do\":\"item_give\",\"item\":\"part\",\"stack\":\"blade\",\"to\":\"bag\",\"slot\":0,\"quality\":1},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"lot\",\"to\":\"bag\",\"count\":5,\"cost\":17,\"quality\":2,\"variant\":\"fine\",\"state\":{\"maker\":\"smith\"}},{\"do\":\"item_give\",\"item\":\"seal\",\"stack\":\"ward\",\"to\":\"bag\",\"cost\":4,\"bound\":\"alice\"},{\"do\":\"item_give\",\"item\":\"part\",\"stack\":\"block\",\"to\":\"tray\"}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_attempt_start\",\"attempt\":\"network\",\"deadline\":1000,\"stack\":\"blade\",\"fee\":{\"from\":\"bag\",\"item\":\"ore\",\"count\":2,\"variant\":\"fine\"},\"protection\":{\"item\":\"seal\",\"from\":\"bag\"}}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"lot\"}"));
	TestTrue(TEXT("Fee cut exactly"),Int(*Out,TEXT("cost"))==11 && Int(*Out,TEXT("count"))==3);
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"network\",\"disconnect\":true}"));
	TestTrue(TEXT("refund_due"),Str(*Out,TEXT("status"))==TEXT("refund_due") && !Out->HasField(TEXT("draw")));
	if (!T.Reopen()) return false;
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"network\",\"draw\":0.9}"), 0, TEXT("settled"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"network\",\"to\":\"tray\"}"), 0, TEXT("no_room"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_attempt_status\",\"attempt\":\"network\"}"));
	TestTrue(TEXT("refund_due"),Str(*Out,TEXT("status"))==TEXT("refund_due") && !Out->HasField(TEXT("draw")));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_count\",\"from\":\"tray\",\"item\":\"ore\"}"));
	TestTrue(TEXT("Neither piece paid into a blocked destination"),Int(*Out,TEXT("count"))==0);
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_take\",\"stack\":\"block\",\"from\":\"tray\"}"));
	Step(TEXT("collect"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"network\",\"to\":\"tray\"}"));
	TestTrue(TEXT("refunded"),Str(*Out,TEXT("status"))==TEXT("refunded") && !Out->HasField(TEXT("draw")));
	if (!T.Reopen()) return false;
	Step(TEXT("collect"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"network\",\"to\":\"tray\"}"));
	TestTrue(TEXT("Refund receipt restored"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_attempt_end\",\"attempt\":\"network\",\"to\":\"tray\"}"), 0, TEXT("settled"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"ward\"}"));
	TestTrue(TEXT("Protection identity, cost and binding restored"),Str(*Out,TEXT("container"))==TEXT("tray") && Int(*Out,TEXT("cost"))==4 && Str(*Out,TEXT("bound"))==TEXT("alice"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"stack_1\"}"));
	TestTrue(TEXT("Original two units and their trait and cost"),Int(*Out,TEXT("count"))==2 && Int(*Out,TEXT("cost"))==6 && Int(*Out,TEXT("quality"))==2 && Str(*Out,TEXT("variant"))==TEXT("fine") && Str(Ensure(*Out,TEXT("state")),TEXT("maker"))==TEXT("smith"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"blade\"}"));
	TestTrue(TEXT("Disconnect did not upgrade"),Int(*Out,TEXT("quality"))==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsAttemptRaceSQL, TEXT("UnrealExtendedSQLGameplay.Items.AttemptRaceSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsAttemptRaceSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":6},{\"do\":\"item_container_add\",\"container\":\"tray\",\"owner\":\"alice\",\"slots\":2},{\"do\":\"item_define\",\"item\":\"ore\",\"max_stack\":20},{\"do\":\"item_define\",\"item\":\"part\"},{\"do\":\"item_define\",\"item\":\"seal\"},{\"do\":\"item_give\",\"item\":\"part\",\"stack\":\"blade\",\"to\":\"bag\",\"slot\":0,\"quality\":1},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"lot\",\"to\":\"bag\",\"count\":2}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_attempt_start\",\"attempt\":\"race\",\"deadline\":1000,\"stack\":\"blade\",\"fee\":{\"item\":\"ore\",\"from\":\"bag\"}}"));
	FESGRequest Try[2];
	FESGResult Reply[2];
	for (int32 I=0; I<2; ++I)
	{
		auto Body = MakeShared<FJsonObject>();
		Body->SetStringField(TEXT("do"),TEXT("item_attempt_end"));
		Body->SetStringField(TEXT("attempt"),TEXT("race"));
		if (I == 0) Body->SetBoolField(TEXT("disconnect"),true);
		else Body->SetNumberField(TEXT("draw"),.25);
		Try[I] = R;
		Try[I].Request = I == 0 ? TEXT("disconnect") : TEXT("draw");
		Try[I].Input = Json(*Body);
		Submit(T.Db.ToSharedRef(),Try[I],[&Reply,I](FESGResult Response){ Reply[I] = MoveTemp(Response); });
	}
	T.Drain();
	if (!TestTrue(TEXT("Exactly one terminal transition"),Reply[0].bTerminal && Reply[1].bTerminal && Reply[0].bAccepted != Reply[1].bAccepted)) return false;
	const int32 Winner = Reply[0].bAccepted ? 0 : 1;
	TestEqual(TEXT("Loser does not settle"),Reply[1-Winner].Reason,FString(TEXT("settled")));
	if (!T.Reopen()) return false;
	const auto Replay = T.Run(Try[Winner]);
	TestTrue(TEXT("Lost winner reply reconciled"),Replay.bReplay && Replay.Events.IsEmpty());
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_attempt_status\",\"attempt\":\"race\"}"));
	if (!Winner)
	{
		TestTrue(TEXT("Refund retained without draw"),Str(*Out,TEXT("status"))==TEXT("refund_due") && !Out->HasField(TEXT("draw")));
		auto Refund = MakeShared<FJsonObject>();
		Refund->SetStringField(TEXT("do"),TEXT("item_attempt_end"));
		Refund->SetStringField(TEXT("attempt"),TEXT("race"));
		Refund->SetBoolField(TEXT("refund"),true);
		Step(TEXT("refund"),*Json(*Refund));
	}
	else TestTrue(TEXT("Roll preserved"),Str(*Out,TEXT("status"))==TEXT("success") && Num(*Out,TEXT("draw"))==.25);
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"blade\"}"));
	TestTrue(TEXT("Only roll can upgrade"),Int(*Out,TEXT("quality"))==1+Winner);
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"ore\"}"));
	TestTrue(TEXT("Only disconnect can return fee"),Int(*Out,TEXT("count"))==2-Winner);
	return true;
}
#endif
