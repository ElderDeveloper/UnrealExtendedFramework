// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioLoader.h"

#include "EAStudioSettings.h"
#include "Model/EAIndex.h"
#include "Model/EASessionImport.h"
#include "Model/EASessionReader.h"
#include "HAL/FileManager.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Interfaces/IPluginManager.h"
#include "Json/EFJsonTypes.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Serialization/Archive.h"
#include <filesystem>

namespace ExtendedAnalytics
{
    namespace StudioLoaderPrivate
    {
        static FString Explain(EIndexStatus Status)
        {
            switch (Status)
            {
            case EIndexStatus::Ok: return {};
            case EIndexStatus::Busy: return TEXT("Library busy. Close other editors or wait for maintenance, then retry.");
            case EIndexStatus::DatabaseError: return TEXT("Index unavailable. Rebuild the library or open a session directly.");
            case EIndexStatus::Limit: return TEXT("Library limits exceeded. Review retention and remove older captures.");
            case EIndexStatus::Invalid: return TEXT("Invalid source or project policy. Check the seal, project slug and approved event names.");
            case EIndexStatus::Erased: return TEXT("Erasure protected this history. Refresh the library.");
            case EIndexStatus::Cancelled: return TEXT("Library request cancelled.");
            default: return TEXT("Library storage unavailable. Review permissions and retry pending cleanup.");
            }
        }

        static bool IsIndexAction(EStudioAction Action)
        {
            return Action == EStudioAction::Library || Action == EStudioAction::Rebuild ||
                Action == EStudioAction::Accept || Action == EStudioAction::Erase;
        }

        static bool ChangesHistory(EStudioAction Action)
        {
            return Action == EStudioAction::Erase || Action == EStudioAction::Accept;
        }

        static bool SameData(const FDataset& Before, const FIndexResult& Now)
        {
            const auto& A = Before.Snapshot.Windows;
            const auto& B = Now.Data.Windows;
            if (Now.Status != EIndexStatus::Ok || A.size() != B.size() ||
                Before.Coverage.size() != Now.Coverage.size()) return false;
            for (std::size_t I = 0; I < A.size(); ++I)
                if (A[I].Events != B[I].Events) return false;
            for (const auto& [Id, Stats] : Now.Coverage)
            {
                const auto It = Before.Coverage.find(Id);
                if (It == Before.Coverage.end() || It->second.ElapsedMs != Stats.ElapsedMs ||
                    It->second.Dropped != Stats.Dropped) return false;
            }
            return true;
        }

        enum class EExternalPath { InputFile, OutputFile, InputFolder };

        static bool SafePath(const FString& Name, EExternalPath Kind)
        {
            namespace FS = std::filesystem;
            std::error_code Error;
            const std::string Utf8 = TCHAR_TO_UTF8(*Name);
#if defined(__cpp_char8_t)
            auto Target = FS::path(std::u8string(Utf8.begin(), Utf8.end()));
#else
            auto Target = FS::u8path(Utf8);
#endif
            if (!Target.is_absolute()) return false;
            if (Kind == EExternalPath::OutputFile)
            {
                if (FS::symlink_status(Target, Error).type() != FS::file_type::not_found) return false;
                Error.clear();
                Target = Target.parent_path();
            }
            const auto Canonical = FS::canonical(Target, Error);
            if (Error || Canonical != Target.lexically_normal()) return false;
            if (Kind != EExternalPath::InputFile) return FS::is_directory(Target, Error) && !Error;
            return FS::is_regular_file(Target, Error) && !Error && FS::hard_link_count(Target, Error) == 1 && !Error;
        }

        static bool Normalize(FString& Path, EExternalPath Kind, const FString& Extension = {})
        {
            if (Path.IsEmpty() || FCString::Strlen(*Path) != Path.Len()) return false;
            if (Kind != EExternalPath::InputFolder &&
                !FPaths::GetExtension(Path).Equals(Extension, ESearchCase::IgnoreCase)) return false;
            Path = FPaths::ConvertRelativePathToFull(Path);
            FPaths::NormalizeFilename(Path);
            if (!FPaths::CollapseRelativeDirectories(Path)) return false;
            if (Kind == EExternalPath::InputFolder && Path.Len() > 1) FPaths::NormalizeDirectoryName(Path);
            const FString Library = FStudioLoader::LibraryPath();
            return !Path.Equals(Library, ESearchCase::IgnoreCase) && !FPaths::IsUnderDirectory(Path, Library) &&
                EFJson::IsFileAccessAllowed(Path, Kind == EExternalPath::OutputFile, TEXT("AnalyticsStudio"));
        }
    }

