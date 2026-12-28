// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsSharedClaimsSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.SharedClaimsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsSharedClaimsSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"interaction_resource\",\"resource\":\"workshop\",\"capacity\":2},{\"do\":\"interaction_resource\",\"resource\":\"single\",\"capacity\":2,\"holder_cap\":1},{\"do\":\"interaction_register\",\"state\":\"ready\",\"object\":\"desk\",\"verbs\":{\"use\":{\"state\":\"ready\",\"parallel\":true,\"ttl\":20,\"max_ttl\":40,\"hold\":5,\"grace\":5,\"costs\":{\"workshop\":1},\"reserve\":[{\"do\":\"rule_change\",\"key\":\"pass\",\"amount\":-1}],\"refund\":[{\"do\":\"rule_change\",\"key\":\"pass\",\"amount\":1}],\"actions\":[{\"do\":\"rule_change\",\"key\":\"credit\",\"amount\":1}]}}},{\"do\":\"interaction_register\",\"state\":\"ready\",\"object\":\"clean\",\"verbs\":{\"use\":{\"state\":\"ready\",\"exclusive\":true,\"costs\":{\"workshop\":1}}}},{\"do\":\"interaction_register\",\"state\":\"ready\",\"object\":\"cap\",\"verbs\":{\"use\":{\"state\":\"ready\",\"parallel\":true,\"costs\":{\"single\":1}}}},{\"do\":\"rule_fact\",\"key\":\"pass\",\"value\":4}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"rule_fact\",\"key\":\"pass\",\"value\":3}"), 0, TEXT(""), TEXT("bob"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"first\",\"object\":\"desk\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"second\",\"object\":\"desk\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 0, TEXT(""), TEXT("bob"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"block\",\"object\":\"clean\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 1, TEXT("resource_busy"), TEXT("alice"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"interaction_renew\",\"attempt\":\"first\",\"fence\":1,\"verified\":true,\"ttl\":25,\"sequence\":1}"), 1, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("expiry = 26"),Int(*Out,TEXT("expiry"),-1)==26);
	Step(TEXT("step_7"), TEXT("{\"do\":\"interaction_renew\",\"attempt\":\"first\",\"fence\":1,\"verified\":true,\"ttl\":25,\"sequence\":1}"), 2, TEXT("stale_renewal"), TEXT("alice"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"interaction_disconnect\",\"attempt\":\"first\",\"fence\":1}"), 2, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("Expected paused"),Str(*Out,TEXT("status"))==TEXT("paused"));
	TestTrue(TEXT("resume_by = 7"),Int(*Out,TEXT("resume_by"),-1)==7);
	if (!T.Reopen()) return false;
	Step(TEXT("step_9"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":1,\"verified\":true}"), 4, TEXT("stale_claim"), TEXT("alice"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"interaction_resume\",\"attempt\":\"first\",\"fence\":1,\"verified\":true}"), 4, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("fence = 3"),Int(*Out,TEXT("fence"),-1)==3);
	TestTrue(TEXT("ready = 7"),Int(*Out,TEXT("ready"),-1)==7);
	Step(TEXT("step_11"), TEXT("{\"do\":\"interaction_cancel\",\"attempt\":\"first\",\"fence\":1}"), 5, TEXT("stale_claim"), TEXT("alice"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":3,\"verified\":true}"), 6, TEXT("hold_incomplete"), TEXT("alice"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":3,\"verified\":true}"), 7, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("Expected committed"),Str(*Out,TEXT("status"))==TEXT("committed"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"second\",\"fence\":2,\"verified\":true}"), 7, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Expected committed"),Str(*Out,TEXT("status"))==TEXT("committed"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"all\",\"object\":\"clean\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 8, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("fence = 4"),Int(*Out,TEXT("fence"),-1)==4);
	Step(TEXT("step_16"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"blocked\",\"object\":\"desk\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 9, TEXT("resource_busy"), TEXT("alice"));
	Step(TEXT("step_17"), TEXT("{\"do\":\"interaction_cancel\",\"attempt\":\"all\",\"fence\":4}"), 10, TEXT(""), TEXT("alice"));
	Step(TEXT("step_18"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"paused\",\"object\":\"desk\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 11, TEXT(""), TEXT("alice"));
	Step(TEXT("step_19"), TEXT("{\"do\":\"interaction_disconnect\",\"attempt\":\"paused\",\"fence\":5}"), 12, TEXT(""), TEXT("alice"));
	Step(TEXT("step_20"), TEXT("{\"do\":\"interaction_resume\",\"attempt\":\"paused\",\"fence\":5,\"verified\":true}"), 17, TEXT("stale_claim"), TEXT("alice"));
	Step(TEXT("step_21"), TEXT("{\"do\":\"interaction_expire\",\"attempt\":\"paused\",\"fence\":5}"), 17, TEXT(""), TEXT("scheduler"));
	TestTrue(TEXT("Expected expired"),Str(*Out,TEXT("status"))==TEXT("expired"));
	Step(TEXT("step_22"), TEXT("{\"do\":\"rule_read\",\"key\":\"pass\"}"), 17, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("value = 3"),Int(*Out,TEXT("value"),-1)==3);
	Step(TEXT("step_23"), TEXT("{\"do\":\"rule_read\",\"key\":\"pass\"}"), 17, TEXT(""), TEXT("scheduler"));
	TestTrue(TEXT("value = 0"),Int(*Out,TEXT("value"),-1)==0);
	Step(TEXT("step_24"), TEXT("{\"do\":\"interaction_expire\",\"attempt\":\"paused\",\"fence\":5}"), 17, TEXT("stale_claim"), TEXT("scheduler"));
	Step(TEXT("step_25"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"seat_a\",\"object\":\"cap\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 18, TEXT(""), TEXT("alice"));
	Step(TEXT("step_26"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"seat_b\",\"object\":\"cap\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 18, TEXT("holder_limit"), TEXT("alice"));
	Step(TEXT("step_27"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"seat_b\",\"object\":\"cap\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 18, TEXT(""), TEXT("bob"));
	Step(TEXT("step_28"), TEXT("{\"do\":\"interaction_resource\",\"resource\":\"single\",\"capacity\":1}"), 18, TEXT("bad_resource"), TEXT("alice"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsGuestViewsSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.GuestViewsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsGuestViewsSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"interaction_register\",\"state\":\"ready\",\"object\":\"desk\",\"verbs\":{\"hidden\":{\"state\":\"ready\",\"hidden\":true,\"priority\":100,\"prompt\":\"secret_code\"},\"edit\":{\"state\":\"ready\",\"role\":\"editor\",\"part\":\"handle\",\"slot\":\"main\",\"quote\":\"private_cost\",\"prompt\":\"edit_title\",\"cue\":\"opened\",\"session_ttl\":100,\"session_actions\":{\"save\":[{\"do\":\"rule_change\",\"key\":\"saves\",\"amount\":1}]}},\"watch\":{\"state\":\"ready\",\"role\":\"observer\",\"disabled\":true,\"block\":true,\"reason\":\"wait\"}},\"audience\":{\"alice\":\"editor\",\"bob\":\"observer\"},\"offer_ttl\":10}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"interaction_read\",\"object\":\"desk\"}"), 0, TEXT("unknown_object"), TEXT("mallory"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"interaction_offers\",\"object\":\"desk\",\"part\":\"handle\",\"slot\":\"main\"}"), 0, TEXT("unknown_object"), TEXT("mallory"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"interaction_offers\",\"object\":\"desk\",\"part\":\"handle\",\"slot\":\"main\"}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Only approved disabled reason"),Obj(*Out,TEXT("tap")) && Str(*Obj(*Out,TEXT("tap")),TEXT("reason"))==TEXT("wait") && !Result.Output.Contains(TEXT("private_cost")));
	Step(TEXT("step_5"), TEXT("{\"do\":\"interaction_offers\",\"object\":\"desk\",\"part\":\"handle\",\"slot\":\"main\"}"));
	if (!TestTrue(TEXT("Prompt excludes hidden data"),Obj(*Out,TEXT("tap")) && Str(*Obj(*Out,TEXT("tap")),TEXT("prompt"))==TEXT("edit_title") && !Result.Output.Contains(TEXT("secret_code")) && !Result.Output.Contains(TEXT("private_cost")))) return false;
	const FString Initial = Str(*Obj(*Out,TEXT("tap")),TEXT("offer"));
	auto Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("object"),TEXT("desk"));
	Input->SetStringField(TEXT("verb"),TEXT("edit"));
	Input->SetStringField(TEXT("do"),TEXT("interaction_begin"));
	Input->SetStringField(TEXT("part"),TEXT("handle"));
	Input->SetStringField(TEXT("slot"),TEXT("main"));
	Input->SetStringField(TEXT("quote"),TEXT("private_cost"));
	Input->SetStringField(TEXT("attempt"),TEXT("first"));
	Input->SetNumberField(TEXT("generation"),1);
	Input->SetNumberField(TEXT("revision"),1);
	Input->SetNumberField(TEXT("binding"),1);
	Input->SetBoolField(TEXT("verified"),true);
	Input->SetStringField(TEXT("offer"),Initial);
	Step(TEXT("other_role"),*Json(*Input),0,TEXT("verb_unavailable"),TEXT("bob"));
	Step(TEXT("start"),*Json(*Input));
	Step(TEXT("step_6"), TEXT("{\"do\":\"interaction_access\",\"object\":\"desk\",\"viewer\":\"alice\",\"generation\":1,\"revision\":1,\"access_revision\":1}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"interaction_read\",\"object\":\"desk\"}"), 0, TEXT("unknown_object"), TEXT("alice"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"interaction_outcome\",\"attempt\":\"first\"}"), 0, TEXT("unknown_attempt"), TEXT("alice"));
	// The use ended together with the right to it.
	Step(TEXT("step_9"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":1,\"verified\":true,\"part\":\"handle\",\"slot\":\"main\",\"quote\":\"private_cost\"}"), 0, TEXT("stale_claim"), TEXT("alice"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"interaction_access\",\"object\":\"desk\",\"viewer\":\"alice\",\"generation\":1,\"revision\":1,\"access_revision\":2,\"role\":\"editor\"}"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"interaction_cancel\",\"attempt\":\"first\",\"fence\":1}"), 0, TEXT("stale_claim"));
	Input->SetStringField(TEXT("attempt"),TEXT("edit"));
	Step(TEXT("stale"),*Json(*Input),0,TEXT("stale_offer"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"interaction_offers\",\"object\":\"desk\",\"part\":\"handle\",\"slot\":\"main\"}"));
	if (!Obj(*Out,TEXT("tap"))) return false;
	Input->SetStringField(TEXT("offer"),Str(*Obj(*Out,TEXT("tap")),TEXT("offer")));
	Step(TEXT("expired"),*Json(*Input),10,TEXT("stale_offer"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"interaction_offers\",\"object\":\"desk\",\"part\":\"handle\",\"slot\":\"main\"}"), 10, TEXT(""), TEXT("alice"));
	if (!Obj(*Out,TEXT("tap"))) return false;
	Input->SetStringField(TEXT("offer"),Str(*Obj(*Out,TEXT("tap")),TEXT("offer")));
	Step(TEXT("fresh"),*Json(*Input),10);
	Step(TEXT("step_14"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"edit\",\"fence\":2,\"verified\":true,\"part\":\"handle\",\"slot\":\"main\",\"quote\":\"private_cost\"}"), 10, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("Expected session"),Str(*Out,TEXT("status"))==TEXT("session"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"interaction_session\",\"attempt\":\"edit\",\"fence\":3,\"sequence\":1,\"action\":\"save\",\"verified\":true,\"part\":\"handle\",\"slot\":\"main\",\"quote\":\"private_cost\"}"), 11, TEXT(""), TEXT("alice"));
	Step(TEXT("step_16"), TEXT("{\"do\":\"interaction_session\",\"attempt\":\"edit\",\"fence\":3,\"sequence\":1,\"action\":\"save\",\"verified\":true,\"part\":\"handle\",\"slot\":\"main\",\"quote\":\"private_cost\"}"), 11, TEXT("invalid_followup"), TEXT("alice"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_17"), TEXT("{\"do\":\"interaction_read\",\"object\":\"desk\"}"), 12, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Late observer sees one approved cue"),Str(*Out,TEXT("cue"))==TEXT("opened") && Int(*Out,TEXT("cue_sequence"))==1 && !Out->HasField(TEXT("audience")) && !Out->HasField(TEXT("verbs")) && !Out->HasField(TEXT("usage")));
	Step(TEXT("step_18"), TEXT("{\"do\":\"interaction_outcome\",\"attempt\":\"edit\"}"), 12, TEXT("unknown_attempt"), TEXT("bob"));
	Step(TEXT("step_19"), TEXT("{\"do\":\"interaction_access\",\"object\":\"desk\",\"viewer\":\"alice\",\"generation\":1,\"revision\":2,\"access_revision\":3}"), 12, TEXT(""), TEXT("alice"));
	Step(TEXT("step_20"), TEXT("{\"do\":\"interaction_session\",\"attempt\":\"edit\",\"fence\":3,\"sequence\":2,\"action\":\"save\",\"verified\":true,\"part\":\"handle\",\"slot\":\"main\",\"quote\":\"private_cost\"}"), 13, TEXT("stale_session"), TEXT("alice"));
	Step(TEXT("step_21"), TEXT("{\"do\":\"interaction_outcome\",\"attempt\":\"edit\"}"), 13, TEXT("unknown_attempt"), TEXT("alice"));
	Step(TEXT("step_22"), TEXT("{\"do\":\"interaction_session\",\"attempt\":\"edit\",\"fence\":3,\"close\":true}"), 13, TEXT("stale_session"), TEXT("alice"));
	Step(TEXT("step_23"), TEXT("{\"do\":\"interaction_rebind\",\"object\":\"desk\",\"generation\":1,\"binding\":1,\"revision\":2}"), 14, TEXT(""), TEXT("alice"));
	Step(TEXT("step_24"), TEXT("{\"do\":\"interaction_read\",\"object\":\"desk\"}"), 14, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Replacement has no stale cue"),Int(*Out,TEXT("binding"))==2 && !Out->HasField(TEXT("cue")));
	Step(TEXT("step_25"), TEXT("{\"do\":\"rule_read\",\"key\":\"saves\"}"), 14, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("value = 1"),Int(*Out,TEXT("value"),-1)==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsAtomicSettlementSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.AtomicSettlementSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsAtomicSettlementSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"rule_fact\",\"key\":\"tickets\",\"value\":3},{\"do\":\"interaction_register\",\"state\":\"ready\",\"object\":\"desk\",\"verbs\":{\"use\":{\"state\":\"ready\",\"seed\":117,\"chance\":1,\"parallel\":true,\"quota\":1,\"period\":50,\"cooldown\":10,\"reserve\":[{\"do\":\"rule_change\",\"key\":\"tickets\",\"amount\":-1}],\"refund\":[{\"do\":\"rule_change\",\"key\":\"tickets\",\"amount\":1}],\"actions\":[{\"do\":\"rule_change\",\"key\":\"coins\",\"amount\":-1},{\"do\":\"rule_change\",\"key\":\"badges\",\"amount\":1},{\"do\":\"rule_change\",\"key\":\"space\",\"amount\":-1}]}}}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"first\",\"object\":\"desk\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":1,\"verified\":true}"), 0, TEXT("insufficient"), TEXT("alice"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"rule_fact\",\"key\":\"coins\",\"value\":3}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":1,\"verified\":true}"), 0, TEXT("insufficient"), TEXT("alice"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"rule_read\",\"key\":\"coins\"}"));
	TestTrue(TEXT("value = 3"),Int(*Out,TEXT("value"),-1)==3);
	Step(TEXT("step_7"), TEXT("{\"do\":\"rule_read\",\"key\":\"badges\"}"));
	TestTrue(TEXT("value = 0"),Int(*Out,TEXT("value"),-1)==0);
	Step(TEXT("step_8"), TEXT("{\"do\":\"rule_count\",\"event\":\"claim_released\"}"));
	TestTrue(TEXT("count = 0"),Int(*Out,TEXT("count"),-1)==0);
	if (!T.Reopen()) return false;
	Step(TEXT("step_9"), TEXT("{\"do\":\"interaction_outcome\",\"attempt\":\"first\"}"));
	TestTrue(TEXT("Expected open"),Str(*Out,TEXT("status"))==TEXT("open"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"rule_fact\",\"key\":\"space\",\"value\":2}"));
	Step(TEXT("finish"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":1,\"verified\":true}"), 0, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("Expected committed"),Str(*Out,TEXT("status"))==TEXT("committed"));
	if (!T.Reopen()) return false;
	Step(TEXT("finish"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":1,\"verified\":true}"), 1, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("Receipt replay suppressed all events"),Result.bReplay && Result.Events.IsEmpty());
	Step(TEXT("finish"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":99,\"verified\":true}"), 1, TEXT("request_conflict"), TEXT("alice"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":1,\"verified\":true}"), 1, TEXT("stale_claim"), TEXT("alice"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"again\",\"object\":\"desk\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 1, TEXT("cooldown"), TEXT("alice"));
	Step(TEXT("step_13"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"again\",\"object\":\"desk\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 10, TEXT("quota_exhausted"), TEXT("alice"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"rule_read\",\"key\":\"coins\"}"), 10, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("value = 2"),Int(*Out,TEXT("value"),-1)==2);
	Step(TEXT("step_15"), TEXT("{\"do\":\"rule_read\",\"key\":\"tickets\"}"), 10, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("value = 2"),Int(*Out,TEXT("value"),-1)==2);
	Step(TEXT("step_16"), TEXT("{\"do\":\"rule_read\",\"key\":\"badges\"}"), 10, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("value = 1"),Int(*Out,TEXT("value"),-1)==1);
	Step(TEXT("step_17"), TEXT("{\"do\":\"rule_count\",\"event\":\"object_used\"}"), 10, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("count = 1"),Int(*Out,TEXT("count"),-1)==1);
	Step(TEXT("step_18"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"again\",\"object\":\"desk\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"), 50, TEXT(""), TEXT("alice"));
	Step(TEXT("step_19"), TEXT("{\"do\":\"interaction_cancel\",\"attempt\":\"again\",\"fence\":2}"), 50, TEXT(""), TEXT("alice"));
	Step(TEXT("step_20"), TEXT("{\"do\":\"rule_read\",\"key\":\"tickets\"}"), 50, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("value = 2"),Int(*Out,TEXT("value"),-1)==2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsAdmissionSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.AdmissionSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsAdmissionSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"interaction_register\",\"state\":\"ready\",\"object\":\"desk\",\"verbs\":{\"use\":{\"state\":\"ready\",\"handoff\":{\"destination\":\"arena\",\"ttl\":15,\"actions\":[{\"do\":\"rule_change\",\"key\":\"coins\",\"amount\":-1},{\"do\":\"rule_change\",\"key\":\"admissions\",\"amount\":1},{\"do\":\"rule_change\",\"key\":\"space\",\"amount\":-1}]}}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"rule_fact\",\"key\":\"coins\",\"value\":4}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"first\",\"object\":\"desk\",\"verb\":\"use\",\"generation\":1,\"revision\":1,\"binding\":1,\"verified\":true}"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"interaction_commit\",\"attempt\":\"first\",\"fence\":1,\"verified\":true}"));
	TestTrue(TEXT("Expected handoff"),Str(*Out,TEXT("status"))==TEXT("handoff"));
	TestTrue(TEXT("fence = 2"),Int(*Out,TEXT("fence"),-1)==2);
	Step(TEXT("step_5"), TEXT("{\"do\":\"interaction_admit\",\"attempt\":\"first\",\"fence\":2,\"destination\":\"arena\",\"verified\":true}"), 0, TEXT("insufficient"), TEXT("alice"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"rule_read\",\"key\":\"coins\"}"));
	TestTrue(TEXT("value = 4"),Int(*Out,TEXT("value"),-1)==4);
	Step(TEXT("step_7"), TEXT("{\"do\":\"rule_read\",\"key\":\"admissions\"}"));
	TestTrue(TEXT("value = 0"),Int(*Out,TEXT("value"),-1)==0);
	Step(TEXT("step_8"), TEXT("{\"do\":\"rule_fact\",\"key\":\"space\",\"value\":2}"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"interaction_admit\",\"attempt\":\"first\",\"fence\":2,\"destination\":\"arena\",\"verified\":true}"), 1, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("Expected admitted"),Str(*Out,TEXT("status"))==TEXT("admitted"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_10"), TEXT("{\"do\":\"interaction_admit\",\"attempt\":\"first\",\"fence\":2,\"destination\":\"arena\",\"verified\":true}"), 16, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("Expected admitted"),Str(*Out,TEXT("status"))==TEXT("admitted"));
	TestTrue(TEXT("Fresh request recovers lost acknowledgement"),Result.Events.IsEmpty() && !Result.bReplay);
	Step(TEXT("step_11"), TEXT("{\"do\":\"interaction_admit\",\"attempt\":\"first\",\"fence\":2,\"destination\":\"other\",\"verified\":true}"), 16, TEXT("stale_claim"), TEXT("alice"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"rule_read\",\"key\":\"coins\"}"), 16, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("value = 3"),Int(*Out,TEXT("value"),-1)==3);
	Step(TEXT("step_13"), TEXT("{\"do\":\"rule_read\",\"key\":\"admissions\"}"), 16, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("value = 1"),Int(*Out,TEXT("value"),-1)==1);
	Step(TEXT("step_14"), TEXT("{\"do\":\"rule_count\",\"event\":\"interaction_admitted\"}"), 16, TEXT(""), TEXT("alice"));
	TestTrue(TEXT("count = 1"),Int(*Out,TEXT("count"),-1)==1);
	return true;
}
#endif
