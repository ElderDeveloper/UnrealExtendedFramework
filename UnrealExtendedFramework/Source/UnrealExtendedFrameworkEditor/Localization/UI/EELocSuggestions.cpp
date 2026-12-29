// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "Containers/Ticker.h"
#include "Localization/Providers/EELocTranslationProvider.h"
#include "Localization/Glossary/EEGlossaryValidation.h"
#include "Misc/ConfigCacheIni.h"

#define LOCTEXT_NAMESPACE "EELocSuggestions"

struct FEELocDraftJob
{
	TSharedPtr<IEELocTranslationProvider> Provider;
	FString Culture;
	uint64 Revision = 0;
	int32 Offset = 0;
	int32 Batch = 0;
	TArray<TSharedPtr<FEELocEntry>> Entries;
	TArray<FEELocTranslationRequest> Requests;
	TMap<FString,FString> Results;
	TFunction<void()> Cancel;
	FTSTicker::FDelegateHandle Timeout;
};

void SEELocalizationWorkbenchPanel::ShowSuggestions()
{
	if (!CanEdit(SelectedEntry, SelectedCulture) || !FlushEditor())
		return;
	int32 MatchesFound = 0;
	for (const auto& Other : Session->GetEntries())
	{
		if (Other == SelectedEntry || !Other->SourceText.Equals(SelectedEntry->SourceText, ESearchCase::CaseSensitive) ||
		    !ReviewStore->GetRecord(*Other, SelectedCulture).IsApproved(*Other, SelectedCulture))
			continue;
		const auto Text = Other->Translations.FindRef(SelectedCulture).Text;
		if (Text.Equals(EditorText, ESearchCase::CaseSensitive))
			continue;
		TArray<FEELocIssue> Findings;
		if (!FEELocValidator::Get().ValidateCandidate(SelectedEntry, SelectedCulture, Text, Findings))
			continue;
		++MatchesFound;
		const FString DetailText = Other->Namespace + TEXT(".") + Other->Key + TEXT("\n") + Other->SourceLocation + TEXT("\n\n") +
		                           Other->SourceText + TEXT("\n\n−  ") + EditorText + TEXT("\n+  ") + Text;
		if (Confirm(LOCTEXT("Match", "Approved translation from this target"), DetailText, LOCTEXT("Reuse", "Use as draft")))
		{
			Stage(SelectedEntry, SelectedCulture, Text);
			RefreshFilteredEntries();
			return;
		}
	}
	if (!MatchesFound)
		Report(TEXT("No other approved translation for this exact source. Providers appear under Actions when registered."));
}

void SEELocalizationWorkbenchPanel::RunMachineDrafts(TSharedPtr<IEELocTranslationProvider> Provider, bool bAllVisible)
{
	if (!Provider || DraftJob || !FlushEditor() || !Session->IsOpen())
		return;
	bool bAllow = false;
	GConfig->GetBool(TEXT("ExtendedLocalizationWorkbench"), TEXT("AllowTranslationProviders"), bAllow, GEditorIni);
	if (!bAllow)
	{
		Report(TEXT("Provider access disabled. Enable AllowTranslationProviders in the project editor settings to opt in."), true);
		return;
	}
	FString Why;
	if (!Provider->IsAvailable(Why))
	{
		Report(TEXT("Provider unavailable. Check its per-user configuration."), true);
		return;
	}
	auto Job = MakeShared<FEELocDraftJob>();
	Job->Provider = Provider;
	Job->Revision = EditRevision;
	Job->Culture = SelectedCulture;
	const auto Selection = EntryList->GetSelectedItems();
	const auto& Pool = bAllVisible ? FilteredEntries : Selection;
	FString Preview;
	int32 Characters = 0;
	for (const auto& Entry : Pool)
	{
		if (!CanEdit(Entry, SelectedCulture) || Entry->Translations.FindChecked(SelectedCulture).State != EEELocEntryState::Missing)
			continue;
		auto& Request = Job->Requests.AddDefaulted_GetRef();
		Request.Namespace = TEXT("Draft");
		Request.Key = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Request.SourceText = Entry->SourceText;
		Request.NativeCulture = Session->GetNativeCulture();
		Request.TargetCulture = SelectedCulture;
		Request.ProtectedTokens = FEELocValidator::ProtectedTokens(Entry->SourceText);
		Request.GlossaryNotes = FEEGlossaryValidationRule::GetNotes(Entry->SourceText, SelectedCulture, Entry->Namespace, Entry->TargetName);
		Characters += Request.SourceText.Len();
		Preview += TEXT("\n") + Request.SourceText + TEXT("\n") + FString::Join(Request.GlossaryNotes, TEXT("\n")) + TEXT("\n");
		Job->Entries.Add(Entry);
		if (Job->Entries.Num() == 100)
			break;
	}
	if (Job->Entries.IsEmpty())
	{
		Report(TEXT("No unlocked missing translations in the current selection or view."));
		return;
	}
	const FString Estimate = Provider->GetCostEstimate(Job->Entries.Num()).ToString();
	const FString Info = FString::Printf(
		TEXT("%s · %s → %s · %d entries · %d source characters\nEstimate: %s\n\n")
		TEXT("Send the sources, protected tokens and glossary notes below with temporary IDs? ")
		TEXT("The workbench excludes asset paths, row keys and review comments. ")
		TEXT("Up to 100 missing entries per run. Use Actions to cancel. Editing invalidates pending results.\n"),
		*Provider->GetProviderName().ToString(), *Session->GetNativeCulture(), *SelectedCulture, Job->Entries.Num(), Characters,
		Estimate.IsEmpty() ? TEXT("unknown") : *Estimate);
	if (!Confirm(LOCTEXT("Privacy", "Review outgoing content"), Info + Preview, LOCTEXT("Send", "Send requests")))
		return;
	DraftJob = Job;
	SendNextBatch();
}

