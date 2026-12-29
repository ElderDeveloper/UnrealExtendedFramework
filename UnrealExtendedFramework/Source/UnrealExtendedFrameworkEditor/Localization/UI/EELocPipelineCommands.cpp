// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "DesktopPlatformModule.h"
#include "EELocProposals.h"
#include "Localization/Pipeline/EELocOperations.h"
#include "Misc/MessageDialog.h"
#include "HAL/PlatformProcess.h"
#include "IDesktopPlatform.h"
#include "HAL/FileManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Localization/Model/EELocFileTransaction.h"
#include "Localization/Pipeline/EELocExchange.h"
#include "Localization/Pipeline/EELocGather.h"
#include "Localization/Pipeline/EELocPipeline.h"
#include "Localization/Pipeline/EELocRelease.h"
#include "Localization/Providers/EELocTranslationProvider.h"
#include "Misc/Paths.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "EELocPipelineCommands"

TSharedRef<SWidget> SEELocalizationWorkbenchPanel::MakePipelineMenu()
{
	FMenuBuilder Menu(true, nullptr);
	auto Add = [this, &Menu](FName Operation, const FText& Name, const FText& Hint)
	{
		Menu.AddMenuEntry(Name, Hint, FSlateIcon(),
		                  FUIAction(FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::RunPipeline, Operation)));
	};
	Add("Reload", LOCTEXT("Reload", "Reload target…"), LOCTEXT("ReloadHint", "Reopen from disk after resolving pending edits."));
	Add("Reports", LOCTEXT("Reports","Open operation reports"), LOCTEXT("ReportsHint","Open the local report directory."));
	if (Session->IsOpen())
	{
		Add("Recover", LOCTEXT("Recover","Recover drafts…"), LOCTEXT("RecoverHint","Review local recovery copies."));
		Add("ResolveReviews", LOCTEXT("ResolveReviews","Resolve legacy reviews…"), LOCTEXT("ResolveHint","Match ambiguous legacy review identities."));
		Add("ExportDraft", LOCTEXT("ExportDraft","Export draft copy…"), LOCTEXT("DraftCopyHint","Preserve a local copy of all pending changes."));
		Menu.BeginSection("Target", LOCTEXT("CurrentTarget", "Active target"));
		Add("Gather", LOCTEXT("Gather", "Preview Gather…"),
		    LOCTEXT("GatherHint", "Gather into an isolated working copy and review the changes."));
		Add("Export", LOCTEXT("Export", "Export PO + snapshot…"),
		    LOCTEXT("ExportHint", "Run the Unreal exporter and save a comparison snapshot for this delivery."));
		Add("Import", LOCTEXT("Import", "Compare incoming PO…"),
		    LOCTEXT("ImportHint", "Choose a PO and its export snapshot for the active language. Choose changes and resolve conflicts."));
		Add("Context", LOCTEXT("Context", "Export context CSV"),
		    LOCTEXT("ContextHint", "Include the current in-memory translations, usage and review status."));
		Menu.EndSection();
		Menu.BeginSection("Drafts", LOCTEXT("Drafts", "Translation assistance"));
		Add("Memory", LOCTEXT("Memory", "Find approved matches"),
		    LOCTEXT("MemoryHint", "Look up human-approved translations for this source across the project."));
		if (DraftJob)
		{
			Menu.AddMenuEntry(LOCTEXT("CancelJob", "Cancel translation requests"), FText::GetEmpty(), FSlateIcon(),
			                  FUIAction(FExecuteAction::CreateSP(this, &SEELocalizationWorkbenchPanel::CancelDrafts)));
		}
		else
			for (const auto& Provider : FEELocTranslationProviderRegistry::Get().GetProviders())
			{
				Menu.AddMenuEntry(
				    FText::Format(LOCTEXT("Missing", "Draft selected missing · {0}…"), FText::FromName(Provider->GetProviderName())),
				    LOCTEXT("DraftHint", "Review selected missing rows, data and cost before sending."), FSlateIcon(),
				    FUIAction(FExecuteAction::CreateSPLambda(this, [this, Provider]() { RunMachineDrafts(Provider, false); })));
				Menu.AddMenuEntry(
				    FText::Format(LOCTEXT("Visible", "Draft all visible missing · {0}…"), FText::FromName(Provider->GetProviderName())),
				    LOCTEXT("VisibleHint", "Preview up to 100 missing translations in this view before sending."), FSlateIcon(),
				    FUIAction(FExecuteAction::CreateSPLambda(this, [this, Provider]() { RunMachineDrafts(Provider, true); })));
			}
		Menu.EndSection();
		Menu.BeginSection("Production", LOCTEXT("Production", "Release"));
		Add("Check", LOCTEXT("Gate", "Release check"),
		    LOCTEXT("GateHint", "Require current human approval and zero blocking errors in every configured foreign culture."));
		Add("Development", LOCTEXT("Development","Build development preview…"),
		    LOCTEXT("DevelopmentHint","Generate isolated LocRes files from saved drafts without refreshing live resources."));
		Add("Compile", LOCTEXT("Compile", "Compile & refresh live"),
		    LOCTEXT("CompileHint", "Check release readiness, compile, verify each LocRes and refresh the editor."));
		Menu.EndSection();
	}
	return Menu.MakeWidget();
}

