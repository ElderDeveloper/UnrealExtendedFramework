// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsLastLock, TEXT("UnrealExtendedSQLGameplay.Interactions.LastLock"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsLastLock::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"interaction_resource\",\"resource\":\"lock\",\"capacity\":1}"));
	T.Execute(TEXT("{\"do\":\"interaction_register\",\"state\":\"locked\",\"verbs\":{\"unlock\":{\"state\":\"locked\",\"next\":\"open\",\"ttl\":10,\"hold\":3,\"costs\":{\"lock\":1},\"actions\":[{\"do\":\"rule_change\",\"key\":\"keys\",\"amount\":-1}]}},\"object\":\"left\"}"));
	T.Execute(TEXT("{\"do\":\"interaction_register\",\"state\":\"locked\",\"verbs\":{\"unlock\":{\"state\":\"locked\",\"next\":\"open\",\"ttl\":10,\"hold\":3,\"costs\":{\"lock\":1},\"actions\":[{\"do\":\"rule_change\",\"key\":\"keys\",\"amount\":-1}]}},\"object\":\"right\"}"));
	T.Execute(TEXT("{\"do\":\"interaction_begin\",\"object\":\"left\",\"generation\":1,\"binding\":1,\"revision\":1,\"attempt\":\"first\",\"verb\":\"unlock\",\"verified\":true}"));
	T.Execute(TEXT("{\"do\":\"interaction_begin\",\"object\":\"right\",\"generation\":1,\"binding\":1,\"revision\":1,\"attempt\":\"second\",\"verb\":\"unlock\",\"verified\":true}"), 9, TEXT("bob"), TEXT("resource_busy"));
	T.Execute(TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":1,\"verified\":true}"), 10, TEXT("alice"), TEXT("stale_claim"));
	T.Execute(TEXT("{\"do\":\"interaction_expire\",\"attempt\":\"first\",\"fence\":1}"), 10);
	T.Execute(TEXT("{\"do\":\"interaction_begin\",\"object\":\"right\",\"generation\":1,\"binding\":1,\"revision\":1,\"attempt\":\"second\",\"verb\":\"unlock\",\"verified\":true}"), 10, TEXT("bob"));
	T.Execute(TEXT("{\"do\":\"interaction_cancel\",\"attempt\":\"first\",\"fence\":1}"), 11, TEXT("alice"), TEXT("stale_claim"));
	T.Execute(TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"second\",\"fence\":2,\"verified\":true}"), 12, TEXT("bob"), TEXT("hold_incomplete"));
	T.Execute(TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"second\",\"fence\":2,\"verified\":true}"), 13, TEXT("bob"), TEXT("insufficient"));
	T.Execute(TEXT("{\"do\":\"rule_change\",\"key\":\"keys\",\"amount\":1}"), 13, TEXT("bob"));
	T.Execute(TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"second\",\"fence\":2,\"verified\":true}"), 13, TEXT("bob"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"interaction_outcome\",\"attempt\":\"second\"}"), 20, TEXT("bob"));
	TestTrue(TEXT("Original attempt survives"), Str(*T.Result, TEXT("result")) == TEXT("open"));
	T.Execute(TEXT("{\"do\":\"interaction_outcome\",\"attempt\":\"second\"}"), 20, TEXT("alice"), TEXT("unknown_attempt"));
	T.Execute(TEXT("{\"do\":\"rule_read\",\"key\":\"keys\"}"), 20, TEXT("bob"));
	TestTrue(TEXT("One payment"), Int(*T.Result, TEXT("value")) == 0);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsSupport, TEXT("UnrealExtendedSQLGameplay.Interactions.Support"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsSupport::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"interaction_register\",\"state\":\"ready\",\"verbs\":{},\"object\":\"parent\"}"));
	T.Execute(TEXT("{\"do\":\"interaction_register\",\"state\":\"ready\",\"verbs\":{},\"object\":\"child\"}"));
	T.Execute(TEXT("{\"do\":\"interaction_attach\",\"object\":\"child\",\"generation\":1,\"revision\":1,\"support\":\"parent\",\"support_generation\":1,\"support_revision\":1,\"verified\":true}"));
	T.Execute(TEXT("{\"do\":\"interaction_attach\",\"object\":\"parent\",\"generation\":1,\"revision\":1,\"support\":\"child\",\"support_generation\":1,\"support_revision\":2,\"verified\":true}"), 0, TEXT("alice"), TEXT("support_cycle_or_depth"));
	T.Execute(TEXT("{\"do\":\"interaction_retire\",\"object\":\"parent\",\"generation\":1,\"revision\":1}"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"interaction_retire\",\"object\":\"parent\",\"generation\":1,\"revision\":2,\"custody_resolved\":true}"), 0, TEXT("alice"), TEXT("dependents_remain"));
	T.Execute(TEXT("{\"do\":\"interaction_attach\",\"object\":\"child\",\"generation\":1,\"revision\":2,\"verified\":true}"));
	T.Execute(TEXT("{\"do\":\"interaction_retire\",\"object\":\"parent\",\"generation\":1,\"revision\":2,\"custody_resolved\":true}"));
	T.Execute(TEXT("{\"do\":\"interaction_register\",\"state\":\"ready\",\"verbs\":{},\"object\":\"parent\",\"generation\":2}"));
	return true;
}

