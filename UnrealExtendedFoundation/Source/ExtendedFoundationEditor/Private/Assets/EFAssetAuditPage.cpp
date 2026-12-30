// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetAuditPage.h"

#if !UE_BUILD_SHIPPING
#include "EFAssetAudit.h"
#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "EFAssetAuditPage"

namespace EFAssetAudit
{
	class SAuditPage final : public SCompoundWidget
	{
		using FEntry = TSharedPtr<const FRow>;

	public:
		SLATE_BEGIN_ARGS(SAuditPage) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FString& Root)
		{
			Options.Roots = Root;
			ChildSlot.Padding(10, 4)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[ Field(LOCTEXT("Roots", "Roots"), &FOptions::Roots, LOCTEXT("RootHint", "Comma-separated package or object paths, e.g. /Game/Maps/Harbor, /Game/UI/W_HUD.W_HUD")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[ Field(LOCTEXT("Candidates", "Candidates"), &FOptions::Candidates, LOCTEXT("CandidateHint", "Packages to check, separated by commas. Leave blank to show all reachable packages.")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[ Field(LOCTEXT("Gaps", "Coverage gaps"), &FOptions::Gaps, LOCTEXT("GapHint", "Record missing sources, e.g. unmounted DLC, another platform or a runtime catalog.")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ SNew(STextBlock).Text(LOCTEXT("Depth", "Depth")) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0, 12, 0)[ Limit(&FOptions::MaxDepth, 0, 32) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ SNew(STextBlock).Text(LOCTEXT("Budget", "Package limit")) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0, 12, 0)[ Limit(&FOptions::MaxPackages, 1, 50000) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
					[ Check(LOCTEXT("Rules", "AlwaysCook rules"), &FOptions::bManager) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[ Check(LOCTEXT("Providers", "Dynamic roots (may run SQL tools)"), &FOptions::bProviders) ]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 6)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[ SNew(SButton).Text(LOCTEXT("Scan", "Scan dependencies")).OnClicked(this, &SAuditPage::Run) ]
					+ SHorizontalBox::Slot().FillWidth(1).Padding(7, 0)
					[
						SNew(SSearchBox).HintText(LOCTEXT("Find", "Filter by package, status, source or dependency chain…"))
						.OnTextChanged_Lambda([this](const FText& Text){ Query = Text.ToString(); Filter(); })
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(LOCTEXT("Save", "Export report…")).OnClicked(this, &SAuditPage::Save)
						.IsEnabled_Lambda([this]{ return Report.IsValid(); })
						.ToolTipText(LOCTEXT("SaveTip", "Export the complete scan, including hidden results and coverage gaps."))
					]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox).MaxDesiredHeight(105)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()[ SNew(STextBlock).Text_Lambda([this]{ return Summary; }).AutoWrapText(true) ]
						+ SScrollBox::Slot()[ SNew(STextBlock).Text_Lambda([this]{ return Gaps; }).AutoWrapText(true).ColorAndOpacity(FLinearColor(1.f, .68f, .25f)) ]
					]
				]
				+ SVerticalBox::Slot().FillHeight(1).Padding(0, 5)
				[
					SAssignNew(List, SListView<FEntry>).ListItemsSource(&Visible).SelectionMode(ESelectionMode::None)
					.OnGenerateRow(this, &SAuditPage::RowWidget)
				]
			];
			ResetReport();
		}

	private:
		FOptions Options;
		TSharedPtr<FReport> Report;
		TArray<FEntry> Visible;
		TSharedPtr<SListView<FEntry>> List;
		FText Summary, Gaps;
		FString Query;

		TSharedRef<SWidget> Field(FText Caption, FString FOptions::* Member, FText Hint)
		{
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ SNew(SBox).WidthOverride(110)[ SNew(STextBlock).Text(Caption) ] ]
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SNew(SEditableTextBox).Text(FText::FromString(Options.*Member)).HintText(Hint).ToolTipText(Hint)
					.OnTextChanged_Lambda([this, Member](const FText& Value){ Options.*Member = Value.ToString(); ResetReport(); })
				];
		}

		TSharedRef<SWidget> Limit(int32 FOptions::* Member, int32 Low, int32 High)
		{
			return SNew(SBox).WidthOverride(82)
			[
				SNew(SSpinBox<int32>).MinValue(Low).MaxValue(High).Delta(1).Value_Lambda([this, Member]{ return Options.*Member; })
				.OnValueChanged_Lambda([this, Member, Low, High](int32 Value){ Options.*Member = FMath::Clamp(Value, Low, High); ResetReport(); })
			];
		}

