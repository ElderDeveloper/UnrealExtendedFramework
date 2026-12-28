// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionDispatcher.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "CoreGlobals.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTriggerPointSQL,"UnrealExtendedSQLGameplay.DynamicActions.TriggerPointSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGTriggerPointSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	auto Contact=[](FESGContext& C,const FJsonObject& A)
	{
		auto P=Parse(TEXT(R"({"x":12.25,"y":-43,"z":0})"));
		if (Str(A,TEXT("target"))==TEXT("beta")) P->SetNumberField(TEXT("x"),90);
		if (Bool(A,TEXT("broken"))) P->RemoveField(TEXT("y"));
		C.Output->SetObjectField(TEXT("contact"),P);
		return true;
	};
	auto Confirm=[](FESGContext& C,const FJsonObject& A)
	{
		const auto* Context=Obj(A,TEXT("cause"));
		if (!Context || !Obj(A,TEXT("point")) || !Obj(*Context,TEXT("event_point")) ||
			Json(*Obj(A,TEXT("point")))!=Json(*Obj(*Context,TEXT("event_point"))) ||
			Context->HasField(TEXT("rule")) || Context->HasField(TEXT("stream"))) return C.Fail(TEXT("bad_origin"));
		C.Emit(C.Operation==TEXT("test_relay") ? TEXT("impact_confirmed") : TEXT("heat_delivered"),A);
		return true;
	};
	if (!FESGContext::Register(TEXT("fixture_contact"),TEXT("test_impact"),Contact)) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_contact")); };
	if (!FESGContext::Register(TEXT("fixture_relay"),TEXT("test_relay"),Confirm)) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_relay")); };
	if (!FESGContext::Register(TEXT("fixture_heat"),TEXT("test_heat"),Confirm)) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_heat")); };
	DB.Send(TEXT("equip"),TEXT(R"({"do":"dynamic_set_source","source":"rig","revision":0,"grants":{"spark":1}})"));
	auto Start=Parse(TEXT(R"({"do":"dynamic_start","action":"strike","activation":"flame","immediate":true,"trace":true,
		"seed":42,"ordinal":1,"candidates":{"beta":8,"alpha":7},"definition":{"targets":true,"lock_ms":0,
		"root":{"id":"impact","type":"action","provider":"fixture_contact","point_from":"contact","event":"hit",
			"params":{"do":"test_impact","target":"$target"}},
		"modifiers":{"spark":{"ops":[
			{"op":"rule","key":"ignite","event":"hit","node":{"id":"relay","type":"action","event":"confirmed",
				"provider":"fixture_relay","inputs":{"point":{"type":"object"},"cause":{"type":"object"}},
				"params":{"do":"test_relay","point":"$event_point","cause":"$trigger"}}},
			{"op":"rule","key":"pass","slot":"relay","source":"relay","event":"confirmed","generation":1,"defer":true,
				"factor":0.5,"node":{"type":"action","id":"flare","provider":"fixture_heat",
				"params":{"do":"test_heat","point":"$event_point","cause":"$trigger"}}}]}}}})"));
	auto& Params=Ensure(Ensure(Ensure(*Start,TEXT("definition")),TEXT("root")),TEXT("params"));
	Params.SetBoolField(TEXT("broken"),true);
	DB.Send(TEXT("bad"),*Json(*Start),0,TEXT("invalid_event_point"));
	Params.RemoveField(TEXT("broken"));
	const auto Admitted=DB.Send(TEXT("pulse"),*Json(*Start));
	if (!Admitted.bAccepted) return false;
	const auto Output=Parse(Admitted.Output);
	const auto& Trace=Arr(*Output,TEXT("reactions"));
	if (!TestEqual(TEXT("Two local and two deferred decisions"),Trace.Num(),4)) return false;
	// Independent v2 stream vectors for the two stable target IDs and generations.
	const int64 Draws[]={715141,424746,908469,906496};
	for (int32 I=0; I<4; ++I)
	{
		const auto& Step=*Trace[I]->AsObject();
		TestEqual(TEXT("FIFO draw"),Int(Step,TEXT("draw")),Draws[I]);
		TestEqual(TEXT("Counter belongs to each rule"),Int(Step,TEXT("eligible")),int64(I%2+1));
		TestEqual(TEXT("Generation order"),Int(Step,TEXT("generation")),int64(I/2));
		TestEqual(TEXT("Own branch source"),Str(Step,TEXT("source")),FString(I<2 ? TEXT("impact") : TEXT("relay")));
		const auto* Point=Obj(Step,TEXT("event_point"));
		if (!TestTrue(TEXT("Point is per target"),Point && Num(*Point,TEXT("x"))==(I%2 ? 90. : 12.25))) return false;
	}
	TArray<int64> Sequences;
	for (const auto& V : Admitted.Events)
	{
		const auto& Event=*V->AsObject();
		if (Str(Event,TEXT("event"))==TEXT("dynamic_trigger_queued"))
		{
			Sequences.Add(Int(Event,TEXT("seq")));
			TestEqual(TEXT("Queued origin"),Int(Event,TEXT("origin_seq")),Sequences.Last());
		}
	}
	if (!TestEqual(TEXT("Two durable jobs"),Sequences.Num(),2)) return false;
	DB.Send(TEXT("unequip"),TEXT(R"({"do":"dynamic_set_source","source":"rig","revision":1,"grants":{}})"));
	for (int32 I=0; I<2; ++I)
	{
		if (!DB.Reopen()) return false;
		const FString Target=I ? TEXT("beta") : TEXT("alpha");
		auto Dispatch=Parse(TEXT(R"({"do":"dynamic_dispatch","activation":"flame"})"));
		Dispatch->SetNumberField(TEXT("seq"),Sequences[I]);
		Dispatch->SetNumberField(TEXT("event"),I+1);
		Ensure(*Dispatch,TEXT("candidates")).SetNumberField(Target,I+7);
		if (!I)
		{
			Dispatch->SetObjectField(TEXT("event_point"),Parse(TEXT(R"({"x":1,"y":2,"z":3})")));
			DB.Send(TEXT("alter"),*Json(*Dispatch),1,TEXT("event_point_changed"));
			Dispatch->RemoveField(TEXT("event_point"));
			auto Failure=Parse(TEXT(R"({"do":[{},{"do":"rule_change","key":"missing","amount":-1}]})"));
			Arr(*Failure,TEXT("do"))[0]->AsObject()->Values=Dispatch->Values;
			const auto Failed=DB.Send(TEXT("rollback"),*Json(*Failure),1,TEXT("insufficient"));
			if (!TestTrue(TEXT("No premature provider cue"),Failed.Events.IsEmpty()) || !DB.Reopen()) return false;
		}
		const auto Paid=DB.Send(*Target,*Json(*Dispatch),10+I);
		if (!TestEqual(TEXT("Provider and settlement"),Paid.Events.Num(),2)) return false;
		const auto& Event=*Paid.Events[0]->AsObject();
		const auto& Settled=*Paid.Events[1]->AsObject();
		const auto* Cause=Obj(Event,TEXT("cause"));
		const auto* Point=Obj(Event,TEXT("point"));
		if (!TestTrue(TEXT("Original point, actor and target after rollback and restart"),Cause && Point &&
			Str(Event,TEXT("event"))==TEXT("heat_delivered") && Str(*Cause,TEXT("issuer"))==TEXT("alice") &&
			Str(*Cause,TEXT("signal"))==TEXT("confirmed") && Str(*Cause,TEXT("source"))==TEXT("relay") &&
			Str(*Cause,TEXT("occurrence"))==TEXT("spark|ignite|relay") && Str(*Cause,TEXT("target"))==Target &&
			Int(*Cause,TEXT("target_generation"))==I+7 && Int(*Cause,TEXT("eligible"))==I+1 &&
			Int(*Cause,TEXT("draw"))==Draws[2+I] && Num(*Cause,TEXT("coefficient"))==0.5 &&
			Num(*Point,TEXT("x"))==(I ? 90. : 12.25) && Num(*Point,TEXT("y"))==-43 && Int(*Point,TEXT("z"),-1)==0 &&
			Int(Settled,TEXT("origin_seq"))==Sequences[I] && Int(Settled,TEXT("seq"))>Sequences[I] &&
			Obj(Settled,TEXT("event_point")) && Json(*Obj(Settled,TEXT("event_point")))==Json(*Point))) return false;
		const auto Replay=DB.Send(*Target,*Json(*Dispatch),10+I);
		TestTrue(TEXT("Same evidence receipt without another cue"),Replay.bReplay && Replay.Output==Paid.Output && Replay.Events.IsEmpty());
	}
	return true;
}

