// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Messages/EFGameplayAction.h"
#include "Misc/AutomationTest.h"
#include "UnrealExtendedQuest/EGQuestActionRoutes.h"
#include "UnrealExtendedQuestEditor/Editor/DetailsPanel/EGQuestActionRoutes_Details.h"

// Reuse the runtime fixture in EGQuestActionTests.cpp. Registering native tags
// in an editor-only module gives the editor a different tag table than the game.
namespace EGQuestRoutePreview
{
	struct FTestTags
	{
		const FGameplayTag Ore = FGameplayTag::RequestGameplayTag(TEXT("ExtendedQuest.Test.Action.Ore"));
		const FGameplayTag Iron = FGameplayTag::RequestGameplayTag(TEXT("ExtendedQuest.Test.Action.Ore.Iron"));
		const FGameplayTag Rare = FGameplayTag::RequestGameplayTag(TEXT("ExtendedQuest.Test.Action.Rare"));
		const FGameplayTag Event = FGameplayTag::RequestGameplayTag(TEXT("ExtendedQuest.Test.Action.Step"));
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestRoutePreviewTest, "QuestPlugin.Editor.ActionRoutes.Preview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestRoutePreviewTest::RunTest(const FString& Parameters)
{
	using namespace EGQuestRoutePreview;
	const FTestTags Tags;
	UEGQuestActionRoutes* Asset = NewObject<UEGQuestActionRoutes>();
	FEFGameplayAction Sample;
	Sample.ActionTag = EFGameplayActions::ItemCollected;
	Sample.SourceTags.AddTag(Tags.Iron);
	TestEqual(TEXT("Empty list"), Analyze(*Asset, Sample).Winner, INDEX_NONE);

	FEGQuestActionRoute Rule;
	Rule.ActionTag = Sample.ActionTag;
	Rule.SourceTag = Tags.Ore;
	Rule.QuestEventTag = Tags.Event;
	Asset->Routes.Add(Rule);
	TestEqual(TEXT("A child does not match its parent source"), Analyze(*Asset, Sample).Winner, INDEX_NONE);
	Rule.SourceTag = Tags.Rare;
	Rule.Audience = EEGQuestActionAudience::Shared;
	Asset->Routes.Add(Rule);
	Rule.SourceTag = FGameplayTag();
	Asset->Routes.Add(Rule);
	TestEqual(TEXT("Fallback handles an unmatched source"), Analyze(*Asset, Sample).Winner, 2);

	Sample.SourceTags.AddTag(Tags.Rare);
	Sample.SourceTags.AddTag(Tags.Ore);
	const FResult Preview = Analyze(*Asset, Sample);
	TestEqual(TEXT("First row wins across audiences"), Preview.Winner, 0);
	TestTrue(TEXT("Multi-tag overlap and fallback match, but both lose"), Preview.Suppressed.Num() == 2 &&
		Preview.Suppressed[0] == 1 && Preview.Suppressed[1] == 2);
	TestTrue(TEXT("Specific rules before a wildcard are reachable"), Preview.Issues.IsEmpty());
	TestTrue(TEXT("Preview preserves the runtime choice"), Asset->FindRoute(Sample) == &Asset->Routes[0]);
	Asset->Routes.Swap(0, 1);
	TestTrue(TEXT("Reordered rule selects the shared audience"),
		Analyze(*Asset, Sample).Winner == 0 && Asset->Routes[0].Audience == EEGQuestActionAudience::Shared);
	Sample.ActionTag = EFGameplayActions::EnemyKilled;
	TestEqual(TEXT("Wildcards do not match a different action"), Analyze(*Asset, Sample).Winner, INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestRouteAuditTest, "QuestPlugin.Editor.ActionRoutes.Audit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestRouteAuditTest::RunTest(const FString& Parameters)
{
	using namespace EGQuestRoutePreview;
	const FTestTags Tags;
	UEGQuestActionRoutes* Asset = NewObject<UEGQuestActionRoutes>();
	FEGQuestActionRoute Rule;
	Rule.ActionTag = EFGameplayActions::ItemCollected;
	Asset->Routes.Add(Rule); // Missing event, must not hide later valid rules.
	Rule.QuestEventTag = Tags.Event;
	Asset->Routes.Add(Rule);
	Rule.Audience = EEGQuestActionAudience::Shared;
	Asset->Routes.Add(Rule);
	Rule.SourceTag = Tags.Ore;
	Asset->Routes.Add(Rule);
	Rule.ActionTag = EFGameplayActions::EnemyKilled;
	Asset->Routes.Add(Rule);
	const FResult Audit = Analyze(*Asset, FEFGameplayAction());
	TestEqual(TEXT("No preview action is required for an audit"), Audit.Winner, INDEX_NONE);
	if (!TestEqual(TEXT("The independent action has no conflicts"), Audit.Issues.Num(), 3)) return false;
	TestTrue(TEXT("Incomplete rule flagged"), Audit.Issues[0].Index == 0 && Audit.Issues[0].Kind == EIssue::Incomplete);
	TestTrue(TEXT("Duplicate filter flagged across audiences"), Audit.Issues[1].Index == 2 &&
		Audit.Issues[1].Blocker == 1 && Audit.Issues[1].Kind == EIssue::Duplicate);
	TestTrue(TEXT("First valid wildcard hides the specific rule"), Audit.Issues[2].Index == 3 &&
		Audit.Issues[2].Blocker == 1 && Audit.Issues[2].Kind == EIssue::Shadowed);
	return true;
}

#endif
