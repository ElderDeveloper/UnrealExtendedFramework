// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "EELocProposals.h"
#include "EELocSlate.h"
#include "Containers/Ticker.h"
#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IDesktopPlatform.h"
#include "Localization/Model/EELocDraftSnapshot.h"
#include "Localization/Model/EELocFileTransaction.h"
#include "Localization/Pipeline/EELocOperations.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "EELocRecovery"

namespace EELocRecovery
{
	static FString LastOrphan(const FString& Folder)
	{
		auto& Files = IFileManager::Get();
		TArray<FString> Names;
		Files.FindFiles(Names, *(Folder / TEXT("*.draft.json")), true, false);
		FDateTime Latest = FDateTime::MinValue();
		FString File;
		for (const auto& Name : Names)
		{
			FString Pid, Rest;
			if (!Name.Split(TEXT("-"), &Pid, &Rest) || !Pid.IsNumeric() ||
				FPlatformProcess::IsApplicationRunning(static_cast<uint32>(FCString::Atoi(*Pid)))) continue;
			const auto Path = Folder / Name;
			const auto Time = Files.GetTimeStamp(*Path);
			if (Time > Latest)
			{
				Latest = Time;
				File = Path;
			}
		}
		return File;
	}

	static void Reveal(const FString& Path)
	{
		FPlatformProcess::ExploreFolder(*FPaths::ConvertRelativePathToFull(Path));
	}
}

void SEELocalizationWorkbenchPanel::StartRecovery()
{
	// CreateSP binds weakly. No polling of disk or iteration over the target on unchanged ticks.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SEELocalizationWorkbenchPanel::TickRecovery), 1.f);
}

void SEELocalizationWorkbenchPanel::ClearAutosave()
{
	if (!AutosavePath.IsEmpty())
	{
		IFileManager::Get().Delete(*AutosavePath, false);
		AutosavePath.Reset();
	}
	SavedDraftRevision = EditRevision;
}

bool SEELocalizationWorkbenchPanel::TickRecovery(float)
{
	if (bClosing) return false;
	if (bBusy || bLoading || bRecoveryDialog || !Session->IsOpen() || FSlateApplication::Get().GetActiveModalWindow()) return true;
	if (bOfferRecovery)
	{
		bOfferRecovery = false;
		const FString Path = EELocRecovery::LastOrphan(FEELocDraftSnapshot::Folder(Session->GetTargetId()));
		if (!Path.IsEmpty())
		{
			FEELocDraftSnapshot Snapshot;
			if (Snapshot.Load(Path, Session->GetTargetId()))
			{
				if (RecoverSnapshot(Snapshot, false))
				{
					// Retain the original for excluded rows and for manual restoration.
					const FString Archived = Path.LeftChop(11) + TEXT(".restored.json");
					IFileManager::Get().Move(*Archived, *Path, false);
				}
			}
			else Report(LOCTEXT("NoticeCouldnotread", "Could not read draft. Original preserved at ").ToString() + Path, true);
		}
	}
	if (EditRevision == SavedDraftRevision) return true;
	FEELocDraftSnapshot Snapshot;
	if (!FEELocDraftSnapshot::Capture(*Session, *ReviewStore, Snapshot, SelectedEntry, SelectedCulture, EditorText, NoteDraft)) return true;
	if (Snapshot.Cells.IsEmpty()) ClearAutosave();
	else
	{
		// Publish a new file before retiring the previous copy. A failed rename must leave a usable draft.
		const FString NextPath = FEELocDraftSnapshot::Folder(Session->GetTargetId()) /
			FString::Printf(TEXT("%u-%s.draft.json"), FPlatformProcess::GetCurrentProcessId(), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		if (Snapshot.Save(NextPath))
		{
			ClearAutosave();
			AutosavePath = NextPath;
		}
		else Report(LOCTEXT("NoticeLocaldraftbackup", "Local draft backup failed. Pending edits remain in memory. ").ToString() + NextPath, true);
	}
	return true;
}

void SEELocalizationWorkbenchPanel::ExportDraft()
{
	FEELocDraftSnapshot Snapshot;
	if (!FEELocDraftSnapshot::Capture(*Session, *ReviewStore, Snapshot, SelectedEntry, SelectedCulture, EditorText, NoteDraft) ||
		Snapshot.Cells.IsEmpty())
	{
		Report(LOCTEXT("NoticeNopendingtext,", "No pending text, reviews or notes to copy.").ToString());
		return;
	}
	const FString Folder = FEELocDraftSnapshot::Folder(Session->GetTargetId());
	const FString Path = Folder / (FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".copy.json"));
	if (!Snapshot.Save(Path))
	{
		Report(LOCTEXT("NoticeCouldnotwrite", "Could not write draft copy to ").ToString() + Path, true);
		return;
	}
	Report(LOCTEXT("NoticeDraftcopysaved", "Draft copy saved at ").ToString() + Path);
	EELocRecovery::Reveal(Folder);
}

