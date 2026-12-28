// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGOpening.h"
#include "ESGRetention.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

/** One scope in memory. Every plan runs through the ordinary evaluator. */
struct FESGAttributePlay
{
	FAutomationTestBase& Test;
	TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	FESGResult Last;
	int32 Step = 0;

	const FJsonObject& Do(const TCHAR* Plan, int64 At = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Actor = TEXT("alice"), bool bGuest = false)
	{
		FESGRequest R;
		R.Scope = TEXT("test_world");
		R.Issuer = Actor;
		R.Now = At;
		R.Request = TEXT("step_") + LexToString(++Step);
		if (bGuest) R.Resolve = [](const FJsonObject& Input, const FJsonObject&) { return ESG::Clone(Input); };
		Last = ESG::Evaluate(R,*ESG::Parse(Plan),State);
		Test.TestEqual(FString(Plan).Left(160) + TEXT(" => ") + Last.Reason,Last.Reason,FString(Failure));
		Out = ESG::Parse(Last.Output);
		return *Out;
	}
	double Amount(const TCHAR* Owner, const TCHAR* Attribute, int64 At = 0)
	{
		Do(*FString::Printf(TEXT(R"({"do":"attribute_amount","owner":"%s","attribute":"%s"})"),Owner,Attribute),At);
		return ESG::Num(*Out,TEXT("amount"),-1.e9);
	}
	void Is(const TCHAR* What, double Have, double Want) { Test.TestTrue(FString::Printf(TEXT("%s: %.12g, expected %.12g"),What,Have,Want),FMath::IsNearlyEqual(Have,Want,1.e-9)); }
	FString Ask(const TCHAR* Condition, int64 At = 0, const TCHAR* Actor = TEXT("alice"), bool bGuest = false)
	{
		return ESG::Str(Do(*(FString(TEXT("{\"do\":\"rule_evaluate\",\"when\":")) + Condition + TEXT("}")),At,TEXT(""),Actor,bGuest),TEXT("answer"));
	}
	const FJsonObject* Event(const TCHAR* Name, const TCHAR* Attribute = nullptr, int32 Skip = 0) const
	{
		for (const auto& V : Last.Events)
			if (const auto& E = *V->AsObject(); ESG::Str(E,TEXT("event")) == Name && (!Attribute || ESG::Str(E,TEXT("attribute")) == Attribute) && Skip-- == 0) return &E;
		return nullptr;
	}
	int32 Count(const TCHAR* Name) const
	{
		int32 Found = 0;
		for (const auto& V : Last.Events) Found += ESG::Str(*V->AsObject(),TEXT("event")) == Name;
		return Found;
	}
	void Reopen() { State = ESG::Parse(ESG::Json(*State)); }
};

#define ESG_ATTRIBUTE_TEST(Class,Name) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class,"UnrealExtendedSQLGameplay.Attributes." Name, \
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter) \
	bool Class::RunTest(const FString&)

