// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenariosLateStake, TEXT("UnrealExtendedSQLGameplay.Scenarios.LateStake"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGScenariosLateStake::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"scenario_create\",\"run\":\"run\",\"seats\":2}"));
	T.Execute(TEXT("{\"do\":\"scenario_join\",\"run\":\"run\",\"participant\":\"p\",\"roster\":1}"));
	T.Execute(TEXT("{\"do\":\"scenario_ready\",\"run\":\"run\",\"participant\":\"p\",\"roster\":2}"));
	T.Execute(TEXT("{\"do\":\"scenario_start\",\"run\":\"run\",\"roster\":2}"));
	T.Execute(TEXT("{\"do\":\"scenario_open_round\",\"run\":\"run\",\"round\":\"heat\",\"cutoff\":20,\"asset\":\"gold\"}"));
	T.Execute(TEXT("{\"do\":\"scenario_stake\",\"run\":\"run\",\"round\":\"heat\",\"participant\":\"p\",\"amount\":10,\"choice\":\"red\",\"stake\":\"first\",\"debit\":\"pay_a\"}"));
	T.Execute(TEXT("{\"do\":\"scenario_stake\",\"run\":\"run\",\"round\":\"heat\",\"participant\":\"p\",\"amount\":10,\"choice\":\"red\",\"stake\":\"second\",\"debit\":\"pay_b\"}"));
	T.Execute(TEXT("{\"do\":\"scenario_confirm_debit\",\"run\":\"run\",\"round\":\"heat\",\"participant\":\"p\",\"amount\":10,\"choice\":\"red\",\"stake\":\"first\",\"debit\":\"pay_a\",\"paid\":true}"), 19);
	TestTrue(TEXT("Early payment held"), Str(*T.Result, TEXT("state")) == TEXT("held"));
	T.Execute(TEXT("{\"do\":\"scenario_settle_round\",\"run\":\"run\",\"round\":\"heat\",\"winner\":\"red\"}"), 20);
	TestTrue(TEXT("Paid pool only"), Int(*T.Result, TEXT("claims")) == 10);
	T.Execute(TEXT("{\"do\":\"scenario_confirm_debit\",\"run\":\"run\",\"round\":\"heat\",\"participant\":\"p\",\"amount\":10,\"choice\":\"red\",\"stake\":\"second\",\"debit\":\"pay_b\",\"paid\":true}"), 20);
	TestTrue(TEXT("Late payment refunded"), Str(*T.Result, TEXT("state")) == TEXT("refund_due"));
	T.Execute(TEXT("{\"do\":\"scenario_settle_round\",\"run\":\"run\",\"round\":\"heat\",\"void\":true}"), 20, TEXT("alice"), TEXT("round_closed"));
	T.Execute(TEXT("{\"do\":\"scenario_confirm_debit\",\"run\":\"run\",\"round\":\"heat\",\"participant\":\"p\",\"amount\":10,\"choice\":\"red\",\"stake\":\"second\",\"debit\":\"pay_b\",\"paid\":false}"), 20, TEXT("alice"), TEXT("unresolved"));
	T.Execute(TEXT("{\"do\":\"scenario_claim\",\"stake\":\"second\",\"asset\":\"gold\",\"amount\":10,\"payment\":[{\"do\":\"rule_change\",\"key\":\"gold\",\"amount\":10}]}"), 21);
	T.Execute(TEXT("{\"do\":\"scenario_claim\",\"stake\":\"second\",\"asset\":\"gold\",\"amount\":10,\"payment\":[{\"do\":\"rule_change\",\"key\":\"gold\",\"amount\":10}]}"), 22, TEXT("alice"), TEXT("claim_unavailable"));
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenariosDeadline, TEXT("UnrealExtendedSQLGameplay.Scenarios.Deadline"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGScenariosDeadline::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"scenario_create\",\"run\":\"run\",\"seats\":2}"));
	T.Execute(TEXT("{\"do\":\"scenario_join\",\"run\":\"run\",\"participant\":\"p\",\"roster\":1}"));
	T.Execute(TEXT("{\"do\":\"scenario_ready\",\"run\":\"run\",\"participant\":\"p\",\"roster\":2}"));
	T.Execute(TEXT("{\"do\":\"scenario_start\",\"run\":\"run\",\"roster\":2}"));
	T.Execute(TEXT("{\"do\":\"scenario_fork\",\"run\":\"run\",\"fork\":\"gate\",\"required\":2,\"branches\":{\"north\":1,\"west\":2,\"east\":1}}"));
	T.Execute(TEXT("{\"do\":\"scenario_evidence\",\"run\":\"run\",\"fork\":\"gate\",\"attempt\":1,\"branch\":\"north\",\"cause\":41,\"success\":true}"));
	T.Execute(TEXT("{\"do\":\"scenario_evidence\",\"run\":\"run\",\"fork\":\"gate\",\"attempt\":1,\"branch\":\"west\",\"cause\":42,\"success\":false}"));
	T.Execute(TEXT("{\"do\":\"scenario_evidence\",\"run\":\"run\",\"fork\":\"gate\",\"attempt\":1,\"branch\":\"west\",\"cause\":43,\"success\":true}"), 0, TEXT("alice"), TEXT("stale_attempt"));
	T.Execute(TEXT("{\"do\":\"scenario_evidence\",\"run\":\"run\",\"fork\":\"gate\",\"attempt\":1,\"seal\":true,\"cause\":47}"));
	T.Execute(TEXT("{\"do\":\"scenario_checkpoint\",\"run\":\"run\"}"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"scenario_evidence\",\"run\":\"run\",\"fork\":\"gate\",\"attempt\":1,\"branch\":\"east\",\"cause\":48,\"success\":true}"), 0, TEXT("alice"), TEXT("ineligible_evidence"));
	T.Execute(TEXT("{\"do\":\"scenario_evidence\",\"run\":\"run\",\"fork\":\"gate\",\"attempt\":1,\"branch\":\"east\",\"cause\":47,\"success\":true}"));
	TestTrue(TEXT("Timely evidence resolves"), Str(*T.Result, TEXT("state")) == TEXT("success"));
	T.Execute(TEXT("{\"do\":\"scenario_evidence\",\"run\":\"run\",\"fork\":\"gate\",\"attempt\":1,\"branch\":\"east\",\"cause\":47,\"success\":true}"), 0, TEXT("alice"), TEXT("stale_phase"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenariosCheckpointAwards, TEXT("UnrealExtendedSQLGameplay.Scenarios.CheckpointAwards"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGScenariosCheckpointAwards::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT(R"({"do":[
		{"do":"scenario_create","run":"trial"},
		{"do":"scenario_join","run":"trial","participant":"runner","roster":1},
		{"do":"scenario_ready","run":"trial","participant":"runner","roster":2},
		{"do":"scenario_start","run":"trial","roster":2},
		{"do":"scenario_fork","run":"trial","fork":"gate","branches":{"east":1,"west":2}},
		{"do":"scenario_checkpoint","run":"trial"}
	]})"));
	T.Execute(TEXT(R"({"do":[
		{"do":"scenario_evidence","run":"trial","fork":"gate","branch":"east","cause":1,"attempt":1,"success":true},
		{"do":"rule_change","key":"gold","amount":5},
		{"do":"scenario_evidence","run":"trial","fork":"gate","branch":"west","cause":2,"attempt":1,"success":false}
	]})"));
	T.Restart();
	T.Execute(TEXT(R"({"do":"scenario_checkpoint","run":"trial","resume":true,"number":1})"));
	T.Execute(TEXT(R"({"do":[
		{"do":"scenario_evidence","run":"trial","epoch":2,"fork":"gate","branch":"east","cause":3,"attempt":1,"success":true},
		{"do":"rule_change","key":"gold","amount":5}
	]})"), 0, TEXT("alice"), TEXT("stale_attempt"));
	// West remained open and can retry from the checkpoint. East still counts.
	T.Execute(TEXT(R"({"do":"scenario_evidence","run":"trial","epoch":2,"fork":"gate","branch":"west","cause":4,"attempt":1,"success":true})"));
	TestEqual(TEXT("Join resolves once"), Str(*T.Result, TEXT("state")), FString(TEXT("success")));
	T.Execute(TEXT(R"({"do":"scenario_fork","run":"trial","epoch":2,"fork":"bonus","branches":{"prize":1}})"));
	T.Execute(TEXT(R"({"do":"scenario_evidence","run":"trial","epoch":2,"fork":"bonus","branch":"prize","cause":5,"attempt":1,"success":true})"));
	T.Restart();
	T.Execute(TEXT(R"({"do":"scenario_checkpoint","run":"trial","epoch":2,"resume":true,"number":1})"));
	T.Execute(TEXT(R"({"do":"scenario_evidence","run":"trial","epoch":3,"fork":"gate","branch":"west","cause":6,"attempt":1,"success":true})"),
		0, TEXT("alice"), TEXT("stale_phase"));
	T.Execute(TEXT(R"({"do":"scenario_fork","run":"trial","epoch":3,"fork":"bonus","branches":{"prize":1}})"),
		0, TEXT("alice"), TEXT("duplicate_fork"));
	T.Execute(TEXT(R"({"do":"rule_read","key":"gold"})"));
	TestTrue(TEXT("No reward duplication"), Int(*T.Result, TEXT("value")) == 5);
	T.Execute(TEXT(R"({"do":"rule_count","event":"phase_resolved"})"));
	TestTrue(TEXT("One event per resolved fork"), Int(*T.Result, TEXT("count")) == 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGScenariosCheckpointRecovery, TEXT("UnrealExtendedSQLGameplay.Scenarios.CheckpointRecovery"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGScenariosCheckpointRecovery::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	// Nobody pays before every required provider is there.
	SQL.Send(TEXT("no_provider"), TEXT(R"({"do":[
		{"do":"rule_change","key":"tickets","amount":1},
		{"do":"scenario_create","run":"voyage","providers":{"quest":4},"admission":[{"do":"rule_change","key":"tickets","amount":-1}]},
		{"do":"scenario_join","run":"voyage","participant":"pilot","roster":1},
		{"do":"scenario_ready","run":"voyage","participant":"pilot","roster":2},
		{"do":"scenario_start","run":"voyage","roster":2}]})"), 0, TEXT("provider_unavailable"));
	SQL.Send(TEXT("initial"), TEXT(R"({"do":[
		{"do":"rule_change","key":"tickets","amount":1},
		{"do":"scenario_create","run":"voyage","version":1,"providers":{"quest":4},"regenerate":{"scenery":true},
		 "admission":[{"do":"rule_change","key":"tickets","amount":-1}]},
		{"do":"scenario_join","run":"voyage","participant":"pilot","roster":1},
		{"do":"scenario_ready","run":"voyage","participant":"pilot","roster":2},
		{"do":"scenario_start","run":"voyage","roster":2,"providers":{"quest":4}},
		{"do":"scenario_fork","run":"voyage","fork":"survey","branches":{"pier":1,"bay":2}},
		{"do":"scenario_checkpoint","run":"voyage"},
		{"do":"scenario_evidence","run":"voyage","fork":"survey","branch":"pier","cause":2,"attempt":1,"success":true},
		{"do":"scenario_evidence","run":"voyage","fork":"survey","branch":"bay","cause":3,"attempt":1,"success":false}
	]})"));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("missing"), TEXT(R"({"do":"scenario_checkpoint","run":"voyage","number":1,"resume":true})"), 0, TEXT("provider_unavailable"));
	SQL.Send(TEXT("conflict"), TEXT(R"({"do":"scenario_checkpoint","run":"voyage","number":1,"resume":true,"providers":{"quest":4},"to_version":2,"rename":{"survey":{"bay":"pier"}}})"), 0, TEXT("invalid_migration"));
	SQL.Send(TEXT("denied"), TEXT(R"({"do":"scenario_checkpoint","run":"voyage","number":1,"resume":true,"providers":{"quest":4},"regenerate":{"population":true}})"), 0, TEXT("invalid_regeneration"));
	const TCHAR* Resume = TEXT(R"({"do":"scenario_checkpoint","run":"voyage","number":1,"resume":true,"providers":{"quest":4},"to_version":2,"rename":{"survey":{"bay":"cove"}},"regenerate":{"scenery":true}})");
	const auto Saved = Parse(SQL.Send(TEXT("resume"), Resume).Output);
	const auto* Generations = Obj(*Saved, TEXT("generations"));
	TestTrue(TEXT("Only scenery regenerated"), Int(*Saved, TEXT("version")) == 2 && Generations &&
		Generations->Values.Num() == 1 && Int(*Generations, TEXT("scenery")) == 2);
	if (!SQL.Reopen()) return false;
	TestTrue(TEXT("Do not restart twice on lost answer"), SQL.Send(TEXT("resume"), Resume).bReplay);
	SQL.Send(TEXT("again"), TEXT(R"({"do":"scenario_checkpoint","run":"voyage","epoch":2,"number":1,"resume":true,"providers":{"quest":4}})"));
	SQL.Send(TEXT("before_credit"), TEXT(R"({"do":"scenario_evidence","run":"voyage","epoch":3,"fork":"survey","seal":true,"cause":1})"),
		0,TEXT("stale_boundary"));
	SQL.Send(TEXT("through_credit"), TEXT(R"({"do":"scenario_evidence","run":"voyage","epoch":3,"fork":"survey","seal":true,"cause":4})"));
	SQL.Send(TEXT("stale"), TEXT(R"({"do":"scenario_evidence","run":"voyage","epoch":2,"fork":"survey","branch":"cove","attempt":1,"success":true,"cause":4})"), 0, TEXT("stale_phase"));
	SQL.Send(TEXT("old_name"), TEXT(R"({"do":"scenario_evidence","run":"voyage","epoch":3,"fork":"survey","branch":"bay","attempt":1,"success":true,"cause":4})"), 0, TEXT("ineligible_evidence"));
	const auto Resolved = SQL.Send(TEXT("resolved"), TEXT(R"({"do":"scenario_evidence","run":"voyage","epoch":3,"fork":"survey","branch":"cove","attempt":1,"success":true,"cause":4})"));
	TestEqual(TEXT("Pier preserved and cove attempt rewound"), Str(*Parse(Resolved.Output), TEXT("state")), FString(TEXT("success")));
	const auto Ticket = SQL.Send(TEXT("tickets"), TEXT(R"({"do":"rule_read","key":"tickets"})"));
	TestEqual(TEXT("Entry cost charged once"), Int(*Parse(Ticket.Output), TEXT("value")), int64(0));
	return true;
}
#endif
