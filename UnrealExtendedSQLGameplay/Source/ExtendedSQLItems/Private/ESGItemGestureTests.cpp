// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsGestureSQL, TEXT("UnrealExtendedSQLGameplay.Items.GestureSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsGestureSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"ore\",\"weight\":2,\"max_stack\":5},{\"do\":\"item_define\",\"item\":\"gem\",\"weight\":1},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":5},{\"do\":\"item_container_add\",\"container\":\"chest\",\"owner\":\"alice\",\"slots\":5},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"lot\",\"to\":\"bag\",\"slot\":0,\"count\":4},{\"do\":\"item_give\",\"item\":\"gem\",\"stack\":\"jewel\",\"to\":\"bag\",\"slot\":1,\"quality\":7},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"target\",\"to\":\"chest\",\"slot\":0,\"count\":4}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"drag\",\"from\":\"bag\",\"stack\":\"lot\",\"revision\":1}"), 0, TEXT("bad_gesture"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"swap\",\"from\":\"bag\",\"stack\":\"lot\",\"revision\":1,\"other\":\"jewel\"}"), 0, TEXT("bad_gesture"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"swap\",\"from\":\"bag\",\"stack\":\"lot\",\"revision\":1,\"other\":\"jewel\",\"other_revision\":2}"), 0, TEXT("moved_on"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"split\",\"from\":\"bag\",\"stack\":\"lot\",\"revision\":1,\"count\":4}"), 0, TEXT("bad_quantity"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"drag\",\"from\":\"bag\",\"stack\":\"jewel\",\"revision\":1,\"slot\":0}"), 0, TEXT("no_room"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"quick\",\"from\":\"bag\",\"stack\":\"lot\",\"revision\":0,\"to\":\"chest\"}"), 0, TEXT("bad_gesture"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"quick\",\"from\":\"bag\",\"stack\":\"lot\",\"revision\":1,\"to\":\"chest\",\"slot\":4}"), 0, TEXT("bad_gesture"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"drag\",\"from\":\"bag\",\"stack\":\"jewel\",\"revision\":1,\"slot\":3,\"turn\":\"false\"}"), 0, TEXT("bad_gesture"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"sort\",\"container\":\"bag\",\"sort\":\"untrusted\"}"), 0, TEXT("invalid_sort"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"split\",\"from\":\"bag\",\"stack\":\"lot\",\"revision\":1,\"count\":2}"));
	if (!Obj(*Out,TEXT("plan"))) return false;
	const FString Split=Json(*Obj(*Out,TEXT("plan")));
	if (Arr(*Out,TEXT("transfers")).Num()!=1) return false;
	const auto Part=Arr(*Out,TEXT("transfers"))[0]->AsObject();
	TestTrue(TEXT("Separate new stack"),Str(*Part,TEXT("source"))==TEXT("lot") && Str(*Part,TEXT("stack"))==TEXT("stack_1") && Int(*Part,TEXT("count"))==2 && Int(*Part,TEXT("slot"))==2 && Arr(*Part,TEXT("cells")).Num()==1);
	TestTrue(TEXT("No staging events"),Result.Events.IsEmpty());
	Step(TEXT("step_12"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"lot\"}"));
	TestTrue(TEXT("Anchor and source"),Int(*Out,TEXT("slot"),-1)==0 && Int(*Out,TEXT("revision"))==1 && Int(*Out,TEXT("count"))==4);
	Step(TEXT("split"),*Split);
	if (!T.Reopen()) return false;
	Step(TEXT("split"),*Split);
	TestTrue(TEXT("Retry with same receipt"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_13"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"lot\"}"));
	TestTrue(TEXT("Anchor and source"),Int(*Out,TEXT("slot"),-1)==0 && Int(*Out,TEXT("revision"))==2 && Int(*Out,TEXT("count"))==2);
	Step(TEXT("step_14"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"stack_1\"}"));
	TestTrue(TEXT("Anchor and source"),Int(*Out,TEXT("slot"),-1)==2 && Int(*Out,TEXT("revision"))==2 && Int(*Out,TEXT("count"))==2);
	Step(TEXT("step_15"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"sort\",\"container\":\"bag\",\"sort\":\"quality\"}"));
	if (!Obj(*Out,TEXT("plan"))) return false;
	const FString Sorted=Json(*Obj(*Out,TEXT("plan")));
	TestTrue(TEXT("All movable parts named"),Arr(Ensure(*Out,TEXT("plan")),TEXT("moves")).Num()==3 && Arr(*Out,TEXT("transfers")).Num()==3);
	Step(TEXT("sorted"),*Sorted);
	Step(TEXT("step_16"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"jewel\"}"));
	TestTrue(TEXT("Anchor and source"),Int(*Out,TEXT("slot"),-1)==0 && Int(*Out,TEXT("revision"))==2 && Int(*Out,TEXT("count"))==1);
	Step(TEXT("step_17"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"lot\"}"));
	TestTrue(TEXT("Anchor and source"),Int(*Out,TEXT("slot"),-1)==1 && Int(*Out,TEXT("revision"))==4 && Int(*Out,TEXT("count"))==4);
	Step(TEXT("stale"),*Split,0,TEXT("moved_on"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsGestureRaceSQL, TEXT("UnrealExtendedSQLGameplay.Items.GestureRaceSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsGestureRaceSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"ore\",\"weight\":2,\"max_stack\":5},{\"do\":\"item_define\",\"item\":\"gem\",\"weight\":1},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":5},{\"do\":\"item_container_add\",\"container\":\"chest\",\"owner\":\"alice\",\"slots\":5},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"lot\",\"to\":\"bag\",\"slot\":0,\"count\":4},{\"do\":\"item_give\",\"item\":\"gem\",\"stack\":\"jewel\",\"to\":\"bag\",\"slot\":1,\"quality\":7},{\"do\":\"item_give\",\"item\":\"ore\",\"stack\":\"target\",\"to\":\"chest\",\"slot\":0,\"count\":4}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"quick\",\"from\":\"bag\",\"stack\":\"lot\",\"revision\":1,\"to\":\"chest\"}"));
	if (!Obj(*Out,TEXT("plan"))) return false;
	const FString Quick=Json(*Obj(*Out,TEXT("plan")));
	if (Arr(*Out,TEXT("transfers")).Num()!=2) return false;
	const auto Target=Arr(*Out,TEXT("transfers"))[0]->AsObject();
	const auto Left=Arr(*Out,TEXT("transfers"))[1]->AsObject();
	TestTrue(TEXT("Receiver full then remainder"),Str(*Target,TEXT("stack"))==TEXT("target") && Int(*Target,TEXT("count"))==1 && Int(*Target,TEXT("total"))==5 && Str(*Left,TEXT("stack"))==TEXT("lot") && Int(*Left,TEXT("count"))==3 && Int(*Left,TEXT("slot"))==1);
	TestTrue(TEXT("Both bag deltas"),Num(Ensure(*Out,TEXT("weights")),TEXT("bag"))==-8 && Num(Ensure(*Out,TEXT("weights")),TEXT("chest"))==8);
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"swap\",\"from\":\"bag\",\"stack\":\"lot\",\"revision\":1,\"other\":\"jewel\",\"other_revision\":1}"));
	if (!Obj(*Out,TEXT("plan"))) return false;
	const FString Exchange=Json(*Obj(*Out,TEXT("plan")));
	TestEqual(TEXT("Two explicit anchors"),Arr(Ensure(*Out,TEXT("plan")),TEXT("moves")).Num(),2);
	Step(TEXT("wrong_owner"),*Exchange,0,TEXT("access_denied"),TEXT("bob"));
	FESGRequest Try[2]={R,R};
	Try[0].Input=Exchange;
	Try[1].Input=Quick;
	FESGResult Reply[2];
	for (int32 I=0; I<2; ++I)
	{
		Try[I].Issuer=TEXT("alice");
		Try[I].Request=I ? TEXT("quick") : TEXT("exchange");
		Submit(T.Db.ToSharedRef(),Try[I],[&Reply,I](FESGResult Answer){Reply[I]=MoveTemp(Answer);});
	}
	T.Drain();
	if (!TestTrue(TEXT("One move wins"),Reply[0].bTerminal && Reply[1].bTerminal && Reply[0].bAccepted!=Reply[1].bAccepted)) return false;
	TestTrue(TEXT("Loser reports stale source"),Reply[Reply[0].bAccepted ? 1 : 0].Reason==TEXT("moved_on"));
	if (!T.Reopen()) return false;
	for (int32 I=0; I<2; ++I)
	{
		const auto Replay=T.Run(Try[I]);
		TestTrue(TEXT("Settled decision"),Replay.bReplay && Replay.bAccepted==Reply[I].bAccepted && Replay.Events.IsEmpty());
	}
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"lot\"}"));
	TestTrue(TEXT("ID follows the winner"),Str(*Out,TEXT("container"))==FString(Reply[0].bAccepted ? TEXT("bag") : TEXT("chest")) && Int(*Out,TEXT("slot"))==1 && Int(*Out,TEXT("count"))== (Reply[0].bAccepted ? 4 : 3));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"jewel\"}"));
	TestTrue(TEXT("The other piece moved only for a swap"),Int(*Out,TEXT("slot"))==int64(!Reply[0].bAccepted));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsGestureGridSQL, TEXT("UnrealExtendedSQLGameplay.Items.GestureGridSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsGestureGridSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"blade\",\"width\":2,\"height\":1,\"rotate\":true,\"tags\":[\"tool\"],\"also_fills\":[\"offhand\"]},{\"do\":\"item_define\",\"item\":\"stone\"},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":6,\"columns\":3},{\"do\":\"item_container_add\",\"container\":\"gear\",\"owner\":\"alice\",\"slots\":2,\"slot_names\":[{\"name\":\"mainhand\",\"accepts\":[\"tool\"]},{\"name\":\"offhand\",\"accepts\":[\"tool\"]}]},{\"do\":\"item_container_add\",\"container\":\"ground\",\"owner\":\"alice\",\"slots\":4,\"world\":true},{\"do\":\"item_give\",\"item\":\"stone\",\"stack\":\"block\",\"to\":\"bag\",\"slot\":0},{\"do\":\"item_give\",\"item\":\"blade\",\"stack\":\"saber\",\"to\":\"bag\",\"slot\":3}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"free\",\"from\":\"bag\",\"stack\":\"saber\",\"revision\":1}"));
	if (!Obj(*Out,TEXT("plan"))) return false;
	const FString Fit=Json(*Obj(*Out,TEXT("plan")));
	if (Arr(*Out,TEXT("transfers")).Num()!=1) return false;
	const auto Preview=Arr(*Out,TEXT("transfers"))[0]->AsObject();
	TestTrue(TEXT("First full footprint"),Int(*Preview,TEXT("slot"),-1)==1 && Arr(*Preview,TEXT("cells")).Num()==2);
	Step(TEXT("fit"),*Fit);
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"drag\",\"from\":\"bag\",\"stack\":\"saber\",\"revision\":2,\"slot\":2,\"turn\":true}"));
	if (!Obj(*Out,TEXT("plan"))) return false;
	const FString Rotate=Json(*Obj(*Out,TEXT("plan")));
	Step(TEXT("rotate"),*Rotate);
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"saber\"}"));
	TestTrue(TEXT("Rotated drag"),Int(*Out,TEXT("slot"))==2 && Bool(*Out,TEXT("turn")));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"equip\",\"from\":\"bag\",\"stack\":\"saber\",\"revision\":3,\"to\":\"gear\",\"slot_name\":\"head\"}"), 0, TEXT("invalid_slot"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"equip\",\"from\":\"bag\",\"stack\":\"saber\",\"revision\":3,\"to\":\"gear\",\"slot_name\":\"mainhand\"}"));
	if (!Obj(*Out,TEXT("plan"))) return false;
	const FString Equip=Json(*Obj(*Out,TEXT("plan")));
	TestTrue(TEXT("Secondary occupied"),Arr(*Out,TEXT("transfers")).Num()==1 && Arr(*Arr(*Out,TEXT("transfers"))[0]->AsObject(),TEXT("cells")).Num()==2);
	Step(TEXT("equip"),*Equip);
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"drop\",\"from\":\"bag\",\"stack\":\"block\",\"revision\":1,\"to\":\"ground\",\"verified\":true}"));
	if (!Obj(*Out,TEXT("plan"))) return false;
	const FString Drop=Json(*Obj(*Out,TEXT("plan")));
	TestFalse(TEXT("No reusable reach assertion"),Ensure(*Out,TEXT("plan")).HasField(TEXT("verified")));
	Step(TEXT("unverified"),*Drop,0,TEXT("access_denied"));
	auto Trusted=Parse(Drop);
	Trusted->SetBoolField(TEXT("verified"),true);
	Step(TEXT("placed"),*Json(*Trusted));
	Step(TEXT("step_8"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"pickup\",\"from\":\"ground\",\"stack\":\"block\",\"revision\":2,\"to\":\"bag\",\"verified\":true,\"spawn\":1}"));
	if (!Obj(*Out,TEXT("plan"))) return false;
	const FString Lift=Json(*Obj(*Out,TEXT("plan")));
	Trusted=Parse(Lift);
	Trusted->SetBoolField(TEXT("verified"),true);
	Step(TEXT("collected"),*Json(*Trusted));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_inspect\",\"stack\":\"block\"}"));
	TestTrue(TEXT("Pickup and drop preserve the stack"),Str(*Out,TEXT("container"))==TEXT("bag") && Int(*Out,TEXT("revision"))==3 && !Out->HasField(TEXT("spawn")));
	return true;
}
#endif
