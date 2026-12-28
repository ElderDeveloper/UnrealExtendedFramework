// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectMomentsSQL,TEXT("UnrealExtendedSQLGameplay.Effects.MomentsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectMomentsSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("setup"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100},"score":{"amount":0}}},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":3}}},
		{"do":"effect_define","effect":"point","on_tick":[{"attribute":"score","amount":1}]},
		{"do":"effect_define","effect":"ward","duration_ms":10,"period_ms":5,
		 "stacking":{"max":2,"full":"refresh"},"alters":[{"attribute":"health","times":1}],
		 "starts":[
			{"on":"applied","effect":"point"},{"on":"first","effect":"point"},
			{"on":"stacked","effect":"point"},{"on":"full","effect":"point"},
			{"on":"altered","effect":"point"},{"on":"ticked","effect":"point"},
			{"on":"held","effect":"point"},{"on":"resumed","effect":"point"},
			{"on":"lost","effect":"point"},{"on":"removed","effect":"point"},
			{"on":"over","effect":"point"},{"on":"ended","effect":"point"},
			{"on":"applied","effect":"point","first":true,"about":"enter"},
			{"on":"ended","effect":"point","first":true,"about":"leave"}
		]}
	]})")).bAccepted) return false;
	TArray<FString> Observed;
	auto Collect = [&](const FESGResult& Result)
	{
		for (const auto& Entry : Result.Events)
		{
			const auto& Event = *Entry->AsObject();
			if (Str(Event,TEXT("event")) != TEXT("effect_child_queued")) continue;
			Observed.Add(Str(Event,TEXT("about"),Str(Event,TEXT("moment"))));
		}
	};
	const auto Apply=TEXT(R"({"do":"effect_apply","owner":"alice","effect":"ward"})");
	Collect(T.Send(TEXT("first"),Apply));
	const auto Second=T.Send(TEXT("stacked"),Apply);
	Collect(Second);
	const FString Ward=Str(*Parse(Second.Output),TEXT("handle"));
	Collect(T.Send(TEXT("overflow"),Apply));
	Collect(T.Send(TEXT("loss"),TEXT(R"({"do":"effect_hit","owner":"alice","attribute":"health","amount":-1})")));
	Collect(T.Send(TEXT("hold"),*FString::Printf(TEXT(R"({"do":"effect_stop","owner":"alice","handle":"%s","revision":2})"),*Ward)));
	Collect(T.Send(TEXT("back"),*FString::Printf(TEXT(R"({"do":"effect_keep","owner":"alice","handle":"%s","revision":3})"),*Ward)));
	Collect(T.Send(TEXT("remove"),TEXT(R"({"do":"effect_remove","owner":"alice","handle":"effect_1","revision":3})")));
	if (!T.Reopen()) return false;
	Collect(T.Send(TEXT("over"),TEXT(R"({"do":"effect_advance"})"),10));
	// All slots of the applied occurrence run before the distinct first occurrence.
	const FString Expected = TEXT("applied enter first applied stacked full altered held resumed lost removed ended ticked over ended leave");
	if (!TestEqual(TEXT("Twelve moments and group boundary filters"),FString::Join(Observed,TEXT(" ")),Expected)) return false;
	if (!T.Reopen()) return false;
	// Every command delivered what the one before it had started. The end of the time took its children along.
	TestEqual(TEXT("Nothing is left to do"),Int(*Parse(T.Send(TEXT("quiet"),TEXT(R"({"do":"effect_alarm"})"),10).Output),TEXT("next")),int64(-1));
	T.Send(TEXT("duplicate"),TEXT(R"({"do":"effect_dispatch","child":"child_1"})"),10,TEXT("settled"));
	const auto Read = TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"score"})");
	TestEqual(TEXT("All children paid once"),Int(*Parse(T.Send(TEXT("points"),Read,10).Output),TEXT("amount")),int64(16));

	T.Send(TEXT("cycle"),TEXT(R"({"do":"effect_define","effect":"recursive","starts":[{"on":"first","effect":"recursive","required":true}]})"),
		10,TEXT("child_cycle"));
	T.Send(TEXT("bad_required"),TEXT(R"({"do":"effect_define","effect":"bad","starts":[{"on":"ticked","effect":"point","required":true}]})"),
		10,TEXT("invalid_child"));
	T.Send(TEXT("unreachable"),TEXT(R"({"do":"effect_define","effect":"bad","lifetime":"endless","starts":[{"on":"over","effect":"point"}]})"),
		10,TEXT("invalid_child"));
	T.Send(TEXT("roles"),TEXT(R"({"do":[
		{"do":"effect_define","effect":"gift","on_tick":[
			{"attribute":"score","amount":{"attribute":"power","of":"mentor"}},
			{"attribute":"score","amount":{"level":1}}]},
		{"do":"effect_define","effect":"send","starts":[
			{"on":"first","effect":"gift","whom":"target","from":"target","others":{"mentor":"origin"},"level":{"level":1,"times":2}}]}
	]})"),10);
	const auto Gift=TEXT(R"({"do":"effect_apply","effect":"send","owner":"alice","origin":"bob","level":2})");
	T.Send(TEXT("gift"),Gift,10);
	if (!T.Reopen()) return false;
	T.Send(TEXT("receive"),TEXT(R"({"do":"effect_dispatch","child":"child_17"})"),10);
	TestEqual(TEXT("Bound helper and inherited level"),Int(*Parse(T.Send(TEXT("gift_points"),Read,10).Output),TEXT("amount")),int64(23));
	T.Send(TEXT("delayed"),Gift,10);
	T.Send(TEXT("replace"),TEXT(R"({"do":[
		{"do":"attribute_remove","owner":"bob","generation":2},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":50}}}
	]})"),10);
	T.Send(TEXT("old_helper"),TEXT(R"({"do":"effect_dispatch","child":"child_18"})"),10,TEXT("stale_owner"));
	T.Send(TEXT("discard"),TEXT(R"({"do":"effect_dispatch","child":"child_18","discard":true,"reason":"replaced"})"),10);
	TestEqual(TEXT("Replacement cannot redirect a grant"),Int(*Parse(T.Send(TEXT("final"),Read,10).Output),TEXT("amount")),int64(23));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectLabelCycleSQL,TEXT("UnrealExtendedSQLGameplay.Effects.LabelCycleSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectLabelCycleSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("initial"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"speed":{"amount":10}}},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":0}}},
		{"do":"effect_apply","owner":"alice","effect":"reader","origin":"bob","lifetime":"endless","labels":["awake"],
		 "needs":{"to_work":{"all":[{"origin_now":{"any":["lit"]}},{"effect":"torch","of":"origin"}]}},
		 "while_active":[{"attribute":"speed","amount":5}]},
		{"do":"effect_apply","owner":"bob","effect":"torch","lifetime":"endless"},
		{"do":"effect_apply","owner":"bob","effect":"lamp","lifetime":"endless","labels":["lit"],
		 "needs":{"to_work":{"attribute":"power","at_least":1}}}
	]})"));
	const auto Speed=TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"speed"})");
	TestEqual(TEXT("No light"),Int(*Parse(T.Send(TEXT("dark"),Speed).Output),TEXT("amount")),int64(10));
	T.Send(TEXT("cycle"),TEXT(R"({"do":"effect_apply","owner":"bob","effect":"other","origin":"alice","lifetime":"endless",
		"labels":["lit"],"needs":{"to_work":{"not":{"label":"awake","of":"origin"}}}})"),0,TEXT("effect_dependency_cycle"));
	if (!T.Reopen()) return false;
	T.Send(TEXT("light"),TEXT(R"({"do":"effect_hit","owner":"bob","attribute":"power","amount":1})"));
	TestEqual(TEXT("Live origin mask follows its producer in one pass"),
		Int(*Parse(T.Send(TEXT("bright"),Speed).Output),TEXT("amount")),int64(15));
	T.Send(TEXT("replacement"),TEXT(R"({"do":[
		{"do":"effect_retire","owner":"bob","generation":2},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":2}}},
		{"do":"effect_apply","owner":"bob","effect":"torch","lifetime":"endless","labels":["lit"]}
	]})"));
	TestEqual(TEXT("Reusing the name cannot restore an old binding"),
		Int(*Parse(T.Send(TEXT("dark_again"),Speed).Output),TEXT("amount")),int64(10));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectNumbersSQL,TEXT("UnrealExtendedSQLGameplay.Effects.CueNumbersSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectNumbersSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("pair"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100,"tells":true}}},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":4}}},
		{"do":"effect_define","effect":"burn","duration_ms":10,"period_ms":5,"stacking":{"max":2},
		 "on_tick":[{"attribute":"health","amount":-3}],
		 "shows":[
			{"cue":"fire","lasts":true,"first":true,"amount":{"group":1},
			 "with":{"double":{"attribute":"power","of":"origin","times":2},"start":{"given":"private_bid","when":"start"}}},
			{"cue":"loss","on":"ticked","only":"changed","amount":{"change":"health"},
			 "with":{"count":{"group":1},"bonus":{"attribute":"power","of":"origin"}}}
		 ]},
		{"do":"effect_apply","effect":"burn","owner":"alice","origin":"bob","inputs":{"private_bid":6}},
		{"do":"effect_apply","effect":"burn","owner":"alice","origin":"bob","inputs":{"private_bid":7}}
	]})")).bAccepted) return false;
	T.Send(TEXT("tick"),TEXT(R"({"do":"effect_advance"})"),5);
	T.Send(TEXT("after"),TEXT(R"({"do":"attribute_change","owner":"bob","attribute":"power","amount":5})"),5);
	if (!T.Reopen()) return false;
	const auto Policy=Parse(TEXT(R"({"do":"effect_cues","owner":"alice","generation":1,"fields":["health"],"after":0})"));
	auto Poll=[&](const TCHAR* Key){ return Parse(T.Send(Key,*Json(*Policy),5).Output); };
	auto View=Poll(TEXT("no_source"));
	TestTrue(TEXT("Unapproved extra hides the whole cue"),Int(*View,TEXT("count"))==0 && Arr(*View,TEXT("impacts")).IsEmpty());
	Policy->SetObjectField(TEXT("related_fields"),Parse(TEXT(R"({"bob":{"fields":["power"],"generation":2}})")));
	View=Poll(TEXT("known_source"));
	const auto& Impacts=Arr(*View,TEXT("impacts"));
	if (!TestTrue(TEXT("Unknown named input hides the loop"),Int(*View,TEXT("count"))==0 && Impacts.Num()==1)) return false;
	const auto& Loss=*Impacts[0]->AsObject();
	const auto* Extra=Obj(Loss,TEXT("with"));
	TestTrue(TEXT("Signed outcome and recorded extras survive later changes"),Int(Loss,TEXT("strength"))==-3 && Extra &&
		Int(*Extra,TEXT("count"))==2 && Int(*Extra,TEXT("bonus"))==4);
	Policy->SetNumberField(TEXT("after"),Int(*View,TEXT("watermark")));
	Policy->SetObjectField(TEXT("input_fields"),Parse(TEXT(R"({"burn":["private_bid"]})")));
	auto Check=[&](const TCHAR* Key,int64 Stacks,int64 Original)
	{
		const auto Current=Poll(Key);
		const auto* Loops=Obj(*Current,TEXT("loops"));
		const auto* Loop=Loops ? Obj(*Loops,TEXT("effect_1/fire")) : nullptr;
		const auto* Values=Loop ? Obj(*Loop,TEXT("with")) : nullptr;
		TestTrue(FString(Key)+TEXT(" live count, current extras, and original binding"),Values &&
			Int(*Loop,TEXT("strength"))==Stacks && Int(*Values,TEXT("double"))==18 &&
			Int(*Values,TEXT("start"))==Original && Arr(*Current,TEXT("impacts")).IsEmpty());
	};
	Check(TEXT("both"),2,7);
	T.Send(TEXT("leave"),TEXT(R"({"do":"effect_remove","owner":"alice","handle":"effect_2","revision":1})"),5);
	Check(TEXT("handover"),1,6);
	T.Send(TEXT("bad"),TEXT(R"({"do":"effect_define","effect":"bad","lifetime":"endless","shows":[
		{"cue":"bad","lasts":true,"with":{"invalid":{"change":"health"}}}]})"),5,TEXT("invalid_cue"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectPausesSQL,TEXT("UnrealExtendedSQLGameplay.Effects.SelectivePausesSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectPausesSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("bad_mask"),TEXT(R"({"do":"effect_define","effect":"bad","lifetime":"endless",
		"needs":{"pauses":["typo"]}})"),0,TEXT("invalid_needs"));
	if (!T.Send(TEXT("begin"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"speed":{"amount":10},"health":{"kind":"pool","amount":100},"power":{"amount":0}}},
		{"do":"effect_apply","owner":"alice","effect":"steady","lifetime":"endless","labels":["steady"]},
		{"do":"effect_apply","owner":"alice","effect":"armor","lifetime":"endless","period_ms":10,"ends_on_death":true,
		 "labels":["defended"],"alters":[{"attribute":"health","times":0.5}],
		 "needs":{"to_work":{"attribute":"power","at_least":1},"pauses":["labels","guards"]},
		 "on_tick":[{"attribute":"health","amount":-10}],"while_active":[{"attribute":"speed","amount":5}]}
	]})")).bAccepted) return false;
	const auto Life=TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"health"})");
	const auto Speed=TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"speed"})");
	const auto Label=TEXT(R"({"do":"effect_labels","owner":"alice","label":"defended"})");
	const auto Advance=TEXT(R"({"do":"effect_advance"})");
	T.Send(TEXT("weak"),Advance,10);
	TestEqual(TEXT("Tick retained but guard suspended"),Int(*Parse(T.Send(TEXT("loss"),Life,10).Output),TEXT("amount")),int64(90));
	TestEqual(TEXT("Contribution remains"),Int(*Parse(T.Send(TEXT("speed"),Speed,10).Output),TEXT("amount")),int64(15));
	TestFalse(TEXT("Label withheld"),Bool(*Parse(T.Send(TEXT("label"),Label,10).Output),TEXT("present")));
	if (!T.Reopen()) return false;
	T.Send(TEXT("power"),TEXT(R"({"do":"effect_hit","owner":"alice","attribute":"power","amount":1})"),10);
	T.Send(TEXT("restored"),Advance,20);
	TestTrue(TEXT("Label restored"),Bool(*Parse(T.Send(TEXT("visible"),Label,20).Output),TEXT("present")));
	TestEqual(TEXT("Guard restored"),Int(*Parse(T.Send(TEXT("guarded"),Life,20).Output),TEXT("amount")),int64(85));
	T.Send(TEXT("stale"),TEXT(R"({"do":"effect_death","owner":"alice","generation":2})"),20,TEXT("stale_owner"));
	const auto Death=TEXT(R"({"do":"effect_death","owner":"alice","generation":1})");
	TestEqual(TEXT("Only marked member departs"),Int(*Parse(T.Send(TEXT("death"),Death,20).Output),TEXT("count")),int64(1));
	if (!T.Reopen()) return false;
	TestTrue(TEXT("No second terminal event"),T.Send(TEXT("death"),Death,20).bReplay);
	TestEqual(TEXT("Fresh death request has no old claim"),Int(*Parse(T.Send(TEXT("another"),Death,20).Output),TEXT("count"),-1),int64(0));
	TestEqual(TEXT("Removed contribution"),Int(*Parse(T.Send(TEXT("normal"),Speed,20).Output),TEXT("amount")),int64(10));
	TestTrue(TEXT("Unmarked label survived"),Bool(*Parse(T.Send(TEXT("survivor"),
		TEXT(R"({"do":"effect_labels","owner":"alice","label":"steady"})"),20).Output),TEXT("present")));
	return true;
}
#endif
