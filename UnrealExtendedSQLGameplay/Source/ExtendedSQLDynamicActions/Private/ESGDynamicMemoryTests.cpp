// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicFiveScopesTest, "UnrealExtendedSQLGameplay.DynamicActions.FiveScopes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicFiveScopesTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	const auto Template=Parse(TEXT(R"({"do":"dynamic_start","action":"harvest","immediate":true,"ordinal":1,
		"definition":{"root":{"id":"second","type":"periodic","params":{"frequency":2},"children":[
			{"id":"rare","type":"action","params":{"do":"rule_emit","event":"rare"}},
			{"id":"plain","type":"action","params":{"do":"rule_emit","event":"plain"}}]}}})"));
	auto Start=[&](const TCHAR* Key,const TCHAR* Scope,const TCHAR* Who,const TCHAR* Event,int32 Generation=0,
		const TCHAR* Failure=TEXT(""))
	{
		auto Plan=Clone(*Template);
		Plan->SetStringField(TEXT("activation"),Key);
		Ensure(*Plan,TEXT("definition")).SetStringField(TEXT("scope"),Scope);
		if (Generation)
		{
			Plan->SetStringField(TEXT("holder"),TEXT("garden"));
			Plan->SetNumberField(TEXT("scope_generation"),Generation);
		}
		if (!*Event) Plan->SetBoolField(TEXT("immediate"),false);
		const auto Reply=DB.Send(Key,*Json(*Plan),0,Failure,Who);
		if (!*Failure && *Event)
			TestTrue(FString(Key)+TEXT(" scoped visit"),Reply.Events.ContainsByPredicate([&](const auto& V)
				{return Str(*V->AsObject(),TEXT("event"))==Event;}));
	};
	DB.Send(TEXT("object"),TEXT(R"({"do":"dynamic_scope_bind","scope":"object","holder":"garden","scope_generation":0,"transfer":"rebind","owner":"alice"})"));
	DB.Send(TEXT("run"),TEXT(R"({"do":"dynamic_scope_bind","scope":"run","holder":"garden","scope_generation":0,"transfer":"clear","members":["alice","bob"]})"));
	DB.Send(TEXT("world"),TEXT(R"({"do":"dynamic_scope_bind","scope":"world","holder":"garden","scope_generation":0})"));
	Start(TEXT("one"),TEXT("activation"),TEXT("alice"),TEXT("plain"));
	Start(TEXT("two"),TEXT("activation"),TEXT("alice"),TEXT("plain"));
	Start(TEXT("own"),TEXT("owner"),TEXT("alice"),TEXT("plain"));
	Start(TEXT("other"),TEXT("owner"),TEXT("bob"),TEXT("plain"));
	Start(TEXT("a"),TEXT("object"),TEXT("alice"),TEXT("plain"),1);
	Start(TEXT("b"),TEXT("run"),TEXT("alice"),TEXT("plain"),1);
	Start(TEXT("c"),TEXT("world"),TEXT("alice"),TEXT("plain"),1);
	Start(TEXT("waiting"),TEXT("object"),TEXT("alice"),TEXT(""),1);
	Start(TEXT("old"),TEXT("world"),TEXT("alice"),TEXT(""),1);
	if (!DB.Reopen()) return false;
	Start(TEXT("own_again"),TEXT("owner"),TEXT("alice"),TEXT("rare"));
	Start(TEXT("crew"),TEXT("run"),TEXT("bob"),TEXT("rare"),1);
	Start(TEXT("global"),TEXT("world"),TEXT("bob"),TEXT("rare"),1);
	DB.Send(TEXT("swap"),TEXT(R"({"do":"dynamic_transfer_scope","scope":"object","holder":"garden","scope_generation":1,"owner":"bob"})"));
	Start(TEXT("bobs"),TEXT("object"),TEXT("bob"),TEXT("plain"),2);
	DB.Send(TEXT("back"),TEXT(R"({"do":"dynamic_transfer_scope","scope":"object","holder":"garden","scope_generation":2,"owner":"alice"})"),0,TEXT(""),TEXT("bob"));
	DB.Send(TEXT("stale_owner"),TEXT(R"({"do":"dynamic_settle_pulse","activation":"waiting","revision":1,"ordinal":1})"),0,TEXT("scope_changed"));
	Start(TEXT("restored"),TEXT("object"),TEXT("alice"),TEXT("rare"),3);
	DB.Send(TEXT("roster"),TEXT(R"({"do":"dynamic_transfer_scope","scope":"run","holder":"garden","scope_generation":1,"members":["bob"]})"));
	Start(TEXT("excluded"),TEXT("run"),TEXT("alice"),TEXT("plain"),2,TEXT("not_owner"));
	Start(TEXT("new_run"),TEXT("run"),TEXT("bob"),TEXT("plain"),2);
	const auto Run=Parse(DB.Send(TEXT("memory"),TEXT(R"({"do":"dynamic_scope_info","scope":"run","holder":"garden",
		"scope_generation":2,"action":"harvest"})"),0,TEXT(""),TEXT("bob")).Output);
	TestEqual(TEXT("Clear removes previous count"),Int(Ensure(*Run,TEXT("periodic")),TEXT("root|second")),int64(1));
	DB.Send(TEXT("conflict"),TEXT(R"({"do":"dynamic_settle_pulse","activation":"old","memory_revision":1,"revision":1,"ordinal":1})"),0,TEXT("memory_changed"));
	DB.Send(TEXT("reset"),TEXT(R"({"do":"dynamic_reset","action":"harvest","scope":"world","holder":"garden",
		"scope_generation":1,"memory_revision":2,"generation":0})"));
	if (!DB.Reopen()) return false;
	DB.Send(TEXT("tombstone"),TEXT(R"({"do":"dynamic_settle_pulse","activation":"old","revision":1,"ordinal":1})"),0,TEXT("scope_reset"));
	Start(TEXT("post_reset"),TEXT("world"),TEXT("bob"),TEXT("plain"),1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicTypedResumeTest, "UnrealExtendedSQLGameplay.DynamicActions.TypedResume",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicTypedResumeTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	auto Entry=Parse(TEXT(R"({"do":"dynamic_define","action":"stamp","revision":0,"definition":{
		"wait_for":["name","measure"],"callbacks":{
			"name":{"provider":"clerk","generation":7,"result":"product","output":{"type":"id"}},
			"measure":{"provider":"scale","generation":9,"result":"mass","output":{"type":"integer","unit":"kg","min":1,"max":9}}},
		"root":{"type":"action","id":"ship","provider":"rules","params":{"do":"rule_change","key":"$answer:product","amount":"$answer:mass"},
			"inputs":{"key":{"type":"id"},"amount":{"type":"integer","unit":"kg","min":3}}}}})"));
	auto& Node=Ensure(Ensure(*Entry,TEXT("definition")),TEXT("root"));
	auto& Port=Ensure(Ensure(Node,TEXT("inputs")),TEXT("amount"));
	Port.SetStringField(TEXT("unit"),TEXT("metres"));
	DB.Send(TEXT("units"),*Json(*Entry),0,TEXT("invalid_flow"));
	Port.SetStringField(TEXT("unit"),TEXT("kg"));
	Ensure(Node,TEXT("params")).SetStringField(TEXT("amount"),TEXT("$answer:lost"));
	DB.Send(TEXT("unknown"),*Json(*Entry),0,TEXT("invalid_flow"));
	Ensure(Node,TEXT("params")).SetStringField(TEXT("amount"),TEXT("$answer:mass"));
	Node.SetStringField(TEXT("provider"),TEXT("unavailable"));
	DB.Send(TEXT("contradiction"),*Json(*Entry),0,TEXT("invalid_graph"));
	DB.Send(TEXT("dormant"),TEXT(R"({"do":"dynamic_define","action":"stamp","revision":0,"definition":{
		"root":{"id":"base","type":"action","params":{"do":"rule_emit","event":"pressed"}},
		"modifiers":{"rare":{"ops":[{"op":"child","target":{"id":"base"},
			"node":{"type":"action","id":"extra","params":{"do":"missing_native_handler"}}}]}}}})"),0,TEXT("invalid_graph"));
	Node.SetStringField(TEXT("provider"),TEXT("rules"));
	DB.Send(TEXT("define"),*Json(*Entry));
	DB.Send(TEXT("start"),TEXT(R"({"do":"dynamic_start","activation":"first","action":"stamp"})"));
	DB.Send(TEXT("bad_type"),TEXT(R"({"do":"dynamic_resume","activation":"first","revision":1,"slot":"name","provider":"clerk","generation":7,"answer":3})"),0,TEXT("invalid_callback"));
	DB.Send(TEXT("clerk"),TEXT(R"({"do":"dynamic_resume","activation":"first","revision":1,"slot":"name","provider":"clerk","generation":7,"answer":"grain"})"));
	DB.Send(TEXT("rename"),TEXT(R"({"do":"dynamic_migrate_wait","activation":"first","revision":2,"from":"measure","to":"weigh"})"));
	if (!DB.Reopen()) return false;
	auto Resume=Parse(TEXT(R"({"do":"dynamic_resume","activation":"first","revision":3,"slot":"weigh","provider":"scale",
		"generation":9,"answer":10,"settle":true,"ordinal":1})"));
	DB.Send(TEXT("range"),*Json(*Resume),0,TEXT("invalid_callback"));
	Resume->SetNumberField(TEXT("answer"),2);
	DB.Send(TEXT("binding"),*Json(*Resume),0,TEXT("invalid_input"));
	Resume->SetNumberField(TEXT("answer"),5);
	DB.Send(TEXT("settle"),*Json(*Resume));
	if (!DB.Reopen()) return false;
	TestTrue(TEXT("Only final binding committed"),DB.Send(TEXT("settle"),*Json(*Resume)).bReplay);
	TestEqual(TEXT("Prior typed ID restored and output bound"),Int(*Parse(DB.Send(TEXT("read"),TEXT(R"({"do":"rule_read","key":"grain"})")).Output),TEXT("value")),int64(5));

	const auto Stub=[](FESGContext&,const FJsonObject&){return true;};
	if (!FESGContext::Register(TEXT("fixture_press"),TEXT("fixture_stamp"),Stub)) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_press")); FESGContext::Unregister(TEXT("fixture_substitute")); };
	DB.Send(TEXT("print"),TEXT(R"({"do":"dynamic_define","action":"print","revision":0,
		"definition":{"root":{"type":"action","id":"press","params":{"do":"fixture_stamp"}}}})"));
	DB.Send(TEXT("admit"),TEXT(R"({"do":"dynamic_start","activation":"pending","action":"print"})"));
	FESGContext::Unregister(TEXT("fixture_press"));
	if (!FESGContext::Register(TEXT("fixture_substitute"),TEXT("fixture_stamp"),Stub) || !DB.Reopen()) return false;
	DB.Send(TEXT("pending"),TEXT(R"({"do":"dynamic_settle_pulse","activation":"pending","revision":1,"ordinal":1})"),0,TEXT("handler_changed"));
	// Work that was admitted waits for its own provider. A new start compiles again with the one that is there now.
	DB.Send(TEXT("cached"),TEXT(R"({"do":"dynamic_start","activation":"later","action":"print"})"));
	DB.Send(TEXT("cancel"),TEXT(R"({"do":"dynamic_cancel","activation":"pending","revision":1})"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicOccurrenceTest, "UnrealExtendedSQLGameplay.DynamicActions.KeyedWrap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicOccurrenceTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("catalog"),TEXT(R"({"do":"dynamic_define","action":"crop","revision":0,"definition":{
		"addressing":2,
		"root":{"type":"periodic","id":"core","edge":"harvest","params":{"frequency":3},"children":[
			{"type":"action","id":"rare","params":{"do":"rule_emit","event":"rare"}},
			{"type":"action","id":"plain","params":{"do":"rule_emit","event":"plain"}}]},
		"modifiers":{"echo":{"ops":[
			{"op":"wrap","target":{"occurrence":"root|harvest"},"match":"exact","key":"repeat",
				"node":{"type":"repeat","id":"repeat","params":{"times":2},"children":["$wrapped"]}},
			{"op":"wrap","target":{"occurrence":"root|harvest"},"match":"exact","key":"around",
				"node":{"type":"sequence","id":"around","children":["$wrapped"]}},
			{"op":"child","target":{"occurrence":"root|harvest|$echo|around"},"match":"exact","key":"gift",
				"node":{"type":"action","id":"bounty","params":{"do":"rule_change","key":"fruit","amount":1}}},
			{"op":"stat","target":{"occurrence":"root|harvest|$echo|around|bounty|$echo|gift"},"match":"exact","value":2}
		]}}}})"));
	auto Fire=[&](const TCHAR* Key)
	{
		const auto Body=FString::Printf(TEXT(R"({"do":"dynamic_start","action":"crop","activation":"%s","immediate":true,"ordinal":1})"),Key);
		auto Reply=DB.Send(Key,*Body);
		FString Outcome;
		for (const auto& V : Reply.Events)
		{
			const auto Tag=Str(*V->AsObject(),TEXT("event"));
			if (Tag==TEXT("plain") || Tag==TEXT("rare")) Outcome+=Tag;
		}
		return Outcome;
	};
	TestEqual(TEXT("First single"),Fire(TEXT("before")),FString(TEXT("plain")));
	DB.Send(TEXT("wear"),TEXT(R"({"do":"dynamic_set_source","source":"charm","revision":0,"grants":{"echo":1}})"));
	if (!DB.Reopen()) return false;
	if (!TestEqual(TEXT("Original counter survives nested keyed insertions"),Fire(TEXT("during")),FString(TEXT("plainrare")))) return false;
	TestEqual(TEXT("Keyed child targeted twice"),Int(*Parse(DB.Send(TEXT("read"),TEXT(R"({"do":"rule_read","key":"fruit"})")).Output),TEXT("value")),int64(6));
	DB.Send(TEXT("remove"),TEXT(R"({"do":"dynamic_set_source","source":"charm","revision":1,"grants":{}})"));
	if (!DB.Reopen()) return false;
	TestEqual(TEXT("Fourth visit"),Fire(TEXT("after")),FString(TEXT("plain")));
	auto State=Parse(DB.Send(TEXT("inspect"),TEXT(R"({"do":"dynamic_scope_info","action":"crop"})")).Output);
	auto& Counts=Ensure(*State,TEXT("periodic"));
	TestEqual(TEXT("Only one occurrence"),Counts.Values.Num(),1);
	TestEqual(TEXT("All visits at the original address"),Int(Counts,TEXT("root|harvest")),int64(4));
	DB.Send(TEXT("reject"),TEXT(R"({"do":"dynamic_preview","action":"fake","definition":{"root":{
		"type":"action","id":"a","$original":true,"params":{"do":"rule_emit","event":"hidden"}}}})"),0,TEXT("invalid_graph"));
	return true;
}
#endif
