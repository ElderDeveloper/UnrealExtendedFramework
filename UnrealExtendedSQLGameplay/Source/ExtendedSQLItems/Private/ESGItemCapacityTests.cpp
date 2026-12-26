// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemCapacityTest, TEXT("UnrealExtendedSQLGameplay.Items.DurableCapacity"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGItemCapacityTest::RunTest(const FString&)
{
	for (const int32 Capacity : {60, 300, 2000})
	{
		ESG::Tests::FSQLFixture SQL(*this);
		// Permit the whole inventory result, keeping ordinary SQL step and statement budgets.
		SQL.Profile.Limits.MaxRows = Capacity + 128;
		SQL.Profile.Limits.MaxReadSteps = FESQLProfile().Limits.MaxReadSteps;
		if (!SQL.Open()) return false;
		const FString Slots = Capacity == 2000 ? FString() : FString::Printf(TEXT(",\"slots\":%d"), Capacity);
		const FString Setup = FString::Printf(TEXT(R"({"do":[
			{"do":"item_define","item":"seal","max_stack":1},
			{"do":"item_container_add","container":"root","owner":"alice"%s},
			{"do":"item_container_add","container":"hand","owner":"alice","slots":1}
		]})"), *Slots);
		if (!SQL.Send(TEXT("configure"), *Setup).bAccepted) return false;
		// Load existing inventory in separate bounded grants. The tested operations
		// each commit as a single request at or one slot below the benchmark size.
		for (int32 Start = 0; Start < Capacity - 1; Start += 256)
		{
			const FString Seed = FString::Printf(TEXT(R"({"do":"item_give","to":"root","item":"seal","count":%d})"),
				FMath::Min(256, Capacity - 1 - Start));
			if (!SQL.Send(*(TEXT("seed_") + LexToString(Start)), *Seed).bAccepted) return false;
		}
		const TCHAR* Grant = TEXT(R"({"do":"item_give","to":"root","item":"seal","stack":"ticket"})");
		if (!SQL.Send(TEXT("grant"), Grant).bAccepted || !SQL.Reopen()) return false;
		if (Capacity != 2000)
			SQL.Send(TEXT("full"), TEXT(R"({"do":"item_give","to":"root","item":"seal"})"), 0, TEXT("no_room"));
		const TCHAR* Move = TEXT(R"({"do":"item_move","from":"root","to":"hand","stack":"ticket","revision":1})");
		if (!SQL.Send(TEXT("out"), Move).bAccepted) return false;
		SQL.Send(TEXT("replacement"), TEXT(R"({"do":"item_give","to":"root","item":"seal","stack":"payment"})"));
		SQL.Send(TEXT("consume"), TEXT(R"({"do":"item_take","from":"root","stack":"payment","count":1})"));
		SQL.Send(TEXT("back"), TEXT(R"({"do":"item_move","from":"hand","to":"root","stack":"ticket","revision":2})"));
		if (!SQL.Reopen()) return false;
		TestTrue(TEXT("Original move replays after return"), SQL.Send(TEXT("out"), Move).bReplay);
		const auto Count = SQL.Send(TEXT("count"), TEXT(R"({"do":"item_count","from":"root","item":"seal"})"));
		TestEqual(FString::Printf(TEXT("Conserved at %d stacks"), Capacity), ESG::Int(*ESG::Parse(Count.Output), TEXT("count")), int64(Capacity));
		const auto Ticket = ESG::Parse(SQL.Send(TEXT("ticket"), TEXT(R"({"do":"item_inspect","stack":"ticket"})")).Output);
		TestTrue(TEXT("Exactly two custody changes"), ESG::Str(*Ticket, TEXT("container")) == TEXT("root") &&
			ESG::Int(*Ticket, TEXT("revision")) == 3 && ESG::Int(*Ticket, TEXT("count")) == 1);
	}
	return true;
}
#endif
