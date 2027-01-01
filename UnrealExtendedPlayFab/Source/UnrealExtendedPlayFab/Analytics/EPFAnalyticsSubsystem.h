// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Shared/EPFSubsystem.h"
#include "EPFAnalyticsSubsystem.generated.h"

struct FWorldContext;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEPFEventLogged, const FEPFResult&, Result);

/** One event for UEPFAnalyticsSubsystem::WriteEvents. */
struct FEPFTelemetryEventData
{
	/** Letters, digits and underscores, at most 64 characters: what PlayFab accepts as an event name. */
	FString EventName;

	/** Written as the payload's "properties" object. */
	TMap<FString, FString> Properties;

	/** When the event happened, in UTC. Left at its default, the time of the write is used. */
	FDateTime TimestampUtc;

	/** Extra top-level payload fields beside schema_version and event_source, e.g. session_id. */
	TMap<FString, FString> PayloadFields;

	/** Stable source event identity, reused across transport and outbox retries. */
	FString OriginalId;
};

/**
 * Logs PlayFab analytics as telemetry events.
 * All events share one namespace and one payload envelope so gameplay and
 * lifecycle telemetry can be queried the same way in PlayFab.
 */
UCLASS()
class UNREALEXTENDEDPLAYFAB_API UEPFAnalyticsSubsystem : public UEPFSubsystem
{
	GENERATED_BODY()

public:

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ── Telemetry Actions ─────────────────────────────────────────────────────

	/** Log a single telemetry event */
	UFUNCTION(BlueprintCallable, Category = "PlayFab|Analytics")
	void LogEvent(const FString& EventName, const TMap<FString, FString>& Body);

	/** Log a telemetry event with no custom body */
	UFUNCTION(BlueprintCallable, Category = "PlayFab|Analytics")
	void LogSimpleEvent(const FString& EventName);

	/** Log a batch of telemetry events */
	UFUNCTION(BlueprintCallable, Category = "PlayFab|Analytics")
	void LogEvents(const TArray<FEPFAnalyticsEvent>& Events);

	/** Log a telemetry event tagged with a character id */
	UFUNCTION(BlueprintCallable, Category = "PlayFab|Analytics")
	void LogCharacterEvent(const FString& CharacterId, const FString& EventName, const TMap<FString, FString>& Body);

	/** Log a telemetry event tagged as title scope */
	UFUNCTION(BlueprintCallable, Category = "PlayFab|Analytics")
	void LogTitleEvent(const FString& EventName, const TMap<FString, FString>& Body);

	/** Log device information as telemetry */
	UFUNCTION(BlueprintCallable, Category = "PlayFab|Analytics")
	void ReportDeviceInfo();

	using FOnEventsWritten = TFunction<void(const FEFResult& Result)>;

	/** Most events one WriteTelemetryEvents request takes. */
	static constexpr int32 MaxEventsPerWrite = 200;

	/**
	 * Writes 1 to MaxEventsPerWrite events in one WriteTelemetryEvents request, in the same payload
	 * envelope as LogEvent with event_source EventSource, and answers OnDone once with the outcome
	 * (Source "PlayFab"). Nothing is queued offline: without an entity token OnDone gets the
	 * MissingAuthentication failure before this returns. OnEventLogged fires once for the request.
	 */
	void WriteEvents(const TArray<FEPFTelemetryEventData>& Events, const FString& EventSource, FOnEventsWritten OnDone);

	// ── Auto Tracking ─────────────────────────────────────────────────────────

	/**
	 * Enable or disable auto-tracking at runtime.
	 * This overrides the Project Settings value for the current session only.
	 * When enabling, hooks are registered immediately; when disabling, they are unregistered.
	 */
	UFUNCTION(BlueprintCallable, Category = "PlayFab|Analytics")
	void SetAutoAnalyticsEnabled(bool bEnabled);

	/** Returns true if auto-tracking is currently active */
	UFUNCTION(BlueprintPure, Category = "PlayFab|Analytics")
	bool IsAutoAnalyticsEnabled() const;

	// ── Offline Queue ─────────────────────────────────────────────────────────

	/** Returns the number of events currently waiting in the offline queue */
	UFUNCTION(BlueprintPure, Category = "PlayFab|Analytics")
	int32 GetOfflineQueueCount() const;