void SEELocalizationWorkbenchPanel::RunPipeline(FName Operation)
{
	if (bBusy)
		return;
	if (Operation == "Reports")
	{
		const auto Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Localization/Reports"));
		if (IFileManager::Get().MakeDirectory(*Directory,true)) FPlatformProcess::ExploreFolder(*Directory);
		return;
	}
	if (Operation == "Recover") { ShowRecovery(); return; }
	if (Operation == "ResolveReviews") { ResolveReviews(); return; }
	if (Operation == "ExportDraft") { ExportDraft(); return; }
	if (Operation == "Reload")
	{
		OpenTarget(SelectedTarget.IsEmpty() ? SetupTargetName : SelectedTarget);
		return;
	}
	if (!Session->IsOpen() || !FlushEditor()) return;
	if (Operation == "Memory")
	{
		ShowSuggestions();
		return;
	}

	// A queued operation cannot silently follow a target switch, new edits or a different culture.
	const TWeakPtr<SEELocalizationWorkbenchPanel> WeakPanel = SharedThis(this);
	if (EELocPipeline::FOperationScope::DeferIfBusy(SelectedTarget,
		[WeakPanel, Operation, Target = SelectedTarget, Culture = SelectedCulture, Revision = EditRevision]()
		{
			if (auto Panel = WeakPanel.Pin())
			{
				if (!Panel->bClosing && Panel->SelectedTarget == Target && Panel->SelectedCulture == Culture && Panel->EditRevision == Revision)
					Panel->RunPipeline(Operation);
				else Panel->Report(LOCTEXT("NoticeQueuedoperationdiscarded", "Queued operation discarded after a session change.").ToString());
			}
		}))
	{
		Report(LOCTEXT("NoticeOperationqueuedfor", "Operation queued for this localization target.").ToString());
		return;
	}

	TArray<FString> Files;
	const TArray<FString> Cultures = (Operation == "Import" || Operation == "Context")
		? TArray<FString>{SelectedCulture} : Session->GetForeignCultures();
	auto Finish = [this, Operation, &Files, &Cultures](bool bOK, const FString& Message, const FString& Stats = FString())
	{
		const auto Log = EELocPipeline::RecordOperation(SelectedTarget, Operation, Cultures, Files, bOK, Stats);
		Report(Log.IsEmpty() ? Message + TEXT(" · Could not save the operation report.") : Message, !bOK || Log.IsEmpty());
	};
	if (Operation == "Check")
	{
		auto Gate = EELocPipeline::ValidateRelease(*Session, *ReviewStore);
		const auto Title = Gate.bReady ? LOCTEXT("Ready","Ready for release") : LOCTEXT("Blocked","Release blocked");
		const FString ReleaseDetails = SelectedTarget + TEXT("\n\n") + Gate.ByCulture + TEXT("\n") + Gate.Summary;
		Finish(Gate.bReady, Gate.Summary, Gate.ByCulture);
		PresentValidation(MoveTemp(Gate));
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Title.ToString() + TEXT("\n\n") + ReleaseDetails));
		return;
	}
	FString Error, Path;
	if (Operation == "Context")
	{
		const bool bOK = EELocPipeline::ExportContextPackage(*Session, *ReviewStore, SelectedCulture, Path, Error);
		if (bOK) Files.Add(Path);
		Finish(bOK, bOK ? TEXT("Context CSV · ") + Path : Error);
		return;
	}
	if (Operation == "Import")
	{
		auto* Desktop = FDesktopPlatformModule::Get();
		if (!Desktop)
		{
			Finish(false,TEXT("No desktop file chooser available."));
			return;
		}
		TGuardValue<bool> Guard(bBusy, true);
		EELocPipeline::FOperationScope Scope(SelectedTarget);
		if (!Scope) return;
		TArray<FString> PO, Snapshot;
		const auto ParentHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
		const auto Root = FPaths::ProjectSavedDir() / TEXT("Localization/Exports");
		if (!Desktop->OpenFileDialog(ParentHandle, TEXT("Incoming PO · ") + SelectedCulture, Root,
		                             FString(), TEXT("Portable Object (*.po)|*.po"), EFileDialogFlags::None, PO) ||
		    PO.IsEmpty()) return;
		if (!Desktop->OpenFileDialog(ParentHandle, TEXT("Select the snapshot created for this PO export"),
		                             Root, FString(), TEXT("Export snapshot (*.json)|*.json"), EFileDialogFlags::None, Snapshot) ||
		    Snapshot.IsEmpty()) return;
		const auto Revision = EditRevision;
		TArray<EELocPipeline::FProposal> Proposals;
		FString Summary;
		if (!EELocPipeline::CheckRevisions(*Session, *ReviewStore, Error) ||
		    !EELocPipeline::PreviewPO(*Session, *ReviewStore, SelectedCulture, PO[0], Snapshot[0], Proposals, Summary))
		{
			Finish(false, Error.IsEmpty() ? Summary : Error);
			return;
		}
		TArray<EELocProposals::FRow> Rows;
		for (const auto& Proposal : Proposals)
		{
			auto& Row = Rows.AddDefaulted_GetRef();
			Row.Key = Proposal.Entry->Namespace + TEXT(".") + Proposal.Entry->Key;
			if (Proposal.Entry->KeyMetadata) Row.Key += TEXT("  ·  ") + Proposal.Entry->GetMetadataIdentity();
			Row.bSelected = Proposal.bSelectByDefault;
			Row.Culture = SelectedCulture;
			Row.Source = Proposal.Entry->SourceText;
			Row.Base = Proposal.Base;
			Row.Local = Proposal.Before;
			Row.Incoming = Proposal.After;
			Row.Reason = Proposal.Reason;
			Row.bConflict = Proposal.Decision == EELocPipeline::EMerge::Conflict;
			Row.bBlocked = Proposal.Decision == EELocPipeline::EMerge::Protected;
			if (Row.bConflict)
			{
				Row.ValidateManual = [Entry = Proposal.Entry, Language = SelectedCulture](const FString& Text)
				{
					TArray<FEELocIssue> Findings;
					if (FEELocValidator::Get().ValidateCandidate(Entry,Language,Text,Findings)) return FString();
					const auto* Issue = Findings.FindByPredicate([](const FEELocIssue& I){return I.Severity == EEELocIssueSeverity::Error;});
					return Issue ? Issue->Message : FString(TEXT("Empty or invalid translation."));
				};
			}
		}
		if (Rows.IsEmpty()) { Finish(true, Summary, Summary); return; }
		if (!EELocProposals::Review(AsShared(), LOCTEXT("POReview", "PO comparison · active language"), Summary, Rows))
		{
			Finish(false, TEXT("PO review cancelled."), Summary);
			return;
		}
		if (Revision != EditRevision || !EELocPipeline::CheckRevisions(*Session, *ReviewStore, Error))
		{
			Finish(false, Error.IsEmpty() ? TEXT("Local changes invalidated the comparison.") : Error);
			return;
		}
		// Validate the complete selection before staging any item, including handwritten merges.
		TArray<int32> Selected;
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const auto& Row = Rows[I];
			const auto& Entry = Proposals[I].Entry;
			if (!Row.bSelected || Row.bBlocked || Row.Result.Equals(Row.Local,ESearchCase::CaseSensitive)) continue;
			TArray<FEELocIssue> Findings;
			if (Row.Culture != SelectedCulture || !CanEdit(Entry, SelectedCulture) ||
			    !Entry->SourceText.Equals(Row.Source,ESearchCase::CaseSensitive) ||
			    !Entry->Translations.FindChecked(SelectedCulture).Text.Equals(Row.Local,ESearchCase::CaseSensitive) ||
			    !FEELocValidator::Get().ValidateCandidate(Entry, SelectedCulture, Row.Result, Findings))
			{
				Finish(false, TEXT("Invalid or changed resolution. No drafts applied: ") + Row.Key);
				return;
			}
			Selected.Add(I);
		}
		int32 Applied = 0;
		for (int32 I : Selected) Applied += Stage(Proposals[I].Entry, SelectedCulture, Rows[I].Result);
		RefreshFilteredEntries();
		const FString Result = Summary + FString::Printf(TEXT(" · %d drafts staged"), Applied);
		Finish(Applied == Selected.Num(), Result, Result);
		return;
	}

	if (IsDirty() && !SaveChanges()) return;
	if (!Session->IsOpen() || IsDirty()) return;
	const auto Window = FSlateApplication::Get().FindWidgetWindow(AsShared());
	if (!Window)
	{
		Finish(false,TEXT("No parent editor window available."));
		return;
	}
	EELocPipeline::FOperationScope Scope(SelectedTarget);
	if (!Scope) return;
	if (Operation == "Gather")
	{
		bool bInstalled = false;
		{
			TGuardValue<bool> Guard(bBusy, true);
			bInstalled = EELocPipeline::GatherWithPreview(
			    *Session, *ReviewStore, [this](const FString& Diff)
			    { return Confirm(LOCTEXT("GatherReview", "Gather comparison"), Diff, LOCTEXT("Install", "Apply verified changes")); }, Error, &Files);
		}
		if (bInstalled)
		{
			OpenTarget(SelectedTarget);
			if (!LastError.IsEmpty()) { Finish(false, LastError); return; }
		}
		Finish(bInstalled || Error.StartsWith(TEXT("Gather complete")), Error);
		return;
	}
	TGuardValue<bool> Guard(bBusy, true);
	if (Operation == "Export" || Operation == "Development")
	{
		const bool bPreview = Operation == "Development";
		if (bPreview)
		{
			const auto Gate = EELocPipeline::ValidateRelease(*Session, *ReviewStore);
			if (Gate.Issues.ContainsByPredicate([](const FEELocIssue& Issue)
				{ return Issue.Severity == EEELocIssueSeverity::Error && Issue.RuleId != TEXT("TranslationState"); }))
			{
				Finish(false,TEXT("Resolve blocking format and identity errors before preview."));
				return;
			}
			if (!Confirm(LOCTEXT("DevTitle","Development preview"), Gate.ByCulture +
				LOCTEXT("DevHint","Compile saved drafts under Saved/Localization/Preview for testing only? Live resources will stay unchanged.").ToString(),
				LOCTEXT("BuildDev","Build preview"))) return;
		}
		FString Directory;
		if (!EELocPipeline::BuildDelivery(*Session,*ReviewStore,bPreview,Directory,Files,Error))
		{
			Finish(false, Error);
			return;
		}
		if (!bPreview)
		{
			if (!EELocPipeline::WriteBaseline(*Session, Path, Error, Directory) ||
			    !EELocPipeline::CheckRevisions(*Session,*ReviewStore,Error))
			{
				Finish(false, Error);
				return;
			}
			Files.Add(Path);
		}
		Finish(true, (bPreview ? FString(TEXT("Development LocRes · ")) : FString(TEXT("PO and snapshot · "))) + Directory);
		FPlatformProcess::ExploreFolder(*Directory);
	}
	else if (Operation == "Compile")
	{
		const auto Gate = EELocPipeline::ValidateRelease(*Session, *ReviewStore);
		if (!Gate.bReady)
		{
			Finish(false,TEXT("Compile blocked · ") + Gate.Summary,Gate.ByCulture);
			return;
		}
		TMap<FString, FDateTime> Prior;
		for (const auto& Language : Session->GetForeignCultures())
		{
			const auto File = Session->GetTargetDirectory() / Language / (SelectedTarget + TEXT(".locres"));
			Prior.Add(File, IFileManager::Get().GetTimeStamp(*File));
		}
		if (!EELocPipeline::Compile(SelectedTarget, Window.ToSharedRef()))
		{
			Finish(false,TEXT("Compile failed or cancelled. See Output Log."));
			return;
		}
		for (const auto& File : Prior)
		{
			if (IFileManager::Get().FileSize(*File.Key) <= 0 || IFileManager::Get().GetTimeStamp(*File.Key) == File.Value)
			{
				Finish(false,TEXT("Could not verify a fresh resource. Live refresh skipped: ") + File.Key);
				return;
			}
			Files.Add(File.Key);
		}
		if (!EELocPipeline::CheckRevisions(*Session, *ReviewStore, Error))
		{
			Finish(false,Error);
			return;
		}
		EELocPipeline::RefreshLiveResources();
		Finish(true,TEXT("Compiled localization resources and refreshed the editor."),Gate.ByCulture);
	}
}

#undef LOCTEXT_NAMESPACE
#endif