void SEELocalizationWorkbenchPanel::CancelDrafts()
{
	if (!DraftJob)
		return;
	auto Old = MoveTemp(DraftJob);
	++Old->Batch;
	FTSTicker::GetCoreTicker().RemoveTicker(Old->Timeout);
	if (Old->Cancel)
		Old->Cancel();
	Report(TEXT("Provider requests cancelled. Pending results discarded."));
}

void SEELocalizationWorkbenchPanel::SendNextBatch()
{
	const auto Job = DraftJob;
	if (!Job)
		return;
	if (bBusy || !NoteDraft.IsEmpty() || Job->Revision != EditRevision || Job->Culture != SelectedCulture ||
	    !FEELocTranslationProviderRegistry::Get().GetProviders().Contains(Job->Provider.ToSharedRef()))
	{
		CancelDrafts();
		return;
	}
	if (Job->Offset >= Job->Entries.Num())
	{
		DraftJob.Reset();
		TArray<int32> Accepted;
		FString Diff;
		for (int32 Index = 0; Index < Job->Entries.Num(); ++Index)
		{
			const auto& Request = Job->Requests[Index];
			const auto* Draft = Job->Results.Find(Request.Namespace + TEXT(",") + Request.Key);
			const auto& Entry = Job->Entries[Index];
			TArray<FEELocIssue> Findings;
			if (!Draft || !CanEdit(Entry, SelectedCulture) || !Entry->SourceText.Equals(Request.SourceText, ESearchCase::CaseSensitive) ||
			    Entry->Translations.FindChecked(SelectedCulture).State != EEELocEntryState::Missing ||
			    !FEELocValidator::Get().ValidateCandidate(Entry, SelectedCulture, *Draft, Findings))
				continue;
			Accepted.Add(Index);
			Diff += Entry->Namespace + TEXT(".") + Entry->Key + TEXT("\n") + Entry->SourceText + TEXT("\n+  ") + *Draft + TEXT("\n\n");
		}
		if (Accepted.IsEmpty())
		{
			Report(TEXT("No valid machine drafts. Check provider identifiers and protected tokens."), true);
			return;
		}
		const int32 Skipped = Job->Entries.Num() - Accepted.Num();
		if (!Confirm(FText::Format(LOCTEXT("Check", "Review machine drafts · {0} skipped"), Skipped), Diff,
		             LOCTEXT("Apply", "Stage machine drafts")))
			return;
		if (Job->Revision != EditRevision || SelectedCulture != Job->Culture)
			return;
		int32 Applied = 0;
		for (int32 Index : Accepted)
		{
			const auto& Request = Job->Requests[Index];
			Applied += Stage(Job->Entries[Index], SelectedCulture, Job->Results.FindChecked(Request.Namespace + TEXT(",") + Request.Key),
			                 EEELocReviewState::MachineDraft);
		}
		RefreshFilteredEntries();
		Report(FString::Printf(TEXT("%d machine drafts staged. Review before release."), Applied));
		return;
	}

	TArray<FEELocTranslationRequest> Group;
	const int32 Size = FMath::Min(10, Job->Requests.Num() - Job->Offset);
	Group.Append(Job->Requests.GetData() + Job->Offset, Size);
	Job->Offset += Size;
	const int32 Batch = ++Job->Batch;
	Report(FString::Printf(TEXT("Requesting drafts · %d/%d · Actions to cancel"), Job->Offset, Job->Entries.Num()));
	TWeakPtr<SEELocalizationWorkbenchPanel> Panel = SharedThis(this);
	TWeakPtr<FEELocDraftJob> WeakJob = Job;
	auto OnTimeout = [Panel, WeakJob, Batch](float)
	{
		auto Owner = Panel.Pin();
		auto Work = WeakJob.Pin();
		if (Owner && Work && Work == Owner->DraftJob && Work->Batch == Batch)
		{
			Work->Timeout.Reset();
			Owner->CancelDrafts();
			Owner->Report(TEXT("Translation timed out. No automatic retry."), true);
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
		if (!Work || Work->Batch != Batch) return;
		FTSTicker::GetCoreTicker().RemoveTicker(Work->Timeout);
		Work->Timeout.Reset();
		++Work->Batch;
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
					Owner->Report(TEXT("Provider failed. No pending drafts were applied."), true);
				}
			}
			return false;
		}));
	};
	Job->Cancel = Job->Provider->BeginTranslate(Group, MoveTemp(Complete));
}
#undef LOCTEXT_NAMESPACE
#endif
