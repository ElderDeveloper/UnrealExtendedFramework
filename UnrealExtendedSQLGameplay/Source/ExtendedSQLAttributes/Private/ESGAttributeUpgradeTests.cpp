// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeUpgradeDefaultsSQL, TEXT("UnrealExtendedSQLGameplay.Attributes.UpgradeDefaultsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributeUpgradeDefaultsSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"attack\":{\"amount\":100},\"max_health\":{\"amount\":100},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\"},\"obsolete\":{\"amount\":1}}},{\"do\":\"attribute_change\",\"owner\":\"hero\",\"attribute\":\"attack\",\"amount\":15,\"op\":\"add\"},{\"do\":\"attribute_change\",\"owner\":\"hero\",\"attribute\":\"health\",\"amount\":25,\"op\":\"set\"},{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"boots\",\"parts\":[{\"attribute\":\"attack\",\"amount\":5,\"key\":\"part_0\",\"op\":\"add\"},{\"attribute\":\"obsolete\",\"amount\":3,\"key\":\"part_1\",\"op\":\"add\"}]}]}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_2"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":3,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":0}},\"rename\":{\"attack\":\"power\"},\"retire\":[\"obsolete\"]}"), 0, TEXT("stale_attribute"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":0}},\"rename\":{\"attack\":\"power\"},\"retire\":[]}"), 0, TEXT("unapproved_retirement"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":1,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":0}},\"rename\":{\"attack\":\"power\"},\"retire\":[\"obsolete\"]}"), 0, TEXT("invalid_upgrade"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":0}},\"rename\":{\"attack\":\"max_health\"},\"retire\":[\"obsolete\"]}"), 0, TEXT("rename_collision"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":3,\"maximum\":1}},\"rename\":{\"attack\":\"power\"},\"retire\":[\"obsolete\"]}"), 0, TEXT("invalid_default"));
	Step(TEXT("step_7"), TEXT("{\"do\":[{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":0}},\"rename\":{\"attack\":\"power\"},\"retire\":[\"obsolete\"]},{\"do\":\"rule_change\",\"key\":\"missing\",\"amount\":-1}]}"), 0, TEXT("insufficient"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"attack\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 120"),Num(*Out,TEXT("amount"),-999)==120 && Int(*Out,TEXT("owner_revision"))==4 && Int(*Out,TEXT("earned"))==15);
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 25"),Num(*Out,TEXT("amount"),-999)==25);
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"obsolete\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 4"),Num(*Out,TEXT("amount"),-999)==4);
	R.bPreview = true;
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":0}},\"rename\":{\"attack\":\"power\"},\"retire\":[\"obsolete\"]}"));
	TestTrue(TEXT("Private staging accepted"),!Result.bTerminal && Bool(*Out,TEXT("changed")));
	R.bPreview = false;
	if (!T.Reopen()) return false;
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 25"),Num(*Out,TEXT("amount"),-999)==25);
	Step(TEXT("publish"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":0}},\"rename\":{\"attack\":\"power\"},\"retire\":[\"obsolete\"]}"));
	TestTrue(TEXT("Silent reconstruction"),Result.Events.IsEmpty() && Int(*Out,TEXT("generation"))==1 && Int(*Out,TEXT("owner_revision"))==5);
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"power\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 140"),Num(*Out,TEXT("amount"),-999)==140 && Int(*Out,TEXT("base"))==135 && Int(*Out,TEXT("earned"))==15);
	Step(TEXT("step_14"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 72.5"),Num(*Out,TEXT("amount"),-999)==72.5 && Int(*Out,TEXT("units"))==725 && Int(*Out,TEXT("limit"))==200);
	const auto Before = Result.Output;
	Step(TEXT("step_15"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"attack\",\"owner\":\"hero\"}"), 0, TEXT("unheld"));
	Step(TEXT("step_16"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"obsolete\",\"owner\":\"hero\"}"), 0, TEXT("unheld"));
	Step(TEXT("step_17"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"sentinel\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount -1"),Num(*Out,TEXT("amount"),-999)==-1);
	Step(TEXT("step_18"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"zero\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 0"),Num(*Out,TEXT("amount"),-999)==0);
	if (!T.Reopen()) return false;
	Step(TEXT("publish"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":0}},\"rename\":{\"attack\":\"power\"},\"retire\":[\"obsolete\"]}"));
	TestTrue(TEXT("Receipt replay"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_19"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":0}},\"rename\":{\"attack\":\"power\"},\"retire\":[\"obsolete\"]}"));
	TestTrue(TEXT("Second open no change"),!Bool(*Out,TEXT("changed")) && Int(*Out,TEXT("owner_revision"))==5);
	Step(TEXT("step_20"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Same cap, balance and counters"),Before.Equals(Result.Output,ESearchCase::CaseSensitive));
	Step(TEXT("step_21"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"power\":{\"amount\":120},\"max_health\":{\"amount\":200},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\",\"minimum\":30,\"scale\":10},\"sentinel\":{\"amount\":-1,\"whole\":true},\"zero\":{\"amount\":1}},\"rename\":{\"attack\":\"power\"},\"retire\":[\"obsolete\"]}"), 0, TEXT("upgrade_conflict"));
	Step(TEXT("step_22"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"boots\",\"parts\":[]}"));
	Step(TEXT("step_23"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"power\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 135"),Num(*Out,TEXT("amount"),-999)==135);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeUpgradeProvidersSQL, TEXT("UnrealExtendedSQLGameplay.Attributes.UpgradeProvidersSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributeUpgradeProvidersSQL::RunTest(const FString& Parameters)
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
	if (!FESGContext::Register(TEXT("fixture_upgrade"),TEXT("upgrade_confirm"),[](FESGContext& C,const FJsonObject& A){ return C.Run(TEXT("attribute_change"),A); })) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_upgrade")); };
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"permit\":{\"amount\":3},\"gas\":{\"writer\":\"external\",\"provider\":\"fixture_upgrade\",\"provider_version\":1,\"amount\":20,\"revision\":4},\"signal\":{\"formula\":{\"attribute\":\"gas\",\"times\":2}}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":1,\"attributes\":{\"gas\":{\"writer\":\"external\",\"provider\":\"fixture_upgrade\",\"provider_version\":2},\"signal\":{\"formula\":{\"attribute\":\"gas\",\"times\":2}},\"permit\":{\"writer\":\"domain_owned\",\"provider\":\"fixture_upgrade\",\"amount\":1,\"provider_version\":2}},\"providers\":{},\"transfer_from\":{\"permit\":\"open\"}}"), 0, TEXT("missing_provider"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":1,\"attributes\":{\"gas\":{\"writer\":\"external\",\"provider\":\"fixture_upgrade\",\"provider_version\":2},\"signal\":{\"formula\":{\"attribute\":\"gas\",\"times\":2}},\"permit\":{\"writer\":\"domain_owned\",\"provider\":\"fixture_upgrade\",\"amount\":1,\"provider_version\":2}},\"providers\":{\"fixture_upgrade\":{\"version\":1,\"action\":\"upgrade_confirm\"}},\"transfer_from\":{\"permit\":\"open\"}}"), 0, TEXT("missing_provider"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":1,\"attributes\":{\"gas\":{\"writer\":\"external\",\"provider\":\"fixture_upgrade\",\"provider_version\":2},\"signal\":{\"formula\":{\"attribute\":\"gas\",\"times\":2}},\"permit\":{\"writer\":\"domain_owned\",\"provider\":\"fixture_upgrade\",\"amount\":1,\"provider_version\":2}},\"providers\":{\"fixture_upgrade\":{\"action\":\"upgrade_confirm\",\"version\":2}},\"transfer_from\":{}}"), 0, TEXT("writer_changed"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"signal\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 40"),Num(*Out,TEXT("amount"),-999)==40);
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":1,\"attributes\":{\"gas\":{\"writer\":\"external\",\"provider\":\"fixture_upgrade\",\"provider_version\":2},\"signal\":{\"formula\":{\"attribute\":\"gas\",\"times\":2}},\"permit\":{\"writer\":\"domain_owned\",\"provider\":\"fixture_upgrade\",\"amount\":1,\"provider_version\":2}},\"providers\":{\"fixture_upgrade\":{\"action\":\"upgrade_confirm\",\"version\":2}},\"transfer_from\":{\"permit\":\"open\"}}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"signal\",\"owner\":\"hero\"}"), 0, TEXT("provider_unavailable"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"upgrade_confirm\",\"owner\":\"hero\",\"generation\":1,\"attribute\":\"gas\",\"binding\":1,\"revision\":9,\"amount\":7,\"op\":\"set\"}"), 0, TEXT("stale_external"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_9"), TEXT("{\"do\":\"upgrade_confirm\",\"owner\":\"hero\",\"generation\":1,\"attribute\":\"gas\",\"binding\":2,\"revision\":1,\"amount\":7,\"op\":\"set\"}"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"signal\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 14"),Num(*Out,TEXT("amount"),-999)==14);
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"permit\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 3"),Num(*Out,TEXT("amount"),-999)==3);
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_change\",\"owner\":\"hero\",\"attribute\":\"permit\",\"amount\":1,\"op\":\"add\"}"), 0, TEXT("protected"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":1,\"attributes\":{\"gas\":{\"writer\":\"external\",\"provider\":\"fixture_upgrade\",\"provider_version\":2},\"signal\":{\"formula\":{\"attribute\":\"gas\",\"times\":2}},\"permit\":{\"writer\":\"domain_owned\",\"provider\":\"fixture_upgrade\",\"amount\":1,\"provider_version\":2}},\"providers\":{\"fixture_upgrade\":{\"action\":\"upgrade_confirm\",\"version\":2}},\"transfer_from\":{\"permit\":\"open\"}}"));
	TestTrue(TEXT("Reopen leaves confirmation intact"),!Bool(*Out,TEXT("changed")));
	Step(TEXT("step_14"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"gas\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 7"),Num(*Out,TEXT("amount"),-999)==7 && Int(*Out,TEXT("binding"))==2 && Int(*Out,TEXT("revision"))==1);
	FESGContext::Unregister(TEXT("fixture_upgrade"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":1,\"attributes\":{\"gas\":{\"writer\":\"external\",\"provider\":\"fixture_upgrade\",\"provider_version\":2},\"signal\":{\"formula\":{\"attribute\":\"gas\",\"times\":2}},\"permit\":{\"writer\":\"domain_owned\",\"provider\":\"fixture_upgrade\",\"amount\":1,\"provider_version\":2}},\"providers\":{\"fixture_upgrade\":{\"action\":\"upgrade_confirm\",\"version\":2}},\"transfer_from\":{\"permit\":\"open\"}}"), 0, TEXT("missing_provider"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeUpgradeQuarantineSQL, TEXT("UnrealExtendedSQLGameplay.Attributes.UpgradeQuarantineSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributeUpgradeQuarantineSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"fame\":{\"amount\":10,\"minimum\":0}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":1,\"missing\":true}"));
	TestTrue(TEXT("Set quarantined"),Bool(*Out,TEXT("quarantined")) && Int(*Out,TEXT("owner_revision"))==2);
	if (!T.Reopen()) return false;
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":1,\"missing\":true}"));
	TestTrue(TEXT("No additional change"),!Bool(*Out,TEXT("changed")));
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"fame\",\"owner\":\"hero\"}"), 0, TEXT("missing_set"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_change\",\"owner\":\"hero\",\"attribute\":\"fame\",\"amount\":1,\"op\":\"add\"}"), 0, TEXT("missing_set"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"other\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":2,\"attributes\":{\"fame\":{\"amount\":15,\"minimum\":0}}}"), 0, TEXT("wrong_set"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":1,\"attributes\":{\"fame\":{\"amount\":15,\"minimum\":0}}}"), 0, TEXT("stale_attribute"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":2,\"attributes\":{\"fame\":{\"amount\":15,\"minimum\":0}}}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"fame\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 15"),Num(*Out,TEXT("amount"),-999)==15 && Int(*Out,TEXT("generation"))==1);
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":2,\"attributes\":{\"fame\":{\"amount\":15,\"minimum\":0}}}"));
	TestTrue(TEXT("Restore once"),!Bool(*Out,TEXT("changed")) && Int(*Out,TEXT("owner_revision"))==3);
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":1,\"version\":2,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":3,\"attributes\":{},\"retire\":[\"fame\"]}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"fame\",\"owner\":\"hero\"}"), 0, TEXT("unheld"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":2,\"version\":3,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":4,\"attributes\":{\"fame\":{\"amount\":0}}}"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"fame\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 0"),Num(*Out,TEXT("amount"),-999)==0 && Int(*Out,TEXT("generation"))==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeUpgradeFameSQL, TEXT("UnrealExtendedSQLGameplay.Attributes.UpgradeFameSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributeUpgradeFameSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"attribute_add\",\"owner\":\"alice\",\"attributes\":{\"fame\":{\"amount\":12}}},{\"do\":\"attribute_add\",\"owner\":\"bob\",\"attributes\":{\"fame\":{\"amount\":20}}},{\"do\":\"attribute_add\",\"owner\":\"shop\",\"attributes\":{\"fame\":{\"amount\":15,\"minimum\":0}}},{\"do\":\"attribute_modify\",\"owner\":\"bob\",\"source\":\"coat\",\"parts\":[{\"attribute\":\"fame\",\"amount\":15,\"key\":\"part_0\",\"op\":\"add\"}]}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"fame\",\"owner\":\"bob\"}"));
	TestTrue(TEXT("Amount 35"),Num(*Out,TEXT("amount"),-999)==35);
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_fame_migrate\",\"migration\":\"fame_world\",\"version\":1,\"players\":[\"alice\",\"bob\"],\"shop\":\"shop\",\"character_import\":true}"));
	TestTrue(TEXT("Import emits no event"),Result.Events.IsEmpty());
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"fame\",\"owner\":\"shop\"}"));
	TestTrue(TEXT("Amount 15"),Num(*Out,TEXT("amount"),-999)==15);
	Step(TEXT("raise"), TEXT("{\"do\":\"attribute_fame_migrate\",\"migration\":\"fame_world\",\"version\":1,\"players\":[\"alice\",\"bob\"],\"shop\":\"shop\"}"));
	TestTrue(TEXT("Exactly one explicit migration event"),Result.Events.Num()==1 && Str(*Result.Events[0]->AsObject(),TEXT("event"))==TEXT("shop_fame_changed"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"fame\",\"owner\":\"shop\"}"));
	TestTrue(TEXT("Amount 20"),Num(*Out,TEXT("amount"),-999)==20);
	Step(TEXT("raise"), TEXT("{\"do\":\"attribute_fame_migrate\",\"migration\":\"fame_world\",\"version\":1,\"players\":[\"alice\",\"bob\"],\"shop\":\"shop\"}"));
	TestTrue(TEXT("No replay grant"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_fame_migrate\",\"migration\":\"fame_world\",\"version\":1,\"players\":[\"alice\",\"bob\"],\"shop\":\"shop\"}"));
	TestTrue(TEXT("Reopen emits nothing"),Result.Events.IsEmpty() && !Bool(*Out,TEXT("changed")));
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"fame\",\"owner\":\"shop\"}"));
	TestTrue(TEXT("Amount 20"),Num(*Out,TEXT("amount"),-999)==20);
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_fame_migrate\",\"migration\":\"second\",\"version\":1,\"players\":[\"alice\",\"bob\"],\"shop\":\"shop\"}"));
	TestTrue(TEXT("No increase emits nothing"),Result.Events.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAttributeUpgradeScalingSQL, TEXT("UnrealExtendedSQLGameplay.Attributes.UpgradeScalingSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGAttributeUpgradeScalingSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"attribute_add\",\"owner\":\"hero\",\"attributes\":{\"max_health\":{\"amount\":100},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\"}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"rift_difficulty\",\"parts\":[{\"attribute\":\"max_health\",\"amount\":1.2,\"key\":\"part_0\",\"op\":\"multiply\"}]}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 120"),Num(*Out,TEXT("amount"),-999)==120);
	Step(TEXT("step_4"), TEXT("{\"do\":\"attribute_change\",\"owner\":\"hero\",\"attribute\":\"health\",\"amount\":-90,\"op\":\"add\"}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 30"),Num(*Out,TEXT("amount"),-999)==30);
	Step(TEXT("step_6"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"enemy_link\",\"parts\":[{\"attribute\":\"max_health\",\"amount\":2,\"key\":\"part_0\",\"op\":\"multiply\"}]}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"sql_effect\",\"parts\":[{\"attribute\":\"max_health\",\"amount\":0,\"key\":\"part_0\",\"op\":\"add\"}]}"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 60"),Num(*Out,TEXT("amount"),-999)==60);
	Step(TEXT("step_9"), TEXT("{\"do\":\"attribute_sync\",\"owner\":\"hero\",\"set\":\"warrior\",\"from\":0,\"version\":1,\"schema\":1,\"fold\":2,\"generation\":1,\"owner_revision\":5,\"attributes\":{\"max_health\":{\"amount\":100},\"health\":{\"kind\":\"pool\",\"cap_id\":\"max_health\",\"when_cap_changes\":\"keep_share\"}}}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_10"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"sql_effect\",\"parts\":[]}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 60"),Num(*Out,TEXT("amount"),-999)==60 && Int(*Out,TEXT("limit"))==240);
	Step(TEXT("step_12"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"enemy_link\",\"parts\":[]}"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 30"),Num(*Out,TEXT("amount"),-999)==30 && Int(*Out,TEXT("limit"))==120);
	Step(TEXT("step_14"), TEXT("{\"do\":\"attribute_change\",\"owner\":\"hero\",\"attribute\":\"health\",\"amount\":-30,\"op\":\"add\"}"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"attribute_modify\",\"owner\":\"hero\",\"source\":\"enemy_link\",\"parts\":[{\"attribute\":\"max_health\",\"amount\":2,\"key\":\"part_0\",\"op\":\"multiply\"}]}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_16"), TEXT("{\"do\":\"attribute_amount\",\"attribute\":\"health\",\"owner\":\"hero\"}"));
	TestTrue(TEXT("Amount 0"),Num(*Out,TEXT("amount"),-999)==0 && Int(*Out,TEXT("limit"))==240);
	return true;
}
#endif
