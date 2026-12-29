// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "EELocSlate.h"
#include "EELocWorkbenchCommands.h"
#include "Framework/Commands/UICommandList.h"
#include "Localization/Pipeline/EELocOperations.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Misc/MessageDialog.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "EELocCommands"

void SEELocalizationWorkbenchPanel::Report(const FString& Message, bool bError)
{
	LastError = bError ? Message : FString();
	StatusNote = bError ? FString() : Message;
}

bool SEELocalizationWorkbenchPanel::Confirm(const FText& Title,const FString& DetailText,const FText& ActionText)
{
	auto Dialog=SNew(SWindow).Title(Title).ClientSize(FVector2D(620,420)).SupportsMaximize(false).SupportsMinimize(false);
	TWeakPtr<SWindow> WeakWindow=Dialog;
	auto Accepted=MakeShared<bool>(false);
	Dialog->SetContent(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1).Padding(16)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()[SNew(STextBlock).Text(FText::FromString(DetailText)).AutoWrapText(true)]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(14)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[EELocSlate::Action(LOCTEXT("Cancel","Cancel"),[WeakWindow](){if(auto W=WeakWindow.Pin())W->RequestDestroyWindow();})]
			+ SHorizontalBox::Slot().AutoWidth().Padding(6,0)
			[EELocSlate::Action(ActionText,[WeakWindow,Accepted](){if(auto W=WeakWindow.Pin()){*Accepted=true;W->RequestDestroyWindow();}},true)]
		]);
	FSlateApplication::Get().AddModalWindow(Dialog,AsShared());
	return *Accepted;
}

bool SEELocalizationWorkbenchPanel::Stage(const FEntry& Entry, const FString& Culture, const FString& Text, EEELocReviewState State, const FString& Provider)
{
	if (!CanEdit(Entry, Culture))
		return false;
	const FString Before = Entry->Translations.FindChecked(Culture).Text;
	FString Error;
	if (!Session->SetTranslation(Entry, Culture, Text, Error))
	{
		Report(Error, true);
		return false;
	}
	auto& Prior = History.FindOrAdd(Entry->GetIdentity() + Culture);
	Prior.Insert(Before, 0);
	if (Prior.Num() > 10)
		Prior.Pop();
	const bool bRecorded = ReviewStore->SetState(*Entry, Culture, Text.IsEmpty() ? EEELocReviewState::None : State,
		FString(), Entry->SourceText, Provider, &Before);
	RefreshCellIssues(Entry, Culture);
	return bRecorded;
}

bool SEELocalizationWorkbenchPanel::FlushEditor()
{
	if (!SelectedEntry)
		return true;
	const auto* Live = SelectedEntry->Translations.Find(SelectedCulture);
	if (Live && !EditorText.Equals(Live->Text, ESearchCase::CaseSensitive) && !Stage(SelectedEntry, SelectedCulture, EditorText))
		return false;
	if (!NoteDraft.TrimStartAndEnd().IsEmpty())
	{
		if (!ReviewStore->AddComment(*SelectedEntry, SelectedCulture,
		                             FString::Printf(TEXT("%s · %s"), FPlatformProcess::UserName(), *NoteDraft)))
		{
			Report(LOCTEXT("NoticeCannotsavea", "Cannot save a note for this locked or unavailable entry.").ToString(), true);
			return false;
		}
		++EditRevision;
	}
	NoteDraft.Reset();
	TGuardValue<bool> Guard(bLoading, true);
	CommentBox->SetText(FText::GetEmpty());
	return true;
}

void SEELocalizationWorkbenchPanel::AddNote()
{
	if (!NoteDraft.IsEmpty() && FlushEditor())
	{
		ApplyPendingIssues();
		RebuildDetails();
		RebuildNavigation();
		EntryList->RebuildList();
	}
}