namespace ESG::Tests
{
	// The SQL fixture pumps replies within a frame. Only the automation runner
	// advances GFrameCounter. An Update called twice in one frame cannot pass.
	class FReactionFrames final : public IAutomationLatentCommand
	{
	public:
		explicit FReactionFrames(FAutomationTestBase& Test) : DB(Test) {}
		virtual ~FReactionFrames() override
		{
			if (bRegistered) FESGContext::Unregister(TEXT("fixture_frame"));
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds()>End)
			{
				DB.Test.AddError(TEXT("Reaction frame boundary timeout"));
				return true;
			}
			if (Phase && LastFrame==GFrameCounter) return false;
			LastFrame=GFrameCounter;
			if (!Advance())
			{
				DB.Test.AddError(FString::Printf(TEXT("Reaction schedule failed at frame step %d"),Phase));
				return true;
			}
			return ++Phase==4;
		}

	private:
		using EState=EESGActionSlice;
		FSQLFixture DB;
		TSharedRef<FESGActionFrameBudget> Budget=MakeShared<FESGActionFrameBudget>(192,8);
		TSharedPtr<FESGActionDispatcher> Dispatcher;
		uint64 LastFrame=0;
		double End=FPlatformTime::Seconds()+30.;
		bool bRegistered=false;
		int32 Phase=0;