ESG_ATTRIBUTE_TEST(FESGSettlementStepRules,"SettlementRefusesAConditionInsideAStep")
{
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"ann","attributes":{"hp":{"kind":"pool","amount":10,"maximum":20}}})"));
	T.Do(TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"ann","attribute":"hp","amount":-1,"when":{"ask":"rule_read","key":"paid","is":1}}]})"),0,TEXT("invalid_branch"));
	TestTrue(TEXT("The step is named"),T.Last.Where.EndsWith(TEXT("steps[0]")));
	T.Is(TEXT("Nothing was hit"),T.Amount(TEXT("ann"),TEXT("hp")),10);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGIndependentHits,"OnlyIndependentStepsMissADepartedOwner")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":[{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","whole":true,"amount":50,"maximum":100}}},
		{"do":"attribute_add","owner":"b","attributes":{"hp":{"kind":"pool","whole":true,"amount":50,"maximum":100}}}]})"));
	T.Do(TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"a","attribute":"hp","amount":-1},{"do":"attribute_change","owner":"ghost","attribute":"hp","amount":-1}]})"),0,TEXT("owner_missing"));
	T.Is(TEXT("A dependent list fails together"),T.Amount(TEXT("a"),TEXT("hp")),50);
	const auto& Out = T.Do(TEXT(R"({"do":"attribute_settle","report":true,"steps":[{"do":"attribute_change","owner":"a","attribute":"hp","amount":-1},
		{"do":"attribute_change","owner":"b","generation":7,"attribute":"hp","amount":-1,"independent":true},
		{"do":"attribute_change","owner":"ghost","attribute":"hp","amount":-1,"independent":true}]})"));
	if (!TestEqual(TEXT("Both are reported"),Arr(Out,TEXT("skipped")).Num(),2)) return false;
	TestEqual(TEXT("Another life of the same ID is no target"),Str(*Arr(Out,TEXT("skipped"))[0]->AsObject(),TEXT("reason")),FString(TEXT("stale_owner")));
	TestTrue(TEXT("The third step is gone, every step has its outcome"),Int(*Arr(Out,TEXT("skipped"))[1]->AsObject(),TEXT("step")) == 3 && Arr(Out,TEXT("outcomes")).Num() == 3);
	T.Is(TEXT("The answer belongs to the last hit that counted"),Num(Out,TEXT("amount")),49);
	T.Do(TEXT(R"({"do":"attribute_change","owner":"ghost","attribute":"hp","amount":-1,"independent":true})"));
	TestEqual(TEXT("Alone as well"),Str(*T.Out,TEXT("skipped")),FString(TEXT("owner_missing")));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGSpawnBonuses,"BonusesOfTheFirstMomentCountBeforeAPoolFills")
{
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"lich","attributes":{"max_health":{"amount":100},"health":{"kind":"pool","cap_id":"max_health"}},
		"sources":[{"source":"party","parts":[{"attribute":"max_health","op":"percent","amount":1,"key":"p"}]}]})"));
	T.Is(TEXT("Starts full"),T.Amount(TEXT("lich"),TEXT("health")),200);
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"lich","source":"party","parts":[]})"));
	T.Is(TEXT("The bonus is an ordinary source"),T.Amount(TEXT("lich"),TEXT("max_health")),100);
	T.Do(TEXT(R"({"do":"attribute_add","owner":"imp","attributes":{"max_health":{"amount":100},"health":{"kind":"pool","cap_id":"max_health","amount":130}}})"),0,TEXT("invalid_initial"));
	T.Do(TEXT(R"({"do":"attribute_add","owner":"imp","attributes":{"max_health":{"amount":100}},"sources":[{"source":"x","parts":[{"attribute":"gone","op":"add","amount":1,"key":"p"}]}]})"),0,TEXT("protected"));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGToldChanges,"EveryChangeOfATellingAttributeIsReportedWithItsCause")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"wolf","attributes":{"max_health":{"amount":100,"tells":true},
		"health":{"kind":"pool","cap_id":"max_health","when_cap_changes":"keep_share","tells":true},
		"speed":{"tells":true,"formula":{"attribute":"health","read":"share","times":10}},"quiet":{"amount":1}}})"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"wolf","attribute":"max_health","amount":100,"source":"feast"})"));
	const auto* Cap = T.Event(TEXT("attribute_changed"),TEXT("health"));
	const auto* Base = T.Event(TEXT("attribute_changed"),TEXT("max_health"));
	TestTrue(TEXT("A rescaled pool is no wound"),Cap && Str(*Cap,TEXT("cause")) == TEXT("cap") && Num(*Cap,TEXT("before")) == 100 && Num(*Cap,TEXT("after")) == 200 && Str(*Cap,TEXT("source")) == TEXT("feast"));
	TestTrue(TEXT("The base itself"),Base && Str(*Base,TEXT("cause")) == TEXT("base"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"wolf","attribute":"health","amount":-100,"source":"claw"})"));
	const auto* Derived = T.Event(TEXT("attribute_changed"),TEXT("speed"));
	TestTrue(TEXT("What reads it"),Derived && Str(*Derived,TEXT("cause")) == TEXT("input") && Num(*Derived,TEXT("after")) == 5 && !T.Event(TEXT("attribute_changed"),TEXT("health"))->HasField(TEXT("cause")));
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"wolf","source":"curse","parts":[{"attribute":"max_health","op":"percent","amount":-0.5,"key":"p"}]})"));
	TestEqual(TEXT("A contribution"),Str(*T.Event(TEXT("attribute_changed"),TEXT("max_health")),TEXT("cause")),FString(TEXT("modifier")));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"wolf","attribute":"quiet","amount":1})"));
	TestEqual(TEXT("Who does not tell stays silent"),T.Last.Events.Num(),0);
	// Two steps of one settlement move the value once.
	T.Do(TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"wolf","attribute":"max_health","amount":10,"source":"a"},
		{"do":"attribute_modify","owner":"wolf","source":"curse","parts":[]}]})"));
	const auto* Net = T.Event(TEXT("attribute_changed"),TEXT("max_health"));
	TestTrue(TEXT("One net report with both causes"),Net && !T.Event(TEXT("attribute_changed"),TEXT("max_health"),1) && Num(*Net,TEXT("before")) == 100 && Num(*Net,TEXT("after")) == 210 && Arr(*Net,TEXT("causes")).Num() == 2);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGCapEmptiesPool,"APoolThatItsCapEmptiesIsReportedEmpty")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"wolf","attributes":{"max_health":{"amount":100,"minimum":0},"health":{"kind":"pool","cap_id":"max_health"}}})"));
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"wolf","source":"doom","parts":[{"attribute":"max_health","op":"set","amount":0,"key":"p"}]})"));
	const auto* Empty = T.Event(TEXT("attribute_empty"),TEXT("health"));
	TestTrue(TEXT("Also when nobody declared tells"),Empty && Str(*Empty,TEXT("cause")) == TEXT("cap") && Str(*Empty,TEXT("source")) == TEXT("doom") && T.Count(TEXT("attribute_changed")) == 0);
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"wolf","source":"doom","parts":[]})"));
	T.Is(TEXT("The cap returns, the points do not"),T.Amount(TEXT("wolf"),TEXT("health")),0);
	// Several sources can share the blame.
	T.Do(TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"wolf","attribute":"health","amount":30,"source":"healer"},
		{"do":"attribute_change","owner":"wolf","attribute":"health","amount":-10,"source":"axe"},{"do":"attribute_change","owner":"wolf","attribute":"health","amount":-25,"source":"claw"}]})"));
	const auto* Killed = T.Event(TEXT("attribute_empty"),TEXT("health"));
	TestTrue(TEXT("Both that took something"),Killed && Arr(*Killed,TEXT("causes")).Num() == 2 && Arr(*Killed,TEXT("causes"))[0]->AsString() == TEXT("axe") && Num(*Killed,TEXT("excess")) == -5);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGCapBelowFloor,"ADebuffBelowTheFloorClampsTheLimit")
{
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"cap":{"amount":10},"hp":{"kind":"pool","minimum":5,"cap_id":"cap"},"other":{"kind":"pool","amount":9}}})"));
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"w","source":"curse","parts":[{"attribute":"cap","op":"add","amount":-8,"key":"p"}]})"));
	T.Do(TEXT(R"({"do":"attribute_explain","owner":"w","attribute":"hp"})"));
	T.Is(TEXT("The pool stands on its floor"),ESG::Num(*T.Out,TEXT("amount")),5);
	T.Is(TEXT("The limit too"),ESG::Num(*T.Out,TEXT("limit")),5);
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"other","amount":-1})"));
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"w","source":"curse","parts":[]})"));
	T.Is(TEXT("The cap is back"),T.Amount(TEXT("w"),TEXT("cap")),10);
	T.Do(TEXT(R"({"do":"attribute_add","owner":"x","attributes":{"cap":{"amount":3},"hp":{"kind":"pool","minimum":5,"cap_id":"cap"}}})"),0,TEXT("invalid_bounds"));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGScaledCap,"AScaledPoolUsesTheUnitsThatFitUnderItsCap")
{
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"max":{"amount":100},"mana":{"kind":"pool","scale":10,"cap_id":"max","when_cap_changes":"keep_share"}}})"));
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"w","source":"ring","parts":[{"attribute":"max","op":"percent","amount":0.0333,"key":"p"}]})"));
	T.Is(TEXT("103.33 holds 1,033 tenths"),T.Amount(TEXT("w"),TEXT("mana")),103.3);
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"max","amount":0.05})"));
	T.Do(TEXT(R"({"do":"attribute_spend","owner":"w","attribute":"mana","amount":1033})"));
	T.Is(TEXT("Paid to the last unit"),ESG::Int(*T.Out,TEXT("units"),-1),0);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGExternalCap,"APoolWaitsForTheFirstConfirmationOfItsCap")
{
	using namespace ESG;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_gas")); };
	FESGContext::Register(TEXT("fixture_gas"),TEXT("fixture_confirm"),[](FESGContext& C, const FJsonObject& A) { return C.Run(TEXT("attribute_change"),A); });
	FESGContext::Register(TEXT("fixture_gas"),TEXT("fixture_again"),[](FESGContext& C, const FJsonObject& A) { return C.Run(TEXT("attribute_rebind"),A); });
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"max":{"writer":"external","provider":"fixture_gas","fresh_ms":5000},
		"hp":{"kind":"pool","cap_id":"max","when_cap_changes":"keep_share"},"start":{"formula":{"attribute":"max","timing":"snapshot"}}}})"));
	T.Do(TEXT(R"({"do":"attribute_amount","owner":"w","attribute":"hp"})"),0,TEXT("provider_unavailable"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"hp","amount":-5})"),0,TEXT("provider_unavailable"));
	TestEqual(TEXT("A provider that lost its place can read it"),Int(T.Do(TEXT(R"({"do":"attribute_explain","owner":"w","attribute":"max"})")),TEXT("binding")),int64(1));
	T.Do(TEXT(R"({"do":"fixture_confirm","owner":"w","generation":1,"attribute":"max","op":"set","amount":100,"revision":1,"binding":1})"),1000);
	T.Is(TEXT("Filled"),T.Amount(TEXT("w"),TEXT("hp"),1000),100);
	T.Is(TEXT("A snapshot is taken from the first confirmed input"),T.Amount(TEXT("w"),TEXT("start"),1000),100);
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"hp","amount":-60})"),1000);
	T.Do(TEXT(R"({"do":"attribute_amount","owner":"w","attribute":"max"})"),7000,TEXT("provider_unavailable"));
	T.Is(TEXT("The own points stay readable"),T.Amount(TEXT("w"),TEXT("hp"),7000),40);
	T.Do(TEXT(R"({"do":"fixture_again","owner":"w","generation":1,"attribute":"max","binding":1})"),7000);
	T.Is(TEXT("The last limit holds while the provider is away"),T.Amount(TEXT("w"),TEXT("hp"),7000),40);
	T.Do(TEXT(R"({"do":"fixture_confirm","owner":"w","generation":1,"attribute":"max","op":"set","amount":200,"revision":1,"binding":2})"),7000);
	T.Is(TEXT("Then the share counts"),T.Amount(TEXT("w"),TEXT("hp"),7000),80);
	T.Is(TEXT("The snapshot does not move"),T.Amount(TEXT("w"),TEXT("start"),7000),100);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGLegacySources,"ContributionsOfOlderSavesCanBeWithdrawn")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":[{"do":"attribute_add","owner":"alice","attributes":{"atk":{"amount":10}}},{"do":"attribute_modify","owner":"alice","source":"first","parts":[{"attribute":"atk","op":"set","amount":7,"key":"p"}]},
		{"do":"attribute_modify","owner":"alice","source":"talent","parts":[{"attribute":"atk","op":"set","amount":20,"key":"p"}]}]})"));
	// The release before stored a step of a talent under the feature that ran it.
	auto& Sources = Ensure(Ensure(Ensure(Ensure(*T.State,TEXT("attributes")),TEXT("owners")),TEXT("alice")),TEXT("sources"));
	auto Rename = [&](const TCHAR* From, const TCHAR* To) { Sources.SetObjectField(To,Clone(*Obj(Sources,From))); Sources.RemoveField(From); };
	Rename(TEXT("rules/talent"),TEXT("progression/talent"));
	T.Reopen();
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"alice","source":"talent","parts":[{"attribute":"atk","op":"set","amount":30,"key":"p"}]})"));
	T.Is(TEXT("Replaced in its old place"),T.Amount(TEXT("alice"),TEXT("atk")),30);
	const auto* Now = Obj(*Obj(*Obj(*Obj(*T.State,TEXT("attributes")),TEXT("owners")),TEXT("alice")),TEXT("sources"));
	TestTrue(TEXT("One row under the author"),Now->Values.Num() == 2 && Int(*Obj(*Now,TEXT("rules/talent")),TEXT("sequence")) == 2);
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"alice","source":"talent","parts":[]})"));
	TestTrue(TEXT("Something was there"),Bool(*T.Out,TEXT("removed")) && Bool(*T.Out,TEXT("changed")));
	T.Is(TEXT("The older one counts again"),T.Amount(TEXT("alice"),TEXT("atk")),7);
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"alice","source":"talent","parts":[]})"));
	TestTrue(TEXT("Nothing left to take"),T.Out->HasField(TEXT("removed")) && !Bool(*T.Out,TEXT("removed")) && !Bool(*T.Out,TEXT("changed"),true));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGOneOwnerOfAValue,"AFeatureThatRunsAuthoredWorkCannotGuardAValue")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	for (const TCHAR* Feature : {TEXT("effects"),TEXT("progression"),TEXT("quests"),TEXT("rules")})
		T.Do(*FString::Printf(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"permit":{"writer":"domain_owned","provider":"%s","amount":1}}})"),Feature),0,TEXT("invalid_definition"));
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"permit":{"writer":"domain_owned","provider":"shop","amount":1}}})"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"permit","amount":5})"),0,TEXT("protected"));
	// A world of the release before may hold such a value. It stays writable for the steps that wrote it.
	Ensure(Ensure(Ensure(Ensure(Ensure(*T.State,TEXT("attributes")),TEXT("owners")),TEXT("w")),TEXT("attributes")),TEXT("permit")).SetStringField(TEXT("provider"),TEXT("progression"));
	T.Reopen();
	T.Do(TEXT(R"({"do":"rule_open","session":"second"})"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"permit","amount":5})"));
	T.Is(TEXT("Written by its author"),Num(*T.Out,TEXT("amount")),6);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGDepthByGraph,"TheLongestPathCountsNotTheNames")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	auto Chain = [](const TCHAR* Owner, int32 Length, bool bReverse)
	{
		FString Fields;
		for (int32 I = 0; I < Length; ++I)
		{
			auto Name = [&](int32 N) { return FString::Printf(TEXT("a%02d"),bReverse ? Length - N : N); };
			Fields += (I ? TEXT(",\"") : TEXT("\"")) + Name(I) + (I ? TEXT("\":{\"formula\":{\"attribute\":\"") + Name(I-1) + TEXT("\"}}") : FString(TEXT("\":{\"amount\":1}")));
		}
		return FString::Printf(TEXT(R"({"do":"attribute_add","owner":"%s","attributes":{%s}})"),Owner,*Fields);
	};
	T.Do(*Chain(TEXT("a"),32,false));
	T.Do(*Chain(TEXT("b"),32,true));
	T.Do(*Chain(TEXT("c"),33,false),0,TEXT("bad_dependency"));
	T.Do(*Chain(TEXT("d"),33,true),0,TEXT("bad_dependency"));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGModifierTouchesItsTargets,"AContributionOnlyRecalculatesWhatItReaches")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"a":{"amount":1},"b":{"amount":1},"c":{"formula":{"attribute":"a"}}}})"));
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"w","source":"s","parts":[{"attribute":"a","op":"add","amount":1,"key":"p"}]})"));
	auto Changes = [&](const TCHAR* Name) { return Int(T.Do(*FString::Printf(TEXT(R"({"do":"attribute_explain","owner":"w","attribute":"%s"})"),Name)),TEXT("changes")); };
	TestTrue(TEXT("Its target and the reader"),Changes(TEXT("a")) == 2 && Changes(TEXT("c")) == 2);
	TestEqual(TEXT("Not the neighbour"),Changes(TEXT("b")),int64(1));
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"w","source":"s","parts":[{"attribute":"a","op":"add","amount":1,"key":"p"}]})"));
	TestTrue(TEXT("The same list again changes nothing"),!Bool(*T.Out,TEXT("changed"),true) && Int(*T.Out,TEXT("owner_revision")) == 2);
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"w","source":"s","parts":[{"attribute":"b","op":"add","amount":1,"key":"p"}]})"));
	TestTrue(TEXT("Old and new targets"),T.Amount(TEXT("w"),TEXT("a")) == 1 && T.Amount(TEXT("w"),TEXT("b")) == 2);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGPartialContribution,"OneBadNumberDoesNotBlockTheOthers")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"a":{"amount":1},"b":{"amount":10},"hp":{"kind":"pool","amount":5}}})"));
	const TCHAR* Parts = TEXT(R"("source":"s","parts":[{"attribute":"a","op":"add","amount":1,"key":"one"},{"attribute":"b","op":"percent_less","amount":-1,"key":"two"},{"attribute":"hp","op":"add","amount":1,"key":"three"},{"attribute":"gone","op":"add","amount":1,"key":"four"}]})");
	T.Do(*(FString(TEXT(R"({"do":"attribute_modify","owner":"w",)")) + Parts),0,TEXT("protected"));
	const auto& Out = T.Do(*(FString(TEXT(R"({"do":"attribute_modify","owner":"w","partial":true,)")) + Parts));
	const auto& Refused = Arr(Out,TEXT("refused"));
	if (!TestEqual(TEXT("Three are named"),Refused.Num(),3)) return false;
	TestTrue(TEXT("With their reasons"),Str(*Refused[0]->AsObject(),TEXT("reason")) == TEXT("protected") && Str(*Refused[2]->AsObject(),TEXT("key")) == TEXT("two") && Str(*Refused[2]->AsObject(),TEXT("reason")) == TEXT("invalid_magnitude"));
	T.Is(TEXT("The good one works"),T.Amount(TEXT("w"),TEXT("a")),2);
	T.Is(TEXT("The bad one is not there"),T.Amount(TEXT("w"),TEXT("b")),10);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGRescuedPool,"ARescueReplacesALethalResult")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"cap":{"amount":200,"whole":true},"hp":{"kind":"pool","whole":true,"cap_id":"cap","absorbed_by":"ward","amount":50},"ward":{"kind":"pool","whole":true,"amount":10}}})"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"hp","amount":-20,"rescue":0.25})"));
	TestTrue(TEXT("Only a lethal hit calls it"),Num(*T.Out,TEXT("amount")) == 40 && !T.Out->HasField(TEXT("rescued")) && Num(*T.Out,TEXT("absorbed")) == 10);
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"hp","amount":-90,"rescue":0.25,"source":"dragon","instigator":"queen","application":"breath_7","phase":"cone","tags":["fire","area"]})"));
	const auto* E = T.Event(TEXT("attribute_changed"),TEXT("hp"));
	TestTrue(TEXT("A share of the resolved cap"),Num(*T.Out,TEXT("amount")) == 50 && Bool(*T.Out,TEXT("rescued")) && !T.Event(TEXT("attribute_empty")));
	TestTrue(TEXT("The report says so and keeps the whole cause"),E && Bool(*E,TEXT("rescued")) && Num(*E,TEXT("excess")) == -50 && Str(*E,TEXT("instigator")) == TEXT("queen") &&
		Str(*E,TEXT("application")) == TEXT("breath_7") && Str(*E,TEXT("phase")) == TEXT("cone") && Arr(*E,TEXT("tags")).Num() == 2);
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"hp","amount":500})"));
	T.Is(TEXT("Overheal"),Num(*T.Out,TEXT("excess")),350);
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"hp","amount":-5,"rescue":2})"),0,TEXT("invalid_rescue"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"hp","amount":-5,"source":"An Axe"})"),0,TEXT("invalid_cause"));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGPoolCommands,"APoolAllowsOnlyItsDeclaredCommands")
{
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"standing":{"kind":"pool","amount":10,"commands":["gain","lose"]},"gems":{"kind":"pool","whole":true,"amount":10,"commands":["spend","gain"]}}})"));
	T.Do(TEXT(R"({"do":"attribute_spend","owner":"w","attribute":"standing","amount":1})"),0,TEXT("protected"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"standing","op":"set","amount":1})"),0,TEXT("protected"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"gems","amount":-1})"),0,TEXT("protected"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"standing","amount":-1})"));
	T.Do(TEXT(R"({"do":"attribute_spend","owner":"w","attribute":"gems","amount":4})"));
	T.Do(TEXT(R"({"do":"attribute_add","owner":"x","attributes":{"a":{"kind":"pool","amount":1,"commands":["steal"]}}})"),0,TEXT("invalid_definition"));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGReservedUnits,"ReservedUnitsBelongToTheirOffer")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"p","attributes":{"cap":{"amount":10,"whole":true},"ammo":{"kind":"pool","whole":true,"cap_id":"cap"},"mana":{"kind":"pool","amount":5.5}}})"));
	T.Do(TEXT(R"({"do":"attribute_hold","owner":"p","hold":"offer","costs":[{"attribute":"ammo","amount":4},{"attribute":"mana","amount":2}]})"));
	T.Is(TEXT("Nothing is paid yet"),T.Amount(TEXT("p"),TEXT("ammo")),10);
	T.Do(TEXT(R"({"do":"attribute_spend","owner":"p","attribute":"ammo","amount":7})"),0,TEXT("too_expensive"));
	T.Do(TEXT(R"({"do":"attribute_spend","owner":"p","attribute":"ammo","amount":6})"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"p","attribute":"ammo","amount":3})"));
	T.Do(TEXT(R"({"do":"attribute_spend","owner":"p","hold":"offer"})"));
	TestTrue(TEXT("The offer takes its own"),Arr(*T.Out,TEXT("balances")).Num() == 2 && T.Amount(TEXT("p"),TEXT("ammo")) == 3 && T.Amount(TEXT("p"),TEXT("mana")) == 3.5);
	T.Do(TEXT(R"({"do":"attribute_spend","owner":"p","hold":"offer"})"),0,TEXT("missing_hold"));
	// A loss passes an ordinary reservation and ends it.
	T.Do(TEXT(R"({"do":"attribute_hold","owner":"p","hold":"second","attribute":"ammo","amount":3})"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"p","attribute":"ammo","amount":-1})"));
	const auto* Lost = T.Event(TEXT("attribute_released"));
	TestTrue(TEXT("The host hears of it"),Lost && Str(*Lost,TEXT("hold")) == TEXT("second") && Str(*Lost,TEXT("reason")) == TEXT("uncovered"));
	T.Do(TEXT(R"({"do":"attribute_release","owner":"p","hold":"second"})"));
	TestTrue(TEXT("Letting go of it still works"),!Bool(*T.Out,TEXT("released"),true));
	// A protected one stops the loss and only a smaller cap ends it.
	T.Do(TEXT(R"({"do":"attribute_hold","owner":"p","hold":"third","attribute":"ammo","amount":2,"protected":true,"until":500})"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"p","attribute":"ammo","amount":-2})"));
	TestTrue(TEXT("Two stay"),Num(*T.Out,TEXT("amount")) == 2 && Num(*T.Out,TEXT("excess")) == -2);
	T.Do(TEXT(R"({"do":"attribute_change","owner":"p","attribute":"cap","op":"set","amount":1})"));
	TestTrue(TEXT("Not more than there is room for"),T.Event(TEXT("attribute_released")) != nullptr);
	T.Do(TEXT(R"({"do":"attribute_hold","owner":"p","hold":"fourth","attribute":"ammo","amount":1,"until":500})"));
	T.Do(TEXT(R"({"do":"attribute_advance"})"),500);
	TestTrue(TEXT("Time ends it as well"),T.Event(TEXT("attribute_released")) && Str(*T.Event(TEXT("attribute_released")),TEXT("reason")) == TEXT("expired") && Int(*T.Out,TEXT("next")) == -1);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGTimedContribution,"AContributionEndsAtItsTime")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":[{"do":"attribute_add","owner":"w","attributes":{"speed":{"amount":10}}},
		{"do":"attribute_modify","owner":"w","source":"potion","until":1000,"parts":[{"attribute":"speed","op":"add","amount":5,"key":"p"}]},
		{"do":"attribute_modify","owner":"w","source":"drum","until":3000,"parts":[{"attribute":"speed","op":"add","amount":1,"key":"p"}]}]})"));
	TestEqual(TEXT("The alarm knows the first end"),Int(*Obj(*T.State,TEXT("attributes")),TEXT("wake_at")),int64(1000));
	T.Do(TEXT(R"({"do":"attribute_advance"})"),1000);
	TestTrue(TEXT("Reported"),T.Event(TEXT("attribute_source_ended")) && Str(*T.Event(TEXT("attribute_source_ended")),TEXT("source")) == TEXT("potion") && Int(*T.Out,TEXT("next")) == 3000);
	T.Is(TEXT("Gone"),T.Amount(TEXT("w"),TEXT("speed"),1000),11);
	// A later step settles what is over before it counts, with or without an alarm.
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"speed","amount":1})"),3500);
	T.Is(TEXT("Both gone"),Num(*T.Out,TEXT("amount")),11);
	T.Do(TEXT(R"({"do":"attribute_modify","owner":"w","source":"late","until":3000,"parts":[]})"),3500,TEXT("invalid_source"));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGLinkedOwners,"AValueCanFollowAnotherOwner")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"alice","attributes":{"level":{"amount":4},"mood":{"formula":{"attribute":"level"}}}})"));
	T.Do(TEXT(R"({"do":"attribute_add","owner":"pet","links":{"master":"alice"},"attributes":{"cap":{"tells":true,"formula":{"of":"master","attribute":"level","times":10}},
		"hp":{"kind":"pool","cap_id":"cap","when_cap_changes":"keep_share"},"joy":{"formula":{"of":"friend","attribute":"level"}}}})"));
	T.Is(TEXT("Filled from the start"),T.Amount(TEXT("pet"),TEXT("hp")),40);
	T.Do(TEXT(R"({"do":"attribute_amount","owner":"pet","attribute":"joy"})"),0,TEXT("provider_unavailable"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"alice","attribute":"level","amount":1,"source":"lesson"})"));
	const auto* E = T.Event(TEXT("attribute_changed"),TEXT("cap"));
	TestTrue(TEXT("It follows in the same plan"),E && Str(*E,TEXT("owner")) == TEXT("pet") && Num(*E,TEXT("after")) == 50 && Str(*E,TEXT("source")) == TEXT("lesson"));
	T.Is(TEXT("The pool under it too"),T.Amount(TEXT("pet"),TEXT("hp")),50);
	T.Do(TEXT(R"({"do":"attribute_owner_set","owner":"pet","links":{"master":"alice","friend":"ghost"}})"),0,TEXT("invalid_link"));
	// Two owners that read each other are refused where the loop closes.
	T.Do(TEXT(R"({"do":"attribute_add","owner":"left","attributes":{"x":{"formula":{"of":"other","attribute":"y"}}}})"));
	T.Do(TEXT(R"({"do":"attribute_add","owner":"right","links":{"other":"left"},"attributes":{"y":{"formula":{"of":"other","attribute":"x"}}}})"));
	T.Do(TEXT(R"({"do":"attribute_owner_set","owner":"left","links":{"other":"right"}})"),0,TEXT("bad_dependency"));
	// The master leaves. The value is unknown until somebody else takes the pet.
	T.Do(TEXT(R"({"do":"attribute_remove","owner":"alice"})"));
	T.Do(TEXT(R"({"do":"attribute_amount","owner":"pet","attribute":"cap"})"),0,TEXT("provider_unavailable"));
	T.Is(TEXT("Its own points stay"),T.Amount(TEXT("pet"),TEXT("hp")),50);
	T.Do(TEXT(R"({"do":[{"do":"attribute_add","owner":"alice","attributes":{"level":{"amount":2}}},{"do":"attribute_owner_set","owner":"pet","links":{"master":"alice"}}]})"));
	T.Is(TEXT("A new master"),T.Amount(TEXT("pet"),TEXT("cap")),20);
	T.Is(TEXT("The share is kept"),T.Amount(TEXT("pet"),TEXT("hp")),20);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGViewerRules,"AViewerSeesOwnAndPublicNumbersOnly")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":[{"do":"attribute_add","owner":"hero","player":"alice","attributes":{"cap":{"amount":10,"visible":"holder"},"hp":{"kind":"pool","cap_id":"cap","visible":"all"},"luck":{"amount":3,"visible":"host"},"coins":{"kind":"pool","amount":7}}},
		{"do":"attribute_add","owner":"boss","area":"crypt","attributes":{"hp":{"kind":"pool","amount":500,"maximum":500,"visible":"holder"},"bar":{"visible":"all","formula":{"attribute":"hp","read":"share"}}}},
		{"do":"rule_group","group":"crypt","member":"bob","joined":true}]})"));
	const TCHAR* All = TEXT(R"({"do":"attribute_view"})");
	auto Seen = [&](const TCHAR* Owner) { const auto* Row = Obj(*Obj(*T.Out,TEXT("owners")),Owner); return Row ? Obj(*Row,TEXT("attributes")) : nullptr; };
	T.Do(All,0,TEXT(""),TEXT("alice"),true);
	TestTrue(TEXT("The own ones without the secret"),Seen(TEXT("hero")) && Seen(TEXT("hero"))->Values.Num() == 3 && !Seen(TEXT("hero"))->HasField(TEXT("luck")) && !Seen(TEXT("boss")));
	TestTrue(TEXT("With their limit"),Num(*Obj(*Seen(TEXT("hero")),TEXT("hp")),TEXT("limit")) == 10);
	const FString Before = T.Last.Output;
	T.Do(TEXT(R"({"do":"attribute_change","owner":"hero","attribute":"luck","amount":5})"));
	T.Do(All,0,TEXT(""),TEXT("alice"),true);
	TestEqual(TEXT("A hidden change leaves no trace"),T.Last.Output,Before);
	T.Do(All,0,TEXT(""),TEXT("bob"),true);
	TestTrue(TEXT("A stranger sees what is public, without the hidden cap"),Seen(TEXT("hero")) && Seen(TEXT("hero"))->Values.Num() == 1 && !Obj(*Seen(TEXT("hero")),TEXT("hp"))->HasField(TEXT("limit")) && !Obj(*Seen(TEXT("hero")),TEXT("hp"))->HasField(TEXT("share")));
	TestTrue(TEXT("Inside the area the bar of the boss"),Seen(TEXT("boss")) && Seen(TEXT("boss"))->Values.Num() == 1 && Num(*Obj(*Seen(TEXT("boss")),TEXT("bar")),TEXT("amount")) == 1);
	T.Do(TEXT(R"({"do":"attribute_view","owners":["boss","nobody"]})"),0,TEXT(""),TEXT("alice"),true);
	TestTrue(TEXT("Hidden and absent look alike"),Obj(*T.Out,TEXT("owners"))->Values.IsEmpty() && Bool(*T.Out,TEXT("omitted")));
	TestEqual(TEXT("A condition of a guest cannot read the secret"),T.Ask(TEXT(R"({"ask":"attribute_amount","owner":"hero","attribute":"luck","at_least":1})"),0,TEXT("alice"),true),FString(TEXT("unknown")));
	TestEqual(TEXT("An undeclared one still answers"),T.Ask(TEXT(R"({"ask":"attribute_amount","owner":"hero","attribute":"coins","at_least":1})"),0,TEXT("bob"),true),FString(TEXT("true")));
	T.Do(TEXT(R"({"do":"attribute_owner_set","owner":"hero","player":"bob","clear":["area"]})"));
	T.Do(All,0,TEXT(""),TEXT("bob"),true);
	TestTrue(TEXT("Another player takes over"),Seen(TEXT("hero"))->HasField(TEXT("coins")));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGTierLadder,"ATierDoesNotDependOnHowOftenSomebodyLooks")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_relation_define","relation":"slow","initial":55,"tiers":[{"id":"known","enter":20,"exit":10},{"id":"friend","enter":50,"exit":40}],"decay":{"every_ms":1000,"amount":5,"toward":0}})"));
	T.Do(TEXT(R"({"do":[{"do":"attribute_relation_change","relation":"slow","first":"npc","second":"alice","amount":0},{"do":"attribute_relation_change","relation":"slow","first":"npc","second":"bob","amount":0}]})"));
	for (int64 At = 1000; At <= 8000; At += 1000) T.Do(TEXT(R"({"do":"attribute_relation_advance","relation":"slow","first":"npc","second":"alice"})"),At);
	const TCHAR* Read = TEXT(R"({"do":"attribute_relation","relation":"slow","first":"npc","second":"%s"})");
	T.Do(*FString(Read).Replace(TEXT("%s"),TEXT("alice")),8000);
	TestTrue(TEXT("Every second"),Int(*T.Out,TEXT("amount")) == 15 && Str(*T.Out,TEXT("tier")) == TEXT("known"));
	T.Do(*FString(Read).Replace(TEXT("%s"),TEXT("bob")),8000,TEXT(""),TEXT("bob"));
	TestTrue(TEXT("Only now, without a write"),Int(*T.Out,TEXT("amount")) == 15 && Str(*T.Out,TEXT("tier")) == TEXT("known"));
	T.Do(*FString(Read).Replace(TEXT("%s"),TEXT("bob")),9.0e15,TEXT(""),TEXT("bob"));
	TestTrue(TEXT("Far away it has settled"),Int(*T.Out,TEXT("amount"),-1) == 0 && Str(*T.Out,TEXT("tier")) == TEXT("none"));
	TestEqual(TEXT("A gate reads the faded bond"),T.Ask(TEXT(R"({"ask":"attribute_relation","relation":"slow","first":"npc","second":"bob","field":"tier","is":"friend"})"),4000,TEXT("bob")),FString(TEXT("false")));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGTierAlarm,"TheAlarmReportsATierThatFades")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":[{"do":"attribute_relation_define","relation":"trust","initial":0,"tiers":[{"id":"warm","enter":50,"exit":45}],"decay":{"every_ms":100,"amount":2,"toward":0}},
		{"do":"attribute_relation_change","relation":"trust","first":"npc","second":"alice","amount":53,"cause":"flower"}]})"));
	TestTrue(TEXT("The gift names its cause"),Str(*T.Event(TEXT("attribute_tier_changed")),TEXT("cause")) == TEXT("flower") && Str(*T.Event(TEXT("attribute_tier_changed")),TEXT("tier_before")) == TEXT("none"));
	TestEqual(TEXT("53 falls below 45 after five periods"),Int(*Obj(*T.State,TEXT("attributes")),TEXT("wake_at")),int64(500));
	T.Do(TEXT(R"({"do":"attribute_advance"})"),500);
	const auto* E = T.Event(TEXT("attribute_tier_changed"));
	TestTrue(TEXT("Exactly then"),E && Str(*E,TEXT("tier")) == TEXT("none") && Int(*E,TEXT("after")) == 43 && Int(*T.Out,TEXT("next")) == -1 && Int(*T.Out,TEXT("count")) == 1);
	// A row of the release before knows no deadline. The advance finds it.
	T.Do(TEXT(R"({"do":"attribute_relation_change","relation":"trust","first":"npc","second":"alice","amount":20})"),500);
	auto& Link = Ensure(Ensure(Ensure(*T.State,TEXT("attributes")),TEXT("links")),TEXT("trust/npc/alice"));
	Link.RemoveField(TEXT("wake"));
	Link.RemoveField(TEXT("version"));
	Ensure(*T.State,TEXT("attributes")).RemoveField(TEXT("wake_at"));
	T.Reopen();
	T.Do(TEXT(R"({"do":"rule_open","session":"next"})"),600);
	T.Do(TEXT(R"({"do":"attribute_advance"})"),601);
	TestEqual(TEXT("Found again"),Int(*Obj(*T.State,TEXT("attributes")),TEXT("wake_at")),int64(1500));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGBondsEnd,"BondsAndRelationsCanEnd")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	const TCHAR* Trust = TEXT(R"({"do":"attribute_relation_define","relation":"trust","initial":48,"when_gone":"forget","tiers":[{"id":"warm","enter":50}]})");
	T.Do(Trust);
	T.Do(Trust);
	T.Do(TEXT(R"({"do":"attribute_relation_define","relation":"trust","initial":10})"),0,TEXT("definition_conflict"));
	T.Do(TEXT(R"({"do":"attribute_relation_define","relation":"fame","initial":0})"));
	T.Do(TEXT(R"({"do":[{"do":"attribute_add","owner":"npc","attributes":{"hp":{"kind":"pool","amount":5}}},{"do":"attribute_relation_change","relation":"trust","first":"npc","second":"alice","amount":5},
		{"do":"attribute_relation_change","relation":"trust","first":"cat","second":"alice","amount":5},{"do":"attribute_relation_change","relation":"fame","first":"npc","second":"alice","amount":5}]})"));
	T.Do(TEXT(R"({"do":[{"do":"attribute_remove","owner":"npc"},{"do":"attribute_add","owner":"npc","attributes":{"hp":{"kind":"pool","amount":5}}},{"do":"attribute_relation","relation":"trust","first":"npc","second":"alice"}]})"));
	TestTrue(TEXT("A new being starts new"),Int(*T.Out,TEXT("amount")) == 48 && Str(*T.Out,TEXT("tier")) == TEXT("none"));
	T.Do(TEXT(R"({"do":"attribute_relation","relation":"fame","first":"npc","second":"alice"})"));
	TestEqual(TEXT("Unless the relation outlives it"),Int(*T.Out,TEXT("amount")),int64(5));
	T.Do(TEXT(R"({"do":"attribute_relation_view"})"),0,TEXT(""),TEXT("alice"),true);
	TestEqual(TEXT("The own bonds in one view"),Obj(*T.Out,TEXT("bonds"))->Values.Num(),2);
	T.Do(TEXT(R"({"do":"attribute_relation_view"})"),0,TEXT(""),TEXT("bob"),true);
	TestEqual(TEXT("Nobody else's"),Obj(*T.Out,TEXT("bonds"))->Values.Num(),0);
	// A new version moves a tier. The bond is judged by it at once.
	T.Do(TEXT(R"({"do":"attribute_relation_define","relation":"trust","version":2,"initial":48,"maximum":52,"tiers":[{"id":"close","enter":52}]})"));
	T.Do(TEXT(R"({"do":"attribute_relation","relation":"trust","first":"cat","second":"alice"})"));
	TestTrue(TEXT("Within the new limits"),Int(*T.Out,TEXT("amount")) == 52 && Str(*T.Out,TEXT("tier")) == TEXT("close"));
	T.Do(TEXT(R"({"do":"attribute_relation_change","relation":"fame","first":"npc","second":"alice","amount":-5})"));
	T.Do(TEXT(R"({"do":"rule_prune","before":10})"),20);
	TestFalse(TEXT("A bond at its beginning says nothing"),Obj(*Obj(*T.State,TEXT("attributes")),TEXT("links"))->HasField(TEXT("fame/npc/alice")));
	T.Do(TEXT(R"({"do":"attribute_relation_remove","relation":"trust"})"),20);
	T.Do(TEXT(R"({"do":"attribute_relation","relation":"trust","first":"cat","second":"alice"})"),20,TEXT("invalid_relation"));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGCatalogSets,"ASetGivesItsMembersAndFollowsTheCatalog")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	const TCHAR* First = TEXT(R"({"do":"attribute_define","version":1,"definitions":{"max_health":{"title":"Maximum health","minimum":1},
		"health":{"kind":"pool","cap_id":"max_health","when_cap_changes":"keep_share","absorbed_by":"ward"},"ward":{"kind":"pool"},"speed":{},"haste":{"formula":{"attribute":"speed","times":2}}},
		"sets":{"wolf":{"title":"Wolf","amounts":{"max_health":100,"ward":0}},"runner":{"amounts":{"speed":5},"without":["haste"]}}})");
	T.Do(First);
	TestEqual(TEXT("Seven rows"),Int(*T.Out,TEXT("changed")),int64(7));
	T.Do(First);
	TestEqual(TEXT("The next start installs nothing"),Int(*T.Out,TEXT("changed"),-1),int64(0));
	T.Do(TEXT(R"({"do":[{"do":"attribute_add","owner":"a","set":"wolf"},{"do":"attribute_add","owner":"b","set":"wolf","amounts":{"max_health":150}},{"do":"attribute_add","owner":"r","set":"runner"}]})"));
	T.Is(TEXT("The linked pool came along and is full"),T.Amount(TEXT("a"),TEXT("health")),100);
	T.Is(TEXT("An own amount"),T.Amount(TEXT("b"),TEXT("health")),150);
	T.Do(TEXT(R"({"do":"attribute_amount","owner":"r","attribute":"haste"})"),0,TEXT("unheld"));
	T.Do(TEXT(R"({"do":[{"do":"attribute_change","owner":"a","attribute":"max_health","amount":15},{"do":"attribute_change","owner":"a","attribute":"health","amount":-57.5}]})"));
	// The next release renames the pool, raises the default, adds a value and retires the ward.
	T.Do(TEXT(R"({"do":"attribute_define","version":1,"definitions":{"speed":{"minimum":0}}})"),0,TEXT("definition_conflict"));
	T.Do(TEXT(R"({"do":"attribute_define","version":2,"definitions":{"health":{"retired":true},"hp":{"kind":"pool","cap_id":"max_health","when_cap_changes":"keep_share","was":["health"]},"ward":{"retired":true},"claws":{}},
		"sets":{"wolf":{"amounts":{"max_health":120,"claws":3}}}})"));
	T.Do(TEXT(R"({"do":"rule_open","session":"second"})"));
	T.Is(TEXT("Earned 15 on the new default"),T.Amount(TEXT("a"),TEXT("max_health")),135);
	T.Is(TEXT("Half stays half"),T.Amount(TEXT("a"),TEXT("hp")),67.5);
	T.Is(TEXT("A new value"),T.Amount(TEXT("b"),TEXT("claws")),3);
	T.Is(TEXT("The own amount stays"),T.Amount(TEXT("b"),TEXT("max_health")),150);
	T.Do(TEXT(R"({"do":"attribute_amount","owner":"a","attribute":"ward"})"),0,TEXT("unheld"));
	T.Do(TEXT(R"({"do":"attribute_explain","owner":"a","attribute":"hp"})"));
	TestEqual(TEXT("The owner names its set"),Str(*T.Out,TEXT("set")),FString(TEXT("wolf")));
	T.Do(TEXT(R"({"do":"attribute_define","version":3,"sets":{"bad":{"amounts":{"max_health":0}}}})"),0,TEXT("invalid_initial"));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGCheckedSets,"ACheckNamesTheFieldAndThePath")
{
	using namespace ESG;
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_check","attributes":{"a":{"formula":{"attribute":"b"}},"b":{"formula":{"attribute":"c"}},"c":{"formula":{"attribute":"a"}}}})"));
	TestTrue(TEXT("The whole loop"),!Bool(*T.Out,TEXT("value"),true) && Str(*T.Out,TEXT("reason")) == TEXT("bad_dependency") && Arr(*T.Out,TEXT("path")).Num() == 4);
	T.Do(TEXT(R"({"do":"attribute_check","attributes":{"hp":{"kind":"pool","amount":1,"absorbd_by":"ward"}}})"));
	TestTrue(TEXT("A misspelled field"),Str(*T.Out,TEXT("reason")) == TEXT("invalid_definition") && Str(*T.Out,TEXT("field")) == TEXT("hp"));
	T.Do(TEXT(R"({"do":"attribute_check","attributes":{"x":{"amount":5,"maximum":4}}})"));
	TestEqual(TEXT("A value above its own maximum"),Str(*T.Out,TEXT("reason")),FString(TEXT("invalid_initial")));
	T.Do(TEXT(R"({"do":"attribute_check","set":"nobody"})"));
	TestEqual(TEXT("An unknown set"),Str(*T.Out,TEXT("reason")),FString(TEXT("unknown_set")));
	T.Do(TEXT(R"({"do":"attribute_check","attributes":{"cap":{"amount":7},"hp":{"kind":"pool","cap_id":"cap"}},"sources":[{"source":"x","parts":[{"attribute":"cap","op":"add","amount":3,"key":"p"}]}]})"));
	TestTrue(TEXT("What an owner would start with"),Bool(*T.Out,TEXT("value")) && Num(*Obj(*T.Out,TEXT("amounts")),TEXT("hp")) == 10 && !Obj(*T.State,TEXT("attributes")));
	T.Do(TEXT(R"({"do":"attribute_add","owner":"empty","attributes":{}})"));
	T.Do(TEXT(R"({"do":"attribute_amount","owner":"EMPTY","attribute":"hp"})"),0,TEXT("owner_missing"));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGOptionalShield,"AnAbsentOptionalShieldSurvivesAnUpgrade")
{
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"hp":{"kind":"pool","amount":5,"absorbed_by":"ward"}}})"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"hp","amount":-1})"));
	T.Do(TEXT(R"({"do":"attribute_sync","owner":"w","generation":1,"owner_revision":2,"set":"wolf","schema":1,"fold":2,"from":0,"version":1,"attributes":{"hp":{"kind":"pool","amount":5,"absorbed_by":"ward"}}})"));
	T.Is(TEXT("Nothing changed for the wolf"),T.Amount(TEXT("w"),TEXT("hp")),4);
	T.Do(TEXT(R"({"do":[{"do":"attribute_sync","owner":"w","generation":1,"owner_revision":3,"set":"wolf","schema":1,"fold":2,"from":1,"version":2,"missing":true},{"do":"attribute_remove","owner":"w","generation":1,"discard":true}]})"));
	TestNull(TEXT("The host can give an owner in quarantine up"),ESG::Obj(*ESG::Obj(*ESG::Obj(*T.State,TEXT("attributes")),TEXT("owners")),TEXT("w")));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGContinuousPayment,"AContinuousPoolPaysWholePoints")
{
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"energy":{"kind":"pool","amount":6.5}}})"));
	T.Do(TEXT(R"({"do":"attribute_spend","owner":"w","attribute":"energy","amount":2})"));
	T.Is(TEXT("The fraction stays"),ESG::Num(*T.Out,TEXT("amount")),4.5);
	T.Do(TEXT(R"({"do":"attribute_spend","owner":"w","attribute":"energy","amount":5})"),0,TEXT("too_expensive"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"energy","amount":-9,"not_below":1})"));
	T.Is(TEXT("A floor"),ESG::Num(*T.Out,TEXT("amount")),1);
	return true;
}

