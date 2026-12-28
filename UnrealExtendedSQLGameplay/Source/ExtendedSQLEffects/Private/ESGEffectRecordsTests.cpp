// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectTestTools.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ESG::Tests::Effects
{
	// Delete only derived rows from a disposable world. Do not change any
	// member, queued job, scope revision or receipt.
	static bool LoseIndexes(FSQLFixture& T,int32 ExpectedRows)
	{
		FESQLCommand Fault;
		auto& Drop=Fault.Statements.AddDefaulted_GetRef();
		Drop.Sql=TEXT("DELETE FROM rule_record WHERE scope='test_world' AND module='effects' AND family IN ('groups','watches','owners')");
		Drop.ExpectedChanges=ExpectedRows;
		auto& Head=Fault.Statements.AddDefaulted_GetRef();
		Head.Sql=TEXT("UPDATE rule_state SET body=json_set(body,'$.wake_at',-1) ")
			TEXT("WHERE scope='test_world' AND module='effects'");
		Head.ExpectedChanges=1;
		auto Reply=MakeShared<FESQLResult>();
		T.Db->Write(MoveTemp(Fault),[Reply](FESQLResult Result){ *Reply=MoveTemp(Result); });
		T.Drain();
		return T.Test.TestTrue(TEXT("Drop secondary indexes ")+Reply->Message,Reply->IsSuccess()) && T.Reopen();
	}

	static bool Indexed(FSQLFixture& T)
	{
		FESQLStatement Q;
		Q.Sql=TEXT(R"SQL(
			SELECT count(*) FROM rule_record r WHERE r.scope='test_world' AND r.module='effects' AND (
				(r.family='groups' AND r.entity='ada/1/ward' AND json_extract(r.body,'$.v.members[0]')='effect_1'
					AND json_extract(r.body,'$.v.members[1]')='effect_2')
				OR (r.family='watches' AND r.entity='bob' AND json_extract(r.body,'$.v.members.effect_1')=1
					AND json_extract(r.body,'$.v.members.effect_2')=1)
				OR (r.family='owners' AND r.entity='ada' AND json_extract(r.body,'$.v.members.effect_1')=1
					AND json_extract(r.body,'$.v.members.effect_2')=2 AND json_extract(r.body,'$.v.due')=510)
				OR (r.family='live' AND r.entity IN ('effect_1','effect_2') AND json_extract(r.body,'$.v.group')='ada/1/ward'
					AND json_extract(r.body,'$.v.generation')=1 AND json_extract(r.body,'$.v.end')=510))
		)SQL");
		auto Reply=MakeShared<FESQLResult>();
		T.Db->Read(MoveTemp(Q),[Reply](FESQLResult Result){ *Reply=MoveTemp(Result); });
		T.Drain();
		return T.Test.TestTrue(TEXT("Ordered group, members, watches ")+Reply->Message,
			Reply->IsSuccess() && Reply->Rows.Num()==1 && Reply->Rows[0][0].IntegerValue==5);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectProductionRecords,TEXT("UnrealExtendedSQLGameplay.Effects.ProductionRecordsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectProductionRecords::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	T.Profile.Limits=FESQLLimits();
	if (!T.Open()) return false;
	if (!T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"ada","attributes":{"health":{"kind":"pool","amount":100},"armor":{"amount":0}}},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":4}}},
		{"do":"effect_define","effect":"ward","duration_ms":500,"version":7,"stacking":{"max":2,"full":"refresh"},
		 "alters":[{"attribute":"health","times":0.5}],
		 "while_active":[{"attribute":"armor","amount":{"of":"origin","attribute":"power","when":"always"}}]},
		{"do":"effect_define","effect":"spark","on_tick":[{"attribute":"health","amount":-2}]},
		{"do":"effect_define","effect":"draw","needs":{"chance":0},"on_tick":[{"attribute":"health","amount":1}]}
	]})")).bAccepted) return false;
	FESGRequest R;
	R.Issuer=TEXT("alice"); R.Scope=TEXT("test_world"); R.Request=TEXT("ward"); R.Now=10; R.bTrace=true;
	R.Input=TEXT(R"({"do":"effect_settle","steps":[
		{"do":"effect_hit","owner":"ada","attribute":"health","amount":-8},
		{"do":"effect_apply","owner":"ada","origin":"bob","effect":"ward"},
		{"do":"effect_hit","owner":"ada","attribute":"health","amount":-8},
		{"do":"effect_apply","owner":"ada","origin":"bob","effect":"ward"},
		{"do":"effect_apply","owner":"ada","origin":"bob","effect":"ward"},
		{"do":"effect_apply","owner":"ada","effect":"spark"}
	]})");
	const auto Paid=T.Run(R);
	if (!TestTrue(TEXT("One ordered settlement ")+Paid.Reason,Paid.bAccepted && Paid.bTerminal)) return false;
	const auto Output=Parse(Paid.Output);
	const auto& Entries=Arr(*Output,TEXT("entries"));
	if (!TestEqual(TEXT("Six entries for one subject"),Entries.Num(),6)) return false;
	for (int32 I=0; I<Entries.Num(); ++I)
		if (!TestTrue(TEXT("Stable ordinal and result"),Int(*Entries[I]->AsObject(),TEXT("ordinal"),-1)==I &&
			Obj(*Entries[I]->AsObject(),TEXT("result")))) return false;
	auto Result=[&](int32 Index)->const FJsonObject& { return *Obj(*Entries[Index]->AsObject(),TEXT("result")); };
	TestTrue(TEXT("Later hits see the earlier guard"),Int(Result(0),TEXT("guarded"))==-8 && Int(Result(2),TEXT("guarded"))==-4);
	TestTrue(TEXT("Refresh retained its handle, instant outcome claimed the next identity"),
		Int(*Entries[1]->AsObject(),TEXT("version"))==7 && Str(Result(3),TEXT("handle"))==TEXT("effect_2") &&
		Str(Result(4),TEXT("handle"))==TEXT("effect_2") && Str(Result(5),TEXT("handle"))==TEXT("effect_3"));
	TestTrue(TEXT("Default SQL profile"),Paid.Cost.Statements>0 && Paid.Cost.Statements<=T.Profile.Limits.MaxStatements &&
		Paid.Cost.WriteSteps>0 && Paid.Cost.WriteSteps<=T.Profile.Limits.MaxCommandSteps);
	if (!T.Reopen() || !Tests::Effects::Indexed(T)) return false;
	const auto Replay=T.Run(R);
	TestTrue(TEXT("Receipt restores all six outcomes"),Replay.bReplay && Replay.Output==Paid.Output && Replay.Events.IsEmpty());
	auto Changed=R;
	Changed.Input.ReplaceInline(TEXT("-8"),TEXT("-7"));
	TestEqual(TEXT("Different entries conflict"),T.Run(Changed).Reason,FString(TEXT("request_conflict")));
	const auto Draw=TEXT(R"({"do":"effect_settle","steps":[
		{"do":"effect_hit","owner":"ada","attribute":"health","amount":-10},
		{"do":"effect_apply","owner":"ada","effect":"draw","seed":22}
	]})");
	T.Send(TEXT("draw"),Draw,10,TEXT("chance"));
	const auto Health=TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"health"})");
	TestEqual(TEXT("Refusal rolls back earlier hit"),Int(*Parse(T.Send(TEXT("health"),Health,10).Output),TEXT("amount")),int64(87));
	T.Send(TEXT("republish"),TEXT(R"({"do":"effect_define","effect":"draw","on_tick":[{"attribute":"health","amount":20}]})"),10);
	if (!Tests::Effects::LoseIndexes(T,4)) return false;
	TestTrue(TEXT("New definition cannot reroll a refused request"),T.Send(TEXT("draw"),Draw,10,TEXT("chance")).bReplay);
	auto Alarm=FESGEffectAlarm::Start(T.Db.ToSharedRef(),R.Scope,TEXT("scheduler"));
	if (!Alarm) return false;
	if (!Tests::Effects::DueAt(T,TEXT("Restore from member deadlines"),*Alarm,510) || !Tests::Effects::Indexed(T)) return false;
	T.Send(TEXT("provider"),TEXT(R"({"do":"attribute_change","owner":"bob","attribute":"power","amount":2})"),10);
	const auto Armor=TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"armor"})");
	TestEqual(TEXT("Restored source watch follows provider"),Int(*Parse(T.Send(TEXT("armor"),Armor,10).Output),TEXT("amount")),int64(6));
	if (!T.Db->SetWorldTimeUs(510000)) return false;
	Tests::Effects::DueAt(T,TEXT("Group finished"),*Alarm,-1);
	Alarm->Stop();
	TestEqual(TEXT("No contribution survived expiration"),Int(*Parse(T.Send(TEXT("gone"),Armor,510).Output),TEXT("amount")),int64(0));
	T.Send(TEXT("retire"),TEXT(R"({"do":"attribute_remove","owner":"ada","generation":1})"),510);
	TestTrue(TEXT("Replay needs no surviving target"),T.Run(R).bReplay);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectQueueRecovery,TEXT("UnrealExtendedSQLGameplay.Effects.QueueRecoverySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectQueueRecovery::RunTest(const FString&)
{
	// The small budget refuses the plan on purpose, and the core tells the host about it.
	AddExpectedMessagePlain(TEXT("does not fit into one commit"),ELogVerbosity::Warning,EAutomationExpectedMessageFlags::Contains,1);
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	T.Profile.Limits=FESQLLimits();
	if (!T.Open()) return false;
	if (!T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"ada","attributes":{"score":{"kind":"pool","amount":0}}},
		{"do":"effect_define","effect":"point","on_tick":[{"attribute":"score","amount":1}]},
		{"do":"effect_define","effect":"gift","on_tick":[
			{"attribute":"score","amount":{"given":"fixed"}},
			{"attribute":"score","amount":{"given":"gap"}},
			{"attribute":"score","amount":{"given":"spare"}}]},
		{"do":"effect_define","effect":"send","starts":[
			{"on":"first","effect":"gift","inputs":{"fixed":5,"gap":{"given":"missing"},"spare":3}},
			{"on":"first","effect":"point","retry":true}]}
	]})")).bAccepted) return false;
	FESGRequest R;
	R.Scope=TEXT("test_world"); R.Issuer=TEXT("alice"); R.Request=TEXT("send"); R.Now=10; R.bTrace=true;
	R.Input=TEXT(R"({"do":"effect_settle","steps":[{"do":"effect_apply","owner":"ada","effect":"send"})");
	// A pool journals each hit. A plain attribute would collapse all 48
	// mutations into one value and would not exercise the writer budget.
	for (int32 I=0; I<48; ++I)
		R.Input+=TEXT(R"(,{"do":"effect_hit","owner":"ada","attribute":"score","amount":1})");
	R.Input+=TEXT("]}");
	T.Profile.Limits.MaxCommandSteps=1300;
	if (!T.Reopen()) return false;
	const int32 Prior=T.Notifications;
	const auto Refused=T.Run(R);
	if (!TestTrue(FString::Printf(TEXT("SQLite work budget aborts the indivisible command %s (%lld steps)"),
		*Refused.Reason,Refused.Cost.WriteSteps),
		!Refused.bTerminal && Refused.Reason==TEXT("plan_too_large") && T.Notifications==Prior)) return false;
	T.Profile.Limits=FESQLLimits();
	if (!T.Reopen()) return false;
	const auto Score=TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"score"})");
	auto Read=[&](const TCHAR* Key){ return Int(*Parse(T.Send(Key,Score,10).Output),TEXT("amount"),-1); };
	TestEqual(TEXT("No hits survived writer rollback"),Read(TEXT("empty")),int64(0));
	const auto Job=TEXT(R"({"do":"effect_child","child":"child_2"})");
	T.Send(TEXT("absent"),Job,10,TEXT("unknown_child"));
	const auto Result=T.Run(R);
	if (!TestTrue(TEXT("Same request fits production limits ")+Result.Reason,Result.bAccepted && Result.bTerminal &&
		Result.Events.Num()>=48 &&
		Result.Cost.WriteSteps>1300 && Result.Cost.WriteSteps<=T.Profile.Limits.MaxCommandSteps &&
		Result.Cost.Statements<=T.Profile.Limits.MaxStatements)) return false;
	TestEqual(TEXT("Children still pending"),Read(TEXT("hits")),int64(48));
	if (!Tests::Effects::LoseIndexes(T,0)) return false;
	auto Alarm=FESGEffectAlarm::Start(T.Db.ToSharedRef(),R.Scope,TEXT("scheduler"));
	if (!Alarm) return false;
	const int32 Quiet=T.Notifications;
	Tests::Effects::Until(T,TEXT("The alarm found the child"),[&] { return T.Notifications>Quiet+1 && Alarm->NextDue()==-1; });
	TestTrue(TEXT("Only the runnable child woke"),!Alarm->IsStopped() && Read(TEXT("point"))==49);
	Alarm->Stop();
	TestEqual(TEXT("A delivered child leaves no row"),Str(*Parse(T.Send(TEXT("delivered"),Job,10).Output),TEXT("status")),FString(TEXT("settled")));
	T.Send(TEXT("again"),TEXT(R"({"do":"effect_dispatch","child":"child_2"})"),10,TEXT("settled"));
	T.Send(TEXT("capture"),TEXT(R"({"do":"effect_dispatch","child":"child_1","inputs":{"fixed":55,"gap":2}})"),10,TEXT("invalid_capture"));
	T.Send(TEXT("after_gap"),TEXT(R"({"do":"effect_dispatch","child":"child_1","inputs":{"gap":2,"spare":30}})"),10,TEXT("invalid_capture"));
	T.Send(TEXT("incomplete"),TEXT(R"({"do":"effect_dispatch","child":"child_1","inputs":{}})"),10,TEXT("missing_child_input"));
	T.Send(TEXT("late"),TEXT(R"({"do":"effect_dispatch","child":"child_1","attempts":1,"inputs":{"gap":2}})"),10,TEXT("stale_attempt"));
	if (!T.Reopen()) return false;
	const auto Dispatch=TEXT(R"({"do":"effect_dispatch","child":"child_1","attempts":0,"inputs":{"gap":2}})");
	const auto Sent=T.Send(TEXT("deliver"),Dispatch,10);
	bool Notified=false;
	for (const auto& V : Sent.Events)
		if (Str(*V->AsObject(),TEXT("event"))==TEXT("effect_child_delivered"))
			Notified=!V->AsObject()->HasField(TEXT("inputs")) && Str(*V->AsObject(),TEXT("child"))==TEXT("child_1");
	TestTrue(TEXT("Delivery event excludes private inputs"),Notified);
	TestEqual(TEXT("Previously captured amounts and one repaired slot"),Read(TEXT("paid")),int64(59));
	if (!T.Reopen()) return false;
	TestTrue(TEXT("Parent and child replay without new jobs or hits"),T.Run(R).bReplay &&
		T.Send(TEXT("deliver"),Dispatch,10).bReplay && Read(TEXT("final"))==59);
	for (const auto* Op : {TEXT("effect_settle"),TEXT("effect_dispatch"),TEXT("effect_child"),TEXT("effect_unresolved")})
	{
		FESGContext Guest;
		Guest.bResolvedIntent=true;
		TestTrue(TEXT("No private queue or decision control through an intent"),!Guest.Run(Op,*Parse(Dispatch)) &&
			Guest.Error==TEXT("host_only"));
	}
	AddInfo(FString::Printf(TEXT("QueueRecoverySQL targets=1 entries=49 write_steps=%lld statements=%d"),
		Result.Cost.WriteSteps,Result.Cost.Statements));
	return true;
}
#endif
