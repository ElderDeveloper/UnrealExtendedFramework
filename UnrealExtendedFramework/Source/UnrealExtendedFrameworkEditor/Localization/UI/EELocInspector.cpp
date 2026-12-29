// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "EELocSlate.h"
#include "SEELocHUDPreview.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Localization/Context/EELocalizationContextProvider.h"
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
				[Action(LOCTEXT("CopyKey","Copy key"),[this](){if(SelectedEntry)FPlatformApplicationMisc::ClipboardCopy(*(SelectedEntry->Namespace+TEXT(".")+SelectedEntry->Key));})]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SEELocHUDPreview)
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
				SNew(STextBlock).Font(FAppStyle::GetFontStyle("SmallFontBold")).ColorAndOpacity(Muted)
				.Text_Lambda([this](){return FText::Format(LOCTEXT("Length","TRANSLATION    {0}     ·     {1} characters"),FText::FromString(SelectedCulture),EditorText.Len());})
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
						if(!bLoading && CanEdit(SelectedEntry,SelectedCulture))
						{
							EditorText=Value.ToString();
							CheckEditor();
							InvalidateIssues();
						}
					})
				]
			]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(TokenBox,SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,6)
			[
				SNew(STextBlock).AutoWrapText(true)
				.Text_Lambda([this](){return FText::FromString(InlineMessage);})
				.ColorAndOpacity_Lambda([this](){return FSlateColor(!bEditorValid?Negative:bHasWarnings?Warning:Positive);})
			]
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
						return State==EEELocReviewState::None?LOCTEXT("Review","Review"):FText::FromString(FEELocReviewStore::ReviewStateToString(State));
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
				+ SHorizontalBox::Slot().FillWidth(1)[Action(LOCTEXT("Usage","Open usage"),[this](){if(SelectedEntry && !FEELocContextProviderRegistry::Get().OpenUsage(*SelectedEntry))Report(TEXT("No editor available for this location."),true);})]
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
		Menu.AddMenuEntry(FText::FromString(Culture), FText::GetEmpty(), FSlateIcon(),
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
	ContextAsset.Reset();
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
			TokenBox->AddSlot().AutoHeight().HAlign(HAlign_Left)[EELocSlate::Action(LOCTEXT("UseSource", "Copy source"),
			                                                                        [this]()
			                                                                        {
				                                                                        if (CanEdit(SelectedEntry, SelectedCulture))
					                                                                        Editor->SetText(
					                                                                            FText::FromString(SelectedEntry->SourceText));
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
				TokenBox->AddSlot().AutoHeight().HAlign(HAlign_Left)[EELocSlate::Action(FText::FromString(TEXT("+  ") + Token),
				                                                                        [this, Token]()
				                                                                        {
					                                                                        if (CanEdit(SelectedEntry, SelectedCulture))
					                                                                        {
						                                                                        FSlateApplication::Get().SetKeyboardFocus(
						                                                                            Editor, EFocusCause::SetDirectly);
						                                                                        Editor->InsertTextAtCursor(Token);
					                                                                        }
				                                                                        })];
			}
		}
	}
	RebuildDetails();
}

void SEELocalizationWorkbenchPanel::CheckEditor()
{
	TArray<FEELocIssue> Findings;
	bEditorValid = SelectedEntry && FEELocValidator::Get().ValidateCandidate(SelectedEntry, SelectedCulture, EditorText, Findings);
	bHasWarnings = !Findings.IsEmpty();
	InlineMessage = EditorText.TrimStartAndEnd().IsEmpty() ? TEXT("Translation missing") : TEXT("Format checks passed");
	if (!Findings.IsEmpty())
	{
		const FEELocIssue* Error = Findings.FindByPredicate([](const FEELocIssue& I) { return I.Severity == EEELocIssueSeverity::Error; });
		InlineMessage = Error ? Error->Message : Findings[0].Message;
	}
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
		Context.Add(TEXT("Location"),Entry.SourceLocation);
		Context.Add(TEXT("Widget layout"),EELocLayout::Describe(Entry,SelectedCulture,EditorText));
		FEELocContextProviderRegistry::Get().BuildContext(Entry,Context);
		for(const auto& Field:Context.Fields) Show(Field.Label,Field.Value);
		break;
	}
	case EDetail::Glossary:
	{
		const auto Notes=FEEGlossaryValidationRule::GetNotes(Entry.SourceText,SelectedCulture,Entry.Namespace,Entry.TargetName);
		Show(TEXT("Project terms"),Notes.IsEmpty()?FString(TEXT("No matching terms.")):FString::Join(Notes,TEXT("\n")));
		break;
	}
	case EDetail::Notes:
		Show(TEXT("Review notes"),Record.Comments.IsEmpty()?FString(TEXT("No notes yet.")):FString::Join(Record.Comments,TEXT("\n")));
		break;
	case EDetail::History:
		Show(TEXT("Reviewer"),Record.Reviewer);
		Show(TEXT("Reviewed source"),Record.SourceTextAtReview);
		Show(TEXT("Reviewed translation"),Record.TranslationTextAtReview);
		Show(TEXT("On disk"),Session->GetSavedTranslation(SelectedEntry,SelectedCulture).Text);
		if(CanEdit(SelectedEntry,SelectedCulture))
		{
			DetailBox->AddSlot().AutoHeight().HAlign(HAlign_Left)
			[Action(LOCTEXT("RestoreSaved","Restore saved text"),[this]()
			{
				if(CanEdit(SelectedEntry,SelectedCulture))
					Editor->SetText(FText::FromString(Session->GetSavedTranslation(SelectedEntry,SelectedCulture).Text));
			})];
		}
		if(const auto* Previous=History.Find(Entry.GetIdentity()+SelectedCulture))
		{
			for(const auto& Value:*Previous)
			{
				Show(TEXT("Previous edit"),Value);
				if(CanEdit(SelectedEntry,SelectedCulture))
				{
					DetailBox->AddSlot().AutoHeight().HAlign(HAlign_Left)
					[Action(LOCTEXT("RestorePrior","Use this text"),[this,Value]()
					{
						if(CanEdit(SelectedEntry,SelectedCulture))Editor->SetText(FText::FromString(Value));
					})];
				}
			}
		}
		break;
	}
}

void SEELocalizationWorkbenchPanel::HandleSelectionChanged(FEntry Entry, ESelectInfo::Type Info)
{
	if (bLoading || Entry == SelectedEntry)
		return;
	if (!Entry && EntryList->GetNumItemsSelected() > 0)
	{
		Entry = EntryList->GetSelectedItems()[0];
	}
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
	SelectedEntry = Session->Contains(Entry) ? Entry : FEntry();
	LoadEditor();
	if (bChanged)
	{
		EntryList->RebuildList();
		RebuildNavigation();
	}
}

#undef LOCTEXT_NAMESPACE
#endif
