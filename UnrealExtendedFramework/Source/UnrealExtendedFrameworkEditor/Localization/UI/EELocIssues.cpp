// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"
#if WITH_EDITOR
#include "EELocSlate.h"
#include "Framework/Application/SlateApplication.h"
#include "Localization/Pipeline/EELocRelease.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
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
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Caption(LOCTEXT("Validation","VALIDATION   ·   ALL CULTURES"))]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Normalize","Review whitespace fixes"),[this](){FixWhitespace(Issues);})]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Hide","Close"),[this](){bShowIssues=false;})]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).HeightOverride(128)
			[
				SAssignNew(IssueList,SListView<FIssue>).ListItemsSource(&Issues)
				.OnGenerateRow(this,&SEELocalizationWorkbenchPanel::MakeIssueRow)
				.OnSelectionChanged_Lambda([this](FIssue Item,ESelectInfo::Type){if(Item)RevealIssue(Item);})
			]
		];
}

TSharedRef<ITableRow> SEELocalizationWorkbenchPanel::MakeIssueRow(FIssue Issue,const TSharedRef<STableViewBase>& Owner)
{
	const auto Label=FString::Printf(TEXT("%s   %s   %s.%s   ·   %s   ·   %s"),
		Issue->Severity==EEELocIssueSeverity::Error?TEXT("Error"):TEXT("Warning"),*Issue->Culture,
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
	if (View == EView::Issues)
		View = EView::All;
	ErrorCount = 0;
	bValidated = false;
	bShowIssues = false;
	ProblemEntries.Reset();
	Issues.Reset();
	if (IssueList)
	{
		IssueList->ClearSelection();
		IssueList->RequestListRefresh();
	}
}

void SEELocalizationWorkbenchPanel::RunValidation()
{
	if (!Session->IsOpen() || !FlushEditor())
		return;
	auto Result = EELocPipeline::ValidateRelease(*Session, *ReviewStore);
	ProblemEntries.Reset();
	Issues.Reset();
	ErrorCount = Result.Errors;
	for (auto& Issue : Result.Issues)
	{
		if (Issue.Entry)
			ProblemEntries.Add(Issue.Entry.Get());
		Issues.Add(MakeShared<FEELocIssue>(MoveTemp(Issue)));
	}
	bShowIssues = !Issues.IsEmpty();
	bValidated = true;
	IssueList->ClearSelection();
	IssueList->RequestListRefresh();
	Report(Result.Summary);
	RefreshFilteredEntries();
}

void SEELocalizationWorkbenchPanel::RevealIssue(FIssue Issue)
{
	if (!FlushEditor() || !Issues.Contains(Issue) || !EELocPipeline::IsFresh(*Issue, *Session))
		return;
	ResetFilters();
	if (!Issue->Culture.IsEmpty())
		SelectedCulture = Issue->Culture;
	if (CompareCulture == SelectedCulture)
		CompareCulture.Reset();
	SelectedEntry = Issue->Entry;
	SaveUIState();
	RefreshFilteredEntries();
	FSlateApplication::Get().SetKeyboardFocus(Editor, EFocusCause::SetDirectly);
}

void SEELocalizationWorkbenchPanel::FixWhitespace(const TArray<FIssue>& Selection)
{
	if (!FlushEditor())
		return;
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
		Pending.Add(Issue);
		Diff += FString::Printf(TEXT("%s · %s.%s\n[%s] → [%s]\n\n"), *Issue->Culture, *Issue->Entry->Namespace, *Issue->Entry->Key, *Cell.Text,
		                        *Value);
	}
	if (Pending.IsEmpty())
	{
		Report(TEXT("No editable whitespace changes."));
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
