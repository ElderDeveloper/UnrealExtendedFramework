// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectAlarm.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESQLWrites.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectPopulationSQL,TEXT("UnrealExtendedSQLGameplay.Effects.Population500"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectPopulationSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	// Keep the standard 30,000-step write limit. The fixture's larger read
	// profile admits all owners plus the complete retained event horizon.
	// Use the same read ceiling as the multiplayer stress host. Log the
	// complete worker time separately, including preparation and writes.
	T.Profile.Limits.ReadTimeoutMs = 500;
	if (!T.Open()) return false;
	if (!T.Send(TEXT("programs"),TEXT(R"({"do":[
		{"do":"effect_define","effect":"frost","duration_ms":3000,"labels":["slowed"],
		 "while_active":[{"attribute":"speed","op":"multiply","amount":0.5}]},
		{"do":"effect_define","effect":"terrain","duration_ms":60000,"labels":["slowed"],
		 "while_active":[{"attribute":"speed","op":"multiply","amount":0.5}]}
	]})")).bAccepted) return false;
	auto Populate = [&](int32 Phase,int32 Count,int64 Now,bool bIdle)
	{
		const int32 Size=bIdle ? 60 : 25;
		for (int32 Start=0; Start<Count; Start+=Size)
		{
			TArray<FString> Jobs;
			for (int32 I=Start; I<FMath::Min(Start+Size,Count); ++I)
			{
				const auto Owner=FString::Printf(TEXT("%s_%d"),bIdle ? TEXT("idle") : TEXT("unit"),I);
				if (!Phase || bIdle)
					Jobs.Add(FString::Printf(TEXT(R"({"do":"attribute_add","owner":"%s","attributes":{"speed":{"amount":10},"private":{"amount":777}}})"),*Owner));
				if (!bIdle)
					Jobs.Add(FString::Printf(TEXT(R"({"do":"effect_apply","owner":"%s","effect":"%s","origin":"%s"})"),
						*Owner,I<60 ? TEXT("frost") : TEXT("terrain"),*Owner));
			}
			const auto Input=FString::Printf(TEXT(R"({"do":[%s]})"),*FString::Join(Jobs,TEXT(",")));
			const auto Key=FString::Printf(TEXT("populate_%d_%d_%d"),Phase,int32(bIdle),Start);
			if (!T.Send(*Key,*Input,Now).bAccepted) return false;
		}
		return true;
	};

	struct FCut { int64 Rows=0, Bytes=0; };
	auto Inspect=[&](int32 Extra,bool bAfter,FCut& Cut)
	{
		FESQLStatement Q;
		// Count the full-snapshot rows and JSON payload bytes (excluding typed
		// columns, table/index overhead, keys and separately stored receipts).
		Q.Sql=TEXT(R"SQL(
			WITH image(module,family,body) AS (
				SELECT module,family,body FROM rule_record WHERE scope='test_world'
				UNION ALL SELECT module,'',body FROM rule_state WHERE scope='test_world'
				UNION ALL SELECT 'event','',payload FROM rule_event WHERE scope='test_world'
				UNION ALL SELECT 'scope','','' FROM rule_scope WHERE scope='test_world'
				UNION ALL SELECT 'fact','','' FROM rule_fact WHERE scope='test_world'
				UNION ALL SELECT 'attributes','owners',body FROM attribute_owner WHERE scope='test_world'
				UNION ALL SELECT 'attributes','values',body FROM attribute_value WHERE scope='test_world'
				UNION ALL SELECT 'attributes','sources',body FROM attribute_source WHERE scope='test_world'
			)
			SELECT count(*),sum(octet_length(body)),
				sum(module='effects' AND family='live'),
				(SELECT count(*) FROM attribute_owner o
					JOIN attribute_value p ON p.scope=o.scope AND p.owner=o.owner AND p.field='private'
					JOIN attribute_value s ON s.scope=o.scope AND s.owner=o.owner AND s.field='speed'
					WHERE o.scope='test_world' AND p.amount=777 AND s.amount=CASE
						WHEN o.owner LIKE 'idle_%' OR (:after=1 AND CAST(substr(o.owner,6) AS INTEGER)<60)
						THEN 10 ELSE 5 END),
				sum(module='attributes' AND family='owners')
			FROM image
		)SQL");
		Q.Parameters.Add(TEXT("after"),FESQLValue::Integer(bAfter ? 1 : 0));
		auto Reply=MakeShared<FESQLResult>();
		T.Db->Read(MoveTemp(Q),[Reply](FESQLResult Result){ *Reply=MoveTemp(Result); });
		T.Drain();
		if (!TestTrue(TEXT("Inspect durable population ") + Reply->Message,Reply->IsSuccess() && Reply->Rows.Num()==1)) return false;
		const auto& Counts=Reply->Rows[0];
		Cut.Rows=Counts[0].IntegerValue;
		Cut.Bytes=Counts[1].IntegerValue;
		return TestTrue(TEXT("Correct population, resolved speeds and private field on every owner"),
			Counts[2].IntegerValue==(bAfter ? 440 : 500) && Counts[3].IntegerValue==500+Extra && Counts[4].IntegerValue==500+Extra);
	};

	for (int32 Phase=0; Phase<2; ++Phase)
	{
		const int32 Extra=Phase*300;
		const int64 StartMs=Phase*3300;
		if (!Populate(Phase,Phase ? 60 : 500,StartMs,false)) return false;
		if (Extra && !Populate(Phase,Extra,StartMs,true)) return false;
		if (!T.Reopen()) return false;
		FCut Before, After;
		if (!Inspect(Extra,false,Before)) return false;
		auto Alarm=FESGEffectAlarm::Start(T.Db.ToSharedRef(),TEXT("test_world"),TEXT("scheduler"));
		if (!TestTrue(TEXT("Restore population alarm"),Alarm.IsValid())) return false;
		T.Drain();
		const int64 Due=Alarm->NextDue();
		if (!TestEqual(TEXT("Earliest restored deadline"),Due,StartMs+3000)) return false;
		FESGRequest Wake;
		Wake.Scope=TEXT("test_world");
		Wake.Issuer=TEXT("scheduler");
		Wake.Request=FString::Printf(TEXT("wave_%d"),Phase);
		Wake.Input=TEXT(R"({"do":"effect_advance","limit":8})");
		Wake.bTrace=true;
		Wake.Now=StartMs+3300;
		Wake.bPreview=true;
		const auto Control=T.Run(Wake);
		if (!TestTrue(TEXT("Unprojected control"),Control.bAccepted && !Control.bTerminal && !Control.Cost.bProjected)) return false;
		Wake.bPreview=false;
		T.Db->SetProfiling(true);
		const auto Idle=T.Db->GetTraceSample().Completed;
		for (int32 Frame=0; Frame<60; ++Frame) T.Db->Update();
		TestTrue(TEXT("No idle frame submissions"),T.Db->GetTraceSample().Completed==Idle && !T.Db->NumPending());
		Alarm->Stop();

		auto Result=MakeShared<FESGResult>();
		int64 Completed=Idle;
		const int32 Notifications=T.Notifications;
		const double Started=FPlatformTime::Seconds();
		Submit(T.Db.ToSharedRef(),Wake,[Result](FESGResult Response){ *Result=MoveTemp(Response); });
		double Caller=(FPlatformTime::Seconds()-Started)*1e6, Worker=0, Publish=0;
		while (T.Db->NumPending() && FPlatformTime::Seconds()-Started<8.)
		{
			T.Db->Update();
			const auto Sample=T.Db->GetTraceSample();
			if (Sample.Completed!=Completed)
			{
				Worker+=Sample.LastWorkerUs;
				Caller+=Sample.LastCallbackUs;
				Publish+=Sample.LastPublishUs;
				Completed=Sample.Completed;
			}
			if (T.Db->NumPending()) FPlatformProcess::SleepNoStats(.0001f);
		}
		if (!TestTrue(TEXT("Durable simultaneous expiry ") + Result->Reason, Result->bAccepted && Result->bTerminal)) return false;
		TestTrue(TEXT("Expiry prepared on the SQL worker"),Result->Cost.bProjected);
		TestEqual(TEXT("Control output"),Result->Output,Control.Output);
		TestEqual(TEXT("Control revision"),Result->Revision,Control.Revision);
		TSet<FString> Ended;
		for (const auto& Event : Result->Events)
		{
			const auto& Row=*Event->AsObject();
			if (Str(Row,TEXT("event"))!=TEXT("effect_ended")) continue;
			TestEqual(TEXT("Logical due preserved"),Int(Row,TEXT("due")),Due);
			Ended.Add(Str(Row,TEXT("owner")));
		}
		TestTrue(TEXT("Every expiring owner served in one batch"),Ended.Num()==60 && Result->Events.Num()==120 &&
			T.Notifications-Notifications==1 && Int(*Parse(Result->Output),TEXT("next"))==60000);
		for (int32 I=0; I<60; ++I) TestTrue(TEXT("Owner settled"),Ended.Contains(FString::Printf(TEXT("unit_%d"),I)));
		if (!T.Reopen() || !Inspect(Extra,true,After)) return false;
		const auto Replay=T.Run(Wake);
		TestTrue(TEXT("One stored decision, no second end"),Replay.bReplay && Replay.Events.IsEmpty());
		AddInfo(FString::Printf(TEXT("Effects500 idle=%d expired=%d age_ms=%lld snapshot_rows=%lld payload_before=%lld payload_after=%lld read_steps=%lld write_steps=%lld bound_bytes=%lld sql_callbacks=%lld worker_us=%.1f submit_and_callbacks_us=%.1f publish_us=%.1f latency_ms=%.3f projection_us=%.1f"),
			Extra,Ended.Num(),Wake.Now-Due,Before.Rows,Before.Bytes,After.Bytes,Result->Cost.ReadSteps,Result->Cost.WriteSteps,
			Result->Cost.BoundBytes,Completed-Idle,Worker,Caller,Publish,Result->Cost.ElapsedMs,Result->Cost.ProjectionUs));
	}
	return true;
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

		// Include the complete owner image, including the unrelated provider,
		// idle and future values, every surviving effect and the event log.
		FESQLStatement Q;
		Q.Sql=TEXT(R"SQL(
			WITH image(scope,entry) AS (
				SELECT scope,json_array('scope',revision,clock_ms) FROM rule_scope
				UNION ALL SELECT scope,json_array('module',module,version,body) FROM rule_state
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
