// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGQuestActionRoutes_Details.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Messages/EFGameplayAction.h"
#include "UnrealExtendedQuest/EGQuestActionRoutes.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "EGQuestActionRoutesDetails"

namespace EGQuestRoutePreview
{
	FResult Analyze(const UEGQuestActionRoutes& Asset, const FEFGameplayAction& Sample)
	{
		FResult Result;
		const FEGQuestActionRoute* Winner = Sample.ActionTag.IsValid() ? Asset.FindRoute(Sample) : nullptr;
		TMap<FGameplayTag, TMap<FGameplayTag, int32>> FirstByActionAndSource;
		for (int32 Index = 0; Index < Asset.Routes.Num(); ++Index)
		{
			const FEGQuestActionRoute& Row = Asset.Routes[Index];
			if (!Row.ActionTag.IsValid() || !Row.QuestEventTag.IsValid())
			{
				Result.Issues.Add({EIssue::Incomplete, Index});
				continue;
			}

			// Runtime checks audience *after* selecting a row, even for malformed assets.
			if (Row.Audience != EEGQuestActionAudience::Instigator && Row.Audience != EEGQuestActionAudience::Shared)
				Result.Issues.Add({EIssue::InvalidAudience, Index});
			if (&Row == Winner)
				Result.Winner = Index;
			else if (Winner && Row.Matches(Sample.ActionTag, Sample.SourceTags))
				Result.Suppressed.Add(Index);

			// Different specific sources may both match a multi-tag sample. Neither necessarily
			// blocks the other for all inputs. Only identical predicates or earlier wildcards do.
			TMap<FGameplayTag, int32>& First = FirstByActionAndSource.FindOrAdd(Row.ActionTag);
			if (const int32* Previous = First.Find(Row.SourceTag))
				Result.Issues.Add({EIssue::Duplicate, Index, *Previous});
			else if (const int32* Wildcard = First.Find(FGameplayTag()))
				Result.Issues.Add({EIssue::Shadowed, Index, *Wildcard});
			else
				First.Add(Row.SourceTag, Index);
		}
		return Result;
	}

	static FText Describe(int32 Index, const FEGQuestActionRoute& Row)
	{
		const FText Target = Row.Audience == EEGQuestActionAudience::Instigator
			? LOCTEXT("Private", "Instigator (PlayerState)")
			: Row.Audience == EEGQuestActionAudience::Shared
				? LOCTEXT("Shared", "Shared (GameState)") : LOCTEXT("Rejected", "Invalid audience, rejected");
		return FText::Format(LOCTEXT("Route", "Routes[{0}]   {1}   →   {2}   ·   {3}"),
			FText::AsNumber(Index), Row.SourceTag.IsValid() ? FText::FromName(Row.SourceTag.GetTagName()) : LOCTEXT("Any", "Any source"),
			FText::FromName(Row.QuestEventTag.GetTagName()), Target);
	}

	static FText DescribeIssue(const UEGQuestActionRoutes& Asset, const FIssue& Issue)
	{
		const FText Index = FText::AsNumber(Issue.Index);
		if (Issue.Kind == EIssue::Incomplete)
			return FText::Format(LOCTEXT("Incomplete", "Routes[{0}] is inactive. Set both Action Tag and Quest Event Tag."), Index);
		if (Issue.Kind == EIssue::InvalidAudience)
			return FText::Format(LOCTEXT("Audience", "Routes[{0}] has an invalid audience and blocks later matches."), Index);

		const bool bDifferentAudience = Asset.Routes[Issue.Index].Audience != Asset.Routes[Issue.Blocker].Audience;
		return FText::Format(Issue.Kind == EIssue::Duplicate
			? LOCTEXT("Duplicate", "Routes[{0}] repeats the filter in Routes[{1}] and cannot win.{2}")
			: LOCTEXT("Shadowed", "Routes[{0}] is hidden by the wildcard in Routes[{1}]. Move the specific rule above it.{2}"),
			Index, FText::AsNumber(Issue.Blocker),
			bDifferentAudience ? LOCTEXT("Conflict", " The two rows target different audiences.") : FText::GetEmpty());
	}

