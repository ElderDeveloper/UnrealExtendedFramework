// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/EFBBackendInterfaces.h"
#include "Core/EFBListenerHandle.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBTypes.h"
#include "EFBAppCheckSubsystem.generated.h"

/**
 * Client Firebase App Check subsystem (§7.3, §8.8).
 *
 * Desktop uses the Debug provider in development builds (reading standard env vars, CLI,
 * ~/.config/configstore/firebase-appcheck.json, or FEFCredentialStore — never an ini file)
 * and the Custom provider delegate in production. Auto-refreshes cached tokens at half TTL,
 * supports single-use limited-use tokens, and broadcasts expiration times only (never token strings).
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBAppCheckSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	using FOnTokenResult = TFunction<void(const FEFBError&, const FString& Token)>;
	using FOnTokenChanged = TFunction<void(const FDateTime& ExpirationUtc)>;
	/** Delegate returning an already-minted App Check token + TTL seconds from the game's back end (§8.8). */
	using FCustomProviderDelegate = TFunction<void(bool bLimitedUse, TFunction<void(const FEFBError&, const FString& Token, int64 TtlSeconds)>)>;

	static UEFBAppCheckSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Returns a cached or refreshed App Check token (never logs the token). */
	void GetAppCheckToken(bool bForceRefresh, FOnTokenResult OnDone);

	/** Always fetches a fresh single-use App Check token without caching (§8.8). */
	void GetLimitedUseAppCheckToken(FOnTokenResult OnDone);

	/** Exchanges a custom App Check JWT via REST apps/{app}:exchangeCustomToken (§7.3). */
	void ExchangeCustomToken(const FString& CustomJwt, bool bLimitedUse, FOnTokenResult OnDone);

	UFUNCTION(BlueprintCallable, Category = "Firebase|App Check")
	void SetTokenAutoRefreshEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "Firebase|App Check")
	bool IsTokenAutoRefreshEnabled() const { return bAutoRefreshEnabled; }

	UFUNCTION(BlueprintPure, Category = "Firebase|App Check")
	EEFBAppCheckProviderType GetActiveProviderType() const;

	UFUNCTION(BlueprintPure, Category = "Firebase|App Check")
	FString GetProviderStatusReason() const;

	/** Installs a game-supplied Custom App Check provider (§8.8). */
	void SetCustomProvider(FCustomProviderDelegate Provider);
	void ClearCustomProvider();

	/** Registers a listener receiving token expiration updates (never raw token strings, §8.8). */
	FEFBListenerHandle AddTokenListener(UObject* Owner, FOnTokenChanged Callback);

	/** Resolves a development-only debug token from standard env/CLI/configstore/credential-store sources (§8.8). */
	static bool ResolveDebugToken(const FString& ProjectId, const FString& AppName, FString& OutDebugToken, FString& OutSource);

	/** Injects a custom back end (Native in Phase 4, or Fake in tests). */
	void SetBackend(TSharedPtr<IEFBAppCheckBackend> InBackend);

	/** Test helper: injects an explicit debug token in memory without touching env vars. */
	void SetDebugTokenForTesting(const FString& InDebugToken);

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::AppCheck; }

private:
	struct FTokenListenerEntry
	{
		int64 Id = 0;
		TWeakObjectPtr<UObject> Owner;
		bool bHasOwner = false;
		TSharedPtr<std::atomic<bool>> ActiveFlag;
		FOnTokenChanged Callback;
	};

	TSharedPtr<IEFBAppCheckBackend> GetOrCreateBackend();
	TSharedPtr<IEFBAppCheckBackend> GetOrCreateRestBackend();
	void StartFetchToken(bool bLimitedUse, FOnTokenResult SingleUseCallback = nullptr);
	void ApplyNewToken(const FString& Token, int64 TtlSeconds);
	void ScheduleAutoRefresh(int64 TtlSeconds);
	void CancelAutoRefresh();
	void FlushPendingWaiters(const FEFBError& Err, const FString& Token);
	void NotifyListeners(const FDateTime& ExpirationUtc);
	void HandleClockGapOrResume();

	TSharedPtr<IEFBAppCheckBackend> Backend;
	TSharedPtr<IEFBAppCheckBackend> RestExchangeBackend;
	FCustomProviderDelegate CustomProvider;
	FString DebugTokenOverride;

	bool bAutoRefreshEnabled = true;
	bool bRefreshInFlight = false;
	bool bTokenMarkedStale = false;

	FString CachedToken;
	double LastTokenTtlSeconds = 3600.0;
	double TokenExpiresAtMonotonic = 0.0;
	FDateTime TokenExpiresAtUtc;

	TArray<FOnTokenResult> PendingWaiters;
	int64 NextListenerId = 0;
	TArray<FTokenListenerEntry> Listeners;

	FTSTicker::FDelegateHandle AutoRefreshTickerHandle;
	FDelegateHandle ResumeDelegateHandle;
};
