// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBRestClient.h"

#include "Async/Async.h"
#include "EFBLog.h"
#include "Http/EFHttpClient.h"

namespace
{
	const TCHAR* ServiceNameForTrace(EEFBService Service)
	{
		switch (Service)
		{
		case EEFBService::App: return TEXT("App");
		case EEFBService::Auth: return TEXT("Auth");
		case EEFBService::Firestore: return TEXT("Firestore");
		case EEFBService::Database: return TEXT("Database");
		case EEFBService::Storage: return TEXT("Storage");
		case EEFBService::Functions: return TEXT("Functions");
		case EEFBService::RemoteConfig: return TEXT("RemoteConfig");
		case EEFBService::AppCheck: return TEXT("AppCheck");
		case EEFBService::Installations: return TEXT("Installations");
		case EEFBService::Messaging: return TEXT("Messaging");
		case EEFBService::Analytics: return TEXT("Analytics");
		case EEFBService::Crashlytics: return TEXT("Crashlytics");
		case EEFBService::Admin: return TEXT("Admin");
		default: return TEXT("Firebase");
		}
	}

	FString FindHeaderCaseInsensitive(const TMap<FString, FString>& Headers, const FString& Name)
	{
		for (const TPair<FString, FString>& Pair : Headers)
		{
			if (Pair.Key.Equals(Name, ESearchCase::IgnoreCase))
			{
				return Pair.Value;
			}
		}
		return FString();
	}

	void RemoveHeaderCaseInsensitive(TMap<FString, FString>& Headers, const FString& Name)
	{
		TArray<FString> KeysToRemove;
		for (const TPair<FString, FString>& Pair : Headers)
		{
			if (Pair.Key.Equals(Name, ESearchCase::IgnoreCase))
			{
				KeysToRemove.Add(Pair.Key);
			}
		}
		for (const FString& Key : KeysToRemove)
		{
			Headers.Remove(Key);
		}
	}
}

FString FEFBRestResponse::GetHeader(const FString& HeaderName) const
{
	return FindHeaderCaseInsensitive(Headers, HeaderName);
}

FEFBRestClient::FEFBRestClient(const FEFBRestClientConfig& InConfig)
	: Config(InConfig)
	, Clock(InConfig.Clock.IsValid() ? InConfig.Clock.ToSharedRef() : FEFBServerClock::GetDefaultClock())
{
	Config.MaxConcurrentRequests = FMath::Max(1, Config.MaxConcurrentRequests);
	Config.DefaultMaxRetries = FMath::Clamp(Config.DefaultMaxRetries, 0, 10);
	Config.CircuitBreakerThreshold = FMath::Max(1, Config.CircuitBreakerThreshold);
	Config.CircuitBreakerOpenSeconds = FMath::Max(1.0, Config.CircuitBreakerOpenSeconds);
}

FEFBRestClient::~FEFBRestClient()
{
	Shutdown();
}

FEFBCircuitBreaker& FEFBRestClient::GetCircuitBreaker(EEFBService Service)
{
	if (TUniquePtr<FEFBCircuitBreaker>* Existing = CircuitBreakers.Find(Service))
	{
		return **Existing;
	}

	TUniquePtr<FEFBCircuitBreaker> Breaker = MakeUnique<FEFBCircuitBreaker>(
		Config.CircuitBreakerThreshold,
		Config.CircuitBreakerOpenSeconds,
		Clock);

	TWeakPtr<FEFBRestClient> WeakSelf = AsWeak();
	Breaker->OnStateChanged = [WeakSelf, Service](bool bNowOpen)
	{
		if (TSharedPtr<FEFBRestClient> Self = WeakSelf.Pin())
		{
			if (Self->OnCircuitBreakerChanged)
			{
				Self->OnCircuitBreakerChanged(Service, bNowOpen);
			}
		}
	};

	FEFBCircuitBreaker& Ref = *Breaker;
	CircuitBreakers.Add(Service, MoveTemp(Breaker));
	return Ref;
}

void FEFBRestClient::ResetCircuitBreakers()
{
	for (TPair<EEFBService, TUniquePtr<FEFBCircuitBreaker>>& Pair : CircuitBreakers)
	{
		if (Pair.Value.IsValid())
		{
			Pair.Value->Reset();
		}
	}
}