	class SRouteReport final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SRouteReport) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, UEGQuestActionRoutes* InAsset, const TSharedRef<FStructOnScope>& InSample)
		{
			Asset = InAsset;
			Sample = InSample;
			ChildSlot.Padding(4.f, 6.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SAssignNew(Selection, STextBlock).AutoWrapText(true)
					.Font(IDetailLayoutBuilder::GetDetailFontBold())
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
				[
					SNew(SBox).MaxDesiredHeight(176.f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()
						[
							SAssignNew(Details, STextBlock).AutoWrapText(true)
							.Font(IDetailLayoutBuilder::GetDetailFont())
						]
					]
				]
			];
			Update();
		}

		// Also catch undo/redo, reordering or edits in another view without replacing the
		// tag pickers' own change delegates. Do no formatting or map allocation on idle frames.
		void Tick(const FGeometry& Geometry, double Time, float Delta) override
		{
			SCompoundWidget::Tick(Geometry, Time, Delta);
			Update();
		}

	private:
		void Update()
		{
			const UEGQuestActionRoutes* Routes = Asset.Get();
			if (!Routes || !Sample->IsValid()) return;
			const FEFGameplayAction& Action = *reinterpret_cast<const FEFGameplayAction*>(Sample->GetStructMemory());
			if (!HasChanged(*Routes, Action)) return;
			LastRoutes = Routes->Routes;
			LastAction = Action.ActionTag;
			LastSources = Action.SourceTags;
			bInitialized = true;

			const FResult Result = Analyze(*Routes, Action);
			const bool bMatched = Result.Winner != INDEX_NONE;
			Selection->SetText(bMatched
				? FText::Format(LOCTEXT("Selected", "Selected   {0}"), Describe(Result.Winner, Routes->Routes[Result.Winner]))
				: Action.ActionTag.IsValid() ? LOCTEXT("NoMatch", "No matching route. Check the exact action and source tags.")
					: LOCTEXT("SelectAction", "Choose an action to preview its first matching route."));
			TArray<FText> Lines;
			for (int32 Index : Result.Suppressed)
				Lines.Add(FText::Format(LOCTEXT("Skipped", "Also matches, skipped   {0}"), Describe(Index, Routes->Routes[Index])));
			for (const FIssue& Issue : Result.Issues)
				Lines.Add(DescribeIssue(*Routes, Issue));
			if (Lines.IsEmpty())
				Lines.Add(LOCTEXT("Clean", "No incomplete, duplicate or unreachable rules found."));
			Details->SetColorAndOpacity(Result.Issues.IsEmpty() ? FSlateColor::UseForeground() : FSlateColor(FLinearColor(1.f, .65f, .2f)));
			Details->SetText(FText::Join(LOCTEXT("Separator", "\n"), Lines));
		}

		bool HasChanged(const UEGQuestActionRoutes& Routes, const FEFGameplayAction& Action) const
		{
			if (!bInitialized || LastAction != Action.ActionTag || !(LastSources == Action.SourceTags) ||
				LastRoutes.Num() != Routes.Routes.Num()) return true;
			for (int32 Index = 0; Index < LastRoutes.Num(); ++Index)
			{
				const FEGQuestActionRoute& A = LastRoutes[Index];
				const FEGQuestActionRoute& B = Routes.Routes[Index];
				if (A.ActionTag != B.ActionTag || A.SourceTag != B.SourceTag ||
					A.QuestEventTag != B.QuestEventTag || A.Audience != B.Audience) return true;
			}
			return false;
		}

		TWeakObjectPtr<UEGQuestActionRoutes> Asset;
		TSharedPtr<FStructOnScope> Sample;
		TSharedPtr<STextBlock> Selection;
		TSharedPtr<STextBlock> Details;
		bool bInitialized = false;
		TArray<FEGQuestActionRoute> LastRoutes;
		FGameplayTag LastAction;
		FGameplayTagContainer LastSources;
	};
}

void FEGQuestActionRoutes_Details::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);
	UEGQuestActionRoutes* Asset = Objects.Num() == 1 ? Cast<UEGQuestActionRoutes>(Objects[0].Get()) : nullptr;
	if (!Asset) return;

	IDetailCategoryBuilder& Preview = DetailBuilder.EditCategory(TEXT("RoutePreview"),
		LOCTEXT("Category", "Gameplay Event Inspector  ·  Route Preview"), ECategoryPriority::Important);
	const FText Filter = LOCTEXT("Filter", "Gameplay Event Inspector Route Preview first match duplicate shadowed audience");
	Preview.AddCustomRow(Filter).WholeRowContent()
	[
		SNew(STextBlock).AutoWrapText(true).Font(IDetailLayoutBuilder::GetDetailFont())
		.Text(LOCTEXT("Help", "Test an action without sending it. Tags match exactly. The first match selects the audience even if the host cannot accept it."))
	];

	// Engine tag pickers edit a temporary payload only. No test data is stored on the asset.
	const TSharedRef<FStructOnScope> Sample = MakeShared<FStructOnScope>(FEFGameplayAction::StaticStruct());
	FEFGameplayAction& Action = *reinterpret_cast<FEFGameplayAction*>(Sample->GetStructMemory());
	for (const FEGQuestActionRoute& Row : Asset->Routes)
	{
		if (!Row.ActionTag.IsValid() || !Row.QuestEventTag.IsValid()) continue;
		Action.ActionTag = Row.ActionTag;
		if (Row.SourceTag.IsValid()) Action.SourceTags.AddTag(Row.SourceTag);
		break;
	}
	Preview.AddExternalStructureProperty(Sample, GET_MEMBER_NAME_CHECKED(FEFGameplayAction, ActionTag));
	Preview.AddExternalStructureProperty(Sample, GET_MEMBER_NAME_CHECKED(FEFGameplayAction, SourceTags));
	Preview.AddCustomRow(Filter).WholeRowContent()
	[
		SNew(EGQuestRoutePreview::SRouteReport, Asset, Sample)
	];
}

#undef LOCTEXT_NAMESPACE
