// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"
#if WITH_EDITOR
#include "EELocSlate.h"
#include "Framework/Application/SlateApplication.h"
#include "Localization/Pipeline/EELocRelease.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "EELocIssues"

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeIssues()
{
	using namespace EELocSlate;
	return SNew(SVerticalBox)
		.Visibility_Lambda([this](){return bShowIssues?EVisibility::Visible:EVisibility::Collapsed;})
		+ SVerticalBox::Slot().AutoHeight().Padding(10,2)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this](){return bCurrentCultureOnly ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;})
				.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
				{
					bCurrentCultureOnly = State==ECheckBoxState::Checked;
					RebuildIssueList();
				})
				[SNew(STextBlock).Text_Lambda([this]()
				{
					return FText::Format(LOCTEXT("CultureOnly", "Only {0}   ·   {1} / {2}"), FText::FromString(SelectedCulture),
						VisibleIssues.Num(), Issues.Num());
				})]
			]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Normalize","Review whitespace fixes"),[this](){FixWhitespace(VisibleIssues);})]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Hide","Close"),[this](){bShowIssues=false;})]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).HeightOverride(128)
			[
				SAssignNew(IssueList,SListView<FIssue>).ListItemsSource(&VisibleIssues)
				.OnGenerateRow(this,&SEELocalizationWorkbenchPanel::MakeIssueRow)
				.OnSelectionChanged_Lambda([this](FIssue Item,ESelectInfo::Type){if(Item)RevealIssue(Item);})
			]
		];
}

TSharedRef<ITableRow> SEELocalizationWorkbenchPanel::MakeIssueRow(FIssue Issue,const TSharedRef<STableViewBase>& Owner)
{
	const auto Label=FString::Printf(TEXT("%s   %s   %s.%s   ·   %s   ·   %s"),
		*(Issue->Severity == EEELocIssueSeverity::Error ? NSLOCTEXT("EELocFeedback", "Error", "Error") : NSLOCTEXT("EELocFeedback", "Warning", "Warning")).ToString(),*Issue->Culture,
		Issue->Entry? *Issue->Entry->Namespace:TEXT(""), Issue->Entry?*Issue->Entry->Key:TEXT(""),
		*Issue->RuleId.ToString(),*Issue->Message);
	return SNew(STableRow<FIssue>,Owner).Padding(FMargin(12,3))
		[SNew(STextBlock).Text(FText::FromString(Label)).ToolTipText(FText::FromString(Label))
		.ColorAndOpacity(Issue->Severity==EEELocIssueSeverity::Error?EELocSlate::Negative:EELocSlate::Warning)
		.OverflowPolicy(ETextOverflowPolicy::Ellipsis)];
}

void SEELocalizationWorkbenchPanel::InvalidateIssues()
{
	++EditRevision;
	PreviousView.Reset();
	ShowGrid();
	if (View == EView::Issues)
		View = EView::All;
	bValidated = false;
	bShowIssues = false;
	bCurrentCultureOnly = false;
	ChangedIssueCells.Reset();
	Issues.Reset();
	RebuildIssueList();
}

void SEELocalizationWorkbenchPanel::RebuildIssueList()
{
	VisibleIssues.Reset();
	ProblemEntries.Reset();
	ErrorEntries.Reset();
	ErrorCount = VisibleErrorCount = 0;
	for (const FIssue& Item : Issues)
	{
		const bool bError = Item->Severity == EEELocIssueSeverity::Error;
		const bool bInCulture = EELocView::IsCultureVisible(*Item, SelectedCulture);
		ErrorCount += bError;
		if (bInCulture && Item->Entry)
		{
			ProblemEntries.Add(Item->Entry.Get());
			if (bError) ErrorEntries.Add(Item->Entry.Get());
		}
		if (bInCulture || !bCurrentCultureOnly)
		{
			VisibleIssues.Add(Item);
			VisibleErrorCount += bError;
		}
	}
	if (IssueList)
	{
		IssueList->ClearSelection();
		IssueList->RequestListRefresh();
	}
}

void SEELocalizationWorkbenchPanel::RefreshCellIssues(const FEntry& Entry, const FString& Culture)
{
	++EditRevision;
	if (bValidated && Session->Contains(Entry))
		ChangedIssueCells.FindOrAdd(Culture).Add(Entry);
}

// Coalesce batches so approving or reverting N cells needs one pass over the previous report.
// Session-level checks always run again for F7, Release check and Compile.
void SEELocalizationWorkbenchPanel::ApplyPendingIssues()
{
	if (ChangedIssueCells.IsEmpty())
		return;
	Issues.RemoveAll([this](const FIssue& Item)
	{
		const auto* Rows = ChangedIssueCells.Find(Item->Culture);
		return Rows && Rows->Contains(Item->Entry);
	});
	for (const auto& Pair : ChangedIssueCells)
	{
		for (const auto& Entry : Pair.Value)
		{
			if (!Session->Contains(Entry))
				continue;
			TArray<FEELocIssue> Findings;
			FEELocValidator::Get().ValidateStoredCell(Entry, Pair.Key, Findings);
			const bool bApproved = ReviewStore->GetRecord(*Entry, Pair.Key).IsApproved(*Entry, Pair.Key);
			for (auto& Finding : Findings)
			{
				if (bApproved && Finding.Severity == EEELocIssueSeverity::Warning && Finding.RuleId == TEXT("TranslationState") &&
				    Entry->Translations.FindChecked(Pair.Key).State == EEELocEntryState::Identical)
					continue;
				Issues.Add(MakeShared<FEELocIssue>(MoveTemp(Finding)));
			}
		}
	}
	ChangedIssueCells.Reset();
	RebuildIssueList();
}