// Queue both readers before pumping the session so either request can be
// first. The later commit must re-evaluate its guards against the new state.
static FString RaceInteractions(ESG::Tests::FSQLFixture& SQL, const FString& Plan, int64 Now, const FString& Failure, bool bDistinctPlayers)
{
	auto Replies = MakeShared<TMap<FString,FESGResult>>();
	for (const FString& Key : {FString(TEXT("helper")), FString(TEXT("other"))})
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Request = Key;
		R.Issuer = bDistinctPlayers ? Key : FString(TEXT("alice"));
		R.Now = Now;
		R.Input = Plan.Replace(TEXT("$actor"), *Key);
		ESG::Submit(SQL.Db.ToSharedRef(), R, [Replies, Key](FESGResult Reply) { Replies->Add(Key, MoveTemp(Reply)); });
	}
	SQL.Drain();
	FString Winner;
	int32 Accepted = 0, Refused = 0;
	for (const auto& Pair : *Replies)
	{
		if (!Pair.Value.bTerminal) continue;
		if (Pair.Value.bAccepted)
		{
			Winner = Pair.Key;
			++Accepted;
		}
		else if (Pair.Value.Reason == Failure) ++Refused;
	}
	SQL.Test.TestTrue(TEXT("One committed winner and one stale rival"), Accepted == 1 && Refused == 1);
	return Winner;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsCoordination, TEXT("UnrealExtendedSQLGameplay.Interactions.Coordination"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsCoordination::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("open"), TEXT(R"({"do":[
		{"do":"interaction_register","object":"left","state":"ready","verbs":{"stand":{"state":"ready","session_ttl":5,"session_actions":{}}}},
		{"do":"interaction_register","object":"right","state":"ready","verbs":{"stand":{"state":"ready","session_ttl":10,"session_actions":{}}}},
		{"do":"interaction_input","activation":"a","object":"left","edge":"press","generation":1,"binding":1,"revision":1,"tap":"stand","verified":true},
		{"do":"interaction_contribute","attempt":"a","endpoint":"left","group":"door","cycle":1,"window":10,"role":"one","roles":{"one":"left","two":"right"}}
	]})"));
	if (!SQL.Reopen()) return false;
	const auto Late = SQL.Send(TEXT("b"), TEXT(R"({"do":[
		{"do":"interaction_input","activation":"b","object":"right","edge":"press","generation":1,"binding":1,"revision":1,"tap":"stand","verified":true},
		{"do":"interaction_contribute","attempt":"b","endpoint":"right","group":"door","cycle":1,"window":10,"role":"two","roles":{"one":"left","two":"right"}}
	]})"), 5, TEXT(""), TEXT("bob"));
	TestFalse(TEXT("Expiry wins equality"), Bool(*Parse(Late.Output), TEXT("complete")));
	const TCHAR* Replace = TEXT(R"({"do":[
		{"do":"interaction_session","attempt":"a","fence":2,"expire":true},
		{"do":"interaction_input","activation":"c","object":"left","edge":"press","generation":1,"binding":1,"revision":2,"tap":"stand","verified":true},
		{"do":"interaction_contribute","attempt":"c","endpoint":"left","group":"door","cycle":1,"window":10,"role":"one","roles":{"one":"left","two":"right"}}
	]})");
	const auto Ready = SQL.Send(TEXT("replace"), Replace, 6);
	TestTrue(TEXT("Two live sessions"), Bool(*Parse(Ready.Output), TEXT("complete")));
	if (!SQL.Reopen()) return false;
	TestTrue(TEXT("No duplicate group event"), SQL.Send(TEXT("replace"), Replace, 6).bReplay);
	SQL.Send(TEXT("pads"), TEXT(R"({"do":[
		{"do":"interaction_register","object":"blue","state":"ready","verbs":{"use":{"state":"ready"}}},
		{"do":"interaction_register","object":"red","state":"ready","verbs":{"use":{"state":"ready"}}}
	]})"), 6);
	auto Press = [&](const TCHAR* Key, const TCHAR* Pad, int32 Revision, int64 Now)
	{
		const FString Plan = FString::Printf(TEXT(R"({"do":[
			{"do":"interaction_input","activation":"%s","object":"%s","edge":"press","generation":1,"binding":1,"revision":%d,"tap":"use","verified":true},
			{"do":"interaction_contribute","attempt":"%s","endpoint":"%s","group":"pattern","cycle":1,"window":5,"order":["red","blue"]}
		]})"), Key, Pad, Revision, Key, Pad);
		return Bool(*Parse(SQL.Send(Key, *Plan, Now).Output), TEXT("complete"));
	};
	TestFalse(TEXT("Out of order"), Press(TEXT("blue_a"), TEXT("blue"), 1, 7));
	TestFalse(TEXT("Suffix starts again"), Press(TEXT("red_a"), TEXT("red"), 1, 8));
	TestTrue(TEXT("Window includes equality"), Press(TEXT("blue_b"), TEXT("blue"), 2, 13));
	SQL.Send(TEXT("anchor"), TEXT(R"({"do":[
		{"do":"interaction_input","activation":"anchor","object":"red","edge":"press","generation":1,"binding":1,"revision":2,"tap":"use","verified":true},
		{"do":"interaction_contribute","attempt":"anchor","endpoint":"red","group":"assist","cycle":1,"window":5,"performers":true}
	]})"), 14);
	RaceInteractions(SQL, TEXT(R"({"do":[
		{"do":"interaction_input","activation":"$actor","object":"blue","edge":"press","generation":1,"binding":1,"revision":3,"tap":"use","verified":true},
		{"do":"interaction_contribute","attempt":"$actor","endpoint":"blue","group":"assist","cycle":1,"window":5,"performers":true,
		 "actions":[{"do":"rule_change","owner":"alice","key":"opens","amount":1}]}
	]})"), 19, TEXT("stale_offer"), true);
	TestEqual(TEXT("Lease, pattern and helper each complete once"), Int(*Parse(SQL.Send(TEXT("count"),
		TEXT(R"({"do":"rule_count","event":"interaction_group_completed"})"), 19).Output), TEXT("count")), int64(3));
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsSupportRecovery, TEXT("UnrealExtendedSQLGameplay.Interactions.SupportRecovery"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsSupportRecovery::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("attach"), TEXT(R"({"do":[
		{"do":"rule_change","key":"pending","amount":11},
		{"do":"interaction_register","state":"ready","verbs":{},"object":"base"},
		{"do":"interaction_register","state":"ready","verbs":{"work":{"state":"ready"}},"object":"tray"},
		{"do":"interaction_attach","object":"tray","generation":1,"revision":1,"support":"base","support_generation":1,"support_revision":1,"verified":true},
		{"do":"interaction_rebind","object":"base","generation":1,"revision":1,"binding":1,"unbound":true}
	]})"));
	const TCHAR* Offers = TEXT(R"({"do":"interaction_offers","object":"tray"})");
	SQL.Send(TEXT("unloaded"), Offers, 0, TEXT("support_unavailable"));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("reload"), TEXT(R"({"do":"interaction_rebind","object":"base","generation":1,"revision":1,"binding":2})"));
	TestTrue(TEXT("Restored original attachment"), Obj(*Parse(SQL.Send(TEXT("offers"), Offers).Output), TEXT("tap")) != nullptr);
	SQL.Send(TEXT("retire"), TEXT(R"({"do":"interaction_retire","object":"base","generation":1,"revision":1})"));
	SQL.Send(TEXT("blocked"), Offers, 0, TEXT("support_unavailable"));
	const TCHAR* Move = TEXT(R"({"do":[
		{"do":"interaction_attach","object":"tray","generation":1,"revision":2,"verified":true},
		{"do":"interaction_retire","object":"base","generation":1,"revision":2,"custody_resolved":true,
		 "recovery":[{"do":"rule_change","key":"pending","amount":-11},{"do":"rule_change","key":"parts","amount":11},{"do":"rule_change","key":"space","amount":-1}]}
	]})");
	SQL.Send(TEXT("full"), Move, 0, TEXT("insufficient"));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("make_space"), TEXT(R"({"do":"rule_change","key":"space","amount":1})"));
	const FString Winner = RaceInteractions(SQL, Move, 0, TEXT("unverified_placement"), false);
	if (!SQL.Reopen()) return false;
	TestTrue(TEXT("Recovery receipt retained"), !Winner.IsEmpty() && SQL.Send(*Winner, Move).bReplay);
	TestEqual(TEXT("Pending output drained"), Int(*Parse(SQL.Send(TEXT("empty"), TEXT(R"({"do":"rule_read","key":"pending"})")).Output), TEXT("value")), int64(0));
	TestEqual(TEXT("One output credit"), Int(*Parse(SQL.Send(TEXT("balance"), TEXT(R"({"do":"rule_read","key":"parts"})")).Output), TEXT("value")), int64(11));
	return true;
}
#endif
