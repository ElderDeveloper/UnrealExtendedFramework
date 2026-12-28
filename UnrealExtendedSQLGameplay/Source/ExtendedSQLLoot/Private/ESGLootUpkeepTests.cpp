// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootTestKit.h"
#include "ESGSQLFixture.h"
#include "ESGAlarm.h"
#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootManyDrops, "UnrealExtendedSQLGameplay.Loot.ManyDropsStaySmall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootManyDrops::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	FString Entries;
	for (int32 I=0; I<12; ++I)
		Entries += FString::Printf(TEXT(R"(%s{"id":"item_%d","chance":%s,"actions":[{"do":"rule_change","key":"got_%d","amount":1}]})"),I ? TEXT(",") : TEXT(""),I,I%3 ? TEXT("0.2") : TEXT("1"),I);
	T.Execute(TEXT(R"({"do":"loot_define","table":"chest","entries":[)") + Entries + TEXT("]}"));
	// A horde. Nothing of an ordinary drop has to stay.
	for (int32 I=0; I<60; ++I)
	{
		FString Steps;
		for (int32 J=0; J<4; ++J) Steps += FString::Printf(TEXT(R"(%s{"do":"loot_roll","table":"chest","roll":"kill_%d_%d","keep":"none"})"),J ? TEXT(",") : TEXT(""),I,J);
		T.Execute(TEXT(R"({"do":[)") + Steps + TEXT("]}"));
	}
	TestEqual(TEXT("No receipts"),T.Rows(TEXT("rolls")),0);
	TestEqual(TEXT("No counts"),T.Rows(TEXT("counters")),0);
	TestEqual(TEXT("Everything was paid"),T.Fact(TEXT("got_0")),int64(240));
	// A chest keeps a receipt, not its draws.
	T.Execute(TEXT(R"({"do":"loot_roll","table":"chest","roll":"ordinary","seed":42})"));
	const auto* Row = T.Row(TEXT("rolls"),TEXT("ordinary"));
	if (!TestNotNull(TEXT("Receipt"),Row)) return false;
	TestTrue(TEXT("Less than a kilobyte and a half"),ESG::Json(*Row).Len() < 1536 && !Row->HasField(TEXT("trace")) && !Row->HasField(TEXT("options")));
	T.Execute(TEXT(R"({"do":"loot_open","roll":"ordinary"})"));
	TestTrue(TEXT("It still tells what was in it"),ESG::Arr(*T.Result,TEXT("options")).Num() >= 4 && ESG::Int(*T.Result,TEXT("draws")) == 8);
	T.Execute(TEXT(R"({"do":"loot_roll","table":"chest","roll":"studied","seed":42,"keep":"all"})"));
	TestTrue(TEXT("The host can keep all of it"),T.Row(TEXT("rolls"),TEXT("studied"))->HasField(TEXT("trace")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootRetentionTest, "UnrealExtendedSQLGameplay.Loot.OldRecordsLeave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootRetentionTest::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	const TCHAR* Coin = TEXT(R"("entries":[{"id":"coin","chance":1,"actions":[{"do":"rule_change","key":"coin","amount":1}]}]})");
	T.Execute(TEXT(R"({"do":"loot_source","source":"box","players":["alice"]})"),10);
	T.Execute(FString(TEXT(R"({"do":"loot_roll","roll":"old","source":"box","generation":1,)")) + Coin,10);
	T.Execute(FString(TEXT(R"({"do":"loot_roll","roll":"waits","defer":true,)")) + Coin,10);
	T.Execute(FString(TEXT(R"({"do":"loot_roll","roll":"later",)")) + Coin,500);
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"unique","entries":[{"id":"crown","chance":1,"scope":"world","most_times":1,"actions":[{"do":"rule_change","key":"crown","amount":1}]}]})"),10);
	T.Execute(TEXT(R"({"do":"loot_roll","roll":"unlucky","entries":[{"id":"egg","chance":1e-7,"help_after":5,"actions":[{"do":"rule_change","key":"egg","amount":1}]}]})"),10);
	T.Execute(TEXT(R"({"do":"rule_prune","before":400,"feature":"loot"})"),1000);
	TestTrue(TEXT("Finished rolls leave"),!T.Row(TEXT("rolls"),TEXT("old")) && !T.Row(TEXT("rolls"),TEXT("unique")) && !T.Row(TEXT("rolls"),TEXT("unlucky")));
	TestTrue(TEXT("Open and recent ones stay"),T.Row(TEXT("rolls"),TEXT("waits")) && T.Row(TEXT("rolls"),TEXT("later")));
	TestTrue(TEXT("Limits and misses stay"),T.Row(TEXT("counters"),TEXT("world/crown")) && T.Row(TEXT("counters"),TEXT("alice/egg")));
	// The chest remembers that this player has opened it, although the receipt is gone.
	T.Execute(FString(TEXT(R"({"do":"loot_roll","roll":"twice","source":"box","generation":1,)")) + Coin,1001);
	TestEqual(TEXT("No second reward"),ESG::Str(*T.Result,TEXT("status")),FString(TEXT("closed")));
	TestEqual(TEXT("Two coins, one of them later"),T.Fact(TEXT("coin"),1001),int64(2));
	T.Execute(TEXT(R"({"do":"loot_view","source":"box"})"),1001);
	TestEqual(TEXT("The player sees the same"),ESG::Str(*T.Result,TEXT("status")),FString(TEXT("closed")));
	// The chest is removed from the world. Its name may come back later with a new generation.
	T.Execute(TEXT(R"({"do":"loot_close_source","source":"box"})"),1100);
	T.Execute(FString(TEXT(R"({"do":"loot_roll","roll":"late","source":"box","generation":1,)")) + Coin,1101,TEXT("alice"),TEXT("denied"));
	T.Execute(TEXT(R"({"do":"loot_source","source":"box","players":["alice"]})"),1102);
	TestEqual(TEXT("Never the same generation"),ESG::Int(*T.Result,TEXT("generation")),int64(2));
	T.Execute(TEXT(R"({"do":"loot_close_source","source":"box"})"),1103);
	T.Execute(TEXT(R"({"do":"loot_cancel","roll":"waits"})"),1104);
	T.Execute(TEXT(R"({"do":"rule_prune","before":2000,"feature":"loot"})"),3000);
	TestEqual(TEXT("No roll is left"),T.Rows(TEXT("rolls")),0);
	TestEqual(TEXT("No chest is left"),T.Rows(TEXT("sources")),0);
	// A run is over. Its counts go at once, one with an open offer waits.
	T.Execute(TEXT(R"({"do":[{"do":"loot_roll","roll":"r1","holder":"run_9","entries":[{"id":"a","chance":1e-7,"help_after":5,"actions":[{"do":"rule_change","key":"a","amount":1}]}]},
		{"do":"loot_roll","roll":"r2","holder":"run_9","choose":1,"entries":[{"id":"b","chance":1,"most_times":2,"actions":[{"do":"rule_change","key":"b","amount":1}]}]}]})"),3001);
	T.Execute(TEXT(R"({"do":"loot_forget","scope":"run_9"})"),3002);
	TestTrue(TEXT("One leaves, one is held"),ESG::Int(*T.Result,TEXT("count")) == 1 && ESG::Int(*T.Result,TEXT("kept")) == 1);
	T.Execute(TEXT(R"({"do":[{"do":"loot_cancel","roll":"r2"},{"do":"loot_forget","scope":"run_9"}]})"),3003);
	TestTrue(TEXT("Nothing of the run remains"),!T.Row(TEXT("counters"),TEXT("run_9/a")) && !T.Row(TEXT("counters"),TEXT("run_9/b")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootAlarmTest, "UnrealExtendedSQLGameplay.Loot.OffersEndByThemselves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootAlarmTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const TCHAR* Egg = TEXT(R"("choose":1,"entries":[{"id":"egg","chance":1,"scope":"world","most_times":9,"actions":[{"do":"rule_change","key":"egg","amount":1}]}]})");
	for (int32 I=0; I<5; ++I)
		DB.Send(*FString::Printf(TEXT("open_%d"),I),*(FString::Printf(TEXT(R"({"do":"loot_roll","roll":"o%d","ends_at":%d,)"),I,1000+I*10) + Egg));
	DB.Send(TEXT("forever"),*(FString(TEXT(R"({"do":"loot_roll","roll":"open","scopes":{},)")) + Egg));
	DB.Send(TEXT("daily"),TEXT(R"({"do":"loot_source","source":"larder","players":["alice"],"restock_every":2000})"));
	DB.Send(TEXT("larder"),TEXT(R"({"do":"loot_roll","roll":"ham","source":"larder","generation":1,"defer":true,"entries":[{"id":"ham","chance":1,"actions":[{"do":"rule_change","key":"ham","amount":1}]}]})"));
	if (!DB.Reopen()) return false;
	const auto Alarm = FESGAlarm::Start(DB.Db.ToSharedRef(),TEXT("test_world"));
	if (!TestTrue(TEXT("Alarm"),Alarm.IsValid())) return false;
	auto Until = [&](int64 Now, TFunctionRef<bool()> Done)
	{
		DB.Db->SetWorldTimeUs(Now*1000);
		const double End = FPlatformTime::Seconds() + 8;
		while (!Done() && FPlatformTime::Seconds() < End) { DB.Db->Update(); FPlatformProcess::SleepNoStats(.001f); }
		return Done();
	};
	TestTrue(TEXT("The first deadline is known"),Until(10,[&]{ return Alarm->NextDue() == 1000; }));
	TestTrue(TEXT("Two offers end in time"),Until(1015,[&]{ return Alarm->NextDue() == 1020; }));
	TestTrue(TEXT("Then the chest fills again"),Until(1500,[&]{ return Alarm->NextDue() == 2000; }));
	TestTrue(TEXT("After a long pause once, and in its rhythm"),Until(9100,[&]{ return Alarm->NextDue() == 10000; }));
	Alarm->Stop();
	const auto Counter = Parse(DB.Send(TEXT("count"),TEXT(R"({"do":"loot_times","group":"egg","scope":"world"})"),9101).Output);
	TestEqual(TEXT("Only the offer without a deadline holds an egg"),Int(*Counter,TEXT("reserved")),int64(1));
	const auto Ham = Parse(DB.Send(TEXT("ham"),TEXT(R"({"do":"loot_view","source":"larder"})"),9101).Output);
	TestTrue(TEXT("The larder is ready in its second generation"),Str(*Ham,TEXT("status")) == TEXT("ready") && Int(*Ham,TEXT("generation")) == 2);
	const auto Settled = Parse(DB.Send(TEXT("idle"),TEXT(R"({"do":"loot_wake"})"),9102).Output);
	TestTrue(TEXT("Nothing is left to do"),Int(*Settled,TEXT("count")) == 0 && Int(*Settled,TEXT("next")) == 10000);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootOpeningTest, "UnrealExtendedSQLGameplay.Loot.OpeningRepairsHolds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootOpeningTest::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	// An offer of an earlier release: one shared counter beside the option, and an action that no longer exists.
	T.State = ESG::Parse(TEXT(R"({"loot":{
		"rolls":{
			"old":{"roll":"old","owner":"alice","status":"open","revision":1,"choose":1,"options":[
				{"option":"option_1","entry":"egg","counter":"world/egg","pity":"party/egg","generation":1,"pity_generation":1,"guarantee":true,"hold":1,"count":1,"value":0,
				 "actions":[{"do":"rule_change","key":"egg","amount":1}]}]},
			"lost":{"roll":"lost","owner":"alice","status":"open","revision":1,"choose":1,"options":[
				{"option":"option_1","entry":"orb","counter":"alice/orb","pity":"alice/orb","generation":1,"pity_generation":1,"guarantee":false,"hold":1,"count":1,"value":0,
				 "actions":[{"do":"removed_action"}]}]}},
		"counters":{"world/egg":{"generation":1,"revision":3,"reserved":4,"issued":2,"maximum":6,"limit_by":"awards"},
			"party/egg":{"generation":1,"revision":3,"misses":3,"due":1,"pending":1,"open":1},
			"alice/orb":{"generation":1,"revision":1,"reserved":1,"limit_by":"awards"},"alice/junk":{}}}})"));
	const auto Before = T.State;
	bool bMore = true;
	for (int32 Page=0; bMore && Page<10; ++Page)
	{
		T.Execute(TEXT(R"({"do":"rule_open","session":"evening","limit":1})"));
		bMore = ESG::Bool(*T.Result,TEXT("more"));
	}
	TestFalse(TEXT("The world is open"),bMore);
	TestEqual(TEXT("One egg is really held"),T.Count(TEXT("reserved"),TEXT("egg"),TEXT("world")),int64(1));
	TestEqual(TEXT("Nothing else has changed"),T.Count(TEXT("issued"),TEXT("egg"),TEXT("world")),int64(2));
	TestFalse(TEXT("The empty row is gone"),T.Row(TEXT("counters"),TEXT("alice/junk")) != nullptr);
	TestEqual(TEXT("The reward without an action waits for the host"),ESG::Str(*T.Row(TEXT("rolls"),TEXT("lost")),TEXT("status")),FString(TEXT("quarantined")));
	T.Execute(TEXT(R"({"do":"loot_choose","roll":"old","revision":1,"picked":["option_1"]})"));
	TestEqual(TEXT("The old offer pays"),T.Fact(TEXT("egg")),int64(1));
	TestTrue(TEXT("and spends its guarantee"),T.Count(TEXT("misses"),TEXT("egg"),TEXT("party")) == 0 && T.Count(TEXT("pending"),TEXT("egg"),TEXT("party")) == 0);
	T.Execute(TEXT(R"({"do":"loot_cancel","roll":"lost"})"));
	TestEqual(TEXT("The host can end the other one"),T.Count(TEXT("reserved"),TEXT("orb")),int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootBeforeOpening, "UnrealExtendedSQLGameplay.Loot.PlayedBeforeTheOpening",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootBeforeOpening::RunTest(const FString&)
{
	// A world of the earlier release with an open offer. The host plays on and opens it only later.
	ESGLootTests::FKit T(*this);
	T.State = ESG::Parse(TEXT(R"({"loot":{
		"catalog":{"nest":{"do":"loot_define","table":"nest","entries":[
			{"id":"straw","weight":1,"actions":[{"do":"rule_change","key":"straw","amount":1}]},
			{"id":"pearl","chance":1e-7,"help_after":2,"actions":[{"do":"rule_change","key":"pearl","amount":1}]}]}},
		"rolls":{"o1":{"roll":"o1","owner":"alice","status":"open","revision":1,"choose":1,"options":[{"option":"option_1","entry":"pearl","count":1,"value":0,"counter":"alice/pearl","generation":1,"hold":1,
			"pity":"alice/pearl","pity_generation":1,"guarantee":true,"actions":[{"do":"rule_change","key":"pearl","amount":1}]}]}},
		"counters":{"alice/pearl":{"generation":1,"revision":4,"misses":2,"issued":3,"reserved":1,"pending":1,"due":1,"limit_by":"awards"},"timeline":{"order":1}}}})"));
	const TCHAR* Pearl = TEXT(R"({"do":"loot_times","table":"nest","group":"pearl"})");
	T.Execute(TEXT(R"({"do":"loot_roll","table":"nest","roll":"n1","seed":42})"),10);
	TestTrue(TEXT("The table goes on from the earlier count"),T.Read(Pearl,TEXT("issued"),10) == 4 && T.Read(Pearl,TEXT("misses"),10) == 0);
	T.Execute(TEXT(R"({"do":"rule_open","session":"evening"})"),100);
	TestTrue(TEXT("Nothing is counted twice, and the offer holds its place"),
		T.Read(Pearl,TEXT("issued"),100) == 4 && T.Read(Pearl,TEXT("misses"),100) == 0 && T.Read(Pearl,TEXT("reserved"),100) == 1 && T.Read(Pearl,TEXT("pending"),100) == 1);
	T.Execute(TEXT(R"({"do":"loot_choose","roll":"o1","revision":1,"picked":["option_1"]})"),101);
	TestTrue(TEXT("What was offered is won"),T.Read(Pearl,TEXT("issued"),101) == 5 && T.Read(Pearl,TEXT("reserved"),101) == 0 && T.Read(Pearl,TEXT("pending"),101) == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootEarlierRelease, "UnrealExtendedSQLGameplay.Loot.RowsOfTheEarlierRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootEarlierRelease::RunTest(const FString&)
{
	// Tables with their step, counts under bare names, and settled rows without a date.
	ESGLootTests::FKit T(*this);
	T.State = ESG::Parse(TEXT(R"({"loot":{
		"catalog":{"nest":{"do":"loot_define","table":"nest","entries":[
			{"id":"egg","chance":1e-7,"help_after":5,"actions":[{"do":"rule_change","key":"egg","amount":1}]},
			{"id":"straw","weight":1,"actions":[{"do":"rule_change","key":"straw","amount":1}]},
			{"id":"pearl","chance":1e-7,"help_after":2,"actions":[{"do":"rule_change","key":"pearl","amount":1}]},
			{"id":"crown","chance":1,"scope":"world","most_times":1,"actions":[{"do":"rule_change","key":"crown","amount":1}]}]}},
		"rolls":{"r1":{"roll":"r1","owner":"alice","status":"paid","revision":2,"choose":0,"options":[],"receipt":{"owner":"alice","at":50,"outcomes":[]}},
			"o1":{"roll":"o1","owner":"alice","status":"open","revision":1,"choose":1,"options":[{"option":"option_1","entry":"pearl","count":1,"value":0,"counter":"alice/pearl","generation":1,"hold":1,
				"pity":"alice/pearl","pity_generation":1,"guarantee":true,"actions":[{"do":"rule_change","key":"pearl","amount":1}]}]}},
		"dispatches":{"d1":{"dispatch":"d1","provider":"mailer","owner":"alice","roll":"r1","status":"paid"},"d2":{"dispatch":"d2","provider":"mailer","owner":"alice","roll":"r2","status":"delivering"}},
		"confirmations":{"mailer/ok":"d1"},
		"counters":{"alice/egg":{"generation":1,"revision":5,"misses":4,"issued":1,"reserved":0,"limit_by":"awards"},
			"alice/straw":{"generation":1,"revision":7,"misses":0,"issued":7,"reserved":0,"limit_by":"awards"},
			"alice/pearl":{"generation":1,"revision":4,"misses":2,"issued":0,"reserved":1,"pending":1,"due":1,"limit_by":"awards"},
			"world/crown":{"generation":1,"revision":2,"issued":1,"reserved":0,"maximum":1,"limit_by":"awards"},"timeline":{"order":3}}}})"));
	const TCHAR* Egg = TEXT(R"({"do":"loot_times","table":"nest","group":"egg"})");
	TestEqual(TEXT("The misses count before the next roll"),T.Read(Egg,TEXT("misses")),int64(4));
	T.Execute(TEXT(R"({"do":"rule_open","session":"evening"})"),100);
	const TCHAR* Pearl = TEXT(R"({"do":"loot_times","table":"nest","group":"pearl"})");
	TestTrue(TEXT("The open offer holds its guarantee under the name of today"),T.Read(Pearl,TEXT("pending"),100) == 1 && T.Read(Pearl,TEXT("reserved"),100) == 1 && T.Read(Pearl,TEXT("misses"),100) == 2);
	T.Execute(TEXT(R"({"do":"rule_prune","before":1000,"feature":"loot"})"),2000);
	TestTrue(TEXT("Settled rows leave, the open delivery stays"),!T.Row(TEXT("rolls"),TEXT("r1")) && !T.Row(TEXT("dispatches"),TEXT("d1")) && T.Row(TEXT("dispatches"),TEXT("d2")) && !T.Rows(TEXT("confirmations")));
	TestTrue(TEXT("A statistic leaves, misses and limits stay"),!T.Row(TEXT("counters"),TEXT("alice/straw")) && T.Row(TEXT("counters"),TEXT("alice/egg")) && T.Row(TEXT("counters"),TEXT("world/crown")));
	T.Execute(TEXT(R"({"do":"loot_rename","kind":"entry","table":"nest","from":"egg","to":"golden_egg"})"),2000);
	const TCHAR* Golden = TEXT(R"({"do":"loot_times","table":"nest","group":"golden_egg"})");
	TestEqual(TEXT("The stored table was published again, and the misses went along"),T.Read(Golden,TEXT("misses"),2000),int64(4));
	T.Execute(TEXT(R"({"do":"loot_rename","kind":"entry","table":"nest","from":"crown","to":"tiara"})"),2000);
	T.Execute(TEXT(R"({"do":"loot_roll","table":"nest","roll":"n1","seed":42})"),2001);
	T.Expect(TEXT("Neither the unique one nor the guarantee that is on offer comes again"),TEXT("straw*1"));
	T.Execute(TEXT(R"({"do":"loot_choose","roll":"o1","revision":1,"picked":["option_1"]})"),2002);
	T.Execute(TEXT(R"({"do":"loot_roll","table":"nest","roll":"n2","seed":42})"),2002);
	T.Expect(TEXT("Five misses, then the egg comes. The pearl has been taken"),TEXT("golden_egg*1 straw*1"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootOutboxList, "UnrealExtendedSQLGameplay.Loot.UnconfirmedDeliveries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootOutboxList::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	for (int32 I=0; I<3; ++I)
		T.Execute(FString::Printf(TEXT(R"({"do":[{"do":"loot_roll","roll":"p%d","provider":"mailer","defer":true,"entries":[{"id":"token","chance":1,"count":2,"actions":[{"do":"loot_external","grant":"voucher","use_count":true}]}]},
			{"do":"loot_dispatch","roll":"p%d","revision":1,"provider":"mailer","dispatch":"d%d"}]})"),I,I,I));
	T.Execute(TEXT(R"({"do":"loot_reconcile","roll":"p1","revision":2,"provider":"mailer","dispatch":"d1","confirmation":"ok"})"));
	T.Execute(TEXT(R"({"do":"loot_outbox","provider":"mailer"})"));
	const auto& Waiting = ESG::Arr(*T.Result,TEXT("dispatches"));
	TestTrue(TEXT("The service finds what it has not confirmed"),Waiting.Num() == 2 && Waiting[0]->AsString() == TEXT("d0") && Waiting[1]->AsString() == TEXT("d2"));
	T.Execute(TEXT(R"({"do":"loot_outbox","provider":"mailer","dispatch":"d2"})"));
	TestTrue(TEXT("with its frozen content"),ESG::Json(*T.Result).Contains(TEXT(R"("count":2)")));
	T.Execute(TEXT(R"({"do":"loot_cancel","roll":"p2"})"),0,TEXT("alice"),TEXT("delivery_pending"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootCrowdTest, "UnrealExtendedSQLGameplay.Loot.ChestOfACrowd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootCrowdTest::RunTest(const FString&)
{
	ESGLootTests::FKit T(*this);
	auto Players = [](int32 First)
	{
		FString List;
		for (int32 I=First; I<First+100; ++I) List += FString::Printf(TEXT("%s\"p%d\""),I>First ? TEXT(",") : TEXT(""),I);
		return List;
	};
	auto Visit = [&](int32 First)
	{
		for (int32 I=First; I<First+100; ++I)
			T.Execute(FString::Printf(TEXT(R"({"do":"loot_roll","roll":"r%d","source":"boss","generation":1,"defer":true,"entries":[{"id":"scale","chance":1,"scope":"world","most_times":500,"actions":[{"do":"rule_change","key":"scale","amount":1}]}]})"),I),1,FString::Printf(TEXT("p%d"),I));
	};
	T.Execute(TEXT(R"({"do":"loot_source","source":"boss","restock_every":1000,"players":[)") + Players(0) + TEXT("]}"));
	Visit(0);
	T.Execute(TEXT(R"({"do":"loot_access","source":"boss","generation":1,"revision":1,"players":[)") + Players(100) + TEXT("]}"),1);
	Visit(100);
	TestEqual(TEXT("Everybody holds one"),T.Count(TEXT("reserved"),TEXT("scale"),TEXT("world"),1),int64(200));
	T.Execute(TEXT(R"({"do":"loot_wake"})"),1000);
	TestTrue(TEXT("The first page leaves the rest for the next"),T.Count(TEXT("reserved"),TEXT("scale"),TEXT("world"),1000) == 72 && ESG::Int(*T.Row(TEXT("sources"),TEXT("boss")),TEXT("generation")) == 1);
	T.Execute(TEXT(R"({"do":"loot_wake"})"),1000);
	TestTrue(TEXT("Then the chest is new"),T.Count(TEXT("reserved"),TEXT("scale"),TEXT("world"),1000) == 0 && ESG::Int(*T.Row(TEXT("sources"),TEXT("boss")),TEXT("generation")) == 2);
	T.Execute(TEXT(R"({"do":"loot_wake"})"),1000);
	TestTrue(TEXT("Nothing more is due"),ESG::Int(*T.Result,TEXT("count")) == 0 && ESG::Int(*T.Result,TEXT("next")) == 2000);
	return true;
}
#endif
