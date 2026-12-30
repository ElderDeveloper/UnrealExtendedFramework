// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBAuthorizers.h"
#include "EFBEmulator.h"
#include "EFBRestClient.h"
#include "EFBTypes.h"
#include "Status/EFServiceStatus.h"
#include "EFBAppSubsystem.generated.h"

/**
 * Root client Firebase subsystem owning the active environment, back-end selection, shared REST client,
 * server clock, lifecycle/resume handling, Extended.Status reporting, and runtime Doctor (§8.1, §11.4, §11.9).
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBAppSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE(FOnLifecycleResume);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnSignOutCleanup, bool /*bClearCache*/);

	static UEFBAppSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Initializes (or re-initializes after NotConfigured/Error) with default settings or explicit options (§8.1, §11.4). */
	void InitializeApp(const FEFBAppOptions* OptionsOverride = nullptr);

	/** Runs Callback on next tick once Ready, or with the startup error if initialization fails (§11.4). */
	void WhenReady(TFunction<void(const FEFBError& Error)> Callback);

	/** Convenience for services: queues Call while Starting (up to MaxCallsWhileStarting), else invokes immediately or fails. */
	bool EnsureReadyOrQueue(EEFBService Service, TFunction<void()> RunWhenReady, TFunction<void(const FEFBError&)> OnError);

	UFUNCTION(BlueprintPure, Category = "Firebase|App")
	EEFServiceState GetState() const { return State; }

	UFUNCTION(BlueprintPure, Category = "Firebase|App")
	bool IsReady() const { return State == EEFServiceState::Ready || State == EEFServiceState::Degraded; }

	UFUNCTION(BlueprintPure, Category = "Firebase|App")
	EEFBActiveBackend GetActiveBackend() const { return ActiveBackend; }

	UFUNCTION(BlueprintPure, Category = "Firebase|App")
	FString GetEnvironmentName() const { return EnvironmentName; }

	UFUNCTION(BlueprintPure, Category = "Firebase|App")
	FString GetAppName() const { return AppName; }

	UFUNCTION(BlueprintPure, Category = "Firebase|App")
	FEFBAppOptions GetActiveOptions() const { return ActiveOptions; }

	UFUNCTION(BlueprintPure, Category = "Firebase|App")
	bool IsEmulatorActive() const { return EmulatorConfig.bEnabled; }

	/** BCP-47 language code from UEFBSettings::LanguageCode or current game culture (§8.2, §8.7). */
	UFUNCTION(BlueprintPure, Category = "Firebase|App")
	FString GetEffectiveLanguageCode() const;

	TSharedRef<IEFBClock> GetClock() const { return Clock.ToSharedRef(); }
	TSharedRef<FEFBServerClock> GetServerClock() const { return ServerClock.ToSharedRef(); }
	TSharedRef<FEFBRestClient> GetRestClient() const { return RestClient.ToSharedRef(); }
	const FEFBEmulatorConfig& GetEmulatorConfig() const { return EmulatorConfig; }
	const FEFBError& GetInitError() const { return InitError; }

	/** Builds the runtime diagnostic report printed by Extended.Firebase.Doctor (§8.1, §13). */
	FString BuildRuntimeDoctorReport() const;

	/** Optional Editor-registered hook appended to Extended.Firebase.Doctor output in Editor builds (§13). */
	static void SetEditorDoctorReportProvider(TFunction<FString()> Provider);

	/** Executes §11.5 safe sign-out cleanup across services before Auth drops the user session. */
	void NotifyBeforeSignOut(bool bClearFirestoreCache);

	/** Sets the default REST authorizer (wired by UEFBAuthSubsystem & UEFBAppCheckSubsystem). */
	void ConfigureRestAuthorizer(TSharedPtr<IEFBRequestAuthorizer> Authorizer);

	/** Registers/unregisters active listener count for Extended.Status. */
	void AdjustActiveListenerCount(int32 Delta) { ActiveListenerCount = FMath::Max(0, ActiveListenerCount + Delta); }
	int32 GetActiveListenerCount() const { return ActiveListenerCount; }

	/** Test helper: injects deterministic clock & options and initializes immediately. */
	void ConfigureForTesting(const FEFBAppOptions& InOptions, TSharedPtr<IEFBClock> InClock = nullptr, EEFBActiveBackend InBackend = EEFBActiveBackend::Rest, const FEFBEmulatorConfig& InEmulator = FEFBEmulatorConfig());

	/** Test helper: forces state transitions (e.g. Starting to test call queueing). */
	void SetStateForTesting(EEFServiceState NewState, const FEFBError& Error = FEFBError::Ok());

	/** Includes explicit initialization after a game starts with no configured app. */
	FSimpleMulticastDelegate OnAppReady;

	/** Invoked when returning from OS background or after a > 60s tick/UTC clock gap (§11.9, §11.12). */
	FOnLifecycleResume OnClockGapOrResume;

	/** Invoked when the application enters OS background so services can flush/persist state (§11.9). */
	FOnLifecycleResume OnWillEnterBackground;

	/** Invoked by UEFBAuthSubsystem during §11.5 sign-out cleanup so listeners & pending REST ops end first. */
	FOnSignOutCleanup OnBeforeSignOut;

	/** Invoked after listeners and old in-flight REST ops stop, while the outgoing user's token is still active (best-effort presence offline write). */
	FOnLifecycleResume OnSignOutFinalize;

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::App; }

private:
	void SetState(EEFServiceState NewState);
	void ResolveAppName();
	EEFBActiveBackend ChooseBackend(FString& OutReason) const;
	void FlushStartingQueue(const FEFBError& ResultError);
	bool TickClockGapWatchdog(float DeltaTime);
	void HandleApplicationEnteredForeground();
	void HandleApplicationWillEnterBackground();
	FEFServiceStatus BuildStatus() const;

	EEFServiceState State = EEFServiceState::NotConfigured;
	EEFBActiveBackend ActiveBackend = EEFBActiveBackend::None;
	FString BackendSelectionReason;
	FString EnvironmentName;
	FString AppName = TEXT("[DEFAULT]");
	FEFBAppOptions ActiveOptions;
	FEFBEmulatorConfig EmulatorConfig;
	FEFBError InitError;

	TSharedPtr<IEFBClock> Clock;
	TSharedPtr<FEFBServerClock> ServerClock;
	TSharedPtr<FEFBRestClient> RestClient;

	struct FStartingWaiter
	{
		TFunction<void(const FEFBError&)> Callback;
	};
	TArray<FStartingWaiter> StartingWaiters;

	FTSTicker::FDelegateHandle WatchdogTickerHandle;
	FDelegateHandle ForegroundDelegateHandle;
	FDelegateHandle BackgroundDelegateHandle;
	double LastTickMonotonic = 0.0;
	FDateTime LastTickUtc;
	int32 StatusHandle = 0;
	int32 ActiveListenerCount = 0;
	TSet<EEFBService> OpenCircuitBreakers;
	FString LastErrorCode;
};
