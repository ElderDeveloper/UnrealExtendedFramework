// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

#if PLAN_TRIAL_DEVELOPMENT
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ExtendedInventoryTest.h"
#include "HAL/PlatformMisc.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#if PLAN_TRIAL_SENTINEL
#include "PerfSentinelSettings.h"
#include "PerfSentinelTraceController.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "UnrealExtendedPerfSentinel.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogPlanTrial, Log, All);
#endif

class FPlanTrialModule final : public FDefaultGameModuleImpl
{
#if PLAN_TRIAL_DEVELOPMENT
public:
	virtual void StartupModule() override
	{
		if (GIsEditor || IsRunningCommandlet() || IsRunningDedicatedServer()
			|| !FParse::Param(FCommandLine::Get(), TEXT("PlanInventory"))) return;

		// Startup can precede GEngine. Probe only until the first standalone menu is fully ready.
		InstallTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(
			this, &FPlanTrialModule::InstallWhenReady), 0.1f);
	}

	virtual void ShutdownModule() override
	{
		if (InstallTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(InstallTicker);
		InstallTicker.Reset();
	}

private:
	bool InstallWhenReady(float)
	{
		if (!GEngine) return true;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::Game || !World || !World->HasBegunPlay()
				|| World->GetNetMode() != NM_Standalone || UGameplayStatics::GetCurrentLevelName(World, true) != TEXT("L_Menu")) continue;

			UGameInstance* Game = World->GetGameInstance();
			if (!Game || Game->GetWorld() != World || !Game->GetGameViewportClient() || !Game->GetFirstLocalPlayerController()) continue;
			const auto* Loading = Game->GetSubsystem<UEFLoadingScreenSubsystem>();
			if (Loading && (Loading->GetActiveLoadingTransition().TransitionId != 0
				|| Loading->IsLoadingScreenVisible() || Loading->HasLoadingScreenHolds())) continue;

			ExtendedInventoryTest::FBookmark Bookmark;
			ExtendedInventoryTest::FCaptureControl Control;
#if PLAN_TRIAL_SENTINEL
			if (FParse::Param(FCommandLine::Get(), TEXT("PlanInventoryCapture")))
			{
				Control = [Session = FString()](const FEDbgActionContext& Action, bool bStart) mutable
				{
					auto* Recorder = FUnrealExtendedPerfSentinelModule::GetTraceController();
					if (!Recorder || !EDbgScenario::IsIdentifier(Action.RunId)) return false;
					auto* Settings = GetMutableDefault<UPerfSentinelSettings>();
					if (Settings->SharedRunId != Action.RunId || Settings->ProcessRole != TEXT("standalone")) return false;
					// Keep metadata consistent with the destination, even when the game is reused manually.
					TGuardValue<FString> Directory(Settings->TraceOutputDirectory, FString(TEXT("PerfSentinel/")) + Action.RunId);
					TGuardValue<FString> Prefix(Settings->TraceFilePrefix, FString(TEXT("Trial")));
					TGuardValue<bool> AutoStop(Settings->bAutoStopCapture, false);
					if (!bStart)
					{
						return !Session.IsEmpty() && Recorder->IsCapturing()
							&& Recorder->GetCurrentSession().SessionId == Session && Recorder->StopCapture();
					}
					FString Scenario;
					if (!Recorder->IsIdle() || Action.Attempt != 1
						|| !FParse::Value(FCommandLine::Get(), TEXT("EDbgScenario="), Scenario)
						|| (Scenario != TEXT("InventoryHarbor") && Scenario != TEXT("InventoryMenu")
							&& Scenario != TEXT("InventorySameMap"))) return false;
					if (!Recorder->StartCapture(Scenario)) return false;
					Session = Recorder->GetCurrentSession().SessionId;
					return true;
				};
			}
			Bookmark = [](const FString& Label)
			{
				const FPerfSentinelTraceController* Capture = FUnrealExtendedPerfSentinelModule::GetTraceController();
				if (Capture && Capture->IsCapturing())
				{
					// Match PerfSentinel.Bookmark even in packages with console commands disabled.
					TRACE_BOOKMARK(TEXT("PerfSentinel: %s"), *Label);
				}
			};
#endif
			if (Loading && ExtendedInventoryTest::Install(Game, FName(TEXT("/Game/Maps/L_Harbor")), 1, MoveTemp(Bookmark), MoveTemp(Control)))
			{
				UE_LOG(LogPlanTrial, Display, TEXT("Inventory test bindings installed on L_Menu."));
			}
			else
			{
				UE_LOG(LogPlanTrial, Error, TEXT("Inventory bindings unavailable. Check Framework, Debug and the selected profile."));
				if (FParse::Param(FCommandLine::Get(), TEXT("EDbgQuit"))) FPlatformMisc::RequestExitWithStatus(false, 2);
			}
			return false;
		}
		return true;
	}

	FTSTicker::FDelegateHandle InstallTicker;
#endif
};

IMPLEMENT_PRIMARY_GAME_MODULE(FPlanTrialModule, PlanTrial, "PlanTrial");
