// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Internationalization/InternationalizationManifest.h"
#include "Internationalization/InternationalizationMetadata.h"
#include "LocTextHelper.h"
#include "Localization/Model/EELocFileTransaction.h"
#include "Localization/Model/EELocDraftSnapshot.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Review/EELocReviewStore.h"
#include "Localization/Pipeline/EELocValidateCommandlet.h"
#include "Localization/Pipeline/EELocRelease.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Framework/Application/SlateApplication.h"
#include "Localization/UI/SEELocalizationWorkbenchPanel.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

/** Real engine archives under Saved. No localization dashboard or source control changes. */
struct FEELocPersistenceFixture
{
	FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/Loc") / FGuid::NewGuid().ToString());
	FString Name = TEXT("LocTest");
	FString ReviewsPath = Folder / TEXT("LocTest.review.json");
	TArray<FString> Cultures{TEXT("tr"), TEXT("de"), TEXT("ar")};
	FEELocalizationSession Session;
	FEELocReviewStore Reviews;
	FString Error;

	~FEELocPersistenceFixture()
	{
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
	}

	bool Create(bool bAmbiguous = false)
	{
		for (const FString& Culture : Cultures) IFileManager::Get().MakeDirectory(*(Folder / Culture), true);
		IFileManager::Get().MakeDirectory(*(Folder / TEXT("en")), true);
		FLocTextHelper Helper(Folder, Name + TEXT(".manifest"), Name + TEXT(".archive"), TEXT("en"), Cultures, nullptr, ELocTextPlatformSplitMode::None);
		FText Reason;
		const FLocKey Namespace(TEXT("Quest,UI"));
		const FLocItem Source(TEXT("Continue"));
		const FManifestContext Context(FLocKey(TEXT("Start@Menu")));
		if (!Helper.LoadAll(ELocTextHelperLoadFlags::Create, &Reason) ||
			!Helper.AddSourceText(Namespace, Source, Context, nullptr) ||
			(bAmbiguous && !Helper.AddSourceText(FLocKey(TEXT("Quest")), FLocItem(TEXT("New game")),
				FManifestContext(FLocKey(TEXT("UI,Start@Menu"))), nullptr)) ||
			!Helper.AddTranslation(TEXT("tr"), Namespace, Context.Key, nullptr, Source, FLocItem(TEXT("Devam")), false) ||
			!Helper.SaveAll(&Reason))
		{
			Error = Reason.ToString();
			return false;
		}
		return Reopen(bAmbiguous ? 2 : 1);
	}

	bool Reopen(int32 ExpectedEntries = 1)
	{
		FEELocalizationSession Candidate;
		Candidate.Directory = Folder;
		Candidate.TargetName = Name;
		Candidate.TargetId = TEXT("Automation-Target");
		Candidate.ForeignCultures = Cultures;
		Candidate.NativeCulture = TEXT("en");
		if (!Candidate.LoadFiles(Error) || Candidate.GetEntries().Num() != ExpectedEntries || !Reviews.Load(Candidate, Error)) return false;
		Session = MoveTemp(Candidate);
		return true;
	}

	bool SaveWithFailure()
	{
		Session.SimulatedFailureIndex = 1;
		const bool bSaved = Session.SaveChanges(Reviews, Error);
		Session.SimulatedFailureIndex = INDEX_NONE;
		return bSaved;
	}

