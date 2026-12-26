// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorFestival, TEXT("UnrealExtendedSQLGameplay.Director.Festival"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorFestival::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"director_set_capacity\",\"bucket\":\"venue\",\"capacity\":1}"));
	T.Execute(TEXT("{\"do\":\"director_start\",\"source\":\"gate_a\",\"revision\":1}"));
	T.Execute(TEXT("{\"do\":\"director_start\",\"source\":\"gate_b\"}"));
	T.Execute(TEXT("{\"do\":\"director_reserve\",\"source\":\"gate_a\",\"revision\":1,\"entry\":\"visitor\",\"subject\":\"resident\",\"sites\":{\"square\":{\"safe\":true,\"score\":3},\"hall\":{\"safe\":true,\"score\":3}},\"costs\":{\"venue\":1}}"));
	TestEqual(TEXT("Score tie uses stable ID"), Str(*T.Result, TEXT("destination")), FString(TEXT("hall")));
	T.Execute(TEXT("{\"do\":\"director_reserve\",\"source\":\"gate_b\",\"revision\":1,\"entry\":\"loser\",\"subject\":\"resident\",\"sites\":{\"square\":{\"safe\":true,\"score\":3},\"hall\":{\"safe\":true,\"score\":3}},\"costs\":{\"venue\":1}}"), 0, TEXT("bob"), TEXT("capacity_exceeded"));
	T.Execute(TEXT("{\"do\":\"director_redirect\",\"source\":\"gate_a\",\"entry\":\"visitor\",\"generation\":1,\"delivery\":1,\"sites\":{\"square\":{\"safe\":true}}}"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"director_confirm\",\"source\":\"gate_a\",\"entry\":\"visitor\",\"generation\":1,\"delivery\":1,\"safe\":true,\"binding\":\"old\",\"destination\":\"hall\"}"), 0, TEXT("alice"), TEXT("stale_entry"));
	T.Execute(TEXT("{\"do\":\"director_confirm\",\"source\":\"gate_a\",\"entry\":\"visitor\",\"generation\":1,\"delivery\":2,\"safe\":true,\"binding\":\"new_actor\",\"destination\":\"square\"}"));
	T.Execute(TEXT("{\"do\":\"director_stop\",\"source\":\"gate_a\",\"revision\":1}"));
	T.Execute(TEXT("{\"do\":\"director_transfer\",\"source\":\"gate_a\",\"entry\":\"visitor\",\"generation\":1,\"delivery\":2,\"receiver\":\"gate_b\",\"accepted\":true,\"costs\":{\"venue\":1}}"));
	T.Execute(TEXT("{\"do\":\"director_retire\",\"source\":\"gate_a\",\"entry\":\"visitor\",\"generation\":1,\"delivery\":2,\"outcome\":\"arrived\"}"), 0, TEXT("alice"), TEXT("stale_entry"));
	T.Execute(TEXT("{\"do\":\"director_load\",\"bucket\":\"venue\"}"));
	TestTrue(TEXT("One charge through handoff"), Int(*T.Result, TEXT("used")) == 1);
	T.Execute(TEXT("{\"do\":\"director_retire\",\"source\":\"gate_b\",\"entry\":\"visitor\",\"generation\":2,\"delivery\":2,\"outcome\":\"arrived\"}"));
	T.Execute(TEXT("{\"do\":\"director_load\",\"bucket\":\"venue\"}"));
	TestTrue(TEXT("Departure releases once"), Int(*T.Result, TEXT("used")) == 0);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorTriggersAndPermits, TEXT("UnrealExtendedSQLGameplay.Director.TriggersAndPermits"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorTriggersAndPermits::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"director_start\",\"source\":\"gate_a\",\"revision\":1,\"threshold\":3}"));
	T.Execute(TEXT("{\"do\":\"director_trigger\",\"source\":\"gate_a\",\"occurrence\":\"festival\",\"amount\":7}"));
	TestTrue(TEXT("Threshold crossings"), Int(*T.Result, TEXT("attempts")) == 2 && Int(*T.Result, TEXT("fires")) == 2 && Int(*T.Result, TEXT("progress")) == 1);
	T.Execute(TEXT("{\"do\":\"director_trigger\",\"source\":\"gate_a\",\"occurrence\":\"festival\",\"amount\":7}"));
	TestTrue(TEXT("Same decision"), Int(*T.Result, TEXT("fires")) == 2);
	T.Execute(TEXT("{\"do\":\"director_set_capacity\",\"permit\":true,\"bucket\":\"lane\",\"capacity\":1}"));
	T.Execute(TEXT("{\"do\":\"director_acquire_permit\",\"permit\":\"attack\",\"holder\":\"archer\",\"costs\":{\"lane\":1},\"ttl\":50}"));
	T.Execute(TEXT("{\"do\":\"director_transfer_permit\",\"permit\":\"attack\",\"holder\":\"archer\",\"receiver\":\"arrow\",\"fence\":1}"));
	T.Execute(TEXT("{\"do\":\"director_release_permit\",\"permit\":\"attack\",\"holder\":\"archer\",\"fence\":1}"), 1, TEXT("alice"), TEXT("stale_permit"));
	T.Execute(TEXT("{\"do\":\"director_acquire_permit\",\"permit\":\"next\",\"holder\":\"archer\",\"costs\":{\"lane\":1},\"ttl\":50}"), 1, TEXT("alice"), TEXT("permit_unavailable"));
	T.Execute(TEXT("{\"do\":\"director_expire_permits\"}"), 50);
	T.Execute(TEXT("{\"do\":\"director_acquire_permit\",\"permit\":\"next\",\"holder\":\"archer\",\"costs\":{\"lane\":1},\"ttl\":50}"), 50);
	TestTrue(TEXT("New life"), Int(*T.Result, TEXT("fence")) == 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorPermitRotation, TEXT("UnrealExtendedSQLGameplay.Director.PermitRotation"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorPermitRotation::RunTest(const FString&)
{
	using namespace ESG;
	ESG::Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("limits"), TEXT(R"({"do":[
		{"do":"director_set_capacity","permit":true,"bucket":"lane","capacity":1},
		{"do":"director_set_capacity","permit":true,"bucket":"region","capacity":3,"bonuses":{"low":1,"high":2}}
	]})"));
	const TCHAR* Race = TEXT(R"({"do":"director_acquire_permit","lane":"lane","candidates":{
		"zoe":{"permit":"attack","costs":{"lane":1,"region":1},"ttl":10},
		"ada":{"permit":"attack","costs":{"lane":1,"region":1},"ttl":10}
	}})");
	TestEqual(TEXT("Stable first turn"), Str(*Parse(SQL.Send(TEXT("first"), Race).Output), TEXT("holder")), FString(TEXT("ada")));
	SQL.Send(TEXT("launch"), TEXT(R"({"do":"director_transfer_permit","permit":"attack","holder":"ada","receiver":"arrow","fence":1})"));
	SQL.Send(TEXT("old"), TEXT(R"({"do":"director_release_permit","permit":"attack","holder":"ada","fence":1})"), 1, TEXT("stale_permit"));
	SQL.Send(TEXT("busy"), Race, 9, TEXT("permit_unavailable"));
	if (!SQL.Reopen()) return false;
	const TCHAR* End = TEXT(R"({"do":"director_release_permit","permit":"attack","holder":"arrow","fence":2})");
	SQL.Send(TEXT("tie"), End, 10, TEXT("stale_permit"));
	const auto Expired = SQL.Send(TEXT("expire"), TEXT(R"({"do":"director_expire_permits"})"), 10);
	TestEqual(TEXT("Child expires exactly once"), Int(*Parse(Expired.Output), TEXT("expired")), int64(1));
	const auto Second = Parse(SQL.Send(TEXT("second"), Race, 10).Output);
	TestTrue(TEXT("Next contender gets the lane"), Str(*Second, TEXT("holder")) == TEXT("zoe") && Int(*Second, TEXT("fence")) == 3);
	SQL.Send(TEXT("end"), TEXT(R"({"do":"director_release_permit","permit":"attack","holder":"zoe","fence":3})"), 11);
	TestEqual(TEXT("Rotation wraps"), Str(*Parse(SQL.Send(TEXT("third"), Race, 11).Output), TEXT("holder")), FString(TEXT("ada")));
	SQL.Send(TEXT("old_life"), TEXT(R"({"do":"director_release_permit","permit":"attack","holder":"ada","fence":1})"), 11, TEXT("stale_permit"));
	const auto Regional = Parse(SQL.Send(TEXT("inspect"), TEXT(R"({"do":"director_load","permit":true,"bucket":"region"})"), 11).Output);
	TestTrue(TEXT("No orphan charge, only highest bonus"), Int(*Regional, TEXT("used")) == 1 && Int(*Regional, TEXT("capacity")) == 5);
	return true;
}
#endif
