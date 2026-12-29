// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "Containers/Ticker.h"
#include "Localization/Providers/EELocTranslationProvider.h"
#include "Localization/Glossary/EEGlossaryValidation.h"
#include "EELocProposals.h"
#include "Localization/Pipeline/EELocOperations.h"
#include "Localization/Providers/EELocDraftPolicy.h"
#include "Localization/Providers/EELocProjectMemory.h"

#define LOCTEXT_NAMESPACE "EELocSuggestions"

struct FEELocDraftJob
{
	TSharedPtr<IEELocTranslationProvider> Provider;
	FEELocDraftTicket Ticket;
	int32 Offset = 0;
	int32 SourceCharacters = 0;
	TArray<TSharedPtr<FEELocEntry>> Entries;
	TArray<FEELocTranslationRequest> Requests;
	TMap<FString,FString> Results;
	TFunction<void()> Cancel;
	FTSTicker::FDelegateHandle Timeout;
};

void SEELocalizationWorkbenchPanel::ShowSuggestions()
{
	if (bBusy || !CanEdit(SelectedEntry, SelectedCulture) || !FlushEditor()) return;
	TGuardValue<bool> Guard(bBusy,true);
	const auto Revision = EditRevision;
	const auto Destination = SelectedEntry;
	if (!ProjectMemory) ProjectMemory = MakeShared<FEELocProjectMemory>();
	TArray<FEELocProjectMemory::FCandidate> Candidates;
	TArray<FString> Unavailable;
	if (!ProjectMemory->Find(*Session,*ReviewStore,Revision,*Destination,SelectedCulture,Candidates,Unavailable)) return;
	TArray<EELocProposals::FRow> Rows;
	for (const auto& Candidate : Candidates)
	{
		auto& Row = Rows.AddDefaulted_GetRef();
		Row.Key = Candidate.Target + TEXT(" · ") + Candidate.Namespace + TEXT(".") + Candidate.Key;
		Row.Culture = SelectedCulture;
		Row.Source = Candidate.Source;
		Row.Incoming = Candidate.Text;
		Row.Local = EditorText;
		Row.Reason = Candidate.Location;
		auto Terms = FEEGlossaryValidationRule::GetNotes(Candidate.Source,SelectedCulture,Candidate.Namespace,Candidate.Target);
		if (!Terms.IsEmpty()) Row.Reason += TEXT("\n") + FString::Join(Terms,TEXT(" · "));
		TArray<FEELocIssue> Findings;
		if (Row.Incoming.Equals(Row.Local,ESearchCase::CaseSensitive))
		{
			Row.bBlocked = true;
			Row.Reason += TEXT("\nAlready used here.");
		}
		else if (!FEELocValidator::Get().ValidateCandidate(Destination,SelectedCulture,Row.Incoming,Findings))
		{
			Row.bBlocked = true;
			Row.Reason += TEXT("\nInvalid format for the selected entry.");
		}
	}
	const FString Skipped = Unavailable.IsEmpty() ? FString() : TEXT("  ·  Unavailable: ") + FString::Join(Unavailable,TEXT(", "));
	if (Rows.IsEmpty())
	{
		Report(LOCTEXT("NoMatches","No approved translation found for this source and language pair.").ToString() + Skipped);
		return;
	}
	const auto Summary = LOCTEXT("MemoryDetail","Choose one approved match to reuse as a draft. Similar usages are listed first.").ToString() + Skipped;
	if (!EELocProposals::Review(AsShared(), LOCTEXT("Memory","Project translation memory"),Summary,Rows,true)) return;
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const auto& Row = Rows[I];
		if (!Row.bSelected || Row.bBlocked) continue;
		FString Error;
		TArray<FEELocIssue> Findings;
		if (Revision != EditRevision || Destination != SelectedEntry || Row.Culture != SelectedCulture ||
			!CanEdit(Destination, SelectedCulture) || !Row.Local.Equals(EditorText,ESearchCase::CaseSensitive) ||
			!ProjectMemory->Current(Candidates[I].Target) || !EELocPipeline::CheckRevisions(*Session,*ReviewStore,Error) ||
			!FEELocValidator::Get().ValidateCandidate(Destination,SelectedCulture,Row.Incoming,Findings))
		{
			Report(LOCTEXT("NoticeThesourceor", "The source or destination changed. Compare suggestions again.").ToString(),true);
			return;
		}
		Stage(Destination,SelectedCulture,Row.Incoming);
		RefreshFilteredEntries();
		return;
	}
}