void SEELocalizationWorkbenchPanel::ShowRecovery()
{
	if (!Session->IsOpen() || !FlushEditor()) return;
	const FString Folder = FEELocDraftSnapshot::Folder(Session->GetTargetId());
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	TArray<FString> Files;
	if (!Desktop) { EELocRecovery::Reveal(Folder); return; }
	if (!Desktop->OpenFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared()),
		LOCTEXT("Choose", "Compare a draft backup").ToString(), Folder, FString(), TEXT("Workbench draft (*.json)|*.json"),
		EFileDialogFlags::None, Files) || Files.IsEmpty()) return;
	FEELocDraftSnapshot Snapshot;
	if (!Snapshot.Load(Files[0], Session->GetTargetId()))
	{
		Report(LOCTEXT("NoticeInvaliddraftor", "Invalid draft or wrong target. No changes applied.").ToString(), true);
		return;
	}
	RecoverSnapshot(Snapshot, false);
}

bool SEELocalizationWorkbenchPanel::RecoverSnapshot(const FEELocDraftSnapshot& Snapshot, bool bRebase)
{
	if (bRecoveryDialog || !Snapshot.Target.Equals(Session->GetTargetId(), ESearchCase::CaseSensitive) || !FlushEditor()) return false;
	TGuardValue<bool> Dialog(bRecoveryDialog, true);
	CancelDrafts();
	auto Candidate = Session;
	auto Reviews = ReviewStore;
	if (bRebase)
	{
		Candidate = MakeShared<FEELocalizationSession>();
		Reviews = MakeShared<FEELocReviewStore>();
		FString Error;
		if (!Candidate->Open(SelectedTarget, Error) || !Reviews->Load(*Candidate, Error))
		{
			Report(Error, true);
			return false;
		}
	}
	TMap<FString, FEntry> Entries;
	for (const auto& Cell : Snapshot.Cells) Entries.Add(Cell.Identity, nullptr);
	for (const auto& Entry : Candidate->GetEntries())
		if (auto* Match = Entries.Find(Entry->GetIdentity())) *Match = Entry;

	TArray<EELocProposals::FRow> Rows;
	for (const auto& Cell : Snapshot.Cells)
	{
		auto& Row = Rows.AddDefaulted_GetRef();
		Row.Key = Cell.Label;
		Row.Source = Cell.Source;
		Row.Culture = Cell.Culture;
		Row.Base = Cell.Base;
		Row.Incoming = Cell.Text;
		Row.bAllowManual = Cell.bEditText;
		const auto& Entry = Entries.FindChecked(Cell.Identity);
		if (Cell.bMapping && Entry && Reviews->IsAmbiguous(*Entry, Cell.Culture))
		{
			// A local backup is never an authority to release a protected legacy identity.
			Row.bBlocked = true;
			Row.Reason = TEXT("Use Resolve legacy reviews first, then reopen the backup. ") + Entry->GetMetadataIdentity();
			continue;
		}
		if (!Entry || !Candidate->GetForeignCultures().Contains(Cell.Culture) ||
			!Entry->SourceText.Equals(Cell.Source, ESearchCase::CaseSensitive) || Reviews->IsLocked(*Entry, Cell.Culture))
		{
			Row.bBlocked = true;
			Row.Reason = TEXT("Missing, locked or source changed. Kept in backup.");
			continue;
		}
		const auto& Live = Entry->Translations.FindChecked(Cell.Culture);
		Row.Key = Entry->Namespace + TEXT(".") + Entry->Key;
		Row.Local = Live.Text;
		Row.bConflict = Cell.Conflicts(Live) || (!bRebase && Reviews->IsDirty(*Entry, Cell.Culture)) ||
			((Cell.bEditState || Cell.bEditText) && Reviews->GetRecord(*Entry, Cell.Culture).IsApproved(*Entry, Cell.Culture));
		Row.Reason = EELocSlate::ReviewName(Cell.State).ToString();
		if (!Cell.bEditText)
		{
			Row.Incoming = Live.Text;
			Row.Reason += TEXT(" · Keep current text");
		}
		for (const auto& Note : Cell.Comments) Row.Reason += TEXT("\n+ ") + Note;
	}
	const auto Version = EditRevision;
	const auto Title = bRebase ? LOCTEXT("Merge", "Compare disk with pending edits") : LOCTEXT("Restore", "Recover local draft");
	const auto Message = LOCTEXT("Explain", "Local is the current target. Incoming is the backup. Check the changes to restore. Approvals and locks require a new decision.").ToString();
	if (!EELocProposals::Review(AsShared(), Title, Snapshot.Utc + TEXT("   ") + Message, Rows) ||
		Version != EditRevision) return false;
	if (!Rows.ContainsByPredicate([](const auto& Row){ return Row.bSelected && !Row.bBlocked; }))
	{
		if (!bRebase || FMessageDialog::Open(EAppMsgType::YesNo, LOCTEXT("KeepDisk",
			"Use all disk versions? Your pending changes will be saved in a separate draft copy.")) != EAppReturnType::Yes)
			return false;
	}
	FString Error;
	if (!EELocPipeline::CheckRevisions(*Candidate, *Reviews, Error))
	{
		Report(Error, true);
		return false;
	}

	if (bRebase)
	{
		// Never discard a local edit, even one excluded by the user, without retaining the entire original.
		const FString Copy = FEELocDraftSnapshot::Folder(Snapshot.Target) / (FGuid::NewGuid().ToString() + TEXT(".merge.json"));
		if (!Snapshot.Save(Copy))
		{
			Report(LOCTEXT("NoticeCouldnotpreserve", "Could not preserve original edits. Merge cancelled.").ToString(), true);
			return false;
		}
		InstallSession(Candidate, Reviews, SelectedTarget, SelectedCulture);
		PreviousView.Reset();
		InvalidateIssues();
		ResetFilters();
	}
	int32 Restored = 0;
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		const auto& Row = Rows[Index];
		const auto& Cell = Snapshot.Cells[Index];
		const auto& Entry = Entries.FindChecked(Cell.Identity);
		if (!Row.bSelected || Row.bBlocked || !CanEdit(Entry, Cell.Culture)) continue;
		const auto& Live = Entry->Translations.FindChecked(Cell.Culture);
		if (!Live.Text.Equals(Row.Local, ESearchCase::CaseSensitive)) continue;
		const auto State = Cell.State == EEELocReviewState::MachineDraft && !Row.bManual ? EEELocReviewState::MachineDraft :
			Cell.State == EEELocReviewState::NeedsNativeRewrite || Cell.State == EEELocReviewState::NeedsContext ? Cell.State : EEELocReviewState::Draft;
		if (Cell.bEditText && !Live.Text.Equals(Row.Result, ESearchCase::CaseSensitive))
		{
			if (!Stage(Entry, Cell.Culture, Row.Result, State, Cell.Provider)) continue;
		}
		else if (Cell.bEditState && !Live.Text.IsEmpty())
		{
			ReviewStore->SetState(*Entry, Cell.Culture, State, FPlatformProcess::UserName(), Entry->SourceText, Cell.Provider);
			RefreshCellIssues(Entry, Cell.Culture);
		}
		for (const auto& Comment : Cell.Comments)
		{
			const auto Record = ReviewStore->GetRecord(*Entry, Cell.Culture);
			if (!Record.Comments.ContainsByPredicate([&](const FString& Existing){return Existing.Equals(Comment, ESearchCase::CaseSensitive);}))
				ReviewStore->AddComment(*Entry, Cell.Culture, Comment);
		}
		++Restored;
	}
	++EditRevision;
	RefreshFilteredEntries();
	Report(FString::Printf(TEXT("%d of %d draft cells reviewed. Check the changes and save explicitly."), Restored, Rows.Num()));
	return Restored > 0;
}

