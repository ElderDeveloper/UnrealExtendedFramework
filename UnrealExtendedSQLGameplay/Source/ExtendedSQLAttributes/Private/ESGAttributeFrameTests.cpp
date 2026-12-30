// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESQLWrites.h"
#include "Testing/ESGFrame300.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeFrame,"UnrealExtendedSQLGameplay.Attributes.Frame300",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGAttributeFrame::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	return Tests::RunFrame300(T,*this,[](auto...){ });
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTypedFrameParity,"UnrealExtendedSQLGameplay.Attributes.FrameParitySQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTypedFrameParity::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope=TEXT("test_world");
	R.Issuer=TEXT("alice");
	R.bTrace=true;
	// Compare two independent committed histories, including event metadata.
	// A resolver forces the ordinary full-snapshot evaluation.
	auto Control=[&]()
	{
		FESGRequest Copy=R;
		Copy.Scope=TEXT("control");
		Copy.Resolve=[](const FJsonObject& Input,const FJsonObject&){return Clone(Input);};
		return T.Run(Copy);
	};
	R.Request=TEXT("seed");
	R.Input=TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alpha","attributes":{
			"health":{"kind":"pool","amount":8,"minimum":-5,"maximum":20,"whole":true},"armour":{"amount":10}}},
		{"do":"attribute_add","owner":"beta","attributes":{
			"mana":{"kind":"pool","amount":7,"maximum":18,"whole":true}}},
		{"do":"attribute_modify","owner":"alpha","source":"charm","parts":[
			{"attribute":"armour","op":"add","amount":3,"layer":0,"key":"bonus"}]}
	]})");
	if (!TestTrue(TEXT("Two identical scopes"),T.Run(R).bAccepted && Control().bAccepted)) return false;
	R.Request=TEXT("first");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"beta","attribute":"mana","op":"add","source":"rest","amount":1,"generation":2,"owner_revision":1},
		{"do":"attribute_change","owner":"alpha","attribute":"health","amount":-3,"generation":1,"owner_revision":2}
	]})");
	auto Same=[&](bool Projected,int32 Events)
	{
		const auto Full=Control(), Reply=T.Run(R);
		if (!TestTrue(R.Request+TEXT(" ")+Reply.Reason+TEXT(" ")+Full.Reason,Full.bAccepted && Reply.bAccepted &&
			!Full.Cost.bProjected && Reply.Cost.bProjected==Projected && Reply.Output==Full.Output &&
			Reply.Revision==Full.Revision && Reply.Events.Num()==Events && Full.Events.Num()==Events)) return false;
		for (int32 I=0; I<Events; ++I)
			if (!TestEqual(TEXT("Same ordered event"),Json(*Reply.Events[I]->AsObject()),Json(*Full.Events[I]->AsObject()))) return false;
		return true;
	};
	if (!Same(true,2) || !T.Reopen()) return false;
	const auto Replayed=T.Run(R), Expected=Control();
	if (!TestTrue(TEXT("Same canonical receipt after reopen"),Replayed.bReplay && Expected.bReplay &&
		Replayed.bAccepted && Replayed.Output==Expected.Output && Replayed.Events.IsEmpty() && Replayed.Revision==Expected.Revision)) return false;
	auto Value=Parse(Replayed.Output);
	TestTrue(TEXT("Independent generation, revision and field counter"),Int(*Value,TEXT("generation"))==1 &&
		Int(*Value,TEXT("owner_revision"))==3 && Int(*Value,TEXT("changes"))==2 && Int(*Value,TEXT("amount"))==5 &&
		FMath::Abs(Num(*Value,TEXT("share"))-.4)<1.e-12);
	R.Input.ReplaceInline(TEXT("rest"),TEXT("other"));
	TestEqual(TEXT("A changed source conflicts"),T.Run(R).Reason,FString(TEXT("request_conflict")));
	R.Request=TEXT("stale");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"beta","attribute":"mana","amount":1},
		{"do":"attribute_change","owner":"alpha","attribute":"health","amount":-2,"owner_revision":2}
	]})");
	const auto Stale=T.Run(R);
	TestTrue(TEXT("A late stale step pays nothing"),Stale.bTerminal && !Stale.bAccepted && !Stale.Cost.bProjected &&
		Stale.Reason==TEXT("stale_attribute") && Stale.Events.IsEmpty());
	R.Request=TEXT("ordered");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"beta","attribute":"mana","amount":1,"owner_revision":2},
		{"do":"attribute_change","owner":"beta","attribute":"mana","amount":2,"owner_revision":3}
	]})");
	if (!Same(false,2)) return false;
	R.Request=TEXT("floor");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"alpha","attribute":"health","amount":-10}
	]})");
	if (!Same(false,2) || !T.Reopen()) return false;
	const auto Armour=TEXT(R"({"do":"attribute_amount","owner":"alpha","attribute":"armour"})");
	const auto Bare=TEXT(R"({"do":"attribute_amount","owner":"alpha","attribute":"armour","exclude_sources":["charm"]})");
	auto CheckValue=[&](const TCHAR* Key,const TCHAR* Query,int64 Amount)
	{
		R.Request=Key;
		R.Input=Query;
		const auto Result=T.Run(R), Full=Control();
		return TestTrue(R.Request,Result.bAccepted && Full.bAccepted && Result.Output==Full.Output &&
			Result.Revision==Full.Revision && Int(*Parse(Result.Output),TEXT("amount"))==Amount);
	};
	if (!CheckValue(TEXT("armour"),Armour,13) || !CheckValue(TEXT("bare"),Bare,10)) return false;

	// The common metadata branch is only a shortcut for the field definition.
	// Never inherit another owner's readership or a rejected first definition.
	R.Request=TEXT("siblings");
	R.Input=TEXT(R"({"do":[
		{"do":"attribute_add","owner":"plain","attributes":{"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10}}},
		{"do":"attribute_add","owner":"peer","attributes":{"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10}}},
		{"do":"attribute_add","owner":"reader","attributes":{"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10},
			"echo":{"formula":{"attribute":"hp"}}}},
		{"do":"attribute_add","owner":"first_shield","attributes":{
			"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10,"absorbed_by":"ward"},"ward":{"kind":"pool","whole":true,"amount":1}}},
		{"do":"attribute_add","owner":"second_shield","attributes":{
			"hp":{"kind":"pool","whole":true,"amount":8,"maximum":10,"absorbed_by":"ward"},"ward":{"kind":"pool","whole":true,"amount":1}}},
		{"do":"attribute_add","owner":"wide","attributes":{
			"hp":{"kind":"pool","whole":true,"amount":2147483647,"minimum":-2147483648,"maximum":2147483647}}}
	]})");
	if (!Same(false,0)) return false;
	R.Request=TEXT("shared");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"plain","attribute":"hp","amount":-1},
		{"do":"attribute_change","owner":"peer","attribute":"hp","amount":-1}]})");
	if (!Same(true,2)) return false;
	// Input order and numeric spelling cannot change the stored receipt. Check
	// the streaming reader against the same JSON through the full evaluator.
	const FString Shared=R.Input;
	R.Request=TEXT("steps_first");
	R.Input=TEXT(R"({"steps":[
		{"attribute":"hp","amount":-1.0,"owner":"plain","do":"attribute_change","source":"trap"},
		{"owner":"peer","do":"attribute_change","amount":-1,"attribute":"hp","op":"add"}],"do":"attribute_settle"})");
	if (!Same(true,2)) return false;
	R.Input=Json(*Parse(R.Input));
	const auto Again=T.Run(R);
	if (!TestTrue(TEXT("Reordered canonical request matches the projection"),Again.bAccepted && Again.bReplay && Again.Events.IsEmpty())) return false;
	// The worker must never silently drop a flag or coerce field names.
	R.Request=TEXT("detailed");
	R.Input=Shared.LeftChop(1)+TEXT(",\"report\":true}");
	if (!Same(false,2)) return false;
	R.Request=TEXT("duplicate_amount");
	R.Input=Shared.Replace(TEXT("\"amount\":-1"),TEXT("\"amount\":1,\"amount\":-1"));
	if (!Same(false,2)) return false;
	R.Request=TEXT("mixed_revisions");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","owner":"plain","attribute":"hp","amount":1}]})");
	if (!Same(true,1)) return false;
	R.Request=TEXT("distinct_updates");
	R.Input=Shared;
	if (!Same(true,2)) return false;
	R.Request=TEXT("readers");
	R.Input.ReplaceInline(TEXT("peer"),TEXT("reader"));
	if (!Same(false,2)) return false;
	if (!CheckValue(TEXT("echo"),TEXT(R"({"do":"attribute_amount","owner":"reader","attribute":"echo"})"),7)) return false;
	R.Request=TEXT("two_shields");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"first_shield","attribute":"hp","amount":-1},
		{"do":"attribute_change","owner":"second_shield","attribute":"hp","amount":-1}]})");
	if (!Same(false,4)) return false;
	// Repeat the same reply with the owner as the first field. After a repeated
	// hit, the next ordinary hit still has to read its own source and amount.
	R.Request=TEXT("repeat_seed");
	R.Input=TEXT(R"({"do":[
		{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","whole":true,"amount":12,"maximum":20}}},
		{"do":"attribute_add","owner":"another","attributes":{"hp":{"kind":"pool","whole":true,"amount":12,"maximum":20}}},
		{"do":"attribute_add","owner":"third","attributes":{"hp":{"kind":"pool","whole":true,"amount":11,"maximum":20}}}
	]})");
	if (!Same(false,0)) return false;
	R.Request=TEXT("repeat_partial");
	R.Input=TEXT(R"({"steps":[
		{"owner":"a","do":"attribute_change","source":"a","attribute":"hp","amount":-2.0},
		{"owner":"another","do":"attribute_change","source":"a","attribute":"hp","amount":-2.0},
		{"owner":"third","do":"attribute_change","source":"b","attribute":"hp","amount":1}],"do":"attribute_settle"})");
	if (!Same(true,3)) return false;
	R.Input=Json(*Parse(R.Input));
	const auto Reordered=T.Run(R);
	if (!TestTrue(TEXT("Repeated steps have the ordinary canonical receipt"),Reordered.bAccepted && Reordered.bReplay && Reordered.Events.IsEmpty())) return false;
	R.Request=TEXT("repeat_escape");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[{"do":"attribute_change","attribute":"hp","amount":1,"owner":"\u0061"},{"do":"attribute_change","attribute":"hp","amount":1,"owner":"third"}]})");
	if (!Same(true,2)) return false;
	// The first owner has revision 3. The second still has revision 2.
	R.Request=TEXT("repeat_stale");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner_revision":3,"owner":"a","attribute":"hp","amount":1},
		{"do":"attribute_change","owner_revision":3,"owner":"another","attribute":"hp","amount":1}]})");
	const auto Miss=T.Run(R), FullMiss=Control();
	if (!TestTrue(TEXT("A repeated assertion must apply to its own owner"),!Miss.bAccepted && Miss.bTerminal &&
		!Miss.Cost.bProjected && Miss.Reason==TEXT("stale_attribute") && Miss.Reason==FullMiss.Reason &&
		Miss.Step==FullMiss.Step && Miss.Revision==FullMiss.Revision && Miss.Events.IsEmpty())) return false;
	if (!CheckValue(TEXT("repeat_rollback"),TEXT(R"({"do":"attribute_amount","owner":"a","attribute":"hp"})"),11)) return false;
	R.Now=4294967297LL;
	R.Request=TEXT("wide_span");
	R.Input=TEXT(R"({"do":"attribute_settle","steps":[
		{"do":"attribute_change","owner":"wide","attribute":"hp","amount":-2147483648,"op":"add","source":"impact"}]})");
	if (!Same(true,1) || !T.Reopen()) return false;
	const auto Last=T.Run(R);
	TestTrue(TEXT("Signed minimum delta and unsigned span survive replay"),Last.bReplay && Last.bAccepted &&
		Int(*Parse(Last.Output),TEXT("amount"))==-1 && FMath::IsNearlyEqual(Num(*Parse(Last.Output),TEXT("share")),
			2147483647.0/4294967295.0,1.e-12));
	return true;
}
#endif