void SEELocalizationWorkbenchPanel::RunMachineDrafts(TSharedPtr<IEELocTranslationProvider> Provider, bool bAllVisible)
{
	if (bBusy || !Provider || DraftJob || !FlushEditor() || !Session->IsOpen()) return;
	if (!EELocDraftPolicy::Permitted(SelectedTarget))
	{
		Report(LOCTEXT("Disabled","Provider access is disabled for this target. Check the project editor settings.").ToString(),true);
		return;
	}
	FString Why;
	if (!Provider->IsAvailable(Why))
	{
		Report(LOCTEXT("Unavailable","Provider unavailable. Check its per-user configuration.").ToString(),true);
		return;
	}
	if (!EELocPipeline::CheckRevisions(*Session,*ReviewStore,Why)) { Report(Why,true); return; }
	auto Job = MakeShared<FEELocDraftJob>();
	Job->Provider = Provider;
	Job->Ticket.Revision = EditRevision;
	Job->Ticket.Culture = SelectedCulture;
	const auto Selection = EntryList->GetSelectedItems();
	const auto& Pool = bAllVisible ? FilteredEntries : Selection;
	const int32 Limit = EELocDraftPolicy::CharacterBudget();
	int32 Limited = 0, Protected = 0;
	FString Preview;
	for (const auto& Entry : Pool)
	{
		if (!CanEdit(Entry,SelectedCulture) || Entry->Translations.FindChecked(SelectedCulture).State != EEELocEntryState::Missing)
		{
			++Protected;
			continue;
		}
		if (Job->Requests.Num() >= 100 || Entry->SourceText.Len() > Limit - Job->SourceCharacters)
		{
			++Limited;
			continue;
		}
		auto& Request = Job->Requests.Add_GetRef(EELocDraftPolicy::Build(*Entry,Session->GetNativeCulture(),SelectedCulture));
		Job->SourceCharacters += Request.SourceText.Len();
		Preview += EELocDraftPolicy::Describe(Request);
		Job->Entries.Add(Entry);
	}
	if (Job->Entries.IsEmpty())
	{
		Report(LOCTEXT("NoEligible","No unlocked missing translations fit this request budget.").ToString());
		return;
	}
	const auto Estimate = Provider->GetCostEstimate(Job->Entries.Num());
	const auto Info = FText::Format(LOCTEXT("Policy","{0} · {1} → {2} · {3} entries · {4} / {5} source characters\nEstimate: {6}  ·  Excluded: {7} ineligible, {8} over budget\n\nSend the content shown below using temporary IDs? Check source text, approved hints, tokens and terminology for sensitive data. Use Actions to cancel. Editing invalidates pending results.\n"),
		FText::FromName(Provider->GetProviderName()), FText::FromString(Session->GetNativeCulture()), FText::FromString(SelectedCulture),
		Job->Entries.Num(), Job->SourceCharacters, Limit, Estimate.IsEmpty() ? LOCTEXT("Unknown","Unknown") : Estimate, Protected, Limited);
	if (!Confirm(LOCTEXT("Privacy", "Review outgoing content"), Info.ToString() + Preview, LOCTEXT("Send", "Send requests"))) return;
	if (!EELocPipeline::CheckRevisions(*Session,*ReviewStore,Why)) { Report(Why,true); return; }
	DraftJob = Job;
	SendNextBatch();
}

