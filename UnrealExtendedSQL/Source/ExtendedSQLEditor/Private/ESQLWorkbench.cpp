// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWorkbench.h"

#include "EFFoundationVersion.h"
#if !UE_BUILD_SHIPPING && EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
#include "Messages/EFGameplayTrace.h"
#endif
#include "ESQLCheckout.h"
#include "ESQLCodegen.h"
#include "ESQLExtensions.h"
#include "ESQLProperties.h"
#include "ESQLPropertyData.h"
#include "ESQLToolHost.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Crc.h"
#include "Misc/ScopedSlowTask.h"

namespace ESQL
{
	FOnWorkbenchPublished& OnWorkbenchPublished()
	{
		static FOnWorkbenchPublished Published;
		return Published;
	}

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
	static bool Wait(int32 Id, bool bCanStop, TSharedPtr<FJsonObject>& Reply, FString& Error)
	{
		auto& Host = FToolHost::Get();
		FScopedSlowTask Progress(0, NSLOCTEXT("ExtendedSQL", "Tool", "Running the SQL authoring tool"));
		Progress.MakeDialogDelayed(1.f, bCanStop);
		while (!Host.Take(Id, Reply, Error))
		{
			Progress.TickProgress(); // Opens the window and keeps it alive.
			if (bCanStop && Progress.ShouldCancel()) Host.Kill();
			else FPlatformProcess::Sleep(.0005f);
		}
		return Reply.IsValid();
	}

	/** The tool's own errors say what is wrong with the request. Without a reply the error is there already. */
	static bool Accept(const TSharedPtr<FJsonObject>& Reply, FString& Error)
	{
		bool bOK = false;
		if (!Reply.IsValid()) return false;
		if (!Reply->TryGetBoolField(TEXT("ok"), bOK)) Error = TEXT("The authoring tool returned no valid response.");
		else if (!bOK && !Reply->TryGetStringField(TEXT("error"), Error)) Error = TEXT("Authoring operation failed.");
		return bOK;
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
	// Unreal checks the columns of its own types. The rows of all other tables would only cost time on their way.
	const auto AskForCandidate = [](FJsonObject& Asked)
	{
		if (!Asked.HasField(TEXT("include_candidate"))) Asked.SetStringField(TEXT("candidate_tables"), TEXT("declared"));
		Asked.SetBoolField(TEXT("include_candidate"), true);
	};
	if (Action == TEXT("preview")) AskForCandidate(*Request);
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
		AskForCandidate(*Trial);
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
	const bool bPublished = Action == TEXT("sync") || Action == TEXT("recover");
	if (bPublished) UESQLCodegen::RefreshSQLNodes();
	// Resolving incoming sources or throwing away a draft can also unblock a
	// waiting editor. Saving a draft, previewing and failed writes never do.
	if (bPublished || Action == TEXT("merge") || Action == TEXT("discard"))
	{
		ESQL::FWorkbenchPublication Event{Source, Work, {}};
		OutResult->TryGetStringField(TEXT("published_revision"), Event.Revision);
		ESQL::OnWorkbenchPublished().Broadcast(Event);
#if !UE_BUILD_SHIPPING && EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
		// The editors need the paths to refresh the correct document. Observers only see
		// which kind of change succeeded, independent of any active PIE game.
		const auto Scope = GIsEditor && !IsRunningCommandlet() ? EFGameplayTrace::ELocalScope::Editor : EFGameplayTrace::ELocalScope::Process;
		EFGameplayTrace::RecordLocal(Scope, TEXT("ExtendedSQLEditor"),
			bPublished ? TEXT("SQL.WorkbenchPublished") : TEXT("SQL.WorkbenchDraftResolved"), EEFTraceOutcome::Changed);
#endif
	}
	return (Action != TEXT("preview") && Action != TEXT("page") && Action != TEXT("init")) ||
		FESQLExtensions::CheckCandidate(*OutResult, OutError);
}

bool FESQLWorkbench::Execute(const FString& Action, TSharedRef<FJsonObject> Request,
	TSharedPtr<FJsonObject>& OutResult, FString& OutError) const
{
	// The tool knows its actions. A name of any other form could change the command line. User data travels only in JSON.
	bool bName = !Action.IsEmpty();
	for (const TCHAR Ch : Action) bName &= (Ch >= 'a' && Ch <= 'z') || Ch == '_';
	if (!bName || Source.Contains(TEXT("\"")) || Work.Contains(TEXT("\"")))
	{
		OutError = TEXT("Invalid workbench action or path.");
		return false;
	}
	// These write several project files. Interrupting a publication would leave it to Recover.
	const bool bCanStop = Action != TEXT("sync") && Action != TEXT("recover") && Action != TEXT("stage_catalog") &&
		Action != TEXT("setup_project") && Action != TEXT("project_from_db") && Action != TEXT("merge");
	const int32 Id = ESQL::FToolHost::Get().Send(Action, Source, Work, Request, OutError);
	return Id && ESQL::Wait(Id, bCanStop, OutResult, OutError) && ESQL::Accept(OutResult, OutError);
}

TSharedRef<FESQLCall> FESQLWorkbench::Start(const FString& Action, TSharedRef<FJsonObject> Request) const
{
	const TSharedRef<FESQLCall> Call = MakeShareable(new FESQLCall);
	Call->Id = ESQL::FToolHost::Get().Send(Action, Source, Work, Request, Call->Error);
	Call->bDone = !Call->Id;
	return Call;
}

FESQLCall::~FESQLCall()
{
	if (bDone || !IsInGameThread()) return;
	Cancel();
	Poll();
}

bool FESQLCall::Poll()
{
	auto& Host = ESQL::FToolHost::Get();
	if (!bDone && Host.Take(Id, Result, Error))
	{
		bDone = true;
		ESQL::Accept(Result, Error);
	}
	else if (!bDone && CancelTime > 0 && FPlatformTime::Seconds() - CancelTime > 1) Host.Kill();
	return bDone;
}

void FESQLCall::Cancel()
{
	if (bDone || CancelTime > 0) return;
	CancelTime = FPlatformTime::Seconds();
	ESQL::FToolHost::Get().Cancel(Id);
}
