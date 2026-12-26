// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectCalculation.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"
#include "ESGWorldFacts.h"
#include "ESQLFunctions.h"
#include "Misc/ScopeExit.h"

namespace ESGEffects
{
static FString ComputeStep(ESG::Tests::FSQLFixture& T, const TCHAR* Key, const TCHAR* Query,
	int64 Now=0, const TCHAR* Failure=TEXT(""))
{
	const auto Ticket=T.Send(Key,Query,Now);
	if (!Ticket.bAccepted) return {};
	auto Output=MakeShared<FString>();
	auto Error=MakeShared<FString>(TEXT("unanswered"));
	FESGEffectCalculation::Resolve(T.Db.ToSharedRef(), Ticket.Output,[Output,Error](FString Step,FString Reason)
	{
		*Output=MoveTemp(Step);
		*Error=MoveTemp(Reason);
	});
	T.Drain();
	T.Test.TestEqual(FString(Key)+TEXT(" calculation"),*Error,FString(Failure));
	T.Test.TestEqual(FString(Key)+TEXT(" answer"),Output->IsEmpty(),bool(*Failure));
	return *Output;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectCalculationSQL,TEXT("UnrealExtendedSQLGameplay.Effects.CalculationSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectCalculationSQL::RunTest(const FString&)
{
	using namespace ESG;
	using ESGEffects::ComputeStep;
	const auto FunctionName=TEXT("esg_test_strike");
	if (!TestTrue(TEXT("Register test calculation"),ESQLFunctions::Register(FunctionName,[](const FString& Known,const FString& Given)
	{
		const auto Args=ESG::Parse(Given);
		const auto* Options=ESG::Obj(*Args,TEXT("settings"));
		if (!Options || IsInGameThread() || ESG::Int(*Args,TEXT("version"))!=1) return FESQLValue::Text(TEXT("{}"));
		const int64 Factor=ESG::Int(*Options,TEXT("factor"));
		const int64 Power=ESG::Int(*ESG::Parse(Known),TEXT("power"));
		if (!Factor) return FESQLValue::Text(TEXT(R"({"version":1,"outputs":[{"name":"damage","value":-4},{"name":"damage","value":-5}]})"));
		if (Factor==3) return FESQLValue::Text(TEXT(R"({"version":1,"outputs":[{"name":"damage","value":-1}]})"));
		if (Factor==4) return FESQLValue::Text(TEXT(R"({"version":1,"outputs":[{"name":"damage","value":-1},{"name":"award","value":0.5}]})"));
		if (Factor==5) return FESQLValue::Text(TEXT(R"({"version":1,"outputs":[{"name":"damage","value":-1},{"name":"award","value":2},{"name":"extra","value":7}]})"));
		if (Factor==6) return FESQLValue::Text(TEXT(R"({"version":2,"outputs":[{"name":"damage","value":-1},{"name":"award","value":2}]})"));
		return FESQLValue::Text(FString::Printf(TEXT(R"({"version":1,"outputs":[{"name":"damage","value":%lld},{"name":"award","value":2}]})"),-Power*Factor));
	}))) return false;
	ON_SCOPE_EXIT { ESQLFunctions::Unregister(FunctionName); };
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100},"score":{"amount":0}}},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":4}}},
		{"do":"attribute_add","owner":"cara","attributes":{"stat":{"amount":1}}},
		{"do":"effect_define","effect":"strike","calculates":[{"name":"hit","call":"esg_test_strike","version":1,
		 "with":{"power":{"attribute":"power","of":"source"}},"settings":{"factor":2},"outputs":{"damage":"number","award":"whole"}}],
		 "on_tick":[{"attribute":"health","amount":{"call":"hit","out":"damage"}},{"attribute":"score","amount":{"call":"hit","out":"award"}}]},
		{"do":"effect_define","effect":"invalid_result","calculates":[{"name":"hit","call":"esg_test_strike","version":1,
		 "outputs":{"damage":"number","award":"whole"}}],"on_tick":[{"attribute":"health","amount":{"call":"hit","out":"damage"}}]}
	]})")).bAccepted) return false;
	const auto Query=TEXT(R"({"do":"effect_calculation","step":{"do":"effect_apply","effect":"strike","owner":"alice","source":"bob","others":{"helper":"cara"}}})");
	const auto Health=TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"health"})");
	const auto Score=TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"score"})");
	T.Send(TEXT("missing"),TEXT(R"({"do":"effect_apply","effect":"strike","owner":"alice","source":"bob"})"),0,TEXT("missing_calculation"));
	ComputeStep(T,TEXT("duplicate"),TEXT(R"({"do":"effect_calculation","step":{"do":"effect_apply","effect":"invalid_result","owner":"alice"}})"),0,TEXT("invalid_calculation_output"));
	const auto First=ComputeStep(T,TEXT("capture"),Query);
	if (First.IsEmpty() || !T.Send(TEXT("paid"),*First).bAccepted || !T.Reopen()) return false;
	TestTrue(TEXT("Replay does not run the computation"),T.Send(TEXT("paid"),*First).bReplay);
	TestEqual(TEXT("First output"),Int(*Parse(T.Send(TEXT("life"),Health).Output),TEXT("amount")),int64(92));
	TestEqual(TEXT("Second output"),Int(*Parse(T.Send(TEXT("points"),Score).Output),TEXT("amount")),int64(2));
	auto Stale=[&](const TCHAR* Role,const TCHAR* Change)
	{
		auto Input=ComputeStep(T,*(FString(TEXT("calculate_"))+Role),Query);
		T.Send(*(FString(TEXT("change_"))+Role),Change);
		if (!Input.IsEmpty()) T.Send(*(FString(TEXT("reject_"))+Role),*Input,0,TEXT("stale_calculation"));
	};
	Stale(TEXT("source"),TEXT(R"({"do":"attribute_change","owner":"bob","attribute":"power","amount":1})"));
	Stale(TEXT("target"),TEXT(R"({"do":"attribute_change","owner":"alice","attribute":"score","amount":1})"));
	Stale(TEXT("dependency"),TEXT(R"({"do":"attribute_change","owner":"cara","attribute":"stat","amount":1})"));
	const auto Obsolete=ComputeStep(T,TEXT("before_publish"),Query);
	for (int32 Factor=3; Factor<=6; ++Factor)
	{
		const auto Replacement=FString::Printf(TEXT(R"({"do":"effect_define","effect":"strike","calculates":[{"name":"hit",
		 "call":"esg_test_strike","version":1,"settings":{"factor":%d},"outputs":{"damage":"number","award":"whole"}}],
		 "on_tick":[{"attribute":"health","amount":{"call":"hit","out":"damage"}}]})"),Factor);
		if (!T.Send(*FString::Printf(TEXT("republish_%d"),Factor),*Replacement).bAccepted) return false;
		if (Factor==3) T.Send(TEXT("stale_catalog"),*Obsolete,0,TEXT("stale_calculation"));
		ComputeStep(T,*FString::Printf(TEXT("invalid_%d"),Factor),Query,0,TEXT("invalid_calculation_output"));
	}
	TestEqual(TEXT("No stale damage"),Int(*Parse(T.Send(TEXT("final_life"),Health).Output),TEXT("amount")),int64(92));
	TestEqual(TEXT("Only independent score change"),Int(*Parse(T.Send(TEXT("final_score"),Score).Output),TEXT("amount")),int64(3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectWorldCalculationSQL,TEXT("UnrealExtendedSQLGameplay.Effects.WorldCalculationSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectWorldCalculationSQL::RunTest(const FString&)
{
	using namespace ESG;
	using ESGEffects::ComputeStep;
	int32 Revision=1, Power=-5, Observed=0;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"health":{"kind":"pool","amount":100}}},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"amount":3}}},
		{"do":"effect_apply","owner":"alice","effect":"wind","source":"bob","duration_ms":50,"period_ms":10,
		 "calculates":[{"name":"breeze","world":"gust","revision":"gust_rev","of":"source","version":1,"when":"tick","outputs":{"value":"number"}}],
		 "on_tick":[{"attribute":"health","amount":{"call":"breeze","out":"value"}}]}
	]})")).bAccepted) return false;
	FESGRequest Wake;
	Wake.Scope=TEXT("test_world");
	Wake.Issuer=TEXT("alice");
	Wake.Request=TEXT("wake");
	Wake.Now=10;
	Wake.bTrace=true;
	Wake.Input=TEXT(R"({"do":"effect_advance"})");
	const auto Waiting=T.Run(Wake);
	if (!TestTrue(TEXT("World read must park on the ordinary path"),Waiting.bAccepted && !Waiting.Cost.bProjected &&
		Int(*Parse(Waiting.Output),TEXT("parked"))==1)) return false;
	if (!T.Reopen()) return false;
	const auto Query=TEXT(R"({"do":"effect_calculation","step":{"do":"effect_capture","owner":"alice","handle":"effect_1","generation":1,"revision":1,"due":10,"ordinal":0}})");
	const auto Health=TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"health"})");
	ComputeStep(T,TEXT("unavailable"),Query,10,TEXT("missing_provider"));
	auto RegisterValue=[&]()
	{
		return UESGWorldFacts::Register(T.Db.ToSharedRef(),TEXT("gust"),1,
			[&](const FString& Scope,const FString& Issuer,const FString& Target)
			{
				FESGWorldSample Sample;
				Sample.Known=IsInGameThread() && Target==TEXT("bob") && Scope==TEXT("test_world") && Issuer==TEXT("alice");
				Sample.Value=Power;
				++Observed;
				return Sample;
			});
	};
	const auto Provider=RegisterValue();
	UESGWorldFacts::Register(T.Db.ToSharedRef(),TEXT("gust_rev"),1,[&](const FString&,const FString&,const FString&)
	{
		FESGWorldSample Sample;
		Sample.Known=IsInGameThread();
		Sample.Value=Revision;
		return Sample;
	});
	auto Input=ComputeStep(T,TEXT("before_change"),Query,10);
	if (Input.IsEmpty()) return false;
	++Revision;
	T.Send(TEXT("counter"),*Input,10,TEXT("stale_calculation"));
	Input=ComputeStep(T,TEXT("before_swap"),Query,10);
	TestTrue(TEXT("Remove source"),UESGWorldFacts::Remove(T.Db.ToSharedRef(),Provider));
	TestTrue(TEXT("Install replacement"),RegisterValue().IsValid());
	T.Send(TEXT("replaced"),*Input,10,TEXT("stale_calculation"));
	Input=ComputeStep(T,TEXT("before_apply"),Query,10);
	if (Input.IsEmpty() || !T.Send(TEXT("first"),*Input,10).bAccepted) return false;
	TestTrue(TEXT("No new observation on receipt replay"),T.Send(TEXT("first"),*Input,10).bReplay && Observed==3);
	TestEqual(TEXT("Exactly one tick"),Int(*Parse(T.Send(TEXT("sample"),Health,10).Output),TEXT("amount")),int64(95));
	++Revision;
	Power=-3;
	const auto Next=T.Send(TEXT("next"),*Wake.Input,20);
	TestEqual(TEXT("Values never leak across ordinals"),Int(*Parse(Next.Output),TEXT("parked")),int64(1));
	const auto Second=TEXT(R"({"do":"effect_calculation","step":{"do":"effect_capture","owner":"alice","handle":"effect_1","generation":1,"revision":2,"due":20,"ordinal":1}})");
	Input=ComputeStep(T,TEXT("recapture"),Second,20);
	if (Input.IsEmpty() || !T.Send(TEXT("second"),*Input,20).bAccepted) return false;
	TestEqual(TEXT("Fresh second tick persisted"),Int(*Parse(T.Send(TEXT("final_life"),Health,20).Output),TEXT("amount")),int64(92));
	if (!T.Send(TEXT("another"),TEXT(R"({"do":"effect_apply","owner":"alice","effect":"wind","source":"bob","duration_ms":50,"period_ms":10,
		"calculates":[{"name":"breeze","world":"gust","revision":"gust_rev","of":"source","version":1,"when":"tick","outputs":{"value":"number"}}],
		"on_tick":[{"attribute":"health","amount":{"call":"breeze","out":"value"}}]})"),20).bAccepted) return false;
	T.Send(TEXT("two_parked"),*Wake.Input,30);
	const auto Left=ComputeStep(T,TEXT("left"),TEXT(R"({"do":"effect_calculation","step":{"do":"effect_capture","owner":"alice",
		"handle":"effect_1","generation":1,"revision":3,"due":30,"ordinal":2}})"),30);
	const auto Right=ComputeStep(T,TEXT("right"),TEXT(R"({"do":"effect_calculation","step":{"do":"effect_capture","owner":"alice",
		"handle":"effect_2","generation":1,"revision":1,"due":30,"ordinal":0}})"),30);
	if (Left.IsEmpty() || Right.IsEmpty()) return false;
	T.Send(TEXT("partial"),*Left,30,TEXT("capture_pending"));
	const auto Both=FString::Printf(TEXT(R"({"do":"effect_capture","captures":[%s,%s]})"),*Left,*Right);
	if (!T.Send(TEXT("together"),*Both,30).bAccepted || !T.Reopen()) return false;
	TestEqual(TEXT("Only the simultaneous pair applied"),Int(*Parse(T.Send(TEXT("final_pair"),Health,30).Output),TEXT("amount")),int64(86));
	return true;
}
#endif