FEFBRestRequestHandle FEFBRestClient::Send(const FEFBRestRequest& Request, FOnRestComplete OnComplete)
{
	if (!IsInGameThread())
	{
#if EFB_ALLOW_DEV_FEATURES
		ensureMsgf(false, TEXT("UnrealExtendedFirebase: FEFBRestClient::Send called off the game thread."));
#endif
		FEFBRestResponse InvalidResp;
		InvalidResp.Error = FEFBError::InvalidArgument(Request.Service, TEXT("FEFBRestClient::Send must be called on the game thread."), Request.bIsAdmin || Config.bIsAdminClient);
		if (OnComplete)
		{
			AsyncTask(ENamedThreads::GameThread, [OnComplete = MoveTemp(OnComplete), InvalidResp = MoveTemp(InvalidResp)]() mutable
			{
				OnComplete(InvalidResp);
			});
		}
		return FEFBRestRequestHandle{};
	}

	const TSharedRef<FRequestOp> Op = MakeShared<FRequestOp>();
	Op->Id = ++NextRequestId;
	Op->Spec = Request;
	if (Config.bIsAdminClient)
	{
		Op->Spec.bIsAdmin = true;
	}
	Op->OnComplete = MoveTemp(OnComplete);
	Op->StartTimeMonotonic = Clock->NowMonotonicSeconds();

	if (bShuttingDown)
	{
		FEFBRestResponse CancelledResp;
		CancelledResp.Error = FEFBError::Cancelled(Op->Spec.Service, Op->Spec.bIsAdmin);
		CompleteOp(Op, MoveTemp(CancelledResp), /*bDeferIfSync=*/true);
		return FEFBRestRequestHandle{ Op->Id };
	}

	if (Op->Spec.Http.Url.IsEmpty())
	{
		FEFBRestResponse InvalidResp;
		InvalidResp.Error = FEFBError::InvalidArgument(Op->Spec.Service, TEXT("REST request URL is empty."), Op->Spec.bIsAdmin);
		CompleteOp(Op, MoveTemp(InvalidResp), /*bDeferIfSync=*/true);
		return FEFBRestRequestHandle{ Op->Id };
	}

	ActiveOps.Add(Op->Id, Op);

	if (!Op->Spec.WriteOrderKey.IsEmpty())
	{
		Op->bInWriteQueue = true;
		TArray<TSharedRef<FRequestOp>>& KeyQueue = WriteKeyQueues.FindOrAdd(Op->Spec.WriteOrderKey);
		KeyQueue.Add(Op);
		if (KeyQueue.Num() == 1)
		{
			EnqueueReady(Op);
		}
	}
	else
	{
		EnqueueReady(Op);
	}

	return FEFBRestRequestHandle{ Op->Id };
}

void FEFBRestClient::Cancel(FEFBRestRequestHandle Handle)
{
	if (!Handle.IsValid())
	{
		return;
	}

	// Cancel any pending deferred completion for this handle.
	if (FDeferredDelivery* Deferred = DeferredDeliveries.Find(Handle.Id))
	{
		FDeferredDelivery Moved = MoveTemp(*Deferred);
		DeferredDeliveries.Remove(Handle.Id);
		if (Moved.TickerHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(Moved.TickerHandle);
		}
		if (Moved.Callback)
		{
			FEFBRestResponse CancelledResp;
			CancelledResp.Error = FEFBError::Cancelled(Moved.Response.Error.Service, Config.bIsAdminClient);
			Moved.Callback(CancelledResp);
		}
		return;
	}

	TSharedRef<FRequestOp>* Found = ActiveOps.Find(Handle.Id);
	if (!Found)
	{
		return;
	}

	const TSharedRef<FRequestOp> Op = *Found;
	if (Op->bFinished)
	{
		return;
	}

	ReadyQueue.Remove(Op);
	if (Op->RetryTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(Op->RetryTickerHandle);
		Op->RetryTickerHandle.Reset();
	}

	if (Op->ActiveHttpOp.IsValid())
	{
		TSharedPtr<FEFHttpOperation> HttpOp = Op->ActiveHttpOp;
		Op->ActiveHttpOp.Reset();
		// Drop Foundation's callback notification and deliver our own FEFBError::Cancelled consistently.
		HttpOp->Cancel(/*bNotify=*/false);
	}

	ReleaseBreakerProbe(Op);

	FEFBRestResponse Resp;
	Resp.Error = FEFBError::Cancelled(Op->Spec.Service, Op->Spec.bIsAdmin);
	Resp.Attempts = Op->TotalAttempts;
	Resp.ElapsedSeconds = static_cast<float>(FMath::Max(0.0, Clock->NowMonotonicSeconds() - Op->StartTimeMonotonic));
	CompleteOp(Op, MoveTemp(Resp), /*bDeferIfSync=*/false);
}

void FEFBRestClient::Shutdown()
{
	if (bShuttingDown)
	{
		return;
	}
	bShuttingDown = true;

	int32 SafetyPasses = 0;
	while ((!ActiveOps.IsEmpty() || !DeferredDeliveries.IsEmpty()) && ++SafetyPasses <= 16)
	{
		TArray<int64> AllIds;
		ActiveOps.GetKeys(AllIds);
		for (int64 Id : AllIds)
		{
			Cancel(FEFBRestRequestHandle{ Id });
		}

		TMap<int64, FDeferredDelivery> PendingDeferred = MoveTemp(DeferredDeliveries);
		DeferredDeliveries.Reset();
		for (TPair<int64, FDeferredDelivery>& Pair : PendingDeferred)
		{
			if (Pair.Value.TickerHandle.IsValid())
			{
				FTSTicker::GetCoreTicker().RemoveTicker(Pair.Value.TickerHandle);
			}
			if (Pair.Value.Callback)
			{
				Pair.Value.Callback(Pair.Value.Response);
			}
		}
	}

	ReadyQueue.Reset();
	WriteKeyQueues.Reset();
	ActiveOps.Reset();
	DeferredDeliveries.Reset();
	InFlightCount = 0;
}

void FEFBRestClient::Reset()
{
	bShuttingDown = false;
}

