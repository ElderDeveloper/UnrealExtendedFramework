// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorQualification,TEXT("UnrealExtendedSQLGameplay.Director.ReleaseMatrixSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDirectorQualification::RunTest(const FString&)
{
	using namespace ESG;
	// Compare the same host input at logical boundaries. One run stays open
	// with regular ticks, the other catches up in one frame and loses its DB
	// session at each handoff, including after the provider stages the actor.
	for (const FString& Life : {FString(TEXT("durable")),FString(TEXT("rebuildable")),FString(TEXT("transient"))})
	{
		const bool Wave=Life==TEXT("transient"), Habitat=Life==TEXT("rebuildable");
		const FString Subject=Wave ? TEXT("archer") : Habitat ? TEXT("oak") : TEXT("resident");
		TArray<FString> Reference;
		for (int32 Pass=0; Pass<2; ++Pass)
		{
			Tests::FSQLFixture SQL(*this);
			if (!SQL.Open()) return false;
			auto Recover=[&]() { return !Pass || SQL.Reopen(); };
			int32 Index=0;
			auto Compare=[&](const FString& Key,const FString& Record)
			{
				if (!Pass) Reference.Add(Record);
				else TestTrue(Life+TEXT(" restart parity ")+Key,Reference.IsValidIndex(Index) &&
					Reference[Index].Equals(Record,ESearchCase::CaseSensitive));
				++Index;
			};
			auto Record=[&](const TCHAR* Key,const FESGResult& Reply)
			{
				Compare(Key,LexToString(Reply.Revision)+TEXT("|")+LexToString(Reply.Step)+TEXT("|")+
					Reply.Reason+TEXT("|")+Reply.Output);
				for (const auto& Event : Reply.Events) Compare(Key,Json(*Event->AsObject()));
			};
			auto Send=[&](const TCHAR* Key,const TCHAR* Body,int64 Now,const TCHAR* Failure=TEXT(""))
			{
				const auto Result=SQL.Send(Key,Body,Now,Failure);
				Record(Key,Result);
				return Result;
			};
			const auto Start=FString::Printf(TEXT(R"({"do":[
				{"do":"director_set_capacity","bucket":"world","capacity":1},
				{"do":"director_start","source":"origin","provider":"%s","catalog":3,"version":2,"lifetime":"%s",
				 "session":"autumn","interval":10,"warning":5,"marker":"bell","seed":431,"pool":{"private_child":7},
				 "timer_child":"private_child","rewards":{"harvested":[{"do":"rule_change","key":"settled","amount":1}]}},
				{"do":"director_publish","source":"origin","session":"autumn","visibility":0,
				 "viewers":{"pilot":"participant","late":"spectator"}}
			]})"),*Subject,*Life);
			Send(TEXT("start"),*Start,0);
			for (int32 I=1; I<=3; ++I)
			{
				const auto Tick=SQL.Send(*(TEXT("tick_")+LexToString(I)),TEXT(R"({"do":"director_advance","source":"origin",
					"session":"autumn","revision":1,"limit":3})"),Pass ? 30 : I*10);
				TestEqual(TEXT("Bounded catch-up"),Tick.Events.Num(),Pass ? (I==1 ? 3 : 0) : 1);
				// Per-call counters differ by design. The ordered event payloads must agree.
				for (const auto& Event : Tick.Events) Compare(TEXT("timer"),Json(*Event->AsObject()));
			}
			auto Guest=[&](const TCHAR* Key,const TCHAR* Actor,bool Publish,int64 Now)
			{
				FESGRequest R;
				R.Request=Key;
				R.Scope=TEXT("test_world");
				R.Issuer=Actor;
				R.Now=Now;
				R.Input=TEXT(R"({"intent":"local_warning"})");
				R.Resolve=[](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject>
				{
					return Parse(TEXT(R"({"do":"director_read","source":"origin","entry":"first"})"));
				};
				R.Disclose=[Publish](){ return Publish; };
				const auto Result=SQL.Run(R);
				Record(Key,Result);
				TestTrue(TEXT("Guest answer is terminal without host events"),Result.bTerminal && Result.Events.IsEmpty());
				return Result;
			};
			const auto Pilot=Guest(TEXT("pilot_view"),TEXT("pilot"),true,30);
			TestTrue(TEXT("Participant has only public warning and counters"),Pilot.bAccepted &&
				Pilot.Output==Json(*Parse(TEXT(R"({"source":"origin","value":"open","revision":1,"visibility":1,"live":0,"marker":"bell","due":15})"))));
			if (!Recover()) return false;
			const auto Admit=FString::Printf(TEXT(R"({"do":"director_admit","source":"origin","revision":1,"session":"autumn","contenders":{
				"zoe":{"entry":"second","subject":"%s","due":15,"costs":{"world":1},"sites":{"hidden_square":{"safe":true}}},
				"ada":{"entry":"first","subject":"%s","due":15,"fire":"fire_1","costs":{"world":1},"sites":{"hidden_square":{"safe":true}}}
			}})"),*Subject,*Subject);
			const auto First=Send(TEXT("admit"),*Admit,35);
			const auto Arrival=Parse(First.Output);
			TestTrue(TEXT("Same first gate and wait"),First.Events.Num()==1 && Int(*Arrival,TEXT("wait"))==20 &&
				Str(*Arrival,TEXT("participant"))==TEXT("ada") && Str(*Arrival,TEXT("destination"))==TEXT("hidden_square"));
			const auto Denial=Send(TEXT("full"),*Admit,35,TEXT("no_admission"));
			Send(TEXT("blocked"),TEXT(R"({"do":"director_dispatch","source":"origin","session":"autumn","entry":"first",
				"generation":1,"delivery":1,"destination":"hidden_square","safe":true,"protected":true})"),35,TEXT("unsafe_binding"));
			Send(TEXT("redirect"),TEXT(R"({"do":"director_redirect","source":"origin","session":"autumn","entry":"first",
				"generation":1,"delivery":1,"sites":{"hidden_hall":{"safe":true}}})"),35);
			Send(TEXT("dispatch"),TEXT(R"({"do":"director_dispatch","source":"origin","session":"autumn","entry":"first",
				"generation":1,"delivery":2,"destination":"hidden_hall","safe":true})"),35);
			if (!Recover()) return false;
			const auto Late=Guest(TEXT("late_view"),TEXT("late"),true,35);
			TestTrue(TEXT("Late observer only sees aggregate counters"),Late.bAccepted &&
				Late.Output==Json(*Parse(TEXT(R"({"source":"origin","value":"open","revision":1,"visibility":1,"live":0})"))));
			Send(TEXT("revoke"),TEXT(R"({"do":"director_publish","source":"origin","session":"autumn","visibility":1,"viewers":{}})"),36);
			const auto Replay=Guest(TEXT("pilot_view"),TEXT("pilot"),false,36);
			TestTrue(TEXT("Final access check strips revoked receipt"),Replay.bReplay && Replay.Output.IsEmpty() && Replay.Reason==TEXT("private"));
			const auto Fresh=Guest(TEXT("fresh"),TEXT("pilot"),true,36);
			TestTrue(TEXT("Re-evaluate current audience"),!Fresh.bAccepted && Fresh.Reason==TEXT("not_visible") && Fresh.Output.IsEmpty());
			Send(TEXT("lost_provider"),TEXT(R"({"do":"director_restore","source":"origin","previous":"autumn","session":"winter","revision":1})"),40);
			const TCHAR* Load=TEXT(R"({"do":"director_load","bucket":"world"})");
			TestEqual(TEXT("Provider loss keeps the single charge"),Int(*Parse(Send(TEXT("charge"),Load,40).Output),TEXT("used")),int64(1));
			const TCHAR* Unknown=TEXT(R"({"do":"director_reconcile","source":"origin","entry":"first","session":"winter","delivery":2,
				"generation":1,"result":"unknown","evidence":"delayed"})");
			if (!Wave) Send(TEXT("suspended"),Unknown,40,TEXT("provider_missing"));
			if (!Recover()) return false;
			const FString Returned=FString::Printf(TEXT(R"({"do":"director_restore","source":"origin","previous":"winter","session":"spring",
				"revision":2,"provider":"%s","catalog":3,"version":2})"),*Subject);
			Send(TEXT("reconnect"),*Returned,45);
			Send(TEXT("unknown"),*FString(Unknown).Replace(TEXT("winter"),TEXT("spring")),45);
			const auto Again=Send(TEXT("admit"),*Admit,45);
			const auto StillFull=Send(TEXT("full"),*Admit,45,TEXT("no_admission"));
			TestTrue(TEXT("Both earlier receipts survive provider outage"),Again.bReplay && StillFull.bReplay &&
				Again.Revision==First.Revision && Again.Output==First.Output && Again.Events.IsEmpty() && StillFull.Revision==Denial.Revision);
			const TCHAR* Found=TEXT(R"({"do":"director_reconcile","source":"origin","entry":"first","session":"spring","generation":1,
				"delivery":2,"result":"found","binding":"staged","binding_generation":8,"destination":"hidden_hall","safe":true,"evidence":"found_body"})");
			const auto Lookup=Send(TEXT("found"),Found,50);
			if (!Recover()) return false;
			TestTrue(TEXT("Replayed lookup has no second event"),Send(TEXT("found"),Found,50).bReplay);
			if (Wave)
			{
				TestTrue(TEXT("Expired wave cannot be realized"),Lookup.Events.IsEmpty() && Bool(*Parse(Lookup.Output),TEXT("cleanup_required")));
				Send(TEXT("duplicate"),Found,50);
				Send(TEXT("new_source"),TEXT(R"({"do":[{"do":"director_set_capacity","bucket":"other","capacity":1},
					{"do":"director_start","source":"other"},
					{"do":"director_reserve","source":"other","revision":1,"entry":"reuse","subject":"archer","costs":{"other":1},
					"sites":{"other_site":{"safe":true}}}]})"),50);
				const TCHAR* Reuse=TEXT(R"({"do":"director_confirm","source":"other","entry":"reuse","generation":1,"delivery":1,
					"destination":"other_site","binding":"staged","binding_generation":9,"safe":true})");
				Send(TEXT("held_actor"),Reuse,50,TEXT("stale_binding"));
				const FString Removed=TEXT(R"({"do":"director_reconcile","source":"origin","entry":"first","session":"spring","generation":1,
					"delivery":2,"result":"missing","binding":"staged","binding_generation":8,"evidence":"removal"})");
				Send(TEXT("old_binding"),*Removed.Replace(TEXT(":8"),TEXT(":7")),50,TEXT("stale_binding"));
				TestEqual(TEXT("Fence held to exact cleanup"),Int(*Parse(Send(TEXT("held"),Load,50).Output),TEXT("used")),int64(1));
				const auto Gone=Send(TEXT("gone"),*Removed,55);
				TestTrue(TEXT("Expire once and settle source"),Gone.Events.Num()==2 && Str(*Parse(Gone.Output),TEXT("outcome"))==TEXT("expired"));
				Send(TEXT("reused"),Reuse,55);
				Send(TEXT("stale_lookup"),Found,55,TEXT("stale_entry"));
			}
			else
			{
				TestTrue(TEXT("Provider realization emitted once"),Lookup.Events.Num()==1 &&
					Str(*Lookup.Events[0]->AsObject(),TEXT("event"))==TEXT("entry_realized"));
				Send(TEXT("publish"),TEXT(R"({"do":"director_publish","source":"origin","session":"spring","visibility":4,
					"viewers":{"pilot":"participant"}})"),50);
				const auto Active=Guest(TEXT("rejoined"),TEXT("pilot"),true,50);
				TestTrue(TEXT("Recovered actor visible without private site or pool"),Active.bAccepted && Active.Output==
					Json(*Parse(TEXT(R"({"source":"origin","value":"open","revision":3,"visibility":5,"live":1,"marker":"bell","due":25})"))));
				const TCHAR* Finish=TEXT(R"({"do":"director_retire","source":"origin","entry":"first","session":"spring","generation":1,
					"delivery":2,"binding":"staged","binding_generation":8,"outcome":"harvested","outcome_id":"complete"})");
				const auto Paid=Send(TEXT("pay"),Finish,55);
				if (!Recover()) return false;
				const auto Retry=Send(TEXT("recover_outcome"),Finish,55);
				TestTrue(TEXT("One durable outcome"),Retry.Output==Paid.Output && Retry.Events.IsEmpty());
			}
			TestEqual(TEXT("Capacity released exactly once"),Int(*Parse(Send(TEXT("free"),Load,55).Output),TEXT("used")),int64(0));
			TestEqual(TEXT("Wave cleanup never pays"),Int(*Parse(Send(TEXT("paid"),TEXT(R"({"do":"rule_read","key":"settled"})"),55).Output),
				TEXT("value")),Wave ? int64(0) : int64(1));
			const auto Next=FString::Printf(TEXT(R"({"do":"director_admit","source":"origin","revision":3,"session":"spring","contenders":{
				"ada":{"entry":"third","subject":"%s","due":15,"costs":{"world":1},"sites":{"hidden_square":{"safe":true}}},
				"zoe":{"entry":"second","subject":"%s","due":15,"costs":{"world":1},"sites":{"hidden_hall":{"safe":true,"score":1},"alternate":{"safe":true}}}
			}})"),*Subject,*Subject);
			const auto Second=Send(TEXT("refill"),*Next,65,Wave ? TEXT("stale_source") : TEXT(""));
			if (!Wave)
			{
				const auto Row=Parse(Second.Output);
				TestTrue(TEXT("Saturation preserved next turn, original wait and harvest exclusion"),
					Str(*Row,TEXT("participant"))==TEXT("zoe") && Int(*Row,TEXT("wait"))==50 &&
					Str(*Row,TEXT("destination"))==(Habitat ? TEXT("alternate") : TEXT("hidden_hall")));
			}
			TestEqual(TEXT("No omitted observations"),Index,Reference.Num());
		}
	}
	return true;
}
#endif
