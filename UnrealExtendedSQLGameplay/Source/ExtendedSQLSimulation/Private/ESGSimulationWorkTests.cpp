// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationJobBoard,TEXT("UnrealExtendedSQLGameplay.Simulation.JobBoard"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationJobBoard::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("open"),TEXT(R"({"do":[
		{"do":"simulation_register","agent":"ada","generation":1,"role":"porter","skill":5},
		{"do":"simulation_register","agent":"bob","generation":1,"role":"porter","skill":5},
		{"do":"simulation_offer","job":"crate","priority":1,"role":"porter","skill":4,"duration":100,
		 "duty":"load","interruptible":true,"deadline":150,"actions":[{"do":"rule_change","key":"pay","amount":5}]},
		{"do":"simulation_offer","job":"heavy","priority":7,"skill":7,"duration":100,"duty":"lift"},
		{"do":"simulation_offer","job":"late","priority":1,"duration":100,"deadline":80,"duty":"express"},
		{"do":"simulation_offer","job":"inspect","priority":8,"duration":10,"duty":"check","requires":["crate"],
		 "compensate":[{"do":"rule_change","key":"compensation","amount":1}]}
	]})"));
	const FString Choice = TEXT(R"({"do":"simulation_assign_job","agent":"ada","generation":1,"token":1,
		"offers":{"crate":{"revision":1,"reachable":true,"cost":2}}})");
	SQL.Send(TEXT("blocked"),*Choice.Replace(TEXT("crate"),TEXT("inspect")),0,TEXT("dependency"));
	SQL.Send(TEXT("late"),*Choice.Replace(TEXT("crate"),TEXT("late")),0,TEXT("too_late"));
	auto Replies = MakeShared<TArray<FESGResult>>();
	for (const auto* Agent : {TEXT("ada"),TEXT("bob")})
	{
		FESGRequest R;
		R.Scope=TEXT("test_world");
		R.Request=Agent;
		R.Issuer=Agent;
		R.Input=Choice.Replace(TEXT("ada"),Agent);
		Submit(SQL.Db.ToSharedRef(),R,[Replies](FESGResult Result){ Replies->Add(MoveTemp(Result)); });
	}
	SQL.Drain();
	if (!TestTrue(TEXT("One assignment on the last opening"),Replies->Num()==2 &&
		(*Replies)[0].bAccepted!=(*Replies)[1].bAccepted && (*Replies)[(*Replies)[0].bAccepted ? 1 : 0].Reason==TEXT("stale_offer"))) return false;
	const auto Job = Parse(SQL.Send(TEXT("job"),TEXT(R"({"do":"simulation_read","job":"crate"})")).Output);
	const auto Agent = Str(*Job,TEXT("agent"));
	const auto ForWorker = [&](const TCHAR* Body){ return FString(Body).Replace(TEXT("worker"),*Agent); };
	SQL.Send(TEXT("rush"),TEXT(R"({"do":"simulation_offer","job":"breakdown","priority":3,"duration":10,"duty":"repair","deadline":90})"),30);
	const auto Urgent = ForWorker(TEXT(R"({"do":"simulation_assign_job","agent":"worker","generation":1,"token":2,"safe":true,
		"offers":{"heavy":{"revision":1,"reachable":true},"breakdown":{"revision":1,"reachable":true,"cost":20}}})"));
	SQL.Send(TEXT("unsafe"),*Urgent.Replace(TEXT("\"safe\":true"),TEXT("\"safe\":false")),30,TEXT("unsafe_interrupt"));
	const auto Picked = Parse(SQL.Send(TEXT("interrupt"),*Urgent,30).Output);
	TestTrue(TEXT("Explain the strongest rejected offer"),Str(*Picked,TEXT("job"))==TEXT("breakdown") &&
		Str(*Picked,TEXT("alternative"))==TEXT("heavy") && Str(*Picked,TEXT("reason"))==TEXT("unqualified") &&
		Int(*Picked,TEXT("score"))==2999980 && Int(*Picked,TEXT("token"))==4);
	if (!SQL.Reopen()) return false;
	const auto Paused = Parse(SQL.Send(TEXT("remaining"),TEXT(R"({"do":"simulation_read","job":"crate"})"),31).Output);
	TestTrue(TEXT("Preemption preserves unperformed work"),Str(*Paused,TEXT("state"))==TEXT("paused") && Int(*Paused,TEXT("remaining"))==70);
	const auto Repair = ForWorker(TEXT(R"({"do":"simulation_work","agent":"worker","generation":1,"token":4,"job":"breakdown",
		"revision":2,"action":"complete","verified":true})"));
	SQL.Send(TEXT("early"),*Repair,39,TEXT("unfinished"));
	SQL.Send(TEXT("complete"),*Repair,40);
	const auto Resume = ForWorker(TEXT(R"({"do":"simulation_work","agent":"worker","generation":1,"token":5,
		"job":"crate","revision":3,"action":"resume","verified":true})"));
	SQL.Send(TEXT("paths"),*Resume.Replace(TEXT("true"),TEXT("false")),45,TEXT("cannot_resume"));
	SQL.Send(TEXT("resume"),*Resume,45);
	const auto Done = ForWorker(TEXT(R"({"do":"simulation_work","agent":"worker","generation":1,"token":6,
		"job":"crate","revision":4,"action":"complete","verified":true})"));
	SQL.Send(TEXT("not_enough"),*Done,114,TEXT("unfinished"));
	SQL.Send(TEXT("finish"),*Done,115);
	if (!SQL.Reopen()) return false;
	TestTrue(TEXT("Lost completion receipt"),SQL.Send(TEXT("finish"),*Done,116).bReplay);
	SQL.Send(TEXT("again"),*Done,116,TEXT("stale_offer"));
	SQL.Send(TEXT("follow"),*ForWorker(TEXT(R"({"do":"simulation_assign_job","agent":"worker","generation":1,"token":7,
		"offers":{"inspect":{"revision":1,"reachable":true}}})")),116);
	const auto Cancel = ForWorker(TEXT(R"({"do":"simulation_work","agent":"worker","generation":1,"token":8,"job":"inspect",
		"revision":2,"action":"cancel"})"));
	SQL.Send(TEXT("cancel"),*Cancel,117);
	SQL.Send(TEXT("repeated_cancel"),*Cancel,117,TEXT("stale_offer"));
	SQL.Send(TEXT("verify"),TEXT(R"({"when":[{"ask":"rule_fact","key":"pay","is":5},
		{"ask":"rule_fact","key":"compensation","is":1}],"do":"simulation_read","job":"crate"})"),117);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationPrivateHolds,TEXT("UnrealExtendedSQLGameplay.Simulation.ProductionHolds"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationPrivateHolds::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("open"),TEXT(R"({"do":[
		{"do":"simulation_production","resource":"tray","generation":1,"owner":"alice","action":"open","unit":"part","balance":10},
		{"do":"simulation_production","resource":"tray","generation":1,"operation":"order","action":"hold","recipient":"alice",
			"amount":4,"ttl":10,"revision":1},
		{"do":"simulation_production","resource":"tray","generation":1,"operation":"second","action":"hold","recipient":"alice",
			"amount":6,"ttl":8,"revision":2},
		{"do":"simulation_production","resource":"tray","generation":1,"operation":"first","action":"append","amount":3},
		{"do":"simulation_production","resource":"tray","generation":1,"operation":"tail","action":"append","amount":2}
	]})"));
	const TCHAR* Inspect = TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"inspect"})");
	const auto Initial = Parse(SQL.Send(TEXT("initial"),Inspect).Output);
	TestTrue(TEXT("Show production separately from committed availability"),Int(*Initial,TEXT("display"))==15 &&
		Int(*Initial,TEXT("held"))==10 && Int(*Initial,TEXT("available"))==0 && Int(*Initial,TEXT("revision"))==5);
	const FString Take = TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"operation":"take","action":"withdraw",
		"recipient":"alice","amount":4,"applied":0,"through":1,"hold":"order","space":true,"revision":5})");
	SQL.Send(TEXT("foreign"),*Take,1,TEXT("wrong_owner"),TEXT("bob"));
	SQL.Send(TEXT("old"),*Take.Replace(TEXT("\"revision\":5"),TEXT("\"revision\":4")),1,TEXT("stale_production"));
	SQL.Send(TEXT("unheld"),*Take.Replace(TEXT("\"hold\":\"order\","),TEXT("")),1,TEXT("transfer_blocked"));
	SQL.Send(TEXT("full"),*Take.Replace(TEXT("true"),TEXT("false")),1,TEXT("transfer_blocked"));
	const auto Withdraw = SQL.Send(TEXT("debit"),*Take,1);
	const TCHAR* Close = TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"operation":"seal","action":"close","applied":1})");
	SQL.Send(TEXT("held"),Close,7,TEXT("outstanding_hold"));
	// Fault injection in the disposable world. Keep the per-stream operation evidence.
	FESQLCommand Clear;
	auto& Prune = Clear.Statements.AddDefaulted_GetRef();
	Prune.Sql = TEXT("DELETE FROM rule_receipt WHERE scope='test_world' AND issuer='alice' AND request='debit'");
	Prune.ExpectedChanges=1;
	auto Removed = MakeShared<bool>(false);
	SQL.Db->Write(MoveTemp(Clear),[Removed](FESQLResult Reply){ *Removed=Reply.IsSuccess(); });
	SQL.Drain();
	if (!TestTrue(TEXT("Lost outer receipt"),*Removed) || !SQL.Reopen()) return false;
	const auto Old = SQL.Send(TEXT("debit"),*Take,7);
	TestTrue(TEXT("Business receipt proves transfer after request pruning"),!Old.bReplay && Old.Output==Withdraw.Output && Old.Events.IsEmpty());
	const auto Closed = Parse(SQL.Send(TEXT("seal"),Close,8).Output);
	TestTrue(TEXT("Expiry releases second hold at equality"),Int(*Closed,TEXT("balance"))==11 &&
		Int(*Closed,TEXT("held"))==0 && Int(*Closed,TEXT("pending"))==0);
	SQL.Send(TEXT("take_home"),TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,
		"operation":"pickup","action":"pickup","recipient":"alice","applied":2,"space":true})"),8);
	TestEqual(TEXT("No repeated debit or lost tail"),Int(*Parse(SQL.Send(TEXT("balance"),Inspect,8).Output),TEXT("credited")),int64(15));
	return true;
}
#endif
