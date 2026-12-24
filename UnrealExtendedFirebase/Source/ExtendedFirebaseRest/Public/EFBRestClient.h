// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "EFBAuthorizers.h"
#include "EFBEmulator.h"
#include "EFBErrors.h"
#include "EFBRetryPolicy.h"
#include "EFBServiceCore.h"
#include "EFBTypes.h"
#include "Http/EFHttpClient.h"
#include "Http/EFHttpTypes.h"

/** Handle identifying a single in-flight or queued FEFBRestClient request. */
struct EXTENDEDFIREBASEREST_API FEFBRestRequestHandle
{
	int64 Id = 0;

	bool IsValid() const { return Id != 0; }
	void Reset() { Id = 0; }
};

/** High-level Firebase REST request executed by FEFBRestClient (§7). */
struct EXTENDEDFIREBASEREST_API FEFBRestRequest
{
	EEFBService Service = EEFBService::App;
	FEFHttpRequest Http;
	EEFBRetryKind RetryKind = EEFBRetryKind::SafeRead;

	/** When true, a non-empty 2xx body that is HTML or non-JSON is rejected as a captive portal (§7.4). */
	bool bExpectJson = true;

	/** Treat HTTP 308 Resume Incomplete as success for Storage resumable uploads (§7.4). */
	bool bAllowResumable308 = false;

	/** Treat HTTP 304 Not Modified as success (e.g. Remote Config ETag conditional fetch). */
	bool bAccept304NotModified = false;

	/** Extra HTTP status codes treated as success alongside 2xx. */
	TArray<int32> AcceptedStatusCodes;

	/** Marks write operations so post-send timeouts/connection drops set WriteOutcome::Unknown (§11.8). */
	bool bIsWrite = false;

	/** Uses Callable response mapping where JSON body error.status wins over HTTP status (§7.3). */
	bool bIsCallable = false;

	/** Routes error source and logs through FirebaseAdmin / LogExtendedFirebaseAdmin. */
	bool bIsAdmin = false;

	/** Requests a limited-use App Check token instead of a cached standard token (§8.8). */
	bool bLimitedUseAppCheck = false;

	/** Skips App Check attachment even for services that normally support it. */
	bool bSkipAppCheck = false;

	/** Forces App Check attachment even for services that do not normally send it (e.g. GA4 proxy, §8.9). */
	bool bForceAppCheck = false;

	/** Leaves TimeoutSeconds at 0 (no total timeout) for open-ended streaming requests like RTDB SSE (§11.6). */
	bool bNoTotalTimeout = false;

	/** Bypasses the per-service circuit breaker (e.g. health probes). */
	bool bBypassCircuitBreaker = false;

	/**
	 * Optional serialization key (e.g. Firestore document path, RTDB path, Storage object name).
	 * Writes sharing a non-empty WriteOrderKey run strictly in call order (§11.7).
	 */
	FString WriteOrderKey;

	/** Optional per-request authorizer overriding the client's default authorizer. */
	TSharedPtr<IEFBRequestAuthorizer> AuthorizerOverride;

	/** Overrides client DefaultMaxRetries when >= 0. */
	int32 MaxRetriesOverride = -1;

	/** Optional safe path template for Extended.Firebase.Trace (§6.4). */
	FString TracePathTemplate;

	/** Optional streaming chunk callback (Foundation 1.4, e.g. RTDB Server-Sent Events). */
	FEFHttpOperation::FOnStreamChunk OnStreamChunk;

	/** Optional upload/download progress callback (Foundation 1.4, e.g. Cloud Storage). */
	FEFHttpOperation::FOnProgress OnProgress;
};

/** Outcome of a completed FEFBRestClient request. */
struct EXTENDEDFIREBASEREST_API FEFBRestResponse
{
	FEFBError Error;
	int32 StatusCode = 0;
	FString Body;
	TArray<uint8> BodyBytes;
	TMap<FString, FString> Headers;
	FString ContentType;
	int32 Attempts = 0;
	float ElapsedSeconds = 0.f;

	bool IsOk() const { return Error.IsOk(); }