ESG_ATTRIBUTE_TEST(FESGFloorOfAValue,"ALossOfAValueRespectsItsFloor")
{
	FESGAttributePlay T{*this};
	T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"fame":{"amount":10}}})"));
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"fame","amount":-8,"not_below":5})"));
	T.Is(TEXT("Not below five"),ESG::Num(*T.Out,TEXT("amount")),5);
	T.Do(TEXT(R"({"do":"attribute_change","owner":"w","attribute":"fame","amount":-1,"not_below":7})"));
	T.Is(TEXT("Never a gain"),ESG::Num(*T.Out,TEXT("amount")),5);
	return true;
}

/** The worker settles plain hits from two columns. Any difference from the ordinary evaluator would change a fight
 * depending on its size, so a long fight runs through both. */
ESG_ATTRIBUTE_TEST(FESGLongFrameParity,"OneThousandHitsEqualTheEvaluatorSQL")
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Issuer = TEXT("alice");
	R.bTrace = true;
	auto Both = [&](const FString& Input, bool bProjected)
	{
		R.Input = Input;
		auto Plain = R;
		R.Scope = TEXT("fight");
		Plain.Scope = TEXT("control");
		Plain.Resolve = [](const FJsonObject& Plan, const FJsonObject&) { return Clone(Plan); };
		const auto A = T.Run(R), B = T.Run(Plain);
		bool bSame = A.bAccepted && B.bAccepted && A.Output == B.Output && A.Revision == B.Revision && A.Events.Num() == B.Events.Num() && A.Cost.bProjected == bProjected && !B.Cost.bProjected;
		for (int32 I = 0; bSame && I < A.Events.Num(); ++I) bSame = Json(*A.Events[I]->AsObject()) == Json(*B.Events[I]->AsObject());
		return TestTrue(R.Request + TEXT(" ") + A.Reason + TEXT(" ") + B.Reason,bSame);
	};
	FString Seed;
	for (int32 I = 0; I < 40; ++I)
		Seed += (I ? TEXT(",") : TEXT("")) + FString::Printf(TEXT(R"({"do":"attribute_add","owner":"wolf_%d","attributes":{"hp":{"kind":"pool","whole":true,"amount":%d,"minimum":%d,"maximum":%d},"luck":{"amount":%d}}})"),I,5000+I*7,I%3-1,9000+I%5,I);
	R.Request = TEXT("seed");
	if (!Both(TEXT("{\"do\":[") + Seed + TEXT("]}"),false)) return false;
	FRandomStream Random(7);
	int32 Hits = 0;
	for (int32 Frame = 0; Hits < 1020; ++Frame)
	{
		TArray<int32> Order;
		for (int32 I = 0; I < 40; ++I) Order.Add(I);
		for (int32 I = 39; I > 0; --I) Order.Swap(I,Random.RandRange(0,I));
		const int32 Size = FMath::Min(Random.RandRange(1,40),1020-Hits);
		FString Steps;
		for (int32 I = 0; I < Size; ++I)
		{
			int32 Amount = Random.RandRange(-9,9);
			if (!Amount) Amount = 1;
			Steps += (I ? TEXT(",") : TEXT("")) + FString::Printf(TEXT(R"({"do":"attribute_change","owner":"wolf_%d","attribute":"hp","amount":%d%s})"),Order[I],Amount,I % 2 ? TEXT(",\"source\":\"claw\"") : TEXT(""));
		}
		Hits += Size;
		R.Now = Frame;
		R.Request = TEXT("frame_") + LexToString(Frame);
		if (!Both(TEXT("{\"do\":\"attribute_settle\",\"steps\":[") + Steps + TEXT("]}"),true)) return false;
	}
	FESQLStatement Audit;
	Audit.Sql = TEXT("SELECT (SELECT count(*) FROM (SELECT owner,field,changes,amount,rounded,units,share,body FROM attribute_value WHERE scope='fight' EXCEPT ")
		TEXT("SELECT owner,field,changes,amount,rounded,units,share,body FROM attribute_value WHERE scope='control')),")
		TEXT("(SELECT count(*) FROM (SELECT owner,changes,generation,body FROM attribute_owner WHERE scope='fight' EXCEPT SELECT owner,changes,generation,body FROM attribute_owner WHERE scope='control')),")
		TEXT("(SELECT count(*) FROM (SELECT seq,event,clock_ms,payload FROM rule_event WHERE scope='fight' EXCEPT SELECT seq,event,clock_ms,payload FROM rule_event WHERE scope='control')),")
		TEXT("(SELECT count(*) FROM rule_event WHERE scope='fight')");
	auto Differences = MakeShared<FString>();
	T.Db->Read(MoveTemp(Audit),[Differences](FESQLResult Data)
	{
		if (Data.IsSuccess() && Data.Rows.Num() == 1)
			for (const auto& Cell : Data.Rows[0]) *Differences += LexToString(Cell.IntegerValue) + TEXT(" ");
	});
	T.Drain();
	TestEqual(TEXT("Different values, owners and events, then the kept events"),*Differences,FString(TEXT("0 0 0 512 ")));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGHeldPoolLeavesTheWorker,"AReservedPoolIsNoPlainHitSQL")
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("seed"),TEXT(R"({"do":[{"do":"attribute_add","owner":"p","player":"alice","attributes":{"ammo":{"kind":"pool","whole":true,"amount":6,"maximum":10}}},{"do":"attribute_hold","owner":"p","hold":"offer","attribute":"ammo","amount":5,"until":900}]})"));
	const auto Hit = T.Send(TEXT("hit"),TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"p","attribute":"ammo","amount":-3}]})"));
	TestTrue(TEXT("The offer lost its cover"),!Hit.Cost.bProjected && Hit.Events.Num() == 2 && Str(*Hit.Events[1]->AsObject(),TEXT("event")) == TEXT("attribute_released"));
	if (!T.Reopen()) return false;
	// The price check of a project against the stored rows.
	FESQLStatement Q;
	Q.Sql = TEXT("SELECT count(*) FROM attribute_owner o JOIN attribute_value v ON v.scope=o.scope AND v.owner=o.owner WHERE o.scope='test_world' AND o.owner='p' ")
		TEXT("AND json_extract(o.body,'$.player')='alice' AND o.generation=1 AND v.field='ammo' AND v.units-coalesce(json_extract(v.body,'$.held'),0)>=3");
	auto Payable = MakeShared<int64>(-1);
	T.Db->Read(MoveTemp(Q),[Payable](FESQLResult Data) { if (Data.IsSuccess()) *Payable = Data.Rows[0][0].IntegerValue; });
	T.Drain();
	TestEqual(TEXT("One row can pay"),*Payable,int64(1));
	return true;
}

