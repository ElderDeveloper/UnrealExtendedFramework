// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWorkbench.h"

#include "ESQLCheckout.h"
#include "ESQLCodegen.h"
#include "ESQLExtensions.h"
#include "ESQLProperties.h"
#include "ESQLPropertyData.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Crc.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/ScopeExit.h"

namespace ESQL
{
	/** Only a column file can declare a project extension. A match elsewhere in its text costs a trial run and nothing else. */
	static bool DeclaresExtension(const FString& Source)
	{
		bool bFound = false;
		IFileManager::Get().IterateDirectory(*(Source / TEXT("columns")), [&bFound](const TCHAR* Path, bool bDirectory)
		{
			FString Text;
			bFound = !bDirectory && FFileHelper::LoadFileToString(Text, Path) && Text.Contains(TEXT("extension"));
			return !bFound;
		});
		return bFound;
	}

	/** Waits for the tool, but lets the user stop it. A project script can contain a query that never ends. */
	static bool RunTool(const FString& Python, const FString& Params, bool bCanStop, int32& Code, FString& Errors)
	{
		void *Read = nullptr, *Write = nullptr;
		if (!FPlatformProcess::CreatePipe(Read, Write)) return true;
		FProcHandle Process = FPlatformProcess::CreateProc(*Python, *Params, false, true, true, nullptr, 0, nullptr, Write);
		bool bStopped = false;
		if (Process.IsValid())
		{
			FScopedSlowTask Progress(0, NSLOCTEXT("ExtendedSQL", "Tool", "Running the SQL authoring tool"));
			Progress.MakeDialogDelayed(1.f, bCanStop);
			while (FPlatformProcess::IsProcRunning(Process))
			{
				Errors += FPlatformProcess::ReadPipe(Read); // A full pipe would block the tool.
				Progress.TickProgress(); // Opens the window and keeps it alive.
				if (bCanStop && Progress.ShouldCancel())
				{
					bStopped = true;
					FPlatformProcess::TerminateProc(Process, true);
					break;
				}
				FPlatformProcess::Sleep(.002f);
			}
			Errors += FPlatformProcess::ReadPipe(Read);
			FPlatformProcess::WaitForProc(Process);
			FPlatformProcess::GetProcReturnCode(Process, &Code);
			FPlatformProcess::CloseProc(Process);
		}
		FPlatformProcess::ClosePipe(Read, Write);
		return !bStopped;
	}
}

FESQLWorkbench FESQLWorkbench::ForSource(const FString& SourceDirectory)
{
	FString Path = FPaths::ConvertRelativePathToFull(SourceDirectory);
	FPaths::NormalizeDirectoryName(Path);
	FString Directory = FPaths::ProjectSavedDir() / TEXT("ExtendedSQL") / FPaths::GetCleanFilename(Path);
	if (!FPaths::IsSamePath(Path, FESQLWorkbench().GetSourceDirectory()))
		Directory += FString::Printf(TEXT("-%08x"), FCrc::StrCrc32(*Path));
	return FESQLWorkbench(Path, Directory);
}

FESQLWorkbench::FESQLWorkbench(const FString& SourceDirectory, const FString& WorkDirectory)
	: Source(FPaths::ConvertRelativePathToFull(SourceDirectory)), Work(FPaths::ConvertRelativePathToFull(WorkDirectory))
{
	FPaths::NormalizeDirectoryName(Source);
	FPaths::NormalizeDirectoryName(Work);
}

bool FESQLWorkbench::Run(const FString& Action, TSharedRef<FJsonObject> Request,
	TSharedPtr<FJsonObject>& OutResult, FString& OutError) const
{
	OutResult.Reset();
	OutError.Reset();
	ESQL::Properties::RepairMoves(); // A draft follows its moved assets before anything else reads or changes it.
	// Neither reviewed choices nor checkout authorization should leak into a later request.
	Request = MakeShared<FJsonObject>(*Request);
	if (Action == TEXT("preview")) Request->SetBoolField(TEXT("include_candidate"), true);
	if (Action == TEXT("sync") || Action == TEXT("recover"))
	{
		TSharedPtr<FJsonObject> Plan;
		if (!Run(Action == TEXT("recover") ? TEXT("status") : TEXT("preview"), Request, Plan, OutError)) return false;
		TArray<FString> Files;
		if (!Plan->TryGetStringArrayField(TEXT("files"), Files))
		{
			OutError = TEXT("The workbench did not receive a file list.");
			return false;
		}
		if (Plan->HasField(TEXT("conflicts")) && !Plan->GetArrayField(TEXT("conflicts")).IsEmpty())
		{
			OutResult = Plan;
			OutError = TEXT("Choose a value for each conflict before publishing.");
			return false;
		}
		if (Action == TEXT("sync"))
		{
			FString Revision, Expected;
			if (!Plan->TryGetStringField(TEXT("revision"), Revision) || Revision.IsEmpty() ||
				(Request->TryGetStringField(TEXT("expected_revision"), Expected) && Expected != Revision))
			{
				OutError = TEXT("The candidate changed. Preview the latest differences before publishing.");
				return false;
			}
			Request->SetStringField(TEXT("expected_revision"), Revision);
			if (!ESQL::ValidateProperties(*this, OutError, nullptr, Plan.Get())) return false;
			Request->SetStringField(TEXT("extensions_validated_revision"), Revision);
		}
		if (!ESQL::Checkout(Source, Files, OutError)) return false;
		Request->SetArrayField(TEXT("checked_out"), Plan->GetArrayField(TEXT("files")));
	}
	ESQL::FCandidate Candidate;
	if ((Action == TEXT("preview") || Action == TEXT("sync")) && !Candidate.Prepare(Work, *Request, OutError)) return false;
	bool bReviewOnly = false;
	Request->TryGetBoolField(TEXT("validate_only"), bReviewOnly);
	if (FESQLExtensions::NeedsPreflight(Action) && (bReviewOnly || ESQL::DeclaresExtension(Source)))
	{
		// Project validators see the exact typed candidate before the durable edit. Without one there is nothing to try.
		auto Trial = MakeShared<FJsonObject>(*Request);
		Trial->SetBoolField(TEXT("validate_only"), true);
		Trial->SetBoolField(TEXT("include_candidate"), true);
		TSharedPtr<FJsonObject> Proposed;
		if (!Execute(Action, Trial, Proposed, OutError) || !FESQLExtensions::CheckCandidate(*Proposed, OutError)) return false;
		if (bReviewOnly)
		{
			OutResult = Proposed;
			return true;
		}
		if (!Request->HasField(TEXT("expected_revision")))
			Request->SetStringField(TEXT("expected_revision"), Proposed->GetStringField(TEXT("revision")));
		Request->SetStringField(TEXT("expected_candidate_digest"), Proposed->GetStringField(TEXT("candidate_digest")));
	}
	if (!Execute(Action, Request, OutResult, OutError)) return false;
	if (Action == TEXT("sync") || Action == TEXT("recover")) UESQLCodegen::RefreshSQLNodes();
	return (Action != TEXT("preview") && Action != TEXT("page") && Action != TEXT("init")) ||
		FESQLExtensions::CheckCandidate(*OutResult, OutError);
}