	/** Case-insensitive response header lookup. */
	FString GetHeader(const FString& HeaderName) const;
};

/** Configuration for FEFBRestClient. */
struct EXTENDEDFIREBASEREST_API FEFBRestClientConfig
{
	FString ProjectId;
	FEFBEmulatorConfig EmulatorConfig;
	TSharedPtr<IEFBRequestAuthorizer> DefaultAuthorizer;
	TSharedPtr<IEFBClock> Clock;
	TSharedPtr<FEFBServerClock> ServerClock;
	int32 MaxConcurrentRequests = 32;
	int32 DefaultMaxRetries = 3;
	float DefaultTimeoutSeconds = 30.f;
	int32 CircuitBreakerThreshold = 5;
	double CircuitBreakerOpenSeconds = 30.0;
	bool bIsAdminClient = false;
};

/**
 * Shared Firebase HTTP transport client (§7, §11).
 *
 * Built directly over Foundation's FEFHttpOperation so it works uniformly in Client subsystems,
 * Admin services, Editor tools, and offline automation tests (via FEFScopedHttpMock).
 *
 * Responsibilities:
 *  - Emulator URL rewriting in dev builds (§7, §10.5)
 *  - Per-service authorization and App Check headers (§7.1)
 *  - Single 401/App Check token refresh-and-replay (with RTDB 401 rules-denial guard, §7.1)
 *  - Bounded concurrency (default 32) and per-path write ordering (§11.6, §11.7)
 *  - Per-service circuit breakers (§11.10)
 *  - Captive-portal / non-JSON 200 OK rejection (§7.4)
 *  - 308 resumable upload and 304 conditional GET acceptance (§7.4)
 *  - Server clock calibration from HTTP Date headers (§11.12)
 *  - Sanitized trace logging (§6.4)
 */
class EXTENDEDFIREBASEREST_API FEFBRestClient : public TSharedFromThis<FEFBRestClient>
{
public:
	using FOnRestComplete = TFunction<void(const FEFBRestResponse& Response)>;

	explicit FEFBRestClient(const FEFBRestClientConfig& InConfig = FEFBRestClientConfig());
	~FEFBRestClient();

	FEFBRestClient(const FEFBRestClient&) = delete;
	FEFBRestClient& operator=(const FEFBRestClient&) = delete;

	/** Sends a request asynchronously. Callback always fires on the game thread, never synchronously inside Send(). */
	FEFBRestRequestHandle Send(const FEFBRestRequest& Request, FOnRestComplete OnComplete);

	/** Cancels a queued or in-flight request, delivering Cancelled to its callback. */
	void Cancel(FEFBRestRequestHandle Handle);

	/** Cancels all queued and in-flight requests and rejects future requests until Reset(). */
	void Shutdown();

	/** Clears shutdown state so a stopped client can accept new requests again. */
	void Reset();

	/** Updates configuration at runtime (e.g. emulator settings or authorizer swap). */
	void SetProjectId(const FString& InProjectId) { Config.ProjectId = InProjectId; }
	void SetEmulatorConfig(const FEFBEmulatorConfig& InEmulatorConfig) { Config.EmulatorConfig = InEmulatorConfig; }
	void SetDefaultAuthorizer(TSharedPtr<IEFBRequestAuthorizer> InAuthorizer) { Config.DefaultAuthorizer = MoveTemp(InAuthorizer); }
	void SetServerClock(TSharedPtr<FEFBServerClock> InServerClock) { Config.ServerClock = MoveTemp(InServerClock); }
	void SetMaxConcurrentRequests(int32 InMaxConcurrent) { Config.MaxConcurrentRequests = FMath::Max(1, InMaxConcurrent); }
	void SetDefaultMaxRetries(int32 InMaxRetries) { Config.DefaultMaxRetries = FMath::Clamp(InMaxRetries, 0, 10); }
	void SetDefaultTimeoutSeconds(float InTimeoutSeconds) { Config.DefaultTimeoutSeconds = FMath::Max(0.f, InTimeoutSeconds); }

