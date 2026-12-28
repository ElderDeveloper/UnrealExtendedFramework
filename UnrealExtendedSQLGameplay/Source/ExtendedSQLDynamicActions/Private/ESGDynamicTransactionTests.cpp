// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicTransactionBoundsTest, "UnrealExtendedSQLGameplay.DynamicActions.TransactionBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicTransactionBoundsTest::RunTest(const FString&)
{
	// Two plans are too large on purpose, and the core tells the host about each.
	AddExpectedMessagePlain(TEXT("does not fit into one commit"),ELogVerbosity::Warning,EAutomationExpectedMessageFlags::Contains,2);
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	DB.Profile.InitialSchema+=TEXT("\nCREATE TABLE fixture_delivery(id INTEGER PRIMARY KEY,total INTEGER NOT NULL);\n"
		"INSERT INTO fixture_delivery(id,total) VALUES(1,0);\n");
	// The limits of a profile that sets none.
	DB.Profile.Limits.MaxStatements=32;
	DB.Profile.Limits.MaxCommandSteps=30000;
	if (!DB.Open()) return false;
	const auto Provider=[](FESGContext& C,const FJsonObject& Input)
	{
		const auto Count=Int(Input,TEXT("count"));
		if (!C.ExtraWrites || Count<1 || Count>33) return C.Fail(TEXT("invalid_delivery"));
		for (int32 I=0; I<Count; ++I)
		{
			auto& Step=C.ExtraWrites->Statements.AddDefaulted_GetRef();
			Step.Sql=Bool(Input,TEXT("expensive"))
				? TEXT("UPDATE fixture_delivery SET total=total+(WITH RECURSIVE series(x) AS (VALUES(1) UNION ALL SELECT x+1 FROM series WHERE x<5000) SELECT count(*) FROM series) WHERE id=1")
				: TEXT("UPDATE fixture_delivery SET total=total+1 WHERE id=1");
			Step.ExpectedChanges=1;
		}
		return true;
	};
	if (!FESGContext::Register(TEXT("fixture_delivery"),TEXT("test_deliver"),Provider)) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_delivery")); };
	DB.Send(TEXT("fund"),TEXT(R"({"do":"rule_fact","key":"fuel","value":1})"));
	DB.Send(TEXT("equip"),TEXT(R"({"do":"dynamic_set_source","source":"rig","revision":0,"grants":{"bonus":1}})"));
	auto Start=Parse(TEXT(R"({"do":"dynamic_start","activation":"shipment","action":"ship","ordinal":1,"immediate":true,
		"definition":{"costs":[{"do":"rule_change","key":"fuel","amount":-1}],
		"root":{"id":"send","type":"action","provider":"fixture_delivery","event":"sent","params":{"do":"test_deliver","count":1}},
		"modifiers":{"bonus":{"ops":[{"op":"rule","event":"sent","key":"fee","defer":true,
			"node":{"type":"action","id":"fee","params":{"do":"rule_change","key":"paid","amount":1}}}]}}}})"));
	auto& Command=Ensure(Ensure(Ensure(*Start,TEXT("definition")),TEXT("root")),TEXT("params"));
	FESGRequest R;
	R.Issuer=TEXT("alice");
	R.Scope=TEXT("test_world");
	R.bTrace=true;
	R.bPreview=true;
	auto Try=[&](const TCHAR* Key,int32 Count,bool Expensive=false)
	{
		Command.SetNumberField(TEXT("count"),Count);
		Command.SetBoolField(TEXT("expensive"),Expensive);
		R.Request=Key;
		R.Input=Json(*Start);
		return DB.Run(R);
	};
	// Measure the real change-set overhead rather than freezing the storage
	// layout. Both tests add independent provider writes to the same pulse.
	const auto Measure=Try(TEXT("preview"),1);
	if (!TestTrue(TEXT("Measure valid fixture ")+Measure.Reason,Measure.bAccepted &&
		Measure.Cost.Statements>1 && Measure.Cost.Statements<32)) return false;
	const int32 Fit=33-Measure.Cost.Statements;
	R.bPreview=false;
	const auto TooMany=Try(TEXT("overflow"),Fit+1);
	TestTrue(TEXT("33rd statement refuses whole action ")+TooMany.Reason,!TooMany.bTerminal && TooMany.Reason==TEXT("plan_too_large"));
	const auto Expensive=Try(TEXT("steps"),1,true);
	TestTrue(TEXT("One costly statement rolls everything back ")+Expensive.Reason,!Expensive.bTerminal && Expensive.Reason==TEXT("plan_too_large"));
	if (!DB.Reopen()) return false;
	auto Delivered=[&]()
	{
		FESQLStatement Read;
		Read.Sql=TEXT("SELECT total FROM fixture_delivery WHERE id=1");
		auto Row=MakeShared<FESQLResult>();
		DB.Db->Read(MoveTemp(Read),[Row](FESQLResult Answer){ *Row=MoveTemp(Answer); });
		DB.Drain();
		return Row->Rows.Num()==1 ? Row->Rows[0][0].IntegerValue : int64(-1);
	};
	TestEqual(TEXT("Zero provider writes after failed pressure"),Delivered(),int64(0));
	const auto Fuel=TEXT(R"({"do":"rule_read","key":"fuel"})");
	TestEqual(TEXT("Debit rolled back"),Int(*Parse(DB.Send(TEXT("balance"),Fuel).Output),TEXT("value")),int64(1));
	DB.Send(TEXT("none"),TEXT(R"({"do":"dynamic_status","activation":"shipment"})"),0,TEXT("activation_unavailable"));
	const auto Paid=Try(TEXT("fits"),Fit);
	if (!TestTrue(TEXT("Exactly 32 statements ")+Paid.Reason,Paid.bAccepted && Paid.Cost.Statements==32)) return false;
	TestEqual(TEXT("Provider writes admitted together"),Delivered(),int64(Fit));
	TestEqual(TEXT("Exactly one queued delivery"),Int(*Parse(Paid.Output),TEXT("queued")),int64(1));
	DB.Send(TEXT("swap"),TEXT(R"({"do":"dynamic_set_source","source":"rig","revision":1,"grants":{}})"));
	FESGContext::Unregister(TEXT("fixture_delivery"));
	if (!DB.Reopen()) return false;
	const auto Replay=DB.Run(R);
	TestTrue(TEXT("Original receipt survives no funds, changed source and missing handler"),
		Replay.bReplay && Replay.bAccepted && Replay.Output==Paid.Output && Replay.Events.IsEmpty());
	TestEqual(TEXT("No repeated writes"),Delivered(),int64(Fit));
	TestEqual(TEXT("One debit"),Int(*Parse(DB.Send(TEXT("after"),Fuel).Output),TEXT("value")),int64(0));
	TestEqual(TEXT("Single committed queue entry"),Int(*Parse(DB.Send(TEXT("count"),
		TEXT(R"({"do":"rule_count","event":"dynamic_trigger_queued"})")).Output),TEXT("count")),int64(1));
	AddInfo(FString::Printf(TEXT("32 statements including %d provider updates, %lld write steps. Refused 33 and one VM overrun."),Fit,Paid.Cost.WriteSteps));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicOrderedDrawsTest, "UnrealExtendedSQLGameplay.DynamicActions.OrderedDraws",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicOrderedDrawsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("equipment"),TEXT(R"({"do":"dynamic_set_source","source":"rig","revision":0,"grants":{"echo":1}})"));
	const auto Plan=Parse(TEXT(R"({"do":"dynamic_start","action":"run","immediate":true,"ordinal":1,"trace":true,"definition":{
		"coefficient":0.5,"root":{"type":"action","id":"core","event":"work","params":{"do":"rule_change","key":"ore","amount":1}},
		"modifiers":{"before":{"priority":-1,"ops":[{"op":"rule","key":"unused","event":"work","frequency":100,
			"node":{"type":"action","id":"early","params":{"do":"rule_change","key":"other","amount":1}}}]},
			"echo":{"ops":[{"op":"rule","key":"probe","event":"work","frequency":2,"cooldown":10,"chance":0.6,"factor":0.4,
			"node":{"type":"action","id":"gift","params":{"do":"rule_change","key":"gems","amount":1}}}]}}}})"));
	// Precomputed from the published v2 stream with target alice, slot core.
	// A seed change or a draw consumed by a sibling must break this test.
	const int32 Seeds[]={0,385857,0,81490,0,0,0,212369};
	const int32 Draws[]={-1,300000,-1,290000,-1,-1,-1,240000};
	const TCHAR* Outcomes[]={TEXT("frequency"),TEXT("miss"),TEXT("frequency"),TEXT("fired"),
		TEXT("frequency"),TEXT("cooldown"),TEXT("frequency"),TEXT("fired")};
	for (int32 Visit=1; Visit<=8; ++Visit)
	{
		const int32 Time=Visit==8 ? 14 : Visit;
		const auto Key=TEXT("beat_")+LexToString(Visit);
		Plan->SetStringField(TEXT("activation"),Key);
		Plan->SetNumberField(TEXT("seed"),Seeds[Visit-1]);
		if (Visit==4)
		{
			if (!DB.Reopen()) return false;
			DB.Send(TEXT("reorder"),TEXT(R"({"do":"dynamic_set_source","source":"rig","revision":1,"grants":{"before":1,"echo":1}})"),Time);
		}
		if (Visit==8)
		{
			const auto Batch=Parse(TEXT(R"({"do":[{},{"do":"rule_change","key":"unfunded","amount":-1}]})"));
			Arr(*Batch,TEXT("do"))[0]->AsObject()->Values=Plan->Values;
			DB.Send(TEXT("rollback"),*Json(*Batch),Time,TEXT("insufficient"));
			if (!DB.Reopen()) return false;
		}
		const auto Taken=DB.Send(*Key,*Json(*Plan),Time);
		if (!Taken.bAccepted) return false;
		const auto Response=Parse(Taken.Output);
		const auto& Trace=Arr(*Response,TEXT("reactions"));
		if (!TestEqual(TEXT("Reordered without rebinding"),Trace.Num(),Visit<4 ? 1 : 2)) return false;
		const auto& Row=*Trace.Last()->AsObject();
		TestEqual(TEXT("Stable key"),Str(Row,TEXT("rule")),FString(TEXT("echo|probe")));
		TestEqual(TEXT("Previously rolled back work never counts"),Int(Row,TEXT("eligible")),int64(Visit));
		TestEqual(TEXT("Eligibility, cooldown and equality"),Str(Row,TEXT("outcome")),FString(Outcomes[Visit-1]));
		TestEqual(TEXT("Exact draw or no draw"),Int(Row,TEXT("draw"),-1),int64(Draws[Visit-1]));
		TestTrue(TEXT("Child coefficient distinct from grant"),FMath::Abs(Num(Row,TEXT("outgoing"))-.2)<1.e-12);
	}
	TestEqual(TEXT("Two paid triggers"),Int(*Parse(DB.Send(TEXT("wins"),TEXT(R"({"do":"rule_read","key":"gems"})"),14).Output),TEXT("value")),int64(2));
	TestEqual(TEXT("No rollback leak"),Int(*Parse(DB.Send(TEXT("ore"),TEXT(R"({"do":"rule_read","key":"ore"})"),14).Output),TEXT("value")),int64(8));
	return true;
}
#endif
