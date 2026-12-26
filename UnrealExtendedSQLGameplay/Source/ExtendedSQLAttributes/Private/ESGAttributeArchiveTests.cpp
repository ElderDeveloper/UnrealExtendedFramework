// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeArchiveSQL,TEXT("UnrealExtendedSQLGameplay.Attributes.ArchiveCasesSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGAttributeArchiveSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("seed"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"target","attributes":{
			"health":{"kind":"pool","amount":100,"absorbed_by":"ward"},"ward":{"kind":"pool","amount":10}}},
		{"do":"attribute_add","owner":"missing","attributes":{"ward":{"kind":"pool","amount":10}}},
		{"do":"attribute_add","owner":"empty","attributes":{"hp":{"kind":"pool","amount":0,"whole":true}}},
		{"do":"attribute_add","owner":"heat","attributes":{
			"heat":{"kind":"pool","minimum":-5,"maximum":10,"amount":-2},"reading":{"formula":{"attribute":"heat","read":"share"}}}}
	]})"));
	const TCHAR* Sequence=TEXT(R"({"do":"attribute_settle","report":true,"steps":[
		{"do":"attribute_change","owner":"target","attribute":"health","amount":-10,"source":"blocked"},
		{"do":"attribute_change","owner":"target","attribute":"health","amount":-100,"source":"axe"},
		{"do":"attribute_change","owner":"target","attribute":"health","amount":5,"source":"healer"}
	]})");
	const auto Result=T.Send(TEXT("combo"),Sequence);
	if (!TestEqual(TEXT("Two changes with crossings then a heal"),Result.Events.Num(),5)) return false;
	auto Event=[&](int32 I,const TCHAR* Name,const TCHAR* Key,const TCHAR* Source,int64 Before,int64 After)
	{
		const auto& E=*Result.Events[I]->AsObject();
		TestTrue(FString(Source)+TEXT(" ")+Name,Str(E,TEXT("event"))==Name && Str(E,TEXT("attribute"))==Key &&
			Str(E,TEXT("source"))==Source && Int(E,TEXT("before"),-1)==Before && Int(E,TEXT("after"),-1)==After);
	};
	Event(0,TEXT("attribute_changed"),TEXT("ward"),TEXT("blocked"),10,0);
	Event(1,TEXT("attribute_empty"),TEXT("ward"),TEXT("blocked"),10,0);
	Event(2,TEXT("attribute_changed"),TEXT("health"),TEXT("axe"),100,0);
	Event(3,TEXT("attribute_empty"),TEXT("health"),TEXT("axe"),100,0);
	Event(4,TEXT("attribute_changed"),TEXT("health"),TEXT("healer"),0,5);
	const auto Reply=Parse(Result.Output);
	const auto& Steps=Arr(*Reply,TEXT("outcomes"));
	if (!TestEqual(TEXT("One result per application"),Steps.Num(),3)) return false;
	for (int32 I=0; I<3; ++I)
	{
		const auto& Step=*Steps[I]->AsObject();
		TestTrue(TEXT("Results describe the staged balance in order"),Int(Step,TEXT("step"))==I+1 &&
			Int(Step,TEXT("owner_revision"))==I+2 && Int(Step,TEXT("events"))==(I<2 ? 2 : 1) &&
			Int(Step,TEXT("amount"),-1)==(I==0 ? 100 : I==1 ? 0 : 5));
	}
	const TCHAR* Cycle=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"empty","attribute":"hp","amount":10},
		{"do":"attribute_change","owner":"empty","attribute":"hp","amount":-10}
	]})");
	const auto Back=T.Send(TEXT("cycle"),Cycle);
	TestTrue(TEXT("Net zero preserves both applied changes and one crossing"),Back.Events.Num()==3 &&
		Str(*Back.Events[0]->AsObject(),TEXT("event"))==TEXT("attribute_changed") &&
		Int(*Back.Events[0]->AsObject(),TEXT("after"))==10 &&
		Str(*Back.Events[1]->AsObject(),TEXT("event"))==TEXT("attribute_changed") &&
		Int(*Back.Events[1]->AsObject(),TEXT("after"),-1)==0 &&
		Str(*Back.Events[2]->AsObject(),TEXT("event"))==TEXT("attribute_empty"));
	if (!T.Reopen()) return false;
	const auto Retry=T.Send(TEXT("cycle"),Cycle);
	const auto Combo=T.Send(TEXT("combo"),Sequence);
	TestTrue(TEXT("Crossing and ordered report replay without new events"),Retry.bReplay && Retry.Events.IsEmpty() &&
		Retry.Output==Back.Output && Combo.bReplay && Combo.Events.IsEmpty() && Combo.Output==Result.Output);
	T.Send(TEXT("floor"),TEXT(R"({"do":"attribute_change","owner":"empty","attribute":"hp","amount":-2,"not_below":0.5})"),
		0,TEXT("invalid_floor"));
	T.Send(TEXT("absent"),TEXT(R"({"do":"attribute_change","owner":"missing","attribute":"health","amount":-5})"),0,TEXT("unheld"));
	T.Send(TEXT("future"),TEXT(R"({"do":"attribute_modify","owner":"missing","source":"gift",
		"parts":[{"attribute":"health","op":"add","amount":5,"key":"future"}]})"),0,TEXT("protected"));
	T.Send(TEXT("unheld"),TEXT(R"({"do":"attribute_amount","owner":"missing","attribute":"health"})"),0,TEXT("unheld"));
	const auto Shield=T.Send(TEXT("untouched"),TEXT(R"({"do":"attribute_amount","owner":"missing","attribute":"ward"})"));
	TestEqual(TEXT("Absent health cannot use the shield"),Int(*Parse(Shield.Output),TEXT("amount")),int64(10));
	const auto Heat=T.Send(TEXT("fraction"),TEXT(R"({"do":"attribute_amount","owner":"heat","attribute":"reading"})"));
	TestTrue(TEXT("Live share has the same signed origin"),FMath::IsNearlyEqual(Num(*Parse(Heat.Output),TEXT("amount")),0.2,1.e-10));
	const auto Shift=T.Send(TEXT("shift"),TEXT(R"({"do":"attribute_sync","owner":"heat","generation":4,"owner_revision":1,
		"set":"temperature","from":0,"version":1,"schema":1,"fold":2,"attributes":{
			"heat":{"kind":"pool","minimum":-2,"maximum":10,"amount":-2},"reading":{"formula":{"attribute":"heat","read":"share"}}}})"));
	const auto AtFloor=Parse(T.Send(TEXT("recheck"),TEXT(R"({"do":"attribute_amount","owner":"heat","attribute":"heat"})")).Output);
	const auto Reading=Parse(T.Send(TEXT("changed"),TEXT(R"({"do":"attribute_amount","owner":"heat","attribute":"reading"})")).Output);
	TestTrue(TEXT("A changed minimum recomputes share without a second loss"),Shift.Events.IsEmpty() &&
		Int(*AtFloor,TEXT("amount"))==-2 && Int(*AtFloor,TEXT("share"),-1)==0 && Int(*Reading,TEXT("amount"),-1)==0);
	for (const TCHAR* Operation : {TEXT("multiply"),TEXT("divide"),TEXT("set")})
	{
		const FString Input=FString::Printf(TEXT(R"({"do":[
			{"do":"attribute_add","owner":"%s","attributes":{"hp":{"kind":"pool","amount":100,"absorbed_by":"ward"},
				"ward":{"kind":"pool","amount":10}}},
			{"do":"attribute_change","owner":"%s","attribute":"hp","op":"%s","amount":%s}
		]})"),Operation,Operation,Operation,FString(Operation)==TEXT("multiply") ? TEXT("0.5") :
			FString(Operation)==TEXT("divide") ? TEXT("2") : TEXT("50"));
		const auto Hit=T.Send(Operation,*Input);
		TestTrue(FString(Operation)+TEXT(" routes a 50 point loss through ward"),Int(*Parse(Hit.Output),TEXT("amount"))==60 &&
			Hit.Events.Num()==3 && Str(*Hit.Events[1]->AsObject(),TEXT("attribute"))==TEXT("ward") &&
			Str(*Hit.Events[1]->AsObject(),TEXT("event"))==TEXT("attribute_empty"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeMixedSQL,TEXT("UnrealExtendedSQLGameplay.Attributes.MixedStepsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGAttributeMixedSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	T.Send(TEXT("start"),TEXT(R"({"do":"attribute_add","owner":"hero","attributes":{
		"hp":{"kind":"pool","whole":true,"amount":10,"maximum":12},"coins":{"kind":"pool","whole":true,"amount":8},
		"guard":{"amount":10}}})"));
	const TCHAR* Mixed=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"hero","attribute":"hp","amount":-1},
		{"do":"attribute_spend","owner":"hero","attribute":"hp","amount":2}
	]})");
	const auto Paid=T.Send(TEXT("spend"),Mixed);
	const auto Balance=Parse(Paid.Output);
	TestTrue(TEXT("Return the final payment balance"),Int(*Balance,TEXT("amount"))==7 &&
		Int(*Balance,TEXT("units"))==7 && Int(*Balance,TEXT("owner_revision"))==3 && !Balance->HasField(TEXT("outcomes")));
	const TCHAR* Mod=TEXT(R"({"do":"attribute_settle","report":true,"steps":[
		{"do":"attribute_change","owner":"hero","attribute":"hp","amount":-3},
		{"do":"attribute_modify","owner":"hero","source":"hat","parts":[{"attribute":"guard","op":"add","key":"bonus","amount":5}]}
	]})");
	const auto Buff=T.Send(TEXT("buff"),Mod);
	const auto Updated=Parse(Buff.Output);
	TestTrue(TEXT("Last modifier reports its resolved target"),Str(*Updated,TEXT("attribute"))==TEXT("guard") &&
		Int(*Updated,TEXT("amount"))==15 && Int(*Updated,TEXT("owner_revision"))==5 &&
		Arr(*Updated,TEXT("outcomes")).Num()==2 && Int(*Arr(*Updated,TEXT("outcomes"))[0]->AsObject(),TEXT("amount"))==4);
	const auto Drop=T.Send(TEXT("drop"),TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_modify","owner":"hero","source":"hat","parts":[]}]})"));
	TestEqual(TEXT("Removal reports the former target"),Int(*Parse(Drop.Output),TEXT("amount")),int64(10));
	const TCHAR* Refusal=TEXT(R"({"do":"attribute_settle","report":true,"steps":[
		{"do":"attribute_change","owner":"hero","attribute":"hp","amount":-1},
		{"do":"attribute_spend","owner":"hero","attribute":"hp","amount":4}
	]})");
	const auto Denied=T.Send(TEXT("refusal"),Refusal,0,TEXT("too_expensive"));
	TestTrue(TEXT("Denial identifies the rolled-back step"),Denied.Step==2 && Denied.Events.IsEmpty() && Denied.Output.IsEmpty());
	const auto Multi=Parse(T.Send(TEXT("multi"),TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_spend","owner":"hero","costs":[{"attribute":"coins","amount":1},
			{"attribute":"hp","amount":2},{"attribute":"coins","amount":2}]}]})")).Output);
	const auto& Balances=Arr(*Multi,TEXT("balances"));
	TestTrue(TEXT("Pay each pool once in first-appearance order"),Balances.Num()==2 &&
		Str(*Balances[0]->AsObject(),TEXT("attribute"))==TEXT("coins") && Int(*Balances[0]->AsObject(),TEXT("amount"))==5 &&
		Str(*Balances[1]->AsObject(),TEXT("attribute"))==TEXT("hp") && Int(*Balances[1]->AsObject(),TEXT("amount"))==2);
	if (!T.Reopen()) return false;
	const auto Again=T.Send(TEXT("spend"),Mixed), Retry=T.Send(TEXT("buff"),Mod);
	const auto StillDenied=T.Send(TEXT("refusal"),Refusal,0,TEXT("too_expensive"));
	TestTrue(TEXT("Recover original results after subsequent commits"),Again.bReplay && Again.Output==Paid.Output &&
		Retry.bReplay && Retry.Output==Buff.Output && StillDenied.bReplay && StillDenied.Step==2 && Again.Events.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeProviderTieSQL,TEXT("UnrealExtendedSQLGameplay.Attributes.ProviderTieSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGAttributeProviderTieSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	// Recreate two imported sources with the same original sequence, source
	// identifier, attribute and part. New native grants ordinarily cannot tie.
	auto Grant=[](FESGContext& C,const FJsonObject& A)
	{
		auto& Owner=Ensure(Ensure(C.State(TEXT("attributes")),TEXT("owners")),Str(A,TEXT("owner")));
		Owner.SetNumberField(TEXT("sequence"),0);
		return C.Run(TEXT("attribute_modify"),A);
	};
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_first")); FESGContext::Unregister(TEXT("fixture_last")); };
	if (!FESGContext::Register(TEXT("fixture_first"),TEXT("fixture_first_grant"),Grant) ||
		!FESGContext::Register(TEXT("fixture_last"),TEXT("fixture_last_grant"),Grant)) return false;
	FString Expected;
	for (int32 Pass=0; Pass<2; ++Pass)
	{
		const TCHAR* Owner=Pass ? TEXT("reverse") : TEXT("forward");
		auto Plan=FString::Printf(TEXT(R"({"do":[
			{"do":"attribute_add","owner":"%s","attributes":{"guard":{"amount":10,"selector":"strongest"}}},
			{"do":"%s","owner":"%s","source":"same","parts":[{"attribute":"guard","op":"add","amount":5,"key":"bonus"}]},
			{"do":"%s","owner":"%s","source":"same","parts":[{"attribute":"guard","op":"add","amount":5,"key":"bonus"}]},
			{"do":"attribute_amount","owner":"%s","attribute":"guard"}]})"),
			Owner,Pass ? TEXT("fixture_last_grant") : TEXT("fixture_first_grant"),Owner,
			Pass ? TEXT("fixture_first_grant") : TEXT("fixture_last_grant"),Owner,Owner);
		auto Compare=[&](const FESGResult& Result)
		{
			auto Row=Parse(Result.Output);
			Row->RemoveField(TEXT("generation"));
			Row->RemoveField(TEXT("changes"));
			Row->RemoveField(TEXT("owner_revision"));
			const auto& Parts=Arr(*Row,TEXT("terms"));
			TestTrue(TEXT("One stable provider wins an exact tie"),Int(*Row,TEXT("amount"))==15 && Parts.Num()==2 &&
				Str(*Parts[0]->AsObject(),TEXT("kind"))==TEXT("fixture_first") && Bool(*Parts[0]->AsObject(),TEXT("accepted")) &&
				!Bool(*Parts[1]->AsObject(),TEXT("accepted")));
			if (Expected.IsEmpty()) Expected=Json(*Row);
			else TestEqual(TEXT("Explanations agree across insertion order and reopen"),Json(*Row),Expected);
		};
		Compare(T.Send(Owner,*Plan));
		if (!T.Reopen()) return false;
		const auto Recalculate=FString::Printf(TEXT(R"({"do":"attribute_change","owner":"%s","attribute":"guard","amount":0})"),Owner);
		Compare(T.Send(Pass ? TEXT("reload_reverse") : TEXT("reload_forward"),*Recalculate));
	}
	return true;
}
#endif
