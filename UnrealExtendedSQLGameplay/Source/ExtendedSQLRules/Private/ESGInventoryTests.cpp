// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInventorySQLTest, "UnrealExtendedSQLGameplay.Items.EquipmentAndClaimsSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGInventorySQLTest::RunTest(const FString&)
{
	using namespace ESG;
	for (const auto& Op : {TEXT("item_give"), TEXT("attribute_amount"), TEXT("effect_apply"), TEXT("loot_roll")})
		if (OwnerOf(Op).IsEmpty()) { AddInfo(TEXT("Requires Items, Attributes, Effects and Loot.")); return true; }

	Tests::FSQLFixture Fixture(*this);
	if (!Fixture.Open()) return false;
	auto Run = [&](const FString& ID, const FString& Input, int64 At = 0, const FString& Refusal = FString())
	{
		FESGRequest Request;
		Request.Scope = TEXT("expedition");
		Request.Issuer = TEXT("alice");
		Request.Request = ID;
		Request.Input = Input;
		Request.Now = At;
		auto Reply = Fixture.Run(Request);
		TestTrue(ID + TEXT(" ") + Reply.Reason, Reply.bAccepted == Refusal.IsEmpty() && Reply.Reason == Refusal);
		return Reply;
	};
	Run(TEXT("install"), TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"strength":{"amount":10},"ward":{"kind":"pool","amount":10}}},
		{"do":"effect_define","effect":"power","lifetime":"endless","stacking":{"by":"source"},"while_active":[{"attribute":"strength","amount":2}]},
		{"do":"effect_apply","effect":"wound","owner":"alice","period":1,"seconds":2,"on_tick":[{"attribute":"ward","amount":-1}]},
		{"do":"item_define","item":"ring","gives":[{"as":"power","in":["gear"],"effect":"power"}]},
		{"do":"item_define","item":"gem"},
		{"do":"item_container_add","owner":"alice","container":"gear","role":"gear","slots":2},
		{"do":"item_container_add","owner":"alice","container":"bag","slots":1},
		{"do":"item_give","item":"ring","stack":"left","to":"gear"},
		{"do":"item_give","item":"ring","stack":"right","to":"gear"},
		{"do":"loot_roll","roll":"chest","seed":7,"choose":1,"entries":[{"id":"gem","chance":1,"most_times":1,
			"actions":[{"do":"attribute_spend","owner":"alice","attribute":"ward","amount":4},{"do":"item_give","item":"gem","to":"gear"}]}]}
	]})"));
	auto Strength = TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"strength"})");
	auto Ward = TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"ward"})");
	auto Pay = TEXT(R"({"do":"loot_choose","roll":"chest","revision":1,"picked":["option_1"]})");
	TestTrue(TEXT("Independent rings"), Int(*Parse(Run(TEXT("before"), Strength).Output), TEXT("amount")) == 14);
	Run(TEXT("blocked"), Pay, 0, TEXT("no_room"));
	TestTrue(TEXT("Failed payout leaves the fee"), Int(*Parse(Run(TEXT("balance"), Ward).Output), TEXT("amount")) == 10);
	if (!Fixture.Reopen()) return false;
	Run(TEXT("free"), TEXT(R"({"do":"item_move","stack":"left","from":"gear","to":"bag"})"), 1000);
	TestTrue(TEXT("One grant remains"), Int(*Parse(Run(TEXT("after"), Strength, 1000).Output), TEXT("amount")) == 12);
	Run(TEXT("claim"), Pay, 1000);
	if (!Fixture.Reopen()) return false;
	const auto Replay = Run(TEXT("claim"), Pay, 2500);
	TestTrue(TEXT("One settlement despite retry"), Replay.bReplay && Replay.Events.IsEmpty());
	Run(TEXT("deadline"), TEXT(R"({"do":"effect_advance"})"), 2500);
	TestTrue(TEXT("One paid choice and one scheduled hit"), Int(*Parse(Run(TEXT("final"), Ward, 2500).Output), TEXT("amount")) == 5);
	return true;
}
#endif
