// Copyright Moon Punch Games. All Rights Reserved.
#include "EELocRelease.h"
#if WITH_EDITOR
#include "Misc/Crc.h"
#include "EELocOperations.h"

bool EELocPipeline::IsFresh(const FEELocIssue& Issue, const FEELocalizationSession& Session)
{
	if (!Session.Contains(Issue.Entry) || Issue.Entry->GetIdentity() != Issue.EntryIdentity ||
	    FCrc::StrCrc32(*Issue.Entry->SourceText) != Issue.SourceRevision)
		return false;
	const auto* Cell = Issue.Entry->Translations.Find(Issue.Culture);
	return Issue.Culture.IsEmpty() || (Cell && FCrc::StrCrc32(*Cell->Text) == Issue.TranslationRevision);
}

FString EELocPipeline::NormalizeWhitespace(const FString& Source, const FString& Text)
{
	int32 Start = 0, End = Source.Len();
	while (Start < End && FChar::IsWhitespace(Source[Start]))
		++Start;
	while (End > Start && FChar::IsWhitespace(Source[End - 1]))
		--End;
	return Source.Left(Start) + Text.TrimStartAndEnd() + Source.Mid(End);
}

EELocPipeline::FReleaseReport EELocPipeline::ValidateRelease(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews)
{
	FReleaseReport Report;
	if (!Session.IsOpen() || Session.GetEntries().IsEmpty() || Session.GetForeignCultures().IsEmpty())
	{
		Report.Summary = TEXT("Open a non-empty target with at least one foreign culture.");
		return Report;
	}
	FEELocValidator::Get().ValidateAll(Session, Report.Issues);
	Report.Issues.RemoveAll(
	    [&Reviews](const FEELocIssue& Issue)
	    {
		    if (!Issue.Entry || Issue.RuleId != TEXT("TranslationState") || Issue.Severity == EEELocIssueSeverity::Error)
			    return false;
		    const auto* Value = Issue.Entry->Translations.Find(Issue.Culture);
		    return Value && Value->State == EEELocEntryState::Identical &&
			       Reviews.Peek(*Issue.Entry, Issue.Culture).IsApproved(*Issue.Entry, Issue.Culture);
	    });
	Report.Issues.StableSort([](const FEELocIssue& A, const FEELocIssue& B)
	                         { return A.Severity == EEELocIssueSeverity::Error && B.Severity != EEELocIssueSeverity::Error; });
	for (const auto& Issue : Report.Issues)
		Report.Errors += Issue.Severity == EEELocIssueSeverity::Error;
	for (const auto& Culture : Session.GetForeignCultures())
	{
		int32 Pending = 0, Unsaved = 0, Missing = 0, Stale = 0, Errors = 0, Warnings = 0;
		for (const auto& Issue : Report.Issues)
			if (Issue.Culture == Culture)
			{
				if (Issue.Severity == EEELocIssueSeverity::Error) ++Errors;
				else ++Warnings;
			}
		for (const auto& Entry : Session.GetEntries())
		{
			const auto* Cell = Entry->Translations.Find(Culture);
			Missing += !Cell || Cell->State == EEELocEntryState::Missing;
			Stale += Cell && Cell->State == EEELocEntryState::Stale;
			Unsaved += Session.IsDirty(Entry, Culture) || Reviews.IsDirty(*Entry, Culture);
			if (!Reviews.Peek(*Entry, Culture).IsApproved(*Entry, Culture))
				++Pending;
		}
		Report.Pending += Pending;
		Report.Unsaved += Unsaved;
		Report.ByCulture += FString::Printf(TEXT("%s   ·   %d missing   ·   %d stale   ·   %d pending   ·   %d unsaved   ·   %d errors   ·   %d warnings\n"),
			*Culture, Missing, Stale, Pending, Unsaved, Errors, Warnings);
		if (Pending)
			Report.Summary += FString::Printf(TEXT("%s · %d pending   "), *Culture, Pending);
	}
	Report.bDirty = Session.HasUnsavedChanges() || Reviews.HasUnsavedChanges();
	Report.Summary += FString::Printf(TEXT("%d errors · %d warnings%s"), Report.Errors, Report.Issues.Num() - Report.Errors,
	                                  Report.bDirty ? TEXT(" · unsaved changes") : TEXT(""));
	if (Report.bDirty || Report.Errors || Report.Pending)
		return Report;
	FString Error;
	if (!CheckRevisions(Session, Reviews, Error))
	{
		Report.Summary = Error;
		return Report;
	}
	Report.bReady = true;
	return Report;
}
#endif
