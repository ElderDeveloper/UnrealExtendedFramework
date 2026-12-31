// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Model/EADashboard.h"
#include "Model/EAExport.h"

namespace ExtendedAnalytics
{
    enum class EStudioAction : uint8 { Open, Analyze, Library, Rebuild, Accept, Erase, Csv, Jsonl };

    struct FStudioRequest
    {
        EStudioAction Action = EStudioAction::Open;
        std::shared_ptr<const FDashboard> View;
        FFilters Filters{};
        TArray<FString> Paths;
        FString LegacyProject, Destination;
        std::string EraseProject, EraseSession;
        bool bSealed = true;
    };

    struct FLoadResult
    {
        EStudioAction Action = EStudioAction::Open;
        std::shared_ptr<const FDashboard> View;
        std::shared_ptr<const FExport> Export;
        FText Error;
        bool bCancelled = false, bSaved = false, bInvalidate = false;
    };

    // One active worker per module. The worker never calls Slate or captures the tab.
    class FStudioLoader
    {
    public:
        static constexpr int32 MaxFiles = 16;
        FStudioLoader();
        ~FStudioLoader();
        static FString SamplePath(bool bAcceptance = false);
        static FString LibraryPath();
        // Normalize and authorize on the game thread before enumerating any entries.
        static bool ValidatePreviewFolder(FString& Path);
        bool Start(TArray<FString> Paths, const FString& LegacyProject, bool bSealed, FText& Error);
        bool Submit(FStudioRequest Request, FText& Error);
#if WITH_DEV_AUTOMATION_TESTS
        // Always a generated, disposable folder. Automation cannot redirect deletion into the project library.
        FString UseTemporaryLibrary();
#endif
        bool IsBusy() const;
        bool CanCancel() const;
        bool Poll(FLoadResult& Out);
        void Cancel();
        void Discard();
        void Shutdown();

    private:
        void JoinJob();
        struct FJob;
        TUniquePtr<FJob> Job;
        FTSTicker::FDelegateHandle Drain;
        bool bStopping = false;
#if WITH_DEV_AUTOMATION_TESTS
        FString TestRoot;
#endif
    };
}