void FEFBRestClient::EnqueueReady(const TSharedRef<FRequestOp>& Op)
{
	if (Op->bFinished || bShuttingDown)
	{
		return;
	}

	if (InFlightCount < Config.MaxConcurrentRequests)
	{
		StartOp(Op);
	}
	else
	{
		ReadyQueue.Add(Op);
	}
}

void FEFBRestClient::PumpReadyQueue()
{
	if (bPumpingReadyQueue)
	{
		return;
	}
	bPumpingReadyQueue = true;
	while (!bShuttingDown && InFlightCount < Config.MaxConcurrentRequests && ReadyQueue.Num() > 0)
	{
		TSharedRef<FRequestOp> Next = ReadyQueue[0];
		ReadyQueue.RemoveAt(0);
		if (!Next->bFinished)
		{
			StartOp(Next);
		}
	}
	bPumpingReadyQueue = false;
}

void FEFBRestClient::StartOp(const TSharedRef<FRequestOp>& Op)
{
	if (Op->bFinished || bShuttingDown)
	{
		return;
	}

	if (!Op->Spec.bBypassCircuitBreaker)
	{
		FEFBCircuitBreaker& Breaker = GetCircuitBreaker(Op->Spec.Service);
		if (!Breaker.AllowRequest(Op->bIsBreakerProbe))
		{
			FEFBRestResponse Resp;
			Resp.Error = FEFBError::Make(
				Op->Spec.Service,
				EFBResultCodes::Unavailable,
				TEXT("Service temporarily unavailable (circuit breaker open)."),
				/*bInRetryable=*/true,
				0,
				TEXT("UNAVAILABLE"),
				TEXT("CIRCUIT_OPEN"),
				Op->Spec.bIsAdmin,
				EEFBWriteOutcome::NotApplied);
			CompleteOp(Op, MoveTemp(Resp), /*bDeferIfSync=*/true);
			return;
		}
	}

	Op->bUsesConcurrencySlot = true;
	++InFlightCount;
	PrepareAndDispatchAttempt(Op);
}

void FEFBRestClient::PrepareAndDispatchAttempt(const TSharedRef<FRequestOp>& Op)
{
	if (Op->bFinished || bShuttingDown)
	{
		return;
	}

	TSharedPtr<IEFBRequestAuthorizer> Authorizer = ResolveAuthorizer(Op->Spec);
	const bool bHasNonNullAuthorizer = Authorizer.IsValid() && !Authorizer->IsNullAuthorizer();
	const bool bAttachAppCheck = !Op->Spec.bSkipAppCheck && !Op->Spec.bIsAdmin
		&& (Op->Spec.bForceAppCheck || IEFBRequestAuthorizer::ServiceUsesAppCheck(Op->Spec.Service));
	TSharedPtr<IEFBRequestAuthorizer> AppCheckAuthorizer = bAttachAppCheck
		? ResolveAppCheckAuthorizer(Op->Spec, Authorizer)
		: nullptr;

	// Start from a clean copy of the caller's HTTP request so replay never duplicates auth headers/params.
	// Preserve caller-supplied Authorization headers when using FEFBNullAuthorizer or no authorizer (§7.1).
	*Op->WorkingHttp = Op->Spec.Http;
	StripAuthFromHttpRequest(*Op->WorkingHttp, bHasNonNullAuthorizer, AppCheckAuthorizer.IsValid());

	const bool bOpenEndedStream = Op->Spec.bNoTotalTimeout || static_cast<bool>(Op->Spec.OnStreamChunk);
	if (!bOpenEndedStream && Op->WorkingHttp->TimeoutSeconds <= 0.f && Config.DefaultTimeoutSeconds > 0.f)
	{
		Op->WorkingHttp->TimeoutSeconds = Config.DefaultTimeoutSeconds;
	}

	// Apply emulator URL rewriting when active in dev builds (§7, §10.5).
	if (Config.EmulatorConfig.IsServiceEmulated(Op->Spec.Service))
	{
		Op->WorkingHttp->Url = Config.EmulatorConfig.RewriteUrl(Op->Spec.Service, Op->WorkingHttp->Url, Config.ProjectId);
	}

	// Apply per-call retry policy (§11.3).
	const int32 MaxRetries = Op->Spec.MaxRetriesOverride >= 0 ? Op->Spec.MaxRetriesOverride : Config.DefaultMaxRetries;
	EFBRetryPolicy::ApplyToHttpRequest(*Op->WorkingHttp, Op->Spec.RetryKind, MaxRetries);

	// Propagate Foundation 1.4 accepted status codes and log-safe URL template (§7.4, §10.6).
	if (Op->Spec.bAllowResumable308)
	{
		Op->WorkingHttp->AcceptedStatusCodes.AddUnique(308);
	}
	if (Op->Spec.bAccept304NotModified)
	{
		Op->WorkingHttp->AcceptedStatusCodes.AddUnique(304);
	}
	for (int32 ExtraCode : Op->Spec.AcceptedStatusCodes)
	{
		Op->WorkingHttp->AcceptedStatusCodes.AddUnique(ExtraCode);
	}
	if (Op->WorkingHttp->LogUrlOverride.IsEmpty())
	{
		Op->WorkingHttp->LogUrlOverride = Op->Spec.TracePathTemplate.IsEmpty()
			? EFBLog::MakePathTemplate(Op->Spec.Http.Url)
			: Op->Spec.TracePathTemplate;
	}

	TWeakPtr<FEFBRestClient> WeakSelf = AsWeak();
	auto ProceedAppCheckAndDispatch = [WeakSelf, Op, AppCheckAuthorizer]()
	{
		TSharedPtr<FEFBRestClient> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Op->bFinished || Self->bShuttingDown)
		{
			return;
		}
		if (!AppCheckAuthorizer.IsValid())
		{
			Self->DispatchAuthorizedAttempt(Op);
			return;
		}
		AppCheckAuthorizer->AttachAppCheckShared(Op->Spec.Service, Op->Spec.bLimitedUseAppCheck, Op->WorkingHttp, [WeakSelf, Op](const FEFBError& AppCheckError)
		{
			TSharedPtr<FEFBRestClient> InnerSelf = WeakSelf.Pin();
			if (!InnerSelf.IsValid() || Op->bFinished || InnerSelf->bShuttingDown)
			{
				return;
			}
			if (!AppCheckError.IsOk())
			{
				InnerSelf->ReleaseBreakerProbe(Op);
				FEFBRestResponse Resp;
				Resp.Error = AppCheckError;
				Resp.Error.WriteOutcome = EEFBWriteOutcome::NotApplied;
				Resp.Attempts = Op->TotalAttempts;
				Resp.ElapsedSeconds = static_cast<float>(FMath::Max(0.0, InnerSelf->Clock->NowMonotonicSeconds() - Op->StartTimeMonotonic));
				InnerSelf->CompleteOp(Op, MoveTemp(Resp), /*bDeferIfSync=*/true);
				return;
			}
			InnerSelf->DispatchAuthorizedAttempt(Op);
		});
	};

	if (!Authorizer.IsValid())
	{
		ProceedAppCheckAndDispatch();
		return;
	}

	Authorizer->AuthorizeShared(Op->Spec.Service, Op->WorkingHttp, [WeakSelf, Op, ProceedAppCheckAndDispatch = MoveTemp(ProceedAppCheckAndDispatch)](const FEFBError& AuthError) mutable
	{
		TSharedPtr<FEFBRestClient> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Op->bFinished || Self->bShuttingDown)
		{
			return;
		}

		if (!AuthError.IsOk())
		{
			Self->ReleaseBreakerProbe(Op);
			FEFBRestResponse Resp;
			Resp.Error = AuthError;
			Resp.Error.WriteOutcome = EEFBWriteOutcome::NotApplied;
			Resp.Attempts = Op->TotalAttempts;
			Resp.ElapsedSeconds = static_cast<float>(FMath::Max(0.0, Self->Clock->NowMonotonicSeconds() - Op->StartTimeMonotonic));
			Self->CompleteOp(Op, MoveTemp(Resp), /*bDeferIfSync=*/true);
			return;
		}

		ProceedAppCheckAndDispatch();
	});
}

