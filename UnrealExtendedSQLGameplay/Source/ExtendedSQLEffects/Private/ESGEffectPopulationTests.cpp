// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectAlarm.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESQLWrites.h"
#include "Testing/ESGEffects500.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectPopulationSQL,TEXT("UnrealExtendedSQLGameplay.Effects.Population500"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectPopulationSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	return Tests::RunEffects500(T,*this,[](auto...){ });
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGExpiryParitySQL,TEXT("UnrealExtendedSQLGameplay.Effects.ExpiryParitySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGExpiryParitySQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	// Same plan on two scopes. Explicit restore:false forces ordinary evaluation
	// without changing the action or requiring an intent resolver.
	auto Run=[&](const TCHAR* Key,const TCHAR* Input,int64 Now,bool Projected)
	{
		FESGRequest R;
		R.Issuer=TEXT("scheduler");
		R.Request=Key;
		R.Now=Now;
		R.Input=Input;
		R.Scope=TEXT("timers");
		R.bTrace=true;
		auto Full=R;
		Full.Scope=TEXT("control");
		if (Str(*Parse(Input),TEXT("do"))==TEXT("effect_advance"))
		{
			auto Body=Parse(Input);
			Body->SetBoolField(TEXT("restore"),false);
			Full.Input=Json(*Body);
		}
		const auto A=T.Run(R), B=T.Run(Full);
		const auto Label=R.Request+TEXT(" ")+A.Reason+TEXT(" / ")+B.Reason;
		if (!TestTrue(Label,A.bTerminal && B.bTerminal && A.bAccepted && B.bAccepted && A.Cost.bProjected==Projected &&
			!B.Cost.bProjected && A.Revision==B.Revision && A.Output==B.Output && A.Events.Num()==B.Events.Num())) return false;
		for (int32 I=0; I<A.Events.Num(); ++I)
			if (!TestEqual(Label+TEXT(" event ")+LexToString(I),Json(*A.Events[I]->AsObject()),Json(*B.Events[I]->AsObject()))) return false;
		if (!T.Reopen()) return false;
		const auto Replay=T.Run(R);
		if (!TestTrue(Label+TEXT(" replay"),Replay.bReplay && Replay.Output==A.Output && Replay.Events.IsEmpty())) return false;

		// Each scope has a secret of its own. Include the complete owner image, including the unrelated provider,
		// idle and future values, every surviving effect and the event log.
		FESQLStatement Q;
		Q.Sql=TEXT(R"SQL(
			WITH image(scope,entry) AS (
				SELECT scope,json_array('scope',revision,clock_ms) FROM rule_scope
				UNION ALL SELECT scope,json_array('module',module,version,json_remove(body,'$.secret')) FROM rule_state
				UNION ALL SELECT scope,json_array('record',module,family,entity,body) FROM rule_record
				UNION ALL SELECT scope,json_array('event',seq,event,clock_ms,payload) FROM rule_event
				UNION ALL SELECT scope,json_array('owner',owner,generation,changes,body) FROM attribute_owner
				UNION ALL SELECT scope,json_array('value',owner,field,changes,amount,rounded,units,share,body) FROM attribute_value
				UNION ALL SELECT scope,json_array('source',owner,provider,source,sequence,body) FROM attribute_source
			)
			SELECT count(*) FROM (SELECT entry FROM image GROUP BY entry HAVING count(DISTINCT scope)<>2)
		)SQL");
		auto Audit=MakeShared<FESQLResult>();
		T.Db->Read(MoveTemp(Q),[Audit](FESQLResult Reply){ *Audit=MoveTemp(Reply); });
		T.Drain();
		return TestTrue(Label+TEXT(" durable image ")+Audit->Message,Audit->IsSuccess() && Audit->Rows.Num()==1 &&
			Audit->Rows[0][0].IntegerValue==0);
	};
	if (!Run(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"a","attributes":{"speed":{"amount":20}}},
		{"do":"attribute_add","owner":"b","attributes":{"speed":{"amount":30}}},
		{"do":"attribute_add","owner":"future","attributes":{"speed":{"amount":40}}},
		{"do":"attribute_add","owner":"idle","attributes":{"speed":{"amount":5},"reserve":{"kind":"pool","amount":99,"whole":true}}},
		{"do":"attribute_modify","owner":"idle","source":"item","parts":[{"attribute":"speed","key":"part","op":"add","amount":2}]},
		{"do":"effect_apply","owner":"a","effect":"long","origin":"future","duration_ms":5000,
		 "while_active":[{"attribute":"speed","op":"multiply","amount":0.5}]},
		{"do":"effect_apply","owner":"a","effect":"after","origin":"future","others":{"mentor":"idle"},"duration_ms":200,
		 "final_tick":"tick_first","while_active":[{"attribute":"speed","op":"add","amount":1}]},
		{"do":"effect_apply","owner":"b","effect":"early","origin":"idle","source":"future","duration_ms":100,
		 "while_active":[{"attribute":"speed","op":"add","amount":3}]},
		{"do":"effect_apply","owner":"b","effect":"before","duration_ms":200,
		 "while_active":[{"attribute":"speed","op":"multiply","amount":0.5}]},
		{"do":"effect_apply","owner":"future","effect":"unrelated","duration_ms":3000,
		 "while_active":[{"attribute":"speed","op":"add","amount":5}]}
	]})"),0,false)) return false;
	const auto Advance=TEXT(R"({"do":"effect_advance","limit":1})");
	if (!Run(TEXT("first"),Advance,250,true) || !Run(TEXT("same_instant"),Advance,250,true) ||
		!Run(TEXT("not_due"),Advance,260,true)) return false;
	// The previous idle owner is now read by a periodic program. The entire
	// execution must fall back before it can access those previously skipped rows.
	if (!Run(TEXT("periodic"),TEXT(R"({"do":"effect_apply","owner":"b","effect":"pulse","origin":"idle",
		"duration_ms":50,"period_ms":25,"on_tick":[{"attribute":"speed","amount":{"of":"origin","attribute":"speed","when":"tick"}}]})"),
		260,false)) return false;
	return Run(TEXT("tick"),Advance,285,false) && Run(TEXT("end"),Advance,310,false) &&
		Run(TEXT("rest"),TEXT(R"({"do":"effect_advance","limit":2})"),5000,true);
}
#endif
