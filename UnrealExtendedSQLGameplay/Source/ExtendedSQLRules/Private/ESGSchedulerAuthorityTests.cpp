// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSchedulerAuthorityTest, "UnrealExtendedSQLGameplay.Rules.Scheduler.AuthoritySQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSchedulerAuthorityTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	auto Intent = [&](const TCHAR* Key, const TCHAR* Body, int64 Now)
	{
		FESGRequest R;
		R.Request = Key;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Input = TEXT("{}");
		R.Now = Now;
		R.Resolve = [Plan=Parse(Body)](const FJsonObject&, const FJsonObject&) -> TSharedPtr<FJsonObject> { return Plan; };
		return SQL.Run(R);
	};
	auto Safe = [](const FJsonObject& Row)
	{
		return !Row.HasField(TEXT("plan")) && !Row.HasField(TEXT("resolved_intent"));
	};
	const auto Wake = TEXT(R"({"do":"rule_wake"})");
	SQL.Send(TEXT("host_schedule"), TEXT(R"({"do":"rule_schedule","job":"trusted","duration":1,"resolved_intent":true,
		"actions":[{"do":"rule_permission","permit":"host_gate","member":"alice","verb":"enter","target":"hall","version":1,"revision":0,"allow":true,"until":1000}]})"));
	const auto Denied = Intent(TEXT("guest_wake"), Wake, 1);
	TestTrue(TEXT("Guest wake cannot exercise host authority"), Denied.bTerminal && !Denied.bAccepted && Denied.Reason == TEXT("permission_denied"));
	SQL.Send(TEXT("host_wake"), Wake, 1);

	const auto Job = Intent(TEXT("guest_schedule"), TEXT(R"({"do":"rule_later","job":"delayed","duration":10,"resolved_intent":false,
		"actions":[{"do":"rule_change","key":"grant","amount":1},
			{"do":"rule_permission","permit":"gate","member":"alice","verb":"enter","target":"hall","version":1,"revision":0,"allow":true,"until":1000}],
		"if_cancelled":[{"do":"rule_permission","permit":"gate","member":"alice","verb":"enter","target":"hall","version":1,"revision":0,"allow":true,"until":1000}]})"), 1);
	TestTrue(TEXT("Admission hides plan and origin"), Job.bAccepted && Safe(*Parse(Job.Output)));
	const auto Hurry = SQL.Send(TEXT("hurry"), TEXT(R"({"do":"rule_hurry","job":"delayed","amount":1})"), 1);
	TestTrue(TEXT("Hurry hides plan and origin"), Safe(*Parse(Hurry.Output)));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("cancel"), TEXT(R"({"do":"rule_cancel","job":"delayed"})"), 2, TEXT("permission_denied"), TEXT("scheduler"));

	if (!OwnerOf(TEXT("simulation_read")).IsEmpty())
	{
		SQL.Send(TEXT("worker"), TEXT(R"({"do":"simulation_register","agent":"porter","home":"private_home"})"), 2);
		const auto Blocked = Intent(TEXT("schedule_check"), TEXT(R"({"do":"rule_schedule","job":"check","duration":1,
			"ready_when":{"ask":"simulation_read","agent":"porter","field":"home","is":"private_home"},
			"actions":[{"do":"rule_change","key":"grant","amount":1}]})"), 2);
		TestTrue(TEXT("Schedule readiness check"), Blocked.bAccepted);
		if (!SQL.Reopen()) return false;
		const auto Ready = SQL.Send(TEXT("check_wake"), Wake, 3, TEXT(""), TEXT("scheduler"));
		TestTrue(TEXT("Host wake keeps guest visibility"), Ready.Events.Num() == 1 &&
			Str(*Ready.Events[0]->AsObject(), TEXT("reason")) == TEXT("unknown") && Safe(*Ready.Events[0]->AsObject()));
		SQL.Send(TEXT("collect"), TEXT(R"({"do":"rule_collect","job":"check"})"), 4, TEXT("not_ready"));
	}
	SQL.Send(TEXT("due"), Wake, 10, TEXT("permission_denied"), TEXT("scheduler"));
	if (!SQL.Reopen()) return false;
	const auto Inspect = Parse(SQL.Send(TEXT("inspect"), TEXT(R"({"do":"rule_line","job":"delayed"})"), 10).Output);
	TestTrue(TEXT("Failed wake retains a running job and hides its plan"), Safe(*Inspect) && Str(*Inspect, TEXT("status")) == TEXT("running"));
	const auto Grant = SQL.Send(TEXT("read"), TEXT(R"({"do":"rule_read","key":"grant"})"), 10);
	TestEqual(TEXT("No partial grant"), Int(*Parse(Grant.Output), TEXT("value"), -1), int64(0));
	return true;
}
#endif
