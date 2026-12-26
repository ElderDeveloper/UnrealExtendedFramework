// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

namespace ESG::Tests
{
/** One script for the automation database and the separately packaged ESQLProbe game. */
template<class FSubmitPlan, class FReopenSlot, class FRecordCheck>
bool RunSurvey(FSubmitPlan SubmitPlan, FReopenSlot Reopen, FRecordCheck Record, bool bGuestReady=false)
{
	bool bValid = true;
	auto Verify = [&](const FString& Label, bool Passed)
	{
		Record(Label, Passed);
		bValid &= Passed;
	};
	auto Run = [&](int64 Time, const TCHAR* Key, const TCHAR* Body, const TCHAR* Expected = TEXT(""), const TCHAR* Issuer = TEXT("ada"))
	{
		FESGRequest R;
		R.Issuer = Issuer;
		R.Scope = TEXT("expedition");
		R.Request = Key;
		R.Input = Body;
		R.Now = Time;
		const FESGResult Reply = SubmitPlan(MoveTemp(R));
		const FString Label = FString(Key) + TEXT(" step ") + LexToString(Reply.Step) + TEXT(" ") + Reply.Reason;
		Verify(Label, Reply.bTerminal && (Expected[0] ? !Reply.bAccepted && Reply.Reason == Expected : Reply.bAccepted));
		return Reply;
	};

	// Packaged co-op reserves a second seat for the authenticated guest's ready RPC.
	const FString Camp=FString::Printf(TEXT(R"({"do":[
		{"do":"scenario_create","run":"survey","seats":%d},
		{"do":"scenario_join","run":"survey","participant":"scout","roster":1},
		{"do":"scenario_ready","run":"survey","participant":"scout","roster":2},
		{"do":"item_define","item":"ration","max_stack":1},
		{"do":"item_define","item":"badge","max_stack":1},
		{"do":"item_container_add","container":"pack","owner":"ada","slots":1},
		{"do":"item_give","to":"pack","item":"ration","count":1,"stack":"lunch"},
		{"do":"attribute_add","owner":"ada","attributes":{"focus":{"amount":10}}},
		{"do":"rule_fact","key":"energy","value":1},
		{"do":"progression_open","track":"journal","nodes":{}},
		{"do":"simulation_production","action":"open","resource":"tray","unit":"samples","generation":1},
		{"do":"director_set_capacity","permit":true,"bucket":"tunnel","capacity":1},
		{"do":"interaction_resource","resource":"drill","capacity":1},
		{"do":"quest_start","run":"collect","quest_id":"research","steps":[{
			"quest_step_id":"drilling","event":"dynamic_completed","subject":"mine",
			"rewards":[{"reward_id":"service","allocation":"credited","actions":[
				{"do":"loot_roll","roll":"survey_cache","seed":42,"entries":[{"id":"medal","chance":1,"actions":[
					{"do":"rule_change","key":"gold","amount":5},
					{"do":"item_give","to":"pack","item":"badge","count":1,"stack":"medal"}
				]}]}
			]}]
		}]},
		{"do":"dialogue_start","session":"briefing","membership":"pilot","nodes":{
			"start":{"type":"start","next":"guide"},
			"guide":{"type":"line","text":"ready","next":"depart"},
			"depart":{"type":"step","next":"exit","actions":[
				{"do":"scenario_start","run":"survey","roster":%d},
				{"do":"effect_apply","effect":"insight","owner":"ada","seconds":2,
					"while_active":[{"attribute":"focus","op":"multiply","amount":2}]}
			]},
			"exit":{"type":"end","complete":true}
		}}
	]})"),bGuestReady ? 2 : 1,bGuestReady ? 3 : 2);
	if (!Run(0,TEXT("camp"),*Camp).bAccepted) return false;
	if (bGuestReady)
	{
		if (!Run(1,TEXT("crew"),TEXT(R"({"do":[
			{"do":"scenario_join","run":"survey","participant":"guide","roster":2},
			{"do":"scenario_ready","run":"survey","participant":"guide","roster":3}
		]})"),TEXT(""),TEXT("bob")).bAccepted) return false;
		if (!Run(2,TEXT("confirm"),TEXT(R"({"do":"scenario_ready","run":"survey","participant":"scout","roster":3})")).bAccepted)
			return false;
	}

