// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocGather.h"

#if WITH_EDITOR

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Model/EELocFileTransaction.h"
#include "Localization/Review/EELocReviewStore.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedSlowTask.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#define LOCTEXT_NAMESPACE "EELocGather"

namespace EELocGather
{
	FString WorkRoot()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Localization"));
	}

	bool SafeArgument(const FString& Path)
	{
		return !Path.IsEmpty() && !Path.Contains(TEXT("\"")) && !Path.Contains(TEXT(";")) &&
			!Path.Contains(TEXT("\r")) && !Path.Contains(TEXT("\n"));
	}

	bool SafeComponent(const FString& Name)
	{
		if (Name.IsEmpty()) return false;
		for (const TCHAR C : Name)
		{
			if (!FChar::IsAlnum(C) && C != TEXT('_') && C != TEXT('-')) return false;
		}
		return true;
	}

	struct FStep
	{
		FString Commandlet;
		TArray<FString> Options;
	};

	// Accept only the Dashboard's read-only gather filters. Never run an arbitrary commandlet,
	// forward a custom output path, or enable package-repair/resave options from the source INI.
	bool BuildConfig(const FString& Original, const FString& Target, const FString& Native,
		const TArray<FString>& Cultures, const FString& Destination, FString& OutConfig, FString& Error)
	{
		static const TSet<FString> Filters = {
			TEXT("SearchDirectoryPaths"), TEXT("ExcludePathFilters"), TEXT("FileNameFilters"),
			TEXT("IncludePathFilters"), TEXT("PackageFileNameFilters"), TEXT("ShouldGatherFromEditorOnlyData"),
			TEXT("SkipGatherCache"), TEXT("ModulesToPreload"), TEXT("ExcludeClasses"),
			TEXT("ShouldExcludeDerivedClasses"), TEXT("InputKeys"), TEXT("OutputNamespaces"),
			TEXT("OutputKeys"), TEXT("ManifestDependencies"), TEXT("bPurgeOldEmptyEntries")
		};
		static const TSet<FString> Replaced = {
			TEXT("SourcePath"), TEXT("DestinationPath"), TEXT("NativeCulture"),
			TEXT("CulturesToGenerate"), TEXT("ManifestName"), TEXT("ArchiveName"),
			TEXT("bWordCountReport"), TEXT("WordCountReportName"), TEXT("bConflictReport"),
			TEXT("ConflictReportName")
		};
		static const TSet<FString> Readers = {
			TEXT("GatherTextFromSource"), TEXT("GatherTextFromAssets"), TEXT("GatherTextFromMetaData")
		};
		if (!SafeComponent(Target) || !SafeComponent(Native) || !SafeArgument(Destination))
		{
			Error = TEXT("Cannot isolate this target name, language or working directory.");
			return false;
		}
		OutConfig = FString::Printf(TEXT("[CommonSettings]\nSourcePath=%s\nDestinationPath=%s\n")
			TEXT("ManifestName=%s.manifest\nArchiveName=%s.archive\nNativeCulture=%s\n"),
			*Destination, *Destination, *Target, *Target, *Native);
		for (const FString& Culture : Cultures)
		{
			if (!SafeComponent(Culture))
			{
				Error = TEXT("Invalid gather culture: ") + Culture;
				return false;
			}
			OutConfig += TEXT("CulturesToGenerate=") + Culture + TEXT("\n");
		}

		bool bCommon = false;
		TArray<FStep> Steps;
		TArray<FString> Lines;
		Original.ParseIntoArrayLines(Lines);
		for (FString& Line : Lines)
		{
			Line.TrimStartAndEndInline();
			if (Line.IsEmpty() || Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("#"))) continue;
			if (Line.StartsWith(TEXT("[")))
			{
				if (!bCommon && Line == TEXT("[CommonSettings]")) bCommon = true;
				else if (bCommon && Line == FString::Printf(TEXT("[GatherTextStep%d]"), Steps.Num()))
					Steps.AddDefaulted();
				else
				{
					Error = TEXT("Unsupported gather section or step order: ") + Line;
					return false;
				}
				continue;
			}

			FString Key, Value;
			if (!bCommon || !Line.Split(TEXT("="), &Key, &Value) || Line.EndsWith(TEXT("\\")))
			{
				Error = TEXT("Malformed or continued gather option. Preview stopped.");
				return false;
			}
			Key.TrimStartAndEndInline();
			Value.TrimStartAndEndInline();
			if (Key == TEXT("CommandletClass") && !Steps.IsEmpty() && Steps.Last().Commandlet.IsEmpty())
			{
				Steps.Last().Commandlet = Value;
				continue;
			}
			if (Replaced.Contains(Key)) continue;
			if (!Filters.Contains(Key))
			{
				Error = TEXT("Cannot guarantee an isolated gather with option ") + Key;
				return false;
			}
			const FString Option = Key + TEXT("=") + Value + TEXT("\n");
			if (Steps.IsEmpty()) OutConfig += Option;
			else Steps.Last().Options.Add(Option);
		}

		int32 ReadersSeen = 0;
		bool bManifest = false, bArchive = false;
		for (int32 Index = 0; Index < Steps.Num(); ++Index)
		{
			const FStep& Step = Steps[Index];
			if (!bManifest && Readers.Contains(Step.Commandlet)) ++ReadersSeen;
			else if (ReadersSeen && !bManifest && Step.Commandlet == TEXT("GenerateGatherManifest")) bManifest = true;
			else if (bManifest && !bArchive && Step.Commandlet == TEXT("GenerateGatherArchive")) bArchive = true;
			else if (bArchive && Step.Commandlet == TEXT("GenerateTextLocalizationReport"))
				continue; // Reports are explicitly outside this preview's write set.
			else
			{
				Error = TEXT("Unsupported or out-of-order gather step: ") + Step.Commandlet;
				return false;
			}
			OutConfig += FString::Printf(TEXT("\n[GatherTextStep%d]\nCommandletClass=%s\n"), Index, *Step.Commandlet);
			for (const FString& Option : Step.Options) OutConfig += Option;
		}
		if (!bArchive)
		{
			Error = TEXT("The gather configuration must generate a manifest and archives.");
			return false;
		}
		return true;
	}

	using FIndex = TMap<FString, const FEELocEntry*>;

	bool IndexEntries(const FEELocalizationSession& Session, FIndex& Index, FString& Error)
	{
		for (const TSharedPtr<FEELocEntry>& Entry : Session.GetEntries())
		{
			const FString Id = Entry->GetIdentity();
			if (Index.Contains(Id))
			{
				Error = TEXT("Gather comparison stopped at a duplicate identity: ") + Entry->Namespace + TEXT(".") + Entry->Key;
				return false;
			}
			Index.Add(Id, Entry.Get());
		}
		return true;
	}

	FString Describe(const FEELocEntry& Entry)
	{
		const FString Meta = Entry.GetMetadataIdentity();
		return Entry.Namespace + TEXT(".") + Entry.Key + (Meta.IsEmpty() ? FString() : TEXT(" [") + Meta + TEXT("]"));
	}

	bool Compare(const FEELocalizationSession& Before, const FEELocalizationSession& After,
		const FEELocReviewStore& Reviews, FString& Summary, TArray<FString>& Lines, FString& Error)
	{
		if (Before.GetTargetId() != After.GetTargetId() || Before.GetNativeCulture() != After.GetNativeCulture() ||
			Before.GetForeignCultures() != After.GetForeignCultures())
		{
			Error = TEXT("The target or cultures changed. Reload the target before gathering.");
			return false;
		}
		if (!Before.GetEntries().IsEmpty() && After.GetEntries().IsEmpty())
		{
			Error = TEXT("The gather produced no entries. Check gather paths and filters before replacing this target.");
			return false;
		}
		FIndex Old, New;
		if (!IndexEntries(Before, Old, Error) || !IndexEntries(After, New, Error)) return false;
		int32 Added = 0, Changed = 0, Removed = 0;
		for (const auto& Pair : Old)
		{
			const FEELocEntry& Previous = *Pair.Value;
			const FEELocEntry* Next = New.FindRef(Pair.Key);
			bool bTranslationChanged = false;
			for (const FString& Culture : Before.GetForeignCultures())
			{
				const auto* Left = Previous.Translations.Find(Culture);
				const auto* Right = Next ? Next->Translations.Find(Culture) : nullptr;
				const bool bDifferent = !Left || !Right || !Left->Text.Equals(Right->Text, ESearchCase::CaseSensitive);
				if (bDifferent && Reviews.IsLocked(Previous, Culture))
				{
					Error = TEXT("Gather would remove or overwrite a locked translation: ") +
						Describe(Previous) + TEXT(" (") + Culture + TEXT("). Unlock it explicitly before gathering.");
					return false;
				}
				if (bDifferent && Next)
				{
					bTranslationChanged = true;
					Lines.Add(TEXT("Translation changed  ") + Describe(Previous) + TEXT(" (") + Culture + TEXT(")"));
				}
			}
			if (!Next)
			{
				++Removed;
				Lines.Add(TEXT("Removed  ") + Describe(Previous) + TEXT("  /  ") + Previous.SourceText);
			}
			else if (!Previous.SourceText.Equals(Next->SourceText, ESearchCase::CaseSensitive))
			{
				++Changed;
				Lines.Add(TEXT("Changed  ") + Describe(Previous) + TEXT("  /  ") + Previous.SourceText + TEXT("  →  ") + Next->SourceText);
			}
			else if (!Previous.SourceLocation.Equals(Next->SourceLocation, ESearchCase::CaseSensitive))
			{
				++Changed;
				Lines.Add(TEXT("Moved  ") + Describe(Previous) + TEXT("  /  ") + Next->SourceLocation);
			}
			else if (bTranslationChanged) ++Changed;
		}
		for (const auto& Pair : New)
		{
			if (!Old.Contains(Pair.Key))
			{
				++Added;
				Lines.Add(TEXT("Added  ") + Describe(*Pair.Value) + TEXT("  /  ") + Pair.Value->SourceText);
			}
		}
		Lines.Sort();
		Summary = FString::Printf(TEXT("%s   ·   %d added, %d changed, %d removed"), *Before.GetTargetName(), Added, Changed, Removed);
		return true;
	}
}

