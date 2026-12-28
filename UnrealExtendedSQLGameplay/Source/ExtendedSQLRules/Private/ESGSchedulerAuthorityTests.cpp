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
	const FString Trusted = TEXT(R"({"do":"rule_schedule","job":"trusted","duration":1,%s
		"actions":[{"do":"rule_permission","permit":"host_gate","member":"alice","verb":"enter","target":"hall","version":1,"revision":0,"allow":true,"until":1000}]})");
	SQL.Send(TEXT("forged"), *Trusted.Replace(TEXT("%s"), TEXT("\"resolved_intent\":true,")), 0, TEXT("unknown_argument_resolved_intent"));
	SQL.Send(TEXT("host_schedule"), *Trusted.Replace(TEXT("%s"), TEXT("")));
	SQL.Send(TEXT("secret"), TEXT(R"({"do":"rule_fact_define","key":"mood","revision":0,"visible":"host"})"));
	TestTrue(TEXT("Who wakes work only says when. The host has planned it with the rights of the host"), Intent(TEXT("guest_wake"), Wake, 1).bAccepted);
	SQL.Send(TEXT("enters"), TEXT(R"({"do":"rule_require","permit":"host_gate","verb":"enter","target":"hall","version":1,"revision":1})"), 1);

	const auto Greedy = Intent(TEXT("guest_grant"), *Trusted.Replace(TEXT("%s"), TEXT("")).Replace(TEXT("trusted"), TEXT("greedy")), 1);
	TestTrue(TEXT("The plan of a guest leaves no work of the host for later"), Greedy.bTerminal && !Greedy.bAccepted && Greedy.Reason == TEXT("host_only"));
	const auto Job = Intent(TEXT("guest_schedule"), TEXT(R"({"do":"rule_later","job":"delayed","duration":10,
		"actions":[{"do":"rule_change","key":"grant","amount":1},{"when":{"ask":"rule_read","owner":"wolf","key":"mood","is":0},"then":[]}],
		"if_cancelled":[{"when":{"ask":"rule_read","owner":"wolf","key":"mood","is":0},"then":[]}]})"), 1);
	TestTrue(TEXT("Admission hides plan and origin"), Job.bAccepted && Safe(*Parse(Job.Output)));
	const auto Hurry = SQL.Send(TEXT("hurry"), TEXT(R"({"do":"rule_hurry","job":"delayed","amount":1})"), 1);
	TestTrue(TEXT("Hurry hides plan and origin"), Safe(*Parse(Hurry.Output)));
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("cancel"), TEXT(R"({"do":"rule_cancel","job":"delayed"})"), 2, TEXT("unknown"), TEXT("scheduler"));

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
	SQL.Send(TEXT("due"), Wake, 10, TEXT(""), TEXT("scheduler"));
	if (!SQL.Reopen()) return false;
	const auto Inspect = Parse(SQL.Send(TEXT("inspect"), TEXT(R"({"do":"rule_line","job":"delayed"})"), 10).Output);
	TestTrue(TEXT("Refused work is held with its reason and hides its plan"), Safe(*Inspect) && Str(*Inspect, TEXT("status")) == TEXT("ready") &&
		Str(*Inspect, TEXT("reason")) == TEXT("unknown"));
	const auto Grant = SQL.Send(TEXT("read"), TEXT(R"({"do":"rule_read","key":"grant"})"), 10);
	TestEqual(TEXT("No partial grant"), Int(*Parse(Grant.Output), TEXT("value"), -1), int64(0));
	return true;
}
#endif