    struct FStudioLoader::FJob : FRunnable
    {
        FStudioRequest Request;
        FPolicy Policy;
        FIndexRequest Index;
        FLoadResult Result;
        FString Failure;
        std::atomic<bool> StopRequested{false}, Done{false};
        TUniquePtr<FRunnableThread> Thread;

        uint32 Run() override
        {
            Failure = Execute();
            Done.store(true);
            return 0;
        }

        FString ReadFiles(FDataset& Out)
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(EAStudio_ReadFiles);
            FSessionImport Import(Policy);
            TArray<uint8> Buffer;
            Buffer.SetNumUninitialized(32 * 1024);
            const auto* Limit = TEXT("Selection exceeds 32 MiB, 50,000 rows or 1,024 windows. Select fewer records.");
            const auto* Error = TEXT("A recording could not be read. Choose regular files without links and check permissions.");
            for (const FString& Path : Request.Paths)
            {
                if (StopRequested.load()) return {};
                if (!StudioLoaderPrivate::SafePath(Path, StudioLoaderPrivate::EExternalPath::InputFile)) return Error;
                TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent | FILEREAD_AllowWrite));
                if (!File) return Error;
                int64 Left = File->TotalSize();
                if (Left < 0) return Error;
                if (Left > static_cast<int64>(FSessionImport::MaxFileBytes - Out.Bytes)) return Limit;
                Out.Bytes += static_cast<std::size_t>(Left);
                while (Left > 0)
                {
                    if (StopRequested.load()) return {};
                    const int64 Bytes = FMath::Min<int64>(Left, Buffer.Num());
                    File->Serialize(Buffer.GetData(), Bytes);
                    if (File->IsError()) return Error;
                    if (!Import.Feed({reinterpret_cast<const char*>(Buffer.GetData()), static_cast<std::size_t>(Bytes)}))
                        return Limit;
                    Left -= Bytes;
                }
                if (!File->Close()) return Error;
                if (!Import.EndSource(Request.bSealed)) return Limit;
            }
            if (StopRequested.load()) return {};
            Out.Snapshot = Import.Finish(false);
            Out.bLive = !Request.bSealed;
            Out.Sources = Request.Paths.Num();
            return {};
        }

        FString IndexFiles(FDataset& Out)
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(EAStudio_IndexQuery);
            const auto Action = Request.Action;
            if (Action == EStudioAction::Erase)
            {
                Result.bInvalidate = true;
                Index.Action = EIndexAction::EraseSession;
                Index.ProjectId = Request.EraseProject;
                Index.SessionId = Request.EraseSession;
            }
            else if (Action == EStudioAction::Accept) Index.Action = EIndexAction::Accept;
            else if (Action == EStudioAction::Library) Index.Action = EIndexAction::Query;
            const auto* Preview = Action == EStudioAction::Accept ? &Request.View->Input->Snapshot : nullptr;
            auto Loaded = RunIndex(Index, Policy, StopRequested, Preview);
            if (Loaded.Status != EIndexStatus::Ok)
            {
                Result.bInvalidate |= Request.View && Request.View->Input->bLibrary;
                return StudioLoaderPrivate::Explain(Loaded.Status);
            }
            Out.bLibrary = true;
            Out.Snapshot = std::move(Loaded.Data);
            Out.Sources = Loaded.Sources;
            Out.Superseded = Loaded.Superseded;
            for (const auto& [Id, Stats] : Loaded.Coverage)
                Out.Coverage[Id] = {Stats.ElapsedMs, Stats.Dropped, true};
            return {};
        }

        FString PrepareExport()
        {
            const auto& View = *Request.View;
            const bool bCsv = Request.Action == EStudioAction::Csv;
            if (View.Input->bLive || View.Report.Options.ProjectId.empty() || !View.Report.Events)
                return TEXT("Choose a non-empty project scope from a closed recording.");
            auto Payload = bCsv ? ExportCsv(View.Report) : ExportJsonl(View.Input->Snapshot, View.Report, Policy);
            if (!Payload.Error.empty()) return UTF8_TO_TCHAR(Payload.Error.c_str());
            if (!Payload.Rows || Payload.Text.empty()) return TEXT("No exportable rows. JSONL requires version 1 records.");
            if (StopRequested.load()) return {};
            if (View.Input->bLibrary)
            {
                Index.Action = EIndexAction::Query;
                if (!StudioLoaderPrivate::SameData(*View.Input, RunIndex(Index, Policy, StopRequested)))
                {
                    Result.bInvalidate = true;
                    return TEXT("The library changed or is unavailable. Refresh before exporting.");
                }
            }
            if (StopRequested.load()) return {};
            if (Request.Destination.IsEmpty())
            {
                Result.Export = std::make_shared<FExport>(std::move(Payload));
                return {};
            }
            const auto& Path = Request.Destination;
            if (!StudioLoaderPrivate::SafePath(Path, StudioLoaderPrivate::EExternalPath::OutputFile))
                return TEXT("Choose an existing destination folder without links.");
            auto& Manager = IFileManager::Get();
            TUniquePtr<FArchive> File(Manager.CreateFileWriter(*Path, FILEWRITE_NoReplaceExisting | FILEWRITE_Silent));
            if (!File) return TEXT("Choose a new writable file. Existing files are never overwritten.");
            File->Serialize(Payload.Text.data(), static_cast<int64>(Payload.Text.size()));
            const bool bClosed = File->Close();
            if (!bClosed || File->IsError())
            {
                File.Reset();
                if (!Manager.Delete(*Path, false, false, true)) return TEXT("Export failed. Remove the incomplete destination file.");
                return TEXT("Export failed. Check available disk space.");
            }
            Result.bSaved = true;
            return {};
        }

        FString Execute()
        {
            const auto Action = Request.Action;
            Result.Action = Action;
            if (Action == EStudioAction::Csv || Action == EStudioAction::Jsonl) return PrepareExport();
            std::shared_ptr<const FDataset> Input;
            if (Action == EStudioAction::Analyze)
            {
                Input = Request.View->Input;
            }
            else
            {
                auto Next = std::make_shared<FDataset>();
                Next->Policy = Policy;
                auto Error = Action == EStudioAction::Open ? ReadFiles(*Next) : IndexFiles(*Next);
                if (!Error.IsEmpty() || StopRequested.load()) return Error;
                Next->Inventory = DescribeInput(Next->Snapshot);
                Next->ReadUtc = TCHAR_TO_UTF8(*FDateTime::UtcNow().ToIso8601());
                Input = std::move(Next);
            }
            TRACE_CPUPROFILER_EVENT_SCOPE(EAStudio_BuildReport);
            auto NextView = std::make_shared<FDashboard>(BuildDashboard(Input, Request.Filters, StopRequested));
            if (!NextView->Error.empty()) return UTF8_TO_TCHAR(NextView->Error.c_str());
            Result.View = std::move(NextView);
            return {};
        }
    };

    FStudioLoader::FStudioLoader() = default;
    FStudioLoader::~FStudioLoader() { Shutdown(); }

    FString FStudioLoader::SamplePath(bool bAcceptance)
    {
        const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedAnalytics"));
        if (!Plugin) return {};
        return Plugin->GetBaseDir() / TEXT("Resources/Samples") /
            (bAcceptance ? TEXT("Acceptance.jsonl") : TEXT("TwoSessions.jsonl"));
    }

    FString FStudioLoader::LibraryPath()
    {
        return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("UnrealExtendedAnalytics"));
    }

    bool FStudioLoader::ValidatePreviewFolder(FString& Path)
    {
        using namespace StudioLoaderPrivate;
        check(IsInGameThread());
        return Normalize(Path, EExternalPath::InputFolder) && SafePath(Path, EExternalPath::InputFolder);
    }