bool EELocPipeline::RunIsolatedCommandlet(const FString& ConfigPath, FString& OutError)
{
	using namespace EELocGather;
	const FString Project = FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath());
	const FString Config = FPaths::ConvertRelativePathToFull(ConfigPath);
	const FString Log = FPaths::ConvertRelativePathToFull(FPaths::ProjectLogDir()) /
		(TEXT("Localization-") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".log"));
	if (!FPaths::FileExists(Project) || !FPaths::FileExists(Config) || FPaths::GetExtension(Config) != TEXT("ini") ||
		!FPaths::IsUnderDirectory(Config, WorkRoot()) || !SafeArgument(Config) || !SafeArgument(Project) || !SafeArgument(Log))
	{
		OutError = TEXT("Expected a project and an isolated commandlet INI under Saved/Localization.");
		return false;
	}

	const FString Args = FString::Printf(TEXT("\"%s\" -run=GatherText -config=\"%s\" -abslog=\"%s\" ")
		TEXT("-unattended -nop4 -nosplash -nosound -nullrhi -NoShaderCompile"), *Project, *Config, *Log);
	FScopedSlowTask Progress(1.f, LOCTEXT("Running", "Running localization commandlet in a working copy…"));
	Progress.MakeDialog(true);
	const FString Executable = FPlatformProcess::ExecutablePath();
	FProcHandle Child = FPlatformProcess::CreateProc(*Executable, *Args,
		false, true, true, nullptr, 0, nullptr, nullptr);
	if (!Child.IsValid())
	{
		OutError = TEXT("Could not launch the localization commandlet.");
		return false;
	}
	ON_SCOPE_EXIT { FPlatformProcess::CloseProc(Child); };
	bool bCancelled = false;
	while (FPlatformProcess::IsProcRunning(Child))
	{
		Progress.EnterProgressFrame(0.f);
		if (Progress.ShouldCancel())
		{
			bCancelled = true;
			FPlatformProcess::TerminateProc(Child, true);
			break;
		}
		FPlatformProcess::Sleep(.1f);
	}
	FPlatformProcess::WaitForProc(Child);
	int32 Code = INDEX_NONE;
	if (bCancelled || !FPlatformProcess::GetProcReturnCode(Child, &Code) || Code != 0)
	{
		OutError = (bCancelled ? FString(TEXT("Localization cancelled. Log: ")) :
			FString::Printf(TEXT("Localization commandlet failed (%d). Log: "), Code)) + Log;
		return false;
	}
	return true;
}

