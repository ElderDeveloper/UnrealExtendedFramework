// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicMiningReceiptTest, "UnrealExtendedSQLGameplay.DynamicActions.MiningReceipt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicMiningReceiptTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;

	DB.Send(TEXT("energy"),TEXT(R"({"do":"rule_fact","key":"energy","value":3})"));
	DB.Send(TEXT("train"),TEXT(R"({"do":"dynamic_set_source","source":"rank","revision":0,"grants":{"training":1}})"));
	DB.Send(TEXT("equip"),TEXT(R"({"do":"dynamic_set_source","source":"tool","revision":0,"grants":{"echo":1}})"));
	DB.Send(TEXT("wear"),TEXT(R"({"do":"dynamic_set_source","source":"charm","revision":0,"grants":{"bonus":1}})"));
	DB.Send(TEXT("catalog"),TEXT(R"({"do":"dynamic_define","action":"mine","revision":0,"definition":{
		"costs":[{"do":"rule_change","key":"energy","amount":-1}],
		"root":{"id":"core","type":"action","event":"swing","params":{"do":"rule_change","key":"ore","amount":2,"max":15}},
		"modifiers":{
			"training":{"ops":[{"op":"stat","target":{"id":"core"},"value":1}]},
			"echo":{"ops":[{"op":"wrap","match":"exact","target":{"id":"core"},
				"node":{"type":"repeat","id":"echo","params":{"times":2},"children":["$wrapped"]}}]},
			"bonus":{"ops":[{"op":"rule","event":"swing","key":"gem","frequency":2,
				"node":{"type":"action","id":"gem","params":{"do":"rule_change","key":"gems","amount":1}}}]}
		}}})"));

	int32 Read=0;
	auto Check=[&](int64 Energy,int64 Ore)
	{
		auto Look=[&](const TCHAR* Body)
		{
			return Parse(DB.Send(*FString::Printf(TEXT("look_%d"),++Read),Body).Output);
		};
		TestEqual(TEXT("Energy"),Int(*Look(TEXT(R"({"do":"rule_read","key":"energy"})")),TEXT("value")),Energy);
		TestEqual(TEXT("Ore"),Int(*Look(TEXT(R"({"do":"rule_read","key":"ore"})")),TEXT("value")),Ore);
		TestEqual(TEXT("Gems"),Int(*Look(TEXT(R"({"do":"rule_read","key":"gems"})")),TEXT("value")),int64(1));
		auto Memory=Look(TEXT(R"({"do":"dynamic_scope_info","action":"mine"})"));
		TestEqual(TEXT("Only two pinned swings counted"),Int(Ensure(Ensure(*Memory,TEXT("reactions")),TEXT("bonus|gem")),TEXT("count")),int64(2));
	};

	DB.Send(TEXT("first"),TEXT(R"({"do":"dynamic_start","activation":"first","action":"mine"})"));
	DB.Send(TEXT("remove"),TEXT(R"({"do":"dynamic_set_source","source":"charm","revision":1,"grants":{}})"));
	if (!DB.Reopen()) return false;
	const auto Body=TEXT(R"({"do":"dynamic_settle_pulse","activation":"first","revision":1,"ordinal":1})");
	auto First=DB.Send(TEXT("finish"),Body);
	if (!First.bAccepted) return false;
	TestEqual(TEXT("One pulse, four writes and one completion"),First.Events.Num(),6);
	Check(2,6);
	if (!DB.Reopen()) return false;
	auto Replay=DB.Send(TEXT("finish"),Body);
	TestTrue(TEXT("Original reply, no delivery"),Replay.bReplay && Replay.Output==First.Output && Replay.Events.IsEmpty());
	Check(2,6);
	DB.Send(TEXT("second"),TEXT(R"({"do":"dynamic_start","activation":"second","action":"mine","immediate":true,"ordinal":1})"));
	Check(1,12);
	DB.Send(TEXT("wear_again"),TEXT(R"({"do":"dynamic_set_source","source":"charm","revision":2,"grants":{"bonus":1}})"));
	DB.Send(TEXT("third"),TEXT(R"({"do":"dynamic_start","activation":"third","action":"mine"})"));
	const auto Third=TEXT(R"({"do":"dynamic_settle_pulse","activation":"third","revision":1,"ordinal":1})");
	TestTrue(TEXT("Second swing full, zero staged events"),DB.Send(TEXT("full"),Third,0,TEXT("limit")).Events.IsEmpty());
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Capacity refusal replays"),DB.Send(TEXT("full"),Third,0,TEXT("limit")).bReplay);
	Check(1,12);
	DB.Send(TEXT("cancel"),TEXT(R"({"do":"dynamic_cancel","activation":"third","revision":1})"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicDomainSignalsTest, "UnrealExtendedSQLGameplay.DynamicActions.DomainSignals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicDomainSignalsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("equip"),TEXT(R"({"do":"dynamic_set_source","source":"wand","revision":0,"grants":{"echo":1,"chain":1}})"));
	const auto Double=Parse(TEXT(R"({"do":"dynamic_start","immediate":true,"ordinal":1,"definition":{
		"root":{"type":"action","id":"core","params":{"do":"rule_emit","event":"caught"}},
		"modifiers":{"echo":{"ops":[{"op":"wrap","target":{"id":"core"},"match":"exact",
			"node":{"type":"repeat","id":"double","params":{"times":2},"children":["$wrapped"]}}]}}}})"));
	auto Events=[](const FESGResult& Result,const TCHAR* Name)
	{
		int32 N=0;
		for (const auto& V : Result.Events)
			if (Str(*V->AsObject(),TEXT("event"))==Name) ++N;
		return N;
	};
	for (auto Name : {TEXT("fish"),TEXT("manufacture"),TEXT("harvest"),TEXT("cast")})
	{
		const FString Action=Name;
		auto Plan=Clone(*Double);
		auto& Def=Ensure(*Plan,TEXT("definition"));
		auto& Core=Ensure(Def,TEXT("root"));
		Plan->SetStringField(TEXT("action"),Action);
		Plan->SetStringField(TEXT("activation"),Action);
		Ensure(Core,TEXT("params")).SetStringField(TEXT("event"),Action);
		if (Action==TEXT("harvest"))
		{
			auto Bonus=Parse(TEXT(R"({"type":"periodic","id":"core","params":{"frequency":5},"children":[
				{"type":"action","id":"rare","params":{"do":"rule_emit","event":"bonus"}},
				{"type":"action","id":"plain","params":{"do":"rule_emit","event":"harvest"}}]})"));
			Def.SetObjectField(TEXT("root"),Bonus);
			for (int32 I=0;I<3;++I)
			{
				const FString Key=FString::Printf(TEXT("harvest_%d"),I);
				Plan->SetStringField(TEXT("activation"),Key);
				auto Reply=DB.Send(*Key,*Json(*Plan));
				TestEqual(TEXT("Fifth visit only"),Events(Reply,TEXT("bonus")),I==2 ? 1 : 0);
				TestEqual(TEXT("Two harvests per action"),Events(Reply,TEXT("harvest")),I==2 ? 1 : 2);
				if (!DB.Reopen()) return false;
			}
			continue;
		}
		if (Action!=TEXT("cast"))
		{
			TestEqual(Action+TEXT(" repeated"),Events(DB.Send(Name,*Json(*Plan)),Name),2);
			continue;
		}
		Core.SetStringField(TEXT("event"),TEXT("hit"));
		Def.SetNumberField(TEXT("generation_limit"),3);
		Ensure(Def,TEXT("modifiers")).SetObjectField(TEXT("chain"),Parse(TEXT(R"({"ops":[
			{"op":"rule","key":"chain","event":"hit","defer":true,"generation":4,
			"node":{"type":"action","id":"jump","event":"hit","params":{"do":"rule_change","key":"heat","amount":1}}}]})")));
		auto Reply=DB.Send(Name,*Json(*Plan));
		TestEqual(TEXT("Two spell impacts"),Events(Reply,Name),2);
		TArray<int64> Queue;
		for (int32 I=1;I<=7;++I)
		{
			for (const auto& V : Reply.Events)
			{
				auto Row=V->AsObject();
				if (Str(*Row,TEXT("event"))!=TEXT("dynamic_trigger_queued")) continue;
				Queue.Add(Int(*Row,TEXT("seq")));
				TestEqual(TEXT("Queue sequence"),Int(*Row,TEXT("event_id")),int64(Queue.Num()));
				TestEqual(TEXT("At most three waves"),Int(*Row,TEXT("generation")),int64((Queue.Num()+1)/2));
			}
			if (I==7) break;
			if (!TestTrue(TEXT("Two independent chains"),Queue.IsValidIndex(I-1)) || !DB.Reopen()) return false;
			auto Body=FString::Printf(TEXT(R"({"do":"dynamic_dispatch","activation":"cast","event":%d,"seq":%lld})"),I,Queue[I-1]);
			auto Key=FString::Printf(TEXT("jump_%d"),I);
			if (I==2) DB.Send(TEXT("wrong"),TEXT(R"({"do":"dynamic_dispatch","activation":"cast","event":2,"seq":0})"),I,TEXT("stale_reaction"));
			Reply=DB.Send(*Key,*Body,I);
			TestEqual(TEXT("One payment and confirmation"),Events(Reply,TEXT("fact_changed"))+Events(Reply,TEXT("dynamic_trigger_settled")),2);
			TestTrue(TEXT("Dispatch retry"),DB.Send(*Key,*Body,I).bReplay);
		}
		TestEqual(TEXT("No fourth wave"),Queue.Num(),6);
		if (!DB.Reopen()) return false;
		TestEqual(TEXT("Each deferred effect applied exactly once"),Int(*Parse(DB.Send(TEXT("check"),TEXT(R"({"do":"rule_read","key":"heat"})"),7).Output),TEXT("value")),int64(6));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicAuthorityProofTest, "UnrealExtendedSQLGameplay.DynamicActions.IntentBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicAuthorityProofTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	auto Guest=[&](const TCHAR* Key,const TCHAR* Body,bool bAllowed=false)
	{
		FESGRequest R;
		R.Request=Key;
		R.Scope=TEXT("test_world");
		R.Issuer=TEXT("alice");
		R.Input=TEXT("{}");
		R.Resolve=[Plan=Parse(Body)](const FJsonObject&,const FJsonObject&)->TSharedPtr<FJsonObject>{return Plan;};
		auto Reply=DB.Run(R);
		// A press may not carry what only the host decides. Every other operation here belongs to the host as a whole.
		const TCHAR* Denied=Str(*Parse(Body),TEXT("do"))==TEXT("dynamic_start") ? TEXT("access_denied") : TEXT("host_only");
		TestTrue(FString(Key)+TEXT(" ")+Reply.Reason,Reply.bTerminal && Reply.bAccepted==bAllowed &&
			(bAllowed || Reply.Reason==Denied));
		return Reply;
	};
	const auto Publish=TEXT(R"({"do":"dynamic_define","action":"spin","revision":0,"definition":{
		"root":{"id":"hit","type":"action","event":"contact","params":{"do":"rule_change","key":"hits","amount":1}}}})");
	Guest(TEXT("alter"),Publish);
	DB.Send(TEXT("publish"),Publish);
	Guest(TEXT("authority"),TEXT(R"({"do":"dynamic_set_source","source":"gear","revision":0,"grants":{"bonus":1}})"));
	Guest(TEXT("replace"),TEXT(R"({"do":"dynamic_start","activation":"a","action":"spin","definition":{}})"));
	Guest(TEXT("raw"),TEXT(R"({"do":"dynamic_preview","action":"spin"})"));
	Guest(TEXT("draw"),TEXT(R"({"do":"dynamic_start","activation":"a","action":"spin","seed":7})"));
	Guest(TEXT("see"),TEXT(R"({"do":"dynamic_start","activation":"a","action":"spin","trace":true})"));
	Guest(TEXT("force"),TEXT(R"({"do":"dynamic_start","activation":"a","action":"spin","immediate":true,"ordinal":1})"));
	Guest(TEXT("target"),TEXT(R"({"do":"dynamic_start","activation":"a","action":"spin","candidates":{"ore":5}})"));
	Guest(TEXT("admit"),TEXT(R"({"do":"dynamic_start","activation":"a","action":"spin"})"),true);
	Guest(TEXT("forge"),TEXT(R"({"do":"dynamic_update_targets","activation":"a","revision":1,"candidates":{"ore":3}})"));
	Guest(TEXT("resume"),TEXT(R"({"do":"dynamic_resume","activation":"a","revision":1,"slot":"press"})"));
	const auto Pay=TEXT(R"({"do":"dynamic_settle_pulse","activation":"a","revision":1,"ordinal":1})");
	Guest(TEXT("pay"),Pay);
	DB.Send(TEXT("only_host"),Pay);
	DB.Send(TEXT("spectator"),TEXT(R"({"do":"dynamic_status","activation":"a"})"),0,TEXT("activation_unavailable"),TEXT("bob"));
	if (!DB.Reopen()) return false;
	auto Status=Guest(TEXT("status"),TEXT(R"({"do":"dynamic_status","activation":"a"})"),true);
	auto View=Parse(Status.Output);
	TestTrue(TEXT("Public completion"),Str(*View,TEXT("phase"))==TEXT("completed") &&
		!View->HasField(TEXT("build")) && !View->HasField(TEXT("seed")) && !View->HasField(TEXT("reactions")) && !View->HasField(TEXT("locks")));
	TestEqual(TEXT("Only host settled"),Int(*Parse(DB.Send(TEXT("read"),TEXT(R"({"do":"rule_read","key":"hits"})")).Output),TEXT("value")),int64(1));
	return true;
}
#endif
