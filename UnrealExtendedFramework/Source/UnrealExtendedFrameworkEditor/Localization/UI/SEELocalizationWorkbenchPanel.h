// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
#include "EELocViewModel.h"
#include "Localization/Model/EELocWorkbenchController.h"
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
namespace EELocPipeline { struct FReleaseReport; }

/** The panel owns one active session. Rows and panes are views; all mutations use the same editor commands. */
class SEELocalizationWorkbenchPanel : public SCompoundWidget, private FEELocWorkbenchController
{
public:
	SLATE_BEGIN_ARGS(SEELocalizationWorkbenchPanel) : _Isolated(false) {}
		/** Construct views without reading project targets, saved UI preferences or backups. */
		SLATE_ARGUMENT(bool, Isolated)
	SLATE_END_ARGS()
	void Construct(const FArguments& InArgs);
	bool CanClose();
	void OnClosed();
	virtual FReply OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& Key) override;

private:
	friend class FEELocSearchBenchmark;
	friend class FEELocBufferedEditorTest;
	using FIssue = TSharedPtr<FEELocIssue>;
	enum class EView : uint8 { All, Bookmarks, Issues, Changed, InReview, Namespace };
	enum class EDetail : uint8 { Context, Glossary, Notes, History };

	enum class EPane : uint8 { Grid, Editor, Filters };
	struct FPreviousView
	{
		EView View;
		FEntry Entry;
		FString Culture, Comparison, Namespace, Query, Origin;
		TOptional<EEELocEntryState> State;
		TOptional<EEELocReviewState> Review;
		int32 SortColumn;
		bool bAscending;
	};
	TOptional<FPreviousView> PreviousView;
	EPane Pane = EPane::Grid;
	float Widths[3] = {0.15f, 0.54f, 0.31f};
	bool bShowKeys = true;
	bool IsNarrow() const;
	bool IsSinglePane() const;
	void ShowShortcuts();
	void ShowGrid();
	void ShowInspector();
	void ShowGlossary();
	void RestoreView();
	void InsertAtCursor(const FString& Value);
	void UndoText(bool bRedo);
	void PaintFindings(const TArray<FEELocIssue>& Findings);
	bool HasBufferedChange(const FEntry& Entry) const;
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
	void InitCommands();
	void StartRecovery();
	bool TickRecovery(float Delta);
	void ClearAutosave();
	void ExportDraft();
	void ShowRecovery();
	void ResolveReviews();
	bool RecoverSnapshot(const struct FEELocDraftSnapshot& Snapshot, bool bRebase);
	bool SaveFailure(const FString& Error);
	FString AutosavePath;
	uint64 SavedDraftRevision = 0;
	bool bOfferRecovery = false;
	bool bClosing = false;
	bool bRecoveryDialog = false;
	bool ResolvePendingChanges();
	bool Stage(const FEntry& Entry, const FString& Culture, const FString& Text, EEELocReviewState State = EEELocReviewState::Draft, const FString& Provider = FString());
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
	TSharedPtr<class FEELocProjectMemory> ProjectMemory;
	void RunMachineDrafts(TSharedPtr<IEELocTranslationProvider> Provider, bool bAllVisible);
	void ShowSuggestions();
	void SendNextBatch();
	void CancelDrafts();
	TSharedPtr<FEELocDraftJob> DraftJob;
	void Report(const FString& Message, bool bError = false);
	bool Confirm(const FText& Title, const FString& Detail, const FText& Action);
	void RefreshSetupState();
	TSharedRef<SWidget> MakeSetupPanel();

	TArray<TSharedPtr<FString>> TargetOptions;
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
	TSharedPtr<struct FStreamableHandle> ContextAsset;
	TSharedPtr<class SEELocHUDPreview> HUDPreview;
	FString InlineMessage;
	bool bLoading = false;
	bool bEditorValid = false;
	bool bHasWarnings = false;
	bool bCompact = false;
	bool bAscending = true;
	int32 SortColumn = INDEX_NONE;
	TArray<FEntry> FilteredEntries;
	TSharedPtr<SListView<FEntry>> EntryList;
	void RefreshCellIssues(const FEntry& Entry, const FString& Culture);
	void PresentValidation(EELocPipeline::FReleaseReport&& Result);
	void RebuildIssueList();
	void ApplyPendingIssues();
	TMap<FString,TSet<FEntry>> ChangedIssueCells;
	TSharedPtr<SVerticalBox> FindingsBox;
	EELocView::FTextHistory TextHistory;
	void UpdateBuffer(FString Value, bool bFromEditor = false, bool bRestoringText = false);
	bool bPendingRefresh = false;
	EActiveTimerReturnType RefreshDraftFindings(double Time, float DeltaTime);
	int32 PreferredLength = 0;
	bool bCurrentCultureOnly = false;
	TArray<FIssue> VisibleIssues;
	TArray<FIssue> Issues;
	TSet<const FEELocEntry*> ProblemEntries, ErrorEntries;
	int32 VisibleErrorCount = 0;
	int32 LiveErrors = 0, LiveWarnings = 0;
	TSharedPtr<SListView<FIssue>> IssueList;
	bool bShowIssues = false;
	bool bValidated = false;
	int32 ErrorCount = 0;
	int32 ChangedCount = 0;
	// Independent of search text. Recompute on model mutations, not every keystroke.
	uint64 NavigationRevision = MAX_uint64;
	FString NavigationCulture;
	TMap<FString, int32> NamespaceTotals, CurrentTotals;
	int32 MarkedTotal = 0, PendingTotal = 0;
};
#endif
