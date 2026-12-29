// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "EELocSlate.h"
#include "SEELocHUDPreview.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Localization/Context/EELocalizationContextProvider.h"
#include "Localization/Context/EELocContextWidgets.h"
#include "Localization/Glossary/EEGlossaryValidation.h"
#include "Localization/Validation/EELocLayout.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "EELocInspector"

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeInspector()
{
	using namespace EELocSlate;
	auto Tabs = SNew(SHorizontalBox);
	auto AddTab = [this,Tabs](EDetail Page, const FText& Name)
	{
		Tabs->AddSlot().FillWidth(1)
		[
			SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton").HAlign(HAlign_Center)
			.OnClicked_Lambda([this,Page](){Detail=Page; RebuildDetails();return FReply::Handled();})
			[SNew(STextBlock).Text(Name).ColorAndOpacity_Lambda([this,Page](){return FSlateColor(Detail==Page?Accent:Muted);})]
		];
	};
	AddTab(EDetail::Context,LOCTEXT("Context","Context"));
	AddTab(EDetail::Glossary,LOCTEXT("Terms","Glossary"));
	AddTab(EDetail::Notes,LOCTEXT("Notes","Notes"));
	AddTab(EDetail::History,LOCTEXT("History","History"));

	return SNew(SVerticalBox)
	+ SVerticalBox::Slot().AutoHeight()
	[
		Surface(BarColor,FMargin(10,6),SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
			[SNew(STextBlock).Text(LOCTEXT("Editor","Translation editor")).Font(FAppStyle::GetFontStyle("BoldFont"))]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Mark","★"),[this](){BookmarkSelection();})]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Prev","↑"),[this](){Navigate(-1);})]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Next","↓"),[this](){Navigate(1);})])
	]
	+ SVerticalBox::Slot().FillHeight(1)
	[
		SNew(SScrollBox)
		.Visibility_Lambda([this](){return SelectedEntry?EVisibility::Visible:EVisibility::Collapsed;})
		+ SScrollBox::Slot().Padding(12,8)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SNew(STextBlock).ColorAndOpacity(Muted).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Text_Lambda([this](){return SelectedEntry?FText::FromString(SelectedEntry->Namespace+TEXT(".")+SelectedEntry->Key):FText::GetEmpty();})
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[Action(LOCTEXT("CopyPath","Copy path"),[this]()
				{
					if(SelectedEntry) FPlatformApplicationMisc::ClipboardCopy(*SelectedEntry->SourceLocation);
				})]
				+ SHorizontalBox::Slot().AutoWidth()
				[Action(LOCTEXT("CopyKey","Copy key"),[this](){if(SelectedEntry)FPlatformApplicationMisc::ClipboardCopy(*(SelectedEntry->Namespace+TEXT(".")+SelectedEntry->Key));})]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SAssignNew(HUDPreview, SEELocHUDPreview)
				.Heading_Lambda([this](){return SelectedEntry?SelectedEntry->Namespace:FString();})
				.SourceText_Lambda([this](){return SelectedEntry?SelectedEntry->SourceText:FString();})
				.TranslationText_Lambda([this](){return EditorText;})
				.Culture_Lambda([this](){return SelectedCulture;})
				.PseudoType_Lambda([this](){return PseudoType;})
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,10,0,5)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Caption(LOCTEXT("Source","SOURCE"))]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SComboButton).OnGetMenuContent_Lambda([this](){return MakeCultureMenu(true);})
					.ButtonContent()[SNew(STextBlock).Text(LOCTEXT("Compare","Compare"))]
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4,0,0,0)
				[
					SNew(SComboButton).OnGetMenuContent(this,&SEELocalizationWorkbenchPanel::MakePreviewMenu)
					.ButtonContent()[SNew(STextBlock).Text(LOCTEXT("Stress","Pseudo"))]
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[SNew(STextBlock).AutoWrapText(true).Text_Lambda([this](){return SelectedEntry?FText::FromString(SelectedEntry->SourceText):FText::GetEmpty();})]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Warning).Text_Lambda([this]()
				{
					const auto* Value=SelectedEntry?SelectedEntry->Translations.Find(SelectedCulture):nullptr;
					return Value && Value->State==EEELocEntryState::Stale ? FText::Format(LOCTEXT("Previous","Previous source · {0}"),FText::FromString(Value->StaleSourceText)):FText::GetEmpty();
				})
				.Visibility_Lambda([this](){const auto* Value=SelectedEntry?SelectedEntry->Translations.Find(SelectedCulture):nullptr;return Value && Value->State==EEELocEntryState::Stale?EVisibility::Visible:EVisibility::Collapsed;})
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Accent)
				.Visibility_Lambda([this](){return CompareCulture.IsEmpty() && PseudoType==EEELocPseudoType::None ? EVisibility::Collapsed:EVisibility::Visible;})
				.Text_Lambda([this]()
				{
					if(!SelectedEntry)return FText::GetEmpty();
					if(PseudoType!=EEELocPseudoType::None)return FText::FromString(EELocPseudo::Transform(SelectedEntry->SourceText,PseudoType));
					return FText::FromString(CompareCulture + TEXT("  ·  ") + SelectedEntry->Translations.FindRef(CompareCulture).Text);
				})
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,12,0,5)
			[
				SNew(STextBlock).Font(FAppStyle::GetFontStyle("SmallFontBold"))
				.ColorAndOpacity_Lambda([this](){return FSlateColor(PreferredLength>0 && EditorText.Len()>PreferredLength ? Warning : Muted);})
				.Text_Lambda([this]()
				{
					if (PreferredLength > 0)
						return FText::Format(LOCTEXT("Limit","TRANSLATION    {0}     ·     {1} / {2}"), FText::FromString(SelectedCulture),EditorText.Len(),PreferredLength);
					return FText::Format(LOCTEXT("Length","TRANSLATION    {0}     ·     {1} characters"),FText::FromString(SelectedCulture),EditorText.Len());
				})
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).MinDesiredHeight(86).MaxDesiredHeight(190)
				[
					SAssignNew(Editor,SMultiLineEditableTextBox).AutoWrapText(true)
					.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type)
					{
						if(!bLoading && Detail==EDetail::Context)RebuildDetails();
					})
					.IsReadOnly_Lambda([this](){return !CanEdit(SelectedEntry,SelectedCulture);})
					.HintText(LOCTEXT("Type","Enter translation…"))
					.OnTextChanged_Lambda([this](const FText& Value)
					{
						UpdateBuffer(Value.ToString(), true);
					})
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)[SAssignNew(TokenBox,SVerticalBox)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
				[
					SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton").Text(LOCTEXT("Undo", "↶ Undo"))
					.IsEnabled_Lambda([this](){return !TextHistory.Previous.IsEmpty() && CanEdit(SelectedEntry,SelectedCulture);})
					.OnClicked_Lambda([this](){UndoText(false);return FReply::Handled();})
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
				[
					SNew(SButton).ButtonStyle(FAppStyle::Get(),"SimpleButton").Text(LOCTEXT("Redo","↷ Redo"))
					.IsEnabled_Lambda([this](){return !TextHistory.Next.IsEmpty() && CanEdit(SelectedEntry,SelectedCulture);})
					.OnClicked_Lambda([this](){UndoText(true);return FReply::Handled();})
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,6)[SAssignNew(FindingsBox,SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0,0,5,0)
				[
					SNew(SComboButton).OnGetMenuContent(this,&SEELocalizationWorkbenchPanel::MakeReviewMenu)
					.ButtonContent()[SNew(STextBlock).Text_Lambda([this]()
					{
						if(!SelectedEntry)return FText::GetEmpty();
						const auto State=EditorText!=SelectedEntry->Translations.FindRef(SelectedCulture).Text?EEELocReviewState::Draft:ReviewStore->GetRecord(*SelectedEntry,SelectedCulture).State;
						return State==EEELocReviewState::None?LOCTEXT("Review","Review"):ReviewName(State);
					})]
				]
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SNew(SButton).ButtonStyle(FAppStyle::Get(),"PrimaryButton").HAlign(HAlign_Center)
					.IsEnabled_Lambda([this](){return bEditorValid && CanEdit(SelectedEntry,SelectedCulture);})
					.Text(LOCTEXT("Approve","Approve & next")).ToolTipText(LOCTEXT("ApproveTip","Approve and move to the next pending translation (Ctrl+Enter)"))
					.OnClicked_Lambda([this](){ApproveAndAdvance();return FReply::Handled();})
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)[Action(LOCTEXT("Suggestions","Suggestions"),[this](){ShowSuggestions();})]
				+ SHorizontalBox::Slot().FillWidth(1)[Action(LOCTEXT("Usage","Open usage"),[this]()
				{
					if (SelectedEntry && !EELocContextWidgets::ChooseUsage(*SelectedEntry, AsShared()))
						Report(LOCTEXT("NoticeNoeditoravailable", "No editor available for this location.").ToString(), true);
				})]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,5)[Tabs]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(DetailBox,SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,5)
			[
				SNew(SHorizontalBox).Visibility_Lambda([this](){return Detail==EDetail::Notes?EVisibility::Visible:EVisibility::Collapsed;})
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SAssignNew(CommentBox,SEditableTextBox)
					.IsEnabled_Lambda([this](){return CanEdit(SelectedEntry,SelectedCulture);})
					.HintText(LOCTEXT("Comment","Review note…"))
					.OnTextChanged_Lambda([this](const FText& Value){if(!bLoading){NoteDraft=Value.ToString();++EditRevision;}})
					.OnTextCommitted_Lambda([this](const FText&,ETextCommit::Type Type){if(Type==ETextCommit::OnEnter)AddNote();})
				]
				+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Add","Add"),[this](){AddNote();})]
			]
		]
	];
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakePreviewMenu()
{
	FMenuBuilder Menu(true, nullptr);
	for (auto Type : EELocPseudo::AllTypes)
	{
		Menu.AddMenuEntry(EELocPseudo::TypeToLabel(Type), FText::GetEmpty(), FSlateIcon(),
		                  FUIAction(FExecuteAction::CreateSPLambda(this, [this, Type]() { PseudoType = Type; })));
	}
	return Menu.MakeWidget();
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeCultureMenu(bool bCompare)
{
	FMenuBuilder Menu(true, nullptr);
	if (bCompare)
	{
		Menu.AddMenuEntry(LOCTEXT("NoCompare", "Close comparison"), FText::GetEmpty(), FSlateIcon(),
		                  FUIAction(FExecuteAction::CreateSPLambda(this,
		                                                           [this]()
		                                                           {
			                                                           CompareCulture.Reset();
			                                                           PseudoType = EEELocPseudoType::None;
		                                                           })));
	}
	for (const auto& Culture : Session->GetForeignCultures())
	{
		if (bCompare && Culture == SelectedCulture)
			continue;
		Menu.AddMenuEntry(EELocSlate::CultureLabel(Culture), FText::GetEmpty(), FSlateIcon(),
		                  FUIAction(FExecuteAction::CreateSPLambda(this,
		                                                           [this, Culture, bCompare]()
		                                                           {
			                                                           if (bCompare)
			                                                           {
				                                                           CompareCulture = Culture;
				                                                           PseudoType = EEELocPseudoType::None;
			                                                           }
			                                                           else
				                                                           SelectCulture(Culture);
		                                                           })));
	}
	return Menu.MakeWidget();
}

void SEELocalizationWorkbenchPanel::LoadEditor()
{
	TGuardValue<bool> Guard(bLoading, true);
	TokenBox->ClearChildren();
	TextHistory.Reset();
	PreferredLength = SelectedEntry ? EELocLayout::PreferredLength(*SelectedEntry, SelectedCulture) : 0;
	ContextAsset.Reset();
	if (HUDPreview) HUDPreview->SelectEntry(SelectedEntry.Get(), SelectedCulture, Session->GetNativeCulture());
	EditorText = SelectedEntry ? SelectedEntry->Translations.FindRef(SelectedCulture).Text : FString();
	Editor->SetText(FText::FromString(EditorText));
	NoteDraft.Reset();
	CommentBox->SetText(FText::GetEmpty());
	CheckEditor();
	if (SelectedEntry)
	{
		ContextAsset = FEELocContextProviderRegistry::Get().RequestAsset(
		    *SelectedEntry, FSimpleDelegate::CreateSP(this, &SEELocalizationWorkbenchPanel::RebuildDetails));
		auto Tokens = FEELocValidator::ProtectedTokens(SelectedEntry->SourceText);
		if (Tokens.IsEmpty())
		{
			TokenBox->AddSlot().AutoHeight().HAlign(HAlign_Left)
			[EELocSlate::Action(LOCTEXT("UseSource", "Copy source"), [this]()
			{
				if (SelectedEntry) UpdateBuffer(SelectedEntry->SourceText);
			})];
		}
		else
		{
			TSet<FString> Seen;
			for (const auto& Token : Tokens)
			{
				if (Seen.Contains(Token))
					continue;
				Seen.Add(Token);
				TokenBox->AddSlot().AutoHeight().HAlign(HAlign_Left)
				[EELocSlate::Action(FText::FromString(TEXT("+  ") + Token), [this, Token](){InsertAtCursor(Token);})];
			}
		}
	}
	RebuildDetails();
}

// Programmatic SetText may notify synchronously or on a later tick. Own the edit exactly once.
void SEELocalizationWorkbenchPanel::UpdateBuffer(FString Value, bool bFromEditor, bool bRestoringText)
{
	if (bLoading || !CanEdit(SelectedEntry, SelectedCulture) || EditorText.Equals(Value, ESearchCase::CaseSensitive))
		return;
	if (!bRestoringText) TextHistory.Remember(EditorText);
	EditorText = MoveTemp(Value);
	++EditRevision;
	if (!bFromEditor) Editor->SetText(FText::FromString(EditorText));
	CheckEditor();
	// Undoing to the original before the timer fires must also withdraw a live draft finding
	// when focus immediately moves to another row and no Stage operation is necessary.
	if (bValidated && EditorText.Equals(SelectedEntry->Translations.FindChecked(SelectedCulture).Text, ESearchCase::CaseSensitive))
		ChangedIssueCells.FindOrAdd(SelectedCulture).Add(SelectedEntry);
	if (bValidated && !bPendingRefresh)
	{
		bPendingRefresh = true;
		RegisterActiveTimer(0.16f, FWidgetActiveTimerDelegate::CreateSP(this, &SEELocalizationWorkbenchPanel::RefreshDraftFindings));
	}
}

void SEELocalizationWorkbenchPanel::CheckEditor()
{
	TArray<FEELocIssue> Findings;
	bEditorValid = SelectedEntry && FEELocValidator::Get().ValidateCandidate(SelectedEntry, SelectedCulture, EditorText, Findings);
	LiveErrors = LiveWarnings = 0;
	for (const auto& Issue : Findings)
	{
		if (Issue.Severity == EEELocIssueSeverity::Error) ++LiveErrors;
		else ++LiveWarnings;
	}
	bHasWarnings = LiveWarnings != 0;
	InlineMessage = EditorText.TrimStartAndEnd().IsEmpty() ? LOCTEXT("NoticeTranslationmissing", "Translation missing").ToString() : LOCTEXT("NoticeFormatcheckspassed", "Format checks passed").ToString();
	if (!Findings.IsEmpty())
	{
		const FEELocIssue* Error = Findings.FindByPredicate([](const FEELocIssue& I) { return I.Severity == EEELocIssueSeverity::Error; });
		InlineMessage = Error ? Error->Message : Findings[0].Message;
	}
	PaintFindings(Findings);
}

// Keep validation responsive without re-indexing an entire project's findings on each keystroke.
// Only the draft cell changes. Saving and release still validate staged values independently.
EActiveTimerReturnType SEELocalizationWorkbenchPanel::RefreshDraftFindings(double, float)
{
	bPendingRefresh = false;
	ApplyPendingIssues();
	if (!bValidated || !Session->Contains(SelectedEntry))
		return EActiveTimerReturnType::Stop;
	const auto* Cell = SelectedEntry->Translations.Find(SelectedCulture);
	if (!Cell) return EActiveTimerReturnType::Stop;
	if (!EditorText.Equals(Cell->Text, ESearchCase::CaseSensitive))
	{
		Issues.RemoveAll([this](const FIssue& Item){return Item->Entry == SelectedEntry && Item->Culture == SelectedCulture;});
		TArray<FEELocIssue> Findings;
		FEELocValidator::Get().ValidateCandidate(SelectedEntry, SelectedCulture, EditorText, Findings);
		for (auto& Finding : Findings)
			Issues.Add(MakeShared<FEELocIssue>(MoveTemp(Finding)));
		RebuildIssueList();
	}
	return EActiveTimerReturnType::Stop;
}

void SEELocalizationWorkbenchPanel::RebuildDetails()
{
	using namespace EELocSlate;
	DetailBox->ClearChildren();
	if(!SelectedEntry)return;
	auto Show=[this](const FString& Title,const FString& Value)
	{
		DetailBox->AddSlot().AutoHeight().Padding(0,6,0,2)[Caption(FText::FromString(Title),Accent)];
		DetailBox->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Value)).AutoWrapText(true)];
	};
	const auto& Entry=*SelectedEntry;
	const auto Record=ReviewStore->GetRecord(Entry,SelectedCulture);
	switch(Detail)
	{
	case EDetail::Context:
	{
		FEELocContext Context;
		Context.Culture=SelectedCulture;
		Context.TranslationText=EditorText;
		Context.Add(LOCTEXT("NoticeLocation", "Location").ToString(),Entry.SourceLocation);
		Context.Add(LOCTEXT("NoticeWidgetlayout", "Widget layout").ToString(),EELocLayout::Describe(Entry,SelectedCulture,EditorText));
		FEELocContextProviderRegistry::Get().BuildContext(Entry,Context);
		if (!Context.SubtitleCues.IsEmpty())
			DetailBox->AddSlot().AutoHeight()[EELocContextWidgets::VoiceTransport(Context)];
		for(const auto& Field:Context.Fields) Show(Field.Label,Field.Value);
		break;
	}
	case EDetail::Glossary:
	{
		DetailBox->AddSlot().AutoHeight().HAlign(HAlign_Left)
			[Action(LOCTEXT("BrowseTerms","Browse full glossary…"),[this](){ShowGlossary();})];
		const auto Terms = FEEGlossaryValidationRule::GetTerms(Entry,SelectedCulture,false);
		if (Terms.IsEmpty()) DetailBox->AddSlot().AutoHeight()[Caption(LOCTEXT("NoMatches","No matching terms."))];
		for (const auto& Term : Terms)
		{
			Show(Term.Source, Term.Description);
			if (Term.Preferred.IsEmpty()) continue;
			const FString Preferred = Term.Preferred;
			if (CanEdit(SelectedEntry,SelectedCulture))
				DetailBox->AddSlot().AutoHeight().HAlign(HAlign_Left)
					[Action(FText::FromString(TEXT("+  ") + Preferred),[this,Preferred](){InsertAtCursor(Preferred);})];
			else
				DetailBox->AddSlot().AutoHeight()[Caption(FText::FromString(Preferred))];
		}
		break;
	}
	case EDetail::Notes:
		Show(LOCTEXT("NoticeReviewnotes", "Review notes").ToString(),Record.Comments.IsEmpty()?FString(LOCTEXT("NoticeNonotesyet", "No notes yet.").ToString()):FString::Join(Record.Comments,TEXT("\n")));
		break;
	case EDetail::History:
		Show(LOCTEXT("NoticeReviewer", "Reviewer").ToString(),Record.Reviewer);
		Show(LOCTEXT("NoticeReviewedsource", "Reviewed source").ToString(),Record.SourceTextAtReview);
		Show(LOCTEXT("NoticeReviewedtranslation", "Reviewed translation").ToString(),Record.TranslationTextAtReview);
		Show(LOCTEXT("NoticeOndisk", "On disk").ToString(),Session->GetSavedTranslation(SelectedEntry,SelectedCulture).Text);
		if(CanEdit(SelectedEntry,SelectedCulture))
		{
			DetailBox->AddSlot().AutoHeight().HAlign(HAlign_Left)
			[Action(LOCTEXT("RestoreSaved","Restore saved text"),[this]()
			{
				if(CanEdit(SelectedEntry,SelectedCulture))
					UpdateBuffer(Session->GetSavedTranslation(SelectedEntry,SelectedCulture).Text);
			})];
		}
		for (int32 Index = Record.History.Num() - 1; Index >= 0; --Index)
		{
			const auto& Event = Record.History[Index];
			const FString Heading = Event.Utc + TEXT(" · ") + Event.Actor + TEXT(" · ") + Event.Action + TEXT(" · ") + Event.State +
				(Event.Provider.IsEmpty() ? FString() : TEXT(" · ") + Event.Provider);
			Show(Heading, Event.Source + TEXT("\n") + Event.Text);
			if (CanEdit(SelectedEntry, SelectedCulture) && Event.Source.Equals(Entry.SourceText, ESearchCase::CaseSensitive))
			{
				const FString Value = Event.Text;
				DetailBox->AddSlot().AutoHeight().HAlign(HAlign_Left)
				[Action(LOCTEXT("RestoreEvent","Restore as draft"),[this,Value]()
				{
					if (CanEdit(SelectedEntry,SelectedCulture)) UpdateBuffer(Value);
				})];
			}
		}
		if(const auto* Previous=History.Find(Entry.GetIdentity()+SelectedCulture))
		{
			for(const auto& Value:*Previous)
			{
				Show(LOCTEXT("NoticePreviousedit", "Previous edit").ToString(),Value);
				if(CanEdit(SelectedEntry,SelectedCulture))
				{
					DetailBox->AddSlot().AutoHeight().HAlign(HAlign_Left)
					[Action(LOCTEXT("RestorePrior","Use this text"),[this,Value]()
					{
						if(CanEdit(SelectedEntry,SelectedCulture))UpdateBuffer(Value);
					})];
				}
			}
		}
		break;
	}
}

void SEELocalizationWorkbenchPanel::HandleSelectionChanged(FEntry Entry, ESelectInfo::Type Info)
{
	if (bLoading)
		return;
	if (!Entry || !EntryList->IsItemSelected(Entry))
		Entry = EntryList->GetNumItemsSelected() > 0 ? EntryList->GetSelectedItems()[0] : FEntry();
	if (Entry == SelectedEntry)
		return;
	const bool bChanged =
	    !NoteDraft.IsEmpty() ||
	    (SelectedEntry && !SelectedEntry->Translations.FindRef(SelectedCulture).Text.Equals(EditorText, ESearchCase::CaseSensitive));
	if (!FlushEditor())
	{
		TGuardValue<bool> Guard(bLoading, true);
		if (SelectedEntry)
			EntryList->SetSelection(SelectedEntry);
		return;
	}
	ApplyPendingIssues();
	SelectedEntry = Session->Contains(Entry) ? Entry : FEntry();
	LoadEditor();
	if (bChanged)
	{
		if (View == EView::Issues || View == EView::InReview || View == EView::Changed)
		{
			RefreshFilteredEntries();
			return;
		}
		EntryList->RebuildList();
		RebuildNavigation();
	}
}

#undef LOCTEXT_NAMESPACE
#endif