bool FESQLWorkbench::Execute(const FString& Action, TSharedRef<FJsonObject> Request,
	TSharedPtr<FJsonObject>& OutResult, FString& OutError) const
{
	static const TArray<FString> Actions = { TEXT("init"), TEXT("page"), TEXT("edit"), TEXT("preview"),
		TEXT("schema_info"), TEXT("schema_preview"), TEXT("schema_apply"), TEXT("properties"),
		TEXT("published_properties"), TEXT("path_review"), TEXT("setup_project"),
		TEXT("relationships"), TEXT("stage_catalog"), TEXT("profile_table"), TEXT("suggest_columns"), TEXT("apply_suggestions"),
		TEXT("query_info"), TEXT("query_run"), TEXT("visual_info"), TEXT("visual_compile"), TEXT("visual_save"),
		TEXT("undo"), TEXT("redo"), TEXT("json_tree"), TEXT("json_edit"), TEXT("paste"),
		TEXT("handoff"), TEXT("sync"), TEXT("recover"), TEXT("status"), TEXT("import"), TEXT("export"), TEXT("discard") };
	// Avoid case-folding discrepancies with Python argument parsing. User data travels only in JSON.
	if (!Actions.ContainsByPredicate([&](const FString& Name) { return Name.Equals(Action, ESearchCase::CaseSensitive); })
		|| Source.Contains(TEXT("\"")) || Work.Contains(TEXT("\"")))
	{
		OutError = TEXT("Invalid workbench action or path.");
		return false;
	}
	const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"));
	const FString Python = FPaths::ConvertRelativePathToFull(FPaths::EngineDir() / TEXT("Binaries/ThirdParty/Python3/Win64/python.exe"));
	const FString Script = Plugin ? FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Tools/esql.py")) : FString();
	if (!FPaths::FileExists(Script) || !FPaths::FileExists(Python))
	{
		OutError = TEXT("Install the Win64 engine Python runtime and the plugin's Tools/esql.py.");
		return false;
	}

	const FString Temp = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Request-") + FGuid::NewGuid().ToString());
	IFileManager& FS = IFileManager::Get();
	if (FS.DirectoryExists(*Temp) || !FS.MakeDirectory(*Temp))
	{
		OutError = TEXT("Could not create a temporary request directory.");
		return false;
	}
	ON_SCOPE_EXIT { FS.DeleteDirectory(*Temp, false, true); };
	const FString Input = Temp / TEXT("request.json");
	const FString Output = Temp / TEXT("response.json");
	const FString Payload = UEFJsonLibrary::JsonObjectToString(FEFJsonObject(Request));
	if (Payload.IsEmpty() || !FFileHelper::SaveStringToFile(Payload, *Input, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = TEXT("Could not save the workbench request.");
		return false;
	}
	// -E and -s keep PYTHONHOME, PYTHONPATH and user packages of another Python installation out of the engine's.
	const FString Params = FString::Printf(TEXT("-E -s -B \"%s\" %s --source \"%s\" --work \"%s\" --request \"%s\" --response \"%s\""),
		*Script, *Action, *Source, *Work, *Input, *Output);
	FString StdErr, Body;
	int32 Code = -1;
	FEFJsonObject Reply;
	bool bOK = false;
	// These write several project files. Interrupting a publication would leave it to Recover.
	const bool bCanStop = Action != TEXT("sync") && Action != TEXT("recover") && Action != TEXT("stage_catalog") && Action != TEXT("setup_project");
	if (!ESQL::RunTool(Python, Params, bCanStop, Code, StdErr))
	{
		OutError = TEXT("Stopped the authoring tool. Check the project's scripts for a query that never ends.");
		return false;
	}
	if (!FFileHelper::LoadFileToString(Body, *Output) || !UEFJsonLibrary::ParseJsonObject(Body, Reply)
		|| !Reply.IsValid() || !Reply.Object->TryGetBoolField(TEXT("ok"), bOK))
	{
		OutError = FString::Printf(TEXT("Authoring tool returned no valid response (exit %d). %s"), Code, *StdErr.Right(1000));
		return false;
	}
	OutResult = Reply.Object;
	if (!bOK || Code != 0)
	{
		if (!OutResult->TryGetStringField(TEXT("error"), OutError)) OutError = TEXT("Authoring operation failed.");
		return false;
	}
	return true;
}
