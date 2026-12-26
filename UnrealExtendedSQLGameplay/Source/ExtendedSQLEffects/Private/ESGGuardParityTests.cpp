// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGGuardParity,TEXT("UnrealExtendedSQLGameplay.Effects.GuardParitySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGGuardParity::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	const TCHAR* Operations[]={TEXT("add"),TEXT("multiply"),TEXT("divide"),TEXT("set")};
	const TCHAR* Amounts[]={TEXT("-50"),TEXT("0.5"),TEXT("2"),TEXT("50")};
	for (int32 I=0; I<4; ++I)
	{
		const FString Owner=FString::Printf(TEXT("target_%d"),I);
		const auto Setup=FString::Printf(TEXT(R"({"do":[
			{"do":"attribute_add","owner":"%s","attributes":{"health":{"kind":"pool","amount":100,"absorbed_by":"shield"},"shield":{"kind":"pool","amount":15}}},
			{"do":"effect_apply","owner":"%s","effect":"armor","lifetime":"endless","alters":[{"attribute":"health","plus":-10}]}
		]})"),*Owner,*Owner);
		T.Send(*(Owner+TEXT("_setup")),*Setup);
		const auto Hit=FString::Printf(TEXT(R"({"do":"effect_hit","owner":"%s","attribute":"health","op":"%s","amount":%s})"),
			*Owner,Operations[I],Amounts[I]);
		const auto Reply=T.Send(*Owner,*Hit);
		const auto O=Parse(Reply.Output);
		TestTrue(Owner,Int(*O,TEXT("requested"))==-50 && Int(*O,TEXT("guarded"))==-40 &&
			Int(*O,TEXT("absorbed"))==15 && Int(*O,TEXT("applied"))==-25 && Int(*O,TEXT("amount"))==75);
	}
	T.Send(TEXT("pair"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"hero","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"effect_apply","owner":"hero","effect":"armor","lifetime":"endless","alters":[{"attribute":"health","plus":-10}]}
	]})"));
	const auto* Hits=TEXT(R"({"do":[
		{"do":"effect_hit","owner":"hero","attribute":"health","op":"multiply","amount":0.5},
		{"do":"effect_hit","owner":"hero","attribute":"health","op":"multiply","amount":0.5}
	]})");
	const auto Both=T.Send(TEXT("halve"),Hits);
	const auto End=Parse(Both.Output);
	TestTrue(TEXT("The second blow halves the already guarded value"),Int(*End,TEXT("amount"))==40 &&
		Int(*End,TEXT("requested"))==-30 && Int(*End,TEXT("guarded"))==-20);
	if (!T.Reopen()) return false;
	const auto Replay=T.Send(TEXT("halve"),Hits);
	TestTrue(TEXT("Original receipt after reopening"),Replay.bReplay && Replay.Output.Equals(Both.Output,ESearchCase::CaseSensitive) && Replay.Events.IsEmpty());
	T.Send(TEXT("unavailable"),TEXT(R"({"do":[
		{"do":"effect_define","effect":"retaliate","duration_ms":50,"labels":["retaliation"]},
		{"do":"attribute_add","owner":"mage","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"effect_apply","owner":"mage","effect":"missing","lifetime":"endless","alters":[
			{"attribute":"health","times":0.5,"plus":{"attribute":"pierce","of":"striker"},"refuse":true},
			{"attribute":"health","times":{"attribute":"factor","of":"striker"},"plus":4}
		],"starts":[{"on":"altered","effect":"retaliate"}]}
	]})"));
	const auto Reply=T.Send(TEXT("strike"),TEXT(R"({"do":"effect_hit","owner":"mage","attribute":"health","amount":-10})"));
	const auto O=Parse(Reply.Output);
	TestTrue(TEXT("No partial guard, reaction or refusal"),Int(*O,TEXT("amount"))==90 &&
		Int(*O,TEXT("skipped_guards"))==2 && Str(*O,TEXT("guard_problem"))==TEXT("plus") &&
		Reply.Events.Num()==1 && Str(*Reply.Events[0]->AsObject(),TEXT("event"))==TEXT("attribute_changed"));
	return true;
}
#endif
