// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationPairedShrinkTest, "UnrealExtendedSQLGameplay.Simulation.PairedShrink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGSimulationPairedShrinkTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":[
		{"do":"simulation_resource","resource":"track","generation":1,"capacity":2},
		{"do":"simulation_resource","resource":"platform","generation":1,"capacity":2},
		{"do":"simulation_ticket","ticket":"later","holder":"driver","costs":{"platform":1,"track":1},
			"generations":{"platform":1,"track":1},"wait":50,"ttl":10,"priority":5},
		{"do":"simulation_ticket","ticket":"first","holder":"guest","costs":{"platform":1,"track":1},
			"generations":{"platform":1,"track":1},"wait":50,"ttl":10,"priority":6,"route_revision":7,"ready_at":3},
		{"do":"simulation_advance"}]})"));
	DB.Send(TEXT("short"), TEXT(R"({"do":"simulation_lease","ticket":"first","holder":"guest","action":"arrive","fence":1,"verified":true,"route_revision":7})"), 2, TEXT("too_early"));
	DB.Send(TEXT("route"), TEXT(R"({"do":"simulation_lease","ticket":"first","holder":"guest","action":"arrive","fence":1,"verified":true,"route_revision":6})"), 3, TEXT("route_changed"));
	DB.Send(TEXT("arrive"), TEXT(R"({"do":"simulation_lease","ticket":"first","holder":"guest","action":"arrive","fence":1,"verified":true,"route_revision":7})"), 3);
	DB.Send(TEXT("shrink"), TEXT(R"({"do":"simulation_resource","resource":"platform","generation":1,"revision":1,"capacity":1})"), 4);
	if (!DB.Reopen()) return false;
	const TCHAR* Track = TEXT(R"({"do":"simulation_capacity","resource":"track"})");
	auto Check = Parse(DB.Send(TEXT("track"), Track, 4).Output);
	TestEqual(TEXT("Paired reservation released"), Int(*Check, TEXT("reserved")), int64(0));
	TestEqual(TEXT("Occupant remains"), Int(*Check, TEXT("occupied")), int64(1));
	DB.Send(TEXT("revoked"), TEXT(R"({"do":"simulation_lease","ticket":"later","holder":"driver","action":"arrive","fence":2,"verified":true})"), 4, TEXT("stale_lease"));
	DB.Send(TEXT("stale"), TEXT(R"({"do":"simulation_resource","resource":"platform","generation":1,"revision":1,"capacity":2})"), 4, TEXT("capacity_changed"));
	DB.Send(TEXT("renew"), TEXT(R"({"do":"simulation_lease","ticket":"first","holder":"guest","action":"renew","fence":1,"verified":true,"route_revision":7})"), 10, TEXT("stale_lease"));
	TestEqual(TEXT("Expired units pending release"), Int(*Parse(DB.Send(TEXT("expired"), Track, 10).Output), TEXT("expired")), int64(1));
	DB.Send(TEXT("reuse"), TEXT(R"({"do":[{"do":"simulation_resource","resource":"platform","generation":2,"revision":2,"capacity":1},
		{"do":"simulation_ticket","ticket":"fresh","holder":"driver","costs":{"platform":1,"track":1},
			"generations":{"platform":2,"track":1},"wait":50,"ttl":10},{"do":"simulation_advance"}]})"), 10);
	DB.Send(TEXT("old"), TEXT(R"({"do":"simulation_ticket","ticket":"invalid","costs":{"platform":1},"generations":{"platform":1},"wait":50,"ttl":10})"), 10, TEXT("stale_destination"));
	DB.Send(TEXT("close"), TEXT(R"({"do":"simulation_resource","resource":"platform","generation":2,"capacity":0})"), 11);
	DB.Send(TEXT("lost"), TEXT(R"({"do":"simulation_lease","ticket":"fresh","holder":"driver","action":"arrive","fence":3,"verified":true})"), 11, TEXT("stale_lease"));
	TestEqual(TEXT("Removal freed both sides"), Int(*Parse(DB.Send(TEXT("empty"), Track, 11).Output), TEXT("value")), int64(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationBypassLimitTest, "UnrealExtendedSQLGameplay.Simulation.BypassLimit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGSimulationBypassLimitTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("open"), TEXT(R"({"do":[{"do":"simulation_resource","resource":"desk","generation":1,"capacity":2},
		{"do":"simulation_ticket","ticket":"held","costs":{"desk":1},"generations":{"desk":1},"wait":100,"ttl":100},
		{"do":"simulation_ticket","ticket":"pair","costs":{"desk":2},"generations":{"desk":1},"wait":100,"ttl":100},
		{"do":"simulation_advance"}]})"));
	const TCHAR* Advance = TEXT(R"({"do":"simulation_advance"})");
	DB.Send(TEXT("poll"), Advance);
	DB.Send(TEXT("poll_two"), Advance);
	for (int32 N = 1; N <= 4; ++N)
	{
		const FString Key = FString::Printf(TEXT("small_%d"), N);
		const FString Join = FString::Printf(TEXT(R"({"do":"simulation_ticket","ticket":"%s","costs":{"desk":1},"generations":{"desk":1},"wait":100,"ttl":100})"), *Key);
		DB.Send(*Key, *Join, N);
		const auto Result = DB.Send(*(TEXT("grant_") + Key), Advance, N);
		TestEqual(TEXT("Three real bypasses"), Arr(*Parse(Result.Output), TEXT("grants")).Num(), N < 4 ? 1 : 0);
		if (N == 4) break;
		const FString Release = FString::Printf(TEXT(R"({"do":"simulation_lease","ticket":"%s","fence":%d,"action":"release"})"), *Key, N + 1);
		DB.Send(*(TEXT("release_") + Key), *Release, N);
	}
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("release"), TEXT(R"({"do":"simulation_lease","ticket":"held","fence":1,"action":"release"})"), 5);
	DB.Send(TEXT("allow"), Advance, 5);
	const auto Large = Parse(DB.Send(TEXT("pair"), TEXT(R"({"do":"simulation_read","ticket":"pair"})"), 5).Output);
	TestEqual(TEXT("No polling penalty"), Int(*Large, TEXT("skips")), int64(3));
	TestEqual(TEXT("Large ticket finally reserved"), Str(*Large, TEXT("state")), FString(TEXT("reserved")));
	return true;
}
#endif
