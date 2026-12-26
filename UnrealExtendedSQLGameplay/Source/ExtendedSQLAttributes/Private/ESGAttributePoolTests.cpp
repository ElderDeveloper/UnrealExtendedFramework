// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributePoolTest,"UnrealExtendedSQLGameplay.Attributes.OrderedPools",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGAttributePoolTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	const FString Schema = TEXT(R"({"do":"attribute_add","owner":"%s","attributes":{"cap":{"amount":40},"health":{"kind":"pool","cap_id":"cap","when_cap_changes":"keep_share","absorbed_by":"inner"},"inner":{"kind":"pool","amount":3,"absorbed_by":"outer"},"outer":{"kind":"pool","amount":2},"mana":{"kind":"pool","amount":40.4,"scale":10,"maximum":50}}})");
	T.Send(TEXT("first"),*Schema.Replace(TEXT("%s"),TEXT("first")));
	T.Send(TEXT("second"),*Schema.Replace(TEXT("%s"),TEXT("second")));
	auto Early = T.Send(TEXT("early"),TEXT(R"({"do":[{"do":"attribute_change","owner":"first","attribute":"health","amount":-15},{"do":"attribute_change","owner":"first","attribute":"cap","amount":40},{"do":"attribute_amount","owner":"first","attribute":"health"}]})"));
	auto Late = T.Send(TEXT("late"),TEXT(R"({"do":[{"do":"attribute_change","owner":"second","attribute":"cap","amount":40},{"do":"attribute_change","owner":"second","attribute":"health","amount":-15}]})"));
	TestEqual(TEXT("hit before cap"),Int(*Parse(Early.Output),TEXT("amount")),int64(60));
	TestEqual(TEXT("cap before hit"),Int(*Parse(Late.Output),TEXT("amount")),int64(70));
	TestTrue(TEXT("outer to inner then remaining hit"),Early.Events.Num()>=5 &&
		Str(*Early.Events[0]->AsObject(),TEXT("attribute"))==TEXT("outer") &&
		Str(*Early.Events[2]->AsObject(),TEXT("attribute"))==TEXT("inner") &&
		Str(*Early.Events[4]->AsObject(),TEXT("attribute"))==TEXT("health"));
	auto Floor = T.Send(TEXT("floor"),TEXT(R"({"do":"attribute_change","owner":"first","attribute":"health","amount":-500,"not_below":1})"));
	TestEqual(TEXT("nonlethal"),Int(*Parse(Floor.Output),TEXT("amount")),int64(1));
	auto Crossing = T.Send(TEXT("refill"),TEXT(R"({"do":[{"do":"attribute_change","owner":"first","attribute":"health","amount":-1},{"do":"attribute_change","owner":"first","attribute":"health","amount":200},{"do":"attribute_change","owner":"first","attribute":"health","amount":-80}]})"));
	int32 Empty = 0, Full = 0;
	for (const auto& Event : Crossing.Events)
	{
		Empty += Str(*Event->AsObject(),TEXT("event"))==TEXT("attribute_empty");
		Full += Str(*Event->AsObject(),TEXT("event"))==TEXT("attribute_full");
	}
	TestTrue(TEXT("one crossing survives refill"),Empty==1 && Full==1);
	auto Silent = T.Send(TEXT("empty"),TEXT(R"({"do":"attribute_change","owner":"first","attribute":"health","amount":-1})"));
	TestTrue(TEXT("no repeated crossing starting empty"),Silent.Events.IsEmpty());

	// 100 hits of 0.4 points must leave exactly four units to spend.
	FString Hits = TEXT(R"({"do":"attribute_settle","steps":[)");
	for (int32 I=0; I<100; ++I)
	{
		if (I) Hits += TEXT(",");
		Hits += TEXT(R"({"do":"attribute_change","owner":"first","attribute":"mana","amount":-0.4})");
	}
	Hits += TEXT("]}");
	T.Send(TEXT("hits"),*Hits);
	T.Send(TEXT("fraction"),TEXT(R"({"do":"attribute_spend","owner":"first","attribute":"mana","amount":0.4})"),0,TEXT("invalid_cost"));
	const TCHAR* Read = TEXT(R"({"do":"attribute_amount","owner":"first","attribute":"mana"})");
	TestEqual(TEXT("exact remaining units"),Int(*Parse(T.Send(TEXT("check"),Read).Output),TEXT("units")),int64(4));

	FESGRequest R;
	R.Scope=TEXT("test_world");
	R.Issuer=TEXT("alice");
	R.Input=TEXT(R"({"do":[{"do":"attribute_spend","owner":"first","costs":[{"attribute":"mana","amount":1},{"attribute":"mana","amount":3}]},{"do":"rule_change","key":"reward","amount":1}]})");
	FString Won, Lost;
	int32 Paid = 0, Denied = 0;
	for (const TCHAR* Key : {TEXT("left"),TEXT("right")})
	{
		R.Request = Key;
		Submit(T.Db.ToSharedRef(),R,[&, Key](FESGResult Result)
		{
			if (Result.bAccepted && Result.bTerminal) { ++Paid; Won=Key; }
			else if (Result.bTerminal && Result.Reason==TEXT("too_expensive")) { ++Denied; Lost=Key; }
		});
	}
	T.Drain();
	if (!TestTrue(TEXT("two spenders, one reward"),Paid==1 && Denied==1) || !T.Reopen()) return false;
	R.Request=Won;
	const auto Replay=T.Run(R);
	TestTrue(TEXT("lost acknowledgement after reopen"),Replay.bAccepted && Replay.bReplay && Replay.Events.IsEmpty());
	R.Request=Lost;
	const auto Refusal=T.Run(R);
	TestTrue(TEXT("stable losing request"),!Refusal.bAccepted && Refusal.bReplay && Refusal.Reason==TEXT("too_expensive"));
	TestEqual(TEXT("zero after retry"),Int(*Parse(T.Send(TEXT("balance"),Read).Output),TEXT("units"),-1),int64(0));
	auto Reward = T.Send(TEXT("reward"),TEXT(R"({"do":"rule_read","key":"reward"})"));
	TestEqual(TEXT("single award"),Int(*Parse(Reward.Output),TEXT("value"),-1),int64(1));
	return true;
}
#endif
