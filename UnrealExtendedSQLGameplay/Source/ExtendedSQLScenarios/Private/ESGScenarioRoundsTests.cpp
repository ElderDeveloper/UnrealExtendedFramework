// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioAuthority.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "Misc/ScopeExit.h"

namespace ESG::Scenarios::Tests
{
using FDatabase = ESG::Tests::FSQLFixture;

static FESGRequest Request(const FString& Key, const FString& Body, int64 Now = 0)
{
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("alice");
	R.Input = Body;
	R.Request = Key;
	R.Now = Now;
	return R;
}

static TArray<FESGResult> Race(FDatabase& SQL, const FESGRequest& First, const FESGRequest& Second)
{
	auto Replies = MakeShared<TArray<FESGResult>>();
	for (const auto& R : {First,Second})
		Submit(SQL.Db.ToSharedRef(), R, [Replies](FESGResult Reply){ Replies->Add(MoveTemp(Reply)); });
	SQL.Drain();
	return *Replies;
}

// Fault injection confined to disposable databases. The operation ledger must
// protect payments even if every request receipt is lost.
static bool Prune(FDatabase& SQL)
{
	FESQLCommand Clear;
	Clear.Statements.AddDefaulted_GetRef().Sql = TEXT("DELETE FROM rule_receipt WHERE scope='test_world'");
	auto Response = MakeShared<FESQLResult>();
	SQL.Db->Write(MoveTemp(Clear), [Response](FESQLResult R){ *Response = MoveTemp(R); });
	SQL.Drain();
	return SQL.Test.TestTrue(TEXT("Prune request history ") + Response->Message, Response->IsSuccess());
}

static FString Bound(const FString& Authority, const TCHAR* Body, int64 Epoch)
{
	auto Plan = Parse(Body);
	auto Bind = [&](FJsonObject& Action)
	{
		Action.SetStringField(TEXT("authority"), Authority);
		Action.SetNumberField(TEXT("epoch"), Epoch);
	};
	if (!Arr(*Plan, TEXT("do")).IsEmpty())
	{
		for (const auto& V : Arr(*Plan, TEXT("do"))) Bind(*V->AsObject());
	}
	else Bind(*Plan);
	return Json(*Plan);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioEscrow, TEXT("UnrealExtendedSQLGameplay.Scenarios.RoundEscrow"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioEscrow::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Scenarios::Tests;
	FDatabase SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("start"), TEXT(R"({"do":[
		{"do":"rule_fact","key":"gold","value":60},
		{"do":"rule_fact","owner":"house","key":"gold","value":7},
		{"do":"scenario_create","run":"cup","seats":2},
		{"do":"scenario_join","run":"cup","participant":"pilot","roster":1}
	]})"));
	SQL.Send(TEXT("watch"), TEXT(R"({"do":"scenario_join","run":"cup","participant":"viewer","roster":2,"role":"spectator"})"), 0, TEXT(""), TEXT("bob"));
	SQL.Send(TEXT("watch_ready"), TEXT(R"({"do":"scenario_ready","run":"cup","participant":"viewer","roster":3})"), 0, TEXT(""), TEXT("bob"));
	SQL.Send(TEXT("open"), TEXT(R"({"do":[
		{"do":"scenario_ready","run":"cup","participant":"pilot","roster":3},
		{"do":"scenario_start","run":"cup","roster":3},
		{"do":"scenario_open_round","run":"cup","round":"heat","asset":"gold","cutoff":20,"fee_bps":1000,"per_member":4,
			"sponsor":7,"funding":[{"do":"rule_change","owner":"house","key":"gold","amount":-7}]},
		{"do":"scenario_open_round","run":"cup","round":"next","asset":"gold","cutoff":50}
	]})"));
	SQL.Send(TEXT("spectator"), TEXT(R"({"do":"scenario_stake","run":"cup","round":"heat","participant":"viewer","stake":"observer","debit":"observer_debit","amount":10,"choice":"red"})"),
		0, TEXT("ineligible_member"), TEXT("bob"));
	const auto Early = Request(TEXT("early"), TEXT(R"({"do":"scenario_stake","run":"cup","round":"heat","participant":"pilot","stake":"early","debit":"pay_a","amount":10,"choice":"red"})"));
	const auto Late = Request(TEXT("late"), TEXT(R"({"do":"scenario_stake","run":"cup","round":"heat","participant":"pilot","stake":"late","debit":"pay_b","amount":10,"choice":"red"})"));
	const auto Debits = Race(SQL, Early, Late);
	if (!TestTrue(TEXT("Both debits bound independently"), Debits.Num() == 2 && Debits[0].bAccepted && Debits[1].bAccepted)) return false;
	SQL.Send(TEXT("reuse"), TEXT(R"({"do":"scenario_stake","run":"cup","round":"next","participant":"pilot","stake":"extra","debit":"pay_b","amount":10,"choice":"red"})"), 0, TEXT("stake_conflict"));
	SQL.Send(TEXT("local"), TEXT(R"({"do":[
		{"do":"scenario_stake","run":"cup","round":"heat","participant":"pilot","stake":"win","debit":"pay_c","amount":10,"choice":"red","payment":[{"do":"rule_change","key":"gold","amount":-10}]},
		{"do":"scenario_stake","run":"cup","round":"heat","participant":"pilot","stake":"lose","debit":"pay_d","amount":10,"choice":"green","payment":[{"do":"rule_change","key":"gold","amount":-10}]}
	]})"));
	SQL.Send(TEXT("overflow"), TEXT(R"({"do":"scenario_stake","run":"cup","round":"heat","participant":"pilot","stake":"extra","debit":"pay_extra","amount":10,"choice":"red"})"), 0, TEXT("stake_limit"));
	SQL.Send(TEXT("mismatch"), TEXT(R"({"do":"scenario_confirm_debit","run":"cup","round":"next","participant":"pilot","stake":"early","debit":"pay_a","amount":10,"paid":true})"),
		19, TEXT("stake_mismatch"));
	SQL.Send(TEXT("rollback"), TEXT(R"({"do":[
		{"do":"scenario_confirm_debit","stake":"early","debit":"pay_a","participant":"pilot","amount":10,"paid":true},
		{"do":"rule_change","key":"space","amount":-1}
	]})"), 19, TEXT("insufficient"));
	const auto Pending = SQL.Send(TEXT("poll"), TEXT(R"({"do":"scenario_claim_status","stake":"early"})"), 19);
	TestEqual(TEXT("Confirmation rolled back"), Str(*Parse(Pending.Output),TEXT("state")), FString(TEXT("pending")));
	SQL.Send(TEXT("confirmed"), TEXT(R"({"do":[
		{"do":"rule_change","key":"gold","amount":-10},
		{"do":"scenario_confirm_debit","stake":"early","debit":"pay_a","participant":"pilot","amount":10,"paid":true}
	]})"), 19);
	SQL.Send(TEXT("too_soon"), TEXT(R"({"do":"scenario_lock_round","run":"cup","round":"heat"})"), 19, TEXT("round_closed"));
	SQL.Send(TEXT("locked"), TEXT(R"({"do":"scenario_lock_round","run":"cup","round":"heat","revision":6})"), 20);
	SQL.Send(TEXT("busy"), TEXT(R"({"do":"scenario_settle","run":"cup","success":true})"), 20, TEXT("round_unresolved"));
	SQL.Send(TEXT("stale"), TEXT(R"({"do":"scenario_void_round","run":"cup","round":"heat","revision":6})"), 20, TEXT("stale_round"));
	const auto Result = SQL.Send(TEXT("settle"), TEXT(R"({"do":"scenario_settle_round","run":"cup","round":"heat","revision":7,"winners":["red","blue"]})"), 20);
	const auto Summary = Parse(Result.Output);
	TestTrue(TEXT("Conserved sponsor, paid winners and fee"), Int(*Summary, TEXT("total")) == 30 && Int(*Summary, TEXT("claims")) == 34 &&
		Int(*Summary, TEXT("retained")) == 0 && Int(*Summary, TEXT("fee")) == 3);
	SQL.Send(TEXT("late_paid"), TEXT(R"({"do":[
		{"do":"rule_change","key":"gold","amount":-10},
		{"do":"scenario_confirm_debit","stake":"late","debit":"pay_b","participant":"pilot","amount":10,"paid":true}
	]})"), 20);
	const auto Zero = Parse(SQL.Send(TEXT("loss"), TEXT(R"({"do":"scenario_claim_status","stake":"lose"})"), 20).Output);
	TestTrue(TEXT("Recorded zero payout"), Int(*Zero,TEXT("claim"),-1) == 0 && Str(*Zero,TEXT("disposition")) == TEXT("loss"));
	SQL.Send(TEXT("privacy"), TEXT(R"({"do":"scenario_claim_status","stake":"early"})"), 20, TEXT("claim_unavailable"), TEXT("bob"));
	const auto Public = Parse(SQL.Send(TEXT("summary"), TEXT(R"({"do":"scenario_round_status","run":"cup","round":"heat"})"), 20, TEXT(""), TEXT("bob")).Output);
	TestTrue(TEXT("Redacted summary counts late money once"), !Public->HasField(TEXT("stakes")) && !Public->HasField(TEXT("entrants")) &&
		Int(*Public, TEXT("late_refunds")) == 10 && Int(*Public, TEXT("claims")) == 34);
	const TCHAR* Blocked = TEXT(R"({"do":"scenario_claim","stake":"early","asset":"gold","amount":17,"payment":[
		{"do":"rule_change","key":"gold","amount":17},{"do":"rule_change","key":"space","amount":-1}]})");
	SQL.Send(TEXT("blocked"), Blocked, 20, TEXT("insufficient"));
	TestEqual(TEXT("Blocked claim stays due"), Int(*Parse(SQL.Send(TEXT("check"), TEXT(R"({"do":"rule_read","key":"gold"})"), 20).Output), TEXT("value")), int64(20));
	SQL.Send(TEXT("void"), TEXT(R"({"do":[
		{"do":"scenario_stake","run":"cup","round":"next","participant":"pilot","stake":"held","debit":"pay_e","amount":5,"choice":"red","payment":[{"do":"rule_change","key":"gold","amount":-5}]},
		{"do":"scenario_stake","run":"cup","round":"next","participant":"pilot","stake":"cancel","debit":"pay_f","amount":5,"choice":"green"},
		{"do":"scenario_cancel_debit","stake":"cancel","debit":"pay_f"},
		{"do":"scenario_void_round","run":"cup","round":"next"},
		{"do":"scenario_open_round","run":"cup","round":"next","attempt":2,"asset":"gold","cutoff":30},
		{"do":"scenario_member","run":"cup","participant":"pilot","action":"disconnect","life":1}
	]})"), 21);
	if (!SQL.Reopen() || !Prune(SQL)) return false;
	SQL.Send(TEXT("original"), TEXT(R"({"do":"scenario_confirm_debit","stake":"late","debit":"pay_b","participant":"pilot","amount":10,"paid":true})"), 22);
	SQL.Send(TEXT("next_paid"), TEXT(R"({"do":[
		{"do":"rule_change","key":"gold","amount":-5},
		{"do":"scenario_confirm_debit","stake":"cancel","debit":"pay_f","attempt":1,"participant":"pilot","amount":5,"paid":true}
	]})"), 22);
	SQL.Send(TEXT("return"), TEXT(R"({"do":[
		{"do":"scenario_member","run":"cup","participant":"pilot","action":"reconnect","life":1},
		{"do":"rule_change","key":"space","amount":1}
	]})"), 22);
	SQL.Send(TEXT("room"), Blocked, 22);
	SQL.Send(TEXT("duplicate_claim"), Blocked, 22, TEXT("claim_unavailable"));
	SQL.Send(TEXT("rest"), TEXT(R"({"do":[
		{"do":"scenario_claim","stake":"win","asset":"gold","amount":17,"payment":[{"do":"rule_change","key":"gold","amount":17}]},
		{"do":"scenario_claim","stake":"late","asset":"gold","amount":10,"payment":[{"do":"rule_change","key":"gold","amount":10}]},
		{"do":"scenario_claim","stake":"held","asset":"gold","amount":5,"payment":[{"do":"rule_change","key":"gold","amount":5}]},
		{"do":"scenario_claim","stake":"cancel","asset":"gold","amount":5,"payment":[{"do":"rule_change","key":"gold","amount":5}]}
	]})"), 22);
	const auto Terminals = Race(SQL,
		Request(TEXT("settle_last"),TEXT(R"({"do":"scenario_settle_round","run":"cup","round":"next","attempt":2,"revision":1,"winner":"green"})"),30),
		Request(TEXT("void_last"),TEXT(R"({"do":"scenario_void_round","run":"cup","round":"next","attempt":2,"revision":1})"),30));
	if (!TestTrue(TEXT("One disposition wins"),Terminals.Num()==2 && Terminals[0].bAccepted != Terminals[1].bAccepted)) return false;
	for (const auto& Outcome : Terminals)
	{
		if (!Outcome.bAccepted) TestEqual(TEXT("Loser saw a changed round"), Outcome.Reason, FString(TEXT("stale_round")));
		else TestEqual(TEXT("Late debit stayed on voided attempt"), Int(*Parse(Outcome.Output), TEXT("late_refunds")), int64(0));
	}
	SQL.Send(TEXT("close"), TEXT(R"({"do":"scenario_settle","run":"cup","success":true})"), 30);
	if (!SQL.Reopen()) return false;
	const auto Balance = SQL.Send(TEXT("balance"), TEXT(R"({"do":"rule_read","key":"gold"})"), 31);
	TestEqual(TEXT("60 initial plus 7 sponsor less 3 fee"), Int(*Parse(Balance.Output), TEXT("value")), int64(64));
	TestEqual(TEXT("One settlement per draw"), Int(*Parse(SQL.Send(TEXT("events"), TEXT(R"({"do":"rule_count","event":"round_settled"})"),31).Output),TEXT("count")), int64(3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioDelivery, TEXT("UnrealExtendedSQLGameplay.Scenarios.RestoredDelivery"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioDelivery::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Scenarios::Tests;
	FDatabase SQL(*this), First(*this), Second(*this);
	if (!SQL.Open()) return false;
	const auto Session = SQL.Db.ToSharedRef();
	const auto Original = ScenarioAuthority(Session);
	const TCHAR* Begin = TEXT(R"({"do":[
		{"do":"scenario_create","run":"league"},
		{"do":"scenario_join","run":"league","participant":"pilot","roster":1},
		{"do":"scenario_ready","run":"league","participant":"pilot","roster":2},
		{"do":"scenario_start","run":"league","roster":2},
		{"do":"scenario_open_round","run":"league","round":"race","asset":"gold","cutoff":10},
		{"do":"scenario_stake","run":"league","round":"race","participant":"pilot","stake":"ticket","debit":"charge_ticket","amount":10,"choice":"red","provider":"bank","version":3}
	]})");
	if (!SQL.Send(TEXT("start"), *Bound(Original, Begin, 1)).bAccepted) return false;
	int32 Sends = 0;
	auto Send = [&](const FJsonObject& Event)
	{
		++Sends;
		const auto* Data = Obj(Event, TEXT("payload"));
		TestTrue(TEXT("Frozen recipient and amount"), Data && Str(*Data, TEXT("player")) == TEXT("alice") &&
			Str(*Data, TEXT("stake")) == TEXT("ticket") && Int(*Data, TEXT("amount")) == 10);
	};
	const auto Charge = Bound(Original, TEXT(R"({"do":"scenario_dispatch","stake":"ticket","delivery":"charge_ticket","direction":"charge","provider":"bank","version":3})"), 1);
	const auto Sent = SQL.Send(TEXT("charge"), *Charge);
	ScenarioDispatches(Session, Sent, Send);
	ScenarioDispatches(Session, SQL.Send(TEXT("charge"), *Charge), Send);
	TestEqual(TEXT("Dispatch replay ignored"), Sends, 1);
	if (!Prune(SQL)) return false;
	SQL.Send(TEXT("charge"), *Charge, 1, TEXT("reconcile_first"));
	SQL.Send(TEXT("unknown"), *Bound(Original, TEXT(R"({"do":"scenario_reconcile","stake":"ticket","direction":"charge","delivery":"charge_ticket","provider":"bank","version":3,"dispatch":1,"result":"unknown"})"), 1), 1);
	SQL.Send(TEXT("blocked"), *Charge, 1, TEXT("reconcile_first"));
	SQL.Send(TEXT("override"), *Bound(Original, TEXT(R"({"do":"scenario_confirm_debit","stake":"ticket","debit":"charge_ticket","participant":"pilot","amount":10,"paid":true})"), 1), 1, TEXT("reconcile_first"));
	SQL.Send(TEXT("blind"), *Bound(Original, TEXT(R"({"do":"scenario_reconcile","stake":"ticket","direction":"charge","delivery":"charge_ticket","provider":"bank","version":3,"dispatch":1,"result":"paid"})"),1),1,TEXT("missing_evidence"));
	const auto Paid = Bound(Original, TEXT(R"({"do":"scenario_reconcile","stake":"ticket","direction":"charge","delivery":"charge_ticket","provider":"bank","version":3,"dispatch":1,"result":"paid","evidence":"bank_debit"})"), 1);
	SQL.Send(TEXT("proof"), *Paid, 2);
	if (!Prune(SQL)) return false;
	auto Verified = SQL.Send(TEXT("proof"), *Paid, 2);
	TestTrue(TEXT("Debit evidence survives lost receipt"), !Verified.bReplay && Str(*Parse(Verified.Output), TEXT("state")) == TEXT("held"));
	const TCHAR* Close = TEXT(R"({"do":[
		{"do":"scenario_lock_round","run":"league","round":"race"},
		{"do":"scenario_settle_round","run":"league","round":"race","winner":"red"},
		{"do":"scenario_queue_claim","stake":"ticket","asset":"gold","amount":10,"delivery":"prize_ticket","provider":"bank","version":3},
		{"do":"scenario_settle","run":"league","success":true}
	]})");
	if (!SQL.Send(TEXT("queue"), *Bound(Original, Close, 1), 10).bAccepted) return false;
	// The writer of a session is known to the host alone. Only the instruction to send names it.
	auto Leaks = MakeShared<FESQLResult>();
	FESQLStatement Search;
	Search.Sql = TEXT("SELECT count(*) FROM rule_event WHERE event<>'scenario_dispatch_ready' AND instr(payload,:writer)>0");
	Search.Parameters.Add(TEXT("writer"),FESQLValue::Text(Original));
	Session->Read(MoveTemp(Search),[Leaks](FESQLResult R){ *Leaks = MoveTemp(R); });
	SQL.Drain();
	TestTrue(TEXT("No writer in the history"),Leaks->IsSuccess() && Leaks->Rows.Num()==1 && Leaks->Rows[0][0].IntegerValue==0);
	const TCHAR* Local = TEXT(R"({"do":"scenario_claim","stake":"ticket","asset":"gold","amount":10,"payment":[{"do":"rule_fact","key":"gold","value":10}]})");
	SQL.Send(TEXT("local"), *Bound(Original, Local, 1), 10, TEXT("claim_unavailable"));
	// Capture the same pending prize twice, before dispatch on the live authority.
	for (auto* Copy : {&First, &Second})
	{
		auto Result = MakeShared<FESQLResult>();
		Session->CopyTo(Copy->Profile.Path, [Result](FESQLResult R){ *Result = MoveTemp(R); });
		SQL.Drain();
		if (!TestTrue(TEXT("Capture pending claim ") + Result->Message, Result->IsSuccess())) return false;
		Copy->Profile.InitialSchema.Reset();
		Copy->Profile.OpenMode = EESQLOpenMode::OpenExisting;
	}
	const TCHAR* Prize = TEXT(R"({"do":"scenario_dispatch","stake":"ticket","delivery":"prize_ticket","direction":"credit","provider":"bank","version":3})");
	auto Preview = Request(TEXT("prize"), Bound(Original, Prize, 1), 11);
	Preview.bPreview = true;
	const auto Previewed = SQL.Run(Preview);
	TestTrue(TEXT("Existing claim preview has no payload"), Previewed.bAccepted && !Previewed.bTerminal && Previewed.Events.IsEmpty() && !Previewed.Output.Contains(TEXT("payload")));
	ScenarioDispatches(Session, Previewed, Send);
	TestEqual(TEXT("Preview did not dispatch"), Sends, 1);
	Preview.bPreview = false;
	const auto Payout = SQL.Run(Preview);
	ScenarioDispatches(Session, Payout, Send);
	TestEqual(TEXT("One prize sent"), Sends, 2);
	Preview.bPreview = true;
	ScenarioDispatches(Session, SQL.Run(Preview), Send);
	TestEqual(TEXT("Preview of existing receipt ignored"), Sends, 2);
	if (!Prune(SQL) || !SQL.Reopen()) return false;
	SQL.Send(TEXT("stale"), *Bound(Original, Prize, 1), 12, TEXT("stale_authority"));

	const TCHAR* Rebind = TEXT(R"({"do":"scenario_rebind","run":"league"})");
	const TCHAR* Lookup = TEXT(R"({"do":"scenario_claim_status","stake":"ticket"})");
	FString Prior;
	TSharedPtr<FJsonObject> PendingView;
	for (auto* Copy : {&SQL, &First, &Second})
	{
		if (Copy != &SQL && (!Copy->Open() || !Prune(*Copy))) return false;
		const auto Current = ScenarioAuthority(Copy->Db.ToSharedRef());
		TestTrue(TEXT("New authority per restored session"), Current != Original && Current != Prior);
		const auto Rebound = Copy->Send(TEXT("rebind"), *Bound(Current, Rebind, 1), 12);
		TestEqual(TEXT("Same numeric epoch after each restore"), Int(*Parse(Rebound.Output), TEXT("epoch")), int64(2));
		const auto View = Copy->Send(TEXT("view"),*Bound(Current,TEXT(R"({"do":"scenario_read","run":"league"})"),2),12);
		const auto Visible = Parse(View.Output);
		TestTrue(TEXT("View fence is safe to publish"),!View.Output.Contains(Current) && Visible->HasField(TEXT("projection")));
		if (PendingView) TestFalse(TEXT("Reject another restored world's in-flight projection"),ScenarioViewCurrent(*PendingView,*Visible));
		PendingView = Visible;
		ScenarioDispatches(Copy->Db.ToSharedRef(), Payout, Send);
		Copy->Send(TEXT("wrong"), *Bound(Original, Prize, 1), 12, TEXT("stale_authority"));
		if (!Prior.IsEmpty()) Copy->Send(TEXT("sibling"), *Bound(Prior, Lookup, 2), 12, TEXT("stale_authority"));
		Copy->Send(TEXT("pending"), *Bound(Current, Prize, 2), 12, TEXT("reconcile_first"));
		const TCHAR* Proof = Copy == &SQL ?
			TEXT(R"({"do":"scenario_reconcile","stake":"ticket","delivery":"prize_ticket","direction":"credit","provider":"bank","version":3,"dispatch":1,"result":"paid","evidence":"bank_credit"})") :
			TEXT(R"({"do":"scenario_reconcile","stake":"ticket","delivery":"prize_ticket","direction":"credit","provider":"bank","version":3,"dispatch":0,"result":"paid","evidence":"bank_credit"})");
		const auto Payment = Bound(Current, Proof, 2);
		auto Restored = Copy->Send(TEXT("found"), *Payment, 12);
		ScenarioDispatches(Copy->Db.ToSharedRef(), Restored, Send);
		TestTrue(TEXT("Status lookup completed original payment"), Bool(*Parse(Restored.Output),TEXT("delivered")));
		if (!Prune(*Copy)) return false;
		const auto Retry = Copy->Send(TEXT("found"), *Payment, 13);
		TestTrue(TEXT("Domain answer survives pruned history"), !Retry.bReplay && Retry.Output == Restored.Output);
		Copy->Send(TEXT("again"), *Bound(Current, Prize, 2), 13, TEXT("reconcile_first"));
		Copy->Send(TEXT("second_claim"), *Bound(Current, Local, 2), 13, TEXT("claim_unavailable"));
		const auto State = Parse(Copy->Send(TEXT("inspect"), *Bound(Current, Lookup, 2), 13).Output);
		TestTrue(TEXT("Paid with no private provider data"), Str(*State,TEXT("state")) == TEXT("paid") &&
			!State->HasField(TEXT("credit")) && !State->HasField(TEXT("debit")));
		Prior = Current;
	}
	TestEqual(TEXT("One debit and one prize across all recoveries"), Sends, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioRoster, TEXT("UnrealExtendedSQLGameplay.Scenarios.RosterAuthority"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioRoster::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Scenarios::Tests;
	FDatabase SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("create"), TEXT(R"({"do":[
		{"do":"scenario_create","run":"survey","seed":72,"seats":2,"teams":{"sea":2,"land":1},"late_phase":"camp"},
		{"do":"scenario_join","run":"survey","participant":"pilot","team":"sea","roster":1},
		{"do":"scenario_ready","run":"survey","participant":"pilot","roster":2},
		{"do":"scenario_start","run":"survey","roster":2,"sequence":17}
	]})"));
	const TCHAR* Read = TEXT(R"({"do":"scenario_read","run":"survey"})");
	SQL.Send(TEXT("private"), Read, 0, TEXT("not_member"), TEXT("bob"));
	SQL.Send(TEXT("unsafe"), TEXT(R"({"do":"scenario_join","run":"survey","participant":"mate","team":"sea","roster":2,"phase":"combat","sequence":20})"),0,TEXT("unsafe_entry"),TEXT("bob"));
	auto Bob = Request(TEXT("bob_joins"), TEXT(R"({"do":"scenario_join","run":"survey","participant":"mate","team":"sea","roster":2,"phase":"camp","sequence":20})"));
	Bob.Issuer = TEXT("bob");
	auto Eve = Bob;
	Eve.Issuer = TEXT("eve");
	Eve.Request = TEXT("eve_joins");
	const auto Replies = Race(SQL, Bob, Eve);
	if (!TestTrue(TEXT("One last seat"), Replies.Num() == 2 && Replies[0].bAccepted != Replies[1].bAccepted)) return false;
	const auto Who = SQL.Run(Bob).bAccepted ? TEXT("bob") : TEXT("eve");
	const auto Team = Parse(SQL.Send(TEXT("team"), Read).Output);
	const auto* Teammates = Obj(*Team,TEXT("teammates"));
	TestTrue(TEXT("Only admission and life state shared"), Teammates && Str(*Teammates,TEXT("mate")) == TEXT("standing") && !Team->HasField(TEXT("definition")));
	SQL.Send(TEXT("change"), TEXT(R"({"do":"scenario_member","run":"survey","participant":"mate","action":"team","team":"land","roster":3,"life":1})"));
	const auto After = Parse(SQL.Send(TEXT("new_team"), Read).Output);
	TestTrue(TEXT("Unchanged transfer may complete"),ScenarioViewCurrent(*Team,*Team));
	TestFalse(TEXT("Cancel transfer after team changed"),ScenarioViewCurrent(*Team,*After));
	TestTrue(TEXT("Old team access revoked"), Obj(*After,TEXT("teammates")) && Obj(*After,TEXT("teammates"))->Values.IsEmpty());
	SQL.Send(TEXT("disconnect"), TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","action":"disconnect","life":1,"grace":20})"));
	SQL.Send(TEXT("revoked"), Read, 0, TEXT("not_member"));
	TestFalse(TEXT("Cancel transfer after revocation"),ScenarioViewCurrent(*After,FJsonObject()));
	auto Leader = Parse(SQL.Send(TEXT("leader"), Read, 0, TEXT(""), Who).Output);
	TestEqual(TEXT("Leader replaced"), Str(*Leader,TEXT("leader")), FString(TEXT("mate")));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("foreign"), TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","action":"reconnect","life":1})"), 1, TEXT("wrong_player"), Who);
	SQL.Send(TEXT("return"), TEXT(R"({"do":[
		{"do":"scenario_member","run":"survey","participant":"pilot","action":"reconnect","life":1},
		{"do":"scenario_member","run":"survey","participant":"pilot","action":"fall","life":1},
		{"do":"scenario_member","run":"survey","participant":"pilot","action":"revive","life":1}
	]})"),1);
	SQL.Send(TEXT("preview"), TEXT(R"({"when":[
		{"ask":"scenario_active","run":"survey","is":true},
		{"ask":"scenario_can_extract","run":"survey","participant":"pilot","life":2,"gate":true,"is":true}
	],"do":"scenario_read","run":"survey"})"),1);
	const auto Rejoined = Parse(SQL.Send(TEXT("rejoined"),Read,1).Output);
	TestFalse(TEXT("No resurrected previous connection stream"),ScenarioViewCurrent(*After,*Rejoined));
	SQL.Send(TEXT("cargo"), TEXT(R"({"do":"scenario_lot","run":"survey","participant":"pilot","asset":"ore","count":2,"lot":"ore_a"})"),1);
	SQL.Send(TEXT("stale"), TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","action":"extract","life":2,"gate":true,"inventory":1})"),1,TEXT("stale_exit"));
	SQL.Send(TEXT("gate"), TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","action":"extract","life":2,"gate":false,"inventory":2})"),1,TEXT("transition_denied"));
	SQL.Send(TEXT("fall"), TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","action":"fall","life":2})"),1);
	SQL.Send(TEXT("stale_life"), TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","action":"revive","life":1})"),1,TEXT("stale_life"));
	TestEqual(TEXT("Two distinct falls"), Int(*Parse(SQL.Send(TEXT("falls"),TEXT(R"({"do":"rule_count","event":"scenario_fallen"})"),1).Output),TEXT("count")),int64(2));
	TestEqual(TEXT("One revival"), Int(*Parse(SQL.Send(TEXT("revives"),TEXT(R"({"do":"rule_count","event":"scenario_revived"})"),1).Output),TEXT("count")),int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioViewTransfer, TEXT("UnrealExtendedSQLGameplay.Scenarios.ViewTransferSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioViewTransfer::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Scenarios::Tests;
	const auto Root=FPaths::Combine(FPlatformProcess::UserTempDir(),TEXT("ESG-Transfer-")+FGuid::NewGuid().ToString());
	if (!IFileManager::Get().MakeDirectory(*Root,true)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root,false,true); };
	FESQLSlot Slot{Root / TEXT("sailing")};
	FESQLWorldPlan Plan;
	Plan.ProfileId=TEXT("gameplay");
	Plan.Releases=Releases();
	FESQLGeneration Initial;
	if (!TestTrue(TEXT("Managed slot"),Slot.Prepare(Plan,Initial).IsSuccess())) return false;
	FDatabase SQL(*this);
	auto Open=[&](const FESQLGeneration& Save)
	{
		FESQLProfile Profile;
		Profile.Id=Plan.ProfileId;
		Profile.SnapshotPath=Save.Path;
		Profile.bManagedWorld=true;
		Profile.Limits.MaxRows=8192;
		Profile.Limits.MaxReadSteps=600000;
		Profile.Tracked={TEXT("rule_scope")};
		const auto Status=FESQLSession::Open(Profile,SQL.Db);
		return TestTrue(TEXT("Managed restore ")+Status.Message,Status.IsSuccess());
	};
	if (!Open(Initial)) return false;
	FString Writer=ScenarioAuthority(SQL.Db.ToSharedRef());
	auto Host=[&](const TCHAR* Key,const TCHAR* Body,const TCHAR* User=TEXT("alice"),int64 Epoch=1)
	{
		return SQL.Send(Key,*Bound(Writer,Body,Epoch),0,TEXT(""),User);
	};
	auto Guest=[&](const TCHAR* Key,const TCHAR* Body,const TCHAR* Reason)
	{
		auto R=Request(Key,TEXT(R"({"intent":"accepted_route"})"));
		R.Resolve=[Action=Bound(Writer,Body,1)](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject>{ return Parse(Action); };
		const auto Result=SQL.Run(R);
		TestTrue(FString(Key)+TEXT(" ")+Result.Reason,Result.bTerminal && Result.bAccepted==!*Reason && Result.Reason==Reason);
	};
	if (!Host(TEXT("create"),TEXT(R"({"do":[
		{"do":"scenario_create","run":"survey","seed":811,"seats":3,"teams":{"sea":2,"land":1},"late_phase":"camp"},
		{"do":"scenario_join","run":"survey","participant":"pilot","team":"sea","roster":1},
		{"do":"scenario_ready","run":"survey","participant":"pilot","roster":2},
		{"do":"scenario_start","run":"survey","roster":2,"sequence":17}
	]})")).bAccepted) return false;
	Guest(TEXT("forge_checkpoint"),TEXT(R"({"do":"scenario_checkpoint","run":"survey"})"),TEXT("host_only"));
	Guest(TEXT("forge_round"),TEXT(R"({"do":"scenario_open_round","run":"survey","round":"bet","cutoff":10,"asset":"gold"})"),TEXT("host_only"));
	Guest(TEXT("forge_void"),TEXT(R"({"do":"scenario_void_round","run":"survey","round":"bet"})"),TEXT("host_only"));
	bool bAuthenticated=true;
	const FString Alice=TEXT("alice");
	auto NewStream=[&](const FString& User)
	{
		return MakeUnique<FScenarioViewTransfer>(SQL.Db.ToSharedRef(),TEXT("test_world"),TEXT("survey"),User,[&](){ return bAuthenticated; });
	};
	auto Refresh=[&](FScenarioViewTransfer& Stream)
	{
		auto Result=MakeShared<TOptional<FGuid>>();
		TestTrue(TEXT("Start fresh projection"),Stream.Refresh([Result](FGuid Grant){ *Result=Grant; }));
		SQL.Drain();
		TestTrue(TEXT("Projection callback"),Result->IsSet());
		return Result->Get(FGuid());
	};
	auto All=[&](FScenarioViewTransfer& Stream, FGuid Grant,const FString& User)
	{
		TArray<uint8> Payload;
		bool bLast=false;
		while (!bLast && Payload.Num()<65536)
		{
			TArray<uint8> Part;
			if (!TestTrue(TEXT("Bounded authenticated chunk"),Stream.Next(Grant,User,Payload.Num(),13,Part,bLast) && Part.Num()>0 && Part.Num()<=13)) break;
			Payload.Append(Part);
		}
		TestTrue(TEXT("Apply once"),bLast && Stream.Confirm(Grant,User) && !Stream.Confirm(Grant,User));
		Payload.Add(0);
		const FString Text=UTF8_TO_TCHAR(reinterpret_cast<const char*>(Payload.GetData()));
		TestTrue(TEXT("No private writer, definition, seed or future sites"),!Text.Contains(Writer) && !Text.Contains(TEXT("definition")) &&
			!Text.Contains(TEXT("seed")) && !Text.Contains(TEXT("sites")));
		return Parse(Text);
	};
	auto Stream=NewStream(Alice);
	auto Observer=NewStream(TEXT("eve"));
	TestFalse(TEXT("Not yet a member"),Refresh(*Observer).IsValid());
	Host(TEXT("entry"),TEXT(R"({"do":"scenario_join","run":"survey","participant":"mate","team":"sea","roster":2,"phase":"camp","sequence":20})"),TEXT("bob"));
	Host(TEXT("viewer"),TEXT(R"({"do":"scenario_join","run":"survey","participant":"observer","role":"spectator","roster":3,"phase":"camp","sequence":21})"),TEXT("eve"));
	const auto Spectator=All(*Observer,Refresh(*Observer),TEXT("eve"));
	TestFalse(TEXT("Spectator has no team channel"),Spectator->HasField(TEXT("teammates")));
	const auto Before=All(*Stream,Refresh(*Stream),Alice);
	if (!TestTrue(TEXT("Teammate in projection"),Obj(*Before,TEXT("teammates")) && Str(*Obj(*Before,TEXT("teammates")),TEXT("mate"))==TEXT("standing"))) return false;
	Host(TEXT("fall"),TEXT(R"({"do":"scenario_member","run":"survey","participant":"mate","life":1,"action":"fall"})"));
	const auto After=All(*Stream,Refresh(*Stream),Alice);
	TestTrue(TEXT("Unchanged roster still supersedes old team state"),Int(*After,TEXT("roster"))==4 && !ScenarioViewCurrent(*Before,*After));
	Host(TEXT("revive"),TEXT(R"({"do":"scenario_member","run":"survey","participant":"mate","life":1,"action":"revive"})"));
	bool bLast=false;
	TArray<uint8> Part;
	const auto Transfer=Refresh(*Stream);
	TestFalse(TEXT("Cannot forward to spectator"),Stream->Next(Transfer,TEXT("eve"),0,12,Part,bLast));
	TestTrue(TEXT("First chunk"),Stream->Next(Transfer,Alice,0,12,Part,bLast) && !bLast);
	TestFalse(TEXT("Ack before last chunk"),Stream->Confirm(Transfer,Alice));
	Host(TEXT("team"),TEXT(R"({"do":"scenario_member","run":"survey","participant":"mate","life":2,"roster":4,"action":"team","team":"land"})"));
	TestTrue(TEXT("Revoked mid-transfer"),!Stream->Next(Transfer,Alice,12,12,Part,bLast) && Part.IsEmpty());
	auto Revoked=All(*Stream,Refresh(*Stream),Alice);
	TestTrue(TEXT("New projection removes prior teammate"),Obj(*Revoked,TEXT("teammates")) && Obj(*Revoked,TEXT("teammates"))->Values.IsEmpty());
	auto Pending=Refresh(*Stream);
	TestTrue(TEXT("Last chunk pending application"),Stream->Next(Pending,Alice,0,16384,Part,bLast) && bLast);
	bAuthenticated=false;
	TestFalse(TEXT("Connection revoked before application"),Stream->Confirm(Pending,Alice));
	bAuthenticated=true;
	TestFalse(TEXT("Revoked acknowledgement cannot return"),Stream->Confirm(Pending,Alice));
	auto Delayed=MakeShared<TOptional<FGuid>>();
	Stream->Refresh([Delayed](FGuid Grant){ *Delayed=Grant; });
	Stream->Revoke();
	SQL.Drain();
	TestTrue(TEXT("No late callback grant"),Delayed->IsSet() && !Delayed->GetValue().IsValid());
	Host(TEXT("drop"),TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","action":"disconnect","life":1,"grace":10})"));
	TestFalse(TEXT("No projection on old connection"),Refresh(*Stream).IsValid());
	Guest(TEXT("reconnect"),TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","action":"reconnect","life":1,"roster":6,"connection":1})"),TEXT(""));
	Guest(TEXT("late_quit"),TEXT(R"({"do":"scenario_member","run":"survey","participant":"pilot","action":"withdraw","life":1,"roster":7,"connection":1})"),TEXT("stale_connection"));
	const auto Rejoined=All(*Stream,Refresh(*Stream),Alice);
	TestFalse(TEXT("Previous connection remains invalid"),ScenarioViewCurrent(*Revoked,*Rejoined));
	const auto Save=MakeShared<TOptional<FESQLResult>>();
	SQL.Db->SaveSlot(Slot,{},[Save](FESQLResult R,FESQLGeneration){ *Save=MoveTemp(R); });
	const double Until=FPlatformTime::Seconds()+15;
	while (!Save->IsSet() && FPlatformTime::Seconds()<Until) { SQL.Db->Update(); FPlatformProcess::SleepNoStats(.001f); }
	FESQLGeneration Published;
	if (!TestTrue(TEXT("One published generation"),Save->IsSet() && Save->GetValue().IsSuccess() && Slot.Latest(Published).IsSuccess())) return false;
	TSharedPtr<FJsonObject> Previous;
	FGuid Old=Refresh(*Stream);
	for (int32 Restore=0;Restore<2;++Restore)
	{
		const FString Former=Writer;
		SQL.Db->Close();
		SQL.Db.Reset();
		if (!Open(Published)) return false;
		Writer=ScenarioAuthority(SQL.Db.ToSharedRef());
		TestFalse(TEXT("Closed session cannot complete old stream"),Stream->Next(Old,Alice,0,12,Part,bLast));
		Stream=NewStream(Alice);
		TestFalse(TEXT("No delivery before rebind"),Refresh(*Stream).IsValid());
		Host(TEXT("rebind"),TEXT(R"({"do":"scenario_rebind","run":"survey"})"));
		SQL.Send(TEXT("stale_checkpoint"),*Bound(Former,TEXT(R"({"do":"scenario_checkpoint","run":"survey"})"),2),0,TEXT("stale_authority"));
		const auto Restored=All(*Stream,Refresh(*Stream),Alice);
		TestTrue(TEXT("Fresh projection in matching epoch"),Int(*Restored,TEXT("epoch"))==2 && Writer!=Former &&
			(!Previous || !ScenarioViewCurrent(*Previous,*Restored)));
		TestFalse(TEXT("Sibling ticket cannot pull restored bytes"),Stream->Next(Old,Alice,0,12,Part,bLast));
		Previous=Restored;
		Old=Refresh(*Stream);
	}
	AddInfo(FString::Printf(TEXT("Published generation %lld, two restores at epoch 2, 13-byte chunks, no stale delivery"),int64(Published.Number)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenariosEffectsFirst, TEXT("UnrealExtendedSQLGameplay.Scenarios.EffectsFirst"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
/** The host ends two runs and leaves out what cannot be paid. A step that only has to wait for due effects is not left out. */
bool FESGScenariosEffectsFirst::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("world"), TEXT(R"({"do":[
		{"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":100000}}},
		{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"effect_define","effect":"calm","seconds":60},
		{"do":"effect_apply","effect":"burn","owner":"wolf","origin":"wolf","duration_ms":1000000,"period_ms":1,"on_tick":[{"attribute":"health","amount":-1}]},
		{"do":"scenario_create","run":"hunt","seats":1,"income":[{"do":"rule_change","key":"room","amount":-1,"owner":"store"},{"do":"effect_apply","effect":"calm","owner":"@run.leader_player","origin":"@run.leader_player"},{"do":"rule_change","key":"gold","amount":5}]},
		{"do":"scenario_join","run":"hunt","participant":"pilot","roster":1},
		{"do":"scenario_ready","run":"hunt","participant":"pilot","roster":2},
		{"do":"scenario_start","run":"hunt","roster":2},
		{"do":"scenario_create","run":"hall","seats":2,"compensation":[{"do":"effect_apply","effect":"calm","owner":"alice","origin":"alice"},{"do":"rule_change","key":"silver","amount":3,"owner":"alice"}]}]})"));
	int32 Serial = 0;
	const auto Later = [&](const TCHAR* Key, const TCHAR* Body, int64 Now)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("host");
		R.Request = Key;
		R.Input = Body;
		R.Now = Now;
		const auto Wait = T.Run(R);
		TestTrue(FString(Key) + TEXT(" decides nothing yet: ") + Wait.Reason, !Wait.bTerminal && !Wait.bAccepted && Wait.Reason == TEXT("alarm_first") && Wait.Events.IsEmpty());
		for (int32 Page = 0; Page < 64; ++Page)
			if (!Bool(*Parse(T.Send(*FString::Printf(TEXT("beat_%d"), ++Serial), TEXT(R"({"do":"effect_advance","limit":32})"), Now, TEXT(""), TEXT("alarm")).Output), TEXT("more"))) break;
		return Parse(T.Send(Key, Body, Now, TEXT(""), TEXT("host")).Output);
	};
	const auto Settled = Later(TEXT("settle"), TEXT(R"({"do":"scenario_settle","run":"hunt","success":true,"skip":true})"), 200);
	const FJsonObject* Skipped = Obj(*Settled, TEXT("skipped"));
	TestTrue(TEXT("Only the step without room is left out"), Str(*Settled, TEXT("state")) == TEXT("closed") && Skipped && Str(*Skipped, TEXT("income")) == TEXT("insufficient"));
	TestEqual(TEXT("The steps behind it are paid"), Int(*Parse(T.Send(TEXT("gold"), TEXT(R"({"do":"rule_read","key":"gold"})"), 200).Output), TEXT("value"), -1), int64(5));
	const auto Cancelled = Later(TEXT("cancel"), TEXT(R"({"do":"scenario_cancel","run":"hall","skip":true})"), 400);
	TestTrue(TEXT("Nothing of the compensation is left out"), Str(*Cancelled, TEXT("state")) == TEXT("cancelled") && !Cancelled->HasField(TEXT("skipped")));
	TestEqual(TEXT("It is paid once"), Int(*Parse(T.Send(TEXT("silver"), TEXT(R"({"do":"rule_read","key":"silver"})"), 400).Output), TEXT("value"), -1), int64(3));
	return true;
}
#endif
