// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectCommittedCuesSQL, TEXT("UnrealExtendedSQLGameplay.Effects.CommittedCuesSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectCommittedCuesSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"alice\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":50,\"tells\":true,\"absorbed_by\":\"ward\"},\"ward\":{\"kind\":\"pool\",\"amount\":6}}},{\"do\":\"attribute_add\",\"owner\":\"bob\",\"attributes\":{\"power\":{\"amount\":20}}},{\"do\":\"effect_apply\",\"effect\":\"armor\",\"owner\":\"alice\",\"lifetime\":\"endless\",\"alters\":[{\"attribute\":\"health\",\"times\":0.5}]},{\"do\":\"effect_define\",\"effect\":\"strike\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":-20}],\"shows\":[{\"cue\":\"impact\",\"on\":\"ticked\",\"only\":\"changed\",\"amount\":{\"change\":\"health\"},\"absolute\":true,\"range\":[0,10],\"socket\":\"head\",\"fallback\":\"world\",\"reliable\":true},{\"cue\":\"number\",\"on\":\"ticked\",\"only\":\"changed\",\"amount\":{\"change\":\"health\"},\"absolute\":true,\"range\":[0,10],\"socket\":\"head\",\"fallback\":\"skip\",\"reliable\":true,\"for\":\"source\"}]}]}"));
	Step(TEXT("strike"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"alice\",\"source\":\"bob\",\"effect\":\"strike\"}"));
	if (!T.Reopen()) return false;
	Step(TEXT("strike"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"alice\",\"source\":\"bob\",\"effect\":\"strike\"}"));
	TestTrue(TEXT("Replaying cannot publish another impact"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_cues\",\"owner\":\"alice\",\"generation\":1}"));
	TestTrue(TEXT("0 authorized impacts"),Arr(*Out,TEXT("impacts")).Num()==0);
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_cues\",\"owner\":\"alice\",\"generation\":1,\"after\":0,\"fields\":[]}"));
	TestTrue(TEXT("0 authorized impacts"),Arr(*Out,TEXT("impacts")).Num()==0);
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_cues\",\"owner\":\"alice\",\"generation\":1,\"after\":0,\"fields\":[\"health\"],\"visible\":false}"));
	TestTrue(TEXT("0 authorized impacts"),Arr(*Out,TEXT("impacts")).Num()==0);
	Step(TEXT("step_5"), TEXT("{\"do\":\"effect_cues\",\"owner\":\"alice\",\"generation\":1,\"after\":0,\"fields\":[\"health\"],\"socket_ready\":false}"));
	TestTrue(TEXT("1 authorized impacts"),Arr(*Out,TEXT("impacts")).Num()==1);
	if (Arr(*Out,TEXT("impacts")).Num()!=1) return false;
	const auto Impact=Arr(*Out,TEXT("impacts"))[0]->AsObject();
	TestTrue(TEXT("Armor, shield and world fallback"),Str(*Impact,TEXT("cue"))==TEXT("impact") && Str(*Impact,TEXT("attach"))==TEXT("world") && Num(*Impact,TEXT("strength"))==.4 && Bool(*Impact,TEXT("reliable")) && !Impact->HasField(TEXT("recipient")) && !Impact->HasField(TEXT("field")));
	const auto Last = Int(*Out,TEXT("watermark"));
	auto Poll=MakeShared<FJsonObject>();
	Poll->SetStringField(TEXT("do"),TEXT("effect_cues"));
	Poll->SetStringField(TEXT("owner"),TEXT("alice"));
	Poll->SetNumberField(TEXT("generation"),1);
	Poll->SetNumberField(TEXT("after"),Last);
	Poll->SetArrayField(TEXT("fields"),{MakeShared<FJsonValueString>(TEXT("health"))});
	Step(TEXT("dedup"),*Json(*Poll));
	TestTrue(TEXT("0 authorized impacts"),Arr(*Out,TEXT("impacts")).Num()==0);
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_cues\",\"owner\":\"alice\",\"generation\":1,\"after\":0,\"fields\":[\"health\"]}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("1 authorized impacts"),Arr(*Out,TEXT("impacts")).Num()==1);
	Step(TEXT("step_7"), TEXT("{\"do\":\"effect_cues\",\"owner\":\"alice\",\"generation\":1,\"after\":0,\"fields\":[\"health\"],\"socket_ready\":false}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("0 authorized impacts"),Arr(*Out,TEXT("impacts")).Num()==0);
	Step(TEXT("step_8"), TEXT("{\"do\":\"effect_cues\",\"owner\":\"alice\",\"generation\":1,\"after\":0,\"fields\":[\"health\"]}"), 0, TEXT(""), TEXT("outsider"));
	TestTrue(TEXT("0 authorized impacts"),Arr(*Out,TEXT("impacts")).Num()==0);
	Step(TEXT("step_9"), TEXT("{\"do\":\"effect_define\",\"effect\":\"frost\",\"seconds\":5,\"period\":1,\"on_tick\":[{\"attribute\":\"health\",\"amount\":-2}],\"shows\":[{\"cue\":\"loop\",\"lasts\":true,\"socket\":\"head\",\"fallback\":\"skip\"},{\"cue\":\"impact\",\"on\":\"ticked\",\"only\":\"changed\",\"amount\":{\"change\":\"health\"},\"absolute\":true,\"range\":[0,10],\"socket\":\"head\",\"fallback\":\"world\",\"reliable\":true}]}"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"effect_apply\",\"effect\":\"frost\",\"owner\":\"alice\"}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"effect_advance\"}"), 1000);
	if (!T.Reopen()) return false;
	Step(TEXT("step_12"), TEXT("{\"do\":\"effect_cues\",\"owner\":\"alice\",\"generation\":1}"), 1000);
	TestTrue(TEXT("0 authorized impacts"),Arr(*Out,TEXT("impacts")).Num()==0);
	TestTrue(TEXT("One loop after reconnect"),Int(*Out,TEXT("count"))==1);
	Step(TEXT("new_impacts"),*Json(*Poll),1000);
	TestTrue(TEXT("1 authorized impacts"),Arr(*Out,TEXT("impacts")).Num()==1);
	Step(TEXT("step_13"), TEXT("{\"do\":\"effect_cues\",\"owner\":\"alice\",\"generation\":1,\"socket_ready\":false}"), 1000);
	TestTrue(TEXT("Socket skip"),Int(*Out,TEXT("count"))==0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectProgramValidationSQL, TEXT("UnrealExtendedSQLGameplay.Effects.ProgramValidationSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectProgramValidationSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"alice\",\"attributes\":{\"health\":{\"kind\":\"pool\",\"amount\":50,\"tells\":true,\"absorbed_by\":\"ward\"},\"ward\":{\"kind\":\"pool\",\"amount\":6}}},{\"do\":\"attribute_add\",\"owner\":\"bob\",\"attributes\":{\"power\":{\"amount\":20}}},{\"do\":\"effect_define\",\"effect\":\"range\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"random\":[-4,-2]}}]}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"alice\",\"effect\":\"range\"}"), 0, TEXT("missing_seed"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"effect_preview\",\"plan\":{\"do\":\"effect_apply\",\"owner\":\"alice\",\"effect\":\"range\",\"seed\":4}}"));
	TestTrue(TEXT("Preview does not draw"),!Bool(*Out,TEXT("value")) && Str(*Out,TEXT("status"))==TEXT("missing_seed"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"effect_check\",\"effects\":[{\"effect\":\"bad\",\"needs\":{\"to_start\":{\"all\":[]}}},{\"effect\":\"mask\",\"reacts\":{\"immune_to\":[{\"tags\":{\"all\":\"bad\"}}]}},{\"effect\":\"curve\",\"on_tick\":[{\"attribute\":\"health\",\"amount\":{\"curve\":[[0,1],[1,2]],\"shape\":\"smooth\",\"at\":{\"number\":1}}}]}]}"));
	TestTrue(TEXT("Bad conditions and tangents"),Arr(*Out,TEXT("problems")).Num()==3);
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_amount\",\"owner\":\"alice\",\"attribute\":\"health\"}"));
	TestTrue(TEXT("No test debit"),Int(*Out,TEXT("amount"))==50);
	Step(TEXT("step_6"), TEXT("{\"do\":\"effect_apply\",\"owner\":\"alice\",\"effect\":\"chance\",\"lifetime\":\"endless\",\"seed\":4,\"needs\":{\"chance\":0}}"), 0, TEXT("chance"));
	return true;
}
#endif
