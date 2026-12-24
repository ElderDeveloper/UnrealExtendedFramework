// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "EFBErrors.h"
#include "EFBTypes.h"
#include "Status/EFServiceStatus.h"
#include <atomic>

/**
 * Thread-safe lifetime token checked on the game thread before delivering callbacks from SDK
 * or worker threads (§4.4, §11.1).
 */
struct EXTENDEDFIREBASESHARED_API FEFBLifetime
{
	std::atomic<bool> bAlive{ true };

	bool IsAlive() const { return bAlive.load(std::memory_order_acquire); }
	void Kill() { bAlive.store(false, std::memory_order_release); }
};

/**
 * Per-service circuit breaker (§11.10).
 * Opens after FailureThreshold consecutive retryable/network/429/5xx failures for OpenDurationSeconds,
 * then permits a single probe request whose outcome closes or re-opens the breaker.
 */
class EXTENDEDFIREBASESHARED_API FEFBCircuitBreaker
{
public:
	FEFBCircuitBreaker(int32 InFailureThreshold = 5, double InOpenDurationSeconds = 30.0, TSharedPtr<IEFBClock> InClock = nullptr);

	void Configure(int32 InFailureThreshold, double InOpenDurationSeconds);

	/** Returns true if a request may proceed (Closed or Half-Open single probe). */
	bool AllowRequest();

	/** Returns true if a request may proceed; sets bOutWasHalfOpenProbe when this call claimed the single half-open probe slot. */
	bool AllowRequest(bool& bOutWasHalfOpenProbe);

	void RecordSuccess();
	void RecordFailure(bool bCountsForBreaker);

	/** Releases the in-flight half-open probe slot without closing or extending the breaker (used when a probe is cancelled or fails pre-send). */
	void CancelProbe();

	bool IsOpen() const;
	int32 GetConsecutiveFailures() const { return ConsecutiveFailures; }
	void Reset();

	/** Invoked when breaker state transitions between open/half-open and closed. */
	TFunction<void(bool bNowOpen)> OnStateChanged;

private:
	int32 FailureThreshold = 5;
	double OpenDurationSeconds = 30.0;
	TSharedRef<IEFBClock> Clock;
	int32 ConsecutiveFailures = 0;
	double OpenUntilMonotonic = 0.0;
	bool bIsOpen = false;
	bool bProbeInFlight = false;
};

/**
 * Shared runtime core owned by UEFBSubsystemBase and UEFBPlatformProvider (§4.4, §11.1).
 *
 * Guarantees:
 *  - Every callback runs on the game thread and never synchronously inside the call that started it.
 *  - Session generations reject stale callbacks from an earlier user (§11.5).
 *  - Deinitialize clears the lifetime flag, cancels live tickers/listeners and delivers Cancelled
 *    to every pending callback before teardown finishes (§11.1).
 */
class EXTENDEDFIREBASESHARED_API FEFBServiceCore : public TSharedFromThis<FEFBServiceCore>
{
public:
	explicit FEFBServiceCore(EEFBService InService = EEFBService::App, TSharedPtr<IEFBClock> InClock = nullptr);
	~FEFBServiceCore();

	TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> GetLifetime() const { return Lifetime; }
	bool IsAlive() const { return Lifetime->IsAlive(); }

	EEFBService GetService() const { return Service; }
	int64 GetSessionGeneration() const { return SessionGeneration; }
	int64 AdvanceSessionGeneration() { return ++SessionGeneration; }

	/**
	 * Posts Work to the game thread, executing only if this core is still alive.
	 * Safe to call from any thread (SDK threads, HTTP threads, worker threads).
	 */
	void PostToGameThread(TFunction<void()> Work);

	/**
	 * Schedules Callback to run on the next game-thread tick (never synchronously inside the caller).
	 * If Deinitialize runs first, OnCancel is invoked on the game thread instead.
	 */
	int64 DeferToNextTick(TFunction<void()> Callback, TFunction<void()> OnCancel = nullptr);

	/** Tracks an active cancellable operation so Deinitialize cancels it cleanly. */
	int64 RegisterCancelable(TFunction<void()> CancelFn);
	void UnregisterCancelable(int64 Handle);

	/** Cancels every registered cancelable and flushes deferred callbacks as cancelled. */
	void CancelAllPending();

	/** Shuts down the core: marks dead, cancels all pending work and releases handles. */
	void Shutdown();

	/** Verifies game thread, ensuring in dev builds; returns InvalidArgument error if off-thread (§11.1). */
	bool CheckGameThread(FEFBError& OutError) const;

	FEFBCircuitBreaker& GetCircuitBreaker() { return CircuitBreaker; }
	const FEFBCircuitBreaker& GetCircuitBreaker() const { return CircuitBreaker; }

	int32 GetPendingCount() const { return PendingCancelables.Num() + DeferredEntries.Num(); }

private:
	struct FDeferredEntry
	{
		int64 Id = 0;
		TFunction<void()> Callback;
		TFunction<void()> OnCancel;
		FTSTicker::FDelegateHandle TickerHandle;
	};

	EEFBService Service = EEFBService::App;
	TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> Lifetime;
	int64 SessionGeneration = 1;
	int64 NextId = 0;
	TMap<int64, TFunction<void()>> PendingCancelables;
	TMap<int64, FDeferredEntry> DeferredEntries;
	FEFBCircuitBreaker CircuitBreaker;
};