	FString Revision(const FString& Path)
	{
		FString Result;
		EELocPersistence::Snapshot(Path, Result, Error);
		return Result;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocReviewOnlyTest, "ExtendedFramework.Localization.Persistence.ReviewOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocReviewOnlyTest::RunTest(const FString& Parameters)
{
	FEELocPersistenceFixture F;
	if (!F.Create()) { AddError(F.Error); return false; }
	const auto OriginalFiles = F.Session.GetFileRevisions();
	const auto Row = F.Session.GetEntries()[0];
	TestTrue(TEXT("Add comment"), F.Reviews.AddComment(*Row, TEXT("tr"), TEXT("Check voice cue")));
	TestTrue(TEXT("Review dirty"), F.Reviews.IsDirty(*Row, TEXT("tr")) && F.Reviews.HasUnsavedChanges());
	TestFalse(TEXT("Archives clean"), F.Session.HasUnsavedChanges());
	TestTrue(TEXT("Before snapshot is empty"), F.Reviews.GetSavedRecord(*Row, TEXT("tr")).Comments.IsEmpty());
	if (!F.Session.SaveChanges(F.Reviews, F.Error) || !F.Reopen()) { AddError(F.Error); return false; }
	TestFalse(TEXT("Saved reviews clean"), F.Reviews.HasUnsavedChanges());
	TestEqual(TEXT("Comment survives reopening"), F.Reviews.GetRecord(*F.Session.GetEntries()[0], TEXT("tr")).Comments.Num(), 1);
	for (const auto& File : OriginalFiles)
		TestEqual(TEXT("Manifest and every archive preserved"), F.Revision(File.Key), File.Value);
	TestFalse(TEXT("Old result cannot mutate next generation"), F.Session.SetTranslation(Row, TEXT("tr"), TEXT("Wrong"), F.Error));
	TestFalse(TEXT("Old review command rejected"), F.Reviews.AddComment(*Row, TEXT("tr"), TEXT("Wrong")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocMembershipTest, "ExtendedFramework.Localization.Persistence.MembershipAndLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocMembershipTest::RunTest(const FString& Parameters)
{
	FEELocPersistenceFixture F;
	if (!F.Create()) { AddError(F.Error); return false; }
	const auto Row = F.Session.GetEntries()[0];
	const FString Culture = TEXT("tr");
	TestTrue(TEXT("Stage a case-only edit"), F.Session.SetTranslation(Row, Culture, TEXT("DEVAM"), F.Error));
	TestTrue(TEXT("Case change dirty"), F.Session.IsDirty(Row, Culture));
	F.Reviews.SetState(*Row, Culture, EEELocReviewState::Draft, FString(), Row->SourceText);
	TestFalse(TEXT("Invalid target cannot replace current session"), F.Session.Open(FGuid::NewGuid().ToString(), F.Error));
	TestTrue(TEXT("Live edit survives failed open"), F.Session.Contains(Row) && F.Session.IsDirty(Row, Culture));
	TestFalse(TEXT("Reject native culture"), F.Session.SetTranslation(Row, TEXT("en"), TEXT("Other"), F.Error));
	TestFalse(TEXT("Reject unconfigured language"), F.Session.SetTranslation(Row, TEXT("zz"), TEXT("Other"), F.Error));
	TestTrue(TEXT("Restore saved text"), F.Session.SetTranslation(Row, Culture, TEXT("Devam"), F.Error));
	F.Reviews.SetState(*Row, Culture, EEELocReviewState::Draft, FString(), Row->SourceText);
	TestFalse(TEXT("Undo removes translation delta"), F.Session.HasUnsavedChanges());
	TestFalse(TEXT("Undo removes automatic review delta"), F.Reviews.HasUnsavedChanges());

	auto State = [&](EEELocReviewState Value) { return F.Reviews.SetState(*Row, Culture, Value, TEXT("Editor"), Row->SourceText); };
	TestTrue(TEXT("Human approval"), State(EEELocReviewState::HumanReviewed));
	TestTrue(TEXT("Revert review only"), F.Session.RevertCell(Row, Culture, F.Reviews));
	TestFalse(TEXT("Revert restores saved review state"), F.Reviews.HasUnsavedChanges());
	TestTrue(TEXT("Approve again"), State(EEELocReviewState::HumanReviewed));
	TestTrue(TEXT("Lock"), State(EEELocReviewState::Locked));
	TestFalse(TEXT("Revert cannot unlock"), F.Session.RevertCell(Row, Culture, F.Reviews));
	TestTrue(TEXT("Unchanged approval survives lock"), F.Reviews.GetRecord(*Row, Culture).IsApproved(*Row, Culture));
	TestFalse(TEXT("Batch review cannot unlock"), State(EEELocReviewState::HumanReviewed));
	TestFalse(TEXT("Fix cannot edit locked translation"), F.Session.SetTranslation(Row, Culture, TEXT("Other"), F.Error));
	if (!F.Session.SaveChanges(F.Reviews, F.Error) || !F.Reopen()) { AddError(F.Error); return false; }
	const auto Loaded = F.Session.GetEntries()[0];
	TestFalse(TEXT("Reloaded lock protects archive"), F.Session.SetTranslation(Loaded, Culture, TEXT("Other"), F.Error));
	TestTrue(TEXT("Explicit unlock"), F.Reviews.Unlock(*Loaded, Culture));
	TestTrue(TEXT("Valid review retained"), F.Reviews.GetRecord(*Loaded, Culture).State == EEELocReviewState::HumanReviewed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocTransactionTest, "ExtendedFramework.Localization.Persistence.RollbackAndConflict",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocTransactionTest::RunTest(const FString& Parameters)
{
	FEELocPersistenceFixture F;
	if (!F.Create()) { AddError(F.Error); return false; }
	const auto Row = F.Session.GetEntries()[0];
	const auto Files = F.Session.GetFileRevisions();
	const FString Turkish = F.Folder / TEXT("tr/LocTest.archive");
	if (!F.Session.SetTranslation(Row, TEXT("tr"), TEXT("Devam et"), F.Error) ||
		!F.Reviews.AddComment(*Row, TEXT("tr"), TEXT("QA"))) { AddError(F.Error); return false; }
	TestFalse(TEXT("Second replacement fails"), F.SaveWithFailure());
	TestTrue(TEXT("Failure reached replacement"), F.Error.Contains(TEXT("Simulated")));
	TestTrue(TEXT("Both edits retained"), F.Session.HasUnsavedChanges() && F.Reviews.HasUnsavedChanges());
	TestFalse(TEXT("No partial new review"), IFileManager::Get().FileExists(*F.ReviewsPath));
	for (const auto& File : Files) TestEqual(TEXT("Rollback restores original bytes"), F.Revision(File.Key), File.Value);
	if (!F.Session.SaveChanges(F.Reviews, F.Error) || !F.Reopen()) { AddError(F.Error); return false; }
	TestTrue(TEXT("Retry updated Turkish"), F.Revision(Turkish) != Files.FindChecked(Turkish));
	for (const auto& File : Files)
		if (File.Key != Turkish) TestEqual(TEXT("Only Turkish changed"), F.Revision(File.Key), File.Value);

	const auto Loaded = F.Session.GetEntries()[0];
	F.Reviews.AddComment(*Loaded, TEXT("tr"), TEXT("Local change"));
	if (!FFileHelper::SaveStringToFile(TEXT("external edit"), *F.ReviewsPath)) return false;
	const FString External = F.Revision(F.ReviewsPath);
	TestFalse(TEXT("External edit blocks save"), F.Session.SaveChanges(F.Reviews, F.Error));
	TestEqual(TEXT("External edit preserved"), F.Revision(F.ReviewsPath), External);
	TestFalse(TEXT("Invalid JSON rejected"), F.Reviews.Load(F.Session, F.Error));
	TestTrue(TEXT("Review edits survive failed reload"), F.Reviews.IsDirty(*Loaded, TEXT("tr")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocReviewMigrationTest, "ExtendedFramework.Localization.Persistence.Migration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocReviewMigrationTest::RunTest(const FString& Parameters)
{
	FEELocPersistenceFixture F;
	if (!F.Create()) { AddError(F.Error); return false; }
	const FString Legacy = TEXT("{\"entries\":{\"Quest,UI,Start@Menu@tr\":{\"state\":\"Locked\",\"reviewer\":\"QA\",")
		TEXT("\"sourceAtReview\":\"Continue\",\"comments\":[\"Keep\"]},\"Missing,Row@tr\":{\"state\":\"Draft\"}}}");
	if (!FFileHelper::SaveStringToFile(Legacy, *F.ReviewsPath) || !F.Reopen()) { AddError(F.Error); return false; }
	const auto Row = F.Session.GetEntries()[0];
	TestTrue(TEXT("Do not split punctuation in legacy identity"), F.Reviews.IsLocked(*Row, TEXT("tr")));
	TestTrue(TEXT("Unmatched review is reported"), !F.Reviews.GetMigrationNotice().IsEmpty());
	TestTrue(TEXT("Migration staged"), F.Reviews.HasUnsavedChanges());
	if (!F.Session.SaveChanges(F.Reviews, F.Error) || !F.Reopen()) { AddError(F.Error); return false; }
	TestFalse(TEXT("Version two idempotent"), F.Reviews.HasUnsavedChanges());
	const auto Review = F.Reviews.GetRecord(*F.Session.GetEntries()[0], TEXT("tr"));
	TestFalse(TEXT("Legacy lock cannot invent a translation approval"), Review.IsApproved(*F.Session.GetEntries()[0], TEXT("tr")));
	TestEqual(TEXT("Reviewer retained"), Review.Reviewer, FString(TEXT("QA")));
	TestEqual(TEXT("Comment retained"), Review.Comments.Num(), 1);
	TestEqual(TEXT("Source retained"), Review.SourceTextAtReview, FString(TEXT("Continue")));

	FEELocEntry A, B;
	A.KeyMetadata = MakeShared<FLocMetadataObject>();
	B.KeyMetadata = MakeShared<FLocMetadataObject>();
	A.KeyMetadata->SetStringField(TEXT("Voice"), TEXT("A"));
	A.KeyMetadata->SetBoolField(TEXT("Short"), true);
	B.KeyMetadata->SetBoolField(TEXT("Short"), true);
	B.KeyMetadata->SetStringField(TEXT("Voice"), TEXT("A"));
	TestEqual(TEXT("Metadata field order is irrelevant"), A.GetIdentity(), B.GetIdentity());
	B.KeyMetadata->SetStringField(TEXT("Voice"), TEXT("a"));
	TestTrue(TEXT("Different metadata is a different row"), A.GetIdentity() != B.GetIdentity());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocAmbiguousMigrationTest, "ExtendedFramework.Localization.Persistence.AmbiguousMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocAmbiguousMigrationTest::RunTest(const FString& Parameters)
{
	FEELocPersistenceFixture F;
	if (!F.Create(true)) { AddError(F.Error); return false; }
	const FString Legacy = TEXT("{\"schemaVersion\":1,\"entries\":{\"Quest,UI,Start@Menu@tr\":{\"state\":\"Locked\"}}}");
	if (!FFileHelper::SaveStringToFile(Legacy, *F.ReviewsPath) || !F.Reopen(2)) { AddError(F.Error); return false; }
	TestTrue(TEXT("Collision reported"), F.Reviews.GetMigrationNotice().Contains(TEXT("1 ambiguous")));
	for (const auto& Row : F.Session.GetEntries())
	{
		TestTrue(TEXT("Both candidates protected"), F.Reviews.IsLocked(*Row, TEXT("tr")));
		TestFalse(TEXT("Neither row inherits the old review"), F.Reviews.GetRecord(*Row, TEXT("tr")).State == EEELocReviewState::Locked);
		TestFalse(TEXT("Cannot clear an ambiguous lock"), F.Reviews.Unlock(*Row, TEXT("tr")));
	}
	if (!F.Session.SaveChanges(F.Reviews, F.Error) || !F.Reopen(2)) { AddError(F.Error); return false; }
	TestFalse(TEXT("No recurring migration"), F.Reviews.HasUnsavedChanges());
	TestTrue(TEXT("Unresolved conflict retained"), F.Reviews.GetMigrationNotice().Contains(TEXT("1 ambiguous")));
	const auto Chosen = F.Session.GetEntries()[0];
	const auto Id = Chosen->GetIdentity();
	TestTrue(TEXT("Explicit choice"), F.Reviews.ResolveLegacy(F.Session, *Chosen, TEXT("tr")));
	TestFalse(TEXT("Cannot assign twice"), F.Reviews.ResolveLegacy(F.Session, *Chosen, TEXT("tr")));
	FEELocDraftSnapshot Mapping;
	TestTrue(TEXT("Pending assignment backed up"), FEELocDraftSnapshot::Capture(F.Session, F.Reviews, Mapping) &&
		Mapping.Cells.Num() == 1 && Mapping.Cells[0].bMapping && Mapping.Cells[0].Identity == Id);
	if (!F.Session.SaveChanges(F.Reviews, F.Error) || !F.Reopen(2)) { AddError(F.Error); return false; }
	TestTrue(TEXT("No remaining ambiguous records"), F.Reviews.GetUnresolved().IsEmpty());
	for (const auto& Entry : F.Session.GetEntries())
		TestEqual(TEXT("Only chosen record receives lock"), F.Reviews.IsLocked(*Entry, TEXT("tr")), Entry->GetIdentity() == Id);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocCIReportTest, "ExtendedFramework.Localization.Persistence.CIReport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocCIReportTest::RunTest(const FString& Parameters)
{
	FString Json;
	TestEqual(TEXT("Unreadable target"), EELocPipeline::EncodeValidation(nullptr, TEXT("Unknown"), Json), 2);
	EELocPipeline::FReleaseReport Report;
	Report.Errors = 2;
	Report.Summary = TEXT("private summary");
	for (int32 Index = 0; Index < 2; ++Index)
	{
		auto& Issue = Report.Issues.AddDefaulted_GetRef();
		Issue.RuleId = TEXT("TestRule");
		Issue.Culture = TEXT("tr");
		Issue.Message = TEXT("private text");
		Issue.Severity = EEELocIssueSeverity::Error;
	}
	TestEqual(TEXT("Release blocked"), EELocPipeline::EncodeValidation(&Report, TEXT("Game"), Json), 1);
	TestTrue(TEXT("Findings aggregated"), Json.Contains(TEXT("\"count\":2")) && Json.Contains(TEXT("TestRule")));
	TestFalse(TEXT("Diagnostics exclude entry text"), Json.Contains(TEXT("private")));
	Report = EELocPipeline::FReleaseReport();
	Report.bReady = true;
	TestEqual(TEXT("Ready"), EELocPipeline::EncodeValidation(&Report, TEXT("Game"), Json), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocRecoveryTest, "ExtendedFramework.Localization.Persistence.DraftBeforeCommit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocRecoveryTest::RunTest(const FString& Parameters)
{
	FEELocPersistenceFixture F;
	if (!F.Create()) { AddError(F.Error); return false; }
	const auto Entry = F.Session.GetEntries()[0];
	const auto DraftPath = F.Folder / TEXT("recovery/draft.json");
	const FString Culture = TEXT("tr");
	const FString Buffer = TEXT("  Tırman {Key} 🌙\n");
	const auto Original = F.Session.GetFileRevisions();
	TestTrue(TEXT("Other language review only"), F.Reviews.AddComment(*Entry, TEXT("de"), TEXT("Voiceover")));
	FEELocDraftSnapshot Source;
	if (!FEELocDraftSnapshot::Capture(F.Session, F.Reviews, Source, Entry, Culture, Buffer, TEXT("Needs context")) ||
		!Source.Save(DraftPath)) { AddError(TEXT("Draft capture failed")); return false; }
	TestFalse(TEXT("Does not flush uncommitted text"), F.Session.HasUnsavedChanges());
	TestFalse(TEXT("No sidecar created by draft capture"), IFileManager::Get().FileExists(*F.ReviewsPath));
	for (const auto& File : Original) TestEqual(TEXT("Archive unchanged"), F.Revision(File.Key), File.Value);
	FEELocDraftSnapshot Restored;
	TestFalse(TEXT("Different target rejected"), Restored.Load(DraftPath, TEXT("Other")));
	if (!Restored.Load(DraftPath, F.Session.GetTargetId())) { AddError(TEXT("Load failed")); return false; }
	TestEqual(TEXT("Both cultures"), Restored.Cells.Num(), 2);
	const auto* Cell = Restored.Cells.FindByPredicate([](const auto& C){ return C.Culture == TEXT("tr"); });
	if (!Cell) return false;
	TestEqual(TEXT("Last character and whitespace"), Cell->Text, Buffer);
	TestTrue(TEXT("Note buffer"), Cell->Comments.Num() == 1 && Cell->Comments[0].Contains(TEXT("Needs context")));
	TestFalse(TEXT("Unmodified base"), Cell->Conflicts(Entry->Translations.FindChecked(Culture)));
	FEELocTranslation External = Entry->Translations.FindChecked(Culture);
	External.Text.ToUpperInline();
	TestTrue(TEXT("Case-only external change conflicts"), Cell->Conflicts(External));
	External.Text = Cell->Text;
	TestFalse(TEXT("Same result"), Cell->Conflicts(External));
	External.State = EEELocEntryState::Stale;
	TestTrue(TEXT("Stale requires opt-in"), Cell->Conflicts(External));
	auto StateOnly = *Cell;
	StateOnly.bEditText = false;
	StateOnly.bEditState = true;
	TestTrue(TEXT("State-only changes cannot silently follow changed text"), StateOnly.Conflicts(External));
	FFileHelper::SaveStringToFile(TEXT("{}"), *DraftPath);
	TestFalse(TEXT("Invalid backup rejected"), Restored.Load(DraftPath, F.Session.GetTargetId()));
	TestEqual(TEXT("Failed load preserves state"), Restored.Cells.Num(), 2);
	if (!F.Reopen()) return false;
	TestFalse(TEXT("Foreign selection rejected"), FEELocDraftSnapshot::Capture(F.Session, F.Reviews, Source, Entry, Culture, Buffer));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocReviewHistoryTest, "ExtendedFramework.Localization.Persistence.HistoryAndProvider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocReviewHistoryTest::RunTest(const FString& Parameters)
{
	FEELocPersistenceFixture F;
	if (!F.Create()) { AddError(F.Error); return false; }
	const FString Culture = TEXT("tr");
	auto Row = F.Session.GetEntries()[0];
	const FString Prior = Row->Translations.FindChecked(Culture).Text;
	const FString Text = TEXT("Devam et");
	if (!F.Session.SetTranslation(Row, Culture, Text, F.Error) ||
		!F.Reviews.SetState(*Row, Culture, EEELocReviewState::MachineDraft, FString(), Row->SourceText, TEXT("LocalExample"), &Prior) ||
		!F.Reviews.SetState(*Row, Culture, EEELocReviewState::HumanReviewed, TEXT("QA"), Row->SourceText) ||
		!F.Reviews.SetState(*Row, Culture, EEELocReviewState::Locked, TEXT("QA"), Row->SourceText) ||
		!F.Reviews.Unlock(*Row, Culture) || !F.Session.SaveChanges(F.Reviews, F.Error) || !F.Reopen())
	{
		AddError(TEXT("Review history setup failed. ") + F.Error);
		return false;
	}
	Row = F.Session.GetEntries()[0];
	const auto Record = F.Reviews.GetRecord(*Row, Culture);
	if (!TestEqual(TEXT("Baseline, draft, approval, lock and unlock"), Record.History.Num(), 5)) return false;
	TestEqual(TEXT("Original text"), Record.History[0].Text, Prior);
	TestEqual(TEXT("Provider name"), Record.History[1].Provider, FString(TEXT("LocalExample")));
	TestEqual(TEXT("Unlock retained"), Record.History.Last().Action, FString(TEXT("Unlock")));
	TestTrue(TEXT("Valid approval retained"), Record.IsApproved(*Row, Culture));
	F.Session.SetTranslation(Row, Culture, TEXT("Geri"), F.Error);
	F.Reviews.SetState(*Row, Culture, EEELocReviewState::Draft, FString(), Row->SourceText);
	TestFalse(TEXT("New draft unapproved"), F.Reviews.GetRecord(*Row, Culture).IsApproved(*Row, Culture));
	TestTrue(TEXT("Revert"), F.Session.RevertCell(Row, Culture, F.Reviews));
	TestTrue(TEXT("Original history retained"), Record == F.Reviews.GetRecord(*Row, Culture));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocBufferedEditorTest, "ExtendedFramework.Localization.Workbench.BufferAndLiveChecks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEELocBufferedEditorTest::RunTest(const FString& Parameters)
{
	if (!FSlateApplication::IsInitialized()) { AddWarning(TEXT("Requires Slate.")); return true; }
	FEELocPersistenceFixture F;
	if (!F.Create()) { AddError(F.Error); return false; }
	const auto Panel = SNew(SEELocalizationWorkbenchPanel).Isolated(true);
	Panel->Session = MakeShared<FEELocalizationSession>(MoveTemp(F.Session));
	Panel->ReviewStore = MakeShared<FEELocReviewStore>(MoveTemp(F.Reviews));
	Panel->SelectedTarget = F.Name;
	Panel->SelectedCulture = TEXT("tr");
	Panel->RefreshFilteredEntries(false);
	const auto Row = Panel->SelectedEntry;
	if (!Row) return false;
	const FString Last = TEXT("Şimdi devam et!");
	Panel->UpdateBuffer(Last);
	Panel->NoteDraft = TEXT("Test note");
	TestTrue(TEXT("Buffer and note are pending before Enter"), Panel->IsDirty());
	TestFalse(TEXT("Archive remains clean while typing"), Panel->Session->HasUnsavedChanges());
	TestTrue(TEXT("Buffer visible"), Panel->Editor->GetText().ToString().Equals(Last, ESearchCase::CaseSensitive));
	Panel->RunValidation();
	TestEqual(TEXT("Validation flushes last character"), Row->Translations.FindChecked(TEXT("tr")).Text, Last);
	TestEqual(TEXT("Note persisted in session"), Panel->ReviewStore->GetRecord(*Row,TEXT("tr")).Comments.Num(), 1);
	const auto Other = Panel->Issues.FindByPredicate([](const auto& Issue) { return Issue->Culture == TEXT("de"); });
	if (!Other) { AddError(TEXT("Missing translation in second language not detected")); return false; }
	const auto Prior = *Other;
	Panel->UpdateBuffer(TEXT("Devam edelim"));
	Panel->FlushEditor();
	Panel->ApplyPendingIssues();
	TestTrue(TEXT("Unrelated findings retained"), Panel->Issues.Contains(Prior));
	TestTrue(TEXT("Still unsaved"), Panel->IsDirty());
	TestFalse(TEXT("No review file written"), IFileManager::Get().FileExists(*F.ReviewsPath));
	return true;
}

#endif