	if (!Run(100, TEXT("depart"), TEXT(R"({"do":[
		{"do":"dialogue_continue","session":"briefing","membership":"pilot","step":2,"offer":1},
		{"do":"interaction_register","object":"vein","state":"untouched","verbs":{
			"survey":{"state":"untouched","next":"spent","ttl":1000,"hold":100,"costs":{"drill":1},"actions":[
				{"do":"director_acquire_permit","permit":"mining","holder":"ada","costs":{"tunnel":1},"ttl":500},
				{"do":"dynamic_start","action":"mine","activation":"drilling","immediate":true,"ordinal":1,
					"definition":{"costs":[{"do":"rule_change","key":"energy","amount":-1}],
					"root":{"id":"core","type":"action","params":{"do":"simulation_production","action":"append",
						"operation":"ore","resource":"tray","generation":1,"amount":3}}}},
				{"do":"director_release_permit","permit":"mining","holder":"ada","fence":1}
			]}
		}},
		{"do":"interaction_begin","object":"vein","generation":1,"binding":1,"revision":1,
			"attempt":"dig","verb":"survey","verified":true}
	]})")).bAccepted) return false;

	const TCHAR* Drill = TEXT(R"({"when":[
		{"ask":"attribute_amount","owner":"ada","attribute":"focus","is":20},
		{"ask":"scenario_read","run":"survey","field":"state","is":"active"}
	],"do":[{"do":"interaction_commit","attempt":"dig","fence":1,"verified":true}]})");
	Run(199, TEXT("early"), Drill, TEXT("hold_incomplete"));
	if (!Run(200, TEXT("drill"), Drill).bAccepted) return false;
	const auto Earn = Run(201, TEXT("advance"), TEXT(R"({"do":"quest_advance","run":"collect"})"));
	Verify(TEXT("Committed mining event completes quest"), Str(*Parse(Earn.Output), TEXT("status")) == TEXT("done"));

	const TCHAR* Payout = TEXT(R"({"do":"quest_claim","run":"collect","reward_id":"service"})");
	auto Refused = Run(202, TEXT("full"), Payout, TEXT("no_room"));
	Verify(TEXT("No payment event escaped"), Refused.Events.IsEmpty());
	if (!Reopen()) return false;
	if (!Run(203, TEXT("eat"), TEXT(R"({"when":[
		{"ask":"rule_fact","key":"energy","is":0},
		{"ask":"rule_fact","key":"gold","is":0}
	],"do":[{"do":"item_take","from":"pack","item":"ration","count":1}]})")).bAccepted) return false;
	const auto Award = Run(204, TEXT("award"), Payout);
	if (!Award.bAccepted || !Reopen()) return false;
	const auto Again = Run(205, TEXT("award"), Payout);
	Verify(TEXT("Recovery publishes no second reward"), Again.bReplay && Again.Events.IsEmpty() && Again.Output == Award.Output);
	Run(206, TEXT("already_paid"), Payout, TEXT("claim_unavailable"));
	const auto Finish = Run(2100, TEXT("finish"), TEXT(R"({"when":[
		{"ask":"item_count","from":"pack","item":"badge","is":1},
		{"ask":"rule_fact","key":"gold","is":5},
		{"ask":"quest_view","run":"collect","field":"status","is":"done"}
	],"do":[
		{"do":"effect_advance"},
		{"do":"scenario_settle","run":"survey","success":true,"actions":[
			{"do":"simulation_production","action":"withdraw","operation":"file","resource":"tray","generation":1,
				"amount":3,"applied":0,"through":1,"recipient":"lab","space":true},
			{"do":"progression_discover","track":"journal","revision":0,"collection":"minerals","entry":"vein"}
		]},
		{"do":"attribute_amount","owner":"ada","attribute":"focus"}
	]})"));
	Verify(TEXT("Temporary build expired"), Int(*Parse(Finish.Output), TEXT("amount")) == 10);
	Verify(TEXT("Permanent discovery"), Finish.Events.ContainsByPredicate([](const auto& E)
	{
		return Str(*E->AsObject(), TEXT("event")) == TEXT("discovery_added");
	}));
	return bValid;
}
}
