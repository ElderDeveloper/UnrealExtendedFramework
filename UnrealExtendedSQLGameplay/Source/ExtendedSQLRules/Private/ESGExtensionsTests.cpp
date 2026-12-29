// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGPlan.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGExtensionsTest, "UnrealExtendedSQLGameplay.Rules.Extensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGExtensionsTest::RunTest(const FString&)
{
	using namespace ESG;
	FESGRequest Request;
	Request.Issuer = TEXT("ada");
	auto State = MakeShared<FJsonObject>();
	auto Run = [&](const TCHAR* Plan) { return Evaluate(Request, *Parse(Plan), State); };
	const TCHAR* Install = TEXT(R"({"do":[
		{"do":"rule_define","name":"custom_rich","version":1,"params":{"who":"id","price":"int"},
			"condition":{"ask":"rule_fact","owner":"$who","key":"gold","at_least":"$price"}},
		{"do":"rule_define","name":"custom_bounty","version":1,"params":{"who":"id","coins":"int"},
			"actions":[{"do":"rule_change","owner":"$who","key":"gold","amount":"$coins"},
				{"when":{"ask":"custom_rich","version":1,"who":"$who","price":3},
				 "then":[{"do":"rule_fact","owner":"$who","key":"unlocked","value":1}]}]}
	]})");
	if (!TestTrue(TEXT("Define a query and action"), Run(Install).bAccepted)) return false;
	State = Parse(Json(*State));
	TestEqual(TEXT("An existing version is immutable"), Run(Install).Reason, FString(TEXT("duplicate_extension")));
	TestTrue(TEXT("Action with dependent question"), Run(TEXT(R"({"do":"custom_bounty","version":1,"who":"bo","coins":3})")).bAccepted);
	const auto Read = Run(TEXT(R"({"do":"rule_read","owner":"bo","key":"unlocked"})"));
	TestEqual(TEXT("Question saw same-plan balance"), Int(*Parse(Read.Output), TEXT("value")), int64(1));
	TestTrue(TEXT("Without a version the newest one answers"), Run(TEXT(R"({"do":"rule_evaluate","when":{"ask":"custom_rich","who":"bo","price":3}})")).bAccepted);
	TestFalse(TEXT("A definition names the version that it calls"), Run(TEXT(R"({"do":"rule_define","name":"custom_vague","version":1,"params":{},"condition":{"ask":"custom_rich","who":"bo","price":3}})")).bAccepted);
	TestFalse(TEXT("Reject a fractional argument"), Run(TEXT(R"({"do":"custom_bounty","version":1,"who":"bo","coins":2.5})")).bAccepted);
	TestFalse(TEXT("Reject altered identity"), Run(TEXT(R"({"do":"custom_bounty","version":1,"who":"a.b","coins":2})")).bAccepted);
	TestFalse(TEXT("No unknown providers"), Run(TEXT(R"({"do":"rule_define","name":"custom_invalid","params":{},"version":1,"actions":[{"do":"absent"}]})")).bAccepted);
	TestTrue(TEXT("One edition takes the place of another"), Run(TEXT(R"({"do":[{"do":"rule_define","name":"custom_mood","version":1,"params":{},"condition":{"ask":"rule_fact","key":"mood","is":0}},
		{"do":"rule_define","name":"custom_mood","version":1,"replace":true,"params":{},"condition":{"ask":"rule_fact","key":"mood","is":1}}]})")).bAccepted);
	TestFalse(TEXT("It cannot call the one that it replaces"), Run(TEXT(R"({"do":"rule_define","name":"custom_mood","version":1,"replace":true,"params":{},"condition":{"ask":"custom_mood","version":1}})")).bAccepted);
	TestTrue(TEXT("It leaves"), Run(TEXT(R"({"do":"rule_define","name":"custom_mood","remove":true})")).bAccepted);
	TestFalse(TEXT("Reject a dependency cycle"), Run(TEXT(R"({"do":"rule_define","name":"custom_loop","version":1,"params":{},"condition":{"ask":"custom_loop","version":1}})")).bAccepted);
	TestFalse(TEXT("A mutable provider cannot answer"), Run(TEXT(R"({"do":"rule_define","name":"custom_fake","version":1,"params":{},"condition":{"ask":"rule_change","key":"x","amount":20}})")).bAccepted);
	const FString Before = Json(*State);
	TestFalse(TEXT("Rollback an earlier nested award"), Run(TEXT(R"({"do":[
		{"do":"custom_bounty","version":1,"who":"bo","coins":10},{"do":"rule_change","key":"empty","amount":-1}]})")).bAccepted);
	TestEqual(TEXT("Balance and event cursor unchanged"), Json(*State), Before);
	return true;
}
#endif
