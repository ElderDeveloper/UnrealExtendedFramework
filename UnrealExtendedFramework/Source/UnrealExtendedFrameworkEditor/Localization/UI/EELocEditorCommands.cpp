// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "EELocSlate.h"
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

bool SEELocalizationWorkbenchPanel::CanEdit(const FEntry& Entry, const FString& Culture) const
{
	return Session->Contains(Entry) && Session->GetForeignCultures().Contains(Culture) && Entry->Translations.Contains(Culture) &&
	       !ReviewStore->IsLocked(*Entry, Culture);
}

bool SEELocalizationWorkbenchPanel::Changed(const FEntry& Entry, const FString& Culture) const
{
	return Session->IsDirty(Entry, Culture) || ReviewStore->IsDirty(*Entry, Culture);
}

bool SEELocalizationWorkbenchPanel::IsDirty() const
{
	return Session->HasUnsavedChanges() || ReviewStore->HasUnsavedChanges() || !NoteDraft.TrimStartAndEnd().IsEmpty() ||
	       (SelectedEntry && !EditorText.Equals(SelectedEntry->Translations.FindRef(SelectedCulture).Text, ESearchCase::CaseSensitive));
}

bool SEELocalizationWorkbenchPanel::Stage(const FEntry& Entry, const FString& Culture, const FString& Text, EEELocReviewState State)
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
	InvalidateIssues();
	return ReviewStore->SetState(*Entry, Culture, Text.IsEmpty() ? EEELocReviewState::None : State, FString(), Entry->SourceText);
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
			Report(TEXT("Cannot save a note for this locked or unavailable entry."), true);
			return false;
		}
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
	int32 Count = 0;
	for (const auto& Entry : Session->GetEntries())
	{
		for (const auto& Culture : Session->GetForeignCultures())
		{
			if (!Changed(Entry, Culture))
				continue;
			++Count;
			const auto Old = ReviewStore->GetSavedRecord(*Entry, Culture);
			const auto New = ReviewStore->GetRecord(*Entry, Culture);
			Diff += FString::Printf(TEXT("\n%s.%s   ·   %s\n"), *Entry->Namespace, *Entry->Key, *Culture);
			if (Session->IsDirty(Entry, Culture))
			{
				Diff += TEXT("−  ") + Session->GetSavedTranslation(Entry, Culture).Text + TEXT("\n+  ") +
				        Entry->Translations.FindRef(Culture).Text + TEXT("\n");
			}
			if (!(Old == New))
			{
				Diff += FEELocReviewStore::ReviewStateToString(Old.State) + TEXT(" → ") + FEELocReviewStore::ReviewStateToString(New.State) +
				        TEXT("\n");
				for (int32 Index = Old.Comments.Num(); Index < New.Comments.Num(); ++Index)
					Diff += TEXT("+  ") + New.Comments[Index] + TEXT("\n");
			}
		}
	}
	if (Diff.IsEmpty())
		Diff = TEXT("Upgrade the review file to version 2. A backup will be retained.");
	if (!Confirm(FText::Format(LOCTEXT("SaveTitle", "Review changes · {0} cells"), Count), Diff, LOCTEXT("Save", "Save changes")))
		return false;
	FString Error;
	if (!Session->SaveChanges(*ReviewStore, Error))
	{
		Report(Error, true);
		return false;
	}
	Report(TEXT("Saved archives and review information."));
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
	if (bBusy || !ResolvePendingChanges())
		return false;
	CancelDrafts();
	return true;
}

FReply SEELocalizationWorkbenchPanel::OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& Key)
{
	if (!Session->IsOpen() || bBusy)
		return FReply::Unhandled();
	const bool bControl = Key.IsControlDown() || Key.IsCommandDown();
	if (bControl && Key.GetKey() == EKeys::S)
		SaveChanges();
	else if (bControl && Key.GetKey() == EKeys::K)
		FSlateApplication::Get().SetKeyboardFocus(SearchBox, EFocusCause::SetDirectly);
	else if (Key.GetKey() == EKeys::F7)
		RunValidation();
	else if (bControl && Key.GetKey() == EKeys::Enter)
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
	else if (Key.IsAltDown() && (Key.GetKey() == EKeys::Up || Key.GetKey() == EKeys::Down))
		Navigate(Key.GetKey() == EKeys::Up ? -1 : 1);
	else if (Key.GetKey() == EKeys::Enter && EntryList->HasKeyboardFocus() && SelectedEntry)
		FSlateApplication::Get().SetKeyboardFocus(Editor, EFocusCause::SetDirectly);
	else
		return FReply::Unhandled();
	return FReply::Handled();
}