	/**
	 * Flush all queued offline events to PlayFab now.
	 * Only works when the player is authenticated. Called automatically on login.
	 */
	UFUNCTION(BlueprintCallable, Category = "PlayFab|Analytics")
	void FlushOfflineQueue();

	/** Discard the offline queue without sending any events */
	UFUNCTION(BlueprintCallable, Category = "PlayFab|Analytics")
	void ClearOfflineQueue();

	// ── Queries ───────────────────────────────────────────────────────────────

	/** Get the total number of events successfully logged this session */
	UFUNCTION(BlueprintPure, Category = "PlayFab|Analytics")
	int32 GetEventsLoggedCount() const;

	/** Rows through this sequence predate the current PlayFab account. */
	int64 GetFoundationCutoff() const { return FoundationCutoff; }

	// ── Delegates ────────────────────────────────────────────────────────────

	/** Fired when any event (auto or manual) succeeds or fails */
	UPROPERTY(BlueprintAssignable, Category = "PlayFab|Analytics")
	FOnEPFEventLogged OnEventLogged;

	/** Fired once after FlushOfflineQueue() completes (success or partial) */
	UPROPERTY(BlueprintAssignable, Category = "PlayFab|Analytics")
	FOnEPFEventLogged OnOfflineQueueFlushed;

private:

	// ── State ─────────────────────────────────────────────────────────────────

	int32 EventsLoggedCount = 0;
	bool bAutoAnalyticsEnabled = false;

	/** UTC time the subsystem was initialized — used for session_end duration */
	FDateTime SessionStartTime;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FEPFAccountCacheTest;
#endif
	void ResetAccountCache() override;
	bool bBeforeFirstLogin = true;
	int64 FoundationCutoff = 0;

	/** Only events with a known owner may be persisted. */
	TArray<FEPFQueuedEvent> OfflineQueue;

	// ── Lifecycle Hook Handles ────────────────────────────────────────────────
	// Keep request completion for queue flushing. Login telemetry follows session edges.
	TFunction<void()> RemoveSessionListener;
	uint64 LastAutoLoginGeneration = 0;

	FDelegateHandle PreLoadMapHandle;
	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle AppDeactivateHandle;
	FDelegateHandle AppActivateHandle;

	// Engine-level auto-tracking handles
	FDelegateHandle NetworkFailureHandle;
	FDelegateHandle CrashHandle;
	FDelegateHandle LowMemoryHandle;
	FDelegateHandle PlayerJoinedHandle;
	FDelegateHandle PlayerLeftHandle;
	FDelegateHandle InputDeviceHandle;
	FTSTicker::FDelegateHandle FpsTickerHandle; // FTSTicker returns its own handle type

	// ── Internal Helpers ─────────────────────────────────────────────────────

	/** Register all auto-tracking engine/subsystem delegates */
	void RegisterAutoTrackingHooks();

	/** Unregister all auto-tracking delegates */
	void UnregisterAutoTrackingHooks();

	/** Write a single telemetry event using the normalized payload schema. */
	void WriteTelemetryEvent(
		const FString& EventName,
		const TMap<FString, FString>& Body,
		const FString& EventSource,
		const FString& EventScope,
		const FString& TargetId = FString(),
		const FString& OriginalTimestamp = FString());

	/**
	 * If an entity token is available, send the auto-tracked event immediately via telemetry.
	 * Buffer startup events in memory until first login. With a known player,
	 * persist events to that player's queue while there is no entity token.
	 */
	void DispatchOrQueue(const FString& EventName, const TMap<FString, FString>& Body);

	/** Persist the current offline queue under the title and PlayFab ID. */
	void SaveQueueToDisk() const;

	/** Load only after the owning account is known. */
	void LoadQueueFromDisk();

	/** Returns the absolute path to the offline queue file */
	FString GetQueueFilePath() const;

	// ── Auto-Tracking Callbacks ───────────────────────────────────────────────
	// The dynamic login delegate requires a reflected function.

	UFUNCTION()
	void OnPlayFabLoginCompleted(const FEPFResult& Result, const FString& PlayFabId);

	void OnPlayFabLoggingOut();

	void OnPreLoadMap(const FWorldContext& Context, const FString& MapName);
	void OnPostLoadMap(UWorld* World);
	void OnAppDeactivated();
	void OnAppActivated();
};
