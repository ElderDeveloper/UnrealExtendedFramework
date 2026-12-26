// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectFilteredSources,"UnrealExtendedSQLGameplay.Effects.FilteredSourcesSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectFilteredSources::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	const auto Setup=T.Send(TEXT("setup"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"ada","attributes":{
			"speed":{"amount":10},"guard":{"amount":4},"power":{"amount":1},"twice":{"formula":{"attribute":"speed","times":2}}}},
		{"do":"attribute_modify","owner":"ada","source":"boots","parts":[{"key":"fast","attribute":"speed","op":"add","amount":2}]},
		{"do":"attribute_modify","owner":"ada","source":"cloak","parts":[{"key":"fast","attribute":"speed","op":"add","amount":5}]},
		{"do":"effect_apply","effect":"echo","owner":"ada","lifetime":"endless","while_active":[
			{"attribute":"speed","amount":{"attribute":"speed","when":"always","read":"bonus","only_from":["boots"]}}]},
		{"do":"effect_apply","effect":"guard_echo","owner":"ada","lifetime":"endless","while_active":[
			{"attribute":"guard","amount":{"attribute":"speed","when":"always","read":"bonus","only_from":["effect_1"]}}]}
	]})"));
	if (!Setup.bAccepted) return false;
	auto Read=[&](const TCHAR* Key,const TCHAR* Field,int64 Expected)
	{
		const FString Body=FString::Printf(TEXT(R"({"do":"attribute_amount","owner":"ada","attribute":"%s"})"),Field);
		const auto View=T.Send(Key,*Body);
		TestEqual(Key,Int(*Parse(View.Output),TEXT("amount"),-1),Expected);
	};
	Read(TEXT("initial_speed"),TEXT("speed"),19);
	Read(TEXT("initial_guard"),TEXT("guard"),6);
	if (!T.Reopen()) return false;
	// The unfiltered total stays at 17 before resolving the live readers.
	T.Send(TEXT("swap"),TEXT(R"({"do":[
		{"do":"attribute_modify","owner":"ada","source":"boots","parts":[{"key":"fast","attribute":"speed","op":"add","amount":4}]},
		{"do":"attribute_modify","owner":"ada","source":"cloak","parts":[{"key":"fast","attribute":"speed","op":"add","amount":3}]},
		{"do":"effect_advance"}
	]})"));
	Read(TEXT("new_speed"),TEXT("speed"),21);
	Read(TEXT("new_guard"),TEXT("guard"),8);
	T.Send(TEXT("unequip"),TEXT(R"({"do":[
		{"do":"attribute_modify","owner":"ada","source":"boots","parts":[]},
		{"do":"effect_advance"}
	]})"));
	Read(TEXT("no_boots"),TEXT("speed"),13);
	Read(TEXT("no_echo"),TEXT("guard"),4);
	// This member really would contribute to its own input, through a formula.
	T.Send(TEXT("direct_loop"),TEXT(R"({"do":"effect_apply","effect":"bad","owner":"ada","lifetime":"endless",
		"while_active":[{"attribute":"speed","amount":{"attribute":"twice","only_from":["effect_3"],"when":"always"}}]})"),
		0,TEXT("effect_dependency_cycle"));
	const auto Base=T.Send(TEXT("base"),TEXT(R"({"do":"effect_apply","effect":"base","owner":"ada","lifetime":"endless",
		"while_active":[{"attribute":"speed","amount":{"curve":[[0,0],[100,50]],
			"at":{"attribute":"twice","only_from":[],"when":"always"}}}]})"));
	TestEqual(TEXT("Rejected cycle consumed no handle"),Str(*Parse(Base.Output),TEXT("handle")),FString(TEXT("effect_3")));
	Read(TEXT("base_only"),TEXT("speed"),23);
	T.Send(TEXT("base_edit"),TEXT(R"({"do":[
		{"do":"attribute_change","owner":"ada","attribute":"speed","amount":1},
		{"do":"effect_advance"}
	]})"));
	Read(TEXT("base_updated"),TEXT("speed"),25);
	T.Send(TEXT("reader"),TEXT(R"({"do":"effect_apply","effect":"reader","owner":"ada","lifetime":"endless",
		"while_active":[{"attribute":"power","amount":{"attribute":"guard","only_from":["effect_5"],"when":"always"}}]})"));
	if (!T.Reopen()) return false;
	T.Send(TEXT("back_edge"),TEXT(R"({"do":"effect_apply","effect":"writer","owner":"ada","lifetime":"endless",
		"while_active":[{"attribute":"guard","amount":{"attribute":"power","only_from":["effect_4"],"when":"always"}}]})"),
		0,TEXT("effect_dependency_cycle"));
	Read(TEXT("unchanged_power"),TEXT("power"),5);
	Read(TEXT("unchanged_guard"),TEXT("guard"),4);
	return true;
}
#endif
