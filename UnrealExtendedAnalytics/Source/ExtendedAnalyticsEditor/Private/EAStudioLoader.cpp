// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioLoader.h"

#include "EAStudioSettings.h"
#include "Model/EASessionImport.h"
#include "Async/AsyncWork.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Json/EFJsonTypes.h"
#include "Misc/Paths.h"
#include "Serialization/Archive.h"
#include <atomic>

#define LOCTEXT_NAMESPACE "EAStudioLoader"

namespace ExtendedAnalytics
{
    namespace
    {
        enum class ELoadStatus : uint8 { Ok, Cancelled, FileError, Limit };

        struct FLoadState
        {
            TArray<FString> Paths;
            FPolicy Policy;
            bool bSealed = false;
            std::atomic<bool> Stop{false};
            ELoadStatus Status = ELoadStatus::FileError;
            FSnapshot Data;
        };

        class FReadSessions : public FNonAbandonableTask
        {
        public:
            explicit FReadSessions(FLoadState& InState) : State(InState) {}

            FORCEINLINE TStatId GetStatId() const
            {
                RETURN_QUICK_DECLARE_CYCLE_STAT(FReadSessions, STATGROUP_ThreadPoolAsyncTasks);
            }

            void DoWork()
            {
                // A cancellation request also suppresses results that raced the final block.
                State.Status = ReadFiles();
            }

        private:
            FLoadState& State;

            ELoadStatus ReadFiles()
            {
                FSessionImport Import(MoveTemp(State.Policy));
                TArray<uint8> Buffer;
                Buffer.SetNumUninitialized(32 * 1024);
                int64 Remaining = static_cast<int64>(FSessionImport::MaxFileBytes);
                for (const FString& Path : State.Paths)
                {
                    if (State.Stop.load()) return ELoadStatus::Cancelled;
                    TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent | FILEREAD_AllowWrite));
                    if (!File) return ELoadStatus::FileError;
                    // Snapshot the length. A live writer may append while the file is open.
                    int64 Left = File->TotalSize();
                    if (Left < 0) return ELoadStatus::FileError;
                    if (Left > Remaining) return ELoadStatus::Limit;
                    Remaining -= Left;
                    while (Left > 0)
                    {
                        if (State.Stop.load()) return ELoadStatus::Cancelled;
                        const int64 Bytes = FMath::Min<int64>(Left, Buffer.Num());
                        File->Serialize(Buffer.GetData(), Bytes);
                        if (File->IsError()) return ELoadStatus::FileError;
                        if (!Import.Feed(std::string_view(reinterpret_cast<const char*>(Buffer.GetData()), static_cast<std::size_t>(Bytes))))
                            return ELoadStatus::Limit;
                        Left -= Bytes;
                    }
                    if (!File->Close()) return ELoadStatus::FileError;
                    if (!Import.EndSource(State.bSealed)) return ELoadStatus::Limit;
                }
                if (State.Stop.load()) return ELoadStatus::Cancelled;
                State.Data = Import.Finish(false);
                return State.Data.bLimitReached ? ELoadStatus::Limit : ELoadStatus::Ok;
            }
        };
    }

    struct FStudioLoader::FJob
    {
        FLoadState State;
        FAsyncTask<FReadSessions> Task;
        FJob() : Task(State) {}
    };

    FStudioLoader::FStudioLoader() = default;
    FStudioLoader::~FStudioLoader() { Shutdown(); }

    FString FStudioLoader::SamplePath()
    {
        const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedAnalytics"));
        return Plugin ? Plugin->GetBaseDir() / TEXT("Resources/Samples/TwoSessions.jsonl") : FString();
    }

    bool FStudioLoader::Start(TArray<FString> Paths, const FString& LegacyProject, bool bSealed, FText& Error)
    {
        check(IsInGameThread());
        if (Job || bStopping || Paths.IsEmpty() || Paths.Num() > MaxFiles)
        {
            Error = LOCTEXT("Selection", "Wait for the current import to finish, then select 1 to 16 session files.");
            return false;
        }
        for (FString& Path : Paths)
        {
            if (!FPaths::GetExtension(Path).Equals(TEXT("jsonl"), ESearchCase::IgnoreCase))
            {
                Error = LOCTEXT("Extension", "Choose a .jsonl recording.");
                return false;
            }
            Path = FPaths::ConvertRelativePathToFull(Path);
            if (!FPaths::CollapseRelativeDirectories(Path) || !EFJson::IsFileAccessAllowed(Path, false, TEXT("AnalyticsStudio")))
            {
                Error = LOCTEXT("Policy", "The project file policy denied access to a selected recording.");
                return false;
            }
        }
        const auto* Settings = GetDefault<UEAStudioSettings>();
        Job = MakeUnique<FJob>();
        Job->State.Paths = MoveTemp(Paths);
        Job->State.bSealed = bSealed;
        Job->State.Policy.LegacyProject = TCHAR_TO_UTF8(*LegacyProject);
        for (const FString& Name : Settings->ExtraEventNames)
        {
            if (Name.Len() > 0 && Name.Len() <= 128)
                Job->State.Policy.ExtraEventNames.emplace(TCHAR_TO_UTF8(*Name));
        }
        Job->Task.StartBackgroundTask();
        return true;
    }

    bool FStudioLoader::IsBusy() const { return Job.IsValid(); }

    void FStudioLoader::Cancel()
    {
        if (Job) Job->State.Stop.store(true);
    }

    void FStudioLoader::Discard()
    {
        if (!Job || Drain.IsValid() || bStopping) return;
        Cancel();
        // A closed tab stops polling. Reclaim the worker even if the tab never reopens.
        Drain = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float)
        {
            if (Job && !Job->Task.IsDone()) return true;
            Job.Reset();
            Drain.Reset();
            return false;
        }), .05f);
    }

    bool FStudioLoader::Poll(FLoadResult& Out)
    {
        check(IsInGameThread());
        if (Drain.IsValid() || !Job || !Job->Task.IsDone()) return false;
        Job->Task.EnsureCompletion();
        Out = FLoadResult{};
        FLoadState& State = Job->State;
        if (State.Stop.load() || State.Status == ELoadStatus::Cancelled) Out.bCancelled = true;
        else if (State.Status == ELoadStatus::FileError)
            Out.Error = LOCTEXT("File", "A recording could not be read. Check its permissions and try again.");
        else if (State.Status == ELoadStatus::Limit)
            Out.Error = LOCTEXT("Limit", "Selection exceeds 32 MiB, 50,000 rows or 1,024 windows. Select fewer records.");
        else Out.Data = MoveTemp(State.Data);
        Job.Reset();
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
        if (Job)
        {
            Cancel();
            // Wait only at module teardown, when no worker can outlive this module's code.
            Job->Task.EnsureCompletion();
            Job.Reset();
        }
    }
}

#undef LOCTEXT_NAMESPACE
