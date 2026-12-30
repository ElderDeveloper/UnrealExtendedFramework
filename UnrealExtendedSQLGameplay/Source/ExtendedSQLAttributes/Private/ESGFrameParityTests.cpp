// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeFrameParity, "UnrealExtendedSQLGameplay.Attributes.FrameParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGAttributeFrameParity::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	FESGRequest R;
	R.Issuer=TEXT("healer");
	R.bTrace=true;
	auto Run=[&](const TCHAR* Key,const FString& Input,bool Projected,bool Accepted=true)
	{
		R.Scope=TEXT("pools"); R.Request=Key; R.Input=Input;
		auto Regular=R;
		Regular.Scope=TEXT("control");
		Regular.Resolve=[](const FJsonObject& Plan,const FJsonObject&){return Clone(Plan);};
		const auto A=DB.Run(R), B=DB.Run(Regular);
		const FString Label=FString(Key)+TEXT(" / ")+A.Reason;
		if (!TestTrue(Label,A.bAccepted==Accepted && A.bTerminal && A.bAccepted==B.bAccepted &&
			A.Reason==B.Reason && A.Step==B.Step && A.Revision==B.Revision && A.Output==B.Output &&
			A.Events.Num()==B.Events.Num() && A.Cost.bProjected==Projected && !B.Cost.bProjected)) return false;
		for (int32 I=0; I<A.Events.Num(); ++I)
			if (!TestEqual(Label+TEXT(" event"),Json(*A.Events[I]->AsObject()),Json(*B.Events[I]->AsObject()))) return false;
		return true;
	};
	if (!Run(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"wolf","attributes":{"hp":{"kind":"pool","amount":61,"maximum":97,"minimum":-3,"whole":true},"secret":{"amount":77}}},
		{"do":"attribute_add","owner":"archer","attributes":{"ammo":{"kind":"pool","whole":true,"maximum":99,"amount":48}}},
		{"do":"attribute_add","owner":"mage","attributes":{"hp":{"kind":"pool","whole":true,"maximum":70,"amount":33,"absorbed_by":"ward"},"ward":{"kind":"pool","whole":true,"maximum":10,"amount":10}}},
		{"do":"attribute_add","owner":"scholar","attributes":{"hp":{"kind":"pool","whole":true,"maximum":100,"amount":51},"half":{"formula":{"attribute":"hp","times":0.5}}}}
	]})"),false)) return false;
	const TCHAR* Paired=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"archer","generation":2,"op":"add","attribute":"ammo","amount":1,"source":"box"},
		{"do":"attribute_change","owner":"wolf","attribute":"hp","amount":-3,"owner_revision":1}]})");
	if (!Run(TEXT("pair"),Paired,true)) return false;
	if (!DB.Reopen()) return false;
	FESQLStatement Audit;
	Audit.Sql=TEXT("SELECT count(*),sum(a.payload=b.payload AND a.event=b.event AND a.clock_ms=b.clock_ms) ")
		TEXT("FROM rule_event a INNER JOIN rule_event b ON b.seq=a.seq AND b.scope='control' WHERE a.scope='pools'");
	auto Matching=MakeShared<bool>(false);
	DB.Db->Read(MoveTemp(Audit),[Matching](FESQLResult Data)
	{
		if (Data.IsSuccess() && Data.Rows.Num()==1 && Data.Rows[0].Num()==2)
			*Matching=Data.Rows[0][0].IntegerValue>=2 && Data.Rows[0][0].IntegerValue==Data.Rows[0][1].IntegerValue;
	});
	DB.Drain();
	TestTrue(TEXT("Durable event payloads match the complete evaluator byte for byte"),*Matching);
	const auto Replay=DB.Run(R);
	TestTrue(TEXT("Projection stores the ordinary receipt"),Replay.bReplay && Replay.bAccepted && Replay.Events.IsEmpty());
	auto Clash=R;
	Clash.Input=TEXT(R"({"do":"attribute_settle","steps":[]})");
	TestEqual(TEXT("Different batch cannot use the key"),DB.Run(Clash).Reason,FString(TEXT("request_conflict")));
	if (!Run(TEXT("stale"),Paired,false,false)) return false;
	if (!Run(TEXT("read_wolf"),TEXT(R"({"do":"attribute_amount","owner":"wolf","attribute":"hp"})"),false)) return false;
	if (!Run(TEXT("read_ammo"),TEXT(R"({"do":"attribute_amount","owner":"archer","attribute":"ammo"})"),false)) return false;
	if (!Run(TEXT("read_hidden"),TEXT(R"({"do":"attribute_amount","owner":"wolf","attribute":"secret"})"),false)) return false;
	auto Hit=[](const FString& Owner,const FString& Extra=FString())
	{
		return TEXT("{\"do\":\"attribute_settle\",\"steps\":[{\"do\":\"attribute_change\",\"attribute\":\"hp\",\"amount\":-1,\"owner\":\"")+Owner+TEXT("\"")+Extra+TEXT("}]}");
	};
	if (!Run(TEXT("shield"),Hit(TEXT("mage")),false)) return false;
	if (!Run(TEXT("formula"),Hit(TEXT("scholar")),false)) return false;
	if (!Run(TEXT("dependent"),TEXT(R"({"do":"attribute_amount","owner":"scholar","attribute":"half"})"),false)) return false;
	if (!Run(TEXT("invalid_op"),Hit(TEXT("wolf"),TEXT(",\"op\":17")),false,false)) return false;
	if (!Run(TEXT("unknown"),Hit(TEXT("missing")),false,false)) return false;
	if (!Run(TEXT("generation"),Hit(TEXT("wolf"),TEXT(",\"generation\":3")),false,false)) return false;
	if (!Run(TEXT("floor"),Hit(TEXT("wolf"),TEXT(",\"not_below\":57")),false)) return false;
	if (!Run(TEXT("gated"),TEXT(R"({"when":{"ask":"rule_read","key":"paid","is":1},"do":"attribute_settle",
		"steps":[{"do":"attribute_change","owner":"wolf","attribute":"hp","amount":-1}]})"),false,false)) return false;
	if (!Run(TEXT("both"),TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"wolf","attribute":"hp","amount":-1},
		{"do":"attribute_change","owner":"wolf","attribute":"hp","amount":4}]})"),false)) return false;
	if (!Run(TEXT("bound"),TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"archer","attribute":"ammo","amount":-100}]})"),false)) return false;
	R.ExpectedRevision=0;
	if (!Run(TEXT("stale_scope"),Hit(TEXT("wolf")),false,false)) return false;
	R.ExpectedRevision=-1;
	// Two projections can read the same revision. A losing compare-and-swap
	// must re-read the state before it commits the second delta.
	R.Input=Hit(TEXT("wolf"));
	TArray<FESGResult> Results;
	for (int32 I=0; I<2; ++I)
	{
		R.Request=I?TEXT("second"):TEXT("first");
		Submit(DB.Db.ToSharedRef(),R,[&](FESGResult Reply){Results.Add(MoveTemp(Reply));});
	}
	DB.Drain();
	if (!TestTrue(TEXT("Both settle"),Results.Num()==2 && Results[0].bAccepted && Results[1].bAccepted &&
		Results[0].Revision!=Results[1].Revision)) return false;
	if (!DB.Reopen()) return false;
	R.Input=TEXT(R"({"do":"attribute_amount","owner":"wolf","attribute":"hp"})");
	R.Request=TEXT("final");
	const auto Answer=Parse(DB.Run(R).Output);
	TestEqual(TEXT("No lost update across writers"),Int(*Answer,TEXT("amount")),int64(58));

	// Counted events require the complete evaluator and its event definitions.
	// The same hit can use the isolated worker again after removing the counter.
	if (!DB.Send(TEXT("count_setup"),TEXT(R"({"do":[
		{"do":"rule_register_event","type":"attribute_changed","counted":true},
		{"do":"attribute_add","owner":"target","attributes":{"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10}}}
	]})")).bAccepted) return false;
	R.Scope=TEXT("test_world");
	R.Request=TEXT("count_hit");
	R.Input=Hit(TEXT("target"));
	const auto Counted=DB.Run(R);
	if (!TestTrue(TEXT("Counted hit uses the evaluator"),Counted.bAccepted && !Counted.Cost.bProjected &&
		Counted.Events.Num()==1) || !DB.Reopen()) return false;
	const auto Total=DB.Send(TEXT("read_count"),TEXT(R"({"do":"rule_total","type":"attribute_changed",
		"version":1,"unit":"times","measure":"events","select":"all","holder":"target"})"));
	if (!Total.bAccepted || !TestEqual(TEXT("One persisted hit"),Int(*Parse(Total.Output),TEXT("value")),int64(1))) return false;
	if (!DB.Send(TEXT("stop_count"),TEXT(R"({"do":"rule_register_event","type":"attribute_changed","remove":true})")).bAccepted) return false;
	R.Request=TEXT("plain_hit");
	const auto Plain=DB.Run(R);
	TestTrue(TEXT("Uncounted hit uses the worker"),Plain.bAccepted && Plain.Cost.bProjected && Plain.Events.Num()==1 &&
		Str(*Plain.Events[0]->AsObject(),TEXT("event"))==TEXT("attribute_changed") && Int(*Parse(Plain.Output),TEXT("amount"))==6);
	return true;
}
#endif
