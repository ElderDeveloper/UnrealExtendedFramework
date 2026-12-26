// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESQLWrites.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeFrame,"UnrealExtendedSQLGameplay.Attributes.Frame300",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGAttributeFrame::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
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
			if (!TestTrue(TEXT("complete snapshot preview"),Full.bAccepted)) return false;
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
				if (Last==Before) ReadUs=Sample.LastWorkerUs;
				Worker += Sample.LastWorkerUs;
				Caller += Sample.LastCallbackUs;
				Publish += Sample.LastPublishUs;
				Last=Sample.Completed;
			}
			if (T.Db->NumPending()) FPlatformProcess::SleepNoStats(.0001f);
		}
		if (!TestTrue(TEXT("one SQL read and one atomic batch ") + Reply->Reason,Reply->bAccepted && Reply->Events.Num()==100 && Last==Before+2)) return false;
		if (Full.bAccepted)
		{
			TestTrue(TEXT("same output and revision, smaller projected batch"),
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
		TestTrue(TEXT("Worker projection prepared the frame"),Reply->Cost.bProjected);
		AddInfo(FString::Printf(TEXT("Frame300 frame=%d read=%lld write=%lld bytes=%lld worker_us=%.1f callbacks_and_submit_us=%.1f publish_us=%.1f latency_ms=%.3f read_us=%.1f projection_us=%.1f write_us=%.1f"),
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
	TestEqual(TEXT("every owner retains the correct public amount and private value"),*Count,int64(300));
	const auto Replay=T.Run(R);
	TestTrue(TEXT("Lost reply across restart"),Replay.bAccepted && Replay.bReplay && Replay.Events.IsEmpty() &&
		Int(*Parse(Replay.Output),TEXT("amount"))==97);
	auto Last = T.Send(TEXT("health"),TEXT(R"({"do":"attribute_amount","owner":"wolf_299","attribute":"health"})"));
	TestEqual(TEXT("three persisted hits"),Int(*Parse(Last.Output),TEXT("amount")),int64(97));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTypedFrameParity,"UnrealExtendedSQLGameplay.Attributes.FrameParitySQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTypedFrameParity::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope=TEXT("test_world");
	R.Issuer=TEXT("alice");
	R.bTrace=true;
	// Compare two independent committed histories, including event metadata.
	// A resolver forces the ordinary full-snapshot evaluation.
	auto Control=[&]()
	{
		FESGRequest Copy=R;
		Copy.Scope=TEXT("control");
		Copy.Resolve=[](const FJsonObject& Input,const FJsonObject&){return Clone(Input);};
		return T.Run(Copy);
	};
	R.Request=TEXT("seed");
	R.Input=TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alpha","attributes":{
			"health":{"kind":"pool","amount":8,"minimum":-5,"maximum":20,"whole":true},"armour":{"amount":10}}},
		{"do":"attribute_add","owner":"beta","attributes":{
			"mana":{"kind":"pool","amount":7,"maximum":18,"whole":true}}},
		{"do":"attribute_modify","owner":"alpha","source":"charm","parts":[
			{"attribute":"armour","op":"add","amount":3,"layer":0,"key":"bonus"}]}
	]})");
	if (!TestTrue(TEXT("Two identical scopes"),T.Run(R).bAccepted && Control().bAccepted)) return false;
	R.Request=TEXT("first");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"beta","attribute":"mana","op":"add","source":"rest","amount":1,"generation":2,"owner_revision":1},
		{"do":"attribute_change","owner":"alpha","attribute":"health","amount":-3,"generation":1,"owner_revision":2}
	]})");
	auto Same=[&](bool Projected,int32 Events)
	{
		const auto Full=Control(), Reply=T.Run(R);
		if (!TestTrue(R.Request+TEXT(" ")+Reply.Reason+TEXT(" ")+Full.Reason,Full.bAccepted && Reply.bAccepted &&
			!Full.Cost.bProjected && Reply.Cost.bProjected==Projected && Reply.Output==Full.Output &&
			Reply.Revision==Full.Revision && Reply.Events.Num()==Events && Full.Events.Num()==Events)) return false;
		for (int32 I=0; I<Events; ++I)
			if (!TestEqual(TEXT("Same ordered event"),Json(*Reply.Events[I]->AsObject()),Json(*Full.Events[I]->AsObject()))) return false;
		return true;
	};
	if (!Same(true,2) || !T.Reopen()) return false;
	const auto Replayed=T.Run(R), Expected=Control();
	if (!TestTrue(TEXT("Same canonical receipt after reopen"),Replayed.bReplay && Expected.bReplay &&
		Replayed.bAccepted && Replayed.Output==Expected.Output && Replayed.Events.IsEmpty() && Replayed.Revision==Expected.Revision)) return false;
	auto Value=Parse(Replayed.Output);
	TestTrue(TEXT("Independent generation, revision and field counter"),Int(*Value,TEXT("generation"))==1 &&
		Int(*Value,TEXT("owner_revision"))==3 && Int(*Value,TEXT("changes"))==3 && Int(*Value,TEXT("amount"))==5 &&
		FMath::Abs(Num(*Value,TEXT("share"))-.4)<1.e-12);
	R.Input.ReplaceInline(TEXT("rest"),TEXT("other"));
	TestEqual(TEXT("A changed source conflicts"),T.Run(R).Reason,FString(TEXT("request_conflict")));
	R.Request=TEXT("stale");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"beta","attribute":"mana","amount":1},
		{"do":"attribute_change","owner":"alpha","attribute":"health","amount":-2,"owner_revision":2}
	]})");
	const auto Stale=T.Run(R);
	TestTrue(TEXT("A late stale step pays nothing"),Stale.bTerminal && !Stale.bAccepted && !Stale.Cost.bProjected &&
		Stale.Reason==TEXT("stale_attribute") && Stale.Events.IsEmpty());
	R.Request=TEXT("ordered");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"beta","attribute":"mana","amount":1,"owner_revision":2},
		{"do":"attribute_change","owner":"beta","attribute":"mana","amount":2,"owner_revision":3}
	]})");
	if (!Same(false,2)) return false;
	R.Request=TEXT("floor");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"alpha","attribute":"health","amount":-10}
	]})");
	if (!Same(false,2) || !T.Reopen()) return false;
	const auto Armour=TEXT(R"({"do":"attribute_amount","owner":"alpha","attribute":"armour"})");
	const auto Bare=TEXT(R"({"do":"attribute_amount","owner":"alpha","attribute":"armour","exclude_sources":["charm"]})");
	auto CheckValue=[&](const TCHAR* Key,const TCHAR* Query,int64 Amount)
	{
		R.Request=Key;
		R.Input=Query;
		const auto Result=T.Run(R), Full=Control();
		return TestTrue(R.Request,Result.bAccepted && Full.bAccepted && Result.Output==Full.Output &&
			Result.Revision==Full.Revision && Int(*Parse(Result.Output),TEXT("amount"))==Amount);
	};
	if (!CheckValue(TEXT("armour"),Armour,13) || !CheckValue(TEXT("bare"),Bare,10)) return false;

	// The common metadata branch is only a shortcut for the field definition.
	// Never inherit another owner's readership or a rejected first definition.
	R.Request=TEXT("siblings");
	R.Input=TEXT(R"({"do":[
		{"do":"attribute_add","owner":"plain","attributes":{"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10}}},
		{"do":"attribute_add","owner":"peer","attributes":{"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10}}},
		{"do":"attribute_add","owner":"reader","attributes":{"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10},
			"echo":{"formula":{"attribute":"hp"}}}},
		{"do":"attribute_add","owner":"first_shield","attributes":{
			"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10,"absorbed_by":"ward"},"ward":{"kind":"pool","whole":true,"amount":1}}},
		{"do":"attribute_add","owner":"second_shield","attributes":{
			"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10,"absorbed_by":"ward"},"ward":{"kind":"pool","whole":true,"amount":1}}},
		{"do":"attribute_add","owner":"wide","attributes":{
			"hp":{"kind":"pool","whole":true,"amount":2147483647,"minimum":-2147483648,"maximum":2147483647}}}
	]})");
	if (!Same(false,0)) return false;
	R.Request=TEXT("shared");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"plain","attribute":"hp","amount":-1},
		{"do":"attribute_change","owner":"peer","attribute":"hp","amount":-1}]})");
	if (!Same(true,2)) return false;
	R.Request=TEXT("readers");
	R.Input.ReplaceInline(TEXT("peer"),TEXT("reader"));
	if (!Same(false,2)) return false;
	if (!CheckValue(TEXT("echo"),TEXT(R"({"do":"attribute_amount","owner":"reader","attribute":"echo"})"),7)) return false;
	R.Request=TEXT("two_shields");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"first_shield","attribute":"hp","amount":-1},
		{"do":"attribute_change","owner":"second_shield","attribute":"hp","amount":-1}]})");
	if (!Same(false,4)) return false;
	R.Now=4294967297LL;
	R.Request=TEXT("wide_span");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"wide","attribute":"hp","amount":-2147483648,"op":"add","source":"impact"}]})");
	if (!Same(true,1) || !T.Reopen()) return false;
	const auto Last=T.Run(R);
	TestTrue(TEXT("Signed minimum delta and unsigned span survive replay"),Last.bReplay && Last.bAccepted &&
		Int(*Parse(Last.Output),TEXT("amount"))==-1 && FMath::IsNearlyEqual(Num(*Parse(Last.Output),TEXT("share")),
			2147483647.0/4294967295.0,1.e-12));
	return true;
}
#endif
