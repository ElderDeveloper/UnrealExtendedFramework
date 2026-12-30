// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenarioVisit, TEXT("UnrealExtendedSQLGameplay.Scenarios.GoodsOfAVisit"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGScenarioVisit::RunTest(const FString&)
{
	using namespace ESG;
	using EStage = EESGTransferStage;
	ESG::Tests::FSQLFixture Db(*this);
	if (!Db.Open()) return false;
	FESGTransferPolicy Policy;
	Policy.Trust = Policy.Disclose = [](const FESGTransfer&) { return true; };
	UseDeclaredTravel(Policy, true);
	FESGTransfer T;
	T.Player = TEXT("alice");
	T.Character = TEXT("pilot");
	T.Origin = TEXT("home");
	T.Destination = TEXT("harbor");
	T.TransferId = TEXT("trip");
	T.Catalog = TEXT("catalog_1");
	T.Checkpoint = T.ProfileRevision = 1;
	const auto Step = [&](EStage Stage, const TCHAR* Key)
	{
		T.Stage = Stage;
		T.Request = Key;
		auto Reply = MakeShared<FESGResult>();
		SubmitTransfer(Db.Db.ToSharedRef(), T, Policy, [Reply](FESGResult Result) { *Reply = MoveTemp(Result); });
		Db.Drain();
		TestTrue(FString(Key) + TEXT(" ") + Reply->Reason, Reply->bAccepted && Reply->bTerminal);
		return Parse(Reply->Output);
	};
	const auto Ask = [&](const FString& Scope, const TCHAR* Key, const TCHAR* Body, const TCHAR* Failure = TEXT(""))
	{
		FESGRequest R;
		R.Scope = Scope;
		R.Issuer = TEXT("alice");
		R.Request = Key;
		R.Input = Body;
		const auto Reply = Db.Run(R);
		TestTrue(FString(Key) + TEXT(" ") + Reply.Reason, Reply.bTerminal && Reply.bAccepted == !*Failure && Reply.Reason == Failure);
		return Parse(Reply.Output);
	};

	const auto Left = Step(EStage::Depart, TEXT("leave"));
	const int64 HomeWriter = Int(*Left, TEXT("writer"));
	T.Payload = Str(*Left, TEXT("payload"));
	T.Writer = Int(*Step(EStage::Admit, TEXT("arrive")), TEXT("writer"));
	// In the visited world the character brings pearls out of a run and wins a round. Nothing of it is claimed there.
	Ask(T.Destination, TEXT("play"), TEXT(R"({"do":[
		{"do":"rule_change","key":"gold","amount":10},
		{"do":"scenario_create","run":"dive"},{"do":"scenario_join","run":"dive","participant":"diver","roster":1},
		{"do":"scenario_ready","run":"dive","participant":"diver","roster":2},{"do":"scenario_start","run":"dive","roster":2},
		{"do":"scenario_lot","run":"dive","lot":"pearls","asset":"pearl","count":3,"participant":"diver"},
		{"do":"scenario_open_round","run":"dive","round":"race","asset":"gold","cutoff":5},
		{"do":"scenario_stake","run":"dive","round":"race","participant":"diver","stake":"bet","debit":"bet_paid","amount":10,"choice":"red","payment":[{"do":"rule_change","key":"gold","amount":-10}]},
		{"do":"scenario_void_round","run":"dive","round":"race"},
		{"do":"scenario_settle","run":"dive","success":true}
	]})"));
	T.Payload.Reset();
	T.Checkpoint = T.ProfileRevision = 2;
	const auto Export = Step(EStage::Export, TEXT("depart"));
	const auto There = Ask(T.Destination, TEXT("nothing_left"), TEXT(R"({"do":"scenario_runs_view"})"));
	TestTrue(TEXT("Nothing can be claimed twice"), Obj(*There, TEXT("lots"))->Values.IsEmpty() && Obj(*There, TEXT("stakes"))->Values.IsEmpty());
	Ask(T.Destination, TEXT("late_claim"), TEXT(R"({"do":"scenario_claim_lot","run":"dive","lot":"pearls"})"), TEXT("claim_unavailable"));

	T.Payload = Str(*Export, TEXT("payload"));
	T.Writer = HomeWriter;
	Step(EStage::Return, TEXT("back"));
	if (!Db.Reopen()) return false;
	const auto Here = Ask(T.Origin, TEXT("waiting"), TEXT(R"({"do":"scenario_runs_view"})"));
	const auto* Lots = Obj(*Here, TEXT("lots"));
	if (!TestTrue(TEXT("Pearls and money wait at home"), Lots && Lots->Values.Num() == 2)) return false;
	TMap<FString, int64> Found;
	FString Run, Lot;
	for (const auto& Pair : Lots->Values)
	{
		const auto& Row = *Pair.Value->AsObject();
		Found.Add(Str(Row, TEXT("asset")), Int(Row, TEXT("count")));
		if (Str(Row, TEXT("asset")) == TEXT("pearl")) FString(*Pair.Key).Split(TEXT("/"), &Run, &Lot);
	}
	TestTrue(TEXT("Everything of the visit"), Found.FindRef(TEXT("pearl")) == 3 && Found.FindRef(TEXT("gold")) == 10);
	const FString Claim = FString::Printf(TEXT(R"({"do":"scenario_claim_lot","run":"%s","lot":"%s","actions":[{"do":"rule_change","key":"pearls","amount":"@run.count"}]})"), *Run, *Lot);
	Ask(T.Origin, TEXT("claim"), *Claim);
	Ask(T.Origin, TEXT("again"), *Claim, TEXT("claim_unavailable"));
	TestEqual(TEXT("Three pearls at home"), Int(*Ask(T.Origin, TEXT("pearls"), TEXT(R"({"do":"rule_read","key":"pearls"})")), TEXT("value")), int64(3));
	return true;
}
#endif