void FEFBRestClient::DispatchAuthorizedAttempt(const TSharedRef<FRequestOp>& Op)
{
	if (Op->bFinished || bShuttingDown)
	{
		return;
	}

	Op->CapturedStreamPrefix.Reset();
	TWeakPtr<FEFBRestClient> WeakSelf = AsWeak();
	FEFHttpOperation::FCallbacks Callbacks;
	if (Op->Spec.OnStreamChunk)
	{
		Callbacks.OnStreamChunk = [Op](const uint8* Data, int32 NumBytes) -> bool
		{
			// Capture up to 4 KiB of the initial streaming body so 401/403 JSON errors on RTDB SSE
			// can be classified and refreshed cleanly (§7.1, §11.6).
			static constexpr int32 MaxCaptureBytes = 4096;
			if (Data && NumBytes > 0 && Op->CapturedStreamPrefix.Num() < MaxCaptureBytes)
			{
				const int32 ToCopy = FMath::Min(NumBytes, MaxCaptureBytes - Op->CapturedStreamPrefix.Num());
				Op->CapturedStreamPrefix.Append(Data, ToCopy);
			}
			return Op->Spec.OnStreamChunk ? Op->Spec.OnStreamChunk(Data, NumBytes) : false;
		};
	}
	Callbacks.OnProgress = Op->Spec.OnProgress;
	// Quota errors (429 / RESOURCE_EXHAUSTED naming quota) are repeated at most once (§11.3).
	Callbacks.ShouldRetry = [](const FEFHttpResponse& FailedResp, int32 AttemptNumber) -> bool
	{
		if (FailedResp.StatusCode == 429 && AttemptNumber >= 2)
		{
			const FString Text = EFHttp::GetResponseText(FailedResp);
			if (Text.Contains(TEXT("quota"), ESearchCase::IgnoreCase)
				|| Text.Contains(TEXT("RESOURCE_EXHAUSTED"), ESearchCase::IgnoreCase))
			{
				return false;
			}
		}
		return true;
	};
	Callbacks.OnComplete = [WeakSelf, Op](const FEFHttpResponse& HttpResponse)
	{
		TSharedPtr<FEFBRestClient> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Op->bFinished || Self->bShuttingDown)
		{
			return;
		}
		Op->ActiveHttpOp.Reset();
		Self->HandleHttpResponse(Op, HttpResponse);
	};
	Op->ActiveHttpOp = FEFHttpOperation::Start(*Op->WorkingHttp, MoveTemp(Callbacks));
}