		TSharedRef<SWidget> Check(FText Label, bool FOptions::* Member)
		{
			return SNew(SCheckBox)
				.IsChecked_Lambda([this, Member]{ return Options.*Member ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this, Member](ECheckBoxState State){ Options.*Member = State == ECheckBoxState::Checked; ResetReport(); })
				[ SNew(STextBlock).Text(Label) ];
		}

		void ResetReport()
		{
			Report.Reset();
			Visible.Reset();
			if (List) List->RequestListRefresh();
			Summary = LOCTEXT("Help", "Choose roots and scan to trace dependencies. An unreachable package can still be needed outside the scanned sources.");
			Gaps = FText::GetEmpty();
		}

		FReply Run()
		{
			Report = MakeShared<FReport>(Scan(Options));
			Gaps = FText::FromString(FString::Join(Report->Gaps, TEXT("\n")));
			Filter();
			return FReply::Handled();
		}

		void Filter()
		{
			if (!Report || !List) return;
			Visible.Reset();
			for (const auto& Row : Report->Rows)
			{
				if (Query.IsEmpty() || Row.Package.Contains(Query) || Row.Status.Contains(Query) || Row.Source.Contains(Query) || Row.Chain.Contains(Query))
					Visible.Emplace(Report, &Row); // Alias the immutable result instead of copying long chains.
			}
			List->RequestListRefresh();
			List->ScrollToTop();
			FString Line = FString::Printf(TEXT("%d packages visited    ·    %d of %d results    ·    %d coverage gaps"),
				Report->Visited, Visible.Num(), Report->Rows.Num(), Report->Gaps.Num());
			if (!Report->Notes.IsEmpty()) Line += TEXT("\n") + FString::Join(Report->Notes, TEXT("\n"));
			Summary = FText::FromString(Line);
		}

		TSharedRef<ITableRow> RowWidget(FEntry Row, const TSharedRef<STableViewBase>& Table)
		{
			const FLinearColor Color = Row->Status == TEXT("Referenced") ? FLinearColor(.24f, .82f, .51f) : FLinearColor(1.f, .68f, .25f);
			return SNew(STableRow<FEntry>, Table).Padding(FMargin(8, 6))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1)
					[ SNew(STextBlock).Text(FText::FromString(Row->Package)).Font(FAppStyle::GetFontStyle("NormalFontBold")).AutoWrapText(true) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0)[ SNew(STextBlock).Text(FText::FromString(Row->Status)).ColorAndOpacity(Color) ]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[ SNew(STextBlock).Text(FText::FromString(Row->Source)).ColorAndOpacity(FSlateColor::UseSubduedForeground()).AutoWrapText(true) ]
				+ SVerticalBox::Slot().AutoHeight()
				[ SNew(STextBlock).Text(FText::FromString(Row->Chain)).AutoWrapText(true) ]
			];
		}

		FReply Save()
		{
			auto* Desktop = FDesktopPlatformModule::Get();
			if (!Report || !Desktop)
			{
				Summary = LOCTEXT("Unavailable", "Export requires a scan and a desktop file dialog.");
				return FReply::Handled();
			}
			TArray<FString> Files;
			const auto Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
			if (!Desktop->SaveFileDialog(Parent, TEXT("Export dependency report"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()),
				TEXT("asset-dependencies.json"), TEXT("Dependency report (*.json)|*.json"), 0, Files) || Files.IsEmpty()) return FReply::Handled();
			FString Path = FPaths::ConvertRelativePathToFull(Files[0]);
			if (FPaths::GetExtension(Path).IsEmpty()) Path += TEXT(".json");
			const bool bSaved = FPaths::GetExtension(Path).Equals(TEXT("json"), ESearchCase::IgnoreCase) && Report && Report->Save(Path);
			Summary = bSaved ? LOCTEXT("Saved", "Exported the complete dependency report.") :
				LOCTEXT("SaveFailed", "Cannot write the report. Check the JSON extension, 64 MiB limit and project file access policy.");
			return FReply::Handled();
		}
	};

	TSharedRef<SWidget> MakePage(const FString& Root)
	{
		return SNew(SAuditPage, Root);
	}
}
#undef LOCTEXT_NAMESPACE
#endif
