// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationVisibility, TEXT("UnrealExtendedSQLGameplay.Simulation.QuestionVisibility"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGSimulationVisibility::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	SQL.Send(TEXT("worker"),TEXT(R"({"do":[
		{"do":"simulation_register","agent":"porter","home":"private_home","skill":90},
		{"do":"simulation_assign_duty","agent":"porter","generation":1,"token":1,"duty":"haul","duration":100},
		{"do":"rule_define","name":"custom_at_work","version":1,"params":{"worker":"id"},
		 "condition":{"ask":"simulation_read","agent":"$worker","field":"generation","is":1}},
		{"do":"rule_fact","key":"skill","value":100}]})"));
	auto ViaIntent = [&](const TCHAR* Request, const TCHAR* Body, const TCHAR* Expected)
	{
		FESGRequest R;
		R.Request = Request;
		R.Scope = TEXT("test_world");
		R.Issuer = TEXT("alice");
		R.Input = TEXT("{}");
		R.Resolve = [Plan=Parse(Body)](const FJsonObject&,const FJsonObject&) -> TSharedPtr<FJsonObject> { return Plan; };
		const auto Answer = SQL.Run(R);
		if (*Expected)
			TestTrue(R.Request + TEXT(" ") + Answer.Reason,Answer.bTerminal && Answer.bAccepted &&
				Str(*Parse(Answer.Output),TEXT("answer"))==Expected);
		return Answer;
	};
	const auto Custom = TEXT(R"({"do":"rule_evaluate","when":{"ask":"custom_at_work","version":1,"worker":"porter"}})");
	const auto Raw = TEXT(R"({"do":"rule_evaluate","when":{"ask":"simulation_read","agent":"porter","field":"home","is":"private_home"}})");
	const auto Bound = TEXT(R"({"do":"rule_evaluate","when":{"ask":"rule_read","key":"skill","at_least":{"ask":"simulation_read","agent":"porter","field":"skill"}}})");
	const auto Direct = ViaIntent(TEXT("direct"),TEXT(R"({"do":"simulation_read","agent":"porter"})"),TEXT(""));
	TestTrue(TEXT("No direct access"),Direct.bTerminal && !Direct.bAccepted && Direct.Reason==TEXT("not_visible"));
	ViaIntent(TEXT("hidden"),Raw,TEXT("unknown"));
	ViaIntent(TEXT("hidden_custom"),Custom,TEXT("unknown"));
	ViaIntent(TEXT("hidden_bound"),Bound,TEXT("unknown"));
	TestEqual(TEXT("Host retains private read"),Str(*Parse(SQL.Send(TEXT("host"),Raw).Output),TEXT("answer")),FString(TEXT("true")));
	SQL.Send(TEXT("show"),TEXT(R"({"do":"simulation_publish","agent":"porter","generation":1,"revision":0,"viewers":{"alice":"member"}})"));
	ViaIntent(TEXT("visible_custom"),Custom,TEXT("true"));
	ViaIntent(TEXT("visible"),TEXT(R"({"do":"rule_evaluate","when":{"ask":"simulation_read","agent":"porter","is":"haul"}})"),TEXT("true"));
	ViaIntent(TEXT("still_private"),Raw,TEXT("unknown"));
	ViaIntent(TEXT("still_private_bound"),Bound,TEXT("unknown"));
	SQL.Send(TEXT("revoke"),TEXT(R"({"do":"simulation_publish","agent":"porter","generation":1,"revision":1,"viewers":{}})"));
	if (!SQL.Reopen()) return false;
	ViaIntent(TEXT("revoked"),Custom,TEXT("unknown"));
	const auto Denied = ViaIntent(TEXT("payout"),TEXT(R"({"when":{"ask":"custom_at_work","version":1,"worker":"porter"},
		"do":"rule_change","key":"grant","amount":1})"),TEXT(""));
	TestTrue(TEXT("Hidden work cannot authorize grant"),Denied.bTerminal && !Denied.bAccepted && Denied.Reason==TEXT("unknown"));
	TestEqual(TEXT("No payment"),Int(*Parse(SQL.Send(TEXT("check"),TEXT(R"({"do":"rule_read","key":"grant"})")).Output),TEXT("value"),-1),int64(0));
	SQL.Send(TEXT("cast"),TEXT(R"({"do":"simulation_scene","scene":"lift","roles":{"pilot":{"alice":true},"helper":{"hidden_name":true}},"deadline":500})"));
	const auto Foreign=ViaIntent(TEXT("foreign_role"),TEXT(R"({"do":"simulation_signal","scene":"lift","generation":1,"role":"helper","member":"hidden_name"})"),TEXT(""));
	const auto Override=ViaIntent(TEXT("override"),TEXT(R"({"do":"simulation_signal","scene":"lift","generation":1,"role":"pilot","member":"alice","cancel":true})"),TEXT(""));
	TestTrue(TEXT("Only authority can redirect a cast or reply as another role"),Foreign.Reason==TEXT("not_cast") && Override.Reason==TEXT("not_cast"));
	const auto Pilot=ViaIntent(TEXT("own_role"),TEXT(R"({"do":"simulation_signal","scene":"lift","generation":1,"role":"pilot","member":"alice"})"),TEXT(""));
	TestTrue(TEXT("A personal reply reveals no other roles"),Pilot.bAccepted && !Pilot.Output.Contains(TEXT("hidden_name")) &&
		!Pilot.Output.Contains(TEXT("cast")) && Str(*Parse(Pilot.Output),TEXT("state"))==TEXT("open"));
	SQL.Send(TEXT("helper"),TEXT(R"({"do":"simulation_signal","scene":"lift","generation":1,"role":"helper","member":"hidden_name"})"));
	const auto Wage=ViaIntent(TEXT("payroll"),TEXT(R"({"do":"simulation_interval","interval":"private","from":0,"to":1,"gross":100})"),TEXT(""));
	TestEqual(TEXT("Guest cannot run payroll"),Wage.Reason,FString(TEXT("host_only")));
	return true;
}
#endif
