// Copyright Moon Punch Games. All Rights Reserved.

#include "CoreMinimal.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Localization/Glossary/EEGlossaryIndex.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Pseudo/EELocPseudo.h"
#include "Localization/Validation/EELocFormat.h"
#include "Localization/Validation/EELocLayout.h"
#include "Localization/Validation/EELocalizationValidator.h"
#include "Localization/Validation/EFLocalizationLayoutProfiles.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocFormatTest, "ExtendedFramework.Localization.Quality.ProtectedTokens",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEELocFormatTest::RunTest(const FString& Parameters)
{
	const auto Accepts = [](const FString& Source, const FString& Target)
	{
		return EELocFormat::FPattern(Source).Compare(EELocFormat::FPattern(Target)).Message.IsEmpty();
	};
	TestTrue(TEXT("Named arguments can move"), Accepts(TEXT("{A} {B} {A}"), TEXT("{B}{A}{A}")));
	TestFalse(TEXT("Named arguments are case sensitive"), Accepts(TEXT("{Count}"), TEXT("{count}")));
	TestFalse(TEXT("Multiplicity"), Accepts(TEXT("{A} / {A}"), TEXT("{A}")));
	TestFalse(TEXT("Extra argument"), Accepts(TEXT("Use"), TEXT("Kullan {Key}")));
	TestFalse(TEXT("Unterminated argument"), Accepts(TEXT("A"), TEXT("B {Key")));
	TestFalse(TEXT("Whitespace-only argument"), Accepts(TEXT("{  }"), TEXT("{  }")));
	TestTrue(TEXT("Escaped braces and ordinary percentages"), Accepts(
		TEXT("`{Key`} {{Name}} 100% of all"), TEXT("`{Tuş`} {{Ad}} %100")));
	TestFalse(TEXT("Percent escape is not an argument"), Accepts(TEXT("%%d"), TEXT("%d")));
	TestFalse(TEXT("Sequential order"), Accepts(TEXT("%s %03d"), TEXT("%03d %s")));
	TestFalse(TEXT("Width"), Accepts(TEXT("%03d"), TEXT("%d")));
	TestFalse(TEXT("Type"), Accepts(TEXT("%llu"), TEXT("%lld")));
	TestFalse(TEXT("Precision"), Accepts(TEXT("%*.*f"), TEXT("%*.2f")));
	TestFalse(TEXT("Space flag"), Accepts(TEXT("% d"), TEXT("%d")));
	TestTrue(TEXT("Positional order"), Accepts(TEXT("%1$s %2$03d"), TEXT("%2$03d %1$s")));
	TestTrue(TEXT("Nested UE tags"), Accepts(TEXT("<b><i>Map</></>"), TEXT("<b><i>Karte</></>")));
	TestFalse(TEXT("Closing tag before opening"), Accepts(TEXT("<b>Map</>"), TEXT("</>Harita<b>")));
	TestFalse(TEXT("Changed tag hierarchy"), Accepts(TEXT("<b><i>Map</></>"), TEXT("<b>Harita</><i></>")));
	TestFalse(TEXT("Crossed close"), Accepts(TEXT("Map"), TEXT("<b><i>Map</b></i>")));
	TestFalse(TEXT("Protected attributes"), Accepts(TEXT("<img id=\"1>0\"/>"), TEXT("<img id=\"2>0\"/>")));
	TestTrue(TEXT("Comparison sign"), Accepts(TEXT("x < 3"), TEXT("3 > x")));

	const FString Source = TEXT("{Count}|plural(one=shard,other=shards)");
	TestTrue(TEXT("Target may use fewer branches"), Accepts(Source, TEXT("{Count}|plural(other=parça)")));
	TestTrue(TEXT("Target may add plural categories"), Accepts(Source, TEXT("{Count}|plural(one=قطعة,two=قطعتان,other=قطع)")));
	TestFalse(TEXT("Bad branch fallback"), Accepts(Source, TEXT("{Count}|plural(one=parça)")));
	TestFalse(TEXT("Duplicate branch"), Accepts(Source, TEXT("{Count}|plural(other=a,other=b)")));
	TestFalse(TEXT("Branch stripped"), Accepts(Source, TEXT("{Count} parça")));
	TestFalse(TEXT("Unknown argument in added branch"), Accepts(Source, TEXT("{Count}|plural(two={X},other=قطع)")));
	TestFalse(TEXT("Missing nested argument"), Accepts(TEXT("{N}|plural(one={Name},other={Name})"), TEXT("{N}|plural(other=adı)")));
	TestFalse(TEXT("Malformed modifier"), Accepts(Source, TEXT("{Count}|plural(other=parça")));

	const FString Format = TEXT("<b>{Name}</> %03d %% {Name} {Count}|plural(one=shard,other=shards)");
	const TArray<FString> Expected = {TEXT("<b>"), TEXT("{Name}"), TEXT("</>"), TEXT("%03d"), TEXT("%%"), TEXT("{Name}"), TEXT("{Count}")};
	TestTrue(TEXT("Provider receives exact tokens in source order"), FEELocValidator::ProtectedTokens(Format) == Expected);
	for (EEELocPseudoType Mode : EELocPseudo::AllTypes)
	{
		const FString Preview = EELocPseudo::Transform(Format, Mode);
		TestTrue(TEXT("Pseudo keeps the format valid"), Accepts(Format, Preview));
		TestTrue(TEXT("Pseudo and provider agree"), FEELocValidator::ProtectedTokens(Preview) == Expected);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocGlossaryTest, "ExtendedFramework.Localization.Quality.Glossary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEELocGlossaryTest::RunTest(const FString& Parameters)
{
	UEFLocalizationGlossary* Glossary = NewObject<UEFLocalizationGlossary>();
	Glossary->TargetName = TEXT("QualityTest");
	FEFGlossaryTerm& Term = Glossary->Terms.AddDefaulted_GetRef();
	Term.Term = TEXT("moon shard");
	Term.FeatureTags.Add(TEXT("Quest"));
	Term.ApprovedTranslations.Add(TEXT("tr"), TEXT("ay parçası"));
	Term.ForbiddenAlternatives.Add(TEXT("ay taşı"));
	Term.Notes = TEXT("Collectible");
	FEFGlossaryTerm& Name = Glossary->Terms.AddDefaulted_GetRef();
	Name.Term = TEXT("Ay");
	Name.bDoNotTranslate = true;
	const FEEGlossaryIndex Index(*Glossary);
	const TSharedPtr<FEELocEntry> Entry = MakeShared<FEELocEntry>();
	Entry->Namespace = TEXT("Quest.HUD");
	Entry->TargetName = Glossary->TargetName;
	Entry->SourceText = TEXT("Collect moon shards and one moon shard");
	TArray<FString> Notes;
	Index.AppendNotes(Entry->SourceText, TEXT("tr-TR"), TEXT("Quest"), TEXT("Other"), Notes);
	Index.AppendNotes(Entry->SourceText, TEXT("tr-TR"), TEXT("QuestLog"), Entry->TargetName, Notes);
	Index.AppendNotes(TEXT("kayıt {Ay} <img id=\"Ay\"/>"), TEXT("tr"), Entry->Namespace, Entry->TargetName, Notes);
	TestTrue(TEXT("Target, namespace, word and syntax boundaries"), Notes.IsEmpty());
	Index.AppendNotes(Entry->SourceText, TEXT("tr-TR"), Entry->Namespace, Entry->TargetName, Notes);
	TestTrue(TEXT("Single regional fallback hint"), Notes.Num() == 1 && Notes[0].Contains(TEXT("ay parçası"))
		&& Notes[0].Contains(TEXT("Collectible")) && Notes[0].Contains(TEXT("ay taşı")));

	TArray<FEELocIssue> Issues;
	Index.Validate(Entry, TEXT("tr-TR"), Entry->SourceText, TEXT("Ay parçasını topla"), Issues);
	TestTrue(TEXT("Turkish case suffix"), Issues.IsEmpty());
	Index.Validate(Entry, TEXT("tr"), Entry->SourceText, TEXT("Bir ay taşı al"), Issues);
	TestTrue(TEXT("Forbidden alternative is an error with a translation range"), Issues.Num() == 2
		&& Issues[0].Severity == EEELocIssueSeverity::Error && Issues[0].Start == 4 && !Issues[0].bSourceText);
	TestTrue(TEXT("Missing preferred term is a source warning"), Issues.Num() == 2
		&& Issues[1].Severity == EEELocIssueSeverity::Warning && Issues[1].bSourceText && Issues[1].Start == 8);
	Issues.Reset();
	Index.Validate(Entry, TEXT("tr"), TEXT("Ay"), TEXT("kayıt"), Issues);
	TestTrue(TEXT("Verbatim terms cannot match inside words"), Issues.Num() == 1 && Issues[0].bSourceText);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocQualityParityTest, "ExtendedFramework.Localization.Quality.L06EditorAndBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEELocQualityParityTest::RunTest(const FString& Parameters)
{
	FEELocalizationSession Session;
	const TSharedPtr<FEELocEntry> Entry = MakeShared<FEELocEntry>();
	Entry->TargetName = TEXT("QualityTest");
	Entry->Namespace = TEXT("IntentionallyBroken");
	Entry->Key = TEXT("L06");
	Entry->SourceText = TEXT("A {Key} B {Key}");
	FEELocTranslation& Translation = Entry->Translations.FindOrAdd(TEXT("tr"));
	Translation.State = EEELocEntryState::Translated;
	Translation.Text = TEXT("{Key}");
	Session.Entries.Add(Entry);

	FEELocValidator& Validator = FEELocValidator::Get();
	TArray<FEELocIssue> Editor;
	TArray<FEELocIssue> Batch;
	TestFalse(TEXT("Missing token blocks approval and inbound drafts"), Validator.ValidateCandidate(Entry, TEXT("tr"), Translation.Text, Editor));
	Validator.ValidateAll(Session, Batch);
	const auto Errors = [](const FEELocIssue& Issue) { return Issue.Severity == EEELocIssueSeverity::Error; };
	TestEqual(TEXT("One error in the editor"), Editor.FilterByPredicate(Errors).Num(), 1);
	TestEqual(TEXT("One error in batch"), Batch.FilterByPredicate(Errors).Num(), 1);
	const FEELocIssue* A = Editor.FindByPredicate(Errors);
	const FEELocIssue* B = Batch.FindByPredicate(Errors);
	if (!A || !B) { return false; }
	TestTrue(TEXT("Same id, severity, culture, revisions and range"),
		A->RuleId == TEXT("Placeholders") && A->RuleId == B->RuleId && A->Culture == TEXT("tr") && A->Culture == B->Culture
		&& A->EntryIdentity == Entry->GetIdentity() && A->EntryIdentity == B->EntryIdentity
		&& A->SourceRevision == B->SourceRevision && A->TranslationRevision == B->TranslationRevision
		&& A->bSourceText && B->bSourceText && A->Start == 10 && A->Start == B->Start && A->Length == 5 && A->Length == B->Length);
	TestFalse(TEXT("Blank candidate"), Validator.ValidateCandidate(Entry, TEXT("tr"), TEXT("  "), Editor));
	TestTrue(TEXT("Corrected candidate clears prior errors"), Validator.ValidateCandidate(Entry, TEXT("tr"), TEXT("{Key} + {Key}"), Editor));
	TestEqual(TEXT("Validation never edits the archive draft"), Translation.Text, FString(TEXT("{Key}")));

	const TSharedPtr<FEELocEntry> Duplicate = MakeShared<FEELocEntry>();
	Duplicate->TargetName = Entry->TargetName;
	Duplicate->Namespace = Entry->Namespace;
	Duplicate->Key = Entry->Key;
	Duplicate->SourceText = TEXT("a {Key} B {Key}");
	Session.Entries.Add(Duplicate);
	Batch.Reset();
	Validator.ValidateAll(Session, Batch);
	TestTrue(TEXT("Case-only change to the same source identity is a conflict"), Batch.ContainsByPredicate(
		[](const FEELocIssue& Item) { return Item.RuleId == TEXT("Identity") && Item.Severity == EEELocIssueSeverity::Error; }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocLayoutSamplesTest, "ExtendedFramework.Localization.Quality.LayoutSamples",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEELocLayoutSamplesTest::RunTest(const FString& Parameters)
{
	FEFLocalizationLayoutProfile Profile;
	Profile.CountSamples = {1, 12};
	Profile.TokenSamples.Add(TEXT("{Key}"), TEXT("Left Shift"));
	Profile.TokenSamples.Add(TEXT("%03d"), TEXT("007"));
	TArray<FString> Samples;
	FString Reason;
	const FString Pattern = TEXT("{Count} {Count}|plural(one=shard,other=shards) · {Key} · %03d %%");
	TestTrue(TEXT("Target culture samples"), EELocLayout::BuildSamples(Profile, TEXT("en"), Pattern, Samples, Reason));
	TestTrue(TEXT("Real count, branch and verbatim substitutions"), Samples.Num() == 2
		&& Samples[0] == TEXT("1 shard · Left Shift · 007 %") && Samples[1] == TEXT("12 shards · Left Shift · 007 %"));
	TestFalse(TEXT("Missing sample is not a successful measurement"),
		EELocLayout::BuildSamples(Profile, TEXT("en"), TEXT("Hello {Name}"), Samples, Reason));
	TestTrue(TEXT("Reason and no stale samples"), Samples.IsEmpty() && Reason.Contains(TEXT("{Name}")));
	TestFalse(TEXT("Plain text profiles do not pretend to measure markup"),
		EELocLayout::BuildSamples(Profile, TEXT("en"), TEXT("<b>Map</>"), Samples, Reason));
	Profile.CountSamples.Reset();
	TestFalse(TEXT("Count set is required"), EELocLayout::BuildSamples(Profile, TEXT("en"), Pattern, Samples, Reason));
	return true;
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
