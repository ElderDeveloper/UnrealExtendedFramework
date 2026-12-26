// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGExpeditionSurvey.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGExpeditionTest, "UnrealExtendedSQLGameplay.Expedition.Survey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGExpeditionTest::RunTest(const FString&)
{
	using namespace ESG;
	for (const TCHAR* Feature : { TEXT("rules"), TEXT("items"), TEXT("attributes"), TEXT("effects"), TEXT("dialogue"),
		TEXT("quests"), TEXT("loot"), TEXT("progression"), TEXT("dynamic_actions"), TEXT("director"), TEXT("interactions"),
		TEXT("scenarios"), TEXT("simulation") })
	{
		if (!TestTrue(FString(TEXT("Load ")) + Feature, Enable(Feature))) return false;
	}
	Tests::FSQLFixture Fixture(*this);
	if (!Fixture.Open()) return false;
	return Tests::RunSurvey(
		[&](FESGRequest R){ return Fixture.Run(R); },
		[&](){ return Fixture.Reopen(); },
		[&](const FString& Label, bool Passed){ TestTrue(Label, Passed); });
}
#endif
