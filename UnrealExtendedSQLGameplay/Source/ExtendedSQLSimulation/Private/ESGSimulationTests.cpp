// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationProduction, TEXT("UnrealExtendedSQLGameplay.Simulation.Production"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGSimulationProduction::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"action\":\"open\",\"balance\":10,\"unit\":\"parts\"}"));
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"action\":\"append\",\"operation\":\"add_a\",\"amount\":3}"));
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"action\":\"append\",\"operation\":\"add_b\",\"amount\":2}"));
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"operation\":\"withdraw\",\"action\":\"withdraw\",\"amount\":4,\"applied\":0,\"through\":1,\"recipient\":\"guest\",\"space\":false}"), 0, TEXT("alice"), TEXT("transfer_blocked"));
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"operation\":\"withdraw\",\"action\":\"withdraw\",\"amount\":4,\"applied\":0,\"through\":1,\"recipient\":\"guest\",\"space\":true}"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"operation\":\"withdraw\",\"action\":\"withdraw\",\"amount\":4,\"applied\":0,\"through\":1,\"recipient\":\"guest\",\"space\":true}"));
	TestTrue(TEXT("Paid prefix receipt"), Int(*T.Result, TEXT("delivered")) == 4 && Int(*T.Result, TEXT("balance")) == 9 && Int(*T.Result, TEXT("pending")) == 2);
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"operation\":\"close\",\"action\":\"close\",\"applied\":1}"));
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"operation\":\"pickup\",\"action\":\"pickup\",\"applied\":2,\"recipient\":\"owner\",\"space\":false}"), 0, TEXT("alice"), TEXT("transfer_blocked"));
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"action\":\"inspect\"}"));
	TestTrue(TEXT("Original custody"), Int(*T.Result, TEXT("balance")) == 11 && Bool(*T.Result, TEXT("closed")));
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"operation\":\"pickup\",\"action\":\"pickup\",\"applied\":2,\"recipient\":\"owner\",\"space\":true}"));
	TestTrue(TEXT("All remaining units moved"), Int(*T.Result, TEXT("delivered")) == 11);
	T.Execute(TEXT("{\"do\":\"simulation_production\",\"resource\":\"tray\",\"generation\":1,\"operation\":\"withdraw\",\"action\":\"withdraw\",\"amount\":4,\"applied\":0,\"through\":1,\"recipient\":\"guest\",\"space\":true}"));
	const auto& Credits = Ensure(Ensure(*T.State, TEXT("simulation")), TEXT("credits"));
	TestTrue(TEXT("Withdrawal exactly once"), Obj(Credits, TEXT("guest")) && Int(*Obj(Credits, TEXT("guest")), TEXT("parts")) == 4);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationShiftAndCrew, TEXT("UnrealExtendedSQLGameplay.Simulation.ShiftAndCrew"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGSimulationShiftAndCrew::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"simulation_register\",\"agent\":\"driver\"}"));
	T.Execute(TEXT("{\"do\":\"simulation_assign_duty\",\"agent\":\"driver\",\"generation\":1,\"token\":1,\"routine\":[{\"standby\":{\"weight\":0}}]}"));
	TestTrue(TEXT("All blocked yields"), Int(*T.Result, TEXT("due")) == 1 && Str(*T.Result, TEXT("duty")) == TEXT("waiting"));
	T.Execute(TEXT("{\"do\":\"simulation_assign_duty\",\"agent\":\"driver\",\"generation\":1,\"token\":1,\"duty\":\"depart\"}"), 1, TEXT("alice"), TEXT("stale_wake"));
	T.Execute(TEXT("{\"do\":\"simulation_scene\",\"scene\":\"crew\",\"deadline\":40,\"roles\":{\"driver\":{\"alex\":true,\"zoe\":true},\"guard\":{\"alex\":true}}}"), 1);
	T.Execute(TEXT("{\"do\":\"simulation_signal\",\"scene\":\"crew\",\"generation\":1,\"role\":\"guard\",\"member\":\"alex\"}"), 2);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"simulation_signal\",\"scene\":\"crew\",\"generation\":1,\"role\":\"driver\",\"member\":\"zoe\",\"replacement\":\"chris\",\"eligible\":true}"), 3);
	T.Execute(TEXT("{\"do\":\"simulation_signal\",\"scene\":\"crew\",\"generation\":1,\"role\":\"driver\",\"member\":\"zoe\"}"), 4, TEXT("alice"), TEXT("stale_wait"));
	T.Execute(TEXT("{\"do\":\"simulation_signal\",\"scene\":\"crew\",\"generation\":2,\"role\":\"driver\",\"member\":\"chris\"}"), 5);
	TestTrue(TEXT("Retained guard acknowledgement"), Str(*T.Result, TEXT("state")) == TEXT("answered"));
	T.Execute(TEXT("{\"do\":\"simulation_interval\",\"interval\":\"shift\",\"from\":0,\"to\":2,\"denominator\":3}"), 8);
	T.Execute(TEXT("{\"do\":\"simulation_interval\",\"interval\":\"shift\",\"from\":2,\"to\":5,\"denominator\":3}"), 8);
	T.Execute(TEXT("{\"do\":\"simulation_interval\",\"interval\":\"shift\",\"from\":5,\"to\":8,\"denominator\":3,\"overdue\":3,\"gross\":5,\"due\":12}"), 8);
	TestTrue(TEXT("Stable carry and debt"), Int(*T.Result, TEXT("units")) == 2 && Int(*T.Result, TEXT("carry")) == 2 && Int(*T.Result, TEXT("debt")) == 7);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationQueue, TEXT("UnrealExtendedSQLGameplay.Simulation.Queue"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGSimulationQueue::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"simulation_resource\",\"resource\":\"track\",\"generation\":1,\"capacity\":1}"));
	T.Execute(TEXT("{\"do\":\"simulation_resource\",\"resource\":\"platform\",\"generation\":1,\"capacity\":1}"));
	T.Execute(TEXT("{\"do\":\"simulation_ticket\",\"ticket\":\"first\",\"costs\":{\"track\":1,\"platform\":1},\"generations\":{\"track\":1,\"platform\":1},\"wait\":20,\"ttl\":10}"));
	T.Execute(TEXT("{\"do\":\"simulation_ticket\",\"ticket\":\"next\",\"costs\":{\"track\":1},\"generations\":{\"track\":1},\"wait\":20,\"ttl\":10}"));
	T.Execute(TEXT("{\"do\":\"simulation_advance\"}"));
	TestTrue(TEXT("One grant"), Arr(*T.Result, TEXT("grants")).Num() == 1);
	T.Execute(TEXT("{\"do\":\"simulation_resource\",\"resource\":\"platform\",\"generation\":2,\"capacity\":1}"), 5);
	T.Execute(TEXT("{\"do\":\"simulation_lease\",\"action\":\"arrive\",\"ticket\":\"first\",\"fence\":1,\"verified\":true}"), 5, TEXT("alice"), TEXT("stale_lease"));
	T.Execute(TEXT("{\"do\":\"simulation_advance\"}"), 5);
	TestTrue(TEXT("Pair released together"), Arr(*T.Result, TEXT("grants")).Num() == 1);
	T.Execute(TEXT("{\"do\":\"simulation_lease\",\"action\":\"arrive\",\"ticket\":\"next\",\"fence\":2,\"verified\":true}"), 15, TEXT("alice"), TEXT("stale_lease"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationProductionRecovery, TEXT("UnrealExtendedSQLGameplay.Simulation.ProductionRecovery"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGSimulationProductionRecovery::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("open"), TEXT(R"({"do":[
		{"do":"simulation_production","resource":"tray","generation":1,"action":"open","unit":"parts","balance":10},
		{"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"first","amount":3}
	]})"));
	const TCHAR* Withdraw = TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"withdraw","operation":"take","amount":4,"recipient":"alice","applied":0,"through":1,"space":true})");
	// Both readers may see cursor zero. A concurrent tail must survive either serialization.
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Issuer = TEXT("alice");
	R.Input = Withdraw;
	R.Request = TEXT("withdraw");
	auto Accepted = MakeShared<int32>(0);
	auto Count = [Accepted](FESGResult Reply) { if (Reply.bAccepted && Reply.bTerminal) ++*Accepted; };
	Submit(SQL.Db.ToSharedRef(), R, Count);
	R.Input = TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"append","operation":"tail","amount":2})");
	R.Request = TEXT("append");
	Submit(SQL.Db.ToSharedRef(), R, Count);
	SQL.Drain();
	if (!TestEqual(TEXT("Prefix debit and tail commit"), *Accepted, 2) || !SQL.Reopen()) return false;
	const auto Recovered = SQL.Send(TEXT("withdraw"), Withdraw);
	TestTrue(TEXT("Lost withdrawal answer"), Recovered.bReplay && Int(*Parse(Recovered.Output), TEXT("delivered")) == 4);
	const TCHAR* Inspect = TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"inspect"})");
	const auto View = Parse(SQL.Send(TEXT("prefix"), Inspect).Output);
	TestTrue(TEXT("Four paid, nine applied, two pending"), Int(*View, TEXT("credited")) == 4 && Int(*View, TEXT("balance")) == 9 &&
		Int(*View, TEXT("applied")) == 1 && Int(*View, TEXT("pending")) == 2);
	SQL.Send(TEXT("rollback"), TEXT(R"({"do":[
		{"do":"simulation_production","resource":"tray","generation":1,"action":"close","operation":"close","applied":1},
		{"do":"rule_change","key":"missing","amount":-1}
	]})"), 0, TEXT("insufficient"));
	SQL.Send(TEXT("close"), TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"close","operation":"close","applied":1})"));
	SQL.Send(TEXT("full"), TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"pickup","operation":"pick","applied":2,"recipient":"alice","space":false})"), 0, TEXT("transfer_blocked"));
	if (!SQL.Reopen()) return false;
	const auto Pending = Parse(SQL.Send(TEXT("closed"), Inspect).Output);
	TestTrue(TEXT("Closed custody survives full storage"), Bool(*Pending, TEXT("closed")) && Int(*Pending, TEXT("balance")) == 11 &&
		Int(*Pending, TEXT("pending")) == 0 && Int(*Pending, TEXT("applied")) == 2);
	const TCHAR* Pickup = TEXT(R"({"do":"simulation_production","resource":"tray","generation":1,"action":"pickup","operation":"pick","applied":2,"recipient":"alice","space":true})");
	const auto Receipt = SQL.Send(TEXT("pickup"), Pickup);
	if (!SQL.Reopen()) return false;
	TestEqual(TEXT("Same business receipt under new transport key"), SQL.Send(TEXT("again"), Pickup).Output, Receipt.Output);
	SQL.Send(TEXT("reuse"), TEXT(R"({"do":"simulation_production","resource":"tray","generation":2,"action":"open","unit":"parts","balance":1})"));
	TestTrue(TEXT("Same request still resolves after reuse"), SQL.Send(TEXT("pickup"), Pickup).bReplay);
	SQL.Send(TEXT("stale"), Pickup, 0, TEXT("stale_generation"));
	const auto Final = Parse(SQL.Send(TEXT("end"), TEXT(R"({"do":"simulation_production","resource":"tray","generation":2,"action":"inspect"})")).Output);
	TestTrue(TEXT("Exactly 4 plus 11, new resource untouched"), Int(*Final, TEXT("credited")) == 15 && Int(*Final, TEXT("balance")) == 1);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationSceneRecovery, TEXT("UnrealExtendedSQLGameplay.Simulation.SceneRecovery"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGSimulationSceneRecovery::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	const TCHAR* Cast = TEXT(R"({"do":"simulation_scene","scene":"dispatch","roles":{"driver":{"alex":true,"zoe":true},"guard":{"alex":true}},"deadline":50})");
	SQL.Send(TEXT("cast"), Cast);
	const TCHAR* Rival = TEXT(R"({"do":"simulation_scene","scene":"other","roles":{"guard":{"alex":true}},"deadline":60})");
	SQL.Send(TEXT("blocked"), Rival, 1, TEXT("no_cast"));
	SQL.Send(TEXT("guard"), TEXT(R"({"do":"simulation_signal","scene":"dispatch","generation":1,"role":"guard","member":"alex"})"), 39);
	SQL.Send(TEXT("pause"), TEXT(R"({"do":"simulation_signal","scene":"dispatch","generation":1,"role":"driver","member":"zoe","interrupt":true})"), 40);
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("paused"), TEXT(R"({"do":"simulation_signal","scene":"dispatch","generation":2,"role":"driver","member":"zoe"})"), 41, TEXT("interrupted"));
	SQL.Send(TEXT("replace"), TEXT(R"({"do":"simulation_signal","scene":"dispatch","generation":2,"role":"driver","member":"zoe","replacement":"chris","eligible":true})"), 42);
	SQL.Send(TEXT("old"), TEXT(R"({"do":"simulation_signal","scene":"dispatch","generation":2,"role":"driver","member":"zoe"})"), 43, TEXT("stale_wait"));
	const TCHAR* Depart = TEXT(R"({"do":"simulation_signal","scene":"dispatch","generation":3,"role":"driver","role_generation":3,"member":"chris","actions":[{"do":"rule_change","key":"departures","amount":1}]})");
	TestEqual(TEXT("Guard retained"), Str(*Parse(SQL.Send(TEXT("depart"), Depart, 49).Output), TEXT("state")), FString(TEXT("answered")));
	if (!SQL.Reopen()) return false;
	TestTrue(TEXT("No duplicate departure"), SQL.Send(TEXT("depart"), Depart, 50).bReplay);
	SQL.Send(TEXT("late"), TEXT(R"({"do":"simulation_signal","scene":"dispatch","generation":3,"timeout":true})"), 50, TEXT("stale_wait"));
	SQL.Send(TEXT("free"), Rival, 50);
	SQL.Send(TEXT("tie"), TEXT(R"({"do":"simulation_signal","scene":"other","generation":1,"role":"guard","member":"alex"})"), 60, TEXT("stale_wait"));
	SQL.Send(TEXT("expiry"), TEXT(R"({"do":"simulation_signal","scene":"other","generation":1,"timeout":true})"), 60);
	TestEqual(TEXT("One departure"), Int(*Parse(SQL.Send(TEXT("check"), TEXT(R"({"do":"rule_read","key":"departures"})"), 60).Output), TEXT("value")), int64(1));
	return true;
}
#endif
