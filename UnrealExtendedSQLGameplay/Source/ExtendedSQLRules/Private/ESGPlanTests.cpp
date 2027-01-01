// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

#if !UE_BUILD_SHIPPING
#include "ESGInspection.h"
#include "EFFoundationVersion.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInspectionTest, "UnrealExtendedSQLGameplay.Rules.Inspector",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGInspectionTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	ESG::Tests::FSQLFixture Fixture(*this);
	if (!Game.Get() || !Fixture.Open()) return false;
	TArray<FEFGameplayTraceEntry> Rows;
	const auto Handle = EFGameplayTrace::OnRecord().AddLambda([&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Row)
	{
		if (Owner == Game.Get() && Row.Stage.StartsWith(TEXT("SQL."))) Rows.Add(Row);
	});
	ON_SCOPE_EXIT { EFGameplayTrace::OnRecord().Remove(Handle); };
	FESGRequest R;
	R.TraceContext = Game.Get();
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("private_player");
	R.Request = TEXT("private_request");
	R.Input = TEXT(R"({"do":"rule_change","key":"private_coins","amount":1})");
	R.bPreview = true;
	R.bExplain = true;
	TestTrue(TEXT("Preview succeeds"), Fixture.Run(R).bAccepted);
	TestTrue(TEXT("Preview has no committed changes"), Rows.Num() == 2 && Rows.Last().Outcome == EEFTraceOutcome::Accepted);
	R.bPreview = false;
	const auto Claim = EFGameplayTrace::Capture(Game.Get());
	const auto CallbackId = MakeShared<uint64>(0);
	{
		EFGameplayTrace::FScope Scope(Claim);
		ESG::Submit(Fixture.Db.ToSharedRef(), R, [CallbackId](FESGResult) { *CallbackId = EFGameplayTrace::CurrentId(); });
	}
	Fixture.Drain();
	TestEqual(TEXT("Async reply continues the action"), *CallbackId, Claim.Id);
	TestTrue(TEXT("Final commit has elapsed time"), Rows.Num() >= 4 && Rows[3].Id == Claim.Id &&
		Rows[3].Stage == TEXT("SQL.Result") && Rows[3].Outcome == EEFTraceOutcome::Changed &&
		Rows[3].ElapsedMs >= 0. && Rows[3].Operation == Rows[2].Operation);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
	TestTrue(TEXT("Only the approved fact kind follows the commit"), Rows.Num() == 5 &&
		Rows.Last().Stage == TEXT("SQL.Rules") && Rows.Last().Id == Claim.Id &&
		Rows.Last().Detail == TEXT("fact_changed  Events=1"));
#else
	TestEqual(TEXT("Legacy inspector has no rules summary"), Rows.Num(), 4);