bool SEELocalizationWorkbenchPanel::SaveChanges()
{
	if (bBusy || !FlushEditor())
		return false;
	if (!IsDirty())
		return true;
	FString Diff = ReviewStore->GetMigrationNotice();
	int32 Count = 0, Invalid = 0;
	for (const auto& Entry : Session->GetEntries())
	{
		for (const auto& Culture : Session->GetForeignCultures())
		{
			const bool bMapping = ReviewStore->HasPendingMapping(*Entry, Culture);
			if (!Changed(Entry, Culture) && !bMapping) continue;
			++Count;
			TArray<FEELocIssue> Findings;
			if (!FEELocValidator::Get().ValidateCandidate(Entry, Culture, Entry->Translations.FindChecked(Culture).Text, Findings))
				++Invalid;
			const auto Old = ReviewStore->GetSavedRecord(*Entry, Culture);
			const auto New = ReviewStore->GetRecord(*Entry, Culture);
			Diff += FString::Printf(TEXT("\n%s.%s   ·   %s\n"), *Entry->Namespace, *Entry->Key, *Culture);
			if (bMapping)
				Diff += TEXT("Legacy review → ") + EELocSlate::ReviewName(New.State).ToString() + TEXT(" · ") + Entry->SourceLocation +
					TEXT("\n") + Entry->GetMetadataIdentity() + TEXT("\n");
			if (Session->IsDirty(Entry, Culture))
			{
				Diff += TEXT("−  ") + Session->GetSavedTranslation(Entry, Culture).Text + TEXT("\n+  ") +
				        Entry->Translations.FindRef(Culture).Text + TEXT("\n");
			}
			if (!(Old == New))
			{
				Diff += EELocSlate::ReviewName(Old.State).ToString() + TEXT(" → ") + EELocSlate::ReviewName(New.State).ToString() +
				        TEXT("\n");
				for (int32 Index = Old.Comments.Num(); Index < New.Comments.Num(); ++Index)
					Diff += TEXT("+  ") + New.Comments[Index] + TEXT("\n");
			}
		}
	}
	if (Diff.IsEmpty())
		Diff = TEXT("Upgrade the review file to version 2. A backup will be retained.");
	if (Invalid)
		Diff = FText::Format(LOCTEXT("InvalidDrafts", "{0} pending cells have errors or missing text. Saving does not approve them."), Invalid).ToString() + TEXT("\n\n") + Diff;
	if (!Confirm(FText::Format(LOCTEXT("SaveTitle", "Review changes · {0} cells"), Count), Diff, LOCTEXT("Save", "Save changes")))
		return false;
	FString Error;
	for (;;)
	{
		{
			EELocPipeline::FOperationScope Scope(SelectedTarget);
			if (!Scope)
			{
				Report(LOCTEXT("NoticeAnotherlocalizationoperation", "Another localization operation is active. Edits remain pending.").ToString(), true);
				return false;
			}
			TGuardValue<bool> Guard(bBusy, true);
			if (Session->SaveChanges(*ReviewStore, Error)) break;
		}
		if (!SaveFailure(Error)) return false;
		Error.Reset();
	}
	ClearAutosave();
	NavigationRevision = MAX_uint64;
	Report(LOCTEXT("NoticeSavedarchivesand", "Saved archives and review information.").ToString());
	RefreshFilteredEntries();
	return true;
}

bool SEELocalizationWorkbenchPanel::ResolvePendingChanges()
{
	if (!IsDirty())
		return true;
	const auto Reply = FMessageDialog::Open(EAppMsgType::YesNoCancel,
	                                        LOCTEXT("Pending", "Save pending translations, notes and review changes?\n\nYes opens the changes "
	                                                           "for review. No discards them when you leave. Cancel stays here."));
	return Reply == EAppReturnType::No || (Reply == EAppReturnType::Yes && SaveChanges());
}

bool SEELocalizationWorkbenchPanel::CanClose()
{
	// A later tab may veto the global close request.
	return !bBusy && !bRecoveryDialog && ResolvePendingChanges();
}

void SEELocalizationWorkbenchPanel::OnClosed()
{
	bClosing = true;
	ClearAutosave();
	CancelDrafts();
}

