// Copyright Moon Punch Games. All Rights Reserved.
#include "EELocProjectMemory.h"
#if WITH_EDITOR
#include "Localization/Model/EELocFileTransaction.h"
#include "Localization/Pipeline/EELocOperations.h"
#include "Misc/Crc.h"
#include "Misc/ScopedSlowTask.h"

FEELocProjectMemory::FIndex FEELocProjectMemory::Build(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews,
                                                       const FString& Culture)
{
	FIndex Index;
	Index.Directory = Session.GetTargetDirectory();
	Index.Files = Session.GetFileRevisions();
	Index.Files.Add(Reviews.GetFilePath(), Reviews.GetFileRevision());
	for (const auto& Entry : Session.GetEntries())
	{
		if (!Reviews.Peek(*Entry, Culture).IsApproved(*Entry, Culture))
			continue;
		const auto& Cell = Entry->Translations.FindChecked(Culture);
		Index.Matches.Add(FCrc::StrCrc32(*Entry->SourceText),
		                  FCandidate{Session.GetTargetName(), Entry->Namespace, Entry->Key, Entry->SourceLocation, Entry->SourceText, Cell.Text,
		                             Entry->GetIdentity()});
	}
	return Index;
}

bool FEELocProjectMemory::Current(const FString& Target) const
{
	const auto* Index = Indices.Find(Target);
	FString Error, CurrentRevision;
	if (!Index || !EELocPersistence::Recover(Index->Directory, Error, false))
		return false;
	for (const auto& File : Index->Files)
		if (!EELocPersistence::Snapshot(File.Key, CurrentRevision, Error) || CurrentRevision != File.Value)
			return false;
	return true;
}

bool FEELocProjectMemory::Find(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews, uint64 Revision,
                               const FEELocEntry& Entry, const FString& Culture, TArray<FCandidate>& Candidates, TArray<FString>& Unavailable)
{
	Candidates.Reset();
	Unavailable.Reset();
	if (Foreign != Culture || Native != Session.GetNativeCulture() || ActiveTarget != Session.GetTargetName())
	{
		Indices.Reset();
		Foreign = Culture;
		Native = Session.GetNativeCulture();
		ActiveTarget = Session.GetTargetName();
	}
	TArray<FString> Targets;
	FEELocalizationSession::GetAvailableTargets(Targets);
	FScopedSlowTask Progress(Targets.Num(), NSLOCTEXT("EELocSuggestions", "ReadingMemory", "Reading approved translations…"));
	Progress.MakeDialogDelayed(0.4f, true);
	for (const FString& Target : Targets)
	{
		Progress.EnterProgressFrame();
		if (Progress.ShouldCancel())
			return false;
		const auto* Existing = Indices.Find(Target);
		if (!Existing || (Existing->bActive && Existing->Revision != Revision) || !Current(Target))
		{
			if (Target == ActiveTarget)
			{
				FString Error;
				if (!EELocPipeline::CheckRevisions(Session, Reviews, Error))
				{
					Unavailable.Add(Target);
					continue;
				}
				auto Index = Build(Session, Reviews, Culture);
				Index.bActive = true;
				Index.Revision = Revision;
				Indices.Add(Target, MoveTemp(Index));
			}
			else
			{
				FEELocalizationSession Other;
				FEELocReviewStore OtherReviews;
				FString Error;
				// Passive lookups must never repair or write another target.
				if (!Other.Open(Target, Error, false) || !OtherReviews.Load(Other, Error))
				{
					Unavailable.Add(Target);
					continue;
				}
				if (Other.GetNativeCulture() != Native || !Other.GetForeignCultures().Contains(Foreign))
					continue;
				Indices.Add(Target, Build(Other, OtherReviews, Culture));
			}
		}
		const auto& Index = Indices.FindChecked(Target);
		for (auto It = Index.Matches.CreateConstKeyIterator(FCrc::StrCrc32(*Entry.SourceText)); It; ++It)
		{
			const auto& Match = It.Value();
			// CRC is only a lookup accelerator. Never substitute a different source or case.
			if (Match.Identity == Entry.GetIdentity() || !Match.Source.Equals(Entry.SourceText, ESearchCase::CaseSensitive))
				continue;
			auto& Result = Candidates.Add_GetRef(Match);
			Result.Rank = (Match.Target == ActiveTarget ? 1 : 0) + (Match.Namespace == Entry.Namespace ? 2 : 0) +
			              (!Match.Location.IsEmpty() && Match.Location == Entry.SourceLocation ? 4 : 0);
		}
	}
	Candidates.StableSort([](const FCandidate& A, const FCandidate& B) { return A.Rank > B.Rank; });
	return true;
}
#endif