	const FEFBRestClientConfig& GetConfig() const { return Config; }
	const FEFBEmulatorConfig& GetEmulatorConfig() const { return Config.EmulatorConfig; }

	/** Returns the circuit breaker for Service (creating it on demand). */
	FEFBCircuitBreaker& GetCircuitBreaker(EEFBService Service);
	void ResetCircuitBreakers();

	int32 GetInFlightCount() const { return InFlightCount; }
	int32 GetQueuedCount() const { return ReadyQueue.Num(); }
	int32 GetActiveRequestCount() const { return ActiveOps.Num(); }

	/** Optional observer invoked when a service's circuit breaker opens or closes. */
	TFunction<void(EEFBService Service, bool bIsOpen)> OnCircuitBreakerChanged;

private:
	struct FRequestOp : public TSharedFromThis<FRequestOp>
	{
		int64 Id = 0;
		FEFBRestRequest Spec;
		FOnRestComplete OnComplete;
		TSharedRef<FEFHttpRequest> WorkingHttp = MakeShared<FEFHttpRequest>();
		TSharedPtr<FEFHttpOperation> ActiveHttpOp;
		FTSTicker::FDelegateHandle RetryTickerHandle;
		TArray<uint8> CapturedStreamPrefix;
		double StartTimeMonotonic = 0.0;
		int32 TotalAttempts = 0;
		int32 ManualRetryCount = 0;
		bool bUsesConcurrencySlot = false;
		bool bInWriteQueue = false;
		bool bIsBreakerProbe = false;
		bool bRetriedAuth = false;
		bool bRetriedAppCheck = false;
		bool bFinished = false;
	};

	struct FDeferredDelivery
	{
		FTSTicker::FDelegateHandle TickerHandle;
		FOnRestComplete Callback;
		FEFBRestResponse Response;
	};

	void EnqueueReady(const TSharedRef<FRequestOp>& Op);
	void PumpReadyQueue();
	void StartOp(const TSharedRef<FRequestOp>& Op);
	void PrepareAndDispatchAttempt(const TSharedRef<FRequestOp>& Op);
	void DispatchAuthorizedAttempt(const TSharedRef<FRequestOp>& Op);
	void HandleHttpResponse(const TSharedRef<FRequestOp>& Op, const FEFHttpResponse& HttpResponse);
	void CompleteOp(const TSharedRef<FRequestOp>& Op, FEFBRestResponse Response, bool bDeferIfSync);
	void ReleaseOpSlotAndAdvanceWriteQueue(const TSharedRef<FRequestOp>& Op);
	void ReleaseBreakerProbe(const TSharedRef<FRequestOp>& Op);
	void EmitTrace(const TSharedRef<FRequestOp>& Op, const FEFBRestResponse& Resp) const;

	bool IsAcceptedStatus(const FEFBRestRequest& Spec, int32 StatusCode) const;
	TSharedPtr<IEFBRequestAuthorizer> ResolveAuthorizer(const FEFBRestRequest& Spec) const;
	TSharedPtr<IEFBRequestAuthorizer> ResolveAppCheckAuthorizer(const FEFBRestRequest& Spec, const TSharedPtr<IEFBRequestAuthorizer>& PrimaryAuthorizer) const;
	void StripAuthFromHttpRequest(FEFHttpRequest& Http, bool bStripAuth, bool bStripAppCheck) const;

	FEFBRestClientConfig Config;
	TSharedRef<IEFBClock> Clock;
	TMap<EEFBService, TUniquePtr<FEFBCircuitBreaker>> CircuitBreakers;

	int64 NextRequestId = 0;
	int32 InFlightCount = 0;
	bool bShuttingDown = false;
	bool bPumpingReadyQueue = false;

	TMap<int64, TSharedRef<FRequestOp>> ActiveOps;
	TMap<int64, FDeferredDelivery> DeferredDeliveries;
	TArray<TSharedRef<FRequestOp>> ReadyQueue;
	TMap<FString, TArray<TSharedRef<FRequestOp>>> WriteKeyQueues;
};
