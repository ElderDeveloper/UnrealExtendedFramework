// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"
#include "ESQLWrites.h"

// Identical workload for native automation and the disposable packaged probe.
namespace ESG::Tests
{
template<typename FFixture, typename FChecks, typename FSample>
bool RunFrame300(FFixture& T, FChecks& Checks, FSample Record)
{
	T.Profile.Limits.MaxReadSteps=600000;
	T.Profile.Limits.MaxCommandSteps=150000;
	if (!T.Open()) return false;
	for (int32 Batch=0; Batch<3; ++Batch)
	{
		FString Seed = TEXT(R"({"do":[)");
		for (int32 I=0; I<100; ++I)
		{
			if (I) Seed += TEXT(",");
			Seed += FString::Printf(TEXT(R"({"do":"attribute_add","owner":"wolf_%d","attributes":{"health":{"kind":"pool","whole":true,"amount":100,"maximum":100},"private":{"amount":777}}})"),100*Batch+I);
		}
		Seed += TEXT("]}");
		if (!T.Send(*FString::Printf(TEXT("seed_%d"),Batch),*Seed).bAccepted) return false;
	}

	FESGRequest R;
	R.Scope=TEXT("test_world");
	R.Issuer=TEXT("alice");
	R.bTrace=true;
	T.Db->SetProfiling(true);
	for (int32 Frame=0; Frame<9; ++Frame)
	{
		R.Request = FString::Printf(TEXT("hits_%d"),Frame);
		R.Input = TEXT(R"({"do":"attribute_settle","steps":[)");
		for (int32 I=0; I<100; ++I)
		{
			if (I) R.Input += TEXT(",");
			R.Input += FString::Printf(TEXT(R"({"do":"attribute_change","owner":"wolf_%d","attribute":"health","amount":-1})"),(I*3+Frame)%300);
		}
		R.Input += TEXT("]}");
		FESGResult Full;
		if (Frame==0 || Frame==7)
		{
			// Host resolution forces the complete snapshot. Preview includes the same
			// constraints and write budget while preserving the original scope.
			FESGRequest Control=R;
			Control.Resolve=[](const FJsonObject& Input,const FJsonObject&){ return Clone(Input); };
			Control.bPreview=true;
			Full=T.Run(Control);
			if (!Checks.TestTrue(TEXT("complete snapshot preview"),Full.bAccepted)) return false;
		}
		auto Reply = MakeShared<FESGResult>();
		const auto Before=T.Db->GetTraceSample().Completed;
		const double Start = FPlatformTime::Seconds();
		Submit(T.Db.ToSharedRef(),R,[Reply](FESGResult Result){ *Reply=MoveTemp(Result); });
		double Caller=(FPlatformTime::Seconds()-Start)*1e6, Worker=0, Publish=0, ReadUs=0;
		int64 Last=Before;
		while (T.Db->NumPending() && FPlatformTime::Seconds()-Start<8.)
		{
			T.Db->Update();
			const auto Sample=T.Db->GetTraceSample();
			if (Sample.Completed!=Last)
			{
				// The worker now reads, prepares and commits in one request.
				// The read span is a breakdown only. Charge the entire worker time.
				if (Last==Before) ReadUs=Sample.LastProjectionReadUs;
				Worker += Sample.LastWorkerUs;
				Caller += Sample.LastCallbackUs;
				Publish += Sample.LastPublishUs;
				Last=Sample.Completed;
			}
			if (T.Db->NumPending()) FPlatformProcess::SleepNoStats(.0001f);
		}
		// -ESGVerifyImages reads every commit back, so only an ordinary run can count the round trips.
		static const bool bVerify=FParse::Param(FCommandLine::Get(),TEXT("ESGVerifyImages"));
		if (!Checks.TestTrue(TEXT("one SQL read and one atomic batch ") + Reply->Reason,
			Reply->bAccepted && Reply->Events.Num()==100 && Reply->Cost.Reads==1 &&
			Reply->Cost.ReadSteps>0 && Reply->Cost.WriteSteps>0 &&
			(bVerify || (Last==Before+1 && ReadUs>0 && Worker>ReadUs)))) return false;
		if (Full.bAccepted)
		{
			Checks.TestTrue(TEXT("same output and revision, smaller projected batch"),
				Reply->Output==Full.Output && Reply->Revision==Full.Revision &&
				Reply->Cost.bProjected && Reply->Cost.Statements<=Full.Cost.Statements &&
				Reply->Cost.BoundBytes<Full.Cost.BoundBytes && Reply->Events.Num()==100);
		}
		for (int32 I=0; I<100; ++I)
		{
			const auto& Hit=*Reply->Events[I]->AsObject();
			if (Str(Hit,TEXT("owner"))!=FString::Printf(TEXT("wolf_%d"),(I*3+Frame)%300) ||
				Int(Hit,TEXT("after"))!=99-Frame/3 || Hit.HasField(TEXT("private"))) return false;
		}
		Checks.TestTrue(TEXT("Worker projection prepared the frame"),Reply->Cost.bProjected);
		Record(Frame,Last-Before,Worker,Caller,Publish,ReadUs,Reply->Cost);
		Checks.AddInfo(FString::Printf(TEXT("Frame300 frame=%d read=%lld write=%lld bytes=%lld worker_us=%.1f callbacks_and_submit_us=%.1f publish_us=%.1f latency_ms=%.3f read_us=%.1f projection_us=%.1f write_us=%.1f"),
			Frame,Reply->Cost.ReadSteps,Reply->Cost.WriteSteps,Reply->Cost.BoundBytes,Worker,Caller,Publish,Reply->Cost.ElapsedMs,
			ReadUs-Reply->Cost.ProjectionUs,Reply->Cost.ProjectionUs,Worker-ReadUs));
	}
	if (!T.Reopen()) return false;
	FESQLStatement Q;
	Q.Sql=TEXT("SELECT count(*) FROM attribute_owner a ")
		TEXT("JOIN attribute_value h ON h.scope=a.scope AND h.owner=a.owner AND h.field='health' ")
		TEXT("JOIN attribute_value p ON p.scope=a.scope AND p.owner=a.owner AND p.field='private' ")
		TEXT("WHERE a.scope='test_world' AND a.changes=4 AND h.changes=4 AND h.amount=97 ")
		TEXT("AND h.rounded=97 AND h.units=97 AND abs(h.share-0.97)<1e-12 AND p.amount=777 AND p.changes=1 ")
		TEXT("AND p.units IS NULL AND p.share IS NULL AND json_type(h.body,'$.amount') IS NULL ")
		TEXT("AND json_type(a.body,'$.attributes.health') IS NULL");
	auto Count = MakeShared<int64>(-1);
	T.Db->Read(MoveTemp(Q),[Count](FESQLResult Data)
	{
		if (Data.IsSuccess() && Data.Rows.Num()==1) *Count=Data.Rows[0][0].IntegerValue;
	});
	T.Drain();
	Checks.TestEqual(TEXT("every owner retains the correct public amount and private value"),*Count,int64(300));
	const auto Replay=T.Run(R);
	Checks.TestTrue(TEXT("Lost reply across restart"),Replay.bAccepted && Replay.bReplay && Replay.Events.IsEmpty() &&
		Int(*Parse(Replay.Output),TEXT("amount"))==97);
	auto Last = T.Send(TEXT("health"),TEXT(R"({"do":"attribute_amount","owner":"wolf_299","attribute":"health"})"));
	Checks.TestEqual(TEXT("three persisted hits"),Int(*Parse(Last.Output),TEXT("amount")),int64(97));
	return true;
}
}