bool EELocPipeline::GatherWithPreview(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews,
	TFunctionRef<bool(const FString&)> Confirm, FString& OutReport, TArray<FString>* OutFiles)
{
	using namespace EELocGather;
	OutReport.Reset();
	if (!Session.IsOpen() || Reviews.GetFilePath().IsEmpty() || Session.HasUnsavedChanges() || Reviews.HasUnsavedChanges())
	{
		OutReport = TEXT("Open a target and save or discard pending changes before gathering.");
		return false;
	}
	const FString& Target = Session.GetTargetName();
	const FString& Directory = Session.GetTargetDirectory();
	const FString Work = WorkRoot() / TEXT("Gather") / FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Copy = Work / TEXT("Target");
	const FString Config = Work / TEXT("Gather.ini");
	const FString SourceConfig = FPaths::ConvertRelativePathToFull(FPaths::ProjectConfigDir() /
		TEXT("Localization") / (Target + TEXT("_Gather.ini")));
	if (!SafeComponent(Target) || !FPaths::IsSamePath(Directory, FPaths::ProjectContentDir() / TEXT("Localization") / Target) ||
		!FPaths::IsSamePath(Reviews.GetFilePath(), Directory / (Target + TEXT(".review.json"))))
	{
		OutReport = TEXT("The selected target or review store does not match the project's localization directory.");
		return false;
	}

	TMap<FString, FString> Expected = Session.GetFileRevisions();
	Expected.Add(Reviews.GetFilePath(), Reviews.GetFileRevision());
	if (!EELocPersistence::Snapshot(SourceConfig, Expected.Add(SourceConfig), OutReport)) return false;
	FString Original, Generated;
	if (!FFileHelper::LoadFileToString(Original, *SourceConfig))
	{
		OutReport = TEXT("Generate or update the target's gather script in the Localization Dashboard: ") + SourceConfig;
		return false;
	}
	TArray<FString> Cultures = Session.GetForeignCultures();
	Cultures.AddUnique(Session.GetNativeCulture());
	if (!BuildConfig(Original, Target, Session.GetNativeCulture(), Cultures, Copy, Generated, OutReport)) return false;

	IFileManager& Files = IFileManager::Get();
	if (Files.DirectoryExists(*Work) || !Files.MakeDirectory(*Copy, true))
	{
		OutReport = TEXT("Unable to create an isolated gather directory: ") + Work;
		return false;
	}
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Work, false, true); };

	// Only archives are input to the new gather. A fresh manifest must be produced by this
	// commandlet, so an empty/no-op command never passes verification using the old manifest.
	TMap<FString, FString> Outputs;
	Outputs.Add(Directory / (Target + TEXT(".manifest")), Copy / (Target + TEXT(".manifest")));
	for (const FString& Culture : Cultures)
	{
		const FString Relative = Culture / (Target + TEXT(".archive"));
		const FString From = Directory / Relative;
		const FString To = Copy / Relative;
		FString Revision;
		if (!Expected.Contains(From) || !Files.MakeDirectory(*(Copy / Culture), true) ||
			Files.Copy(*To, *From, false, false, false) != COPY_OK ||
			!EELocPersistence::Snapshot(To, Revision, OutReport) || Revision != Expected.FindChecked(From))
		{
			OutReport = TEXT("Cannot verify the current archive. Reload before gathering: ") + From;
			return false;
		}
		Outputs.Add(From, To);
	}

	if (!FFileHelper::SaveStringToFile(Generated, *Config, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutReport = TEXT("Cannot write the isolated gather configuration.");
		return false;
	}
	if (!RunIsolatedCommandlet(Config, OutReport)) return false;
	for (const auto& Output : Outputs)
	{
		if (Files.FileSize(*Output.Value) <= 0)
		{
			OutReport = TEXT("Gather stopped before producing all expected files. Original target unchanged.");
			return false;
		}
	}

	FEELocalizationSession Candidate;
	if (!Candidate.OpenFromDirectory(Target, Copy, OutReport)) return false;
	FString Summary;
	TArray<FString> Changes;
	if (!Compare(Session, Candidate, Reviews, Summary, Changes, OutReport)) return false;

	TMap<FString, FString> Staged;
	TArray<FString> Paths;
	for (const auto& Output : Outputs)
	{
		const FString* Before = Expected.Find(Output.Key);
		const FString* After = Candidate.GetFileRevisions().Find(Output.Value);
		if (!Before || !After)
		{
			OutReport = TEXT("The gather output set no longer matches this target. Reload before gathering.");
			return false;
		}
		if (*Before != *After)
		{
			Staged.Add(Output.Key, Output.Value);
			Paths.Add(Output.Key.RightChop(Directory.Len() + 1));
			// Detect modifications to the preview while the confirmation dialog is open.
			Expected.Add(Output.Value, *After);
		}
	}
	if (Staged.IsEmpty())
	{
		OutReport = TEXT("Gather complete. No manifest or archive changes.");
		return false;
	}
	Paths.Sort();
	Summary += TEXT("\nFiles: ") + FString::Join(Paths, TEXT(", "));
	if (Changes.IsEmpty()) Changes.Add(TEXT("File serialization or archive metadata changed."));
	const FString ReportFile = WorkRoot() / TEXT("Gather") / (FPaths::GetCleanFilename(Work) + TEXT(".txt"));
	const FString FullReport = Summary + TEXT("\n\n") + FString::Join(Changes, TEXT("\n"));
	if (!FFileHelper::SaveStringToFile(FullReport, *ReportFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutReport = TEXT("Cannot write the full gather change report. No files applied.");
		return false;
	}
	FString Preview = FullReport;
	Preview += TEXT("\n\nFull change report: ") + ReportFile;
	if (!Confirm(Preview))
	{
		OutReport = TEXT("Gather preview discarded. Report: ") + ReportFile;
		return false;
	}
	if (!EELocPersistence::Commit(Directory, Staged, Expected, OutReport)) return false;
	if (OutFiles)
	{
		Staged.GetKeys(*OutFiles);
		OutFiles->Add(ReportFile);
	}
	OutReport = Summary + TEXT("\nReport: ") + ReportFile;
	return true;
}

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocGatherConfigTest, "ExtendedFramework.Localization.IsolatedGatherConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocGatherConfigTest::RunTest(const FString& Parameters)
{
	const FString Script =
		TEXT("[CommonSettings]\nSourcePath=Content/Localization/Game\nDestinationPath=Content/Localization/Game\n")
		TEXT("ArchiveName=Old.archive\nCulturesToGenerate=obsolete\n")
		TEXT("[GatherTextStep0]\nCommandletClass=GatherTextFromAssets\nIncludePathFilters=Content/*\n")
		TEXT("[GatherTextStep1]\nCommandletClass=GenerateGatherManifest\nDestinationPath=Content/Other\n")
		TEXT("[GatherTextStep2]\nCommandletClass=GenerateGatherArchive\n")
		TEXT("[GatherTextStep3]\nCommandletClass=GenerateTextLocalizationReport\nWordCountReportName=Other.csv\n");
	FString Result, Error;
	auto Build = [&](const FString& Input)
	{
		return EELocGather::BuildConfig(Input, TEXT("Game"), TEXT("en"), {TEXT("en"), TEXT("fr-CA")},
			TEXT("Saved/Localization/Test Copy"), Result, Error);
	};
	if (!TestTrue(TEXT("Dashboard script can be isolated"), Build(Script))) return false;
	TestTrue(TEXT("Uses the private source and destination"),
		Result.Contains(TEXT("SourcePath=Saved/Localization/Test Copy\nDestinationPath=Saved/Localization/Test Copy")));
	TestTrue(TEXT("Uses the session cultures"), Result.Contains(TEXT("CulturesToGenerate=fr-CA")));
	TestTrue(TEXT("Keeps gather filters"), Result.Contains(TEXT("IncludePathFilters=Content/*")));
	TestFalse(TEXT("No original outputs, stale cultures or reports"),
		Result.Contains(TEXT("Path=Content/")) || Result.Contains(TEXT("Old.archive")) ||
		Result.Contains(TEXT("obsolete")) || Result.Contains(TEXT("Other.csv")));
	TestFalse(TEXT("No package repair"), Build(Script + TEXT("FixBroken=true\n")));
	TestFalse(TEXT("Custom commandlets rejected"), Build(Script.Replace(TEXT("GatherTextFromAssets"), TEXT("ProjectGather"))));
	TestFalse(TEXT("Missing archive generator rejected"), Build(Script.Left(Script.Find(TEXT("[GatherTextStep2]")))));
	TestFalse(TEXT("No target path traversal"), EELocGather::SafeComponent(TEXT("../Game")));
	return true;
}

#endif

#undef LOCTEXT_NAMESPACE

#endif // WITH_EDITOR
