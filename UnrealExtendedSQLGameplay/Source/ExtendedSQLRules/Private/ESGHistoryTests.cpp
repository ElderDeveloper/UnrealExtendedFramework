// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFixture.h"
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGHistoryTest,"UnrealExtendedSQLGameplay.Quests.Retention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGHistoryTest::RunTest(const FString&)
{
	using namespace ESG;
	if (OwnerOf(TEXT("quest_start")).IsEmpty()) return true;
	World::FFixture T{*this};
	T.Execute(TEXT(R"({"do":"quest_start","run":"slow","quest_id":"first","steps":[{"quest_step_id":"a","event":"rare","target":1}]})"));
	T.Execute(TEXT(R"({"do":"quest_start","run":"fast","quest_id":"second","steps":[{"quest_step_id":"a","event":"later","target":1}]})"));
	T.Execute(TEXT(R"({"do":"rule_emit","event":"rare"})"));
	FESGRequest R;
	R.Issuer=TEXT("alice");
	const auto Emit = Parse(TEXT(R"({"do":"rule_emit","event":"noise"})"));
	auto Page = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Calls;
	for (int32 I=0;I<175;++I) Calls.Add(MakeShared<FJsonValueObject>(Emit));
	Page->SetArrayField(TEXT("do"),Calls);
	for (int32 I=0; I<3; ++I)
	{
		if (!TestTrue(TEXT("publish"),Evaluate(R,*Page,T.State).bAccepted)) return false;
		T.Execute(TEXT(R"({"do":"quest_advance","run":"fast","limit":256})"));
	}
	T.Restart();
	auto& Rules=Ensure(*T.State,TEXT("rules"));
	TestTrue(TEXT("oldest reader retained"),Ensure(Rules,TEXT("history")).HasField(TEXT("3")));
	T.Execute(TEXT(R"({"do":[{"do":"quest_advance","run":"slow"},{"do":"rule_change","key":"gold","amount":-1}]})"),0,TEXT("alice"),TEXT("insufficient"));
	T.Execute(TEXT(R"({"do":"quest_advance","run":"slow"})"));
	TestTrue(TEXT("reward earned"),Str(*T.Result,TEXT("status"))!=TEXT("active"));
	TestFalse(TEXT("finished run released pin"),Ensure(Ensure(*T.State,TEXT("rules")),TEXT("history")).HasField(TEXT("3")));
	return true;
}
#endif