void FEELocWorkbenchCommands::RegisterCommands()
{
	UI_COMMAND(Save, "Save changes", "Review and save pending edits", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control, EKeys::S));
	UI_COMMAND(Search, "Find", "Focus the search field", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control, EKeys::K));
	UI_COMMAND(Validate, "Validate", "Check all cultures", EUserInterfaceActionType::Button, FInputChord(EKeys::F7));
	UI_COMMAND(Help, "Shortcuts", "Show keyboard shortcuts", EUserInterfaceActionType::Button, FInputChord(EKeys::F1));
	UI_COMMAND(Previous, "Previous row", "Edit the previous row", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Alt, EKeys::Up));
	UI_COMMAND(Next, "Next row", "Edit the next row", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Alt, EKeys::Down));
	UI_COMMAND(Back, "Previous view", "Return to the view before visiting a finding", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Alt, EKeys::Left));
}

void SEELocalizationWorkbenchPanel::InitCommands()
{
	Commands = MakeShared<FUICommandList>();
	if (!FEELocWorkbenchCommands::IsRegistered()) FEELocWorkbenchCommands::Register();
	const auto& Bindings = FEELocWorkbenchCommands::Get();
	Commands->MapAction(Bindings.Save, FExecuteAction::CreateSPLambda(this, [this](){ SaveChanges(); }));
	Commands->MapAction(Bindings.Search, FExecuteAction::CreateSPLambda(this, [this]()
	{
		ShowGrid();
		FSlateApplication::Get().SetKeyboardFocus(SearchBox, EFocusCause::SetDirectly);
	}));
	Commands->MapAction(Bindings.Validate, FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::RunValidation));
	Commands->MapAction(Bindings.Help, FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::ShowShortcuts));
	Commands->MapAction(Bindings.Back, FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::RestoreView),
		FCanExecuteAction::CreateSPLambda(this, [this](){ return PreviousView.IsSet(); }));
	Commands->MapAction(Bindings.Previous, FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::Navigate, -1, false));
	Commands->MapAction(Bindings.Next, FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::Navigate, 1, false));
}

FReply SEELocalizationWorkbenchPanel::OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& Key)
{
	if (!Session->IsOpen() || bBusy)
		return FReply::Unhandled();
	const bool bControl = Key.IsControlDown() || Key.IsCommandDown();
	if (Commands && Commands->ProcessCommandBindings(Key)) return FReply::Handled();
	if (bControl && Key.GetKey() == EKeys::Enter)
	{
		if (CommentBox->HasKeyboardFocus() || CommentBox->HasFocusedDescendants())
			AddNote();
		else if (Editor->HasKeyboardFocus() || Editor->HasFocusedDescendants() || EntryList->HasKeyboardFocus())
		{
			if (!Key.IsRepeat())
				ApproveAndAdvance();
		}
		else
			return FReply::Unhandled();
	}
	else if (Key.GetKey() == EKeys::Enter && EntryList->HasKeyboardFocus() && SelectedEntry)
	{
		ShowInspector();
		FSlateApplication::Get().SetKeyboardFocus(Editor, EFocusCause::SetDirectly);
	}
	else
		return FReply::Unhandled();
	return FReply::Handled();
}

void SEELocalizationWorkbenchPanel::Navigate(int32 Step, bool bPendingOnly)
{
	if (!FlushEditor() || FilteredEntries.IsEmpty())
		return;
	const auto Next = Adjacent(FilteredEntries, Step, bPendingOnly);
	if (Next)
		SelectedEntry = Next;
	else if (bPendingOnly)
		Report(LOCTEXT("NoticeNootherunlocked", "No other unlocked entries require review in this view.").ToString());
	RefreshFilteredEntries();
	if (SelectedEntry)
	{
		ShowInspector();
		FSlateApplication::Get().SetKeyboardFocus(Editor, EFocusCause::SetDirectly);
	}
}

void SEELocalizationWorkbenchPanel::Review(EEELocReviewState State)
{
	if (!CanEdit(SelectedEntry, SelectedCulture) || !FlushEditor())
		return;
	if (ReviewStore->SetState(*SelectedEntry, SelectedCulture, State, FPlatformProcess::UserName(), SelectedEntry->SourceText))
	{
		RefreshCellIssues(SelectedEntry, SelectedCulture);
		RefreshFilteredEntries();
	}
}