void FEFBRestClient::HandleHttpResponse(const TSharedRef<FRequestOp>& Op, const FEFHttpResponse& HttpResponse)
{
	const int32 AttemptDelta = (HttpResponse.Result == EEFHttpResult::InvalidRequest) ? HttpResponse.Attempts : FMath::Max(1, HttpResponse.Attempts);
	Op->TotalAttempts += AttemptDelta;

	// Calibrate server clock from any response carrying a Date header (§11.12).
	if (Config.ServerClock.IsValid())
	{
		const FString DateHeader = FindHeaderCaseInsensitive(HttpResponse.Headers, TEXT("Date"));
		if (!DateHeader.IsEmpty())
		{
			Config.ServerClock->UpdateFromHttpDateHeader(DateHeader);
		}
	}

	const bool bStatusAccepted = HttpResponse.IsSuccess() || IsAcceptedStatus(Op->Spec, HttpResponse.StatusCode);

	// Selective pre-send ConnectionError retry for NonIdempotentWrite (§11.3).
	if (Op->Spec.RetryKind == EEFBRetryKind::NonIdempotentWrite
		&& HttpResponse.Result == EEFHttpResult::ConnectionError)
	{
		const int32 MaxRetries = Op->Spec.MaxRetriesOverride >= 0 ? Op->Spec.MaxRetriesOverride : Config.DefaultMaxRetries;
		if (Op->ManualRetryCount < MaxRetries)
		{
			++Op->ManualRetryCount;
			const float Delay = EFHttp::ComputeRetryDelay(Op->ManualRetryCount, Op->WorkingHttp->RetryDelaySeconds, 0.f);
			TWeakPtr<FEFBRestClient> WeakSelf = AsWeak();
			Op->RetryTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
				FTickerDelegate::CreateLambda([WeakSelf, Op](float)
				{
					Op->RetryTickerHandle.Reset();
					if (TSharedPtr<FEFBRestClient> Self = WeakSelf.Pin())
					{
						if (!Op->bFinished && !Self->bShuttingDown)
						{
							Self->PrepareAndDispatchAttempt(Op);
						}
					}
					return false;
				}),
				Delay);
			return;
		}
	}

	// Avoid decoding huge binary downloads (e.g. 64 MiB Storage files) into UTF-16 FString unless text is needed.
	FString ResponseText;
	const bool bNeedsText = !HttpResponse.Body.IsEmpty()
		|| !bStatusAccepted
		|| Op->Spec.bExpectJson
		|| Op->Spec.bIsCallable;
	if (bNeedsText)
	{
		if (!HttpResponse.Body.IsEmpty() || HttpResponse.BodyBytes.Num() > 0)
		{
			ResponseText = EFHttp::GetResponseText(HttpResponse);
		}
		else if (!bStatusAccepted && Op->CapturedStreamPrefix.Num() > 0)
		{
			const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Op->CapturedStreamPrefix.GetData()), Op->CapturedStreamPrefix.Num());
			ResponseText = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
		}
	}

	// Detect callable HTTP 200 JSON error bodies that signal UNAUTHENTICATED or App Check rejection (§7.1).
	bool bCallableAuthError = false;
	bool bCallableAppCheckError = false;
	if (Op->Spec.bIsCallable && bStatusAccepted && !ResponseText.IsEmpty())
	{
		const FEFBError ProbeErr = EFBErrorMapper::FromCallableResponse(HttpResponse.StatusCode, ResponseText);
		if (ProbeErr.HasCode(EFBResultCodes::AppCheckFailed))
		{
			bCallableAppCheckError = true;
		}
		else if (ProbeErr.HasCode(EFBResultCodes::Unauthenticated))
		{
			bCallableAuthError = true;
		}
	}

	// Single refresh-and-replay on 401/403 or callable UNAUTHENTICATED/App Check rejection (§7.1).
	if ((!bStatusAccepted && (HttpResponse.StatusCode == 401 || HttpResponse.StatusCode == 403))
		|| bCallableAppCheckError
		|| bCallableAuthError)
	{
		TSharedPtr<IEFBRequestAuthorizer> Authorizer = ResolveAuthorizer(Op->Spec);
		TSharedPtr<IEFBRequestAuthorizer> AppCheckAuthorizer = ResolveAppCheckAuthorizer(Op->Spec, Authorizer);
		const bool bAppCheckEligibleService = Op->Spec.bForceAppCheck || IEFBRequestAuthorizer::ServiceUsesAppCheck(Op->Spec.Service);
		const int32 OriginalStatus = HttpResponse.StatusCode;

		// 1. Check App Check rejection first (401/403 or callable JSON with App Check error body).
		const bool bIsAppCheckReject = bCallableAppCheckError
			|| EFBErrorMapper::IsAppCheckRejection(OriginalStatus, ResponseText);

		if (!Op->bRetriedAppCheck
			&& !Op->Spec.bSkipAppCheck
			&& !Op->Spec.bIsAdmin
			&& bAppCheckEligibleService
			&& AppCheckAuthorizer.IsValid()
			&& AppCheckAuthorizer->SupportsAppCheckRefresh()
			&& bIsAppCheckReject)
		{
			Op->bRetriedAppCheck = true;
			TWeakPtr<FEFBRestClient> WeakSelf = AsWeak();
			AppCheckAuthorizer->RefreshAppCheck(Op->Spec.bLimitedUseAppCheck, [WeakSelf, Op, OriginalStatus](const FEFBError& RefreshErr)
			{
				TSharedPtr<FEFBRestClient> Self = WeakSelf.Pin();
				if (!Self.IsValid() || Op->bFinished || Self->bShuttingDown)
				{
					return;
				}
				if (!RefreshErr.IsOk())
				{
					Self->ReleaseBreakerProbe(Op);
					FEFBRestResponse Resp;
					Resp.Error = FEFBError::Make(
						Op->Spec.Service,
						EFBResultCodes::AppCheckFailed,
						RefreshErr.Result.Message.IsEmpty() ? TEXT("App Check token refresh failed.") : RefreshErr.Result.Message,
						/*bInRetryable=*/false,
						OriginalStatus,
						TEXT("UNAUTHENTICATED"),
						TEXT("APP_CHECK_FAILED"),
						Op->Spec.bIsAdmin,
						EEFBWriteOutcome::NotApplied);
					Resp.StatusCode = OriginalStatus;
					Resp.Attempts = Op->TotalAttempts;
					Resp.ElapsedSeconds = static_cast<float>(FMath::Max(0.0, Self->Clock->NowMonotonicSeconds() - Op->StartTimeMonotonic));
					Self->EmitTrace(Op, Resp);
					Self->CompleteOp(Op, MoveTemp(Resp), /*bDeferIfSync=*/false);
					return;
				}
				Self->PrepareAndDispatchAttempt(Op);
			});
			return;
		}

		// 2. Check Auth credential expiration (401 or callable UNAUTHENTICATED).
		// Realtime Database returns 401 for rules denials too; only refresh if body signals expired/invalid token (§7.1).
		const bool bShouldRefreshAuth = (OriginalStatus == 401 || bCallableAuthError)
			&& !Op->bRetriedAuth
			&& Authorizer.IsValid()
			&& Authorizer->SupportsRefresh()
			&& !bIsAppCheckReject
			&& (Op->Spec.Service != EEFBService::Database || EFBErrorMapper::IsDatabaseTokenExpiredBody(ResponseText));

		if (bShouldRefreshAuth)
		{
			Op->bRetriedAuth = true;
			TWeakPtr<FEFBRestClient> WeakSelf = AsWeak();
			Authorizer->RefreshCredential([WeakSelf, Op, OriginalStatus](const FEFBError& RefreshErr)
			{
				TSharedPtr<FEFBRestClient> Self = WeakSelf.Pin();
				if (!Self.IsValid() || Op->bFinished || Self->bShuttingDown)
				{
					return;
				}
				if (!RefreshErr.IsOk())
				{
					Self->ReleaseBreakerProbe(Op);
					FEFBRestResponse Resp;
					Resp.Error = RefreshErr;
					Resp.Error.WriteOutcome = EEFBWriteOutcome::NotApplied;
					Resp.StatusCode = OriginalStatus;
					Resp.Attempts = Op->TotalAttempts;
					Resp.ElapsedSeconds = static_cast<float>(FMath::Max(0.0, Self->Clock->NowMonotonicSeconds() - Op->StartTimeMonotonic));
					Self->EmitTrace(Op, Resp);
					Self->CompleteOp(Op, MoveTemp(Resp), /*bDeferIfSync=*/false);
					return;
				}
				Self->PrepareAndDispatchAttempt(Op);
			});
			return;
		}
	}

	FEFBRestResponse Resp;
	Resp.StatusCode = HttpResponse.StatusCode;
	Resp.Body = HttpResponse.Body;
	Resp.BodyBytes = HttpResponse.BodyBytes;
	Resp.Headers = HttpResponse.Headers;
	Resp.ContentType = HttpResponse.ContentType;
	Resp.Attempts = Op->TotalAttempts;
	Resp.ElapsedSeconds = static_cast<float>(FMath::Max(0.0, Clock->NowMonotonicSeconds() - Op->StartTimeMonotonic));

	bool bBreakerFailure = false;
	bool bWasCancelled = false;

	if (bStatusAccepted)
	{
		// Captive-portal / proxy HTML 200 OK detection (§7.4).
		const bool bHasBody = !ResponseText.IsEmpty();
		if (Op->Spec.bExpectJson
			&& HttpResponse.StatusCode != 204
			&& HttpResponse.StatusCode != 304
			&& HttpResponse.StatusCode != 308
			&& bHasBody
			&& EFBRetryPolicy::LooksLikeCaptivePortalOrNonJson(ResponseText, HttpResponse.ContentType))
		{
			bBreakerFailure = true;
			Resp.Error = FEFBError::Make(
				Op->Spec.Service,
				EFBResultCodes::Unavailable,
				TEXT("Received non-JSON response (possible proxy or captive portal)."),
				/*bInRetryable=*/true,
				HttpResponse.StatusCode,
				TEXT("UNAVAILABLE"),
				TEXT("CAPTIVE_PORTAL_OR_NON_JSON"),
				Op->Spec.bIsAdmin,
				Op->Spec.bIsWrite ? EEFBWriteOutcome::Unknown : EEFBWriteOutcome::NotApplied);
		}
		else if (Op->Spec.bIsCallable)
		{
			// Callable functions can return HTTP 200 with an error body, or HTTP error with body status (§7.3).
			Resp.Error = EFBErrorMapper::FromCallableResponse(HttpResponse.StatusCode, ResponseText);
			if (!Resp.IsOk() && (Resp.Error.HasCode(EFBResultCodes::Unavailable)
				|| Resp.Error.HasCode(EFBResultCodes::ResourceExhausted)
				|| Resp.Error.HasCode(EFBResultCodes::DeadlineExceeded)))
			{
				bBreakerFailure = true;
			}
		}
		else
		{
			Resp.Error = FEFBError::Ok(Op->Spec.Service, Op->Spec.bIsAdmin);
		}
	}
	else if (HttpResponse.Result == EEFHttpResult::TimedOut)
	{
		bBreakerFailure = true;
		Resp.Error = FEFBError::TimedOut(
			Op->Spec.Service,
			Op->WorkingHttp->TimeoutSeconds,
			Op->Spec.bIsAdmin,
			Op->Spec.bIsWrite ? EEFBWriteOutcome::Unknown : EEFBWriteOutcome::NotApplied);
	}
	else if (HttpResponse.Result == EEFHttpResult::ConnectionError)
	{
		bBreakerFailure = true;
		Resp.Error = FEFBError::Make(
			Op->Spec.Service,
			EFBResultCodes::Unavailable,
			HttpResponse.ErrorMessage.IsEmpty() ? TEXT("Network connection failed.") : EFBLog::SanitizeForLog(HttpResponse.ErrorMessage),
			/*bInRetryable=*/true,
			0,
			TEXT("UNAVAILABLE"),
			TEXT("CONNECTION_ERROR"),
			Op->Spec.bIsAdmin,
			Op->Spec.bIsWrite ? EEFBWriteOutcome::Unknown : EEFBWriteOutcome::NotApplied);
	}
	else if (HttpResponse.Result == EEFHttpResult::Cancelled)
	{
		bWasCancelled = true;
		Resp.Error = FEFBError::Cancelled(Op->Spec.Service, Op->Spec.bIsAdmin);
	}
	else if (HttpResponse.Result == EEFHttpResult::InvalidRequest)
	{
		Resp.Error = FEFBError::InvalidArgument(
			Op->Spec.Service,
			HttpResponse.ErrorMessage.IsEmpty() ? TEXT("Invalid HTTP request.") : EFBLog::SanitizeForLog(HttpResponse.ErrorMessage),
			Op->Spec.bIsAdmin);
	}
	else
	{
		bBreakerFailure = EFBRetryPolicy::CountsForCircuitBreaker(HttpResponse.Result, HttpResponse.StatusCode);
		if (Op->Spec.bIsCallable)
		{
			Resp.Error = EFBErrorMapper::FromCallableResponse(HttpResponse.StatusCode, ResponseText);
			if (!Resp.IsOk() && (Resp.Error.HasCode(EFBResultCodes::Unavailable)
				|| Resp.Error.HasCode(EFBResultCodes::ResourceExhausted)
				|| Resp.Error.HasCode(EFBResultCodes::DeadlineExceeded)))
			{
				bBreakerFailure = true;
			}
		}
		else
		{
			Resp.Error = EFBErrorMapper::FromRestResponse(
				Op->Spec.Service,
				HttpResponse.StatusCode,
				ResponseText,
				Op->Spec.bIsAdmin,
				Op->Spec.bIsWrite);
		}
	}

	// Update per-service circuit breaker (§11.10).
	if (!Op->Spec.bBypassCircuitBreaker)
	{
		if (bWasCancelled)
		{
			ReleaseBreakerProbe(Op);
		}
		else
		{
			FEFBCircuitBreaker& Breaker = GetCircuitBreaker(Op->Spec.Service);
			Op->bIsBreakerProbe = false;
			if (Resp.IsOk())
			{
				Breaker.RecordSuccess();
			}
			else
			{
				Breaker.RecordFailure(bBreakerFailure);
			}
		}
	}

	EmitTrace(Op, Resp);
	CompleteOp(Op, MoveTemp(Resp), /*bDeferIfSync=*/false);
}

