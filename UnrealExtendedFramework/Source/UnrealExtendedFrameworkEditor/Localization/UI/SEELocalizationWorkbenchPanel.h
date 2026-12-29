// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Pipeline/EELocSetup.h"
#include "Localization/Pseudo/EELocPseudo.h"
#include "Localization/Review/EELocReviewStore.h"
#include "Localization/Validation/EELocalizationValidator.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class SVerticalBox;
class SSearchBox;
class SMultiLineEditableTextBox;
class SEditableTextBox;
class IEELocTranslationProvider;
struct FEELocDraftJob;

/** The panel owns one active session. Rows and panes are views; all mutations use the same editor commands. */
class SEELocalizationWorkbenchPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEELocalizationWorkbenchPanel) {}
	SLATE_END_ARGS()
	void Construct(const FArguments& InArgs);
	bool CanClose();
	virtual FReply OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& Key) override;

private:
	using FEntry = TSharedPtr<FEELocEntry>;
	using FIssue = TSharedPtr<FEELocIssue>;
	enum class EView : uint8 { All, Bookmarks, Issues, Changed, Namespace };
	enum class EDetail : uint8 { Context, Glossary, Notes, History };

	TSharedRef<SWidget> MakeToolbar();
	TSharedRef<SWidget> MakeWorkspace();
	TSharedRef<SWidget> MakeGrid();
	TSharedRef<SWidget> MakeInspector();
	TSharedRef<SWidget> MakeStatus();
	TSharedRef<SWidget> MakeIssues();
	TSharedRef<SWidget> MakePipelineMenu();
	TSharedPtr<SWidget> MakeGridContextMenu();
	TSharedRef<SWidget> MakeReviewMenu();
	TSharedRef<SWidget> MakeFilters();
	TSharedRef<SWidget> MakeCultureMenu(bool bCompare);
	TSharedRef<SWidget> MakePreviewMenu();
	TSharedRef<ITableRow> MakeEntryRow(FEntry Entry, const TSharedRef<STableViewBase>& Owner);
	TSharedRef<ITableRow> MakeIssueRow(FIssue Issue, const TSharedRef<STableViewBase>& Owner);
	void RebuildNavigation();
	void RebuildDetails();
	void RefreshFilteredEntries(bool bPreserve = true);
	void ResetFilters();
	void SelectCulture(const FString& Culture);
	void HandleSelectionChanged(FEntry Entry, ESelectInfo::Type Info);
	void Navigate(int32 Step, bool bPendingOnly = false);
	void BookmarkSelection();
	bool Matches(const FEntry& Entry) const;
	void SaveUIState() const;
	void OpenTarget(const FString& Target);
	bool SaveChanges();
	bool ResolvePendingChanges();
	bool IsDirty() const;
	bool Changed(const FEntry& Entry, const FString& Culture) const;
	bool CanEdit(const FEntry& Entry, const FString& Culture) const;
	bool Stage(const FEntry& Entry, const FString& Culture, const FString& Text, EEELocReviewState State = EEELocReviewState::Draft);
	bool FlushEditor();
	void LoadEditor();
	void CheckEditor();
	void Review(EEELocReviewState State);
	void ApproveAndAdvance();
	void ToggleLock();
	void AddNote();
	void Batch(bool bClear);
	void RevertSelection();
	void RunValidation();
	void InvalidateIssues();
	void RevealIssue(FIssue Issue);
	void FixWhitespace(const TArray<FIssue>& Selection);
	void RunPipeline(FName Operation);
	void RunMachineDrafts(TSharedPtr<IEELocTranslationProvider> Provider, bool bAllVisible);
	void ShowSuggestions();
	void SendNextBatch();
	void CancelDrafts();
	TSharedPtr<FEELocDraftJob> DraftJob;
	uint64 EditRevision = 0;
	void Report(const FString& Message, bool bError = false);
	bool Confirm(const FText& Title, const FString& Detail, const FText& Action);
	void RefreshSetupState();
	TSharedRef<SWidget> MakeSetupPanel();

	TSharedPtr<FEELocalizationSession> Session;
	TSharedPtr<FEELocReviewStore> ReviewStore;
	TArray<TSharedPtr<FString>> TargetOptions;
	FString SelectedTarget, SelectedCulture, CompareCulture;
	FString LastError, StatusNote;
	bool bBusy = false;

	EELocSetup::EEESetupState SetupState = EELocSetup::EEESetupState::Ready;
	FString SetupTargetName = TEXT("Game");
	FString SetupNativeCulture = TEXT("en");
	FString SetupForeignCultures = TEXT("tr");
	bool bSetupGatherSource = true;
	bool bSetupGatherContent = true;

	EView View = EView::All;
	EDetail Detail = EDetail::Context;
	EEELocPseudoType PseudoType = EEELocPseudoType::None;
	FString NamespaceFilter, FilterText, SourceFilter;
	TOptional<EEELocEntryState> StateFilter;
	TOptional<EEELocReviewState> ReviewFilter;
	TSet<FString> Bookmarks;
	TSharedPtr<SSearchBox> SearchBox;
	TSharedPtr<SVerticalBox> NavBox, DetailBox, TokenBox;
	TSharedPtr<SMultiLineEditableTextBox> Editor;
	TSharedPtr<SEditableTextBox> CommentBox;
	FEntry SelectedEntry;
	TSharedPtr<struct FStreamableHandle> ContextAsset;
	TMap<FString,TArray<FString>> History;
	FString NoteDraft;
	FString EditorText, InlineMessage;
	bool bLoading = false;
	bool bEditorValid = false;
	bool bHasWarnings = false;
	bool bCompact = false;
	bool bAscending = true;
	int32 SortColumn = INDEX_NONE;
	TArray<FEntry> FilteredEntries;
	TSharedPtr<SListView<FEntry>> EntryList;
	TArray<FIssue> Issues;
	TSet<const FEELocEntry*> ProblemEntries;
	TSharedPtr<SListView<FIssue>> IssueList;
	bool bShowIssues = false;
	bool bValidated = false;
	int32 ErrorCount = 0;
	int32 ChangedCount = 0;
};
#endif
