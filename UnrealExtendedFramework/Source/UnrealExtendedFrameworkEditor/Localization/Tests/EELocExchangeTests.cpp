// Copyright Moon Punch Games. All Rights Reserved.

#include "Localization/Pipeline/EELocExchange.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Localization/Pipeline/EELocRelease.h"
#include "Localization/Providers/EELocTranslationProvider.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocPOComparisonTest, "ExtendedFramework.Localization.Pipeline.ThreeWayMerge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocPOComparisonTest::RunTest(const FString& Parameters)
{
	using namespace EELocPipeline;
	const FString Base = TEXT("Camp");
	const FString Changed = TEXT("camp");
	const FString Local = TEXT("Shelter");
	TestTrue(TEXT("Case-only replacement is one edit"), MergeDecision(&Base, Base, Changed, false) == EMerge::Draft);
	TestTrue(TEXT("Local changes survive unchanged returns"), MergeDecision(&Base, Local, Base, false) == EMerge::Unchanged);
	TestTrue(TEXT("Independent edits conflict"), MergeDecision(&Base, Local, Changed, false) == EMerge::Conflict);
	TestTrue(TEXT("Matching edits converge"), MergeDecision(&Base, Local, Local, false) == EMerge::Unchanged);
	TestTrue(TEXT("No baseline cannot approve a replacement"), MergeDecision(nullptr, Local, Changed, false) == EMerge::Conflict);
	TestTrue(TEXT("Locked or stale row cannot change"), MergeDecision(&Base, Base, Local, true) == EMerge::Protected);
	TestTrue(TEXT("Blank cannot erase a translation"), MergeDecision(&Base, Base, TEXT(" \t"), false) == EMerge::Protected);
	TestEqual(TEXT("Only boundary whitespace changes"), NormalizeWhitespace(TEXT("  {A}\t"), TEXT("x  y ")), FString(TEXT("  x  y\t")));
	return true;
}

namespace EELocDraftTest
{
	class FProvider final : public IEELocTranslationProvider
	{
	public:
		virtual FName GetProviderName() const override { return TEXT("LocalTest"); }
		virtual bool IsAvailable(FString& OutReason) const override { return true; }
		virtual bool Translate(const TArray<FEELocTranslationRequest>& Requests, TMap<FString, FString>& Drafts, FString& Error) override
		{
			for (const auto& Request : Requests)
			{
				if (!Request.ContextText.IsEmpty() || Request.Namespace != TEXT("Draft")) return false;
				Drafts.Add(Request.Namespace + TEXT(",") + Request.Key, TEXT("{Count} shards"));
			}
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocDraftAdapterTest, "ExtendedFramework.Localization.Providers.LegacyAdapter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocDraftAdapterTest::RunTest(const FString& Parameters)
{
	EELocDraftTest::FProvider Provider;
	FEELocTranslationRequest Request;
	Request.Key = TEXT("temp");
	Request.Namespace = TEXT("Draft");
	int32 Count = 0;
	Provider.BeginTranslate({Request}, [this, &Count](bool bOk, const TMap<FString, FString>& Result)
	{
		++Count;
		TestTrue(TEXT("Successful legacy call"), bOk);
		TestEqual(TEXT("Results use temporary identities"), Result.FindRef(TEXT("Draft,temp")), FString(TEXT("{Count} shards")));
	});
	TestEqual(TEXT("Single completion"), Count, 1);
	return true;
}
#endif
