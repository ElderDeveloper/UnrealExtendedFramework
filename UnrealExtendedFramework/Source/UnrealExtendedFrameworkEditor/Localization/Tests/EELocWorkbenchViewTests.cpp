// Copyright Moon Punch Games. All Rights Reserved.
#include "CoreMinimal.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Localization/Glossary/EEGlossaryIndex.h"
#include "Localization/UI/EELocViewModel.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocReviewViewTest, "ExtendedFramework.Localization.Workbench.ReviewQueueAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEELocReviewViewTest::RunTest(const FString& Parameters)
{
	const FString Tr = TEXT("tr");
	FEELocEntry Entry;
	Entry.SourceText = TEXT("Enter");
	FEELocReviewRecord Review;
	auto& Cell = Entry.Translations.Add(Tr);
	TestFalse(TEXT("Missing text belongs in Missing"), EELocView::NeedsReview(Entry, Tr, Review));
	Cell.State = EEELocEntryState::Translated;
	Cell.Text = TEXT("Gir");
	Review.State = EEELocReviewState::MachineDraft;
	TestTrue(TEXT("Draft awaits review"), EELocView::NeedsReview(Entry, Tr, Review));
	Review.State = EEELocReviewState::HumanReviewed;
	Review.SourceTextAtReview = Entry.SourceText;
	Review.TranslationTextAtReview = Cell.Text;
	TestFalse(TEXT("Current human approval leaves queue"), EELocView::NeedsReview(Entry, Tr, Review));
	Review.State = EEELocReviewState::Locked;
	Review.bReviewedBeforeLock = true;
	Entry.SourceText = TEXT("Step inside");
	TestTrue(TEXT("Outdated locked approvals need attention"), EELocView::NeedsReview(Entry, Tr, Review));
	TestFalse(TEXT("Queue applies to one language"), EELocView::NeedsReview(Entry, TEXT("de"), Review));

	EELocView::FTextHistory Undo;
	FString Value;
	Undo.Remember(TEXT("Gir"));
	Undo.Remember(TEXT("İçeri gir"));
	TestTrue(TEXT("Undo"), Undo.Restore(false, TEXT("İçeri gir!"), Value) && Value == TEXT("İçeri gir"));
	TestTrue(TEXT("Redo"), Undo.Restore(true, TEXT("İçeri gir"), Value) && Value == TEXT("İçeri gir!"));
	Undo.Restore(false, TEXT("İçeri gir!"), Value);
	Undo.Remember(TEXT("İçeri gel"));
	TestFalse(TEXT("Independent edit drops redo"), Undo.Restore(true, TEXT("Çık"), Value));
	Undo.Reset();
	TestFalse(TEXT("No undo across rows"), Undo.Restore(false, TEXT("Çık"), Value));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocIssueViewTest, "ExtendedFramework.Localization.Workbench.CellFindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEELocIssueViewTest::RunTest(const FString& Parameters)
{
	const auto Row = MakeShared<FEELocEntry>();
	Row->SourceText = TEXT("Press {Key} to climb");
	const FString Culture = TEXT("tr");
	auto& Cell = Row->Translations.Add(Culture);
	Cell.Text = TEXT("Tırmanmak için tuşa bas");
	Cell.State = EEELocEntryState::Translated;
	TArray<FEELocIssue> Issues;
	FEELocValidator::Get().ValidateStoredCell(Row, Culture, Issues);
	const auto* Problem = Issues.FindByPredicate([](const FEELocIssue& Item){return Item.RuleId == TEXT("Placeholders");});
	if (!TestNotNull(TEXT("Missing token has a finding"), Problem)) return false;
	TestTrue(TEXT("Highlight the precise source token"), Problem->bSourceText &&
		EELocView::Highlight(*Problem, Row->SourceText) == TEXT("{Key}"));
	TestFalse(TEXT("Other language excluded"), EELocView::IsCultureVisible(*Problem, TEXT("de")));
	FEELocIssue Global;
	TestTrue(TEXT("Identity error survives active culture filter"), EELocView::IsCultureVisible(Global, Culture));
	Global.Start = MAX_int32 - 2;
	Global.Length = 7;
	TestTrue(TEXT("Invalid third-party offsets fail closed"), EELocView::Highlight(Global, Row->SourceText).IsEmpty());
	Cell.Text = TEXT("Tırmanmak için {Key} tuşuna bas");
	FEELocValidator::Get().ValidateStoredCell(Row, Culture, Issues);
	TestFalse(TEXT("Resolved token error removed"), Issues.ContainsByPredicate([](const FEELocIssue& Item)
		{return Item.RuleId == TEXT("Placeholders");}));
	Cell.Text.Reset();
	Cell.State = EEELocEntryState::Missing;
	FEELocValidator::Get().ValidateStoredCell(Row, Culture, Issues);
	TestTrue(TEXT("Edited empty cell receives same state warning as release"), Issues.ContainsByPredicate([](const FEELocIssue& Item)
		{return Item.RuleId == TEXT("TranslationState") && Item.Severity == EEELocIssueSeverity::Warning;}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocTermViewTest, "ExtendedFramework.Localization.Workbench.GlossaryInsertion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEELocTermViewTest::RunTest(const FString& Parameters)
{
	auto* Glossary = NewObject<UEFLocalizationGlossary>();
	Glossary->TargetName = TEXT("Game");
	auto& Term = Glossary->Terms.AddDefaulted_GetRef();
	Term.Term = TEXT("moon shard");
	Term.FeatureTags.Add(TEXT("Quest"));
	Term.ApprovedTranslations.Add(TEXT("tr"), TEXT("ay parçası"));
	Term.ForbiddenAlternatives.Add(TEXT("ay taşı"));
	Term.Notes = TEXT("Story only");
	auto& Name = Glossary->Terms.AddDefaulted_GetRef();
	Name.Term = TEXT("Mira");
	Name.bDoNotTranslate = true;
	FEEGlossaryIndex Index(*Glossary);
	FEELocEntry Entry;
	Entry.TargetName = TEXT("Game");
	Entry.Namespace = TEXT("Quest.HUD");
	Entry.SourceText = TEXT("Collect moon shards");
	TArray<FEEGlossaryItem> Terms;
	Index.AppendTerms(Entry, TEXT("tr-TR"), false, Terms);
	TestTrue(TEXT("Insert preferred text only, never notes or disallowed text"), Terms.Num() == 1 &&
		Terms[0].Preferred == TEXT("ay parçası") && Terms[0].Description.Contains(TEXT("ay taşı")) &&
		Terms[0].Description.Contains(TEXT("Story only")));
	Terms.Reset();
	Index.AppendTerms(Entry, TEXT("tr"), true, Terms);
	TestTrue(TEXT("Browser includes unrelated verbatim terms"), Terms.Num() == 2 && Terms.ContainsByPredicate(
		[](const FEEGlossaryItem& Item){return Item.Preferred == TEXT("Mira");}));
	Terms.Reset();
	Entry.TargetName = TEXT("Other");
	Index.AppendTerms(Entry, TEXT("tr"), true, Terms);
	TestTrue(TEXT("Full browser still respects target boundary"), Terms.IsEmpty());
	return true;
}
#endif
