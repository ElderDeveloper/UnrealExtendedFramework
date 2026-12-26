// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSchedulerLanes, TEXT("UnrealExtendedSQLGameplay.Rules.Scheduler.Lanes"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGSchedulerLanes::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"rule_schedule\",\"job\":\"first\",\"line\":\"station\",\"duration\":10,\"actions\":[{\"do\":\"rule_change\",\"key\":\"first\",\"amount\":1}],\"lanes\":2,\"capacity\":3,\"claim\":true,\"ready_when\":{\"ask\":\"rule_read\",\"key\":\"room\",\"at_least\":1}}"));
	T.Execute(TEXT("{\"do\":\"rule_schedule\",\"job\":\"second\",\"line\":\"station\",\"duration\":10,\"actions\":[{\"do\":\"rule_change\",\"key\":\"second\",\"amount\":1}]}"));
	T.Execute(TEXT("{\"do\":\"rule_schedule\",\"job\":\"third\",\"line\":\"station\",\"duration\":5,\"actions\":[{\"do\":\"rule_change\",\"key\":\"third\",\"amount\":1}]}"));
	T.Execute(TEXT("{\"do\":\"rule_schedule\",\"job\":\"fourth\",\"line\":\"station\",\"duration\":7,\"actions\":[{\"do\":\"rule_change\",\"key\":\"fourth\",\"amount\":1}]}"), 0, TEXT("alice"), TEXT("line_full"));
	T.Execute(TEXT("{\"do\":\"rule_pause\",\"line\":\"station\"}"), 4);
	T.Execute(TEXT("{\"do\":\"rule_resume\",\"line\":\"station\"}"), 7);
	T.Execute(TEXT("{\"do\":\"rule_wake\"}"), 18);
	T.Execute(TEXT("{\"do\":\"rule_line\",\"job\":\"first\"}"), 18);
	TestTrue(TEXT("First completion held as a claim at 13"), Int(*T.Result, TEXT("due")) == 13 && Str(*T.Result, TEXT("status")) == TEXT("claim"));
	T.Execute(TEXT("{\"do\":\"rule_line\",\"job\":\"third\"}"), 18);
	TestTrue(TEXT("Release at logical boundary"), Int(*T.Result, TEXT("due")) == 18);
	T.Restart();
	T.Execute(TEXT("{\"do\":\"rule_wake\"}"), 18);
	T.Execute(TEXT("{\"do\":\"rule_read\",\"key\":\"second\"}"), 18);
	TestTrue(TEXT("Second delivered"), Int(*T.Result, TEXT("value")) == 1);
	T.Execute(TEXT("{\"do\":\"rule_schedule\",\"job\":\"fourth\",\"line\":\"station\",\"duration\":7,\"actions\":[{\"do\":\"rule_change\",\"key\":\"fourth\",\"amount\":1}]}"), 18);
	T.Execute(TEXT("{\"do\":\"rule_line\",\"job\":\"fourth\"}"), 18);
	TestTrue(TEXT("New job receives no past work"), Int(*T.Result, TEXT("due")) == 25);
	T.Execute(TEXT("{\"do\":\"rule_wake\"}"), 18);
	T.Execute(TEXT("{\"do\":\"rule_read\",\"key\":\"third\"}"), 18);
	TestTrue(TEXT("Waiting job delivered"), Int(*T.Result, TEXT("value")) == 1);
	T.Execute(TEXT("{\"do\":\"rule_collect\",\"job\":\"first\"}"), 18, TEXT("alice"), TEXT("not_ready"));
	T.Execute(TEXT("{\"do\":\"rule_change\",\"key\":\"room\",\"amount\":1}"), 18);
	T.Execute(TEXT("{\"do\":\"rule_collect\",\"job\":\"first\"}"), 18);
	T.Execute(TEXT("{\"do\":\"rule_collect\",\"job\":\"first\"}"), 18, TEXT("alice"), TEXT("missing_job"));
	T.Execute(TEXT("{\"do\":\"rule_read\",\"key\":\"first\"}"), 18);
	TestTrue(TEXT("Collected once"), Int(*T.Result, TEXT("value")) == 1);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSchedulerRecovery, TEXT("UnrealExtendedSQLGameplay.Rules.Scheduler.Recovery"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGSchedulerRecovery::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"rule_later\",\"job\":\"guarded\",\"duration\":4,\"retry_after\":2,\"retries\":1,\"ready_when\":{\"ask\":\"rule_read\",\"key\":\"ready\",\"at_least\":1},\"actions\":[{\"do\":\"rule_change\",\"key\":\"reward\",\"amount\":1}]}"));
	T.Execute(TEXT("{\"do\":\"rule_wake\",\"limit\":2}"), 6);
	T.Execute(TEXT("{\"do\":\"rule_line\",\"job\":\"guarded\"}"), 6);
	TestTrue(TEXT("Retry cap reached"), Str(*T.Result, TEXT("status")) == TEXT("ready") && Int(*T.Result, TEXT("retries")) == 1);
	T.Execute(TEXT("{\"do\":\"rule_cancel\",\"job\":\"guarded\"}"), 6, TEXT("alice"), TEXT("already_earned"));
	T.Execute(TEXT("{\"do\":\"rule_schedule\",\"job\":\"paid\",\"duration\":8,\"actions\":[{\"do\":\"rule_change\",\"key\":\"payout\",\"amount\":1}],\"if_cancelled\":[{\"do\":\"rule_change\",\"key\":\"refund\",\"amount\":1}]}"), 6);
	T.Execute(TEXT("{\"do\":\"rule_hurry\",\"job\":\"paid\",\"amount\":4,\"price\":[{\"do\":\"rule_change\",\"key\":\"coin\",\"amount\":-1}]}"), 7, TEXT("alice"), TEXT("insufficient"));
	T.Execute(TEXT("{\"do\":\"rule_cancel\",\"job\":\"paid\"}"), 8);
	T.Execute(TEXT("{\"do\":\"rule_read\",\"key\":\"refund\"}"), 8);
	TestTrue(TEXT("Original refund"), Int(*T.Result, TEXT("value")) == 1);
	T.Execute(TEXT("{\"do\":\"rule_schedule\",\"job\":\"paid\",\"generation\":2,\"duration\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"payout\",\"amount\":1}]}"), 8);
	T.Execute(TEXT("{\"do\":\"rule_cancel\",\"job\":\"paid\",\"generation\":2}"), 9);
	T.Execute(TEXT("{\"do\":\"rule_read\",\"key\":\"payout\"}"), 9);
	TestTrue(TEXT("Completion wins equality"), Int(*T.Result, TEXT("value")) == 1);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSchedulerCalendar, TEXT("UnrealExtendedSQLGameplay.Rules.Scheduler.Calendar"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGSchedulerCalendar::RunTest(const FString& Parameters)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT("{\"do\":\"rule_calendar\",\"clock\":\"days\",\"to\":0,\"period\":10}"));
	T.Execute(TEXT("{\"do\":\"rule_schedule\",\"clock\":\"days\",\"job\":\"wage\",\"duration\":5,\"units\":3,\"interval\":5,\"actions\":[{\"do\":\"rule_change\",\"key\":\"money\",\"amount\":1}]}"));
	T.Execute(TEXT("{\"do\":\"rule_calendar\",\"clock\":\"days\",\"to\":15,\"revision\":1,\"limit\":2}"));
	TestTrue(TEXT("Resume pending rollover"), Int(*T.Result, TEXT("cursor")) == 10 && Bool(*T.Result, TEXT("more")));
	T.Execute(TEXT("{\"do\":\"rule_calendar\",\"clock\":\"days\",\"to\":17,\"revision\":2}"), 0, TEXT("alice"), TEXT("advance_in_progress"));
	T.Restart();
	T.Execute(TEXT("{\"do\":\"rule_calendar\",\"clock\":\"days\",\"to\":15,\"revision\":2,\"limit\":2}"));
	TestTrue(TEXT("Rollover after final income"), Int(*T.Result, TEXT("day")) == 1 && Int(*T.Result, TEXT("cursor")) == 15 && !Bool(*T.Result, TEXT("more")));
	T.Execute(TEXT("{\"do\":\"rule_read\",\"key\":\"money\"}"));
	TestTrue(TEXT("Three earned units"), Int(*T.Result, TEXT("value")) == 3);
	T.Execute(TEXT("{\"do\":\"rule_calendar\",\"clock\":\"offline\",\"sample\":100,\"cap\":8}"));
	T.Execute(TEXT("{\"do\":\"rule_calendar\",\"clock\":\"offline\",\"revision\":1,\"sample\":90}"));
	T.Execute(TEXT("{\"do\":\"rule_calendar\",\"clock\":\"offline\",\"revision\":2,\"sample\":110}"));
	TestTrue(TEXT("No duplicate offline pay"), Int(*T.Result, TEXT("cursor")) == 8 && Int(*T.Result, TEXT("waived")) == 2);
	return true;
}
#endif
