// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Analytics/EFAnalyticsTypes.h"
#include "Containers/Ticker.h"
#include "EFBRestClient.h"
#include "EFBTypes.h"

struct FEFBGa4Config
{
	FString ProjectId;
	FString AppName;
	FString MeasurementId;
	FString ProxyUrl;
	bool bUseEuEndpoint = false;
	bool bValidateInDev = false;
	int32 MaxHeldEvents = 1000;
	FString LanguageCode;
};

/**
 * GA4 Measurement Protocol v2 client for desktop and Linux web data streams (§8.9, D25).
 *
 * Responsibilities:
 *  - Persistent per-install client_id in Saved/ExtendedFirebase/
 *  - Server-clock corrected timestamp_micros and 72-hour stale event drop + count
 *  - GA4 name/parameter/user-property sanitization, reserved-name ef_ prefixing + original_name
 *  - Global attributes (project, build, configuration, platform, engine) lifted to user_properties
 *  - 25-event and <130 KB request splitting
 *  - Outbox holding up to MaxHeldEvents with 5s..300s backoff, disk persistence on shutdown,
 *    and complete wipe on DiscardPending() (consent Denied)
 *  - Dev-only direct API secret resolution (env/CLI/credential store; never ini)
 */
class EXTENDEDFIREBASE_API FEFBGa4MeasurementClient : public TSharedFromThis<FEFBGa4MeasurementClient>
{
public:
	FEFBGa4MeasurementClient(
		const FEFBGa4Config& InConfig,
		TSharedRef<FEFBRestClient> InRestClient,
		TSharedRef<FEFBServerClock> InServerClock);
	~FEFBGa4MeasurementClient();

	/** Resolves a dev-only GA4 Measurement Protocol API secret (env/CLI/credential store, never ini, §8.9). */
	static bool ResolveDevApiSecret(const FString& ProjectId, FString& OutSecret, FString& OutSource);

	// Public sanitization helpers (tested directly by offline suite)
	static FString SanitizeGa4Identifier(const FString& RawName, int32 MaxLen);
	static FString SanitizeEventName(const FString& RawName, bool& bOutWasReserved);
	static FString SanitizeParamName(const FString& RawName);
	static FString SanitizeUserPropertyName(const FString& RawName);
	static bool IsReservedEventName(const FString& Name);
	static bool IsReservedParamName(const FString& Name);
	static bool IsReservedUserPropertyName(const FString& Name);

	void SetConsentFlags(bool bInUserIdAllowed, bool bInAdUserDataGranted, bool bInAdPersonalizationGranted);
	void SetSessionStartUtc(const FDateTime& InSessionStartUtc);
	void SetUserProperty(const FString& Key, const FString& Value);
	void ResetClientIdentity();

	/** Enqueues events for delivery (filters >72h stale events, splits into <=25-event batches). */
	void EnqueueEvents(const TArray<FEFAnalyticsEvent>& Events);

	/** Flushes pending events now; if bShuttingDown, persists remaining events to Saved/. */
	void Flush(bool bShuttingDown);

	/** Consent Denied: cancels in-flight HTTP, drops held memory queue, deletes Saved/ outbox file. */
	void DiscardPending();

	/** True when either ProxyUrl is configured OR dev direct mode has MeasurementId + API secret. */
	bool HasDestination() const;

	FString GetClientId() const { return ClientId; }
	int32 GetHeldEventCount() const { return HeldEvents.Num(); }
	int32 GetDroppedStaleCount() const { return DroppedStaleCount; }
	FString DescribeStatus() const;

	/** Test helper: injects a dev-only direct secret without touching process env vars. */
	void SetDevSecretOverrideForTesting(const FString& InSecret) { DevApiSecretOverride = InSecret; }

private:
	void LoadOrCreateClientId();
	FString GetClientIdFilePath() const;
	FString GetOutboxFilePath() const;
	void LoadPersistedOutbox();
	void PersistOutbox() const;
	void DeletePersistedOutbox() const;

	void PumpOutbox();
	void ScheduleBackoffRetry();
	void CancelBackoffTimer();
	FString BuildPayloadJson(const TArray<FEFAnalyticsEvent>& Batch, int32& OutIncludedCount);
	FString ResolveTargetUrl(bool& bOutIsDebugEndpoint) const;

	FEFBGa4Config Config;
	TSharedRef<FEFBRestClient> RestClient;
	TSharedRef<FEFBServerClock> ServerClock;

	FString ClientId;
	FString DevApiSecretOverride;
	FDateTime SessionStartUtc;
	TMap<FString, int64> SessionStartCache;
	bool bWindowFocused = true;
	double FocusStartMonotonic = -1.0;
	double AccumulatedFocusedSeconds = 0.0;
	FDelegateHandle WillDeactivateHandle;
	FDelegateHandle HasReactivatedHandle;

	bool bUserIdAllowed = false;
	bool bAdUserDataGranted = false;
	bool bAdPersonalizationGranted = false;
	TMap<FString, FString> CustomUserProperties;

	TArray<FEFAnalyticsEvent> HeldEvents;
	int32 InFlightCount = 0;
	bool bOutboxOnDisk = false;
	FEFBRestRequestHandle ActiveRequest;
	FTSTicker::FDelegateHandle RetryTickerHandle;
	int32 ConsecutiveFailures = 0;
	int32 DroppedStaleCount = 0;
	FString LastErrorCode;
};