bool SEELocalizationWorkbenchPanel::SaveFailure(const FString& Error)
{
	using namespace EELocSlate;
	Report(Error, true);
	const auto Folder = Session->GetTargetDirectory();
	const auto Backups = EELocPersistence::RecoveryDirectory(Folder);
	const bool bPending = IFileManager::Get().FileExists(*(Backups / TEXT("Pending.json")));
	const auto Dialog = SNew(SWindow).Title(LOCTEXT("SaveFailed","Save failed · edits retained")).ClientSize(FVector2D(720, 330))
		.SupportsMaximize(false).SupportsMinimize(false);
	enum class EDecision : uint8 { Cancel, Retry, Merge, Copy };
	const auto Decision = MakeShared<EDecision>(EDecision::Cancel);
	TWeakPtr<SWindow> Weak = Dialog;
	auto Choose = [Weak, Decision](EDecision Result)
	{
		*Decision = Result;
		if (auto Window = Weak.Pin()) Window->RequestDestroyWindow();
	};
	Dialog->SetContent(SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1).Padding(16)
		[SNew(SScrollBox)
			+ SScrollBox::Slot()[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(Error + TEXT("\n\n") + Folder + TEXT("\n") + Backups))]
			+ SScrollBox::Slot().Padding(0,10)[Caption(bPending ?
				LOCTEXT("Interrupted","Interrupted save. Review the journal before reloading. New writes are blocked.") :
				LOCTEXT("Safe","Compare with disk to reapply selected drafts on a fresh copy."))]]
		+ SVerticalBox::Slot().AutoHeight().Padding(12)
		[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Folder","Open target"), [Folder](){ EELocRecovery::Reveal(Folder); })]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Journal","Backups"), [Backups](){ EELocRecovery::Reveal(Backups); })]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Copy","Save draft copy"), [Choose](){ Choose(EDecision::Copy); })]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Compare","Compare with disk"), [Choose](){ Choose(EDecision::Merge); })]
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).IsEnabled(!bPending)
				[Action(LOCTEXT("Retry","Retry"), [Choose](){ Choose(EDecision::Retry); }, true)]]
			+ SHorizontalBox::Slot().AutoWidth()[Action(LOCTEXT("Cancel","Cancel"), [Choose](){ Choose(EDecision::Cancel); })]]);
	FSlateApplication::Get().AddModalWindow(Dialog, AsShared());
	if (*Decision == EDecision::Copy) ExportDraft();
	if (*Decision == EDecision::Merge)
	{
		FEELocDraftSnapshot Snapshot;
		if (FEELocDraftSnapshot::Capture(*Session, *ReviewStore, Snapshot) && !Snapshot.Cells.IsEmpty())
			RecoverSnapshot(Snapshot, true);
	}
	return *Decision == EDecision::Retry && !bPending;
}