void SEELocalizationWorkbenchPanel::ApproveAndAdvance()
{
	if (!CanEdit(SelectedEntry, SelectedCulture))
		return;
	CheckEditor();
	if (!bEditorValid)
	{
		Report(InlineMessage, true);
		return;
	}
	const auto& Existing = SelectedEntry->Translations.FindChecked(SelectedCulture);
	const auto Record = ReviewStore->GetRecord(*SelectedEntry, SelectedCulture);
	const bool bStale = Existing.State == EEELocEntryState::Stale;
	if (bStale || bHasWarnings || Record.State == EEELocReviewState::MachineDraft)
	{
		const FString Prompt = (bStale ? TEXT("Previous source\n") + Existing.StaleSourceText + TEXT("\n\n") : FString()) +
		                       SelectedEntry->SourceText + TEXT("\n\n") + EditorText + TEXT("\n\n") + InlineMessage;
		if (!Confirm(LOCTEXT("Human", "Check this translation"), Prompt, LOCTEXT("Confirm", "Reviewed · approve")))
			return;
	}
	if (!FlushEditor())
		return;
	if (bStale && SelectedEntry->Translations.FindChecked(SelectedCulture).State == EEELocEntryState::Stale &&
	    !Stage(SelectedEntry, SelectedCulture, EditorText))
		return;
	if (ReviewStore->SetState(*SelectedEntry, SelectedCulture, EEELocReviewState::HumanReviewed, FPlatformProcess::UserName(),
	                          SelectedEntry->SourceText))
	{
		RefreshCellIssues(SelectedEntry, SelectedCulture);
		Navigate(1, true);
	}
}

void SEELocalizationWorkbenchPanel::ToggleLock()
{
	if (!SelectedEntry || !FlushEditor())
		return;
	if (ReviewStore->IsAmbiguous(*SelectedEntry, SelectedCulture))
	{
		ResolveReviews();
		return;
	}
	if (ReviewStore->IsLocked(*SelectedEntry, SelectedCulture))
	{
		if (!Confirm(LOCTEXT("Unlock", "Unlock translation?"), EditorText, LOCTEXT("YesUnlock", "Unlock")))
			return;
		if (!ReviewStore->Unlock(*SelectedEntry, SelectedCulture))
			Report(LOCTEXT("NoticeResolvetheambiguous", "Resolve the ambiguous review identity before unlocking.").ToString(), true);
		else
			RefreshCellIssues(SelectedEntry, SelectedCulture);
		RefreshFilteredEntries();
	}
	else if (ReviewStore->GetRecord(*SelectedEntry, SelectedCulture).IsApproved(*SelectedEntry, SelectedCulture))
		Review(EEELocReviewState::Locked);
	else
		Report(LOCTEXT("NoticeApprovethecurrent", "Approve the current translation before locking.").ToString(), true);
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeReviewMenu()
{
	FMenuBuilder Menu(true, nullptr);
	if (SelectedEntry && !ReviewStore->IsLocked(*SelectedEntry, SelectedCulture))
	{
		for (auto State : {EEELocReviewState::Draft, EEELocReviewState::NeedsContext, EEELocReviewState::NeedsNativeRewrite})
		{
			Menu.AddMenuEntry(EELocSlate::ReviewName(State), FText::GetEmpty(), FSlateIcon(),
			                  FUIAction(FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::Review, State)));
		}
	}
	const bool bLocked = SelectedEntry && ReviewStore->IsLocked(*SelectedEntry, SelectedCulture);
	Menu.AddMenuEntry(bLocked ? LOCTEXT("UnlockAction", "Unlock") : LOCTEXT("Lock", "Lock approved translation"), FText::GetEmpty(),
	                  FSlateIcon(), FUIAction(FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::ToggleLock)));
	return Menu.MakeWidget();
}

