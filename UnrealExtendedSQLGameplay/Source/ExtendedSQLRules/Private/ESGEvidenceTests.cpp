// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEvidenceSQL, "UnrealExtendedSQLGameplay.Rules.LifetimeTotalsSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGEvidenceSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture World(*this);
	if (!World.Open()) return false;
	const TCHAR* Def=TEXT(R"({"do":"rule_register_event","type":"delivery","version":1,"producer":"rules","credit":"roster","unit":"pieces","subject_kind":"item","fields":{"shop":"id","paid":"boolean"}})");
	const TCHAR* Four=TEXT(R"({"do":"rule_note","type":"delivery","version":1,"occurrence":"invoice","ordinal":0,"quantity":4,"delta":4,"subject":"ore","roster":["bob","alice","bob"],"payload":{"paid":true,"shop":"west"}})");
	const TCHAR* One=TEXT(R"({"do":"rule_note","type":"delivery","version":1,"occurrence":"invoice","ordinal":1,"quantity":1,"delta":-1,"subject":"ore","roster":["bob"],"payload":{"shop":"east","paid":false}})");
	const TCHAR* Empty=TEXT(R"({"do":"rule_note","type":"delivery","version":1,"occurrence":"refund","ordinal":0,"quantity":6,"delta":-6,"roster":["alice"],"payload":{"shop":"east","paid":false}})");
	World.Send(TEXT("register"),Def);
	World.Send(TEXT("spoof_raw"),TEXT(R"({"do":"rule_emit","event":"rule_noted"})"),0,TEXT("event_not_owned"));
	World.Send(TEXT("zero"),*FString(Four).Replace(TEXT("\"quantity\":4"),TEXT("\"quantity\":0")),0,TEXT("invalid_evidence"));
	World.Send(TEXT("feature"),*FString(Def).Replace(TEXT("delivery"),TEXT("won")).Replace(TEXT("\"producer\":\"rules\""),TEXT("\"producer\":\"loot\"")));
	World.Send(TEXT("not_owner"),*FString(Four).Replace(TEXT("delivery"),TEXT("won")),0,TEXT("event_not_owned"));
	World.Send(TEXT("again"),Def,0,TEXT("event_type_exists"));
	World.Send(TEXT("field"),*FString(Four).Replace(TEXT("true"),TEXT("1")),0,TEXT("invalid_evidence"));
	const FString Batch=FString::Printf(TEXT(R"({"do":[%s,%s,{"when":{"ask":"rule_total","type":"delivery","version":1,"measure":"quantity","select":"one","subject":"ore","unit":"pieces","through":2,"is":5},"then":[{"do":"rule_read","key":"ok"}],"else":[{"do":"rule_change","key":"must_fail","amount":-1}]}]})"),Four,One);
	auto Answer=World.Send(TEXT("invoice"),*Batch);
	if (!TestEqual(TEXT("Two new occurrences"),Answer.Events.Num(),2)) return false;
	TestEqual(TEXT("Actor is not credited again via the roster"),Arr(*Answer.Events[0]->AsObject(),TEXT("roster")).Num(),2);
	TestTrue(TEXT("Receipt replay"),World.Send(TEXT("invoice"),*Batch).bReplay);
	Answer=World.Send(TEXT("retry"),Four);
	TestTrue(TEXT("Business key replay"),Answer.Events.IsEmpty() && Bool(*Parse(Answer.Output),TEXT("duplicate")));
	World.Send(TEXT("actor_changed"),Four,0,TEXT("occurrence_conflict"),TEXT("bob"));
	World.Send(TEXT("mismatch"),*FString(Four).Replace(TEXT("west"),TEXT("east")),0,TEXT("occurrence_conflict"));
	const FString Rejected=FString::Printf(TEXT(R"({"do":[%s,{"do":"rule_change","key":"gold","amount":-1}]})"),Empty);
	World.Send(TEXT("abort"),*Rejected,0,TEXT("insufficient"));
	TestEqual(TEXT("Rollback also releases the occurrence"),World.Send(TEXT("refund"),Empty).Events.Num(),1);
	auto Read=[&](const TCHAR* Key,const TCHAR* Holder,const TCHAR* Measure,const TCHAR* Selection,int64 Expected)
	{
		const auto Input=FString::Printf(TEXT(R"({"do":"rule_total","type":"delivery","version":1,"unit":"pieces","measure":"%s","holder":"%s",%s})"),Measure,Holder,Selection);
		const auto Total=World.Send(Key,*Input);
		TestEqual(Key,Int(*Parse(Total.Output),TEXT("value"),MIN_int64),Expected);
		return Input;
	};
	const auto All=Read(TEXT("quantity"),TEXT("alice"),TEXT("quantity"),TEXT(R"("select":"all")"),11);
	Read(TEXT("count"),TEXT("alice"),TEXT("events"),TEXT(R"("select":"all")"),3);
	Read(TEXT("one"),TEXT("alice"),TEXT("signed"),TEXT(R"("select":"one","subject":"ore")"),3);
	Read(TEXT("none"),TEXT("alice"),TEXT("signed"),TEXT(R"("select":"none")"),-6);
	Read(TEXT("all"),TEXT("alice"),TEXT("signed"),TEXT(R"("select":"all")"),-3);
	Read(TEXT("bob"),TEXT("bob"),TEXT("events"),TEXT(R"("select":"all","through":3)"),2);
	World.Send(TEXT("old"),*All.Replace(TEXT("\"select\":"),TEXT("\"through\":2,\"select\":")),0,TEXT("coverage_unavailable"));
	World.Send(TEXT("unit"),*All.Replace(TEXT("pieces"),TEXT("weight")),0,TEXT("coverage_unavailable"));
	FESGRequest Guest;
	Guest.Scope=TEXT("test_world");
	Guest.Request=TEXT("guest");
	Guest.Issuer=TEXT("bob");
	Guest.Input=All;
	Guest.Resolve=[](const FJsonObject& Args,const FJsonObject&){ return Clone(Args); };
	TestEqual(TEXT("Cross-holder total refused"),World.Run(Guest).Reason,FString(TEXT("private")));
	Guest.Input=Four;
	Guest.Request=TEXT("spoof");
	TestEqual(TEXT("Controller cannot manufacture evidence"),World.Run(Guest).Reason,FString(TEXT("host_only")));

	FString Churn=TEXT("{\"do\":[");
	for (int32 I=0; I<180; ++I)
	{
		if (I) Churn+=TEXT(",");
		Churn+=TEXT(R"({"do":"rule_emit","event":"noise"})");
	}
	Churn+=TEXT("]}");
	for (int32 I=0; I<3; ++I)
		if (!World.Send(*FString::Printf(TEXT("trim_%d"),I),*Churn).bAccepted) return false;
	if (!World.Reopen()) return false;
	World.Send(TEXT("gap"),TEXT(R"({"do":"rule_count","event":"rule_noted","after":0})"),0,TEXT("history_unavailable"));
	Answer=World.Send(TEXT("late"),One);
	TestTrue(TEXT("Deduplication outlives event retention"),Answer.Events.IsEmpty() && Bool(*Parse(Answer.Output),TEXT("duplicate")));
	Read(TEXT("durable"),TEXT("bob"),TEXT("quantity"),TEXT(R"("select":"all","through":543)"),5);
	World.Send(TEXT("late_type"),*FString(Def).Replace(TEXT("delivery"),TEXT("pickup")));
	World.Send(TEXT("no_backfill"),*All.Replace(TEXT("delivery"),TEXT("pickup")),0,TEXT("coverage_unavailable"));
	auto Late=All.Replace(TEXT("delivery"),TEXT("pickup")).Replace(TEXT("\"select\":"),TEXT("\"from_seq\":543,\"select\":"));
	TestEqual(TEXT("Coverage starts at registration"),Int(*Parse(World.Send(TEXT("new_window"),*Late).Output),TEXT("from_seq")),int64(543));
	World.Send(TEXT("bad_version"),*All.Replace(TEXT("\"version\":1"),TEXT("\"version\":2")),0,TEXT("coverage_unavailable"));
	const FString Overflow=FString(Four).Replace(TEXT("invoice"),TEXT("too_many")).Replace(TEXT("\"quantity\":4"),TEXT("\"quantity\":9007199254740991"));
	World.Send(TEXT("overflow"),*Overflow,0,TEXT("total_overflow"));
	Read(TEXT("unchanged"),TEXT("bob"),TEXT("quantity"),TEXT(R"("select":"all")"),5);
	FESQLStatement Query;
	Query.Sql=TEXT("SELECT (SELECT count(*) FROM rule_receipt WHERE scope='test_world' AND issuer='~evidence'),")
		TEXT("(SELECT count(*) FROM rule_record WHERE scope='test_world' AND module='rules' AND family='occurrences')");
	auto Indexed=MakeShared<bool>(false);
	World.Db->Read(MoveTemp(Query),[Indexed](FESQLResult Data)
	{
		if (Data.IsSuccess() && Data.Rows.Num()==1 && Data.Rows[0].Num()==2)
			*Indexed=Data.Rows[0][0].IntegerValue==3 && Data.Rows[0][1].IntegerValue==0;
	});
	World.Drain();
	TestTrue(TEXT("Old occurrences stay out of normal snapshots"),*Indexed);
	// They are kept until the host lets them go.
	int64 Removed = -1;
	for (const int64 Through : {int64(0),int64(1000)})
	{
		ForgetReceipts(World.Db.ToSharedRef(),TEXT("test_world"),Occurrences,Through,100,[&](FESQLResult Result) { Removed = Result.IsSuccess() ? Result.Changes : -1; });
		World.Drain();
		TestEqual(TEXT("Forgotten marks"),Removed,Through ? int64(3) : int64(0));
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGPendingEventCursor,"UnrealExtendedSQLGameplay.Rules.PendingCursorSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGPendingEventCursor::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture World(*this);
	if (!World.Open()) return false;
	const auto* Check=TEXT(R"({"do":"rule_count","event":"visit","after":1})");
	const auto* First=TEXT(R"({"do":"rule_count","event":"visit","filter":{"seq":1}})");
	const auto Pending=World.Send(TEXT("head"),*FString::Printf(TEXT(R"({"do":[
		{"do":"rule_emit","event":"visit"},{"do":"rule_emit","event":"visit"},%s]})"),Check));
	TestEqual(TEXT("Skip pending event one"),Int(*Parse(Pending.Output),TEXT("count")),int64(1));
	const auto Visible=World.Send(TEXT("third"),TEXT(R"({"do":[
		{"do":"rule_emit","event":"visit"},{"do":"rule_count","event":"visit","filter":{"seq":3}}]})"));
	TestEqual(TEXT("Pending filter sees final sequence"),Int(*Parse(Visible.Output),TEXT("count")),int64(1));
	if (!World.Reopen()) return false;
	TestEqual(TEXT("Reopened past first"),Int(*Parse(World.Send(TEXT("read"),Check).Output),TEXT("count")),int64(2));
	TestEqual(TEXT("First still selectable"),Int(*Parse(World.Send(TEXT("first"),First).Output),TEXT("count")),int64(1));
	World.Send(TEXT("type"),TEXT(R"({"do":"rule_register_event","type":"vote","version":1,"producer":"rules",
		"credit":"actor","unit":"ballots","subject_kind":"item","fields":{"ask":"text","do":"integer"}})"));
	const FString Body=TEXT(R"({"do":"rule_define","name":"custom_vote","version":1,"params":{"choice":"int"},
		"actions":[{"do":"rule_note","type":"vote","version":1,"occurrence":"cast","ordinal":0,"quantity":1,
		"delta":1,"payload":{"ask":"ballot","do":"$choice"}}]})");
	World.Send(TEXT("typo"),*Body.Replace(TEXT("$choice"),TEXT("$unknown")),0,TEXT("invalid_dependency"));
	World.Send(TEXT("valid"),*Body);
	const auto Vote=World.Send(TEXT("ballot"),TEXT(R"({"do":"custom_vote","version":1,"choice":4})"));
	if (!TestEqual(TEXT("One typed event"),Vote.Events.Num(),1)) return false;
	const auto* Payload=Obj(*Vote.Events[0]->AsObject(),TEXT("payload"));
	TestTrue(TEXT("Field names are not executable"),Payload && Int(*Payload,TEXT("do"))==4 && Str(*Payload,TEXT("ask"))==TEXT("ballot"));
	return true;
}
#endif
