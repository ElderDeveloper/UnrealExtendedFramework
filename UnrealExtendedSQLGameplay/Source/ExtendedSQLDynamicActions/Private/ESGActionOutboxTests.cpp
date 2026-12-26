// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionOutbox.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGActionHeadSQL,"UnrealExtendedSQLGameplay.DynamicActions.OutboxRecoverySQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGActionHeadSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("equip"),TEXT(R"({"do":"dynamic_set_source","source":"tool","revision":0,"grants":{"proc":1}})"));
	auto Start=Parse(TEXT(R"({"do":"dynamic_start","activation":"wolf","action":"craft","immediate":true,
		"ordinal":1,"candidates":{"rock":7},"definition":{"targets":true,"lock_ms":0,"generation_limit":2,
		"root":{"type":"action","id":"core","params":{"do":"rule_change","key":"ore","amount":1},"event":"swing"},
		"modifiers":{"proc":{"ops":[{"op":"rule","key":"spark","event":"swing","generation":1,"defer":true,
			"node":{"type":"action","id":"core","params":{"do":"rule_change","key":"gems","amount":1},"event":"swing"}}]}}}})"));
	if (!T.Send(TEXT("one"),*Json(*Start)).bAccepted) return false;
	Start->SetStringField(TEXT("activation"),TEXT("fox"));
	if (!T.Send(TEXT("two"),*Json(*Start)).bAccepted) return false;
	// Drop both event notifications and force their entire history range out.
	FString Trim=TEXT("{\"do\":[");
	for (int32 I=0; I<180; ++I)
	{
		if (I) Trim+=TEXT(",");
		Trim+=TEXT(R"({"do":"rule_change","key":"noise","amount":1})");
	}
	Trim+=TEXT("]}");
	for (const TCHAR* Key : {TEXT("trim_a"),TEXT("trim_b"),TEXT("trim_c")})
		if (!T.Send(Key,*Trim).bAccepted) return false;
	if (!T.Reopen()) return false;
	auto Scan=[&](const TCHAR* Issuer, int64 After, int32 Limit)
	{
		TArray<FESGActionHead> Rows;
		int32 Replies=0;
		FESGActionHead::Read(T.Db.ToSharedRef(),TEXT("test_world"),Issuer,After,Limit,
			[&](bool Ok,TArray<FESGActionHead> Data)
			{
				++Replies;
				TestTrue(TEXT("read bounded heads"),Ok);
				Rows=MoveTemp(Data);
			});
		T.Drain();
		TestEqual(TEXT("one callback"),Replies,1);
		return Rows;
	};
	TestTrue(TEXT("issuer isolation"),Scan(TEXT("bob"),0,64).IsEmpty());
	const auto First=Scan(TEXT("alice"),0,1);
	if (!TestTrue(TEXT("oldest activation first"),First.Num()==1 && First[0].Activation==TEXT("wolf") &&
		First[0].Event==1 && First[0].Remaining==190 && First[0].Target==TEXT("rock") &&
		First[0].Plan().IsEmpty() && First[0].Plan(8).IsEmpty())) return false;
	const auto Others=Scan(TEXT("alice"),First[0].Sequence,64);
	if (!TestTrue(TEXT("cursor can skip a temporarily blocked head"),Others.Num()==1 && Others[0].Activation==TEXT("fox"))) return false;
	const auto Work=First[0].Plan(7);
	if (!T.Send(TEXT("first_child"),*Work).bAccepted || !T.Reopen()) return false;
	TestTrue(TEXT("resume after commit"),T.Send(TEXT("first_child"),*Work).bReplay);
	T.Send(TEXT("already_used"),*Work,0,TEXT("stale_reaction"));
	const auto Next=Scan(TEXT("alice"),0,64);
	if (!TestTrue(TEXT("the next generation keeps its original pulse budget"),Next.Num()==2 &&
		Next[0].Activation==TEXT("fox") && Next[1].Activation==TEXT("wolf") && Next[1].Event==2 &&
		Next[1].Remaining==188 && Next[1].Sequence>Next[0].Sequence)) return false;
	for (int32 I=0; I<3; ++I)
	{
		const auto Heads=Scan(TEXT("alice"),0,1);
		if (Heads.Num()!=1 || !T.Send(*FString::Printf(TEXT("job_%d"),I),*Heads[0].Plan(7)).bAccepted || !T.Reopen()) return false;
	}
	TestTrue(TEXT("finite feedback"),Scan(TEXT("alice"),0,64).IsEmpty());
	auto Gems=T.Send(TEXT("total"),TEXT(R"({"do":"rule_read","key":"gems"})"));
	return TestEqual(TEXT("two generations per activation"),Int(*Parse(Gems.Output),TEXT("value")),int64(4));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGActionProviderCycle,"UnrealExtendedSQLGameplay.DynamicActions.ProviderCycleSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGActionProviderCycle::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	auto Bounce=[](FESGContext& C,const FJsonObject&)
	{
		return C.Run(TEXT("dynamic_start"),*Parse(TEXT(R"({"action":"side","activation":"child","definition":{
			"root":{"id":"side","type":"action","params":{"do":"rule_change","key":"bonus","amount":1}}}})")));
	};
	if (!FESGContext::Register(TEXT("fixture_cycle"),TEXT("test_bounce"),Bounce)) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_cycle")); };
	T.Send(TEXT("fund"),TEXT(R"({"do":"rule_fact","key":"fuel","value":1})"));
	auto Rejected=T.Send(TEXT("feedback"),TEXT(R"({"do":"dynamic_start","action":"ship","activation":"send","immediate":true,
		"ordinal":1,"definition":{"costs":[{"do":"rule_change","key":"fuel","amount":-1}],
		"root":{"id":"send","type":"action","provider":"fixture_cycle","params":{"do":"test_bounce"}}}})"),
		0,TEXT("recursive_action"));
	if (!T.Reopen()) return false;
	const auto Fuel=T.Send(TEXT("fuel"),TEXT(R"({"do":"rule_read","key":"fuel"})"));
	return TestTrue(TEXT("reentry through a different native provider rolled back the debit"),
		Rejected.bTerminal && !Rejected.bAccepted && Rejected.Events.IsEmpty() && Int(*Parse(Fuel.Output),TEXT("value"))==1);
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGActionReactionBudget,"UnrealExtendedSQLGameplay.DynamicActions.ReactionBudgetSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGActionReactionBudget::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("fuel"),TEXT(R"({"do":"rule_fact","key":"fuel","value":2})"));
	DB.Send(TEXT("equip"),TEXT(R"({"do":"dynamic_set_source","source":"rig","revision":0,"grants":{"bonus":1}})"));
	auto Plan=[](int32 Times, int32 Width, bool bSibling, bool bChain)
	{
		auto Action=Parse(TEXT(R"({"do":"dynamic_start","activation":"delivery","action":"work","immediate":true,"ordinal":1,
			"definition":{"costs":[{"do":"rule_change","key":"fuel","amount":-1}],
			"root":{"type":"repeat","id":"batch","event":"finished"},
			"modifiers":{"bonus":{"ops":[
				{"op":"rule","key":"first","event":"finished","generation":1,"defer":true,
					"node":{"type":"action","id":"grant","params":{"do":"rule_change","key":"output","amount":1}}},
				{"op":"rule","key":"filtered","event":"finished","source":"other","defer":true,
					"node":{"type":"action","id":"extra","params":{"do":"rule_change","key":"output","amount":5}}}
			]}}}})"));
		auto& Def=Ensure(*Action,TEXT("definition"));
		auto& Root=Ensure(Def,TEXT("root"));
		Ensure(Root,TEXT("params")).SetNumberField(TEXT("times"),Times);
		TArray<TSharedPtr<FJsonValue>> Children;
		for (int32 I=0; I<Width; ++I)
		{
			auto Child=Parse(TEXT(R"({"type":"action","params":{"do":"rule_read","key":"fuel"}})"));
			Child->SetStringField(TEXT("id"),TEXT("read_")+LexToString(I));
			Children.Add(MakeShared<FJsonValueObject>(Child));
		}
		Root.SetArrayField(TEXT("children"),Children);
		auto& Bonus=Ensure(Ensure(Def,TEXT("modifiers")),TEXT("bonus"));
		auto Ops=Arr(Bonus,TEXT("ops"));
		if (bChain) Ensure(*Ops[0]->AsObject(),TEXT("node")).SetStringField(TEXT("event"),TEXT("finished"));
		if (bSibling)
		{
			auto Sibling=Clone(*Ops[0]->AsObject());
			Sibling->SetStringField(TEXT("key"),TEXT("second"));
			Ops.Add(MakeShared<FJsonValueObject>(Sibling));
			Bonus.SetArrayField(TEXT("ops"),Ops);
		}
		return Json(*Action);
	};
	// 191 visits for the root plus a queue entry leaves no visit for the job.
	DB.Send(TEXT("empty"),*Plan(38,5,false,false),0,TEXT("action_budget"));
	// 189 visits plus two enqueues and two callbacks (siblings or two generations).
	DB.Send(TEXT("siblings"),*Plan(47,4,true,false),0,TEXT("action_budget"));
	DB.Send(TEXT("descendant"),*Plan(47,4,false,true),0,TEXT("action_budget"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("absent"),TEXT(R"({"do":"dynamic_status","activation":"delivery"})"),0,TEXT("activation_unavailable"));
	const TCHAR* Balance=TEXT(R"({"do":"rule_read","key":"fuel"})");
	TestEqual(TEXT("No rejected pulse debited"),Int(*Parse(DB.Send(TEXT("before"),Balance).Output),TEXT("value")),int64(2));
	TestEqual(TEXT("No rejected job published"),Int(*Parse(DB.Send(TEXT("queued"),
		TEXT(R"({"do":"rule_count","event":"dynamic_trigger_queued"})")).Output),TEXT("count")),int64(0));
	// Exactly 188 + 2 + 2. A rule whose source does not match consumes no visits.
	const auto Exact=DB.Send(TEXT("fit"),*Plan(17,11,true,false));
	if (!TestEqual(TEXT("Both jobs accepted"),Int(*Parse(Exact.Output),TEXT("queued")),int64(2))) return false;
	for (int32 I=1; I<=2; ++I)
	{
		if (!DB.Reopen()) return false;
		auto Heads=MakeShared<TArray<FESGActionHead>>();
		FESGActionHead::Read(DB.Db.ToSharedRef(),TEXT("test_world"),TEXT("alice"),0,1,
			[Heads](bool Ok,TArray<FESGActionHead> Data){ if (Ok) *Heads=MoveTemp(Data); });
		DB.Drain();
		if (!TestTrue(TEXT("Sibling has budget after reopen"),Heads->Num()==1 && (*Heads)[0].Event==I &&
			(*Heads)[0].Remaining==3-I && !(*Heads)[0].Plan().IsEmpty())) return false;
		const auto Key=TEXT("deliver_")+LexToString(I);
		const FString Body=(*Heads)[0].Plan();
		if (!DB.Send(*Key,*Body).bAccepted || !DB.Send(*Key,*Body).bReplay) return false;
	}
	TestEqual(TEXT("Two jobs only"),Int(*Parse(DB.Send(TEXT("grants"),
		TEXT(R"({"do":"rule_read","key":"output"})")).Output),TEXT("value")),int64(2));
	TestEqual(TEXT("One admitted debit"),Int(*Parse(DB.Send(TEXT("after"),Balance).Output),TEXT("value")),int64(1));
	// Seventeen heads have seventeen child jobs of their own. A second pulse
	// would need another 34 slots in the same 64-slot queue.
	const auto Forest=DB.Send(TEXT("wave"),TEXT(R"({"do":"dynamic_start","activation":"forest","action":"wave",
		"immediate":true,"ordinal":1,"definition":{"pulses":2,"interval":1,"generation_limit":2,
		"costs":[{"do":"rule_change","key":"waves","amount":1}],
		"root":{"type":"repeat","id":"roots","params":{"times":17},"children":[
			{"type":"action","id":"signal","event":"grow","params":{"do":"rule_read","key":"waves"}}]},
		"modifiers":{"bonus":{"ops":[{"op":"rule","key":"fork","event":"grow","generation":1,"defer":true,
			"node":{"type":"action","id":"sprout","event":"grow","params":{"do":"rule_change","key":"leaves","amount":1}}}]}}}})"));
	if (!TestEqual(TEXT("First pulse admits 17 roots"),Int(*Parse(Forest.Output),TEXT("queued")),int64(17)) || !DB.Reopen()) return false;
	DB.Send(TEXT("overlap"),TEXT(R"({"do":"dynamic_settle_pulse","activation":"forest","revision":1,"ordinal":2})"),
		1,TEXT("reaction_limit"));
	TestEqual(TEXT("Earlier descendants retain their queue space"),Int(*Parse(DB.Send(TEXT("waves"),
		TEXT(R"({"do":"rule_read","key":"waves"})"),1).Output),TEXT("value")),int64(1));
	return true;
}
#endif
