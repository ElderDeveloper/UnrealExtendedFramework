// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationShiftReplay, TEXT("UnrealExtendedSQLGameplay.Simulation.ShiftReplaySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationShiftReplay::RunTest(const FString&)
{
	using namespace ESG;
	// The first run is uninterrupted. The other four deliver one due decision per
	// frame with a stall, a dropped receipt, an upgrade and a session replacement.
	TArray<FString> Reference;
	for (int32 Rate : {0,15,30,60,120})
	{
		Tests::FSQLFixture SQL(*this);
		if (!SQL.Open()) return false;
		const auto Setup=TEXT(R"({"do":[
			{"do":"rule_fact","key":"stock","value":1},
			{"do":"simulation_register","agent":"porter","generation":1,"role":"freight","hired":true,"seed":315},
			{"do":"simulation_publish","agent":"porter","generation":1,"revision":0,"viewers":{"guest":"member","remote":"spectator"}},
			{"do":"simulation_schedule","agent":"porter","generation":1,"token":1,"line":"private_queue","duration":100,"due":0,"until":300,
			 "routine":[{"load_old":{}},{"carry_old":{}}],"step_ids":["source","target"]},
			{"do":"simulation_resource","resource":"bay","generation":1,"capacity":1},
			{"do":"simulation_resource","resource":"lane","generation":1,"capacity":1},
			{"do":"simulation_ticket","ticket":"place","holder":"porter","wait":100,"ttl":2000,
			 "costs":{"bay":1,"lane":1},"generations":{"bay":1,"lane":1}},
			{"do":"simulation_advance"},
			{"do":"simulation_production","resource":"tray","generation":1,"owner":"alice","action":"open","unit":"packages","balance":10},
			{"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"first","amount":3}
		]})");
		if (!SQL.Send(TEXT("setup"),Setup).bAccepted) return false;
		auto Routed=[&](const TCHAR* Key,const TCHAR* User,const TCHAR* Body,int64 Now,const TCHAR* Reason=TEXT(""))
		{
			FESGRequest R;
			R.Scope=TEXT("test_world");
			R.Request=Key;
			R.Issuer=User;
			R.Now=Now;
			R.Input=TEXT("{}");
			R.Resolve=[Plan=Parse(Body)](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject>{ return Plan; };
			auto Answer=SQL.Run(R);
			TestTrue(FString(Key)+TEXT(" ")+Answer.Reason,Answer.bTerminal && Answer.bAccepted==!*Reason && Answer.Reason==Reason);
			return Answer.Output;
		};
		const auto* Next=TEXT(R"({"do":"simulation_next_duty","agent":"porter"})");
		const auto* Read=TEXT(R"({"do":"simulation_read","interval":"shift"})");
		const auto* Inspect=TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"inspect"})");
		Routed(TEXT("queue"),TEXT("guest"),TEXT(R"({"do":"simulation_next_duty"})"),0,TEXT("not_visible"));
		Routed(TEXT("spectator"),TEXT("remote"),Next,0,TEXT("not_visible"));
		const auto Visible=Parse(Routed(TEXT("watch"),TEXT("guest"),Next,0));
		TestTrue(TEXT("Only this member's deadline"),Visible->Values.Num()==2 && Int(*Visible,TEXT("value"),-1)==0 && Bool(*Visible,TEXT("more")));
		Routed(TEXT("dispatch"),TEXT("guest"),TEXT(R"({"do":"simulation_dispatch","limit":1})"),0,TEXT("host_only"));
		Routed(TEXT("foreign"),TEXT("guest"),Inspect,0,TEXT("not_visible"));
		Routed(TEXT("fake"),TEXT("alice"),TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"fake","amount":30})"),0,TEXT("host_only"));
		Routed(TEXT("lease"),TEXT("guest"),TEXT(R"({"do":"simulation_lease","ticket":"place","holder":"porter","fence":1,"action":"release"})"),0,TEXT("wrong_holder"));
		const auto* Withdraw=TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"withdraw","operation":"delivery","amount":4,"applied":0,"through":1,"recipient":"alice","space":true})");
		const auto Timeline=FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"shift","version":2,"from":0,"to":100,"limit":1,"overdue":30,
		 "timeline":[
			{"to":100,"day":1,"due":50,"denominator":100,"actions":[
				{"do":"simulation_lease","ticket":"place","holder":"porter","fence":1,"action":"arrive","verified":true,
				 "generations":{"bay":1,"lane":1}},%s],
			 "sale":{"when":{"ask":"rule_read","key":"stock","at_least":1},"gross":100,"actions":[{"do":"rule_change","key":"stock","amount":-1}]}},
			{"to":200,"day":2,"gross":5,"due":12,"denominator":100,"actions":[
				{"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"tail","amount":2}]},
			{"to":300,"day":2,"denominator":100,"actions":[
				{"do":"simulation_lease","ticket":"place","holder":"porter","fence":1,"action":"release"},
				{"do":"simulation_production","resource":"tray","generation":1,"action":"close","operation":"end","applied":1}],
			 "sale":{"when":{"ask":"rule_read","key":"stock","at_least":1},"gross":100,"actions":[{"do":"rule_change","key":"stock","amount":-1}]}}
		 ]})"),Withdraw);
		TArray<FString> Trace;
		TArray<double> Costs;
		int64 Steps=0, Bytes=0, Longest=0, ViewBytes=0, Now=0;
		double Total=0.;
		int32 Stage=0;
		const auto* Page=TEXT(R"({"do":"simulation_dispatch","limit":1})");
		for (int32 Frame=0;Frame<100 && Stage<4;++Frame)
		{
			Now=Rate ? Frame*1000/Rate : Frame*100;
			if ((Rate && Now>=70 && Now<185) || Now<Stage*100) continue;
			Longest=FMath::Max(Longest,Now-Stage*100);
			FESGRequest R;
			R.Scope=TEXT("test_world");
			R.Issuer=TEXT("alice");
			R.Request=FString::Printf(TEXT("stage_%d"),Stage);
			R.Now=Now;
			R.bTrace=true;
			R.Input=Page;
			if (Stage)
			{
				const auto Span=Stage==1 ? Timeline : FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"shift","from":%d,"to":%d,"limit":1,"version":2})"),(Stage-1)*100,Stage*100);
				R.Input=FString::Printf(TEXT(R"({"do":[%s,%s]})"),Page,*Span);
			}
			auto Answer=SQL.Run(R);
			if (!TestTrue(R.Request+TEXT(" ")+Answer.Reason,Answer.bTerminal && Answer.bAccepted)) return false;
			int32 Activities=0;
			for (const auto& V : Answer.Events)
			{
				auto Event=Clone(*V->AsObject());
				if (Str(*Event,TEXT("event"))==TEXT("activity_changed"))
				{
					++Activities;
					TestEqual(TEXT("Original deadline"),Int(*Event,TEXT("logical_at"),-1),int64(Stage*100));
					if (Stage==2) TestEqual(TEXT("Upgraded continuation"),Str(*Event,TEXT("duty")),FString(TEXT("load")));
				}
				Event->RemoveField(TEXT("at")); // Only dispatch wall time may differ.
				Trace.Add(Json(*Event));
			}
			TestEqual(TEXT("One decision per update"),Activities,1);
			Costs.Add(Answer.Cost.ElapsedMs);
			Total+=Answer.Cost.ElapsedMs;
			Steps+=Answer.Cost.ReadSteps+Answer.Cost.WriteSteps;
			Bytes+=Answer.Cost.BoundBytes;
			if (Stage==1)
			{
				Routed(TEXT("partial"),TEXT("alice"),Read,Now,TEXT("not_visible"));
				if (Rate)
				{
					if (!SQL.Reopen()) return false;
					const auto Retry=SQL.Run(R);
					TestTrue(TEXT("Lost reply after first settlement"),Retry.bReplay && Retry.Events.IsEmpty() && Retry.Output==Answer.Output);
					FESQLCommand Prune;
					Prune.Statements.AddDefaulted_GetRef().Sql=TEXT("DELETE FROM rule_receipt WHERE scope='test_world' AND issuer='alice'");
					auto Cleared=MakeShared<bool>(false);
					SQL.Db->Write(MoveTemp(Prune),[Cleared](FESQLResult Reply){ *Cleared=Reply.IsSuccess(); });
					SQL.Drain();
					if (!TestTrue(TEXT("Prune disposable fixture"),*Cleared)) return false;
					const auto Duplicate=SQL.Send(TEXT("resend"),Withdraw,Now);
					TestTrue(TEXT("Original delivery survives lost request history"),!Duplicate.bReplay && Duplicate.Events.IsEmpty() && Int(*Parse(Duplicate.Output),TEXT("delivered"))==4);
				}
				SQL.Send(TEXT("upgrade"),TEXT(R"({"do":"simulation_upgrade","agent":"porter","generation":1,"token":4,"version":1,"to_version":2,
					"rename":{"load_old":"load","carry_old":"carry"},"available":["load","carry"]})"),Now);
				const auto Rejoin=Routed(TEXT("rejoin"),TEXT("guest"),TEXT(R"({"do":"simulation_work_state","agent":"porter","generation":1,"revision":1})"),Now);
				TestTrue(TEXT("Late member sees upgraded duty only"),!Rejoin.Contains(TEXT("private_queue")) && Str(*Parse(Rejoin),TEXT("value"))==TEXT("carry"));
				ViewBytes+=FTCHARToUTF8(*Rejoin).Length();
				SQL.Send(TEXT("remove"),TEXT(R"({"do":"simulation_publish","agent":"porter","generation":1,"revision":1,"viewers":{}})"),Now);
				Routed(TEXT("revoked"),TEXT("guest"),Next,Now,TEXT("not_visible"));
			}
			for (const auto* Site : {TEXT("bay"),TEXT("lane")})
			{
				const auto Query=FString::Printf(TEXT(R"({"do":"simulation_capacity","resource":"%s"})"),Site);
				const auto Capacity=SQL.Send(*FString::Printf(TEXT("seat_%d_%s"),Stage,Site),*Query,Now);
				const auto Seats=Parse(Capacity.Output);
				TestTrue(TEXT("Paired occupancy and release"),Int(*Seats,TEXT("reserved"))==int64(Stage==0) &&
					Int(*Seats,TEXT("occupied"))==int64(Stage==1 || Stage==2) && Int(*Seats,TEXT("value"))==int64(Stage==3));
				Trace.Add(Capacity.Output);
			}
			++Stage;
		}
		if (!TestTrue(TEXT("No growing backlog"),Stage==4 && Longest<170)) return false;
		if (Rate && !SQL.Reopen()) return false;
		const auto Summary=Routed(TEXT("complete"),TEXT("alice"),Read,Now);
		ViewBytes+=FTCHARToUTF8(*Summary).Length();
		const auto Wage=Parse(Summary);
		TestTrue(TEXT("One sale, net 20 and 7 owed"),Int(*Wage,TEXT("paid"))==85 && Int(*Wage,TEXT("debt"))==7 &&
			Int(*Wage,TEXT("income"))==20 && Int(*Wage,TEXT("sales"))==1 && Int(*Wage,TEXT("units"))==3 &&
			!Wage->HasField(TEXT("timeline")) && !Wage->HasField(TEXT("owner")));
		Routed(TEXT("not_yours"),TEXT("guest"),Read,Now,TEXT("not_visible"));
		const auto Tray=Routed(TEXT("tray"),TEXT("alice"),Inspect,Now);
		const auto Balance=Parse(Tray);
		TestTrue(TEXT("Deposit and 4 + 11 balance survive"),Int(*Balance,TEXT("credited"))==4 && Int(*Balance,TEXT("balance"))==11 &&
			Int(*Balance,TEXT("pending"))==0 && Bool(*Balance,TEXT("closed")));
		const auto Totals=SQL.Send(TEXT("totals"),TEXT(R"({"when":[{"ask":"rule_read","key":"stock","is":0},{"ask":"simulation_next_duty","is":-1}],
			"do":"rule_count","event":"interval_settled"})"),Now);
		TestEqual(TEXT("One committed summary"),Int(*Parse(Totals.Output),TEXT("count")),int64(1));
		Trace.Add(Summary);
		Trace.Add(Tray);
		if (Reference.IsEmpty()) Reference=Trace;
		else TestTrue(TEXT("Exact ordered event IDs, wage ledger, stock and paired occupancy match reference"),Trace==Reference);
		Costs.Sort();
		AddInfo(FString::Printf(TEXT("Shift fps=%d decisions=4 steps=%lld bound_bytes=%lld view_bytes=%lld max_late_ms=%lld p50_ms=%.3f max_ms=%.3f decisions_per_second=%.1f"),
			Rate,Steps,Bytes,ViewBytes,Longest,Costs[1],Costs.Last(),4000./FMath::Max(.001,Total)));
	}
	return true;
}
#endif
