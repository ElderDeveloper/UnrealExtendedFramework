// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

// Example for a consuming project with both Framework and Debug enabled.
// Install explicitly in an offline test GameInstance. No plugin imports this header.
#if EXTENDED_DEBUG_ENABLED

#include "Containers/Ticker.h"
#include "EDbgPlaytest.h"
#include "EDbgSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Systems/Loading/Data/EFLoadingScreenSettings.h"
#include "Systems/Loading/EFLoadingScreenSubsystem.h"

namespace ExtendedInventoryTest
{
	using FBookmark = TFunction<void(const FString&)>;
	// Optional host-owned capture. Start at preparation and stop exactly that recording at cleanup.
	using FCaptureControl = TFunction<bool(const FEDbgActionContext&, bool)>;
	using FRequestAsset = TFunction<bool(int64)>;
	enum class EHoldCase { Timeout, Menu, Travel, Release, Pause };

	struct FAttempt
	{
		TWeakObjectPtr<UEFLoadingScreenSubsystem> Screen;
		FTSTicker::FDelegateHandle Ticker;
		FString Prefix;
		FBookmark Mark;
		FCaptureControl Capture;
		FRequestAsset RequestAsset;
		bool bCapturing = false;
		FName Harbor;
		int64 Id = 0;
		int32 Hold = 0;
		double StartingTime = 0;
		bool bArrived = false;
		bool bTravel = false;
		bool bReleaseEarly = false;
		TWeakObjectPtr<UWorld> PausedWorld;
		bool bDispatched = false;
		bool bHeldSample = false;
		bool bNamed = false;
		bool bTimedOut = false;
		bool bObserved = false;

		void Emit(const TCHAR* Name) const
		{
			if (Mark) Mark(Prefix + Name);
		}

		bool Begin(int32 Instance, const FEDbgActionContext& Context, EHoldCase Mode, UEDbgSubsystem* Debug)
		{
			auto* Loading = Screen.Get();
			if (!Loading || !Debug || !Loading->GetGameInstance()->GetGameViewportClient()
				|| Loading->HasLoadingScreenHolds() || Loading->IsLoadingScreenVisible() || Loading->GetActiveLoadingTransition().TransitionId) return false;
			bTravel = Mode == EHoldCase::Travel;
			bReleaseEarly = Mode == EHoldCase::Release;
			bDispatched = bHeldSample = bNamed = bTimedOut = bObserved = false;
			bArrived = false;
			Hold = Loading->RequestLoadingScreenHold(TEXT("InventorySync"));
			const FEFLoadingTransition Started = Loading->GetActiveLoadingTransition();
			Id = Started.TransitionId;
			StartingTime = Started.ReadinessStartedAtSeconds;
			if (Hold <= 0 || Id <= 0 || StartingTime <= 0 || !Loading->HasLoadingScreenHolds() || !Loading->IsLoadingScreenVisible()) return false;
			Prefix = FString::Printf(TEXT("I%d_A%d_T%lld_"), Instance, Context.Attempt, Id);
			Emit(TEXT("InventorySyncStart"));
			if (RequestAsset && !RequestAsset(Id)) return false;
			if (Mode == EHoldCase::Pause)
			{
				UWorld* World = Loading->GetGameInstance()->GetWorld();
				if (!World || UGameplayStatics::IsGamePaused(World) || !UGameplayStatics::SetGamePaused(World, true))
					return false;
				PausedWorld = World;
			}
			if (Mode == EHoldCase::Menu)
			{
				Debug->OpenMenu();
				const bool bUnaffected = Debug->IsMenuOpen() && Loading->HasLoadingScreenHolds() && Loading->IsLoadingScreenVisible();
				Debug->CloseMenu();
				if (!bUnaffected || !Loading->HasLoadingScreenHolds() || !Loading->IsLoadingScreenVisible()) return false;
			}
			return true;
		}

