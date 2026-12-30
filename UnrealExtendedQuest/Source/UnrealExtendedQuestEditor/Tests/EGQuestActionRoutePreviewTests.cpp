// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor/DetailsPanel/EGQuestActionRoutes_Details.h"
#include "Messages/EFGameplayAction.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "UnrealExtendedQuest/EGQuestActionRoutes.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGPreviewOre, "ExtendedQuest.Test.Preview.Ore");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGPreviewIron, "ExtendedQuest.Test.Preview.Ore.Iron");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGPreviewRare, "ExtendedQuest.Test.Preview.Rare");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EGPreviewEvent, "ExtendedQuest.Test.Preview.Event");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGQuestRoutePreviewTest, "QuestPlugin.Editor.ActionRoutes.Preview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGQuestRoutePreviewTest::RunTest(const FString& Parameters)
{
	using namespace EGQuestRoutePreview;
	UEGQuestActionRoutes* Asset = NewObject<UEGQuestActionRoutes>();
	FEFGameplayAction Sample;
	Sample.ActionTag = EFGameplayActions::ItemCollected;
	Sample.SourceTags.AddTag(TAG_EGPreviewIron);
	TestEqual(TEXT("Empty list"), Analyze(*Asset, Sample).Winner, INDEX_NONE);

	FEGQuestActionRoute Rule;
	Rule.ActionTag = Sample.ActionTag;
	Rule.SourceTag = TAG_EGPreviewOre;
	Rule.QuestEventTag = TAG_EGPreviewEvent;
	Asset->Routes.Add(Rule);
	TestEqual(TEXT("A child does not match its parent source"), Analyze(*Asset, Sample).Winner, INDEX_NONE);
	Rule.SourceTag = TAG_EGPreviewRare;
	Rule.Audience = EEGQuestActionAudience::Shared;
	Asset->Routes.Add(Rule);
	Rule.SourceTag = FGameplayTag();
	Asset->Routes.Add(Rule);
	TestEqual(TEXT("Fallback handles an unmatched source"), Analyze(*Asset, Sample).Winner, 2);

	Sample.SourceTags.AddTag(TAG_EGPreviewRare);
	Sample.SourceTags.AddTag(TAG_EGPreviewOre);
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
	UEGQuestActionRoutes* Asset = NewObject<UEGQuestActionRoutes>();
	FEGQuestActionRoute Rule;
	Rule.ActionTag = EFGameplayActions::ItemCollected;
	Asset->Routes.Add(Rule); // Missing event, must not hide later valid rules.
	Rule.QuestEventTag = TAG_EGPreviewEvent;
	Asset->Routes.Add(Rule);
	Rule.Audience = EEGQuestActionAudience::Shared;
	Asset->Routes.Add(Rule);
	Rule.SourceTag = TAG_EGPreviewOre;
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
