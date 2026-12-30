// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaSubsystem.h"

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST && !UE_SERVER
#include "Analytics/EFAnalyticsSubsystem.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogEMetaSmoke, Log, All);

namespace EMetaSmoke
{
    static void Run(const TArray<FString>& Args, UWorld* World)
    {
        UEMetaSubsystem* Meta = World ? UEMetaSubsystem::Get(World) : nullptr;
        if (!Meta || Args.Num() != 1 || !World->IsGameWorld()) return;
        // These probes do not grant consent, unlock anything, open dialogs, or print credentials.
        if (Args[0] == TEXT("tutorial") && Meta->IsMeasurementActive())
        {
            if (auto* Analytics = UEFAnalyticsSubsystem::Get(World))
            {
                Analytics->RecordEvent(TEXT("tutorial_completed"), {{TEXT("tutorial_id"),TEXT("smoke")}});
                Analytics->Flush();
                UE_LOG(LogEMetaSmoke, Display, TEXT("Submitted local test event. Verify receipt in Events Manager."));
            }
            return;
        }
        if (Args[0] == TEXT("quest"))
        {
            Meta->Execute(TEXT("Quest.State"), {}, [](FEMetaReply Reply)
            {
                UE_LOG(LogEMetaSmoke, Display, TEXT("Quest query=%d initialized=%d entitled=%d ready=%d"),
                    Reply.Result.IsSuccess(), Reply.Data.FindRef(TEXT("Initialized")) == TEXT("1"),
                    Reply.Data.FindRef(TEXT("Entitled")) == TEXT("1"), Reply.Data.FindRef(TEXT("Ready")) == TEXT("1"));
            });
            return;
        }
        UE_LOG(LogEMetaSmoke, Display, TEXT("No operation. Use quest or tutorial after a permitted test grant."));
    }
    static FAutoConsoleCommandWithWorldAndArgs Command(
        TEXT("Extended.Meta.Smoke"), TEXT("Development test project only. Pass quest or tutorial."),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
