// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorPlacement, TEXT("UnrealExtendedSQLGameplay.Director.PlacementSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorPlacement::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("start"),TEXT(R"({"do":[
		{"do":"director_set_capacity","bucket":"venue","capacity":2},
		{"do":"director_start","source":"fair"}
	]})"));
	const auto Limit = Parse(SQL.Send(TEXT("limit"),TEXT(R"({"do":"director_query","kind":"ground","checks":1,
		"sites":{"hole":{"safe":true,"loaded":true,"reachable":true,"clear":true}},
		"fallback":[{"hill":{"safe":true,"loaded":true,"terrain":true,"reachable":true,"clear":true}}]})")).Output);
	TestTrue(TEXT("Missing terrain fails closed and consumes the check"), !Bool(*Limit,TEXT("value")) && Bool(*Limit,TEXT("exhausted")));
	SQL.Send(TEXT("cycle"),TEXT(R"({"do":"director_query","sites":{"hill":{"safe":false}},"fallback":[{"hill":{"safe":true}}]})"),0,TEXT("fallback_cycle"));
	const auto Air = Parse(SQL.Send(TEXT("air"),TEXT(R"({"do":"director_query","kind":"air","sites":{"tower":{"safe":true,"kind":"ground"}},
		"fallback":[{"sky":{"safe":true,"loaded":true,"reachable":true,"clear":true}}]})")).Output);
	TestEqual(TEXT("Air uses the compatible fallback"), Str(*Air,TEXT("destination")),FString(TEXT("sky")));
	SQL.Send(TEXT("hold"),TEXT(R"({"do":"director_reserve","source":"fair","revision":1,"entry":"held","subject":"guard","kind":"ground",
		"sites":{"square":{"safe":true,"loaded":false,"cells":["lane"]}},"hold_ms":10,"costs":{"venue":1}})"));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("conflict"),TEXT(R"({"do":"director_reserve","source":"fair","revision":1,"entry":"other","subject":"guard",
		"sites":{"hall":{"safe":true,"cells":["lane"]}},"costs":{"venue":1}})"),9,TEXT("no_safe_destination"));
	SQL.Send(TEXT("unsafe"),TEXT(R"({"do":"director_confirm","source":"fair","entry":"held","generation":1,"delivery":1,
		"destination":"square","binding":"pawn","safe":true})"),9,TEXT("unsafe_binding"));
	SQL.Send(TEXT("expire"),TEXT(R"({"do":"director_expire","source":"fair","entry":"held","generation":1,"delivery":1})"),10);
	const FString Crew = TEXT(R"({"do":"director_reserve_group","source":"fair","revision":1,"group":"crew","members":[
		{"entry":"first","subject":"guard","sites":{"east":{"safe":true,"cells":["lane"]}},"costs":{"venue":1}},
		{"entry":"second","subject":"guard","sites":{"west":{"safe":true}},"costs":{"venue":2}}
	]})");
	SQL.Send(TEXT("no_room"),*Crew,10,TEXT("capacity_exceeded"));
	const TCHAR* Load = TEXT(R"({"do":"director_load","bucket":"venue"})");
	TestEqual(TEXT("No partial group"),Int(*Parse(SQL.Send(TEXT("empty"),Load,10).Output),TEXT("used")),int64(0));
	SQL.Send(TEXT("crew"),*Crew.Replace(TEXT("\"venue\":2"),TEXT("\"venue\":1")),10);
	const FString Confirm = TEXT(R"({"do":"director_confirm_group","source":"fair","group":"crew","members":{
		"first":{"generation":1,"delivery":1,"destination":"east","safe":true,"binding":"guard_a"},
		"second":{"generation":1,"delivery":1,"destination":"west","safe":true,"protected":true,"binding":"guard_b"}
	}})");
	SQL.Send(TEXT("unsafe_group"),*Confirm,10,TEXT("unsafe_binding"));
	if (!SQL.Reopen()) return false;
	const auto First = Parse(SQL.Send(TEXT("first"),TEXT(R"({"do":"director_read","entry":"first"})"),10).Output);
	TestEqual(TEXT("Second denial rolls back first binding"),Str(*First,TEXT("state")),FString(TEXT("pending")));
	SQL.Send(TEXT("confirm"),*Confirm.Replace(TEXT("\"protected\":true"),TEXT("\"protected\":false")),10);
	TestEqual(TEXT("Both charged once"),Int(*Parse(SQL.Send(TEXT("full"),Load,10).Output),TEXT("used")),int64(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorLedgerRestore, TEXT("UnrealExtendedSQLGameplay.Director.LedgerRestore"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorLedgerRestore::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("start"),TEXT(R"({"do":[
		{"do":"director_set_capacity","bucket":"venue","capacity":1},
		{"do":"director_start","source":"gate","session":"old","provider":"residents","version":2,
		 "event":"festival","filter":{"region":"port"},"threshold":3,"warning":10},
		{"do":"rule_emit","event":"festival","region":"port","amount":7,"actor":"bob"},
		{"do":"rule_emit","event":"festival","region":"other","amount":9}
	]})"));
	SQL.Send(TEXT("rollback"),TEXT(R"({"do":[{"do":"director_poll","source":"gate","session":"old"},
		{"do":"rule_change","key":"space","amount":-1}]})"),0,TEXT("insufficient"));
	if (!SQL.Reopen()) return false;
	const auto Result = Parse(SQL.Send(TEXT("poll"),TEXT(R"({"do":"director_poll","source":"gate","session":"old"})")).Output);
	TestTrue(TEXT("Cursor and crossing rollback together"),Int(*Result,TEXT("matched"))==1 && Int(*Result,TEXT("through"))==2 &&
		Int(*Result,TEXT("attempts"))==2 && Int(*Result,TEXT("fires"))==2 && Int(*Result,TEXT("progress"))==1);
	if (!SQL.Reopen()) return false;
	const auto Miss = Parse(SQL.Send(TEXT("miss"),TEXT(R"({"do":[
		{"do":"director_start","source":"empty","chance":0,"threshold":2},
		{"do":"director_trigger","source":"empty","occurrence":"opening","amount":5}
	]})")).Output);
	TestTrue(TEXT("Missed rolls spend attempts only"),Int(*Miss,TEXT("attempts"))==2 &&
		Int(*Miss,TEXT("fires"))==0 && Int(*Miss,TEXT("progress"))==1);
	const auto Waiting = Parse(SQL.Send(TEXT("waiting"),TEXT(R"({"do":"director_ready","source":"gate","fire":"fire_1"})"),9).Output);
	TestFalse(TEXT("Warning cannot open early after reload"),Bool(*Waiting,TEXT("value")));
	const TCHAR* Admit = TEXT(R"({"do":"director_reserve","source":"gate","session":"old","revision":1,"fire":"fire_1",
		"entry":"visitor","subject":"resident","sites":{"square":{"safe":true}},"costs":{"venue":1}})");
	SQL.Send(TEXT("early"),Admit,9,TEXT("not_due"));
	const auto Entry = Parse(SQL.Send(TEXT("admit"),Admit,10).Output);
	const auto* Warning = Obj(*Entry,TEXT("warning"));
	const auto* Trigger = Warning ? Obj(*Warning,TEXT("context")) : nullptr;
	const auto* Origin = Trigger ? Obj(*Trigger,TEXT("payload")) : nullptr;
	TestTrue(TEXT("Delayed warning keeps original actor"),Origin && Str(*Origin,TEXT("actor"))==TEXT("bob"));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("dispatch"),TEXT(R"({"do":"director_dispatch","source":"gate","session":"old","entry":"visitor",
		"generation":1,"delivery":1,"destination":"square","safe":true})"),10);
	if (!SQL.Reopen()) return false;
	const auto Missing = Parse(SQL.Send(TEXT("missing"),TEXT(R"({"do":"director_restore","source":"gate","previous":"old","session":"next","revision":1})"),10).Output);
	TestTrue(TEXT("Provider unavailable"),Bool(*Missing,TEXT("suspended")));
	const FString Found = TEXT(R"({"do":"director_reconcile","source":"gate","session":"fresh","entry":"visitor",
		"generation":1,"delivery":1,"result":"found","evidence":"lookup","safe":true,"destination":"square","binding":"pawn"})");
	SQL.Send(TEXT("blocked"),*Found.Replace(TEXT("fresh"),TEXT("next")),10,TEXT("provider_missing"));
	SQL.Send(TEXT("resume"),TEXT(R"({"do":"director_restore","source":"gate","previous":"next","session":"fresh",
		"revision":2,"provider":"residents","version":2})"),10);
	SQL.Send(TEXT("old"),*Found.Replace(TEXT("fresh"),TEXT("old")),10,TEXT("stale_session"));
	SQL.Send(TEXT("old_again"),TEXT(R"({"do":"director_restore","source":"gate","previous":"fresh","session":"old",
		"revision":3,"provider":"residents","version":2})"),10,TEXT("stale_session"));
	SQL.Send(TEXT("unknown"),*Found.Replace(TEXT("found"),TEXT("unknown")),10);
	SQL.Send(TEXT("ambiguous"),TEXT(R"({"do":"director_retire","source":"gate","session":"fresh","entry":"visitor",
		"generation":1,"delivery":1,"outcome":"lost"})"),10,TEXT("unresolved"));
	SQL.Send(TEXT("found"),*Found,10);
	if (!SQL.Reopen()) return false;
	const auto Replay = SQL.Send(TEXT("found"),*Found,10);
	TestTrue(TEXT("Recovery does not repeat realization"),Replay.bReplay && Replay.Events.IsEmpty() && Str(*Parse(Replay.Output),TEXT("state"))==TEXT("live"));
	TestEqual(TEXT("Recovery retains charge"),Int(*Parse(SQL.Send(TEXT("used"),TEXT(R"({"do":"director_load","bucket":"venue"})"),10).Output),TEXT("used")),int64(1));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorHandoff, TEXT("UnrealExtendedSQLGameplay.Director.HandoffSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorHandoff::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("start"),TEXT(R"({"do":[
		{"do":"director_set_capacity","bucket":"venue","capacity":1},
		{"do":"director_start","source":"wave","session":"match","lifetime":"transient",
			"rewards":{"defeated":[{"do":"rule_change","key":"gold","amount":5}]}},
		{"do":"director_start","source":"cleanup","rewards":{"defeated":[{"do":"rule_change","key":"gold","amount":5}]}},
		{"do":"director_reserve","source":"wave","session":"match","revision":1,"entry":"first","subject":"guard",
			"sites":{"hall":{"safe":true}},"costs":{"venue":1}},
		{"do":"director_confirm","source":"wave","session":"match","entry":"first","generation":1,"delivery":1,
			"destination":"hall","safe":true,"binding":"pawn","binding_generation":1},
		{"do":"director_stop","source":"wave","session":"match","revision":1},
		{"do":"director_set_capacity","bucket":"venue","capacity":0}
	]})"));
	const TCHAR* Transfer = TEXT(R"({"do":"director_transfer","source":"wave","session":"match","entry":"first",
		"generation":1,"delivery":1,"receiver":"cleanup","accepted":true,"costs":{"venue":1}})");
	const TCHAR* Retire = TEXT(R"({"do":"director_retire","source":"wave","session":"match","entry":"first",
		"generation":1,"delivery":1,"outcome":"defeated"})");
	auto Replies = MakeShared<TArray<FESGResult>>();
	for (const auto* Body : {Transfer,Retire})
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = Body == Transfer ? TEXT("transfer") : TEXT("retire");
		R.Input = Body;
		Submit(SQL.Db.ToSharedRef(),R,[Replies](FESGResult Answer){ Replies->Add(MoveTemp(Answer)); });
	}
	SQL.Drain();
	if (!TestEqual(TEXT("Two competing commits"),Replies->Num(),2)) return false;
	TestTrue(TEXT("Only the current owner acts"),(*Replies)[0].bAccepted != (*Replies)[1].bAccepted &&
		(*Replies)[(*Replies)[0].bAccepted ? 1 : 0].Reason==TEXT("stale_entry"));
	if (!SQL.Reopen()) return false;
	const auto First = Parse(SQL.Send(TEXT("first"),TEXT(R"({"do":"director_read","entry":"first"})")).Output);
	if (Str(*First,TEXT("state"))==TEXT("live"))
	{
		TestTrue(TEXT("Survivor retains its binding"), Str(*First,TEXT("source"))==TEXT("cleanup") &&
			Str(*First,TEXT("binding"))==TEXT("pawn") && Int(*First,TEXT("generation"))==2);
		const auto Capacity = Parse(SQL.Send(TEXT("capacity"),TEXT(R"({"do":"director_capacity","bucket":"venue"})")).Output);
		TestTrue(TEXT("Transfer preserves existing demand above the new cap"),Int(*Capacity,TEXT("used"))==1 && Int(*Capacity,TEXT("value"))==0);
		SQL.Send(TEXT("retire_new"),TEXT(R"({"do":"director_retire","source":"cleanup","entry":"first","generation":2,"delivery":1,"outcome":"defeated"})"));
	}
	SQL.Send(TEXT("late"),Retire,0,TEXT("stale_entry"));
	const auto Gold = Parse(SQL.Send(TEXT("gold"),TEXT(R"({"do":"rule_read","key":"gold"})")).Output);
	TestEqual(TEXT("Exactly one eligible owner paid"),Int(*Gold,TEXT("value")),int64(5));
	const auto Wave = Parse(SQL.Send(TEXT("wave"),TEXT(R"({"do":"director_read","source":"wave"})")).Output);
	TestEqual(TEXT("Old source drained"),Str(*Wave,TEXT("state")),FString(TEXT("closed")));
	SQL.Send(TEXT("habitat"),TEXT(R"({"do":[
		{"do":"director_set_capacity","bucket":"venue","capacity":1},
		{"do":"director_start","source":"grove","lifetime":"rebuildable"},
		{"do":"director_reserve","source":"grove","revision":1,"entry":"tree","subject":"oak",
			"sites":{"hall":{"safe":true}},"costs":{"venue":1}}
	]})"));
	const FString Bind = TEXT(R"({"do":"director_confirm","source":"grove","entry":"tree","generation":1,"delivery":1,
		"destination":"hall","safe":true,"binding":"pawn","binding_generation":1})");
	SQL.Send(TEXT("reused"),*Bind,0,TEXT("stale_binding"));
	SQL.Send(TEXT("bind"),*Bind.Replace(TEXT("\"binding_generation\":1"),TEXT("\"binding_generation\":2")));
	SQL.Send(TEXT("park"),TEXT(R"({"do":"director_park","source":"grove","entry":"tree","generation":1,"delivery":1})"));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("wake"),TEXT(R"({"do":[
		{"do":"director_wake","source":"grove","entry":"tree","generation":2,"delivery":1,"sites":{"hall":{"safe":true}}},
		{"do":"director_confirm","source":"grove","entry":"tree","generation":2,"delivery":2,
			"destination":"hall","safe":true,"binding":"pawn","binding_generation":3},
		{"do":"director_retire","source":"grove","entry":"tree","generation":2,"delivery":2,"outcome":"harvested"}
	]})"));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("spent"),TEXT(R"({"do":"director_reserve","source":"grove","revision":1,"entry":"another","subject":"oak",
		"sites":{"hall":{"safe":true}},"costs":{"venue":1}})"),0,TEXT("no_safe_destination"));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorSessionLoss, TEXT("UnrealExtendedSQLGameplay.Director.SessionLossSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorSessionLoss::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("launch"),TEXT(R"({"do":[
		{"do":"director_set_capacity","bucket":"venue","capacity":3},
		{"do":"director_start","source":"show","lifetime":"transient","session":"old",
		 "rewards":{"expired":[{"do":"rule_change","key":"gold","amount":99}]}},
		{"do":"director_reserve","source":"show","session":"old","revision":1,"entry":"first",
		 "subject":"guard","costs":{"venue":1},"sites":{"hall":{"safe":true}}},
		{"do":"director_confirm","source":"show","session":"old","entry":"first","generation":1,"delivery":1,
		 "destination":"hall","binding":"actor","safe":true},
		{"do":"director_reserve","source":"show","session":"old","revision":1,"entry":"second",
		 "subject":"guard","costs":{"venue":1},"sites":{"field":{"safe":true}}},
		{"do":"director_dispatch","source":"show","session":"old","entry":"second","generation":1,"delivery":1,
		 "destination":"field","safe":true},
		{"do":"director_reserve","source":"show","session":"old","revision":1,"entry":"third",
		 "subject":"guard","costs":{"venue":1},"sites":{"roof":{"safe":true}}}
	]})"));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("return"),TEXT(R"({"do":"director_restore","source":"show","previous":"old","session":"next","revision":1})"));
	const TCHAR* Load = TEXT(R"({"do":"director_load","bucket":"venue"})");
	TestEqual(TEXT("Only uncertain delivery survives"),Int(*Parse(SQL.Send(TEXT("held"),Load).Output),TEXT("used")),int64(1));
	SQL.Send(TEXT("absent"),TEXT(R"({"do":"director_reconcile","source":"show","session":"next","entry":"second",
		"generation":1,"delivery":1,"evidence":"provider_lookup","result":"missing"})"));
	TestEqual(TEXT("Verified absence releases the last place"),Int(*Parse(SQL.Send(TEXT("free"),Load).Output),TEXT("used")),int64(0));
	const auto Show = Parse(SQL.Send(TEXT("show"),TEXT(R"({"do":"director_read","source":"show"})")).Output);
	TestEqual(TEXT("Closed after last result"),Str(*Show,TEXT("state")),FString(TEXT("closed")));
	const auto Gold = Parse(SQL.Send(TEXT("money"),TEXT(R"({"do":"rule_read","key":"gold"})")).Output);
	TestEqual(TEXT("Expiry never pays"),Int(*Gold,TEXT("value")),int64(0));
	return true;
}
#endif