void SEELocalizationWorkbenchPanel::ResolveReviews()
{
	if (!Session->IsOpen() || !FlushEditor()) return;
	const auto& Legacy = ReviewStore->GetUnresolved();
	if (Legacy.IsEmpty())
	{
		Report(LOCTEXT("NoticeNounresolvedlegacy", "No unresolved legacy reviews.").ToString());
		return;
	}
	TArray<FString> Names;
	Legacy.GetKeys(Names);
	Names.Sort();
	FString Unmatched;
	for (const auto& Name : Names)
	{
		TArray<EELocProposals::FRow> Rows;
		TArray<FEntry> Entries;
		const auto& Original = Legacy.FindChecked(Name);
		for (const auto& Entry : Session->GetEntries())
		{
			for (const auto& Culture : Session->GetForeignCultures())
			{
				if (!ReviewStore->IsAmbiguous(*Entry, Culture) || Entry->Namespace + TEXT(",") + Entry->Key + TEXT("@") + Culture != Name) continue;
				auto& Row = Rows.AddDefaulted_GetRef();
				Row.Key = Entry->Namespace + TEXT(" · ") + Entry->Key;
				Row.Source = Entry->SourceText;
				Row.Culture = Culture;
				Row.Reason = Entry->SourceLocation + TEXT("\n") + Entry->GetMetadataIdentity();
				Row.Local = Entry->Translations.FindChecked(Culture).Text;
				Row.Incoming = FEELocReviewStore::ReviewStateToString(Original.State) + TEXT(" · ") + Original.Reviewer +
					TEXT("\n") + Original.SourceTextAtReview + TEXT("\n") + FString::Join(Original.Comments, TEXT("\n"));
				Row.bBlocked = !(ReviewStore->GetRecord(*Entry, Culture) == FEELocReviewRecord());
				Row.bAllowManual = false;
				Entries.Add(Entry);
			}
		}
		if (Rows.IsEmpty()) { Unmatched += Name + TEXT("\n"); continue; }
		if (!EELocProposals::Review(AsShared(), LOCTEXT("Mapping","Assign one legacy review"), Name, Rows, true)) break;
		for (int32 Index = 0; Index < Rows.Num(); ++Index)
		{
			if (!Rows[Index].bSelected || Rows[Index].bBlocked) continue;
			if (ReviewStore->ResolveLegacy(*Session, *Entries[Index], Rows[Index].Culture))
			{
				InvalidateIssues();
				Report(ReviewStore->GetMigrationNotice());
			}
			break;
		}
	}
	if (!Unmatched.IsEmpty())
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(TEXT("Unmatched reviews retained in the review file:\n") + Unmatched));
	RefreshFilteredEntries();
}
#undef LOCTEXT_NAMESPACE
#endif
