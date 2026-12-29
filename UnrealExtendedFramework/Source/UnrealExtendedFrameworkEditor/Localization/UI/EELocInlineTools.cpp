// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "EELocSlate.h"
#include "Framework/Application/SlateApplication.h"
#include "Localization/Glossary/EEGlossaryValidation.h"
#include "Localization/Pipeline/EELocRelease.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "EELocInlineTools"

void SEELocalizationWorkbenchPanel::InsertAtCursor(const FString& Value)
{
	if (Value.IsEmpty() || !CanEdit(SelectedEntry, SelectedCulture)) return;
	FSlateApplication::Get().SetKeyboardFocus(Editor, EFocusCause::SetDirectly);
	Editor->InsertTextAtCursor(Value);
}

void SEELocalizationWorkbenchPanel::UndoText(bool bRedo)
{
	FString Replacement;
	if (!CanEdit(SelectedEntry, SelectedCulture) || !TextHistory.Restore(bRedo, EditorText, Replacement)) return;
	UpdateBuffer(MoveTemp(Replacement), false, true);
	FSlateApplication::Get().SetKeyboardFocus(Editor, EFocusCause::SetDirectly);
}

void SEELocalizationWorkbenchPanel::ShowGlossary()
{
	if (!SelectedEntry) return;
	using FItem = TSharedPtr<FEEGlossaryItem>;
	const auto Source = MakeShared<TArray<FItem>>();
	for (auto& Term : FEEGlossaryValidationRule::GetTerms(*SelectedEntry, SelectedCulture, true))
		Source->Add(MakeShared<FEEGlossaryItem>(MoveTemp(Term)));
	const auto Results = MakeShared<TArray<FItem>>(*Source);
	const auto Dialog = SNew(SWindow).Title(LOCTEXT("Terms", "Target glossary"))
		.ClientSize(FVector2D(640,480)).SupportsMinimize(false).SupportsMaximize(false);
	TWeakPtr<SWindow> WeakDialog = Dialog;
	auto Pick = MakeShared<FString>();
	const FEntry Entry = SelectedEntry;
	const FString Culture = SelectedCulture;
	const bool bCanInsert = CanEdit(Entry,Culture);

	auto List = SNew(SListView<FItem>).ListItemsSource(&*Results).SelectionMode(ESelectionMode::None)
		.OnGenerateRow_Lambda([WeakDialog,Pick,bCanInsert,Results](FItem Term, const TSharedRef<STableViewBase>& Owner) -> TSharedRef<ITableRow>
		{
			using namespace EELocSlate;
			(void)Results; // Keep the item source alive for the lifetime of the list.
			const FString Title = Term->Scope.IsEmpty() ? Term->Source : Term->Source + TEXT("  ·  ") + Term->Scope;
			return SNew(STableRow<FItem>, Owner).Padding(FMargin(8,6))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Title)).AutoWrapText(true)]
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).ColorAndOpacity(Positive).AutoWrapText(true).Text(FText::FromString(Term->Preferred))]
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).ColorAndOpacity(Muted).AutoWrapText(true).Text(FText::FromString(Term->Description))]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SButton).Text(LOCTEXT("Insert","Insert")).IsEnabled(bCanInsert && !Term->Preferred.IsEmpty())
					.OnClicked_Lambda([Term,WeakDialog,Pick]()
					{
						*Pick = Term->Preferred;
						if (auto Window = WeakDialog.Pin()) Window->RequestDestroyWindow();
						return FReply::Handled();
					})
				]
			];
		});
	Dialog->SetContent(SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(12)
		[
			SNew(SSearchBox).HintText(LOCTEXT("Filter", "Search terms, scope, translations or notes"))
			.OnTextChanged_Lambda([Source,Results,List](const FText& Query)
			{
				const FString Text = Query.ToString().TrimStartAndEnd();
				Results->Reset();
				for (const auto& Term : *Source)
					if (Text.IsEmpty() || Term->Source.Contains(Text) || Term->Preferred.Contains(Text) ||
						Term->Scope.Contains(Text) || Term->Description.Contains(Text))
						Results->Add(Term);
				List->RequestListRefresh();
			})
		]
		+ SVerticalBox::Slot().FillHeight(1).Padding(10,0)[List]
		+ SVerticalBox::Slot().AutoHeight().Padding(12)
		[
			SNew(STextBlock).Text_Lambda([Results,Source]()
			{
				return FText::Format(LOCTEXT("Total","{0} / {1} terms"), Results->Num(), Source->Num());
			})
		]);
	FSlateApplication::Get().AddModalWindow(Dialog, AsShared());
	if (Entry == SelectedEntry && Culture == SelectedCulture)
		InsertAtCursor(*Pick);
}

