// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectsOrderedSQL, TEXT("UnrealExtendedSQLGameplay.Effects.OrderedSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectsOrderedSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Execute = [&](const FString& Key, const FString& Input, int64 Now, const FString& Refusal, bool Preview = false)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Request = Key;
		R.Now = Now;
		R.Input = Input;
		R.bPreview = Preview;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(Key + TEXT(" ") + Result.Reason, Result.bAccepted == Refusal.IsEmpty() && Result.Reason == Refusal);
	};
	Execute(TEXT("step_1"), TEXT(R"({"do":[{"do":"attribute_add","owner":"hero","attributes":{"health":{"kind":"pool","amount":100,"absorbed_by":"ward"},"ward":{"kind":"pool","amount":10,"absorbed_by":"shell"},"shell":{"kind":"pool","amount":5},"ammo":{"kind":"pool","amount":6,"whole":true}}},{"do":"effect_apply","effect":"guard","owner":"hero","duration_ms":3000,"alters":[{"attribute":"health","times":0.5}],"stacking":{"by":"target"}},{"do":"effect_apply","effect":"flame","owner":"hero","duration_ms":3000,"period_ms":1000,"on_tick":[{"attribute":"health","amount":-20}]},{"do":"effect_apply","effect":"flame","owner":"hero","duration_ms":3000,"period_ms":1000,"on_tick":[{"attribute":"health","amount":-20}],"final_tick":"tick_first"}]})"), 0, TEXT(""));
	Execute(TEXT("step_2"), TEXT(R"({"do":"effect_advance"})"), 1000, TEXT(""));
	Execute(TEXT("step_3"), TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"health"})"), 1000, TEXT(""));
	TestTrue(TEXT("Two halved hits pass through two shields once"), Int(*Out,TEXT("amount"))==95);
	Execute(TEXT("step_4"), TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"ward"})"), 1000, TEXT(""));
	TestTrue(TEXT("Inner ward spent"), Int(*Out,TEXT("amount"))==0);
	Execute(TEXT("step_5"), TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"shell"})"), 1000, TEXT(""));
	TestTrue(TEXT("Outer shell spent"), Int(*Out,TEXT("amount"))==0);
	Execute(TEXT("step_6"), TEXT(R"({"do":"effect_apply","effect":"guard","owner":"hero","duration_ms":3000,"alters":[{"attribute":"health","times":0.5}],"stacking":{"by":"target"}})"), 1500, TEXT(""));
	Execute(TEXT("step_7"), TEXT(R"({"do":"effect_advance"})"), 2999, TEXT(""));
	Execute(TEXT("step_8"), TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"health"})"), 2999, TEXT(""));
	TestTrue(TEXT("Four hits before the boundary"), Int(*Out,TEXT("amount"))==75);
	if (!T.Reopen()) return false;
	Execute(TEXT("final_tick"), TEXT(R"({"do":"effect_advance"})"), 3000, TEXT(""));
	if (!T.Reopen()) return false;
	Execute(TEXT("final_tick"), TEXT(R"({"do":"effect_advance"})"), 3000, TEXT(""));
	TestTrue(TEXT("Final tick receipt replays without events"), Result.bReplay && Result.Events.IsEmpty());
	Execute(TEXT("step_9"), TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"health"})"), 3000, TEXT(""));
	TestTrue(TEXT("Only tick_first survives and refreshed armor still halves damage"), Int(*Out,TEXT("amount"))==65);
	Execute(TEXT("step_10"), TEXT(R"({"do":"effect_hit","owner":"hero","attribute":"health","amount":-3.5})"), 4500, TEXT(""));
	TestTrue(TEXT("Refreshed armor expires before fractional hit"), Num(*Out,TEXT("amount"))==61.5);
	Execute(TEXT("step_11"), TEXT(R"({"do":"effect_hit","owner":"hero","attribute":"health","amount":-200,"not_below":1})"), 4501, TEXT(""));
	TestTrue(TEXT("Nonlethal hit stops at one"), Int(*Out,TEXT("amount"))==1);
	Execute(TEXT("purchase"), TEXT(R"({"do":"effect_use","owner":"hero","use":"dash","cooldown_ms":1000,"costs":[{"attribute":"ammo","amount":4}]})"), 4600, TEXT(""));
	if (!T.Reopen()) return false;
	Execute(TEXT("purchase"), TEXT(R"({"do":"effect_use","owner":"hero","use":"dash","cooldown_ms":1000,"costs":[{"attribute":"ammo","amount":4}]})"), 4601, TEXT(""));
	TestTrue(TEXT("Interrupted purchase returns the receipt"), Result.bReplay);
	Execute(TEXT("step_12"), TEXT(R"({"do":"effect_use","owner":"hero","use":"dash","cooldown_ms":1000,"costs":[{"attribute":"ammo","amount":4}]})"), 4601, TEXT("resting"));
	Execute(TEXT("step_13"), TEXT(R"({"do":"effect_use","owner":"hero","use":"dash","cooldown_ms":1000,"costs":[{"attribute":"ammo","amount":4}]})"), 5600, TEXT("too_expensive"));
	Execute(TEXT("step_14"), TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"ammo"})"), 5600, TEXT(""));
	TestTrue(TEXT("One payment consumed"), Int(*Out,TEXT("amount"))==2);
	return true;
}
#endif
