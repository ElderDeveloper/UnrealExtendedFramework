// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectCuePrivacy, TEXT("UnrealExtendedSQLGameplay.Effects.CuePrivacySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectCuePrivacy::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	const TCHAR* Begin = TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"power":{"amount":40},"hidden":{"amount":7}}},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":70}}},
		{"do":"attribute_add","owner":"cara","attributes":{"power":{"amount":60}}},
		{"do":"effect_apply","effect":"sense","owner":"alice","source":"bob","origin":"cara","lifetime":"endless",
		 "inputs":{"private_bid":53},
		 "shows":[
			{"cue":"live","lasts":true,"amount":{"attribute":"power"}},
			{"cue":"snapshot","lasts":true,"amount":{"when":"start","curve":[[0,0],[100,10]],"at":{"attribute":"power"}}},
			{"cue":"readout","on":"applied","amount":{"curve":[[0,0],[100,10]],"at":{"attribute":"power"}}},
			{"cue":"conditional","lasts":true,"if":{"all":[{"not":{"attribute":"hidden","at_most":5}}]}},
			{"cue":"conditional_once","on":"applied","if":{"any":[{"attribute":"hidden","at_least":5}]}},
			{"cue":"external","lasts":true,"amount":{"of":"source","attribute":"power","when":"start"}},
			{"cue":"external_once","on":"applied","amount":{"of":"source","attribute":"power"}},
			{"cue":"named","lasts":true,"amount":{"given":"private_bid"}},
			{"cue":"named_once","on":"applied","amount":{"given":"private_bid"}},
			{"cue":"echo","lasts":true,"for":"source"},
			{"cue":"ping","on":"applied","for":"source"},
			{"cue":"origin_echo","lasts":true,"for":"origin"},
			{"cue":"origin_ping","on":"applied","for":"origin"}
		 ]}
	]})");
	if (!SQL.Send(TEXT("apply"),Begin).bAccepted) return false;
	SQL.Send(TEXT("boost"),TEXT(R"({"do":"attribute_change","owner":"alice","attribute":"power","amount":10})"));
	if (!SQL.Reopen()) return false;
	const auto Replay = SQL.Send(TEXT("apply"),Begin);
	TestTrue(TEXT("No repeat publication on restart"),Replay.bReplay && Replay.Events.IsEmpty());
	auto Poll = [&](const TCHAR* Request,const TCHAR* Viewer,const TCHAR* Policy,int32 Loops,int32 Impacts)
	{
		auto Query = Parse(Policy);
		Query->SetStringField(TEXT("do"),TEXT("effect_cues"));
		Query->SetStringField(TEXT("owner"),TEXT("alice"));
		Query->SetNumberField(TEXT("generation"),1);
		Query->SetNumberField(TEXT("after"),0);
		const auto Response = SQL.Send(Request,*Json(*Query),0,TEXT(""),Viewer);
		const auto View = Parse(Response.Output);
		TestEqual(FString(Request)+TEXT(" authorized loops"),Int(*View,TEXT("count"),-1),int64(Loops));
		TestEqual(FString(Request)+TEXT(" authorized impacts"),Arr(*View,TEXT("impacts")).Num(),Impacts);
		for (const auto* Private : {TEXT("cue_access"),TEXT("power"),TEXT("hidden"),TEXT("private_bid"),TEXT("bob"),TEXT("cara"),TEXT("recipient")})
			TestFalse(FString(Request)+TEXT(" projection excludes ")+Private,Response.Output.Contains(Private));
		return View;
	};
	auto Strength = [](const FJsonObject& View,const TCHAR* Key)
	{
		const auto* Loops = Obj(View,TEXT("loops"));
		const auto* Loop = Loops ? Obj(*Loops,FString(TEXT("effect_1/"))+Key) : nullptr;
		return Loop ? Num(*Loop,TEXT("strength"),-1) : -1.;
	};
	Poll(TEXT("hidden"),TEXT("alice"),TEXT("{}"),0,0);
	const auto Personal = Poll(TEXT("field"),TEXT("alice"),TEXT(R"({"fields":["power"]})"),2,1);
	TestEqual(TEXT("Current permitted value"),Strength(*Personal,TEXT("live")),50.);
	TestEqual(TEXT("Pinned curve"),Strength(*Personal,TEXT("snapshot")),4.);
	if (Arr(*Personal,TEXT("impacts")).Num()==1)
		TestEqual(TEXT("Original committed strength"),Num(*Arr(*Personal,TEXT("impacts"))[0]->AsObject(),TEXT("strength")),4.);
	Poll(TEXT("guard"),TEXT("alice"),TEXT(R"({"fields":["hidden"]})"),1,1);
	Poll(TEXT("wrong_program"),TEXT("alice"),TEXT(R"({"input_fields":{"other":["private_bid"]}})"),0,0);
	const auto Named = Poll(TEXT("input"),TEXT("alice"),TEXT(R"({"input_fields":{"sense":["private_bid"]}})"),1,1);
	TestEqual(TEXT("Input grant names its effect"),Strength(*Named,TEXT("named")),53.);
	Poll(TEXT("wrong_source"),TEXT("alice"),TEXT(R"({"related_fields":{"cara":{"generation":3,"fields":["power"]}}})"),0,0);
	Poll(TEXT("wrong_life"),TEXT("alice"),TEXT(R"({"related_fields":{"bob":{"generation":1,"fields":["power"]}}})"),0,0);
	const TCHAR* SourceGrant = TEXT(R"({"related_fields":{"bob":{"generation":2,"fields":["power"]}}})");
	const auto External = Poll(TEXT("source_field"),TEXT("alice"),SourceGrant,1,1);
	TestEqual(TEXT("Bound source value"),Strength(*External,TEXT("external")),70.);
	Poll(TEXT("withdrawn"),TEXT("alice"),TEXT(R"({"fields":[]})"),0,0);
	Poll(TEXT("source"),TEXT("bob"),TEXT("{}"),1,1);
	Poll(TEXT("origin"),TEXT("cara"),TEXT("{}"),1,1);
	Poll(TEXT("none"),TEXT("observer"),SourceGrant,0,0);
	SQL.Send(TEXT("invalid"),TEXT(R"({"do":"effect_cues","owner":"alice","generation":1,"related_fields":{"bob":{"fields":["power"]}}})"),
		0,TEXT("invalid_fields"));
	SQL.Send(TEXT("replace"),TEXT(R"({"do":[
		{"do":"attribute_remove","owner":"bob","generation":2},
		{"do":"attribute_remove","owner":"cara","generation":3},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":10}}},
		{"do":"attribute_add","owner":"cara","attributes":{"power":{"amount":15}}}
	]})"));
	if (!SQL.Reopen()) return false;
	Poll(TEXT("recycled_source"),TEXT("bob"),TEXT("{}"),0,0);
	Poll(TEXT("recycled_origin"),TEXT("cara"),TEXT("{}"),0,0);
	Poll(TEXT("expired_permission"),TEXT("alice"),SourceGrant,0,0);
	Poll(TEXT("different_subject"),TEXT("alice"),TEXT(R"({"related_fields":{"bob":{"generation":4,"fields":["power"]}}})"),0,0);
	Poll(TEXT("unaffected"),TEXT("alice"),TEXT(R"({"fields":["power"]})"),2,1);
	return true;
}
#endif