void FEFBRestClient::EmitTrace(const TSharedRef<FRequestOp>& Op, const FEFBRestResponse& Resp) const
{
	const FString TracePath = Op->Spec.TracePathTemplate.IsEmpty()
		? EFBLog::MakePathTemplate(Op->Spec.Http.Url)
		: Op->Spec.TracePathTemplate;
	EFBLog::TraceRequest(
		ServiceNameForTrace(Op->Spec.Service),
		*EFHttp::GetVerbString(*Op->WorkingHttp),
		TracePath,
		Resp.StatusCode,
		Resp.ElapsedSeconds,
		FMath::Max(0, Resp.Attempts - 1));
}

void FEFBRestClient::ReleaseBreakerProbe(const TSharedRef<FRequestOp>& Op)
{
	if (Op->bIsBreakerProbe && !Op->Spec.bBypassCircuitBreaker)
	{
		Op->bIsBreakerProbe = false;
		GetCircuitBreaker(Op->Spec.Service).CancelProbe();
	}
}

void FEFBRestClient::CompleteOp(const TSharedRef<FRequestOp>& Op, FEFBRestResponse Response, bool bDeferIfSync)
{
	if (Op->bFinished)
	{
		return;
	}
	Op->bFinished = true;

	if (Op->RetryTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(Op->RetryTickerHandle);
		Op->RetryTickerHandle.Reset();
	}
	ActiveOps.Remove(Op->Id);
	ReleaseOpSlotAndAdvanceWriteQueue(Op);

	if (!Op->OnComplete)
	{
		return;
	}

	FOnRestComplete Callback = MoveTemp(Op->OnComplete);
	if (bDeferIfSync)
	{
		// Track deferred delivery on this client so Cancel()/Shutdown() remove or flush it cleanly (§11.1).
		const int64 OpId = Op->Id;
		FDeferredDelivery& Delivery = DeferredDeliveries.Add(OpId);
		Delivery.Callback = MoveTemp(Callback);
		Delivery.Response = MoveTemp(Response);

		TWeakPtr<FEFBRestClient> WeakSelf = AsWeak();
		Delivery.TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda([WeakSelf, OpId](float)
			{
				if (TSharedPtr<FEFBRestClient> Self = WeakSelf.Pin())
				{
					FDeferredDelivery Moved;
					if (Self->DeferredDeliveries.RemoveAndCopyValue(OpId, Moved))
					{
						if (Moved.Callback)
						{
							Moved.Callback(Moved.Response);
						}
					}
				}
				return false;
			}),
			0.f);
	}
	else
	{
		Callback(Response);
	}
}

