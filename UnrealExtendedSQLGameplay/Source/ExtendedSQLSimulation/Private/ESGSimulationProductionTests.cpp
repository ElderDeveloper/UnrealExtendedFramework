// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationLongStream, "UnrealExtendedSQLGameplay.Simulation.LongStreamSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationLongStream::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":"simulation_production","resource":"press","generation":1,"action":"open","unit":"part"})"));
	// A press delivers 6,000 parts. Now and then somebody takes the applied ones away.
	int32 Part = 0;
	FString Early;
	for (int32 Day = 0; Day < 30; ++Day)
	{
		FString Plan;
		for (int32 I = 0; I < 200; ++I)
			Plan += FString::Printf(TEXT(R"({"do":"simulation_production","resource":"press","action":"append","operation":"part_%d","amount":1},)"), ++Part);
		const auto View = Parse(DB.Send(*FString::Printf(TEXT("day_%d"), Day), *FString::Printf(TEXT(R"({"do":[%s{"do":"simulation_production","resource":"press","action":"inspect"}]})"), *Plan)).Output);
		const FString Take = FString::Printf(TEXT(R"({"do":"simulation_production","resource":"press","action":"withdraw","operation":"take_%d","applied":%lld,"through":%lld,"revision":%lld,"amount":100,"recipient":"store","space":true})"),
			Day, Int(*View, TEXT("applied")), Int(*View, TEXT("admitted")), Int(*View, TEXT("revision")));
		if (!Day) Early = Take;
		if (!DB.Send(*FString::Printf(TEXT("take_%d"), Day), *Take).bAccepted) return false;
		// The same operation under another request answers again.
		TestEqual(TEXT("Known operation"), Int(*Parse(DB.Send(*FString::Printf(TEXT("again_%d"), Day), *Take).Output), TEXT("delivered")), int64(100));
	}
	DB.Send(TEXT("too_old"), *Early, 0, TEXT("expired_operation"));
	if (!DB.Reopen()) return false;
	const auto View = Parse(DB.Send(TEXT("look"), TEXT(R"({"do":"simulation_production","resource":"press","action":"inspect"})")).Output);
	TestTrue(TEXT("Every part counted once"), Int(*View, TEXT("balance")) == 3000 && Int(*View, TEXT("admitted")) == 6000 && Int(*View, TEXT("pending")) == 0);
	const auto Usage = Parse(DB.Send(TEXT("usage"), TEXT(R"({"do":"rule_usage"})")).Output);
	const FJsonObject& Families = *Obj(*Usage, TEXT("families"));
	TestTrue(TEXT("The answers stay in a few small rows"), Int(Families, TEXT("simulation/receipts")) <= 10 && Int(Families, TEXT("simulation/production")) == 1);
	DB.Send(TEXT("close"), TEXT(R"({"do":[{"do":"simulation_production","resource":"press","action":"close","operation":"end","applied":6000},
		{"do":"simulation_production","resource":"press","action":"pickup","operation":"all","applied":6000,"recipient":"store","space":true}]})"));
	const auto Credits = DB.Send(TEXT("credits"), TEXT(R"({"do":"simulation_credit_view"})"), 0, TEXT(""), TEXT("store"));
	TestEqual(TEXT("Nothing lost at the end"), Int(*Obj(*Parse(Credits.Output), TEXT("credits")), TEXT("part")), int64(6000));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationWithdrawOnce, "UnrealExtendedSQLGameplay.Simulation.WithdrawalPaysOnce",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationWithdrawOnce::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":"simulation_production","resource":"tray","action":"open","unit":"part","balance":10})"));
	const FString Take = TEXT(R"({"do":"simulation_production","resource":"tray","action":"withdraw","operation":"take","applied":0,"through":0,"amount":4,"recipient":"alice",
		"actions":[{"do":"rule_change","key":"bag","amount":4}]})");
	DB.Send(TEXT("full"), *Take.Replace(TEXT("\"amount\":4}]"), TEXT("\"amount\":4,\"max\":3}]")), 0, TEXT("limit"));
	DB.Send(TEXT("first"), *Take);
	if (!DB.Reopen()) return false;
	// The answer was lost, and the client asks again under a new request.
	const auto Again = DB.Send(TEXT("second"), *Take);
	TestTrue(TEXT("The same answer without a second delivery"), !Again.bReplay && Again.Events.IsEmpty() && Int(*Parse(Again.Output), TEXT("delivered")) == 4);
	const auto Check = [&](const TCHAR* Key, const TCHAR* Plan) { return Parse(DB.Send(Key, Plan).Output); };
	TestEqual(TEXT("Four in the bag"), Int(*Check(TEXT("bag"), TEXT(R"({"do":"rule_read","key":"bag"})")), TEXT("value")), int64(4));
	const auto Tray = Check(TEXT("tray"), TEXT(R"({"do":"simulation_production","resource":"tray","action":"inspect"})"));
	TestTrue(TEXT("Six left and no second claim"), Int(*Tray, TEXT("balance")) == 6 && Int(*Tray, TEXT("credited")) == 0);
	// The rest is handed over with the number that only the stream knows.
	DB.Send(TEXT("end"), TEXT(R"({"do":[{"do":"simulation_production","resource":"tray","action":"close","operation":"seal","applied":0},
		{"do":"simulation_production","resource":"tray","action":"pickup","operation":"rest","applied":0,"recipient":"alice","actions":[{"do":"rule_change","key":"bag","amount":"@amount"}]}]})"));
	TestEqual(TEXT("Ten in the bag"), Int(*Check(TEXT("bag_end"), TEXT(R"({"do":"rule_read","key":"bag"})")), TEXT("value")), int64(10));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationProducers, "UnrealExtendedSQLGameplay.Simulation.NumberedProducers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationProducers::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":"simulation_production","resource":"mill","action":"open","unit":"flour","room":600,"fold":true})"));
	auto Make = [&](int32 Number) { return FString::Printf(TEXT(R"({"do":"simulation_production","resource":"mill","action":"append","producer":"stone","number":%d,"amount":2})"), Number); };
	for (int32 First = 1; First <= 300; First += 100)
	{
		FString Plan;
		for (int32 I = First; I < First + 100; ++I) Plan += Make(I) + TEXT(",");
		T.Do(TEXT("{\"do\":[") + Plan + TEXT("{\"do\":\"rule_now\"}]}"));
	}
	T.Do(Make(300));
	TestTrue(TEXT("A repeated number adds nothing"), Bool(*T.Result, TEXT("repeated")) && Int(*T.Result, TEXT("display")) == 600);
	T.Refuse(TEXT("producer_gap"), Make(302));
	T.Refuse(TEXT("production_blocked"), Make(301));
	T.Is(TEXT("No stored answers"), T.Count(TEXT("receipts")), 0);
	// Without steps of its own a withdrawal waits on the account until the bag has room.
	T.Do(FString::Printf(TEXT(R"({"do":"simulation_production","resource":"mill","action":"withdraw","operation":"sack","applied":%lld,"through":300,"amount":50,"recipient":"alice","space":true})"),
		T.Number(TEXT("production"), TEXT("mill"), TEXT("applied"))));
	T.Refuse(TEXT("limit"), TEXT(R"({"do":"simulation_credit","unit":"flour","expect":50,"actions":[{"do":"rule_change","key":"bag","amount":"@amount","max":40}]})"));
	const TCHAR* Fetch = TEXT(R"({"do":"simulation_credit","unit":"flour","amount":40,"expect":50,"actions":[{"do":"rule_change","key":"bag","amount":"@amount","max":40}]})");
	T.Do(Fetch);
	T.Refuse(TEXT("credit_changed"), Fetch);
	TestTrue(TEXT("Forty moved, ten wait"), T.Fact(TEXT("bag")) == 40 && T.Number(TEXT("credits"), TEXT("alice"), TEXT("flour")) == 10);
	return true;
}
#endif