		bool Poll(const FEDbgAcknowledge& Ack)
		{
			auto* Loading = Screen.Get();
			FEFLoadingTransition Info;
			if (!Loading || !Loading->FindLoadingTransition(Id, Info)
				|| (PausedWorld.IsValid() && !UGameplayStatics::IsGamePaused(PausedWorld.Get())))
			{
				Ack(false);
				return false;
			}
			const double Now = FPlatformTime::Seconds();
			// Post-load listeners can be separated by several frames of synchronous work.
			// Check the Framework deadline against its own clock, not our listener's callback time.
			const double Start = Info.ReadinessStartedAtSeconds;
			const bool bMeasuring = Start > 0 && (!bTravel || (bDispatched && bArrived && Start > StartingTime));
			if (Info.Phase == EEFLoadingPhase::Finished)
			{
				bNamed = Info.Blockers.Contains(FString::Printf(TEXT("hold %d 'InventorySync'"), Hold));
				bTimedOut = Info.Result.IsTimedOut();
				bObserved = true;
				if (bTimedOut) Emit(TEXT("FrameworkTimeout"));
				Emit(TEXT("InventorySyncEnd"));
				Emit(bTravel ? TEXT("HarborScreenHidden") : TEXT("InventoryScreenHidden"));
				const double Elapsed = Info.FinishedAtSeconds - Start;
				Ack(!bReleaseEarly && bMeasuring && bHeldSample && Elapsed >= 1.0 && Elapsed < 2.0);
				return false;
			}
			if (bReleaseEarly && Now - StartingTime >= 0.4)
			{
				// A ready world must finish inside Release, before another poll can run.
				Loading->ReleaseLoadingScreenHold(Hold);
				const bool bClosed = !Loading->HasLoadingScreenHolds() && !Loading->IsLoadingScreenVisible()
					&& Loading->FindLoadingTransition(Id, Info) && Info.Phase == EEFLoadingPhase::Finished
					&& Info.Result.IsSuccess();
				Loading->ReleaseLoadingScreenHold(Hold);
				bObserved = true;
				Emit(TEXT("InventorySyncEnd"));
				if (bClosed) Emit(TEXT("InventoryScreenHidden"));
				Ack(bHeldSample && bClosed && Now - StartingTime < 1.0 && !Loading->GetActiveLoadingTransition().TransitionId);
				return false;
			}
			if (bTravel && !bDispatched && Now - StartingTime >= 0.4)
			{
				bDispatched = true;
				Emit(TEXT("HarborTravelStart"));
				UGameplayStatics::OpenLevel(Loading->GetGameInstance(), Harbor);
			}
			if (bMeasuring && Now - Start < 1.0)
			{
				if (!Loading->HasLoadingScreenHolds() || !Loading->IsLoadingScreenVisible())
				{
					Ack(false);
					return false;
				}
				bHeldSample = true;
			}
			return true;
		}

		void Detach()
		{
			if (Ticker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
			Ticker.Reset();
		}

		bool Cleanup()
		{
			Detach();
			bool bResumed = true;
			if (UWorld* World = PausedWorld.Get())
			{
				bResumed = UGameplayStatics::SetGamePaused(World, false) && !UGameplayStatics::IsGamePaused(World);
				PausedWorld.Reset();
			}
			auto* Loading = Screen.Get();
			if (!Loading) return false;
			if (Id && Loading->GetActiveLoadingTransition().TransitionId == Id) Loading->CancelLoadingTransition(Id);
			if (Hold) Loading->ReleaseLoadingScreenHold(Hold);
			Id = 0;
			Hold = 0;
			return bResumed;
		}
	};