void FEFBRestClient::ReleaseOpSlotAndAdvanceWriteQueue(const TSharedRef<FRequestOp>& Op)
{
	if (Op->bUsesConcurrencySlot)
	{
		Op->bUsesConcurrencySlot = false;
		InFlightCount = FMath::Max(0, InFlightCount - 1);
	}

	if (Op->bInWriteQueue && !Op->Spec.WriteOrderKey.IsEmpty())
	{
		Op->bInWriteQueue = false;
		if (TArray<TSharedRef<FRequestOp>>* KeyQueue = WriteKeyQueues.Find(Op->Spec.WriteOrderKey))
		{
			const int32 Index = KeyQueue->IndexOfByKey(Op);
			if (Index != INDEX_NONE)
			{
				KeyQueue->RemoveAt(Index);
				if (KeyQueue->Num() == 0)
				{
					WriteKeyQueues.Remove(Op->Spec.WriteOrderKey);
				}
				else if (Index == 0 && !bShuttingDown)
				{
					// Previous head finished; promote the next write on the same key.
					EnqueueReady((*KeyQueue)[0]);
				}
			}
		}
	}

	PumpReadyQueue();
}

bool FEFBRestClient::IsAcceptedStatus(const FEFBRestRequest& Spec, int32 StatusCode) const
{
	if (Spec.bAllowResumable308 && StatusCode == 308)
	{
		return true;
	}
	if (Spec.bAccept304NotModified && StatusCode == 304)
	{
		return true;
	}
	return Spec.AcceptedStatusCodes.Contains(StatusCode);
}