		bool Scan(const TCHAR* Expected)
		{
			if (Dispatcher->Pump(Phase)!=EState::Reading) return false;
			DB.Drain();
			FESGActionHead Head;
			return Dispatcher->Peek(Head) && Head.Activation==Expected && Head.TargetGeneration==9;
		}

		bool Advance()
		{
			if (!Phase)
			{
				auto Provider=[](FESGContext& C,const FJsonObject& A)
				{
					if (C.Now==0) return C.Fail(TEXT("alarm_first"));
					if (C.Now==2) return C.Fail(TEXT("delivery_blocked"));
					C.Emit(TEXT("frame_paid"),A);
					return true;
				};
				bRegistered=FESGContext::Register(TEXT("fixture_frame"),TEXT("test_frame_delivery"),Provider);
				if (!bRegistered || !DB.Open()) return false;
				DB.Send(TEXT("source"),TEXT(R"({"do":"dynamic_set_source","source":"rig","revision":0,"grants":{"echo":1}})"));
				auto Plan=Parse(TEXT(R"({"do":"dynamic_start","activation":"wolf","action":"hit","immediate":true,
					"ordinal":1,"trace":true,"candidates":{"rock":9},"event_point":{"x":16,"y":2,"z":-1},
					"definition":{"targets":true,"root":{"type":"action","id":"core","params":{"do":"rule_read","key":"fuel"},"event":"hit"},
					"modifiers":{"echo":{"ops":[{"op":"rule","key":"echo","event":"hit","defer":true,
						"node":{"id":"award","type":"action","provider":"fixture_frame",
							"params":{"do":"test_frame_delivery","point":"$event_point","cause":"$trigger"}}}]}}}})"));
				if (!DB.Send(TEXT("one"),*Json(*Plan)).bAccepted) return false;
				Plan->SetStringField(TEXT("activation"),TEXT("fox"));
				Ensure(*Plan,TEXT("event_point")).SetNumberField(TEXT("x"),99);
				if (!DB.Send(TEXT("two"),*Json(*Plan)).bAccepted) return false;
				Dispatcher=MakeShared<FESGActionDispatcher>(DB.Db.ToSharedRef(),TEXT("test_world"),TEXT("alice"),Budget);
				if (!Scan(TEXT("wolf"))) return false;
			}
			if (Phase==2)
			{
				Dispatcher.Reset();
				if (!DB.Reopen()) return false;
				Dispatcher=MakeShared<FESGActionDispatcher>(DB.Db.ToSharedRef(),TEXT("test_world"),TEXT("alice"),Budget);
				if (!Scan(TEXT("fox"))) return false;
			}
			if (Phase==3)
			{
				// The refused reaction does not stop the search for others. There is none here.
				if (Dispatcher->Pump(Phase)!=EState::Reading) return false;
				DB.Drain();
				if (Dispatcher->Pump(Phase)!=EState::Blocked) return false;
				Dispatcher->Wake();
				if (!Scan(TEXT("fox"))) return false;
			}
			auto Reply=MakeShared<FESGActionDelivery>();
			auto Receive=[Reply](FESGActionDelivery Result){ *Reply=MoveTemp(Result); };
			const FString Key=Phase<2 ? TEXT("first") : Phase==2 ? TEXT("denial") : TEXT("second");
			if (Phase==1 && Dispatcher->Pump(Phase,TEXT("changed"),9,Receive)!=EState::NeedsProof) return false;
			if (Dispatcher->Pump(Phase,Key,10,Receive)!=EState::NeedsProof ||
				Dispatcher->Pump(Phase,Key,9,Receive)!=EState::Submitted ||
				Dispatcher->Pump(Phase)!=EState::InFlight) return false;
			DB.Drain();
			if (Reply->SubmittedFrame!=LastFrame || Reply->CompletedFrame!=LastFrame ||
				Reply->Head.Activation!=(Phase<2 ? TEXT("wolf") : TEXT("fox")) || Reply->Request!=Key) return false;
			const auto& Result=Reply->Result;
			if (!Phase)
				return !Result.bTerminal && Result.Reason==TEXT("alarm_first") &&
					Dispatcher->Pump(Phase,Key,9,Receive)==EState::FrameFull;
			if (Phase==2)
				return Result.bTerminal && !Result.bAccepted && Result.Reason==TEXT("delivery_blocked") && Result.Events.IsEmpty();
			if (!Result.bAccepted || Result.Events.Num()!=2) return false;
			const auto& Paid=*Result.Events[0]->AsObject();
			const auto* Point=Obj(Paid,TEXT("point"));
			const auto* Trigger=Obj(Paid,TEXT("cause"));
			if (!Point || !Trigger || Num(*Point,TEXT("x"))!=(Phase==1 ? 16. : 99.) ||
				Int(*Trigger,TEXT("origin_seq"))!=Reply->Head.Sequence || Int(*Trigger,TEXT("target_generation"))!=9 ||
				Int(*Trigger,TEXT("eligible"))!=(Phase==1 ? 1 : 2)) return false;
			const auto Retry=DB.Send(*Key,*Reply->Head.Plan(9),Phase);
			if (!Retry.bReplay || !Retry.Events.IsEmpty() || Retry.Output!=Result.Output) return false;
			if (Phase==1)
				return Scan(TEXT("fox")) && Dispatcher->Pump(Phase,TEXT("denial"),9,Receive)==EState::FrameFull;
			if (Dispatcher->Pump(Phase)!=EState::Reading) return false;
			DB.Drain();
			for (int32 I=0; I<8; ++I)
				if (Dispatcher->Pump(Phase)!=EState::Idle || DB.Db->NumPending()) return false;
			DB.Test.AddInfo(TEXT("ReactionFramesSQL frames=4 deliveries=2 reopen=1 nonterminal_retry=1 terminal_retry=1 replays=2"));
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGReactionFramesSQL,"UnrealExtendedSQLGameplay.DynamicActions.ReactionFramesSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGReactionFramesSQL::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(ESG::Tests::FReactionFrames(*this));
	return true;
}
#endif
