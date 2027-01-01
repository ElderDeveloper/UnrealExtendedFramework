// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/EFBBackendInterfaces.h"
#include "Core/EFBSubsystemBase.h"
#include "Dom/JsonObject.h"
#include "EFBCodecs.h"
#include "EFBTypes.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "EFBRemoteConfigSubsystem.generated.h"

/**
 * Client Firebase Remote Config subsystem (§7.3, §8.7).
 *
 * Manages default values (map or UEFBRemoteConfigDefaults asset), REST fetching via Installations ID/token
 * and If-None-Match ETag, 12-hour minimum fetch interval (shorter allowed only in dev builds),
 * persistent activated cache & throttle backoff in Saved/ExtendedFirebase/, custom signals,
 * BlueprintPure typed getters, and manual Activate() semantics.
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBRemoteConfigSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	using FOnFetchResult = TFunction<void(const FEFBError&)>;
	using FOnActivateResult = TFunction<void(const FEFBError&, bool bChanged)>;
	using FOnConfigUpdate = IEFBRemoteConfigBackend::FOnConfigUpdate;

	static UEFBRemoteConfigSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Loads defaults from an explicit map (in addition to UEFBSettings::DefaultValuesAsset). */
	UFUNCTION(BlueprintCallable, Category = "Firebase|Remote Config")
	void SetDefaults(const TMap<FString, FString>& InDefaults);

	/** Sets custom signals sent on subsequent fetches (validated via EFBChecks, max 100, §8.7). */
	FEFBError SetCustomSignals(const TMap<FString, FString>& Signals);

	/** Ensures cached activated values and default asset have been loaded. */
	void EnsureInitialized(FOnFetchResult OnDone);

	/** Fetches updated values into the pending buffer without activating them (§8.7). */
	void Fetch(FOnFetchResult OnDone, float MinimumFetchIntervalOverrideSeconds = -1.f);

	/** Activates fetched values (broadcasts RemoteConfigActivated with bChanged). */
	void Activate(FOnActivateResult OnDone);

	/** Convenience: Fetch followed by Activate if fetch succeeded. */
	void FetchAndActivate(FOnActivateResult OnDone, float MinimumFetchIntervalOverrideSeconds = -1.f);

	/**
	 * Opt in to automatic SDK fetches on Android/iOS after any required consent.
	 * Updates report changed keys on the game thread. Call Activate separately to apply them.
	 * Remove the handle on the game thread to opt out. A null owner ties it to this session.
	 */
	FEFBListenerHandle ListenForUpdates(UObject* Owner, FOnConfigUpdate OnUpdate);

	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config")
	FEFBBackendCapabilities GetCapabilities() const;

	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config")
	bool GetBool(const FString& Key, bool DefaultValue = false) const;

	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config")
	int64 GetInt64(const FString& Key, int64 DefaultValue = 0) const;

	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config")
	double GetDouble(const FString& Key, double DefaultValue = 0.0) const;

	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config")
	FString GetString(const FString& Key, const FString& DefaultValue = TEXT("")) const;

	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config")
	TArray<uint8> GetBytes(const FString& Key) const;

	/** Parses the parameter string as a JSON object (returns nullptr if missing or invalid JSON). */
	TSharedPtr<FJsonObject> GetJsonObject(const FString& Key) const;

	/** Parses a JSON-encoded parameter into OutStruct via EFBCodecs (§8.7). */
	template <typename TStruct>
	bool TryGetStruct(const FString& Key, TStruct& OutStruct) const
	{
		const TSharedPtr<FJsonObject> Obj = GetJsonObject(Key);
		if (!Obj.IsValid())
		{
			return false;
		}
		FEFBValue MapVal;
		if (!EFBCodecs::DatabaseJsonToValue(MakeShared<FJsonValueObject>(Obj), MapVal) || !MapVal.IsMap())
		{
			return false;
		}
		return EFBCodecs::FieldMapToStruct(MapVal.AsMap(), OutStruct).IsOk();
	}

	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config")
	void GetValueWithSource(const FString& Key, FString& OutValue, EEFBValueSource& OutSource) const;

	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config")
	TArray<FString> GetKeysByPrefix(const FString& Prefix) const;

	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config")
	FDateTime GetLastFetchTimeUtc() const { return LastFetchTimeUtc; }

	UFUNCTION(BlueprintPure, Category = "Firebase|Remote Config")
	FString GetLastETag() const { return LastETag; }

	/** Injects a custom back end (Native in Phase 4, or Fake in tests). */
	void SetBackend(TSharedPtr<IEFBRemoteConfigBackend> InBackend);

	/** Resets in-memory and disk cache/backoff state (for tests). */
	void ResetCacheForTesting();

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::RemoteConfig; }

private:
	TSharedPtr<IEFBRemoteConfigBackend> GetOrCreateBackend();
	void EnsureLoadedInternal();
	FString GetCacheFilePath() const;
	void LoadCacheFromDisk();
	void SaveCacheToDisk() const;
	double ComputeEffectiveMinFetchIntervalSeconds(float OverrideSeconds) const;
	void HandleClockGapOrResume();
	void ApplyFetchOutcome(const FEFBRemoteConfigFetchOutcome& Outcome);
	void RecordThrottleBackoff();
	void FlushFetchWaiters(const FEFBError& Err);

	struct FUpdateListener
	{
		TWeakObjectPtr<UObject> Owner;
		bool bHasOwner = false;
		FEFBListenerHandle Handle;
		FOnConfigUpdate Callback;
		bool CanDeliver() const { return Handle.IsValid() && (!bHasOwner || Owner.IsValid()); }
	};

	void StartUpdateStream();
	void DeliverUpdate(const FEFBError& Error, TArray<FString> Keys);
	void RemoveUpdateListener(uint64 Id);
	bool PruneUpdateListeners(float DeltaTime);
	void StopUpdateStream(const FEFBError& Error);
	void CancelUpdateStream();

	// Only the keys go on the bus. The original status stays with the SDK callback.
	const FEFBError* ActiveUpdateStatus = nullptr;
	TMap<uint64, TSharedPtr<FUpdateListener>> UpdateListeners;
	uint64 NextListenerId = 0;
	uint64 StreamGeneration = 0;
	bool bCancellingUpdates = false;
	FEFBListenerHandle UpdateStream;
	FTSTicker::FDelegateHandle OwnerTicker;
	FDelegateHandle SignOutHandle;

	TSharedPtr<IEFBRemoteConfigBackend> Backend;
	uint64 BackendGeneration = 0;
	bool bDefaultsAssetLoaded = false;
	bool bCacheLoaded = false;
	bool bFetchInFlight = false;
	TArray<FOnFetchResult> PendingFetchWaiters;

	TMap<FString, FString> Defaults;
	TMap<FString, FString> ActivatedValues;
	TMap<FString, FString> PendingValues;
	bool bHasPendingValues = false;
	TMap<FString, FString> CustomSignals;

	FString LastETag;
	FString LastTemplateVersion;
	FDateTime LastFetchTimeUtc;
	double LastFetchMonotonic = -1.0;

	// Persistent exponential backoff on throttle (429/500/503/504, §7.3, §8.7)
	int32 ConsecutiveThrottleFailures = 0;
	FDateTime BackoffUntilUtc;
	double BackoffUntilMonotonic = -1.0;

	FDelegateHandle ResumeDelegateHandle;
};
