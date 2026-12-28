// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsPrunedAttemptSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.PrunedAttemptSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsPrunedAttemptSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	FESQLWorldPlan Plan;
	Plan.ProfileId = T.Profile.Id;
	Plan.Releases = Releases();
	FESQLUpgradeReport Report;
	const auto Prepared = FESQLWorld::Prepare(Plan,{},T.Profile.Path,Report);
	if (!TestTrue(TEXT("Create managed world ") + Prepared.Message, Prepared.IsSuccess())) return false;
	T.Profile.InitialSchema.Reset();
	T.Profile.bManagedWorld = true;
	T.Profile.OpenMode = EESQLOpenMode::OpenExisting;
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"rule_fact\",\"key\":\"keys\",\"value\":2},{\"do\":\"interaction_register\",\"object\":\"door\",\"state\":\"locked\",\"verbs\":{\"pick\":{\"state\":\"locked\",\"chance\":0,\"seed\":47,\"hold\":4,\"ttl\":100,\"grace\":40,\"reserve\":[{\"do\":\"rule_change\",\"key\":\"keys\",\"amount\":-1}],\"failure\":[{\"do\":\"rule_change\",\"key\":\"wear\",\"amount\":1}],\"refund\":[{\"do\":\"rule_change\",\"key\":\"keys\",\"amount\":1}]}}}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"interaction_input\",\"object\":\"door\",\"activation\":\"first\",\"edge\":\"press\",\"hold\":\"pick\",\"verified\":true,\"generation\":1,\"binding\":1,\"revision\":1}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"interaction_disconnect\",\"attempt\":\"first\",\"fence\":1}"), 1);
	TestTrue(TEXT("Input cannot resume after disconnect"),Str(*Out,TEXT("status"))==TEXT("cancelled"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"interaction_input\",\"activation\":\"first\",\"edge\":\"release\",\"verified\":true}"), 5, TEXT("closed_input"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"rule_read\",\"key\":\"keys\"}"), 5);
	TestEqual(TEXT("Interrupted hold refunded"),Int(*Out,TEXT("value")),int64(2));
	Step(TEXT("step_6"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"try_again\",\"object\":\"door\",\"verb\":\"pick\",\"verified\":true,\"generation\":1,\"binding\":1,\"revision\":1}"), 6);
	const auto Guid = FGuid::NewGuid();
	R.Request = TEXT("guest_") + LexToString(T.Db->GetWorldEpoch()) + TEXT("_") + Guid.ToString(EGuidFormats::Digits);
	R.Now = 10;
	auto Finish = MakeShared<FJsonObject>();
	Finish->SetStringField(TEXT("do"),TEXT("interaction_commit"));
	Finish->SetStringField(TEXT("attempt"),TEXT("try_again"));
	Finish->SetNumberField(TEXT("fence"),2);
	Finish->SetBoolField(TEXT("verified"),true);
	R.Input = Json(*Finish);
	Result = T.Run(R);
	TestTrue(TEXT("Failed skill is settled"),Result.bAccepted && Str(*Parse(Result.Output),TEXT("status"))==TEXT("failed"));
	auto Pruned = MakeShared<FESQLResult>();
	PruneGuestReceipt(T.Db.ToSharedRef(),R.Scope,R.Issuer,Guid,[Pruned](FESQLResult Response){ *Pruned = MoveTemp(Response); });
	T.Drain();
	if (!TestTrue(TEXT("Pruned receipt ") + Pruned->Message,Pruned->IsSuccess()) || !T.Reopen()) return false;
	Result = T.Run(R);
	TestTrue(TEXT("Private replay held no data"),Result.bReplay && Result.bAccepted && Result.Output.IsEmpty() && Result.Events.IsEmpty());
	Finish->SetNumberField(TEXT("fence"),1);
	R.Input = Json(*Finish);
	TestEqual(TEXT("Original input still fenced"),T.Run(R).Reason,FString(TEXT("request_conflict")));
	Step(TEXT("step_7"), TEXT("{\"do\":\"interaction_outcome\",\"attempt\":\"try_again\"}"), 11);
	TestTrue(TEXT("Retained settlement hides the roll"),Str(*Out,TEXT("status"))==TEXT("failed") && !Bool(*Out,TEXT("won")) && !Out->HasField(TEXT("draw")));
	Step(TEXT("step_8"), TEXT("{\"do\":\"rule_read\",\"key\":\"keys\"}"), 11);
	TestEqual(TEXT("One fee"),Int(*Out,TEXT("value")),int64(1));
	Step(TEXT("step_9"), TEXT("{\"do\":\"rule_read\",\"key\":\"wear\"}"), 11);
	TestEqual(TEXT("One penalty"),Int(*Out,TEXT("value")),int64(1));
	Step(TEXT("step_10"), TEXT("{\"do\":\"rule_count\",\"event\":\"object_used\"}"), 11);
	TestEqual(TEXT("One use"),Int(*Out,TEXT("count")),int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsEffectsFirst, TEXT("UnrealExtendedSQLGameplay.Interactions.EffectsFirst"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
/** A key goes down or up while effects of an earlier moment are due, and its steps apply an effect themselves. Nothing has
 * happened then, and the same request works as soon as the alarm has caught up. */
bool FESGInteractionsEffectsFirst::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("world"), TEXT(R"({"do":[
		{"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":100000}}},
		{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"effect_define","effect":"calm","seconds":60},
		{"do":"effect_apply","effect":"burn","owner":"wolf","origin":"wolf","duration_ms":1000000,"period_ms":1,"on_tick":[{"attribute":"health","amount":-1}]},
		{"do":"rule_fact","owner":"alice","key":"coin","value":9},
		{"do":"interaction_register","object":"shrine","state":"open","verbs":{
			"pray":{"state":"open","parallel":true,"hold":500,"ttl":5000,"reserve":[{"do":"rule_change","key":"coin","amount":-1}],"refund":[{"do":"rule_change","key":"coin","amount":1}],
				"actions":[{"do":"effect_apply","effect":"calm","owner":"@use.holder","origin":"@use.holder"}]},
			"touch":{"state":"open","parallel":true,"actions":[{"do":"rule_change","key":"touched","amount":1},{"do":"effect_apply","effect":"calm","owner":"@use.holder","origin":"@use.holder"}]}}},
		{"do":"interaction_register","object":"altar","state":"open","verbs":{
			"kneel":{"state":"open","parallel":true,"hold":500,"reserve":[{"do":"effect_apply","effect":"calm","owner":"@use.holder","origin":"@use.holder"}]},
			"look":{"state":"open","parallel":true}}}]})"), 0, TEXT(""), TEXT("host"));
	const auto Input = [](const TCHAR* Key, const TCHAR* Edge, const TCHAR* Rest = TEXT(""))
	{
		return FString::Printf(TEXT(R"({"do":"interaction_input","activation":"%s","edge":"%s","verified":true%s})"), Key, Edge, Rest);
	};
	const FString Shrine = TEXT(R"(,"object":"shrine","generation":1,"revision":1,"binding":1,"tap":"touch","hold":"pray")"), Altar = TEXT(R"(,"object":"altar","generation":1,"revision":1,"binding":1,"tap":"look","hold":"kneel")");
	int32 Serial = 0;
	const auto Fact = [&](const TCHAR* Key, int64 Now)
	{
		return Int(*Parse(T.Send(*FString::Printf(TEXT("read_%d"), ++Serial), *FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"), Key), Now).Output), TEXT("value"), -1);
	};
	// The first answer decides nothing, the alarm catches up, and then the very same request is accepted.
	const auto Later = [&](const TCHAR* Key, const FString& Body, int64 Now)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = Key;
		R.Input = Body;
		R.Now = Now;
		const auto Wait = T.Run(R);
		TestTrue(FString(Key) + TEXT(" decides nothing yet: ") + Wait.Reason, !Wait.bTerminal && !Wait.bAccepted && Wait.Reason == TEXT("alarm_first") && Wait.Events.IsEmpty());
		const int64 Coins = Fact(TEXT("coin"), Now);
		for (int32 Page = 0; Page < 64; ++Page)
			if (!Bool(*Parse(T.Send(*FString::Printf(TEXT("beat_%d"), ++Serial), TEXT(R"({"do":"effect_advance","limit":32})"), Now, TEXT(""), TEXT("alarm")).Output), TEXT("more"))) break;
		TestEqual(FString(Key) + TEXT(" has moved no coin"), Fact(TEXT("coin"), Now), Coins);
		return Parse(T.Send(Key, *Body, Now).Output);
	};
	T.Send(TEXT("down"), *Input(TEXT("a"), TEXT("press"), *Shrine));
	TestEqual(TEXT("A finished hold is not thrown away"), Str(*Later(TEXT("up"), Input(TEXT("a"), TEXT("release")), 600), TEXT("status")), FString(TEXT("committed")));
	TestEqual(TEXT("The hold was paid once"), Fact(TEXT("coin"), 600), int64(8));
	T.Send(TEXT("down_again"), *Input(TEXT("b"), TEXT("press"), *Shrine), 600);
	const auto Tap = Later(TEXT("up_early"), Input(TEXT("b"), TEXT("release")), 800);
	TestTrue(TEXT("The early release is the tap"), Str(*Tap, TEXT("verb")) == TEXT("touch") && Str(*Tap, TEXT("status")) == TEXT("committed"));
	TestTrue(TEXT("The stake of the hold is back"), Fact(TEXT("coin"), 800) == 8 && Fact(TEXT("touched"), 800) == 1);
	TestEqual(TEXT("A press that has to wait is not counted as refused"), Str(*Later(TEXT("kneel"), Input(TEXT("c"), TEXT("press"), *Altar), 1000), TEXT("status")), FString(TEXT("open")));
	return true;
}
#endif