	/** HarborPackage must point to the project's approved cooked L_Harbor map. */
	inline bool Install(UGameInstance* Game, FName HarborPackage, int32 Instance, FBookmark Mark = {},
		FCaptureControl Capture = {}, FRequestAsset RequestAsset = {})
	{
		if (!Game || !Game->GetWorld() || Game->GetWorld()->GetNetMode() != NM_Standalone || Instance < 1
			|| !HarborPackage.ToString().EndsWith(TEXT("/L_Harbor"))) return false;
		auto* Debug = Game->GetSubsystem<UEDbgSubsystem>();
		auto* Loading = Game->GetSubsystem<UEFLoadingScreenSubsystem>();
		if (!Debug || !Loading || !Debug->GetPlaytest() || Debug->GetPlaytest()->IsConfigured()) return false;

		const auto Attempt = MakeShared<FAttempt>();
		Attempt->Screen = Loading;
		Attempt->Harbor = HarborPackage;
		Attempt->Mark = MoveTemp(Mark);
		Attempt->Capture = MoveTemp(Capture);
		Attempt->RequestAsset = MoveTemp(RequestAsset);
		FEDbgTestBindings Bindings;
		Bindings.Map = TEXT("L_Menu");
		Bindings.Profile = TEXT("InventoryTemporary");
		Bindings.ArrivalMaps.Add(TEXT("L_Harbor"));
		Bindings.Prepare = [Attempt](const FEDbgActionContext& Context)
		{
			const auto* Settings = GetDefault<UEFLoadingScreenSettings>();
			const auto* Screen = Attempt->Screen.Get();
			const bool bReady = Screen && !Screen->HasLoadingScreenHolds() && !Screen->IsLoadingScreenVisible()
				&& Settings->WorldReadinessMaxWaitTime == 1.f && Settings->WorldReadinessPollInterval == .1f
				&& Settings->HideDelayAfterWorldReady == 0.f;
			if (!bReady || !Attempt->Capture) return bReady;
			Attempt->bCapturing = Attempt->Capture(Context, true);
			return Attempt->bCapturing;
		};
		Bindings.Cleanup = [Attempt](const FEDbgActionContext& Context)
		{
			const bool bCleaned = Attempt->Cleanup();
			if (!Attempt->bCapturing) return bCleaned;
			Attempt->bCapturing = false;
			return Attempt->Capture(Context, false) && bCleaned;
		};
		Bindings.OnArrival = [Attempt](UWorld*, const FEDbgActionContext&)
		{
			Attempt->bArrived = true;
			Attempt->Emit(TEXT("HarborMapLoaded"));
		};
		auto Add = [&](const TCHAR* Name, EHoldCase Mode)
		{
			Bindings.Actions.Add(Name, [Attempt, Instance, Mode, Weak = TWeakObjectPtr<UEDbgSubsystem>(Debug)]
				(const FEDbgActionContext& Context, FEDbgAcknowledge Ack) -> FEDbgDetach
			{
				if (!Attempt->Begin(Instance, Context, Mode, Weak.Get()))
				{
					Ack(false);
					return {};
				}
				Attempt->Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
					[Attempt, Ack](float) { return Attempt->Poll(Ack); }));
				return [Attempt]() { Attempt->Detach(); };
			});
		};
		Add(TEXT("HoldInventory"), EHoldCase::Timeout);
		Add(TEXT("TravelWithInventory"), EHoldCase::Travel);
		Add(TEXT("CheckMenuIsolation"), EHoldCase::Menu);
		Add(TEXT("ReleaseInventory"), EHoldCase::Release);
		Add(TEXT("PauseWithInventory"), EHoldCase::Pause);
		auto Probe = [&](const TCHAR* Name, TFunction<bool(const FAttempt&)> Read)
		{
			Bindings.Probes.Add(Name, FEDbgProbe{EEDbgObservationType::Boolean, [Attempt, Read](int32) -> TOptional<FEDbgValue>
			{
				if (!Attempt->Screen.IsValid() || !Attempt->bObserved) return {};
				return FEDbgValue::Boolean(Read(*Attempt));
			}});
		};
		Probe(TEXT("Loading.Visible"), [](const FAttempt& A) { return A.Screen->IsLoadingScreenVisible(); });
		Probe(TEXT("Loading.Held"), [](const FAttempt& A) { return A.Screen->HasLoadingScreenHolds(); });
		Probe(TEXT("Loading.TimedOut"), [](const FAttempt& A) { return A.bTimedOut; });
		Probe(TEXT("Loading.NamedBlocker"), [](const FAttempt& A) { return A.bNamed; });
		return Debug->GetPlaytest()->Configure(Game, MoveTemp(Bindings));
	}
}
#endif