void SEELocalizationWorkbenchPanel::Navigate(int32 Step, bool bPendingOnly)
{
	if (!FlushEditor() || FilteredEntries.IsEmpty())
		return;
	const int32 Count = FilteredEntries.Num();
	int32 Start = FilteredEntries.IndexOfByKey(SelectedEntry);
	if (Start == INDEX_NONE && Step < 0)
		Start = 0;
	FEntry Next;
	for (int32 I = 1; I <= Count; ++I)
	{
		const auto& Row = FilteredEntries[(Start + 2 * Count + I * Step) % Count];
		if (Row == SelectedEntry)
			continue;
		if (!bPendingOnly || (CanEdit(Row, SelectedCulture) && !ReviewStore->GetRecord(*Row, SelectedCulture).IsApproved(*Row, SelectedCulture)))
		{
			Next = Row;
			break;
		}
	}
	if (Next)
		SelectedEntry = Next;
	else if (bPendingOnly)
		Report(TEXT("No other unlocked entries require review in this view."));
	RefreshFilteredEntries();
	if (SelectedEntry)
		FSlateApplication::Get().SetKeyboardFocus(Editor, EFocusCause::SetDirectly);
}

void SEELocalizationWorkbenchPanel::Review(EEELocReviewState State)
{
	if (!CanEdit(SelectedEntry, SelectedCulture) || !FlushEditor())
		return;
	if (ReviewStore->SetState(*SelectedEntry, SelectedCulture, State, FPlatformProcess::UserName(), SelectedEntry->SourceText))
	{
		InvalidateIssues();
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
		InvalidateIssues();
		Navigate(1, true);
	}
}

void SEELocalizationWorkbenchPanel::ToggleLock()
{
	if (!SelectedEntry || !FlushEditor())
		return;
	if (ReviewStore->IsLocked(*SelectedEntry, SelectedCulture))
	{
		if (!Confirm(LOCTEXT("Unlock", "Unlock translation?"), EditorText, LOCTEXT("YesUnlock", "Unlock")))
			return;
		if (!ReviewStore->Unlock(*SelectedEntry, SelectedCulture))
			Report(TEXT("Resolve the ambiguous review identity before unlocking."), true);
		else
			InvalidateIssues();
		RefreshFilteredEntries();
	}
	else if (ReviewStore->GetRecord(*SelectedEntry, SelectedCulture).IsApproved(*SelectedEntry, SelectedCulture))
		Review(EEELocReviewState::Locked);
	else
		Report(TEXT("Approve the current translation before locking."), true);
}

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakeReviewMenu()
{
	FMenuBuilder Menu(true, nullptr);
	if (SelectedEntry && !ReviewStore->IsLocked(*SelectedEntry, SelectedCulture))
	{
		for (auto State : {EEELocReviewState::Draft, EEELocReviewState::NeedsContext, EEELocReviewState::NeedsNativeRewrite})
		{
			Menu.AddMenuEntry(FText::FromString(FEELocReviewStore::ReviewStateToString(State)), FText::GetEmpty(), FSlateIcon(),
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
		if (!CanEdit(Entry, SelectedCulture) || !Changed(Entry, SelectedCulture))
			continue;
		Entries.Add(Entry);
		Diff += Entry->Namespace + TEXT(".") + Entry->Key + TEXT("\n−  ") + Entry->Translations.FindChecked(SelectedCulture).Text +
		        TEXT("\n+  ") + Session->GetSavedTranslation(Entry, SelectedCulture).Text + TEXT("\n\n");
	}
	if (Entries.IsEmpty())
	{
		Report(TEXT("No unlocked changes to restore."));
		return;
	}
	if (!Confirm(LOCTEXT("ConfirmRevert", "Discard pending text, review and notes?"), Diff, LOCTEXT("Restore", "Restore saved cells")))
		return;
	for (const auto& Entry : Entries)
		Session->RevertCell(Entry, SelectedCulture, *ReviewStore);
	InvalidateIssues();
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
		Report(TEXT("No eligible drafts. Locked, outdated and approved entries are protected."));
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
