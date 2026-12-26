// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationElapsedParityTest, "UnrealExtendedSQLGameplay.Simulation.ElapsedParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGSimulationElapsedParityTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	auto Plan = Parse(TEXT(R"({"do":"simulation_interval","interval":"exact","mode":"exact","from":0,"to":8,"limit":2,"version":4,"overdue":30,
		"timeline":[{"to":5,"rate":1,"denominator":3,"gross":100,"due":50,"day":1},
			{"to":8,"rate":2,"denominator":3,"gross":5,"due":12,"day":2}]})"));
	auto Run = [&](const TCHAR* Request, int64 Expected, TArray<int64>& Events)
	{
		const auto Reply = DB.Send(Request, *Json(*Plan), 8);
		for (const auto& V : Reply.Events)
		{
			const auto& E = *V->AsObject();
			if (Str(E, TEXT("event")) == TEXT("simulation_boundary")) Events.Add(Int(E, TEXT("logical_at")));
			if (Str(E, TEXT("event")) == TEXT("interval_settled")) Events.Add(0);
		}
		const auto Summary = Parse(Reply.Output);
		TestEqual(TEXT("Inclusive cursor"), Int(*Summary, TEXT("cursor")), Expected);
		TestEqual(TEXT("Deferred ticks"), Int(*Summary, TEXT("remaining")), 8 - Expected);
		TestFalse(TEXT("No private plans in response"), Summary->HasField(TEXT("timeline")));
		return Summary;
	};
	TArray<int64> ExactOrder, AggregateOrder;
	const auto Prefix = Run(TEXT("first"), 2, ExactOrder);
	TestEqual(TEXT("Two ticks carried"), Int(*Prefix, TEXT("carry")), int64(2));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("wrong_owner"), TEXT(R"({"do":"simulation_interval","interval":"exact","from":2,"to":8})"), 8, TEXT("interval_owner"), TEXT("bo"));
	DB.Send(TEXT("gap"), TEXT(R"({"do":"simulation_interval","interval":"exact","from":4,"to":8})"), 8, TEXT("cursor_changed"));
	DB.Send(TEXT("changed"), TEXT(R"({"do":"simulation_interval","interval":"exact","from":2,"to":8,"version":5})"), 8, TEXT("timeline_changed"));
	Plan->SetNumberField(TEXT("limit"), 3);
	const auto Rollover = Run(TEXT("roll"), 5, ExactOrder);
	TestEqual(TEXT("Gross less arrears and due"), Int(*Rollover, TEXT("income")), int64(20));
	TestEqual(TEXT("Debt settled first"), Int(*Rollover, TEXT("paid")), int64(80));
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Lost reply after rollover"), DB.Send(TEXT("roll"), *Json(*Plan), 8).bReplay);
	const auto Exact = Run(TEXT("tail"), 8, ExactOrder);
	if (!DB.Reopen()) return false;
	TestEqual(TEXT("Repeated end earns nothing"), Int(*Run(TEXT("repeat"), 8, ExactOrder), TEXT("advanced")), int64(0));
	Plan->SetStringField(TEXT("interval"), TEXT("aggregate"));
	Plan->SetStringField(TEXT("mode"), TEXT("aggregate"));
	const auto Aggregate = Run(TEXT("aggregate"), 8, AggregateOrder);
	TestTrue(TEXT("Identical history and one final settlement"), ExactOrder == AggregateOrder && ExactOrder == TArray<int64>({5, 8, 0}));
	TestEqual(TEXT("Rate changes after five"), Int(*Aggregate, TEXT("units")), int64(3));
	TestEqual(TEXT("No lost partial unit"), Int(*Aggregate, TEXT("carry")), int64(2));
	TestEqual(TEXT("Unpaid wages preserved"), Int(*Aggregate, TEXT("debt")), int64(7));
	TestEqual(TEXT("Rollover allocates to original day"), Int(Ensure(Ensure(*Aggregate, TEXT("days")), TEXT("1")), TEXT("income")), int64(20));
	for (const TCHAR* Field : { TEXT("interval"), TEXT("advanced") })
	{
		Aggregate->RemoveField(Field);
		Exact->RemoveField(Field);
	}
	TestEqual(TEXT("All ledger fields equal"), Json(*Aggregate), Json(*Exact));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationStockRaceTest, "UnrealExtendedSQLGameplay.Simulation.StockRace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGSimulationStockRaceTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const TCHAR* Sale = TEXT(R"({"do":"simulation_interval","interval":"away","from":0,"to":5,"timeline":[
		{"to":5,"day":1,"sale":{"when":{"ask":"rule_read","key":"stock","at_least":1},"gross":100,"fee":10,
			"actions":[{"do":"rule_change","key":"stock","amount":-1},{"do":"rule_change","key":"commission","amount":10}]}}]})");
	DB.Send(TEXT("part"), TEXT(R"({"do":"rule_fact","key":"stock","value":1})"));
	DB.Send(TEXT("live"), TEXT(R"({"do":"rule_change","key":"stock","amount":-1})"), 5);
	const auto Miss = Parse(DB.Send(TEXT("away"), Sale, 5).Output);
	TestEqual(TEXT("Reserved stock prevents a sale"), Int(*Miss, TEXT("sales")), int64(0));
	TestEqual(TEXT("Unmade sale pays no commission"), Int(*Miss, TEXT("fees")), int64(0));
	DB.Send(TEXT("restock"), TEXT(R"({"do":"rule_fact","key":"stock","value":1})"), 5);
	const auto Plan = Parse(Sale);
	Plan->SetStringField(TEXT("interval"), TEXT("other"));
	const auto Win = Parse(DB.Send(TEXT("win"), *Json(*Plan), 5).Output);
	TestEqual(TEXT("Sale before live order"), Int(*Win, TEXT("income")), int64(90));
	DB.Send(TEXT("too_late"), TEXT(R"({"do":"rule_change","key":"stock","amount":-1})"), 5, TEXT("insufficient"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("overlap"), *Json(*Plan), 5);
	TestEqual(TEXT("Commission paid once"), Int(*Parse(DB.Send(TEXT("fee"), TEXT(R"({"do":"rule_read","key":"commission"})"), 5).Output), TEXT("value")), int64(10));
	const auto Wages = DB.Send(TEXT("wages"), TEXT(R"({"do":"simulation_interval","interval":"pay","from":0,"to":5,
		"overdue":3,"timeline":[{"to":5,"gross":5,"due":12}]})"), 5);
	TestEqual(TEXT("Arrears, wages, payment"), Int(*Parse(Wages.Output), TEXT("debt")), int64(10));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationCarryConversionTest, "UnrealExtendedSQLGameplay.Simulation.CarryConversion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGSimulationCarryConversionTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const TCHAR* Plan = TEXT(R"({"do":"simulation_interval","interval":"shop","from":0,"to":8,"timeline":[
		{"to":5,"denominator":3},{"to":8,"denominator":6,"convert":true,"actions":[{"do":"rule_change","key":"cost","amount":-1}]}]})");
	DB.Send(TEXT("refused"), Plan, 8, TEXT("insufficient"));
	DB.Send(TEXT("rolled_back"), TEXT(R"({"do":"simulation_read","interval":"shop"})"), 8, TEXT("unknown_handle"));
	DB.Send(TEXT("fund"), TEXT(R"({"do":"rule_fact","key":"cost","value":1})"), 8);
	const auto Saved = Parse(DB.Send(TEXT("commit"), Plan, 8).Output);
	TestEqual(TEXT("Two thirds convert to four sixths"), Int(*Saved, TEXT("carry")), int64(1));
	TestEqual(TEXT("No lost units"), Int(*Saved, TEXT("units")), int64(2));
	DB.Send(TEXT("inexact"), TEXT(R"({"do":"simulation_interval","interval":"bad","from":0,"to":8,"timeline":[
		{"to":5,"denominator":3},{"to":8,"denominator":5,"convert":true}]})"), 8, TEXT("carry_conversion_required"));
	return true;
}
#endif