#endif
	if (!Fixture.Reopen()) return false;
	TestTrue(TEXT("Stored receipt after restart"), Fixture.Run(R).bReplay);
	TestTrue(TEXT("A replay is not a second commit"), !Rows.IsEmpty() && Rows.Last().Outcome == EEFTraceOutcome::Duplicate);
	R.Disclose = [] { return false; };
	Fixture.Run(R);
	TestTrue(TEXT("Undisclosed receipt is hidden"), !Rows.IsEmpty() && Rows.Last().Outcome == EEFTraceOutcome::Skipped &&
		!Rows.Last().Detail.Contains(TEXT("Revision")));
	R.Disclose = nullptr;
	R.Input = TEXT("{}");
	Fixture.Run(R);
	TestTrue(TEXT("Conflicting retry"), !Rows.IsEmpty() && Rows.Last().Outcome == EEFTraceOutcome::Rejected &&
		Rows.Last().Detail.Contains(TEXT("request_conflict")));
	FESGResult Custom;
	Custom.Reason = TEXT("private_error");
	ESG::InspectionResult(Claim, R, Custom);
	TestFalse(TEXT("No issuer, request, input or custom reason in the trace"), EFGameplayTrace::ToJson(Rows, 0).Contains(TEXT("private_")));
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDurabilityTest, "UnrealExtendedSQLGameplay.Rules.DurableTransactions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGDurabilityTest::RunTest(const FString&)
{
	ESG::Tests::FSQLFixture Fixture(*this);
	if (!Fixture.Open()) return false;
	auto& Db = Fixture.Db;
	const auto& Notifications = Fixture.Notifications;
	auto Make = [](const FString& Key,const FString& Body)
	{
		FESGRequest R;
		R.Scope = TEXT("trial");
		R.Issuer = TEXT("alice");
		R.Request = Key;
		R.Input = Body;
		R.Now = 10;
		return R;
	};
	auto Run = [&](const FESGRequest& R){ return Fixture.Run(R); };
	auto Seed = Make(TEXT("seed"),TEXT(R"({"do":"rule_fact","key":"coins","value":5})"));
	Seed.bPreview = true;
	const auto Predicted = Run(Seed);
	TestTrue(TEXT("forecast ") + Predicted.Reason,Predicted.bAccepted && !Predicted.bTerminal && Predicted.Events.IsEmpty() && !Notifications && !Db->GetRevision());
	Seed.bPreview = false;
	const auto Start = Run(Seed);
	TestTrue(TEXT("commit ") + Start.Reason, Start.bAccepted && Start.Events.Num()==1 && Start.Output==Predicted.Output && Notifications==1);
	const auto Failed = Run(Make(TEXT("denied"),TEXT(R"({"do":[{"do":"rule_change","key":"coins","amount":-4},{"do":"rule_change","key":"coins","amount":-2}]})")));
	TestTrue(TEXT("late refusal"),!Failed.bAccepted && Failed.bTerminal && Failed.Step==2 && Failed.Events.IsEmpty());
	auto Pay = Make(TEXT("buy"),TEXT(R"({"intent":"spend","quantity":5})"));
	int32 Rebuilt = 0;
	Pay.Resolve = [&](const FJsonObject&, const FJsonObject&)->TSharedPtr<FJsonObject>
	{
		++Rebuilt;
		return ESG::Parse(TEXT(R"({"when":{"ask":"rule_fact","key":"coins","at_least":5},"do":[{"do":"rule_change","key":"coins","amount":-5},{"when":{"ask":"rule_fact","key":"coins","is":0},"then":[{"do":"rule_change","key":"keys","amount":1}]}]})"));
	};
	auto Outcomes = MakeShared<TArray<FESGResult>>();
	for (int32 I=0; I<2; ++I)
		ESG::Submit(Db.ToSharedRef(), Pay, [Outcomes](FESGResult Result) { Outcomes->Add(MoveTemp(Result)); });
	Fixture.Drain();
	TestTrue(TEXT("one debit and one replay"), Outcomes->Num()==2 && (*Outcomes)[0].bAccepted &&
		(*Outcomes)[1].bAccepted && (*Outcomes)[0].bReplay != (*Outcomes)[1].bReplay &&
		(*Outcomes)[0].Events.Num()+(*Outcomes)[1].Events.Num()==2);
	if (!Fixture.Reopen()) return false;
	Pay.Input = TEXT(R"({"quantity":5,"intent":"spend"})");
	const int32 Before = Rebuilt;
	auto Again = Run(Pay);
	TestTrue(TEXT("retry before resolve after reopen"),Again.bAccepted && Again.bReplay && Rebuilt==Before);
	Pay.Disclose = []{ return false; };
	Again = Run(Pay);
	TestTrue(TEXT("revoked access"),Again.bReplay && Again.Output.IsEmpty() && Again.Reason==TEXT("private"));
	Pay.Disclose = nullptr;
	Pay.Input = TEXT(R"({"quantity":4,"intent":"spend"})");
	TestEqual(TEXT("changed request"),Run(Pay).Reason,FString(TEXT("request_conflict")));
	auto Verify = Make(TEXT("verify"),TEXT(R"({"do":"rule_read","key":"keys"})"));
	Verify.bPreview = true;
	auto Read = Run(Verify);
	TestTrue(TEXT("capture survived"), Read.bAccepted && ESG::Int(*ESG::Parse(Read.Output),TEXT("value"))==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGPlansTest, "UnrealExtendedSQLGameplay.Rules.SchedulesAndDelivery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGPlansTest::RunTest(const FString&)
{
	auto State = MakeShared<FJsonObject>();
	FESGRequest R;
	R.Issuer = TEXT("alice");
	auto Run = [&](const FString& Text){ return ESG::Evaluate(R,*ESG::Parse(Text),State); };
	TestTrue(TEXT("schedule"),Run(TEXT(R"({"do":"rule_schedule","job":"order","due":10,"actions":[{"do":"rule_enqueue","delivery":"ore","payload":{"count":4}}]})")).bAccepted);
	TestTrue(TEXT("early"), Run(TEXT(R"({"do":"rule_wake"})")).bAccepted);
	TestFalse(TEXT("no effect before alarm"), Run(TEXT(R"({"do":"rule_dispatch","delivery":"ore"})")).bAccepted);
	R.Now = 10;
	const auto Done = Run(TEXT(R"({"do":"rule_wake"})"));
	TestTrue(TEXT("work"),Done.bAccepted && Done.Events.Num()==1);
	TestTrue(TEXT("send"), Run(TEXT(R"({"do":"rule_dispatch","delivery":"ore"})")).bAccepted);
	State = ESG::Parse(ESG::Json(*State));
	TestEqual(TEXT("ambiguous send"), Run(TEXT(R"({"do":"rule_dispatch","delivery":"ore"})")).Reason,FString(TEXT("reconcile_first")));
	TestTrue(TEXT("confirmation"),Run(TEXT(R"({"do":"rule_reconcile","delivery":"ore","attempt":1,"delivered":true})")).bAccepted);
	TestFalse(TEXT("already sent"), Run(TEXT(R"({"do":"rule_dispatch","delivery":"ore"})")).bAccepted);
	TestFalse(TEXT("invalid condition"), Run(TEXT(R"({"do":[],"when":{"all":[],"not":[]}})")).bAccepted);
	TestTrue(TEXT("empty all"),Run(TEXT(R"({"do":[],"when":{"all":[]}})")).bAccepted);
	TestFalse(TEXT("empty any"),Run(TEXT(R"({"do":[],"when":{"any":[]}})")).bAccepted);
	return true;
}
#endif