ESG_ATTRIBUTE_TEST(FESGUpgradeUnderEffects,"AnUpgradeSeesWhatRunningEffectsRead")
{
	using namespace ESG;
	// Three rows as the Effects module writes them: one follows the present definition, one an earlier revision of its own
	// definition, one brought its program along. The rows of the first release hold a copy of the definition.
	static const TCHAR* const Live[] = {
		TEXT(R"({"owner":"w","effect":"wound","pin":3})"),
		TEXT(R"({"owner":"w","effect":"wound","pin":2})"),
		TEXT(R"({"owner":"x","origin":"w","effect":"gust","program":{"on_tick":[{"attribute":"hp","amount":-1}]}})"),
		TEXT(R"({"owner":"w","effect":"wound","revision":9,"on_tick":[{"attribute":"hp","amount":-1}]})")};
	for (int32 I = 0; I < UE_ARRAY_COUNT(Live); ++I)
	{
		FESGAttributePlay T{*this};
		T.Do(TEXT(R"({"do":"attribute_add","owner":"w","attributes":{"hp":{"kind":"pool","amount":9},"mana":{"kind":"pool","amount":9},"rage":{"kind":"pool","amount":9}}})"));
		// The present definition reads hp, its second revision read mana.
		auto Effects = Parse(TEXT(R"({"layout":3,"catalog":{"wound":{"revision":3,"on_tick":[{"attribute":"hp","amount":-1}]}},"programs":{"wound@2":{"revision":2,"users":1,"modifiers":[{"attribute":"mana","op":"add","amount":1}]}}})"));
		Ensure(*Effects,TEXT("live")).SetObjectField(TEXT("effect_1"),Parse(Live[I]));
		T.State->SetObjectField(TEXT("effects"),Effects);
		const int64 Revision = Int(T.Do(TEXT(R"({"do":"attribute_amount","owner":"w","attribute":"hp"})")),TEXT("owner_revision"));
		const FString Read = I == 1 ? TEXT("mana") : TEXT("hp"), Unread = I == 1 ? TEXT("hp") : TEXT("mana");
		auto Upgrade = [&](const FString& Gone)
		{
			FString Kept;
			for (const TCHAR* Name : {TEXT("hp"),TEXT("mana"),TEXT("rage")})
				if (Gone != Name) Kept += FString::Printf(TEXT("%s\"%s\":{\"kind\":\"pool\",\"amount\":9}"),Kept.IsEmpty() ? TEXT("") : TEXT(","),Name);
			return FString::Printf(TEXT(R"({"do":"attribute_sync","owner":"w","generation":1,"owner_revision":%lld,"set":"wolf","schema":1,"fold":2,"from":0,"version":1,"retire":["%s"],"attributes":{%s}})"),Revision,*Gone,*Kept);
		};
		T.Do(*Upgrade(Read),0,TEXT("active_effects"));
		T.Do(*Upgrade(Unread));
		T.Do(TEXT(R"({"do":"attribute_remove","owner":"w"})"),0,I == 2 ? TEXT("") : TEXT("active_effects"));
	}
	return true;
}
#endif
