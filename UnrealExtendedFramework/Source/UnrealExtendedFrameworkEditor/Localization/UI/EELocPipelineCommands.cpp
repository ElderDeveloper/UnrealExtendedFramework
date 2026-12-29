// Copyright Moon Punch Games. All Rights Reserved.
#include "SEELocalizationWorkbenchPanel.h"

#if WITH_EDITOR
#include "DesktopPlatformModule.h"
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
	if (Session->IsOpen())
	{
		Menu.BeginSection("Target", LOCTEXT("CurrentTarget", "Active target"));
		Add("Gather", LOCTEXT("Gather", "Preview Gather…"),
		    LOCTEXT("GatherHint", "Gather into an isolated working copy and review the changes."));
		Add("Export", LOCTEXT("Export", "Export PO + snapshot…"),
		    LOCTEXT("ExportHint", "Run the Unreal exporter and save a comparison snapshot for this delivery."));
		Add("Import", LOCTEXT("Import", "Compare incoming PO…"),
		    LOCTEXT("ImportHint", "Choose a PO and its export snapshot for the active language. Stage conflict-free drafts only."));
		Add("Context", LOCTEXT("Context", "Export context CSV"),
		    LOCTEXT("ContextHint", "Include the current in-memory translations, usage and review status."));
		Menu.EndSection();
		Menu.BeginSection("Drafts", LOCTEXT("Drafts", "Translation assistance"));
		Add("Memory", LOCTEXT("Memory", "Find approved matches"),
		    LOCTEXT("MemoryHint", "Look up human-approved translations for this source in the current target."));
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
	if (Operation == "Reload")
	{
		OpenTarget(SelectedTarget.IsEmpty() ? SetupTargetName : SelectedTarget);
		return;
	}
	if (!Session->IsOpen() || !FlushEditor())
		return;
	if (Operation == "Memory")
	{
		ShowSuggestions();
		return;
	}
	if (Operation == "Check")
	{
		RunValidation();
		return;
	}
	FString Error, Path;
	if (Operation == "Context")
	{
		const bool bOk = EELocPipeline::ExportContextPackage(*Session, *ReviewStore, SelectedCulture, Path, Error);
		Report(bOk ? TEXT("Context CSV · ") + Path : Error, !bOk);
		return;
	}
	if (Operation == "Import")
	{
		auto* Desktop = FDesktopPlatformModule::Get();
		if (!Desktop)
		{
			Report(TEXT("No desktop file chooser available."), true);
			return;
		}
		TArray<FString> PO, Snapshot;
		const auto ParentHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
		if (!Desktop->OpenFileDialog(ParentHandle, TEXT("Incoming PO · ") + SelectedCulture, Session->GetTargetDirectory() / SelectedCulture,
		                             FString(), TEXT("Portable Object (*.po)|*.po"), EFileDialogFlags::None, PO) ||
		    PO.IsEmpty())
			return;
		if (!Desktop->OpenFileDialog(ParentHandle, TEXT("Select the snapshot created for this PO export"),
		                             FPaths::ProjectSavedDir() / TEXT("Localization/Exports"), FString(),
		                             TEXT("Export snapshot (*.json)|*.json"), EFileDialogFlags::None, Snapshot) ||
		    Snapshot.IsEmpty())
			return;
		TGuardValue<bool> Guard(bBusy, true);
		TArray<EELocPipeline::FProposal> Proposals;
		FString Summary;
		if (!EELocPipeline::PreviewPO(*Session, *ReviewStore, SelectedCulture, PO[0], Snapshot[0], Proposals, Summary))
		{
			Report(Summary, true);
			return;
		}
		if (!Confirm(LOCTEXT("POReview", "PO comparison · active language"), Summary,
		             Proposals.IsEmpty() ? LOCTEXT("Close", "Close") : LOCTEXT("ImportDraft", "Stage draft changes")))
			return;
		int32 Applied = 0;
		for (const auto& Proposal : Proposals)
		{
			if (CanEdit(Proposal.Entry, SelectedCulture) &&
			    Proposal.Before.Equals(Proposal.Entry->Translations.FindChecked(SelectedCulture).Text, ESearchCase::CaseSensitive))
				Applied += Stage(Proposal.Entry, SelectedCulture, Proposal.After);
		}
		RefreshFilteredEntries();
		Report(FString::Printf(TEXT("PO comparison · %d drafts staged."), Applied));
		return;
	}
	if (IsDirty() && !SaveChanges())
		return;
	if (!Session->IsOpen() || IsDirty())
		return;
	const auto Window = FSlateApplication::Get().FindWidgetWindow(AsShared());
	if (!Window)
	{
		Report(TEXT("No parent editor window available."), true);
		return;
	}
	if (Operation == "Gather")
	{
		bool bInstalled = false;
		{
			TGuardValue<bool> Guard(bBusy, true);
			bInstalled = EELocPipeline::GatherWithPreview(
			    *Session, *ReviewStore, [this](const FString& Diff)
			    { return Confirm(LOCTEXT("GatherReview", "Gather comparison"), Diff, LOCTEXT("Install", "Apply verified changes")); }, Error);
		}
		if (bInstalled)
		{
			OpenTarget(SelectedTarget);
			if (LastError.IsEmpty())
				Report(Error);
		}
		else
			Report(Error, !Error.StartsWith(TEXT("Gather complete")) && !Error.StartsWith(TEXT("Gather preview discarded")));
		return;
	}
	TGuardValue<bool> Guard(bBusy, true);
	if (Operation == "Export")
	{
		for (const auto& File : Session->GetFileRevisions())
		{
			FString Now;
			if (!EELocPersistence::Snapshot(File.Key, Now, Error) || Now != File.Value)
			{
				Report(TEXT("Reload externally changed files before exporting."), true);
				return;
			}
		}
		if (!EELocPipeline::Export(SelectedTarget, Window.ToSharedRef()))
		{
			Report(TEXT("PO export failed or cancelled."), true);
			return;
		}
		if (!EELocPipeline::WriteBaseline(*Session, Path, Error))
		{
			Report(Error, true);
			return;
		}
		Report(TEXT("PO exported. Keep this comparison snapshot · ") + Path);
	}
	else if (Operation == "Compile")
	{
		const auto Gate = EELocPipeline::ValidateRelease(*Session, *ReviewStore);
		if (!Gate.bReady)
		{
			Report(TEXT("Compile blocked · ") + Gate.Summary, true);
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
			Report(TEXT("Compile failed or cancelled. See Output Log."), true);
			return;
		}
		for (const auto& Language : Session->GetForeignCultures())
		{
			const auto File = Session->GetTargetDirectory() / Language / (SelectedTarget + TEXT(".locres"));
			if (IFileManager::Get().FileSize(*File) <= 0 || IFileManager::Get().GetTimeStamp(*File) == Prior.FindChecked(File))
			{
				Report(TEXT("Could not verify a fresh resource. Live refresh skipped: ") + File, true);
				return;
			}
		}
		auto Expected = Session->GetFileRevisions();
		Expected.Add(ReviewStore->GetFilePath(), ReviewStore->GetFileRevision());
		for (const auto& File : Expected)
		{
			FString Now;
			if (!EELocPersistence::Snapshot(File.Key, Now, Error) || Now != File.Value)
			{
				Report(TEXT("Target changed during compile. Live refresh skipped."), true);
				return;
			}
		}
		EELocPipeline::RefreshLiveResources();
		Report(TEXT("Compiled localization resources and refreshed the editor."));
	}
}

#undef LOCTEXT_NAMESPACE
#endif
