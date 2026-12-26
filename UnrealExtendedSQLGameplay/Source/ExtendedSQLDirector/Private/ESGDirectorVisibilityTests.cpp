// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDirectorQuestionVisibility, TEXT("UnrealExtendedSQLGameplay.Director.QuestionVisibility"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDirectorQuestionVisibility::RunTest(const FString&)
{
	using namespace ESG;
	FESGContext Context;
	Context.Scope = TEXT("world");
	Context.Issuer = TEXT("alice");
	const auto Seed = Parse(TEXT(R"({"do":[{"do":"director_start","source":"woods","intensity":321},
		{"do":"rule_define","name":"custom_visible","version":1,"params":{"area":"id"},
		 "condition":{"ask":"director_read","source":"$area","field":"revision","is":1}}]})"));
	if (!TestTrue(TEXT("Seed"),Context.Run(TEXT("rule_plan"),*Seed))) return false;
	const auto Raw = Parse(TEXT(R"({"ask":"director_read","source":"woods","field":"intensity","is":321})"));
	const auto Custom = Parse(TEXT(R"({"ask":"custom_visible","version":1,"area":"woods"})"));
	const auto Leaf = Parse(TEXT(R"({"ask":"director_read","source":"woods","field":"revision","is":1})"));
	auto Answer = [&](const TSharedRef<FJsonObject>& Predicate)
	{
		FJsonObject Request;
		Request.SetObjectField(TEXT("when"),Predicate);
		if (!Context.Run(TEXT("rule_evaluate"),Request)) return Context.Error;
		return Str(*Context.Output,TEXT("answer"));
	};
	TestEqual(TEXT("Host still sees private intensity"),Answer(Raw),FString(TEXT("true")));
	TArray<FString> Grants{Json(*Raw),Json(*Custom),Json(*Leaf)};
	Context.VisibleQuestions = &Grants;
	TestEqual(TEXT("Allowlist cannot bypass audience"),Answer(Custom),FString(TEXT("unknown")));
	TestEqual(TEXT("No private intensity"),Answer(Raw),FString(TEXT("unknown")));
	Context.VisibleQuestions = nullptr;
	if (!TestTrue(TEXT("Publish"),Context.Run(TEXT("director_publish"),
		*Parse(TEXT(R"({"source":"woods","visibility":0,"viewers":{"alice":"spectator"}})"))))) return false;
	Context.VisibleQuestions = &Grants;
	TestEqual(TEXT("Approved projection inside extension"),Answer(Custom),FString(TEXT("true")));
	TestEqual(TEXT("Spectator cannot ask about intensity"),Answer(Raw),FString(TEXT("unknown")));
	Grants.Pop();
	TestEqual(TEXT("Expanded leaf needs its own grant"),Answer(Custom),FString(TEXT("unknown")));
	Grants.Add(Json(*Leaf));
	Context.VisibleQuestions = nullptr;
	if (!TestTrue(TEXT("Revoke"),Context.Run(TEXT("director_publish"),
		*Parse(TEXT(R"({"source":"woods","visibility":1,"viewers":{}})"))))) return false;
	Context.VisibleQuestions = &Grants;
	TestEqual(TEXT("Stale grants cannot preserve visibility"),Answer(Custom),FString(TEXT("unknown")));
	return true;
}
#endif
