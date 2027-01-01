// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

#if PLAN_TRIAL_DEVELOPMENT
#include "Assets/EFAssetLoadSubsystem.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "ExtendedInventoryTest.h"
#include "HAL/PlatformMisc.h"
#include "Kismet/GameplayStatics.h"
#include "NativeGameplayTags.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#if PLAN_TRIAL_SENTINEL
#include "PerfSentinelSettings.h"
#include "PerfSentinelTraceController.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "UnrealExtendedPerfSentinel.h"
#endif

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlanTrialEnemyKilled, "Game.Combat.EnemyKilled");
DEFINE_LOG_CATEGORY_STATIC(LogPlanTrial, Log, All);
#elif UE_BUILD_SHIPPING
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "HAL/IConsoleManager.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFMessageSubsystem.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlanTrialProof, "Game.PlanTrial.ShippingProof");

static bool VerifyShippingMessage(UWorld* World)
{
	if (IConsoleManager::Get().FindConsoleVariable(TEXT("Extended.Messages.Log")) ||
		FModuleManager::Get().IsModuleLoaded(TEXT("ExtendedFoundationEditor")) ||
		FModuleManager::Get().IsModuleLoaded(TEXT("ExtendedFoundationNodes"))) return false;
	auto* Bus = UEFMessageSubsystem::Get(World);
	const FGameplayTag Tag = TAG_PlanTrialProof.GetTag();
	if (!Bus || !EFMessages::RegisterSignal(Tag.GetTagName(), TEXT("PlanTrial"))) return false;
	int32 Hits = 0;
	auto Listener = Bus->RegisterListener(Tag, [&Hits](FGameplayTag, const FInstancedStruct&) { ++Hits; });
	const auto Result = Bus->PublishFrom(World, Tag, FInstancedStruct());
	Listener.Unregister();
	EFMessages::UnregisterOwner(TEXT("PlanTrial"));
	return Result == EEFMessageResult::Sent && Hits == 1;
}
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
							&& Scenario != TEXT("InventorySameMap") && Scenario != TEXT("InventoryHoldLifecycle"))) return false;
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
			ExtendedInventoryTest::FRequestAsset RequestAsset;
			if (FParse::Param(FCommandLine::Get(), TEXT("EDbgAssetTrace")))
			{
				// A real engine texture, often already resident. Exercise request ownership, not disk throughput.
				RequestAsset = [Weak = TWeakObjectPtr<UGameInstance>(Game)](int64 Transition)
				{
					auto* Assets = Weak.IsValid() ? Weak->GetSubsystem<UEFAssetLoadSubsystem>() : nullptr;
					if (!Assets) return false;
					FEFAssetItem Item;
					Item.Path = FSoftObjectPath(TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
					Item.ExpectedClass = UTexture::StaticClass();
					FEFAssetRequestOptions Options;
					Options.Group = TEXT("PlanInventory");
					Options.Scope = EEFAssetLoadScope::GameInstance;
					Options.TransitionId = Transition;
					return Assets->RequestAssets(Weak.Get(), {Item}, Options,
						[Service = TWeakObjectPtr<UEFAssetLoadSubsystem>(Assets)](const FEFAssetBatchResult& Batch)
						{
							if (Service.IsValid() && Batch.Lease.IsValid()) Service->ReleaseLease(Batch.Lease);
						}).IsValid();
				};
			}
			if (Loading && ExtendedInventoryTest::Install(Game, FName(TEXT("/Game/Maps/L_Harbor")), 1,
				MoveTemp(Bookmark), MoveTemp(Control), MoveTemp(RequestAsset)))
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
#elif UE_BUILD_SHIPPING
public:
	// Disposable PlanTrial host only. Shipping excludes the Debug adapter and cannot use its quit option.
	virtual void StartupModule() override
	{
		FString Token;
		FGuid Run;
		if (!FParse::Value(FCommandLine::Get(), TEXT("PlanTrialShippingCheck="), Token)
			|| !FGuid::ParseExact(Token, EGuidFormats::Digits, Run) || !Run.IsValid()) return;
		CheckTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Run, Start = FPlatformTime::Seconds(), ReadyAt = 0.0](float) mutable
			{
				const double Now = FPlatformTime::Seconds();
				if (Now - Start > 45.0)
				{
					FPlatformMisc::RequestExit(false);
					return false;
				}
				UGameViewportClient* Client = GEngine ? GEngine->GameViewport.Get() : nullptr;
				UWorld* World = Client ? Client->GetWorld() : nullptr;
				const FIntPoint Size = Client && Client->Viewport ? Client->Viewport->GetSizeXY() : FIntPoint::ZeroValue;
				if (!World || !World->HasBegunPlay() || World->GetNetMode() != NM_Standalone
					|| !World->GetGameInstance() || !World->GetGameInstance()->GetFirstLocalPlayerController()
					|| World->GetMapName() != TEXT("Entry") || Size.X <= 0 || Size.Y <= 0)
				{
					ReadyAt = 0.0;
					return true;
				}
				if (ReadyAt == 0.0) ReadyAt = Now;
				if (Now - ReadyAt < 3.0) return true;
				const FString Name = FString::Printf(TEXT("PlanTrialShipping-%s.txt"), *Run.ToString(EGuidFormats::DigitsWithHyphensLower));
				if (!VerifyShippingMessage(World))
				{
					FPlatformMisc::RequestExit(false);
					return false;
				}
				const FString Proof = FString::Printf(TEXT("Shipping Entry %d %d Messages=1"), Size.X, Size.Y);
				FFileHelper::SaveStringToFile(Proof, *FPaths::Combine(FPaths::ProjectSavedDir(), Name),
					FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
				FPlatformMisc::RequestExit(false);
				return false;
			}), 0.1f);
	}

	virtual void ShutdownModule() override
	{
		if (CheckTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(CheckTicker);
	}

private:
	FTSTicker::FDelegateHandle CheckTicker;
#endif
};

IMPLEMENT_PRIMARY_GAME_MODULE(FPlanTrialModule, PlanTrial, "PlanTrial");
