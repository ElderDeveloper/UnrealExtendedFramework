// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBTypes.h"
#include "Engine/DataAsset.h"
#include "Settings/EFDeveloperSettings.h"
#include "EFBSettings.generated.h"

/** Optional data asset holding default Remote Config key/value pairs (§8.7, §13). */
UCLASS(BlueprintType)
class EXTENDEDFIREBASESHARED_API UEFBRemoteConfigDefaults : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Remote Config")
	TMap<FString, FString> Values;
};

/**
 * Project Settings > Extended Framework > Extended Firebase (§6.3, §10.5, §15.2).
 *
 * No field holds a secret: service-account keys, GA4 API secrets and App Check debug tokens
 * come from the credential store, environment or command line (§2.3 rule 5).
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Extended Firebase"))
class EXTENDEDFIREBASESHARED_API UEFBSettings : public UEFDeveloperSettings
{
	GENERATED_BODY()

public:
	UEFBSettings();

	static const UEFBSettings* Get() { return GetDefault<UEFBSettings>(); }

	/** Resolves the active environment name for this build (honouring -FirebaseEnvironment in dev builds, §15.2). */
	FString ResolveEnvironmentName() const;

	/** Resolves the app options for the active environment (or empty if unconfigured). */
	FEFBAppOptions ResolveAppOptions(FString* OutEnvironmentName = nullptr) const;

	/** True when emulator routing is active (only possible when EFB_ALLOW_DEV_FEATURES=1, §10.5). */
	bool IsEmulatorModeActive() const;

	// ─── App & Environments (§10.5, §15.2) ─────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "App")
	bool bAutoInitialize = true;

	/** Named Firebase project environments (e.g. Dev, Prod). */
	UPROPERTY(config, EditAnywhere, Category = "App")
	TMap<FString, FEFBAppOptions> Environments;

	UPROPERTY(config, EditAnywhere, Category = "App")
	FString ShippingEnvironment = TEXT("Prod");

	UPROPERTY(config, EditAnywhere, Category = "App")
	FString DevelopmentEnvironment = TEXT("Dev");

	/** Read google-services.json / GoogleService-Info.plist on mobile instead of ini options. */
	UPROPERTY(config, EditAnywhere, Category = "App")
	bool bUseNativeConfigOnMobile = true;

	UPROPERTY(config, EditAnywhere, Category = "App", meta = (ClampMin = "1", ClampMax = "512"))
	int32 MaxCallsWhileStarting = 64;

	/** BCP-47 language code for Auth emails and Remote Config; empty uses the game's active culture. */
	UPROPERTY(config, EditAnywhere, Category = "App")
	FString LanguageCode;

	// ─── Requests & Resilience (§10.5, §11.10) ─────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Requests", meta = (ClampMin = "1", ClampMax = "128"))
	int32 MaxConcurrentRequests = 32;

	UPROPERTY(config, EditAnywhere, Category = "Requests", meta = (ClampMin = "1.0", Units = "Seconds"))
	float DefaultTimeoutSeconds = 30.f;

	UPROPERTY(config, EditAnywhere, Category = "Requests", meta = (ClampMin = "0", ClampMax = "10"))
	int32 MaxRetries = 3;

	UPROPERTY(config, EditAnywhere, Category = "Requests|Circuit Breaker", meta = (ClampMin = "1"))
	int32 CircuitBreakerFailures = 5;

	UPROPERTY(config, EditAnywhere, Category = "Requests|Circuit Breaker", meta = (ClampMin = "1.0", Units = "Seconds"))
	float CircuitBreakerSeconds = 30.f;

	// ─── Auth (§8.2, §10.5, §11.5) ─────────────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Auth")
	bool bAutoLoginOnStart = false;

	UPROPERTY(config, EditAnywhere, Category = "Auth")
	bool bAutoRefreshIdToken = true;

	UPROPERTY(config, EditAnywhere, Category = "Auth", meta = (ClampMin = "30.0", Units = "Seconds"))
	float IdTokenRefreshMarginSeconds = 300.f;

	UPROPERTY(config, EditAnywhere, Category = "Auth")
	bool bPersistRestSession = true;

	UPROPERTY(config, EditAnywhere, Category = "Auth")
	bool bSeparateUserPerPIEClient = true;

	UPROPERTY(config, EditAnywhere, Category = "Auth", meta = (ClampMin = "1.0", Units = "Seconds"))
	float CredentialProviderTimeoutSeconds = 30.f;

	UPROPERTY(config, EditAnywhere, Category = "Auth", meta = (ClampMin = "0.0", Units = "Seconds"))
	float SignOutWriteWaitSeconds = 5.f;

	UPROPERTY(config, EditAnywhere, Category = "Auth")
	bool bClearFirestoreCacheOnSignOut = false;

	// ─── Firestore (§8.3, §10.5) ───────────────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Firestore")
	bool bEnableOfflinePersistence = true;

	UPROPERTY(config, EditAnywhere, Category = "Firestore", meta = (ClampMin = "1048576"))
	int64 CacheSizeBytes = 104857600; // 100 MiB

	UPROPERTY(config, EditAnywhere, Category = "Firestore")
	FString DatabaseId = TEXT("(default)");

	// ─── Realtime Database (§8.4, §10.5) ───────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Database")
	bool bEnableDatabasePersistence = false;

	UPROPERTY(config, EditAnywhere, Category = "Database", meta = (ClampMin = "1", ClampMax = "14"))
	int32 MaxRestListenersPerHost = 8;

	UPROPERTY(config, EditAnywhere, Category = "Database", meta = (ClampMin = "10.0", Units = "Seconds"))
	float StreamKeepAliveTimeoutSeconds = 90.f;

	// ─── Cloud Storage (§8.5, §10.5) ───────────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Storage", meta = (ClampMin = "1.0", Units = "Seconds"))
	float UploadMaxRetrySeconds = 600.f;

	UPROPERTY(config, EditAnywhere, Category = "Storage", meta = (ClampMin = "1.0", Units = "Seconds"))
	float DownloadMaxRetrySeconds = 600.f;

	UPROPERTY(config, EditAnywhere, Category = "Storage", meta = (ClampMin = "1.0", Units = "Seconds"))
	float OperationMaxRetrySeconds = 120.f;

	UPROPERTY(config, EditAnywhere, Category = "Storage", meta = (ClampMin = "1024"))
	int64 DefaultDownloadMaxBytes = 16 * 1024 * 1024; // 16 MiB

	UPROPERTY(config, EditAnywhere, Category = "Storage", meta = (ClampMin = "1024"))
	int64 MaxRestTransferBytes = 64 * 1024 * 1024; // 64 MiB

	// ─── Cloud Functions (§8.6, §10.5) ─────────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Functions")
	FString DefaultRegion = TEXT("us-central1");

	UPROPERTY(config, EditAnywhere, Category = "Functions", meta = (ClampMin = "1.0", Units = "Seconds"))
	float FunctionsTimeoutSeconds = 70.f;

	// ─── Remote Config (§8.7, §10.5) ───────────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Remote Config", meta = (ClampMin = "0.0", Units = "Seconds"))
	float MinimumFetchIntervalSeconds = 43200.f; // 12 hours

	UPROPERTY(config, EditAnywhere, Category = "Remote Config", meta = (ClampMin = "1.0", Units = "Seconds"))
	float FetchTimeoutSeconds = 60.f;

	UPROPERTY(config, EditAnywhere, Category = "Remote Config")
	TSoftObjectPtr<UEFBRemoteConfigDefaults> DefaultValuesAsset;

	// ─── App Check (§8.8, §10.5) ───────────────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "App Check")
	bool bEnableAppCheck = false;

	UPROPERTY(config, EditAnywhere, Category = "App Check")
	bool bAutoRefreshAppCheckToken = true;

	UPROPERTY(config, EditAnywhere, Category = "App Check")
	bool bUseDebugProviderInDevelopment = true;

	/** Use DeviceCheck for an iOS app registered for it. The default provider is App Attest. Set before startup. */
	UPROPERTY(config, EditAnywhere, Category = "App Check", meta = (EditCondition = "bEnableAppCheck"))
	bool bUseDeviceCheckOnIOS = false;

	// ─── Analytics (§8.9, §10.5) ───────────────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Analytics")
	bool bSendAnalyticsEvents = false;

	UPROPERTY(config, EditAnywhere, Category = "Analytics")
	FString Ga4MeasurementId;

	/** Project-owned proxy endpoint (e.g. Cloud Function) that adds the GA4 API secret server-side. */
	UPROPERTY(config, EditAnywhere, Category = "Analytics")
	FString Ga4ProxyUrl;

	UPROPERTY(config, EditAnywhere, Category = "Analytics")
	bool bGa4UseEuEndpoint = false;

	UPROPERTY(config, EditAnywhere, Category = "Analytics")
	bool bGa4ValidateInDevelopment = false;

	UPROPERTY(config, EditAnywhere, Category = "Analytics", meta = (ClampMin = "1"))
	int32 AnalyticsMaxHeldEvents = 1000;

	/** Android: opt in to Advertising ID collection (off by default for Play Data Safety / Families, §5.7). */
	UPROPERTY(config, EditAnywhere, Category = "Analytics|Mobile")
	bool bEnableAdvertisingIdCollection = false;

	/** iOS: opt in to IDFV collection (§5.8). */
	UPROPERTY(config, EditAnywhere, Category = "Analytics|Mobile")
	bool bEnableIdfvCollection = true;

	// ─── Messaging (§5.7, §8.10) ───────────────────────────────────────────────

	/** Android default notification icon drawable resource name (e.g. "@drawable/ic_stat_notification"). */
	UPROPERTY(config, EditAnywhere, Category = "Messaging|Mobile")
	FString AndroidDefaultNotificationIcon;

	/** Android default notification accent color resource name (e.g. "@color/notification_accent"). */
	UPROPERTY(config, EditAnywhere, Category = "Messaging|Mobile")
	FString AndroidDefaultNotificationColor;

	/** Android default notification channel ID for FCM messages. */
	UPROPERTY(config, EditAnywhere, Category = "Messaging|Mobile")
	FString AndroidDefaultNotificationChannelId;

	// ─── Platform Layer (§10.1, §10.5) ─────────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	bool bEnablePlatformProvider = false;

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	bool bEnableCloudStorageFeature = false;

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	bool bEnableStatsFeature = false;

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	bool bEnableLeaderboardsFeature = false;

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	bool bEnableAchievementsFeature = false;

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	bool bEnablePresenceFeature = false;

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	FString CloudFilesRoot = TEXT("cloudFiles");

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	FString PresenceRoot = TEXT("presence");

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	FString StatsCollection = TEXT("stats");

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	FString LeaderboardsCollection = TEXT("leaderboards");

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	FString AchievementsCollection = TEXT("achievements");

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	TMap<FString, FEFBLeaderboardBoardConfig> LeaderboardBoards;

	/** Default write path for leaderboards (D11: Callable by default). */
	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	EEFBLeaderboardWritePath LeaderboardWritePath = EEFBLeaderboardWritePath::Callable;

	/** Default write path for stats and achievements (D11: Direct by default). */
	UPROPERTY(config, EditAnywhere, Category = "Platform Layer")
	EEFBLeaderboardWritePath StatsWritePath = EEFBLeaderboardWritePath::Direct;

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer", meta = (ClampMin = "5.0", Units = "Seconds"))
	float PresenceHeartbeatSeconds = 60.f;

	UPROPERTY(config, EditAnywhere, Category = "Platform Layer", meta = (ClampMin = "1.0", Units = "Seconds"))
	float PlatformCallTimeoutSeconds = 30.f;

	// ─── Emulators (development builds only, §7, §10.5) ────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Emulators")
	bool bUseEmulators = false;

	UPROPERTY(config, EditAnywhere, Category = "Emulators")
	FString EmulatorHost = TEXT("127.0.0.1");

	UPROPERTY(config, EditAnywhere, Category = "Emulators")
	int32 AuthEmulatorPort = 9099;

	UPROPERTY(config, EditAnywhere, Category = "Emulators")
	int32 FirestoreEmulatorPort = 8080;

	UPROPERTY(config, EditAnywhere, Category = "Emulators")
	int32 DatabaseEmulatorPort = 9000;

	UPROPERTY(config, EditAnywhere, Category = "Emulators")
	int32 StorageEmulatorPort = 9199;

	UPROPERTY(config, EditAnywhere, Category = "Emulators")
	int32 FunctionsEmulatorPort = 5001;

	// ─── Messages (§10.2, §10.5) ───────────────────────────────────────────────

	UPROPERTY(config, EditAnywhere, Category = "Messages")
	bool bBroadcastMessages = true;
};
