// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationTestKit.h"
#include "ESGSimulationProviders.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationQueueSurvives, "UnrealExtendedSQLGameplay.Simulation.QueueSurvivesClosing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationQueueSurvives::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"dock","capacity":3},
		{"do":"simulation_ticket","ticket":"a","holder":"ann","costs":{"dock":3},"wait":100,"ttl":100},
		{"do":"simulation_ticket","ticket":"b","holder":"bob","costs":{"dock":2},"wait":100,"ttl":100},
		{"do":"simulation_ticket","ticket":"c","holder":"cat","costs":{"dock":1},"wait":100,"ttl":100},{"do":"simulation_advance"}]})"));
	T.Do(TEXT(R"({"do":"simulation_resource","resource":"dock","capacity":0})"), 10);
	T.Is(TEXT("The holder has to go"), T.Text(TEXT("tickets"), TEXT("a"), TEXT("state")), TEXT("revoked"));
	T.Is(TEXT("Whoever waits keeps waiting"), T.Text(TEXT("tickets"), TEXT("b"), TEXT("state")), TEXT("waiting"));
	T.Do(TEXT(R"({"do":"simulation_ticket","ticket":"d","holder":"dan","costs":{"dock":1},"wait":100,"ttl":100})"), 11);
	T.Refuse(TEXT("impossible_ticket"), TEXT(R"({"do":"simulation_ticket","ticket":"e","costs":{"dock":4},"wait":100,"ttl":100})"), 11);
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"dock","capacity":3},{"do":"simulation_advance"}]})"), 20);
	const auto& Grants = Arr(*T.Result, TEXT("grants"));
	TestTrue(TEXT("Served in the old order after opening"), Grants.Num() == 2 && Str(*Grants[0]->AsObject(), TEXT("ticket")) == TEXT("b") && Str(*Grants[1]->AsObject(), TEXT("ticket")) == TEXT("c"));

	// The host may look at single tickets. The others are neither granted nor thrown away because of that.
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"desk","capacity":1},
		{"do":"simulation_ticket","ticket":"one","holder":"ann","costs":{"desk":1},"wait":100,"ttl":100},{"do":"simulation_ticket","ticket":"two","holder":"bob","costs":{"desk":1},"wait":100,"ttl":100},
		{"do":"simulation_advance","eligible":{"one":false}}]})"), 30);
	TestTrue(TEXT("The next one in the line gets the desk"), T.Text(TEXT("tickets"), TEXT("two"), TEXT("state")) == TEXT("reserved") && T.Text(TEXT("tickets"), TEXT("one"), TEXT("state")) == TEXT("waiting"));
	T.Do(TEXT(R"({"do":[{"do":"simulation_lease","ticket":"two","holder":"bob","fence":4,"action":"release"},{"do":"simulation_advance","eligible":{"two":true}}]})"), 40);
	T.Is(TEXT("A later look serves the first one"), T.Text(TEXT("tickets"), TEXT("one"), TEXT("state")), TEXT("reserved"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationRedirect, "UnrealExtendedSQLGameplay.Simulation.RedirectKeepsRank",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationRedirect::RunTest(const FString&)
{
	using namespace ESG;
	Simulation::Kit::FTown T(*this);
	const TCHAR* Setup = TEXT(R"({"do":[{"do":"simulation_resource","resource":"east","capacity":1},{"do":"simulation_resource","resource":"west","capacity":1},
		{"do":"simulation_ticket","ticket":"first","holder":"ann","costs":{"east":1},"wait":100,"ttl":100},{"do":"simulation_ticket","ticket":"second","holder":"bob","costs":{"east":1},"wait":100,"ttl":100},
		{"do":"simulation_ticket","ticket":"late","holder":"cat","costs":{"west":1},"wait":100,"ttl":100},{"do":"simulation_resource","resource":"west","capacity":0},{"do":"simulation_advance"}]})");
	T.Do(Setup);
	// Platform east closes for good, and the west opens. Everybody is sent there, ahead of the one who came later.
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"east","capacity":0,"redirect":"west"},{"do":"simulation_resource","resource":"west","capacity":1}]})"), 10);
	TestTrue(TEXT("The holder queues again"), T.Text(TEXT("tickets"), TEXT("first"), TEXT("state")) == TEXT("waiting") && Obj(T.Row(TEXT("tickets"), TEXT("first")), TEXT("costs"))->HasField(TEXT("west")));
	T.Settle(10);
	T.Is(TEXT("The old rank counts in the new queue"), T.Text(TEXT("tickets"), TEXT("first"), TEXT("state")), TEXT("reserved"));
	T.Do(TEXT(R"({"do":"simulation_lease","ticket":"first","holder":"ann","fence":2,"action":"release"})"), 11);
	T.Settle(11);
	T.Is(TEXT("Then the second one"), T.Text(TEXT("tickets"), TEXT("second"), TEXT("state")), TEXT("reserved"));

	// Drain: nobody new comes in, nobody is thrown out, and nobody can stay for ever.
	Simulation::Kit::FTown D(*this);
	D.Do(Setup);
	D.Do(TEXT(R"({"do":"simulation_resource","resource":"east","capacity":0,"holders":"drain"})"), 10);
	D.Is(TEXT("The holder stays"), D.Text(TEXT("tickets"), TEXT("first"), TEXT("state")), TEXT("reserved"));
	D.Refuse(TEXT("place_closing"), TEXT(R"({"do":"simulation_lease","ticket":"first","holder":"ann","fence":1,"action":"renew","verified":true})"), 11);
	D.Do(TEXT(R"({"do":"simulation_lease","ticket":"first","holder":"ann","fence":1,"action":"arrive","verified":true})"), 11);
	D.Settle(12);
	D.Is(TEXT("Nobody follows"), D.Text(TEXT("tickets"), TEXT("second"), TEXT("state")), TEXT("waiting"));

	// Requeue: the holder steps back into the line and keeps the first place.
	Simulation::Kit::FTown Q(*this);
	Q.Do(Setup);
	Q.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"east","capacity":0,"holders":"requeue"},{"do":"simulation_resource","resource":"east","capacity":1}]})"), 10);
	Q.Settle(10);
	TestTrue(TEXT("First again"), Q.Text(TEXT("tickets"), TEXT("first"), TEXT("state")) == TEXT("reserved") && Q.Text(TEXT("tickets"), TEXT("second"), TEXT("state")) == TEXT("waiting"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationAccess, "UnrealExtendedSQLGameplay.Simulation.PlaceConditions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationAccess::RunTest(const FString&)
{
	using namespace ESG;
	int64 Free = 0;
	bool bKnown = false;
	FESGSimulationProvider Theatre;
	Theatre.Answer = [&](const FESGContext&, const FJsonObject&) { return bKnown ? TOptional<int64>(Free) : TOptional<int64>(); };
	if (!TestTrue(TEXT("Provider"), Simulation::RegisterProvider(TEXT("test_theatre"), Theatre))) return false;
	ON_SCOPE_EXIT { Simulation::UnregisterProvider(TEXT("test_theatre")); };
	Simulation::Kit::FTown T(*this);
	// A described slot gives its tickets role, wait and lease time. Two steps keep a second owner of the place informed.
	T.Do(TEXT(R"({"do":[{"do":"simulation_define","kind":"slot","id":"pit","spec":{"capacity":1,"roles":["smith"],"wait":1000,"ttl":200,
			"claim":[{"do":"rule_change","key":"claims","amount":1}],"unclaim":[{"do":"rule_change","key":"claims","amount":-1}]}},
		{"do":"simulation_resource","resource":"forge","use":"pit"},{"do":"simulation_register","agent":"ann","role":"smith"},{"do":"simulation_register","agent":"bob","role":"cook"}]})"));
	T.Refuse(TEXT("wrong_role"), TEXT(R"({"do":"simulation_ticket","ticket":"no","holder":"bob","costs":{"forge":1}})"));
	T.Do(TEXT(R"({"do":"simulation_ticket","ticket":"yes","holder":"ann","costs":{"forge":1},"grant_when":{"ask":"rule_read","key":"licence","is":1}})"));
	T.Settle(0);
	TestTrue(TEXT("Not at the front without a licence"), T.Text(TEXT("tickets"), TEXT("yes"), TEXT("state")) == TEXT("waiting") && T.Text(TEXT("tickets"), TEXT("yes"), TEXT("reason")) == TEXT("ineligible"));
	T.Do(TEXT(R"({"do":"rule_fact","key":"licence","value":1})"), 400);
	T.Settle(600);
	TestTrue(TEXT("Granted with the claim of the other owner"), T.Text(TEXT("tickets"), TEXT("yes"), TEXT("state")) == TEXT("reserved") && T.Fact(TEXT("claims")) == 1);
	T.Settle(T.Number(TEXT("tickets"), TEXT("yes"), TEXT("until")));
	TestTrue(TEXT("Both let go together"), T.Text(TEXT("tickets"), TEXT("yes"), TEXT("state")) == TEXT("expired") && T.Fact(TEXT("claims")) == 0);

	// People and place together, or neither. A busy partner leaves the table free.
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"table","capacity":2},{"do":"simulation_scene","scene":"chat","roles":{"a":{"eve":true}},"deadline":5000},
		{"do":"simulation_ticket","ticket":"pair","holder":"dan","members":["dan","eve"],"costs":{"table":2},"wait":9000,"ttl":2000,"fallback":[{"do":"rule_change","key":"gave_up","amount":1}]}]})"), 1000);
	T.Settle(1000);
	TestTrue(TEXT("Nobody sits alone"), T.Text(TEXT("tickets"), TEXT("pair"), TEXT("reason")) == TEXT("member_busy") && T.Number(TEXT("buckets"), TEXT("table"), TEXT("used"), 0) == 0);
	T.Do(TEXT(R"({"do":"simulation_signal","scene":"chat","cancel":true})"), 1100);
	T.Settle(3000);
	T.Is(TEXT("Both sit down"), T.Text(TEXT("tickets"), TEXT("pair"), TEXT("state")), TEXT("reserved"));
	T.Refuse(TEXT("no_cast"), TEXT(R"({"do":"simulation_scene","scene":"other","roles":{"a":{"eve":true}},"deadline":9000})"), 3000);
	T.Settle(4000);
	TestTrue(TEXT("The unused reservation has its fallback once"), T.Text(TEXT("tickets"), TEXT("pair"), TEXT("state")) == TEXT("expired") && T.Fact(TEXT("gave_up")) == 1);
	T.Do(TEXT(R"({"do":"simulation_scene","scene":"other","roles":{"a":{"eve":true}},"deadline":9000})"), 4000);

	// Nobody has seen the platform yet. It stays unknown, neither free nor lost.
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"platform","capacity":1,"geometry":"unknown"},{"do":"simulation_ticket","ticket":"train","holder":"dan","costs":{"platform":1},"wait":900,"ttl":900}]})"), 5000);
	T.Settle(5000);
	T.Is(TEXT("No grant on an unseen platform"), T.Text(TEXT("tickets"), TEXT("train"), TEXT("state")), TEXT("waiting"));
	T.Do(TEXT(R"({"do":"simulation_resource","resource":"platform","geometry":"known"})"), 5010);
	T.Settle(5010);
	const FString Fence = LexToString(T.Number(TEXT("tickets"), TEXT("train"), TEXT("fence")));
	T.Do(TEXT(R"({"do":"simulation_resource","resource":"platform","geometry":"unknown"})"), 5020);
	T.Refuse(TEXT("geometry_unknown"), TEXT(R"({"do":"simulation_lease","ticket":"train","holder":"dan","action":"arrive","verified":true,"fence":)") + Fence + TEXT("}"), 5020);
	T.Is(TEXT("The reservation stays"), T.Text(TEXT("tickets"), TEXT("train"), TEXT("state")), TEXT("reserved"));

	// A place of another system: it says how much room there is and has to confirm the hold.
	T.Do(TEXT(R"({"do":[{"do":"simulation_resource","resource":"box","capacity":4,"capacity_by":"test_theatre","confirm":true},{"do":"simulation_ticket","ticket":"seat","holder":"dan","costs":{"box":2},"wait":90000,"ttl":90000}]})"), 6000);
	T.Settle(6000);
	T.Is(TEXT("No answer, no grant"), T.Text(TEXT("tickets"), TEXT("seat"), TEXT("reason")), TEXT("unknown"));
	bKnown = true;
	Free = 1;
	T.Settle(7000);
	T.Is(TEXT("Not enough room there"), T.Text(TEXT("tickets"), TEXT("seat"), TEXT("reason")), TEXT("no_room"));
	Free = 2;
	T.Settle(12000);
	T.Is(TEXT("Room for both"), T.Text(TEXT("tickets"), TEXT("seat"), TEXT("state")), TEXT("reserved"));
	const FString Seat = LexToString(T.Number(TEXT("tickets"), TEXT("seat"), TEXT("fence")));
	T.Refuse(TEXT("unconfirmed"), TEXT(R"({"do":"simulation_lease","ticket":"seat","holder":"dan","action":"arrive","verified":true,"fence":)") + Seat + TEXT("}"), 12000);
	T.Do(TEXT(R"({"do":[{"do":"simulation_lease","ticket":"seat","holder":"dan","action":"confirm","claim":"house_7","fence":)") + Seat + TEXT(R"(},{"do":"simulation_lease","ticket":"seat","holder":"dan","action":"arrive","verified":true,"fence":)") + Seat + TEXT("}]}"), 12001);
	T.Is(TEXT("Entered after the confirmation"), T.Text(TEXT("tickets"), TEXT("seat"), TEXT("state")), TEXT("occupied"));
	return true;
}
#endif
