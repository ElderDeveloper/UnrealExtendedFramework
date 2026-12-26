// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorMarket,TEXT("UnrealExtendedSQLGameplay.Director.MarketCapacity"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGDirectorMarket::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("opening"),TEXT(R"({"do":[
		{"do":"director_start","source":"shop","seed":121},
		{"do":"director_set_capacity","bucket":"arrivals","capacity":4},
		{"do":"director_reserve","source":"shop","entry":"one","revision":1,"subject":"resident","sites":{"a":{"safe":true}},"costs":{"arrivals":1}},
		{"do":"director_confirm","source":"shop","entry":"one","generation":1,"delivery":1,"destination":"a","binding":"person_a","safe":true},
		{"do":"director_reserve","source":"shop","entry":"two","revision":1,"subject":"resident","sites":{"b":{"safe":true}},"costs":{"arrivals":1}},
		{"do":"director_confirm","source":"shop","entry":"two","generation":1,"delivery":1,"destination":"b","binding":"person_b","safe":true},
		{"do":"director_reserve","source":"shop","entry":"three","revision":1,"subject":"resident","sites":{"c":{"safe":true}},"costs":{"arrivals":1}}
	]})"));
	// The target is a project rule. The Director receives the resolved policy.
	auto Market=[&](const TCHAR* Key,int32 Fame,int64 Tick)
	{
		const auto Query=FString::Printf(TEXT(R"({"do":"director_plan","source":"shop","bucket":"arrivals","target":%d,
			"occurrence":"refill","mix":{"visitor":{"subject":"resident","weight":1,"cost":1}}})"),3+Fame/25);
		return Parse(SQL.Send(Key,*Query,Tick).Output);
	};
	const auto Full=Market(TEXT("before"),24,0);
	TestTrue(TEXT("Approach already counts"),Int(*Full,TEXT("vacancies"))==0 && Int(*Full,TEXT("used"))==3 && !Full->HasField(TEXT("member")));
	if (!SQL.Reopen()) return false;
	const auto Higher=Market(TEXT("higher"),25,1);
	TestTrue(TEXT("One new place"),Int(*Higher,TEXT("vacancies"))==1 && Str(*Higher,TEXT("member"))==TEXT("visitor"));
	SQL.Send(TEXT("fill"),TEXT(R"({"do":"director_reserve","source":"shop","entry":"four","revision":1,"subject":"resident",
		"sites":{"d":{"safe":true}},"costs":{"arrivals":1}})"),1);
	SQL.Send(TEXT("depart"),TEXT(R"({"do":"director_retire","source":"shop","entry":"one","generation":1,"delivery":1,"outcome":"leaving"})"),2);
	TestEqual(TEXT("Leave frees a place before animation"),Int(*Market(TEXT("free"),25,2),TEXT("vacancies")),int64(1));
	SQL.Send(TEXT("reuse"),TEXT(R"({"do":[
		{"do":"director_reserve","source":"shop","entry":"five","revision":1,"subject":"resident","sites":{"a":{"safe":true}},"costs":{"arrivals":1}},
		{"do":"director_confirm","source":"shop","entry":"five","generation":1,"delivery":1,"destination":"a","binding":"person_a","binding_generation":2,"safe":true},
		{"do":"director_stop","source":"shop","revision":1}
	]})"),3);
	SQL.Send(TEXT("late"),TEXT(R"({"do":"director_confirm","source":"shop","entry":"four","generation":1,"delivery":1,
		"safe":true,"binding":"late","destination":"d"})"),4,TEXT("stale_entry"));
	TestEqual(TEXT("Only live survivors remain after close"),Int(*Parse(SQL.Send(TEXT("used"),
		TEXT(R"({"do":"director_load","bucket":"arrivals"})"),4).Output),TEXT("used")),int64(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorWave,TEXT("UnrealExtendedSQLGameplay.Director.EnemyFormation"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGDirectorWave::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	const auto Source=Parse(SQL.Send(TEXT("siege"),TEXT(R"({"do":[
		{"do":"director_set_capacity","bucket":"field","capacity":11},
		{"do":"director_start","source":"siege","seed":7,"pool":{"beasts":1,"squad":3,"boss":1},"draws":2,
		 "curve":[{"at":0,"value":600},{"at":40000,"value":1000},{"at":55000,"value":1400}]}
	]})")).Output);
	const auto* Armed=Obj(*Source,TEXT("armed"));
	if (!TestTrue(TEXT("Two distinct children"),Armed && Armed->Values.Num()==2) || !SQL.Reopen()) return false;
	const auto Restored=Parse(SQL.Send(TEXT("armed"),TEXT(R"({"do":"director_read","source":"siege"})")).Output);
	TestTrue(TEXT("Same pool after restart"),Obj(*Restored,TEXT("armed")) && Json(*Armed)==Json(*Obj(*Restored,TEXT("armed"))));
	const TCHAR* Pick=TEXT(R"({"do":"director_plan","source":"siege","bucket":"field","target":4.2,
		"occurrence":"first","participant":"ada","mix":{"archers":{"subject":"archer","weight":3.7,"cost":2}}})");
	const auto Opening=Parse(SQL.Send(TEXT("opening"),Pick).Output);
	TestTrue(TEXT("Curve begins at 0.6"),FMath::Abs(Num(*Opening,TEXT("target"))-2.52)<0.0001);
	TestEqual(TEXT("Exact interpolated midpoint"),Int(*Parse(SQL.Send(TEXT("half"),Pick,20000).Output),TEXT("intensity")),int64(800));
	TestEqual(TEXT("Clamp after endpoint"),Int(*Parse(SQL.Send(TEXT("end"),Pick,60000).Output),TEXT("intensity")),int64(1400));
	const auto Plan=Parse(TEXT(R"({"do":"director_plan","source":"siege","revision":1,"bucket":"field","group":"squad",
		"participants":["zoe","ada"],"difficulty":1500,"party":1500,"composition":{
		 "leader":{"subject":"boss","cost":1},
		 "guard":{"subject":"soldier","mode":"scaled","cost":1,"min":4,"max":4},
		 "stacks":{"subject":"cache","mode":"each","cost":1,"quantity":3}
		}})"));
	const auto Preview=Parse(SQL.Send(TEXT("plan"),*Json(*Plan),60000).Output);
	const auto* Counts=Obj(*Preview,TEXT("counts"));
	const auto& Members=Arr(*Preview,TEXT("members"));
	if (!TestTrue(TEXT("One boss, nine guards and two stacks"),Counts && Int(*Counts,TEXT("leader"))==1 &&
		Int(*Counts,TEXT("guard"))==9 && Int(*Counts,TEXT("stacks"))==2 && Members.Num()==12 && !Bool(*Preview,TEXT("value")))) return false;
	TestTrue(TEXT("Stable per-participant stack quantity"),Str(*Members[10]->AsObject(),TEXT("participant"))==TEXT("ada") &&
		Str(*Members[11]->AsObject(),TEXT("participant"))==TEXT("zoe") && Int(*Members[10]->AsObject(),TEXT("quantity"))==3);
	Plan->SetStringField(TEXT("do"),TEXT("director_wave"));
	TArray<TSharedPtr<FJsonValue>> Slots;
	for (int32 I=0; I<12; ++I)
	{
		auto Slot=MakeShared<FJsonObject>();
		Ensure(Ensure(*Slot,TEXT("sites")),TEXT("pos_")+LexToString(I)).SetBoolField(TEXT("safe"),true);
		Slots.Add(MakeShared<FJsonValueObject>(Slot));
	}
	Plan->SetArrayField(TEXT("slots"),Slots);
	SQL.Send(TEXT("small"),*Json(*Plan),60000,TEXT("capacity_exceeded"));
	SQL.Send(TEXT("expand"),TEXT(R"({"do":"director_set_capacity","bucket":"field","capacity":12})"),60000);
	auto Blocked=Clone(*Plan);
	Ensure(Ensure(*Arr(*Blocked,TEXT("slots")).Last()->AsObject(),TEXT("sites")),TEXT("pos_11")).SetBoolField(TEXT("protected"),true);
	SQL.Send(TEXT("blocked"),*Json(*Blocked),60000,TEXT("no_safe_destination"));
	const TCHAR* Load=TEXT(R"({"do":"director_load","bucket":"field"})");
	TestEqual(TEXT("Last unsafe member rolls back all eleven earlier members"),Int(*Parse(SQL.Send(TEXT("empty"),Load,60000).Output),TEXT("used")),int64(0));
	const auto Group=SQL.Send(TEXT("spawn"),*Json(*Plan),60000);
	if (!TestEqual(TEXT("One plan per member"),Group.Events.Num(),12) || !SQL.Reopen()) return false;
	TestTrue(TEXT("Replay does not allocate again"),SQL.Send(TEXT("spawn"),*Json(*Plan),60000).bReplay);
	TestEqual(TEXT("One charge per pending member"),Int(*Parse(SQL.Send(TEXT("full"),Load,60000).Output),TEXT("used")),int64(12));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorRates,TEXT("UnrealExtendedSQLGameplay.Director.AdmissionRates"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGDirectorRates::RunTest(const FString&)
{
	using namespace ESG;
	for (int32 Party=1; Party<=4; ++Party)
	{
		Tests::FSQLFixture SQL(*this);
		if (!SQL.Open()) return false;
		SQL.Send(TEXT("open"),TEXT(R"({"do":[
			{"do":"director_set_capacity","bucket":"venue","capacity":1},
			{"do":"director_start","source":"gates","catalog":3},
			{"do":"director_publish","source":"gates","visibility":0,"viewers":{"alice":"spectator"}}
		]})"));
		auto Area=MakeShared<FJsonObject>();
		for (int32 I=0; I<64; ++I)
		{
			auto& Site=Ensure(*Area,TEXT("point_")+LexToString(I));
			Site.SetNumberField(TEXT("score"),64-I);
			Site.SetBoolField(TEXT("safe"),true);
			Site.SetBoolField(TEXT("occupied"),I!=63);
		}
		TArray<double> Times;
		int64 Reads=0,Writes=0,Bytes=0,Worst=0,Peak=0;
		int32 Next=0;
		for (int32 Turn=0; Turn<12; ++Turn)
		{
			if (Turn==6 && !SQL.Reopen()) return false;
			FESGRequest Request;
			Request.Issuer=TEXT("alice");
			Request.Scope=TEXT("test_world");
			Request.Request=TEXT("admit_")+LexToString(Turn);
			Request.bTrace=true;
			Request.Now=100+10*Turn;
			auto Plan=Parse(TEXT(R"({"do":"director_admit","source":"gates","revision":1})"));
			auto& Contenders=Ensure(*Plan,TEXT("contenders"));
			for (int32 Candidate=Party-1; Candidate>=0; --Candidate)
			{
				const auto Name=TEXT("player_")+LexToString(Candidate);
				auto& Entry=Ensure(Contenders,Name);
				Entry.SetStringField(TEXT("entry"),Request.Request+TEXT("_")+Name);
				Entry.SetStringField(TEXT("subject"),TEXT("visitor"));
				Entry.SetNumberField(TEXT("due"),100);
				Ensure(Entry,TEXT("costs")).SetNumberField(TEXT("venue"),1);
				auto Sites=Clone(*Area);
				if (Party>1 && Candidate==0 && Turn<2) Ensure(*Sites,TEXT("point_63")).SetBoolField(TEXT("protected"),true);
				Entry.SetObjectField(TEXT("sites"),Sites);
			}
			Request.Input=Json(*Plan);
			const auto Reply=SQL.Run(Request);
			if (!TestTrue(TEXT("Bounded admission ")+Reply.Reason,Reply.bTerminal && Reply.bAccepted)) return false;
			const auto Row=Parse(Reply.Output);
			if (Party>1 && Turn<2 && Next==0) Next=1;
			TestTrue(TEXT("Rotate only after a safe destination"),Str(*Row,TEXT("participant"))==TEXT("player_")+LexToString(Next) &&
				Str(*Row,TEXT("destination"))==TEXT("point_63") && Int(*Row,TEXT("wait"))==Turn*10);
			Next=(Next+1)%Party;
			Times.Add(Reply.Cost.ElapsedMs);
			Reads+=Reply.Cost.ReadSteps;
			Writes+=Reply.Cost.WriteSteps;
			Bytes+=Reply.Cost.BoundBytes;
			Worst=FMath::Max(Worst,Int(*Row,TEXT("wait")));
			if (Turn==5)
			{
				SQL.Send(TEXT("saturated"),*Request.Input,Request.Now,TEXT("no_admission"));
				const auto Replay=SQL.Run(Request);
				TestTrue(TEXT("Receipt survives saturation"),Replay.bReplay && Replay.Output==Reply.Output);
			}
			auto Binding=Parse(TEXT(R"({"do":"director_confirm","source":"gates","generation":1,"delivery":1,
				"destination":"point_63","safe":true,"binding":"visitor_actor"})"));
			Binding->SetStringField(TEXT("entry"),Str(*Row,TEXT("entry")));
			Binding->SetNumberField(TEXT("binding_generation"),Turn+1);
			SQL.Send(*(TEXT("bind_")+LexToString(Turn)),*Json(*Binding),Request.Now);
			const auto View=SQL.Send(*(TEXT("view_")+LexToString(Turn)),TEXT(R"({"do":"director_view","source":"gates"})"),Request.Now);
			const auto Count=Int(*Parse(View.Output),TEXT("live"));
			TestEqual(TEXT("Only one live binding"),Count,int64(1));
			Peak=FMath::Max(Peak,Count);
			auto Leave=Parse(TEXT(R"({"do":"director_retire","source":"gates","generation":1,"delivery":1,"outcome":"leaving"})"));
			Leave->SetStringField(TEXT("entry"),Str(*Row,TEXT("entry")));
			SQL.Send(*(TEXT("leave_")+LexToString(Turn)),*Json(*Leave),Request.Now);
		}
		Times.Sort();
		auto P=[&](int32 N){ return Times[(N*Times.Num()+99)/100-1]; };
		AddInfo(FString::Printf(TEXT("director party=%d sites=64 admissions=12 p50_ms=%.3f p95_ms=%.3f p99_ms=%.3f ")
			TEXT("oldest_wait_ms=%lld read_steps=%lld write_steps=%lld bound_bytes=%lld catalog=3 capacity=1 peak_live_bindings=%lld"),
			Party,P(50),P(95),P(99),Worst,Reads,Writes,Bytes,Peak));
	}
	return true;
}
#endif