TSharedPtr<SWidget> SEELocalizationWorkbenchPanel::MakeGridContextMenu()
{
	if (!SelectedEntry)
		return nullptr;
	FMenuBuilder Menu(true, nullptr);
	Menu.AddMenuEntry(LOCTEXT("Bookmarks", "Toggle bookmarks"), FText::GetEmpty(), FSlateIcon(),
	                  FUIAction(FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::BookmarkSelection)));
	Menu.AddMenuEntry(LOCTEXT("CopySources", "Copy source to selected drafts"), FText::GetEmpty(), FSlateIcon(),
	                  FUIAction(FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::Batch, false)));
	Menu.AddMenuEntry(LOCTEXT("ClearTranslations", "Clear selected translations"), FText::GetEmpty(), FSlateIcon(),
	                  FUIAction(FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::Batch, true)));
	Menu.AddMenuEntry(LOCTEXT("Revert", "Restore selected cells from disk…"),
	                  LOCTEXT("RevertHint", "Revert pending text, status and notes to the last saved session."), FSlateIcon(),
	                  FUIAction(FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::RevertSelection)));
	return Menu.MakeWidget();
}

void SEELocalizationWorkbenchPanel::RevertSelection()
{
	if (!FlushEditor())
		return;
	FString Diff;
	TArray<FEntry> Entries;
	for (const auto& Entry : EntryList->GetSelectedItems())
	{
		if (!CanEdit(Entry, SelectedCulture) || (!Session->IsDirty(Entry, SelectedCulture) && !ReviewStore->IsDirty(*Entry, SelectedCulture)))
			continue;
		Entries.Add(Entry);
		Diff += Entry->Namespace + TEXT(".") + Entry->Key + TEXT("\n−  ") + Entry->Translations.FindChecked(SelectedCulture).Text +
		        TEXT("\n+  ") + Session->GetSavedTranslation(Entry, SelectedCulture).Text + TEXT("\n\n");
	}
	if (Entries.IsEmpty())
	{
		Report(LOCTEXT("NoticeNounlockedchanges", "No unlocked changes to restore.").ToString());
		return;
	}
	if (!Confirm(LOCTEXT("ConfirmRevert", "Discard pending text, review and notes?"), Diff, LOCTEXT("Restore", "Restore saved cells")))
		return;
	for (const auto& Entry : Entries)
		if (Session->RevertCell(Entry, SelectedCulture, *ReviewStore))
			RefreshCellIssues(Entry, SelectedCulture);
	RefreshFilteredEntries();
}

void SEELocalizationWorkbenchPanel::Batch(bool bClear)
{
	if (!FlushEditor())
		return;
	TArray<FEntry> Rows;
	FString Changes;
	for (const auto& Entry : EntryList->GetSelectedItems())
	{
		if (!CanEdit(Entry, SelectedCulture))
			continue;
		const auto& Before = Entry->Translations.FindChecked(SelectedCulture);
		if (Before.State == EEELocEntryState::Stale || ReviewStore->GetRecord(*Entry, SelectedCulture).IsApproved(*Entry, SelectedCulture))
			continue;
		const FString After = bClear ? FString() : Entry->SourceText;
		if (Before.Text.Equals(After, ESearchCase::CaseSensitive))
			continue;
		Rows.Add(Entry);
		Changes += Entry->Namespace + TEXT(".") + Entry->Key + TEXT("\n−  ") + Before.Text + TEXT("\n+  ") + After + TEXT("\n\n");
	}
	if (Rows.IsEmpty())
	{
		Report(LOCTEXT("NoticeNoeligibledrafts", "No eligible drafts. Locked, outdated and approved entries are protected.").ToString());
		return;
	}
	if (!Confirm(LOCTEXT("Batch", "Review batch changes"), Changes, LOCTEXT("Apply", "Stage changes")))
		return;
	for (const auto& Entry : Rows)
		Stage(Entry, SelectedCulture, bClear ? FString() : Entry->SourceText);
	RefreshFilteredEntries();
}
#undef LOCTEXT_NAMESPACE
#endif