void SEELocalizationWorkbenchPanel::PaintFindings(const TArray<FEELocIssue>& Findings)
{
	using namespace EELocSlate;
	FindingsBox->ClearChildren();
	if (!SelectedEntry || Findings.IsEmpty())
	{
		if (SelectedEntry)
			FindingsBox->AddSlot().AutoHeight()[Caption(LOCTEXT("Passed","✓  Format checks passed"),Positive)];
		return;
	}
	const auto Tokens = FEELocValidator::ProtectedTokens(SelectedEntry->SourceText);
	for (const FEELocIssue& Issue : Findings)
	{
		const bool bError = Issue.Severity == EEELocIssueSeverity::Error;
		auto Info = SNew(SVerticalBox);
		FindingsBox->AddSlot().AutoHeight().Padding(0,2)
			[Surface(BarColor,FMargin(8,5),Info)];
		Info->AddSlot().AutoHeight()
		[
			SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(bError?Negative:Warning)
			.Text(FText::FromString((bError ? FString(TEXT("!  ")) : FString(TEXT("△  "))) + Issue.Message))
		];
		const FString& Text = Issue.bSourceText ? SelectedEntry->SourceText : EditorText;
		const FString Span = EELocView::Highlight(Issue,Text);
		if (!Span.IsEmpty())
		{
			// Preserve the exact occurrence even for duplicate tokens and multiline input.
			const int32 Begin = FMath::Max(0, Issue.Start - 20);
			const int32 End = Issue.Start + Issue.Length;
			const FText Label = Issue.bSourceText ? LOCTEXT("Source","Source") : LOCTEXT("Translation","Translation");
			const FString Excerpt = Text.Mid(Begin,Issue.Start-Begin) + TEXT("⟦") + Span + TEXT("⟧") + Text.Mid(End,20);
			Info->AddSlot().AutoHeight().Padding(0,3)
			[
				SNew(STextBlock).AutoWrapText(true).HighlightText(FText::FromString(TEXT("⟦")+Span+TEXT("⟧")))
				.Text(FText::Format(LOCTEXT("Span","{0}   ·   {1}"),Label,FText::FromString(Excerpt)))
			];
			if (Issue.bSourceText && (Issue.RuleId == TEXT("Placeholders") || Issue.RuleId == TEXT("RichTextTags"))
				&& Tokens.Contains(Span) && CanEdit(SelectedEntry, SelectedCulture))
			{
				Info->AddSlot().AutoHeight().HAlign(HAlign_Left)
				[Action(FText::Format(LOCTEXT("AddToken","Insert {0}"), FText::FromString(Span)),[this,Span](){InsertAtCursor(Span);})];
			}
		}
		if (Issue.RuleId == TEXT("Whitespace") && CanEdit(SelectedEntry, SelectedCulture))
		{
			const FString Value = EELocPipeline::NormalizeWhitespace(SelectedEntry->SourceText, EditorText);
			if (!Value.IsEmpty() && !Value.Equals(EditorText, ESearchCase::CaseSensitive))
			{
				Info->AddSlot().AutoHeight().HAlign(HAlign_Left)
				[Action(LOCTEXT("Whitespace","Match outer whitespace"),[this,Value]()
				{
					if (CanEdit(SelectedEntry,SelectedCulture))
						UpdateBuffer(Value);
				})];
			}
		}
	}
}
#undef LOCTEXT_NAMESPACE
#endif
