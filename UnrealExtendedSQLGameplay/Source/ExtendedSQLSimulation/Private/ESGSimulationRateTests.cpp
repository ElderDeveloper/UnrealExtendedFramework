// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationRateTest,TEXT("UnrealExtendedSQLGameplay.Simulation.ActorlessRates"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationRateTest::RunTest(const FString&)
{
	using namespace ESG;
	TArray<FString> Reference;
	for (int32 Population : {0,32})
	for (int32 Rate : {15,30,60,120})
	{
		Tests::FSQLFixture DB(*this);
		if (!DB.Open()) return false;
		if (Population)
		{
			auto Pool = MakeShared<FJsonObject>();
			for (int32 I=0; I<Population; ++I)
				Pool->SetObjectField(FString::Printf(TEXT("sleeping_%d"),I),MakeShared<FJsonObject>());
			const auto Add = FString::Printf(TEXT(R"({"do":"simulation_census","role":"ambient","target":%d,"pool":%s})"),Population,*Json(*Pool));
			DB.Send(TEXT("idle"),*Add);
		}
		for (int32 I=0; I<4; ++I)
		{
			const auto Agent = FString::Printf(TEXT("worker_%d"),Rate==30 || Rate==120 ? 3-I : I);
			const FString Body = FString(TEXT(R"({"do":[
				{"do":"simulation_register","agent":"worker","generation":1,"seed":22},
				{"do":"simulation_schedule","agent":"worker","generation":1,"token":1,"due":0,"until":300,"duration":100,
				 "step_ids":["cycle"],"routine":[{"serve":{"weight":3,"post":"desk"},"visit":{"weight":2}}]}
			]})")).Replace(TEXT("\"worker\""),*(TEXT("\"")+Agent+TEXT("\"")));
			DB.Send(*Agent,*Body);
		}
		DB.Send(TEXT("grant"),TEXT(R"({"do":"simulation_publish","agent":"worker_0","generation":1,"revision":0,
			"viewers":{"guest":"spectator"}})"));
		TArray<FString> Trace;
		TArray<double> Costs;
		int64 Next = 0, MaxWait = 0, Reads = 0, Writes = 0, Bytes = 0, Queue = 0, ViewBytes = 0;
		double Total = 0;
		bool Reloaded = false;
		FESGRequest Page;
		Page.Scope = TEXT("test_world");
		Page.Issuer = TEXT("alice");
		Page.Input = TEXT(R"({"do":"simulation_dispatch","limit":1})");
		Page.bTrace = true;
		// One page per update. Freeze the final boundary while draining
		// outstanding work. Missing frames model a 90 ms mid-shift stall.
		for (int32 Frame=0; Next>=0 && Frame<96; ++Frame)
		{
			const int64 Now = FMath::Min<int64>(300,Frame*1000/Rate);
			if (Now>=80 && Now<170) continue;
			if (!Reloaded && Now>=170)
			{
				if (!DB.Reopen()) return false;
				Reloaded=true;
				const auto Visible = DB.Send(TEXT("join"),TEXT(R"({"do":"simulation_work_state","agent":"worker_0"})"),Now,TEXT(""),TEXT("guest"));
				ViewBytes=FTCHARToUTF8(*Visible.Output).Length();
				TestFalse(TEXT("No private draw data in guest view"),Visible.Output.Contains(TEXT("seed")) || Visible.Output.Contains(TEXT("step")));
			}
			if (Next>Now) continue;
			Page.Now=Now;
			Page.Request=FString::Printf(TEXT("dispatch_%d"),Frame);
			auto Reply=DB.Run(Page);
			if (!TestTrue(TEXT("One durable update ")+Reply.Reason,Reply.bTerminal && Reply.bAccepted && Reply.Events.Num()==1)) return false;
			const auto Result=Parse(Reply.Output);
			Next=Int(*Result,TEXT("value"));
			Queue=FMath::Max(Queue,Int(*Result,TEXT("count")));
			MaxWait=FMath::Max(MaxWait,Int(*Result,TEXT("overdue")));
			Reads+=Reply.Cost.ReadSteps;
			Writes+=Reply.Cost.WriteSteps;
			Bytes+=Reply.Cost.BoundBytes;
			Costs.Add(Reply.Cost.ElapsedMs);
			Total+=Reply.Cost.ElapsedMs;
			auto Logical=Clone(*Reply.Events[0]->AsObject());
			// Delivery wall time differs. Sequence, agent, post, ordinal,
			// original due tick and every other decision field must agree.
			Logical->RemoveField(TEXT("at"));
			Trace.Add(Json(*Logical));
			if (Costs.Num()==4)
			{
				const auto Retry=DB.Run(Page);
				TestTrue(TEXT("Replay carries no second activity"),Retry.bReplay && Retry.Events.IsEmpty() && Retry.Output==Reply.Output);
			}
		}
		if (!TestTrue(TEXT("No starvation or abandoned work"),Reloaded && Next==-1 && Trace.Num()==16)) return false;
		if (Reference.IsEmpty()) Reference=Trace;
		else TestTrue(TEXT("Equal ordered logical events despite stall and shuffled registration"),Trace==Reference);
		Costs.Sort();
		auto P = [&](int32 N){ return Costs[(N*Costs.Num()+99)/100-1]; };
		AddInfo(FString::Printf(TEXT("actorless fps=%d idle=%d decisions=%d per_second=%.1f p50_ms=%.3f p95_ms=%.3f p99_ms=%.3f ")
			TEXT("oldest_ms=%lld max_queue=%lld read_steps=%lld write_steps=%lld bound_bytes=%lld view_bytes=%lld trace_bytes=%llu"),
			Rate,Population,Trace.Num(),Costs.Num()*1000./FMath::Max(Total,.001),P(50),P(95),P(99),MaxWait,Queue,Reads,Writes,Bytes,ViewBytes,
			static_cast<unsigned long long>(Trace.GetAllocatedSize())));
	}
	return true;
}
#endif