void SEELocalizationWorkbenchPanel::RunValidation()
{
	if (!Session->IsOpen() || !FlushEditor())
		return;
	PresentValidation(EELocPipeline::ValidateRelease(*Session, *ReviewStore));
}

void SEELocalizationWorkbenchPanel::PresentValidation(EELocPipeline::FReleaseReport&& Result)
{
	ChangedIssueCells.Reset();
	Issues.Reset();
	for (auto& Issue : Result.Issues)
		Issues.Add(MakeShared<FEELocIssue>(MoveTemp(Issue)));
	bShowIssues = !Issues.IsEmpty();
	bValidated = true;
	RebuildIssueList();
	Report(Result.Summary);
	RefreshFilteredEntries();
}

void SEELocalizationWorkbenchPanel::RevealIssue(FIssue Issue)
{
	if (!Issues.Contains(Issue) || !FlushEditor())
		return;
	ApplyPendingIssues();
	if (!EELocPipeline::IsFresh(*Issue, *Session))
		return;
	if (!PreviousView.IsSet())
		PreviousView = FPreviousView{View, SelectedEntry, SelectedCulture, CompareCulture, NamespaceFilter,
			FilterText, SourceFilter, StateFilter, ReviewFilter, SortColumn, bAscending};
	ResetFilters();
	if (!Issue->Culture.IsEmpty() && SelectedCulture != Issue->Culture)
	{
		CancelDrafts();
		SelectedCulture = Issue->Culture;
		RebuildIssueList();
	}
	if (CompareCulture == SelectedCulture)
		CompareCulture.Reset();
	SelectedEntry = Issue->Entry;
	ShowInspector();
	SaveUIState();
	RefreshFilteredEntries();
	FSlateApplication::Get().SetKeyboardFocus(Editor, EFocusCause::SetDirectly);
}

void SEELocalizationWorkbenchPanel::RestoreView()
{
	if (!PreviousView.IsSet() || !FlushEditor())
		return;
	TGuardValue<bool> Guard(bLoading, true);
	const FPreviousView& Before = PreviousView.GetValue();
	if (SelectedCulture != Before.Culture) CancelDrafts();
	View = Before.View;
	SelectedEntry = Before.Entry;
	SelectedCulture = Before.Culture;
	CompareCulture = Before.Comparison;
	NamespaceFilter = Before.Namespace;
	FilterText = Before.Query;
	SourceFilter = Before.Origin;
	StateFilter = Before.State;
	ReviewFilter = Before.Review;
	SortColumn = Before.SortColumn;
	bAscending = Before.bAscending;
	PreviousView.Reset();
	SearchBox->SetText(FText::FromString(FilterText));
	RebuildIssueList();
	SaveUIState();
	ShowGrid();
	RefreshFilteredEntries();
}

void SEELocalizationWorkbenchPanel::FixWhitespace(const TArray<FIssue>& Selection)
{
	if (!FlushEditor())
		return;
	ApplyPendingIssues();
	TArray<FIssue> Pending;
	FString Diff;
	for (const auto& Issue : Selection)
	{
		if (Issue->RuleId != TEXT("Whitespace") || !EELocPipeline::IsFresh(*Issue, *Session) || !CanEdit(Issue->Entry, Issue->Culture))
			continue;
		const auto& Cell = Issue->Entry->Translations.FindChecked(Issue->Culture);
		if (Cell.State == EEELocEntryState::Stale ||
		    ReviewStore->GetRecord(*Issue->Entry, Issue->Culture).IsApproved(*Issue->Entry, Issue->Culture))
			continue;
		const auto Value = EELocPipeline::NormalizeWhitespace(Issue->Entry->SourceText, Cell.Text);
		if (Value.IsEmpty() || Value.Equals(Cell.Text, ESearchCase::CaseSensitive))
			continue;
		if (Pending.ContainsByPredicate([&Issue](const FIssue& Row) {return Row->Entry == Issue->Entry && Row->Culture == Issue->Culture;})) continue;
		Pending.Add(Issue);
		Diff += FString::Printf(TEXT("%s · %s.%s\n[%s] → [%s]\n\n"), *Issue->Culture, *Issue->Entry->Namespace, *Issue->Entry->Key, *Cell.Text,
		                        *Value);
	}
	if (Pending.IsEmpty())
	{
		Report(LOCTEXT("NoticeNoeditablewhitespace", "No editable whitespace changes.").ToString());
		return;
	}
	if (!Confirm(LOCTEXT("Whitespace", "Normalize outer whitespace"), Diff, LOCTEXT("Stage", "Stage corrections")))
		return;
	for (const auto& Item : Pending)
	{
		if (!EELocPipeline::IsFresh(*Item, *Session))
			continue;
		const auto Value =
		    EELocPipeline::NormalizeWhitespace(Item->Entry->SourceText, Item->Entry->Translations.FindChecked(Item->Culture).Text);
		Stage(Item->Entry, Item->Culture, Value);
	}
	LoadEditor();
	RunValidation();
}
#undef LOCTEXT_NAMESPACE
#endif
