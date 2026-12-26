// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionSettlementSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.SettlementSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionSettlementSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("object"),TEXT(R"({"do":"interaction_register","object":"safe","state":"ready","verbs":{
		"pick":{"state":"ready","quote":"iron","chance":1,"seed":73,"quota":1,"period":100,"cue":"spark",
			"reserve":[{"do":"rule_change","key":"tool","amount":-1}],
			"refund":[{"do":"rule_change","key":"tool","amount":1}],
			"actions":[{"do":"rule_change","key":"fee","amount":-1},
				{"do":"rule_change","key":"wear","amount":1},{"do":"rule_change","key":"stock","amount":-1},
				{"do":"rule_change","key":"loot","amount":1},{"do":"rule_change","key":"space","amount":-1}]}}})"));
	const TCHAR* Begin = TEXT(R"({"do":"interaction_begin","object":"safe","generation":1,"revision":1,"binding":1,"attempt":"pick_a","verb":"pick","quote":"iron","verified":true})");
	SQL.Send(TEXT("no_tool"),Begin,0,TEXT("insufficient"));
	SQL.Send(TEXT("fund"),TEXT(R"({"do":"rule_fact","key":"tool","value":1})"));
	const auto Started = Parse(SQL.Send(TEXT("start"),Begin).Output);
	TestEqual(TEXT("Failed reserve kept fence intact"),Int(*Started,TEXT("fence")),int64(1));
	const TCHAR* Commit = TEXT(R"({"do":"interaction_commit","attempt":"pick_a","fence":1,"verified":true,"quote":"iron"})");
	SQL.Send(TEXT("changed"),TEXT(R"({"do":"interaction_commit","attempt":"pick_a","fence":1,"verified":true,"quote":"other"})"),1,TEXT("stale_offer"));
	int32 Serial = 0;
	auto Amount = [&](const TCHAR* Name)
	{
		const auto Key = FString::Printf(TEXT("read_%d"),++Serial);
		const auto Body = FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"),Name);
		return Int(*Parse(SQL.Send(*Key,*Body,1).Output),TEXT("value"),-1);
	};
	for (const auto* Fault : {TEXT("fee"),TEXT("stock"),TEXT("space")})
	{
		const auto Refusal = SQL.Send(Fault,Commit,1,TEXT("insufficient"));
		TestTrue(TEXT("Rejected leg emits nothing"),Refusal.Events.IsEmpty());
		TestTrue(TEXT("Earlier costs and grants rolled back"),Amount(TEXT("wear"))==0 && Amount(TEXT("loot"))==0 && Amount(TEXT("tool"))==0);
		const auto Body = FString::Printf(TEXT(R"({"do":"rule_change","key":"%s","amount":1})"),Fault);
		SQL.Send(*(FString(TEXT("fund_"))+Fault),*Body,1);
		TestEqual(TEXT("Fee recoverable"),Amount(TEXT("fee")),int64(1));
	}
	SQL.Send(TEXT("after_release"),TEXT(R"({"do":[{"do":"interaction_commit","attempt":"pick_a","fence":1,"verified":true,"quote":"iron"},
		{"do":"rule_change","key":"overflow","amount":-1}]})"),1,TEXT("insufficient"));
	if (!SQL.Reopen()) return false;
	const auto Open = Parse(SQL.Send(TEXT("open"),TEXT(R"({"do":"interaction_outcome","attempt":"pick_a"})"),1).Output);
	TestTrue(TEXT("Attempt retained with no roll"),Str(*Open,TEXT("status"))==TEXT("open") && !Open->HasField(TEXT("won")));
	const auto Before = Parse(SQL.Send(TEXT("before"),TEXT(R"({"do":"interaction_read","object":"safe"})"),1).Output);
	TestTrue(TEXT("No cue or transition"),Int(*Before,TEXT("revision"))==1 && !Before->HasField(TEXT("cue")));
	TestTrue(TEXT("Charge and output still balanced"),Amount(TEXT("fee"))==1 && Amount(TEXT("stock"))==1 && Amount(TEXT("space"))==1 && Amount(TEXT("loot"))==0);
	const auto Won = SQL.Send(TEXT("won"),Commit,1);
	TestTrue(TEXT("One settled outcome"),Bool(*Parse(Won.Output),TEXT("won")) && !Won.Output.Contains(TEXT("draw")));
	if (!SQL.Reopen()) return false;
	const auto Replay = SQL.Send(TEXT("won"),Commit,1);
	TestTrue(TEXT("Lost reply recovered"),Replay.bReplay && Replay.Events.IsEmpty() && Replay.Output==Won.Output);
	TestTrue(TEXT("One payout"),Amount(TEXT("fee"))==0 && Amount(TEXT("stock"))==0 && Amount(TEXT("space"))==0 && Amount(TEXT("loot"))==1 && Amount(TEXT("wear"))==1);
	SQL.Send(TEXT("denied"),TEXT(R"({"do":"interaction_begin","object":"safe","generation":1,"revision":2,"binding":1,"attempt":"pick_b","verb":"pick","quote":"iron","verified":true})"),1,TEXT("quota_exhausted"));
	const auto Count = Parse(SQL.Send(TEXT("events"),TEXT(R"({"do":"rule_count","event":"object_used"})"),1).Output);
	TestEqual(TEXT("One event"),Int(*Count,TEXT("count")),int64(1));
	const auto Sweep = Parse(SQL.Send(TEXT("check"),TEXT(R"({"do":"interaction_recover"})"),1).Output);
	TestEqual(TEXT("No leaked claim"),Int(*Sweep,TEXT("pending"),-1),int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionSweepSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.SweepSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionSweepSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("start"),TEXT(R"({"do":[{"do":"rule_fact","key":"tools","value":32},
		{"do":"interaction_register","object":"press","state":"ready","capacity":32,"verbs":{
			"operate":{"state":"ready","parallel":true,"hold":1,"ttl":10,"max_ttl":100,
				"reserve":[{"do":"rule_change","key":"tools","amount":-1}],
				"refund":[{"do":"rule_change","key":"tools","amount":1}]}}}]})"));
	for (int32 Batch=0; Batch<4; ++Batch)
	{
		TArray<FString> Actions;
		for (int32 I=0; I<8; ++I)
			Actions.Add(FString::Printf(TEXT(R"({"do":"interaction_input","object":"press","activation":"hold_%d","generation":1,"revision":1,"binding":1,"edge":"press","verified":true,"hold":"operate"})"),Batch*8+I));
		const auto Body = TEXT("{\"do\":[")+FString::Join(Actions,TEXT(","))+TEXT("]}");
		SQL.Send(*FString::Printf(TEXT("press_%d"),Batch),*Body);
	}
	SQL.Send(TEXT("renew"),TEXT(R"({"do":"interaction_renew","attempt":"hold_0","fence":1,"sequence":1,"ttl":40,"verified":true})"),1);
	SQL.Send(TEXT("oversize"),TEXT(R"({"do":"interaction_recover","limit":33})"),10,TEXT("invalid_recovery"));
	int64 Expired = 0, PeakSteps = 0, PeakBytes = 0;
	for (int32 I=0; I<8; ++I)
	{
		if (I==4 && !SQL.Reopen()) return false;
		FESGRequest Request;
		Request.Scope = TEXT("test_world");
		Request.Request = FString::Printf(TEXT("page_%d"),I);
		Request.Input = TEXT(R"({"do":"interaction_recover","limit":4})");
		Request.Issuer = TEXT("scheduler");
		Request.Now = 10;
		Request.bTrace = true;
		const auto Result = SQL.Run(Request);
		if (!TestTrue(TEXT("Page ") + Result.Reason,Result.bAccepted)) return false;
		const auto Row = Parse(Result.Output);
		TestEqual(TEXT("Bounded work"),Int(*Row,TEXT("visited")),int64(4));
		Expired += Int(*Row,TEXT("expired"));
		PeakSteps = FMath::Max(PeakSteps,Result.Cost.ReadSteps+Result.Cost.WriteSteps);
		PeakBytes = FMath::Max(PeakBytes,Result.Cost.BoundBytes);
	}
	TestEqual(TEXT("Reopening did not starve late holders"),Expired,int64(31));
	AddInfo(FString::Printf(TEXT("32 holds, 1 renewal, 8 pages, 31 expired, peak %lld SQL steps and %lld bound bytes"),PeakSteps,PeakBytes));
	SQL.Send(TEXT("late"),TEXT(R"({"do":"interaction_input","activation":"hold_31","edge":"release","verified":true})"),10,TEXT("closed_input"));
	const auto End = Parse(SQL.Send(TEXT("last"),TEXT(R"({"do":"interaction_recover","limit":1})"),41,TEXT(""),TEXT("scheduler")).Output);
	TestTrue(TEXT("Renewed lease expires at equality"),Int(*End,TEXT("pending"),-1)==0 && Int(*End,TEXT("expired"))==1);
	const auto Refund = Parse(SQL.Send(TEXT("refunded"),TEXT(R"({"do":"rule_read","key":"tools"})"),41).Output);
	TestEqual(TEXT("All tools returned to issuer"),Int(*Refund,TEXT("value")),int64(32));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionChestRaceSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.ChestRaceSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionChestRaceSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("chest"),TEXT(R"({"do":[
		{"do":"rule_fact","owner":"chest","key":"stock","value":2},
		{"do":"rule_fact","owner":"keeper","key":"stock","value":2},
		{"do":"rule_fact","owner":"alice","key":"key","value":1},
		{"do":"interaction_register","object":"chest","state":"locked","verbs":{
			"unlock":{"state":"locked","next":"empty","role":"owner","cue":"click","actions":[
				{"do":"rule_change","key":"key","amount":-1},{"do":"rule_change","owner":"chest","key":"stock","amount":-2},{"do":"rule_change","key":"loot","amount":2}]},
			"break_lock":{"state":"locked","next":"empty","role":"raider","cue":"crack","actions":[
				{"do":"rule_change","owner":"chest","key":"stock","amount":-2},{"do":"rule_change","key":"loot","amount":1},{"do":"rule_change","key":"destroyed","amount":1}]},
			"restock":{"state":"empty","next":"locked","role":"keeper","restock":true,"actions":[
				{"do":"rule_change","key":"stock","amount":-2},{"do":"rule_change","owner":"chest","key":"stock","amount":2,"max":2}]}}}]})"));
	auto Intent = [](const TCHAR* User, const TCHAR* Role, const TCHAR* Verb, int32 Revision)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Request = FString::Printf(TEXT("%s_%d"),Verb,Revision);
		R.Issuer = User;
		R.Input = FString::Printf(TEXT(R"({"do":"interaction_input","activation":"%s","tap":"%s","object":"chest","generation":1,"revision":%d,"binding":1,"role":"%s","verified":true,"edge":"press"})"),
			*R.Request,Verb,Revision,Role);
		return R;
	};
	auto Alice = Intent(TEXT("alice"),TEXT("owner"),TEXT("unlock"),1);
	auto Bob = Intent(TEXT("bob"),TEXT("raider"),TEXT("break_lock"),1);
	auto Keeper = Intent(TEXT("keeper"),TEXT("keeper"),TEXT("restock"),1);
	auto Race = [&](const TArray<FESGRequest>& Requests)
	{
		auto Results = MakeShared<TArray<FESGResult>>();
		for (const auto& Request : Requests)
			Submit(SQL.Db.ToSharedRef(),Request,[Results](FESGResult R){ Results->Add(MoveTemp(R)); });
		SQL.Drain();
		int32 Winners = 0;
		for (const auto& Result : *Results)
		{
			TestTrue(TEXT("Final answer ") + Result.Reason,Result.bTerminal);
			if (Result.bAccepted) ++Winners;
			else TestTrue(TEXT("Loser emitted nothing"),Result.Events.IsEmpty());
		}
		TestEqual(TEXT("Every participant answered"),Results->Num(),Requests.Num());
		TestEqual(TEXT("Only one transition"),Winners,1);
	};
	Race({Alice,Bob,Keeper});
	if (!SQL.Reopen()) return false;
	const auto A = SQL.Run(Alice);
	const auto B = SQL.Run(Bob);
	if (!TestTrue(TEXT("Lost reply returned privately without republishing"),A.bReplay && B.bReplay && A.bAccepted!=B.bAccepted && A.Events.IsEmpty() && B.Events.IsEmpty())) return false;
	auto Winner = A.bAccepted ? Alice : Bob;
	const auto Receipt = FString::Printf(TEXT(R"({"do":"interaction_outcome","attempt":"%s"})"),*Winner.Request);
	SQL.Send(TEXT("inspect"),*Receipt,0,TEXT("unknown_attempt"),TEXT("keeper"));
	SQL.Send(TEXT("own"),*Receipt,0,TEXT(""),*Winner.Issuer);
	Winner.Disclose = [](){ return false; };
	const auto Private = SQL.Run(Winner);
	TestTrue(TEXT("Disclosure checked on replay"),Private.bReplay && Private.Output.IsEmpty() && Private.Reason==TEXT("private"));
	Alice.Request = TEXT("late_alice");
	Bob.Request = TEXT("late_bob");
	// New activation IDs force both stale callers through current state checks.
	Alice.Input.ReplaceInline(TEXT("unlock_1"),TEXT("late_alice"));
	Bob.Input.ReplaceInline(TEXT("break_lock_1"),TEXT("late_bob"));
	Race({Alice,Bob,Intent(TEXT("keeper"),TEXT("keeper"),TEXT("restock"),2)});
	if (!SQL.Reopen()) return false;
	const auto State = Parse(SQL.Send(TEXT("restored"),TEXT(R"({"do":"interaction_read","object":"chest"})")).Output);
	TestTrue(TEXT("Relocked for cycle two"),Str(*State,TEXT("state"))==TEXT("locked") && Int(*State,TEXT("cycle"))==2 && Int(*State,TEXT("revision"))==3);
	auto Amount = [&](const TCHAR* Owner, const TCHAR* Key)
	{
		const auto Body = FString::Printf(TEXT(R"({"do":"rule_read","owner":"%s","key":"%s"})"),Owner,Key);
		return Int(*Parse(SQL.Send(*FString::Printf(TEXT("check_%s_%s"),Owner,Key),*Body).Output),TEXT("value"),-1);
	};
	TestEqual(TEXT("Charge only on unlock"),Amount(TEXT("alice"),TEXT("key")),A.bAccepted ? int64(0) : int64(1));
	const int64 Loot = Amount(TEXT("alice"),TEXT("loot"))+Amount(TEXT("bob"),TEXT("loot"));
	const int64 Destroyed = Amount(TEXT("bob"),TEXT("destroyed"));
	TestTrue(TEXT("No creation or loss"),Loot+Destroyed==2 && Amount(TEXT("chest"),TEXT("stock"))==2 && Amount(TEXT("keeper"),TEXT("stock"))==0);
	const auto End = Parse(SQL.Send(TEXT("done"),TEXT(R"({"do":"interaction_recover"})")).Output);
	TestEqual(TEXT("No orphaned claims"),Int(*End,TEXT("pending"),-1),int64(0));
	return true;
}
#endif
