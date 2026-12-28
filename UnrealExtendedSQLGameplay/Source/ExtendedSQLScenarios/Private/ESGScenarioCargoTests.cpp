// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioAuthority.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "Misc/ScopeExit.h"

namespace ESG::Scenarios::Tests
{
/** A managed world in a folder of its own, for tests that save a changed copy and open it. */
struct FManagedWorld
{
	FAutomationTestBase& Test;
	FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(),TEXT("ESG-Cargo-")+FGuid::NewGuid().ToString());
	FESQLSlot Slot{Root / TEXT("private")};
	FESQLWorldPlan Plan;
	FESQLGeneration Prior;
	ESG::Tests::FSQLFixture Live;

	explicit FManagedWorld(FAutomationTestBase& InTest) : Test(InTest), Live(InTest) {}
	~FManagedWorld()
	{
		if (Live.Db) Live.Db->Close();
		IFileManager::Get().DeleteDirectory(*Root,false,true);
	}
	bool Open(ESG::Tests::FSQLFixture& Target,const FString& File)
	{
		FESQLProfile Profile;
		Profile.Id = Plan.ProfileId;
		Profile.SnapshotPath = File;
		Profile.bManagedWorld = true;
		Profile.Limits.MaxRows = 8192;
		Profile.Limits.MaxReadSteps = 600000;
		Profile.Tracked = {TEXT("rule_scope")};
		const auto Result = FESQLSession::Open(Profile,Target.Db);
		return Test.TestTrue(TEXT("Open managed snapshot ")+Result.Message,Result.IsSuccess());
	}
	bool Begin()
	{
		if (!IFileManager::Get().MakeDirectory(*Root,true)) return false;
		Plan.ProfileId = TEXT("gameplay");
		Plan.Releases = Releases();
		const auto Status = Slot.Prepare(Plan,Prior);
		return Test.TestTrue(TEXT("Prepare managed slot ")+Status.Message,Status.IsSuccess()) && Open(Live,Prior.Path);
	}
	bool Save(const FESGResult& Prepared)
	{
		FESQLSlot Target = Slot;
		if (!Test.TestTrue(TEXT("Bind abandonment"),ScenarioSaveCopy(Target,Prepared))) return false;
		auto Answer = MakeShared<TOptional<FESQLResult>>();
		Live.Db->SaveSlot(Target,{},[Answer](FESQLResult R,FESQLGeneration){ *Answer = MoveTemp(R); });
		const auto Until = FPlatformTime::Seconds()+15;
		while (!Answer->IsSet() && FPlatformTime::Seconds()<Until)
		{
			Live.Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		if (!Test.TestTrue(TEXT("Save callback received"),Answer->IsSet())) return false;
		if (!Answer->GetValue().IsSuccess()) Test.AddInfo(Answer->GetValue().Message);
		return Answer->GetValue().IsSuccess();
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioCargo,TEXT("UnrealExtendedSQLGameplay.Scenarios.PrivateAbandonment"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioCargo::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Scenarios::Tests::FManagedWorld Managed(*this);
	ESG::Tests::FSQLFixture Copy(*this);
	auto& Live = Managed.Live;
	auto& Slot = Managed.Slot;
	const auto& Prior = Managed.Prior;
	if (!Managed.Begin()) return false;
	Live.Db->WatchTable(TEXT("rule_scope"),[&Live](int64,TConstArrayView<FESQLDelta>){ ++Live.Notifications; });
	Live.Send(TEXT("first"),TEXT(R"({"do":[
		{"do":"scenario_create","run":"survey","seats":2,"home":"town","seed":22,
		 "income":[{"do":"rule_change","key":"income","amount":3}],
		 "rollover":[{"do":"rule_change","key":"day","amount":1}]},
		{"do":"scenario_join","run":"survey","participant":"pilot","roster":1}
	]})"));
	Live.Send(TEXT("second"),TEXT(R"({"do":[
		{"do":"scenario_join","run":"survey","participant":"mate","roster":2},
		{"do":"scenario_ready","run":"survey","participant":"mate","roster":3}
	]})"),0,TEXT(""),TEXT("bob"));
	Live.Send(TEXT("acquire"),TEXT(R"({"do":[
		{"do":"scenario_ready","run":"survey","participant":"pilot","roster":3},
		{"do":"scenario_start","run":"survey","roster":3},
		{"do":"scenario_lot","run":"survey","lot":"samples","asset":"ore","count":6,"participant":"pilot"},
		{"do":"scenario_move_lot","run":"survey","lot":"samples","participant":"pilot","inventory":2,"action":"split","new_lot":"take","count":2},
		{"do":"scenario_lot","run":"survey","lot":"bag","asset":"satchel","count":1,"participant":"pilot","kind":"personal","container":true},
		{"do":"scenario_lot","run":"survey","lot":"loan","asset":"lens","count":1,"participant":"pilot","kind":"borrowed","original":"museum","container":true},
		{"do":"scenario_move_lot","run":"survey","lot":"samples","participant":"pilot","inventory":5,"action":"pack","parent":"bag"},
		{"do":"scenario_move_lot","run":"survey","lot":"bag","participant":"pilot","inventory":6,"action":"pack","parent":"loan"}
	]})"));
	Live.Send(TEXT("cycle"),TEXT(R"({"do":"scenario_move_lot","run":"survey","lot":"loan","participant":"pilot",
		"inventory":7,"action":"pack","parent":"bag"})"),0,TEXT("invalid_container"));
	Live.Send(TEXT("bad_loss"),TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","life":1,
		"action":"fall","losses":["loan"]})"),0,TEXT("invalid_loss"));
	Live.Send(TEXT("rescue"),TEXT(R"({"do":[
		{"do":"scenario_lot","run":"survey","lot":"fragile","asset":"vial","count":1,"participant":"pilot"},
		{"do":"scenario_member","run":"survey","participant":"pilot","life":1,"action":"fall","losses":["fragile"],
		 "award":"fall_marker","actions":[{"do":"rule_change","key":"markers","amount":1}]},
		{"do":"scenario_move_lot","run":"survey","lot":"loan","participant":"pilot","to":"mate","inventory":9,"action":"recover"},
		{"do":"scenario_member","run":"survey","participant":"pilot","life":1,"action":"revive"},
		{"do":"scenario_member","run":"survey","participant":"pilot","life":2,"action":"fall"}
	]})"),5);
	const TCHAR* View = TEXT(R"({"do":"scenario_reveal","run":"survey","participant":"pilot","life":1})");
	const auto First = Parse(Live.Send(TEXT("fall_a"),View,5).Output);
	const auto Again = Parse(Live.Send(TEXT("seen"),View,5).Output);
	TestTrue(TEXT("Reveal records seen separately"),!Bool(*First,TEXT("seen")) && Bool(*Again,TEXT("seen")) &&
		Int(*First,TEXT("draw"))==Int(*Again,TEXT("draw")) && Arr(*First,TEXT("losses")).Num()==1);
	const auto Next = Parse(Live.Send(TEXT("fall_b"),TEXT(R"({"do":"scenario_reveal","run":"survey","participant":"pilot","life":2})"),5).Output);
	TestTrue(TEXT("New fall cannot lose recovered samples"),Int(*Next,TEXT("life"))==2 &&
		Obj(*Next,TEXT("eligible")) && !Obj(*Next,TEXT("eligible"))->HasField(TEXT("samples")));
	Live.Send(TEXT("leave"),TEXT(R"({"do":[
		{"do":"scenario_member","run":"survey","participant":"pilot","life":2,"action":"revive"},
		{"do":"scenario_member","run":"survey","participant":"pilot","life":3,"action":"extract","gate":true},
		{"do":"scenario_member","run":"survey","participant":"mate","life":1,"action":"disconnect","grace":500}
	]})"),6);
	Live.Send(TEXT("late_rescue"),TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","life":3,"action":"revive"})"),6,TEXT("stale_life"));
	const TCHAR* Make = TEXT(R"({"do":"scenario_prepare_save","run":"survey","destination":"town"})");
	const auto Stale = Live.Send(TEXT("prepare_old"),Make,6);
	Live.Send(TEXT("advance"),TEXT(R"({"do":"rule_change","key":"changed","amount":1})"),6);
	TestFalse(TEXT("Stale transform fails"),Managed.Save(Stale));
	FESQLGeneration Latest;
	TestTrue(TEXT("Failed copy keeps prior verified file"),Slot.Latest(Latest).IsSuccess() && Latest.Path==Prior.Path);
	const auto Prepared = Live.Send(TEXT("prepare_new"),Make,6);
	const auto Notifications = Live.Notifications;
	if (!TestTrue(TEXT("Publish isolated copy"),Prepared.Events.IsEmpty() && Managed.Save(Prepared) &&
		Slot.Latest(Latest).IsSuccess() && Latest.Number>Prior.Number)) return false;
	TestEqual(TEXT("No change feed from save transform"),Live.Notifications,Notifications);
	if (!Managed.Open(Copy,Latest.Path)) return false;
	auto Check = [&](ESG::Tests::FSQLFixture& DB,const TCHAR* Lot,const TCHAR* State,int64 Count)
	{
		const auto Body = FString::Printf(TEXT(R"({"do":"scenario_lot_status","run":"survey","lot":"%s"})"),Lot);
		const auto Row = Parse(DB.Send(*FString(TEXT("lot_")).Append(Lot),*Body,7).Output);
		TestTrue(FString(TEXT("Preserved disposition of "))+Lot,Str(*Row,TEXT("state"))==State && Int(*Row,TEXT("count"))==Count);
		if (FString(Lot)==TEXT("samples")) TestEqual(TEXT("Recovered through both enclosing containers"),Int(*Row,TEXT("recovered_life")),int64(1));
		if (FString(Lot)==TEXT("take")) TestEqual(TEXT("Split keeps origin"),Str(*Row,TEXT("origin")),FString(TEXT("samples")));
	};
	Check(Copy,TEXT("take"),TEXT("claimable"),2);
	Check(Copy,TEXT("samples"),TEXT("forfeited"),4);
	// The mate had recovered the bag of the pilot. It goes back to the pilot.
	Check(Copy,TEXT("bag"),TEXT("claimable"),1);
	Check(Copy,TEXT("loan"),TEXT("return_due"),1);
	Check(Copy,TEXT("fragile"),TEXT("lost"),1);
	Copy.Send(TEXT("private"),TEXT(R"({"when":[{"ask":"rule_fact","key":"income","is":0},{"ask":"rule_fact","key":"day","is":0}],
		"do":"scenario_summary","run":"survey","participant":"pilot"})"),7);
	Live.Send(TEXT("settle"),TEXT(R"({"do":"scenario_settle","run":"survey","success":true})"),7);
	Check(Live,TEXT("take"),TEXT("claimable"),2);
	Check(Live,TEXT("samples"),TEXT("claimable"),4);
	Check(Live,TEXT("bag"),TEXT("claimable"),1);
	Check(Live,TEXT("loan"),TEXT("return_due"),1);
	Live.Send(TEXT("live"),TEXT(R"({"when":[{"ask":"rule_fact","key":"income","is":3},{"ask":"rule_fact","key":"day","is":1},
		{"ask":"rule_fact","key":"markers","is":1}],"do":"scenario_summary","run":"survey","participant":"pilot"})"),7);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioSavedRounds,TEXT("UnrealExtendedSQLGameplay.Scenarios.SavedRounds"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioSavedRounds::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Scenarios::Tests::FManagedWorld Managed(*this);
	ESG::Tests::FSQLFixture Copy(*this);
	auto& Live = Managed.Live;
	if (!Managed.Begin()) return false;
	Live.Send(TEXT("start"),TEXT(R"({"do":[
		{"do":"rule_change","key":"gold","amount":50},{"do":"rule_change","key":"ticket","amount":1},{"do":"rule_change","owner":"house","key":"gold","amount":7},
		{"do":"scenario_create","run":"cup","home":"town"},{"do":"scenario_join","run":"cup","participant":"pilot","roster":1},
		{"do":"scenario_ready","run":"cup","participant":"pilot","roster":2},{"do":"scenario_start","run":"cup","roster":2},
		{"do":"scenario_open_round","run":"cup","round":"heat","asset":"gold","cutoff":100,"sponsor":7,"funding":[{"do":"rule_change","owner":"house","key":"gold","amount":-7}]},
		{"do":"scenario_stake","run":"cup","round":"heat","participant":"pilot","stake":"bet","debit":"pay","amount":10,"choice":"red","payment":[{"do":"rule_change","key":"gold","amount":-10}]},
		{"do":"scenario_create","run":"port","destination":"dock","compensation":[{"do":"rule_change","key":"sorry","amount":1}]},
		{"do":"scenario_join","run":"port","participant":"guest","roster":1,"reserve":[{"do":"rule_change","key":"ticket","amount":-1}],"release":[{"do":"rule_change","key":"ticket","amount":1}]},
		{"do":"scenario_ready","run":"port","participant":"guest","roster":2},{"do":"scenario_prepare","run":"port","roster":2,"destination":"dock","elapsed":0}
	]})"));
	// Give up one run after the other, each in its own save. The second save contains the live first run.
	const auto Read = [&](ESG::Tests::FSQLFixture& Target,const TCHAR* Key,const TCHAR* Fact) { return Int(*Parse(Target.Send(Key,*FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"),Fact),25).Output),TEXT("value")); };
	FESQLGeneration Latest;
	if (!Managed.Save(Live.Send(TEXT("give_up_cup"),TEXT(R"({"do":"scenario_prepare_save","run":"cup","destination":"town"})"),10)) || !Managed.Slot.Latest(Latest).IsSuccess() || !Managed.Open(Copy,Latest.Path)) return false;
	const auto Bet = Parse(Copy.Send(TEXT("bet"),TEXT(R"({"do":"scenario_claim_status","stake":"bet"})"),20).Output);
	TestTrue(TEXT("The stake comes back in the copy"),Str(*Bet,TEXT("state"))==TEXT("refund_due") && Int(*Bet,TEXT("claim"))==10);
	Copy.Send(TEXT("claim"),TEXT(R"({"do":"scenario_claim","stake":"bet","asset":"gold","amount":10,"payment":[{"do":"rule_change","key":"gold","amount":10}]})"),20);
	TestEqual(TEXT("All of the money again"),Read(Copy,TEXT("purse"),TEXT("gold")),int64(50));
	Copy.Send(TEXT("sponsor"),TEXT(R"({"do":"scenario_refund_sponsor","run":"cup","round":"heat","refund_funding":[{"do":"rule_change","owner":"house","key":"gold","amount":7}]})"),25);
	Copy.Send(TEXT("twice"),TEXT(R"({"do":"scenario_refund_sponsor","run":"cup","round":"heat","refund_funding":[{"do":"rule_change","owner":"house","key":"gold","amount":7}]})"),25,TEXT("claim_unavailable"));
	const auto Ended = Parse(Copy.Send(TEXT("view"),TEXT(R"({"do":"scenario_run_view","run":"cup"})"),25).Output);
	TestEqual(TEXT("The run is over in the copy"),Str(*Ended,TEXT("state")),FString(TEXT("closed")));
	Copy.Db->Close();
	Copy.Db.Reset();
	const auto Going = Parse(Live.Send(TEXT("going"),TEXT(R"({"do":"scenario_run_view","run":"cup"})"),25).Output);
	TestEqual(TEXT("The live run goes on"),Str(*Going,TEXT("state")),FString(TEXT("active")));
	// Nobody had arrived yet. The first wake of the copy gives the seat back and compensates once.
	if (!Managed.Save(Live.Send(TEXT("give_up_port"),TEXT(R"({"do":"scenario_prepare_save","run":"port"})"),25)) || !Managed.Slot.Latest(Latest).IsSuccess() || !Managed.Open(Copy,Latest.Path)) return false;
	TestEqual(TEXT("Still reserved in the file"),Read(Copy,TEXT("before"),TEXT("ticket")),int64(0));
	Copy.Send(TEXT("wake"),TEXT(R"({"do":"scenario_recover"})"),25);
	TestTrue(TEXT("Ticket and compensation"),Read(Copy,TEXT("after"),TEXT("ticket"))==1 && Read(Copy,TEXT("sorry"),TEXT("sorry"))==1);
	Copy.Send(TEXT("again"),TEXT(R"({"do":"scenario_recover"})"),25);
	TestEqual(TEXT("Only once"),Read(Copy,TEXT("sorry_again"),TEXT("sorry")),int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioSavedVictory,TEXT("UnrealExtendedSQLGameplay.Scenarios.SavedVictory"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioSavedVictory::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Scenarios::Tests::FManagedWorld Managed(*this);
	ESG::Tests::FSQLFixture Copy(*this);
	auto& Live = Managed.Live;
	if (!Managed.Begin()) return false;
	// A world of many evenings. The copy may not look at all of its records.
	for (int32 Page = 0; Page < 16; ++Page)
	{
		FString Steps;
		for (int32 I = 0; I < 64; ++I) Steps += FString::Printf(TEXT("%s{\"do\":\"scenario_define\",\"definition\":\"mission_%d_%d\",\"revision\":0}"),I ? TEXT(",") : TEXT(""),Page,I);
		Live.Send(*FString::Printf(TEXT("history_%d"),Page),*(TEXT("{\"do\":[")+Steps+TEXT("]}")));
	}
	FString Cargo;
	for (int32 I = 0; I < 40; ++I) Cargo += FString::Printf(TEXT(",{\"do\":\"scenario_lot\",\"run\":\"dive\",\"lot\":\"pearl_%d\",\"asset\":\"pearl\",\"count\":3,\"participant\":\"pilot\"}"),I);
	Live.Send(TEXT("dive"),*(FString(TEXT(R"({"do":[
		{"do":"scenario_create","run":"dive","home":"town","first":"reef","phases":{"reef":{"branches":{"chest":1},"edges":[{"id":"found","end":"success"}]}},
		 "admission":[{"do":"rule_change","key":"lens","amount":1}],"cleanup":[{"do":"rule_change","key":"lens","amount":-1}],"income":[{"do":"rule_change","key":"gold","amount":3}]},
		{"do":"scenario_join","run":"dive","participant":"pilot","roster":1},{"do":"scenario_ready","run":"dive","participant":"pilot","roster":2},{"do":"scenario_start","run":"dive","roster":2})"))+Cargo+TEXT("]}")));
	Live.Send(TEXT("found"),TEXT(R"({"do":"scenario_evidence","run":"dive","fork":"reef","branch":"chest","attempt":1,"cause":1,"success":true})"),10);
	FESQLGeneration Latest;
	if (!TestTrue(TEXT("The copy fits into the budget of a slot"),Managed.Save(Live.Send(TEXT("copy"),TEXT(R"({"do":"scenario_prepare_save","run":"dive","destination":"town"})"),10))) ||
		!Managed.Slot.Latest(Latest).IsSuccess() || !Managed.Open(Copy,Latest.Path)) return false;
	int64 Clock = 20;
	const auto Read = [&](const TCHAR* Key,const TCHAR* Fact) { return Int(*Parse(Copy.Send(Key,*FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"),Fact),Clock).Output),TEXT("value"),-1); };
	const auto Result = Parse(Copy.Send(TEXT("result"),TEXT(R"({"do":"scenario_summary","run":"dive","participant":"pilot"})"),20).Output);
	TestTrue(TEXT("The victory is in the save"),Bool(*Result,TEXT("success")) && Str(*Result,TEXT("state"))==TEXT("extracted"));
	const auto Goods = Parse(Copy.Send(TEXT("goods"),TEXT(R"({"do":"scenario_runs_view"})"),20).Output);
	TestTrue(TEXT("So are the pearls"),Obj(*Goods,TEXT("lots")) && Obj(*Goods,TEXT("lots"))->Values.Num()==40);
	TestTrue(TEXT("Steps have not run yet"),Read(TEXT("lens_before"),TEXT("lens"))==1 && Read(TEXT("gold_before"),TEXT("gold"))==0);
	Copy.Send(TEXT("wake"),TEXT(R"({"do":"scenario_recover"})"),20,TEXT(""),TEXT("host"));
	Clock = 5000;
	Copy.Send(TEXT("again"),TEXT(R"({"do":"scenario_recover"})"),Clock,TEXT(""),TEXT("host"));
	TestTrue(TEXT("The first wake returns the lens and pays once"),Read(TEXT("lens_after"),TEXT("lens"))==0 && Read(TEXT("gold_after"),TEXT("gold"))==3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioSettlement,TEXT("UnrealExtendedSQLGameplay.Scenarios.VoyageSettlement"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioSettlement::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!TestTrue(TEXT("Optional Director integration"),Enable(TEXT("director"))) || !SQL.Open()) return false;
	SQL.Send(TEXT("begin"),TEXT(R"({"do":[
		{"do":"rule_calendar","clock":"days","period":10,"to":0},
		{"do":"director_set_capacity","bucket":"land","capacity":1},
		{"do":"director_start","source":"wave","lifetime":"transient","session":"voyage"},
		{"do":"director_reserve","source":"wave","session":"voyage","revision":1,"entry":"survivor","subject":"guard","costs":{"land":1},"sites":{"gate":{"safe":true}}},
		{"do":"director_confirm","source":"wave","session":"voyage","entry":"survivor","delivery":1,"generation":1,"binding":"pawn","destination":"gate","safe":true},
		{"do":"scenario_create","run":"voyage","seats":2,"home":"town","exit":{"forks":["find","record"],"credit":true,"required":3},
		 "cleanup":[{"do":"director_stop","source":"wave","session":"voyage","revision":1},
			{"do":"director_transfer","source":"wave","session":"voyage","entry":"survivor","delivery":1,"generation":1,
			 "receiver":"cleanup","accepted":true,"costs":{"land":1}}],
		 "income":[{"do":"rule_change","key":"gold","amount":4},{"do":"rule_change","key":"gold","amount":-1}],
		 "rollover":[{"do":"rule_calendar","clock":"days","revision":1,"from":0,"to":10}]},
		{"do":"scenario_join","run":"voyage","participant":"pilot","roster":1}
	]})"));
	SQL.Send(TEXT("crew"),TEXT(R"({"do":[
		{"do":"scenario_join","run":"voyage","participant":"mate","roster":2},
		{"do":"scenario_ready","run":"voyage","participant":"mate","roster":3}
	]})"),0,TEXT(""),TEXT("bob"));
	SQL.Send(TEXT("launch"),TEXT(R"({"do":[
		{"do":"scenario_ready","run":"voyage","participant":"pilot","roster":3},
		{"do":"scenario_start","run":"voyage","roster":3},
		{"do":"scenario_lot","run":"voyage","participant":"pilot","lot":"badge","asset":"badge","count":1,"kind":"permanent"},
		{"do":"scenario_lot","run":"voyage","participant":"pilot","lot":"tool","asset":"scanner","count":1,"kind":"temporary"},
		{"do":"scenario_fork","run":"voyage","fork":"find","branches":{"task":1}},
		{"do":"scenario_evidence","run":"voyage","fork":"find","branch":"task","attempt":1,"cause":1,"success":true},
		{"do":"scenario_fork","run":"voyage","fork":"record","branches":{"task":1}}
	]})"));
	const TCHAR* Preview = TEXT(R"({"do":"scenario_can_extract","run":"voyage","participant":"pilot","life":1,"gate":true})");
	const auto Earlier = Parse(SQL.Send(TEXT("preview"),Preview).Output);
	TestTrue(TEXT("Exit alone insufficient"),Int(*Earlier,TEXT("completed"))==2 && !Bool(*Earlier,TEXT("value")));
	SQL.Send(TEXT("finish"),TEXT(R"({"do":"scenario_evidence","run":"voyage","fork":"record","branch":"task","attempt":1,"cause":2,"success":true})"));
	const auto Later = Parse(SQL.Send(TEXT("complete"),Preview).Output);
	TestTrue(TEXT("Exit itself qualifies"),Int(*Later,TEXT("completed"))==3 && Bool(*Later,TEXT("value")));
	const FString Leave = TEXT(R"({"do":"scenario_member","run":"voyage","participant":"pilot","life":1,"action":"extract",
		"gate":true,"roster":3,"inventory":3,"objectives":5})");
	SQL.Send(TEXT("stale"),*Leave.Replace(TEXT("5"),TEXT("4")),0,TEXT("stale_exit"));
	SQL.Send(TEXT("sealed"),*Leave.Replace(TEXT("true"),TEXT("false")),0,TEXT("transition_denied"));
	SQL.Send(TEXT("exit"),*Leave);
	SQL.Send(TEXT("left"),TEXT(R"({"do":"scenario_member","run":"voyage","participant":"mate","life":1,"action":"disconnect"})"));
	const TCHAR* Settle = TEXT(R"({"do":"scenario_settle","run":"voyage","success":true,"gate":true})");
	SQL.Send(TEXT("blocked"),Settle,1,TEXT("transfer_denied"));
	SQL.Send(TEXT("receiver"),TEXT(R"({"do":"director_start","source":"cleanup"})"),1);
	const auto Done = SQL.Send(TEXT("settle"),Settle,1);
	auto Index = [&](const TCHAR* Name){ return Done.Events.IndexOfByPredicate([&](const auto& E){ return Str(*E->AsObject(),TEXT("event"))==Name; }); };
	TestTrue(TEXT("Survivors and income before day rollover"),Index(TEXT("entry_transferred"))>=0 &&
		Index(TEXT("entry_transferred"))<Index(TEXT("fact_changed")) && Index(TEXT("fact_changed"))<Index(TEXT("day_started")) &&
		Index(TEXT("day_started"))<Index(TEXT("scenario_settled")));
	if (!SQL.Reopen()) return false;
	TestTrue(TEXT("Economic settlement is terminal"),SQL.Send(TEXT("settle"),Settle,2).bReplay);
	SQL.Send(TEXT("verify"),TEXT(R"({"when":[{"ask":"rule_fact","key":"gold","is":3},
		{"ask":"director_read","entry":"survivor","field":"source","is":"cleanup"},
		{"ask":"scenario_lot_status","run":"voyage","lot":"badge","field":"state","is":"retained"},
		{"ask":"scenario_lot_status","run":"voyage","lot":"tool","field":"state","is":"revoked"}],
		"do":"scenario_summary","run":"voyage","participant":"pilot"})"),2);
	const auto Summary = Parse(SQL.Send(TEXT("view"),TEXT(R"({"do":"scenario_summary","run":"voyage","participant":"mate"})"),2,TEXT(""),TEXT("bob")).Output);
	TestTrue(TEXT("Absent guest owns pending recovery"),Obj(*Summary,TEXT("travel")) && Bool(*Obj(*Summary,TEXT("travel")),TEXT("recovery")));
	const TCHAR* Home = TEXT(R"({"do":"scenario_return","run":"voyage","participant":"mate","destination":"town",
		"actions":[{"do":"rule_change","key":"arrivals","amount":1}]})");
	SQL.Send(TEXT("blocked_return"),*FString(Home).Replace(TEXT("\"amount\":1"),TEXT("\"amount\":-1")),2,TEXT("insufficient"),TEXT("bob"));
	SQL.Send(TEXT("home"),Home,2,TEXT(""),TEXT("bob"));
	if (!SQL.Reopen()) return false;
	TestTrue(TEXT("One arrival after reconnect"),SQL.Send(TEXT("home"),Home,3,TEXT(""),TEXT("bob")).bReplay);
	SQL.Send(TEXT("new_request"),Home,3,TEXT("stale_arrival"),TEXT("bob"));
	TestEqual(TEXT("One recovery"),Int(*Parse(SQL.Send(TEXT("arrivals"),TEXT(R"({"do":"rule_read","key":"arrivals"})"),3,TEXT(""),TEXT("bob")).Output),TEXT("value")),int64(1));
	TestEqual(TEXT("One calendar advance"),Int(*Parse(SQL.Send(TEXT("days"),TEXT(R"({"do":"rule_count","event":"day_started"})"),3).Output),TEXT("count")),int64(1));
	return true;
}
#endif
