// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsChildrenSQL, TEXT("UnrealExtendedSQLGameplay.Effects.ChildrenSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsChildrenSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"wolf\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"ammo\":{\"kind\":\"pool\",\"amount\":6,\"whole\":true}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_define\",\"effect\":\"prick\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"given\":\"damage\",\"times\":-1}}]}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_use\",\"owner\":\"wolf\",\"use\":\"curse\",\"costs\":[{\"attribute\":\"ammo\",\"amount\":2}],\"effects\":[{\"do\":\"effect_apply\",\"effect\":\"started\",\"owner\":\"wolf\",\"duration_ms\":10,\"starts\":[{\"on\":\"applied\",\"required\":true,\"effect\":\"prick\"}]}]}"), 0, TEXT("missing_number"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"ammo\"}"));
	TestTrue(TEXT("Required child failure rolled back payment"),Int(*Out,TEXT("amount"),-999)==6);
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"started\",\"owner\":\"wolf\",\"duration_ms\":10,\"starts\":[{\"on\":\"applied\",\"effect\":\"prick\",\"required\":true,\"inputs\":{\"damage\":2}},{\"on\":\"over\",\"effect\":\"prick\",\"inputs\":{\"damage\":5}}]}"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"));
	TestTrue(TEXT("Admission child joined parent"),Int(*Out,TEXT("amount"),-999)==98);
	// A command leaves its reactions to the alarm. The queue keeps the definition that they were made with.
	Step(TEXT("find"), TEXT("{\"do\":\"effect_find\",\"owner\":\"wolf\"}"), 9);
	Step(TEXT("step_7"), *FString::Printf(TEXT(R"({"do":"effect_remove","owner":"wolf","handle":"%s","revision":%lld})"),*Str(*Out,TEXT("handle")),Int(*Out,TEXT("revision"))), 9);
	TestFalse(TEXT("Only the end of the time starts this child"),Result.Events.ContainsByPredicate([](const auto& V){return Str(*V->AsObject(),TEXT("event"))==TEXT("effect_child_queued");}));
	Step(TEXT("again"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"started\",\"owner\":\"wolf\",\"duration_ms\":10,\"starts\":[{\"on\":\"removed\",\"effect\":\"prick\",\"inputs\":{\"damage\":5}}]}"), 9);
	Step(TEXT("cut"), *FString::Printf(TEXT(R"({"do":"effect_remove","owner":"wolf","handle":"%s","revision":%lld})"),*Str(*Out,TEXT("handle")),Int(*Out,TEXT("revision"))), 10);
	TestTrue(TEXT("Removal child queued"),Result.Events.ContainsByPredicate([](const auto& V){return Str(*V->AsObject(),TEXT("event"))==TEXT("effect_child_queued");}));
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_define\",\"effect\":\"prick\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":-90}]}"), 11);
	if (!T.Reopen()) return false;
	Step(TEXT("child_delivery"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_1\"}"), 12);
	if (!T.Reopen()) return false;
	Step(TEXT("child_delivery"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_1\"}"), 13);
	TestTrue(TEXT("Child replay has no events"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_9"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_1\"}"), 14, TEXT("settled"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 14);
	TestTrue(TEXT("Pinned definition and input executed once"),Int(*Out,TEXT("amount"),-999)==93);
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":100,\"maximum\":100},\"ammo\":{\"kind\":\"pool\",\"amount\":6,\"whole\":true}}}"), 15);
	Step(TEXT("step_12"), TEXT("{\"do\":\"effect_define\",\"effect\":\"prick\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"given\":\"damage\",\"times\":-1}}]}"), 15);
	Step(TEXT("step_13"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"wolf\",\"effect\":\"thorns\",\"lifetime\":\"endless\",\"alters\":[{\"attribute\":\"health\",\"times\":0.5},{\"attribute\":\"health\",\"from\":{\"not\":{\"effects\":[\"prick\"]}}}],\"starts\":[{\"on\":\"altered\",\"effect\":\"prick\",\"whom\":\"striker\",\"inputs\":{\"damage\":{\"hit\":1,\"times\":0.2}}}]}"), 15);
	Step(TEXT("step_14"), TEXT("{\"do\":\"effect_hit\",\"owner\":\"wolf\",\"striker\":\"hero\",\"attribute\":\"health\",\"amount\":-20}"), 16);
	Step(TEXT("step_15"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"wolf\",\"attribute\":\"health\"}"), 16);
	TestTrue(TEXT("Armor ran first"),Int(*Out,TEXT("amount"),-999)==83);
	Step(TEXT("step_16"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_3\"}"), 17);
	Step(TEXT("step_17"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"health\"}"), 17);
	TestTrue(TEXT("Second guard saw ten remaining damage"),Int(*Out,TEXT("amount"),-999)==98);
	// The queued reaction of a blow is bound to the life that struck, not to a name.
	Step(TEXT("step_18"), TEXT(R"({"do":[{"do":"effect_hit","owner":"wolf","striker":"hero","attribute":"health","amount":-20},
		{"do":"attribute_remove","owner":"hero","generation":2},
		{"do":"attribute_add","owner":"hero","attributes":{"health":{"kind":"pool","amount":100,"maximum":100}}}]})"), 18);
	Step(TEXT("step_20"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_4\"}"), 20, TEXT("stale_owner"));
	Step(TEXT("step_21"), TEXT("{\"do\":\"effect_dispatch\",\"child\":\"child_4\",\"discard\":true,\"reason\":\"target_retired\"}"), 21);
	Step(TEXT("step_22"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"hero\",\"attribute\":\"health\"}"), 21);
	TestTrue(TEXT("Stale target generation never receives the queued hit"),Int(*Out,TEXT("amount"),-999)==100);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectDirectHitRoots, TEXT("UnrealExtendedSQLGameplay.Effects.DirectHitRoots"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectDirectHitRoots::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	if (!DB.Send(TEXT("ward"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":500}}},
		{"do":"attribute_add","owner":"hero","attributes":{"health":{"kind":"pool","amount":500}}},
		{"do":"effect_limits","depth":8},
		{"do":"effect_define","effect":"prick","on_tick":[{"attribute":"health","amount":-1}]},
		{"do":"effect_define","effect":"thorns","lifetime":"endless","alters":[{"attribute":"health","times":1}],
		 "starts":[{"on":"altered","whom":"striker","effect":"prick"}]},
		{"do":"effect_apply","owner":"wolf","origin":"wolf","effect":"thorns"}
	]})")).bAccepted) return false;
	const TCHAR* Attack=TEXT(R"({"do":"effect_hit","owner":"wolf","striker":"hero","attribute":"health","amount":-1})");
	auto Count=[](const FESGResult& Reply, const TCHAR* Type)
	{
		int32 Found=0;
		for (const auto& V : Reply.Events) Found+=Str(*V->AsObject(),TEXT("event"))==Type;
		return Found;
	};
	// Several blows in one plan each have an allowance of their own. The next command settles what they started.
	for (int32 Batch=0; Batch<9; ++Batch)
	{
		TArray<FString> Blows;
		Blows.Init(Attack,8);
		const auto Reply=DB.Send(*FString::Printf(TEXT("blows_%d"),Batch),*FString::Printf(TEXT(R"({"do":[%s]})"),*FString::Join(Blows,TEXT(","))));
		if (!TestTrue(TEXT("No lifetime cap on unrelated hits"),Reply.bAccepted && !Count(Reply,TEXT("effect_child_limit")) && Count(Reply,TEXT("effect_child_queued"))==8)) return false;
		if (Batch==8 && !DB.Reopen()) return false;
	}
	if (!DB.Send(TEXT("reflections"),TEXT(R"({"do":"effect_advance"})")).bAccepted) return false;
	const TCHAR* Read=TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"health"})");
	TestEqual(TEXT("All 72 independent hits reflected"),Int(*Parse(DB.Send(TEXT("before"),Read).Output),TEXT("amount")),int64(428));

	DB.Send(TEXT("mirror"),TEXT(R"({"do":"effect_apply","owner":"hero","origin":"hero","effect":"thorns"})"));
	DB.Send(TEXT("start_chain"),Attack);
	if (!DB.Reopen()) return false;
	const auto Chain=DB.Send(TEXT("chain"),TEXT(R"({"do":"effect_advance"})"));
	TestTrue(TEXT("Bound follows the original blow"),Chain.bAccepted && Count(Chain,TEXT("effect_child_delivered"))==8 && Count(Chain,TEXT("effect_child_limit"))==1);
	const auto Replay=DB.Send(TEXT("chain"),TEXT(R"({"do":"effect_advance"})"));
	TestTrue(TEXT("No second reflection on replay"),Replay.bReplay && Replay.Events.IsEmpty());
	DB.Send(TEXT("no_ninth"),TEXT(R"({"do":"effect_dispatch","child":"child_81"})"),0,TEXT("unknown_child"));
	TestEqual(TEXT("Four reflected hits on each side"),Int(*Parse(DB.Send(TEXT("after"),Read).Output),TEXT("amount")),int64(424));
	return true;
}
#endif
