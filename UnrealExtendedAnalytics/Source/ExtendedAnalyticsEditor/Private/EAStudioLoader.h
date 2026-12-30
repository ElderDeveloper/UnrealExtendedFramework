// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Model/EASessionTypes.h"

namespace ExtendedAnalytics
{
    struct FLoadResult
    {
        FSnapshot Data;
        FText Error;
        bool bCancelled = false;
    };

    // One active worker per module. The worker never calls Slate or captures the tab.
    class FStudioLoader
    {
    public:
        static constexpr int32 MaxFiles = 16;
        FStudioLoader();
        ~FStudioLoader();
        static FString SamplePath();
        bool Start(TArray<FString> Paths, const FString& LegacyProject, bool bSealed, FText& Error);
        bool IsBusy() const;
        bool Poll(FLoadResult& Out);
        void Cancel();
        void Discard();
        void Shutdown();

    private:
        struct FJob;
        TUniquePtr<FJob> Job;
        FTSTicker::FDelegateHandle Drain;
        bool bStopping = false;
    };
}