void SEELocalizationWorkbenchPanel::CancelDrafts()
{
	if (!DraftJob)
		return;
	auto Old = MoveTemp(DraftJob);
	Old->Ticket.Cancel();
	FTSTicker::GetCoreTicker().RemoveTicker(Old->Timeout);
	if (Old->Cancel)
		Old->Cancel();
	Report(LOCTEXT("NoticeProviderrequestscancelled", "Provider requests cancelled. Pending results discarded.").ToString());
}

void SEELocalizationWorkbenchPanel::SendNextBatch()
{
	const auto Job = DraftJob;
	if (!Job)
		return;
	if (bClosing || bBusy || !NoteDraft.IsEmpty() || !Job->Ticket.Current(EditRevision,SelectedCulture) ||
	    !EELocDraftPolicy::Permitted(SelectedTarget) || Job->SourceCharacters > EELocDraftPolicy::CharacterBudget() ||
	    !FEELocTranslationProviderRegistry::Get().GetProviders().Contains(Job->Provider.ToSharedRef()))
	{
		CancelDrafts();
		return;
	}
	if (Job->Offset >= Job->Entries.Num())
	{
		DraftJob.Reset();
		TGuardValue<bool> Guard(bBusy,true);
		TArray<EELocProposals::FRow> Rows;
		const FString ProviderName = Job->Provider->GetProviderName().ToString();
		for (int32 I = 0; I < Job->Entries.Num(); ++I)
		{
			const auto& Entry = Job->Entries[I];
			const auto& Request = Job->Requests[I];
			const auto* Draft = Job->Results.Find(Request.Namespace + TEXT(",") + Request.Key);
			auto& Row = Rows.AddDefaulted_GetRef();
			Row.Key = Entry->Namespace + TEXT(".") + Entry->Key;
			if (Entry->KeyMetadata) Row.Key += TEXT("  ·  ") + Entry->GetMetadataIdentity();
			Row.Culture = SelectedCulture;
			Row.Source = Request.SourceText;
			if (Draft) Row.Incoming = *Draft;
			TArray<FEELocIssue> Findings;
			if (!Draft) Row.Reason = LOCTEXT("MissingResult","Provider returned no matching result.").ToString();
			else if (!CanEdit(Entry,SelectedCulture)) Row.Reason = LOCTEXT("Locked","Locked or unavailable.").ToString();
			else if (!Entry->SourceText.Equals(Row.Source,ESearchCase::CaseSensitive) ||
				Entry->Translations.FindChecked(SelectedCulture).State != EEELocEntryState::Missing)
				Row.Reason = LOCTEXT("Changed","Source or translation changed.").ToString();
			else if (!FEELocValidator::Get().ValidateCandidate(Entry,SelectedCulture,*Draft,Findings))
			{
				const auto* Issue = Findings.FindByPredicate([](const auto& Finding){ return Finding.Severity == EEELocIssueSeverity::Error; });
				Row.Reason = Issue ? Issue->Message : LOCTEXT("Invalid","Empty or invalid translation.").ToString();
			}
			Row.bBlocked = !Row.Reason.IsEmpty();
			if (!Row.bBlocked) for (const auto& Finding : Findings) Row.Reason += Finding.Message + TEXT("\n");
		}
		if (!EELocProposals::Review(AsShared(), LOCTEXT("Check","Review machine drafts"), ProviderName + TEXT(" · ") +
			LOCTEXT("ToStage","Selected suggestions will become machine drafts and require human review.").ToString(),Rows)) return;
		FString Error;
		if (!Job->Ticket.Current(EditRevision,SelectedCulture) || !EELocPipeline::CheckRevisions(*Session,*ReviewStore,Error))
		{
			Report(LOCTEXT("NoticeDraftsdiscardedafter", "Drafts discarded after a target change.").ToString(),true);
			return;
		}
		int32 Applied = 0;
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const auto& Row = Rows[I];
			const auto& Entry = Job->Entries[I];
			if (!Row.bSelected || Row.bBlocked || !CanEdit(Entry,SelectedCulture) ||
			    !Entry->SourceText.Equals(Row.Source,ESearchCase::CaseSensitive) ||
			    Entry->Translations.FindChecked(SelectedCulture).State != EEELocEntryState::Missing) continue;
			TArray<FEELocIssue> Findings;
			if (FEELocValidator::Get().ValidateCandidate(Entry, SelectedCulture, Row.Result, Findings))
				Applied += Stage(Entry,SelectedCulture,Row.Result,EEELocReviewState::MachineDraft,ProviderName);
		}
		RefreshFilteredEntries();
		Report(FText::Format(LOCTEXT("Applied","{0} machine drafts staged. Review before release."),Applied).ToString());
		return;
	}

	// Disk locks and source revisions can change while the preceding billable group is in flight.
	FString RevisionError;
	if (!EELocPipeline::CheckRevisions(*Session, *ReviewStore, RevisionError))
	{
		CancelDrafts();
		Report(RevisionError, true);
		return;
	}
	TArray<FEELocTranslationRequest> Group;
	const int32 Size = FMath::Min(10, Job->Requests.Num() - Job->Offset);
	Group.Append(Job->Requests.GetData() + Job->Offset, Size);
	Job->Offset += Size;
	const int32 Batch = Job->Ticket.Begin();
	Report(FString::Printf(TEXT("Requesting drafts · %d/%d · Actions to cancel"), Job->Offset, Job->Entries.Num()));
	TWeakPtr<SEELocalizationWorkbenchPanel> Panel = SharedThis(this);
	TWeakPtr<FEELocDraftJob> WeakJob = Job;
	auto OnTimeout = [Panel, WeakJob, Batch](float)
	{
		auto Owner = Panel.Pin();
		auto Work = WeakJob.Pin();
		if (Owner && Work && Work == Owner->DraftJob && Work->Ticket.Batch == Batch)
		{
			Work->Timeout.Reset();
			Owner->CancelDrafts();
			Owner->Report(LOCTEXT("NoticeTranslationtimedout", "Translation timed out. No automatic retry.").ToString(), true);
		}
		return false;
	};
	Job->Timeout = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(OnTimeout), 60.f);

	// A synchronous adapter can call back inline. Resume on another tick so it can't recurse
	// through the complete queue, and ignore duplicate callbacks or deliveries after cancellation.
	auto Complete = [Panel, WeakJob, Batch, Group](bool bSuccess, TMap<FString, FString> Results)
	{
		check(IsInGameThread());
		const auto Work = WeakJob.Pin();
		if (!Work || !Work->Ticket.Consume(Batch)) return;
		FTSTicker::GetCoreTicker().RemoveTicker(Work->Timeout);
		Work->Timeout.Reset();
		for (const auto& Request : Group)
		{
			const FString Key = Request.Namespace + TEXT(",") + Request.Key;
			if (const auto* Value = Results.Find(Key)) Work->Results.Add(Key, *Value);
		}
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Panel, WeakJob, bSuccess](float)
		{
			auto Owner = Panel.Pin();
			auto JobNow = WeakJob.Pin();
			if (Owner && JobNow && Owner->DraftJob == JobNow)
			{
				JobNow->Cancel = nullptr;
				if (bSuccess) Owner->SendNextBatch();
				else
				{
					Owner->DraftJob.Reset();
					Owner->Report(LOCTEXT("NoticeProviderfailedNo", "Provider failed. No pending drafts were applied.").ToString(), true);
				}
			}
			return false;
		}));
	};
	Job->Cancel = Job->Provider->BeginTranslate(Group, MoveTemp(Complete));
}
#undef LOCTEXT_NAMESPACE
#endif