#if WITH_DEV_AUTOMATION_TESTS
    FString FStudioLoader::UseTemporaryLibrary()
    {
        check(!Job && TestRoot.IsEmpty());
        TestRoot = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("EAStudio") /
            FGuid::NewGuid().ToString(EGuidFormats::Digits));
        return TestRoot;
    }
#endif

    bool FStudioLoader::Start(TArray<FString> Paths, const FString& LegacyProject, bool bSealed, FText& Error)
    {
        FStudioRequest Request;
        Request.Paths = MoveTemp(Paths);
        Request.LegacyProject = LegacyProject;
        Request.bSealed = bSealed;
        return Submit(MoveTemp(Request), Error);
    }

    bool FStudioLoader::Submit(FStudioRequest Request, FText& Error)
    {
        using namespace StudioLoaderPrivate;
        check(IsInGameThread());
        const auto Fail = [&Error](const TCHAR* Text) { Error = FText::FromString(Text); return false; };
        if (Job || bStopping) return Fail(TEXT("Another request is still finishing."));
        const auto Action = Request.Action;
        const bool bExport = Action == EStudioAction::Csv || Action == EStudioAction::Jsonl;
        if ((bExport || ChangesHistory(Action) || Action == EStudioAction::Analyze) && !Request.View)
            return Fail(TEXT("Open a recording first."));
        if (Action == EStudioAction::Open)
        {
            if (Request.Paths.IsEmpty() || Request.Paths.Num() > MaxFiles)
                return Fail(TEXT("Choose 1 to 16 session files."));
            for (FString& Path : Request.Paths)
                if (!Normalize(Path, EExternalPath::InputFile, TEXT("jsonl")))
                    return Fail(TEXT("Choose permitted .jsonl files outside the managed store. Use Library for managed captures."));
        }
        if (Action == EStudioAction::Accept && (Request.View->Input->bLibrary || Request.View->Input->bLive ||
            !Request.View->Input->Snapshot.Accepted))
            return Fail(TEXT("Preview closed files with accepted rows first."));
        if (bExport && !Request.Destination.IsEmpty() &&
            !Normalize(Request.Destination, EExternalPath::OutputFile,
                       Action == EStudioAction::Csv ? TEXT("csv") : TEXT("jsonl")))
            return Fail(TEXT("Choose a permitted destination outside the managed store with the matching extension."));

        auto Root = LibraryPath();
#if WITH_DEV_AUTOMATION_TESTS
        if (!TestRoot.IsEmpty()) Root = TestRoot;
#endif
        if ((IsIndexAction(Action) || (bExport && Request.View->Input->bLibrary)) &&
            (!EFJson::IsFileAccessAllowed(Root, false, TEXT("AnalyticsStudio")) ||
             !EFJson::IsFileAccessAllowed(Root, true, TEXT("AnalyticsStudio"))))
            return Fail(TEXT("Project policy denies library access. Direct preview remains available."));

        const auto* Settings = GetDefault<UEAStudioSettings>();
        FPolicy Policy;
        Policy.LegacyProject = TCHAR_TO_UTF8(*Request.LegacyProject);
        for (const auto& Name : Settings->ExtraEventNames) Policy.ExtraEventNames.emplace(TCHAR_TO_UTF8(*Name));
        for (const auto& Pair : Settings->EventRoles)
            Policy.EventRoles.emplace(TCHAR_TO_UTF8(*Pair.Key), TCHAR_TO_UTF8(*Pair.Value));
        for (const auto& Pair : Settings->FieldAliases)
            Policy.FieldAliases.emplace(TCHAR_TO_UTF8(*Pair.Key), TCHAR_TO_UTF8(*Pair.Value));
        if (!ValidMapping(Policy)) return Fail(TEXT("Check the Analytics Studio approved names and legacy v1 mapping settings."));

        if (Request.View && (bExport || Action == EStudioAction::Accept || Action == EStudioAction::Analyze))
        {
            const auto& Original = Request.View->Input->Policy;
            if (Original.ExtraEventNames != Policy.ExtraEventNames || Original.EventRoles != Policy.EventRoles ||
                Original.FieldAliases != Policy.FieldAliases)
                return Fail(TEXT("The import policy changed. Reopen the library or original files before continuing."));
        }

        Job = MakeUnique<FJob>();
        Job->Index.Root = TCHAR_TO_UTF8(*Root);
        Job->Policy = std::move(Policy);
        Job->Request = MoveTemp(Request);
        Job->Thread.Reset(FRunnableThread::Create(Job.Get(), TEXT("EAStudioWorker"), 0, TPri_BelowNormal));
        if (!Job->Thread)
        {
            JoinJob();
            return Fail(TEXT("Could not start the analytics worker."));
        }
        return true;
    }

    void FStudioLoader::JoinJob()
    {
        if (Job && Job->Thread) Job->Thread->WaitForCompletion();
        Job.Reset();
    }

    bool FStudioLoader::IsBusy() const { return Job.IsValid(); }

    bool FStudioLoader::CanCancel() const
    {
        return Job && !StudioLoaderPrivate::ChangesHistory(Job->Request.Action) && Job->Request.Destination.IsEmpty();
    }

    void FStudioLoader::Cancel()
    {
        if (CanCancel()) Job->StopRequested.store(true);
    }

    void FStudioLoader::Discard()
    {
        if (!Job || Drain.IsValid() || bStopping) return;
        Cancel();
        Drain = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float)
        {
            if (Job && !Job->Done.load()) return true;
            JoinJob();
            Drain.Reset();
            return false;
        }), .05f);
    }

    bool FStudioLoader::Poll(FLoadResult& Out)
    {
        check(IsInGameThread());
        if (Drain.IsValid() || !Job || !Job->Done.load()) return false;
        Out = MoveTemp(Job->Result);
        if (Job->StopRequested.load()) Out.bCancelled = true;
        else if (!Job->Failure.IsEmpty()) Out.Error = FText::FromString(Job->Failure);
        JoinJob();
        return true;
    }

    void FStudioLoader::Shutdown()
    {
        bStopping = true;
        if (Drain.IsValid())
        {
            FTSTicker::GetCoreTicker().RemoveTicker(Drain);
            Drain.Reset();
        }
        Cancel();
        JoinJob();
    }
}