TSharedPtr<IEFBRequestAuthorizer> FEFBRestClient::ResolveAuthorizer(const FEFBRestRequest& Spec) const
{
	return Spec.AuthorizerOverride.IsValid() ? Spec.AuthorizerOverride : Config.DefaultAuthorizer;
}

TSharedPtr<IEFBRequestAuthorizer> FEFBRestClient::ResolveAppCheckAuthorizer(const FEFBRestRequest& Spec, const TSharedPtr<IEFBRequestAuthorizer>& PrimaryAuthorizer) const
{
	if (PrimaryAuthorizer.IsValid() && PrimaryAuthorizer->SupportsAppCheckRefresh())
	{
		return PrimaryAuthorizer;
	}
	if (Config.DefaultAuthorizer.IsValid() && Config.DefaultAuthorizer->SupportsAppCheckRefresh())
	{
		return Config.DefaultAuthorizer;
	}
	return PrimaryAuthorizer;
}

void FEFBRestClient::StripAuthFromHttpRequest(FEFHttpRequest& Http, bool bStripAuth, bool bStripAppCheck) const
{
	if (bStripAuth)
	{
		RemoveHeaderCaseInsensitive(Http.Headers, TEXT("Authorization"));
		Http.QueryParameters.Remove(TEXT("auth"));
		Http.QueryParameters.Remove(TEXT("access_token"));
	}
	if (bStripAppCheck)
	{
		RemoveHeaderCaseInsensitive(Http.Headers, TEXT("X-Firebase-AppCheck"));
		Http.QueryParameters.Remove(TEXT("ac"));
	}
}
