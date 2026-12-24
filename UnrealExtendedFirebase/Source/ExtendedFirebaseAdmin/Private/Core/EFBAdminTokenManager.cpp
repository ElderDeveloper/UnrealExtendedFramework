// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Core/EFBAdminTokenManager.h"

#include "Crypto/EFBJwt.h"
#include "Dom/JsonObject.h"
#include "EFBJwtDecode.h"
#include "EFBLog.h"
#include "EFBRestEndpoints.h"
#include "Http/EFHttpClient.h"
#include "Misc/Base64.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include <atomic>

namespace EFBAdminTokenManagerPrivate
{
	// Process-wide GCE metadata server reachability probe (§9.2): 0 = unprobed, 1 = reachable, -1 = unreachable.
	static std::atomic<int32> GMetadataProbeState{ 0 };
	FString SerializeCompactJson(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Obj, Writer);
		return Out;
	}

	const TCHAR* SourceToString(EEFBAdminCredentialSource Source)
	{
		switch (Source)
		{
		case EEFBAdminCredentialSource::CommandLine:     return TEXT("CommandLine");
		case EEFBAdminCredentialSource::EnvironmentJson: return TEXT("EnvironmentJson");
		case EEFBAdminCredentialSource::EnvironmentFile: return TEXT("EnvironmentFile");
		case EEFBAdminCredentialSource::MetadataServer:  return TEXT("MetadataServer");
		case EEFBAdminCredentialSource::CredentialStore: return TEXT("CredentialStore");
		case EEFBAdminCredentialSource::Emulator:        return TEXT("Emulator");
		default: return TEXT("Auto");
		}
	}

	/** Admin authorizer sending Authorization: Bearer <token> in header for all services (including RTDB, §7.1/R20). */
	class FEFBAdminAuthorizer final : public IEFBRequestAuthorizer
	{
	public:
		explicit FEFBAdminAuthorizer(TWeakPtr<FEFBAdminTokenManager> InManager)
			: WeakManager(MoveTemp(InManager))
		{
		}

		virtual void Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady) override
		{
			TSharedPtr<FEFBAdminTokenManager> Manager = WeakManager.Pin();
			if (!Manager.IsValid())
			{
				if (OnReady) OnReady(FEFBError::Cancelled(Service, true));
				return;
			}

			Manager->GetAccessToken(false, [Service, &Request, OnReady = MoveTemp(OnReady)](const FEFBError& Err, const FString& Token) mutable
			{
				if (!Err.IsOk())
				{
					if (OnReady) OnReady(Err);
					return;
				}
				if (!Token.IsEmpty())
				{
					Request.Headers.Add(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *Token));
				}
				if (OnReady) OnReady(FEFBError::Ok(Service, true));
			});
		}

		virtual bool SupportsRefresh() const override { return true; }

		virtual void RefreshCredential(TFunction<void(const FEFBError& Error)> OnRefreshed) override
		{
			TSharedPtr<FEFBAdminTokenManager> Manager = WeakManager.Pin();
			if (!Manager.IsValid())
			{
				if (OnRefreshed) OnRefreshed(FEFBError::Cancelled(EEFBService::Admin, true));
				return;
			}
			Manager->GetAccessToken(true, [OnRefreshed = MoveTemp(OnRefreshed)](const FEFBError& Err, const FString&) mutable
			{
				if (OnRefreshed) OnRefreshed(Err);
			});
		}

	private:
		TWeakPtr<FEFBAdminTokenManager> WeakManager;
	};
}

TArray<FString> FEFBAdminTokenManager::GetDefaultOAuthScopes()
{
	return {
		TEXT("https://www.googleapis.com/auth/cloud-platform"),
		TEXT("https://www.googleapis.com/auth/datastore"),
		TEXT("https://www.googleapis.com/auth/devstorage.read_write"),
		TEXT("https://www.googleapis.com/auth/firebase"),
		TEXT("https://www.googleapis.com/auth/firebase.database"),
		TEXT("https://www.googleapis.com/auth/firebase.messaging"),
		TEXT("https://www.googleapis.com/auth/identitytoolkit"),
		TEXT("https://www.googleapis.com/auth/userinfo.email")
	};
}

void FEFBAdminTokenManager::ResetMetadataProbeForTesting()
{
	EFBAdminTokenManagerPrivate::GMetadataProbeState.store(0, std::memory_order_release);
}

FEFBAdminTokenManager::FEFBAdminTokenManager(
	const FEFBServiceAccountInfo& InCredential,
	const TArray<FString>& InScopes,
	double InRefreshMarginSeconds,
	TSharedPtr<IEFBClock> InClock,
	TSharedPtr<FEFBServerClock> InServerClock)
	: Credential(InCredential)
	, Scopes(InScopes.Num() > 0 ? InScopes : GetDefaultOAuthScopes())
	, RefreshMarginSeconds(FMath::Clamp(InRefreshMarginSeconds, 30.0, 1800.0))
	, Clock(InClock.IsValid() ? InClock.ToSharedRef() : FEFBServerClock::GetDefaultClock())
	, ServerClock(InServerClock.IsValid() ? InServerClock.ToSharedRef() : MakeShared<FEFBServerClock>(Clock))
	, TokenHttpClient(MakeShared<FEFBRestClient>(FEFBRestClientConfig{
		InCredential.ProjectId,
		FEFBEmulatorConfig(),
		MakeShared<FEFBNullAuthorizer>(),
		Clock,
		ServerClock,
		8,
		1,
		15.f,
		5,
		30.0,
		true
	}))
{
}

FEFBAdminTokenManager::~FEFBAdminTokenManager()
{
	Shutdown();
}

void FEFBAdminTokenManager::Shutdown()
{
	if (bShuttingDown)
	{
		return;
	}
	bShuttingDown = true;
	UnregisterStatusReporter();
	TokenHttpClient->Shutdown();

	TArray<FOnTokenComplete> Waiters = MoveTemp(PendingAccessTokenWaiters);
	PendingAccessTokenWaiters.Reset();
	for (FOnTokenComplete& Cb : Waiters)
	{
		if (Cb)
		{
			Cb(FEFBError::Cancelled(EEFBService::Admin, true), FString());
		}
	}

	TMap<FString, TArray<FOnTokenComplete>> IdWaiters = MoveTemp(PendingGoogleIdTokenWaiters);
	PendingGoogleIdTokenWaiters.Reset();
	for (auto& Pair : IdWaiters)
	{
		for (FOnTokenComplete& Cb : Pair.Value)
		{
			if (Cb)
			{
				Cb(FEFBError::Cancelled(EEFBService::Admin, true), FString());
			}
		}
	}
}

void FEFBAdminTokenManager::RegisterStatusReporter()
{
	if (StatusHandle != 0)
	{
		return;
	}
	TWeakPtr<FEFBAdminTokenManager> WeakSelf = AsWeak();
	StatusHandle = FEFServiceStatusRegistry::Register(TEXT("FirebaseAdmin"), [WeakSelf]() -> FEFServiceStatus
	{
		if (TSharedPtr<FEFBAdminTokenManager> Self = WeakSelf.Pin())
		{
			return Self->BuildStatus();
		}
		FEFServiceStatus St;
		St.Service = TEXT("FirebaseAdmin");
		St.State = EEFServiceState::Unavailable;
		St.Summary = TEXT("Admin manager released");
		return St;
	});
}

void FEFBAdminTokenManager::UnregisterStatusReporter()
{
	if (StatusHandle != 0)
	{
		FEFServiceStatusRegistry::Unregister(StatusHandle);
		StatusHandle = 0;
	}
}

FEFServiceStatus FEFBAdminTokenManager::BuildStatus() const
{
	FEFServiceStatus St;
	St.Service = TEXT("FirebaseAdmin");

	if (!EFBJwt::IsAdminCompiledIn())
	{
		St.State = EEFServiceState::Unavailable;
		St.Summary = TEXT("Compiled out of this build configuration");
		return St;
	}

	if (!Credential.IsValid())
	{
		St.State = EEFServiceState::NotConfigured;
		St.Summary = TEXT("No Admin credentials configured");
		return St;
	}

	St.Details.Add(TEXT("CredentialSource"), EFBAdminTokenManagerPrivate::SourceToString(Credential.ResolvedSource));
	St.Details.Add(TEXT("ProjectId"), Credential.ProjectId.IsEmpty() ? TEXT("(none)") : Credential.ProjectId);
	if (Credential.bEmulator)
	{
		St.State = EEFServiceState::Ready;
		St.Summary = FString::Printf(TEXT("Emulator mode (%s)"), *Credential.ProjectId);
		return St;
	}

	if (AccessTokenCache.ExpiresAtUtc.GetTicks() > 0)
	{
		St.Details.Add(TEXT("TokenExpiresUtc"), AccessTokenCache.ExpiresAtUtc.ToIso8601());
	}
	if (!AccessTokenCache.GrantedScopes.IsEmpty())
	{
		St.Details.Add(TEXT("Scopes"), AccessTokenCache.GrantedScopes);
	}
	if (!LastErrorSummary.IsEmpty())
	{
		St.Details.Add(TEXT("LastError"), LastErrorSummary);
	}

	if (ConsecutiveFailures > 0 && AccessTokenCache.Value.IsEmpty())
	{
		St.State = EEFServiceState::Error;
		St.Summary = FString::Printf(TEXT("Token exchange failing (%s)"), *LastErrorSummary);
	}
	else if (ConsecutiveFailures > 0)
	{
		St.State = EEFServiceState::Degraded;
		St.Summary = FString::Printf(TEXT("Degraded (%s)"), *Credential.ProjectId);
	}
	else if (!AccessTokenCache.Value.IsEmpty())
	{
		St.State = EEFServiceState::Ready;
		St.Summary = FString::Printf(TEXT("Ready (%s via %s)"), *Credential.ProjectId, EFBAdminTokenManagerPrivate::SourceToString(Credential.ResolvedSource));
	}
	else
	{
		St.State = EEFServiceState::Starting;
		St.Summary = FString::Printf(TEXT("Configured (%s via %s)"), *Credential.ProjectId, EFBAdminTokenManagerPrivate::SourceToString(Credential.ResolvedSource));
	}

	// Never expose tokens or private_key_id (§9.3)
	return St;
}

TSharedRef<IEFBRequestAuthorizer> FEFBAdminTokenManager::CreateAuthorizer()
{
	return MakeShared<EFBAdminTokenManagerPrivate::FEFBAdminAuthorizer>(AsWeak());
}

void FEFBAdminTokenManager::GetAccessToken(bool bForceRefresh, FOnTokenComplete OnComplete)
{
	if (bShuttingDown)
	{
		if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Admin, true), FString());
		return;
	}

	if (!EFBJwt::IsAdminCompiledIn())
	{
		if (OnComplete) OnComplete(FEFBError::NotAvailable(EEFBService::Admin, TEXT("ExtendedFirebaseAdmin is compiled out of this target."), true), FString());
		return;
	}

	if (Credential.bEmulator)
	{
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Admin, true), TEXT("owner"));
		return;
	}

	const double NowMono = Clock->NowMonotonicSeconds();
	const double EffectiveMargin = FMath::Min(RefreshMarginSeconds, FMath::Max(10.0, AccessTokenCache.ExpiresInSeconds * 0.5));
	const bool bNotExpiredUtc = AccessTokenCache.ExpiresAtUtc.GetTicks() == 0
		|| (Clock->NowUtc() + FTimespan::FromSeconds(EffectiveMargin) < AccessTokenCache.ExpiresAtUtc);
	if (!bForceRefresh && !AccessTokenCache.Value.IsEmpty()
		&& NowMono < (AccessTokenCache.ExpiresAtMonotonic - EffectiveMargin)
		&& bNotExpiredUtc)
	{
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Admin, true), AccessTokenCache.Value);
		return;
	}

	if (!bForceRefresh && NowMono < BackoffUntilMonotonic)
	{
		if (OnComplete)
		{
			OnComplete(FEFBError::Make(EEFBService::Admin, EFBResultCodes::Unavailable,
				TEXT("Admin OAuth2 token exchange is in backoff after recent failure."), true, 0, TEXT("UNAVAILABLE"), TEXT("TOKEN_BACKOFF"), true), FString());
		}
		return;
	}

	PendingAccessTokenWaiters.Add(MoveTemp(OnComplete));
	if (bAccessTokenRefreshInFlight)
	{
		return;
	}

	bAccessTokenRefreshInFlight = true;
	StartAccessTokenRefresh(/*bClockRetryAttempt=*/false);
}

void FEFBAdminTokenManager::StartAccessTokenRefresh(bool bClockRetryAttempt)
{
	if (Credential.HasPrivateKey())
	{
		ExchangeServiceAccountJwt(bClockRetryAttempt);
	}
	else if (Credential.bKeyless)
	{
		FetchMetadataAccessToken();
	}
	else
	{
		FinishAccessTokenRefresh(FEFBError::NotConfigured(EEFBService::Admin, TEXT("No service account key or metadata server configured."), true), FString(), 0);
	}
}

void FEFBAdminTokenManager::ExchangeServiceAccountJwt(bool bClockRetryAttempt)
{
	const int64 NowUnix = ServerClock->HasServerEstimate()
		? ServerClock->NowServerUnixSeconds()
		: Clock->NowUtc().ToUnixTimestamp();

	const FString TokenUri = Credential.TokenUri.IsEmpty() ? EFBRestEndpoints::OAuth2TokenUrl() : Credential.TokenUri;

	const TSharedRef<FJsonObject> Claims = MakeShared<FJsonObject>();
	Claims->SetStringField(TEXT("iss"), Credential.ClientEmail);
	Claims->SetStringField(TEXT("scope"), FString::Join(Scopes, TEXT(" ")));
	Claims->SetStringField(TEXT("aud"), TokenUri);
	Claims->SetNumberField(TEXT("iat"), static_cast<double>(NowUnix));
	Claims->SetNumberField(TEXT("exp"), static_cast<double>(NowUnix + 3600));

	FString SignedJwt;
	FEFBError SignErr;
	if (!EFBJwt::SignJwtRs256(EFBAdminTokenManagerPrivate::SerializeCompactJson(Claims), Credential.PrivateKeyPem, Credential.PrivateKeyId, SignedJwt, SignErr))
	{
		FinishAccessTokenRefresh(SignErr, FString(), 0);
		return;
	}

	TMap<FString, FString> FormFields;
	FormFields.Add(TEXT("grant_type"), TEXT("urn:ietf:params:oauth:grant-type:jwt-bearer"));
	FormFields.Add(TEXT("assertion"), SignedJwt);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Admin;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.bBypassCircuitBreaker = true;
	Req.AuthorizerOverride = MakeShared<FEFBNullAuthorizer>();
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = TokenUri;
	Req.Http.ContentType = TEXT("application/x-www-form-urlencoded");
	Req.Http.Body = EFHttp::BuildFormBody(FormFields);
	Req.TracePathTemplate = TEXT("/oauth2/token");

	TWeakPtr<FEFBAdminTokenManager> WeakSelf = AsWeak();
	TokenHttpClient->Send(Req, [WeakSelf, bClockRetryAttempt](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBAdminTokenManager> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Self->bShuttingDown)
		{
			return;
		}

		if (!Resp.IsOk())
		{
			// Clock-skew self-heal: invalid_grant mentioning iat/exp re-signs ONCE with Date header offset (§9.3, §11.12).
			const bool bClockError = !bClockRetryAttempt
				&& Resp.Error.Reason.Equals(TEXT("invalid_grant"), ESearchCase::IgnoreCase)
				&& (Resp.Body.Contains(TEXT("iat"), ESearchCase::IgnoreCase)
					|| Resp.Body.Contains(TEXT("exp"), ESearchCase::IgnoreCase)
					|| Resp.Body.Contains(TEXT("clock"), ESearchCase::IgnoreCase)
					|| Resp.Body.Contains(TEXT("future"), ESearchCase::IgnoreCase)
					|| Resp.Body.Contains(TEXT("expired"), ESearchCase::IgnoreCase));

			const FString DateHeader = Resp.GetHeader(TEXT("Date"));
			if (bClockError && !DateHeader.IsEmpty() && Self->ServerClock->UpdateFromHttpDateHeader(DateHeader))
			{
				UE_LOG(LogExtendedFirebaseAdmin, Warning, TEXT("OAuth2 token exchange returned invalid_grant (clock skew %.1fs); re-signing once with server clock."), Self->ServerClock->GetOffsetSeconds());
				Self->ExchangeServiceAccountJwt(/*bClockRetryAttempt=*/true);
				return;
			}

			Self->FinishAccessTokenRefresh(Resp.Error, FString(), 0);
			return;
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			Self->FinishAccessTokenRefresh(FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Invalid JSON from OAuth2 token endpoint."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FString(), 0);
			return;
		}

		FString AccessToken;
		double ExpiresIn = 3600.0;
		FString GrantedScope;
		Root->TryGetStringField(TEXT("access_token"), AccessToken);
		Root->TryGetNumberField(TEXT("expires_in"), ExpiresIn);
		Root->TryGetStringField(TEXT("scope"), GrantedScope);

		if (AccessToken.IsEmpty())
		{
			Self->FinishAccessTokenRefresh(FEFBError::Make(EEFBService::Admin, EFBResultCodes::Unauthenticated, TEXT("OAuth2 response missing access_token."), false, Resp.StatusCode, TEXT("UNAUTHENTICATED"), FString(), true), FString(), 0);
			return;
		}

		Self->FinishAccessTokenRefresh(FEFBError::Ok(EEFBService::Admin, true), AccessToken, FMath::Max<int64>(60, FMath::RoundToInt64(ExpiresIn)), GrantedScope);
	});
}

void FEFBAdminTokenManager::FetchMetadataAccessToken()
{
	if (EFBAdminTokenManagerPrivate::GMetadataProbeState.load(std::memory_order_acquire) < 0)
	{
		FinishAccessTokenRefresh(FEFBError::NotAvailable(EEFBService::Admin, TEXT("Google Cloud metadata server is unreachable on this host."), true), FString(), 0);
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Admin;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::NonIdempotentWrite;
	Req.bBypassCircuitBreaker = true;
	Req.AuthorizerOverride = MakeShared<FEFBNullAuthorizer>();
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::MetadataAccessTokenUrl(FString::Join(Scopes, TEXT(",")));
	Req.Http.Headers.Add(TEXT("Metadata-Flavor"), TEXT("Google"));
	Req.Http.TimeoutSeconds = 2.0f; // 2-second metadata probe timeout (§9.2)
	Req.TracePathTemplate = TEXT("/metadata/token");

	TWeakPtr<FEFBAdminTokenManager> WeakSelf = AsWeak();
	TokenHttpClient->Send(Req, [WeakSelf](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBAdminTokenManager> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Self->bShuttingDown)
		{
			return;
		}

		if (!Resp.IsOk())
		{
			// Only mark unreachable on the initial probe (never flip reachable -> unreachable on a transient error).
			int32 ExpectedUnprobed = 0;
			EFBAdminTokenManagerPrivate::GMetadataProbeState.compare_exchange_strong(ExpectedUnprobed, -1, std::memory_order_acq_rel);
			Self->FinishAccessTokenRefresh(Resp.Error, FString(), 0);
			return;
		}

		EFBAdminTokenManagerPrivate::GMetadataProbeState.store(1, std::memory_order_release);
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			Self->FinishAccessTokenRefresh(FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Invalid JSON from metadata server."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FString(), 0);
			return;
		}

		FString AccessToken;
		double ExpiresIn = 3600.0;
		Root->TryGetStringField(TEXT("access_token"), AccessToken);
		Root->TryGetNumberField(TEXT("expires_in"), ExpiresIn);
		if (AccessToken.IsEmpty())
		{
			Self->FinishAccessTokenRefresh(FEFBError::Make(EEFBService::Admin, EFBResultCodes::Unauthenticated, TEXT("Metadata response missing access_token."), false, Resp.StatusCode, TEXT("UNAUTHENTICATED"), FString(), true), FString(), 0);
			return;
		}

		Self->FinishAccessTokenRefresh(FEFBError::Ok(EEFBService::Admin, true), AccessToken, FMath::Max<int64>(60, FMath::RoundToInt64(ExpiresIn)));
	});
}

void FEFBAdminTokenManager::FinishAccessTokenRefresh(const FEFBError& Error, const FString& Token, int64 ExpiresInSeconds, const FString& GrantedScopes)
{
	bAccessTokenRefreshInFlight = false;

	if (Error.IsOk())
	{
		ConsecutiveFailures = 0;
		BackoffUntilMonotonic = 0.0;
		LastErrorSummary.Reset();

		const double NowMono = Clock->NowMonotonicSeconds();
		AccessTokenCache.Value = Token;
		AccessTokenCache.ExpiresInSeconds = static_cast<double>(ExpiresInSeconds);
		AccessTokenCache.ExpiresAtMonotonic = NowMono + static_cast<double>(ExpiresInSeconds);
		AccessTokenCache.ExpiresAtUtc = Clock->NowUtc() + FTimespan::FromSeconds(static_cast<double>(ExpiresInSeconds));
		if (!GrantedScopes.IsEmpty())
		{
			AccessTokenCache.GrantedScopes = GrantedScopes;
		}
	}
	else
	{
		++ConsecutiveFailures;
		LastErrorSummary = Error.Result.Code;
		const double Delay = FMath::Min(60.0, 2.0 * FMath::Pow(2.0, static_cast<double>(FMath::Min(ConsecutiveFailures - 1, 5))));
		BackoffUntilMonotonic = Clock->NowMonotonicSeconds() + Delay;
	}

	TArray<FOnTokenComplete> Waiters = MoveTemp(PendingAccessTokenWaiters);
	PendingAccessTokenWaiters.Reset();
	for (FOnTokenComplete& Cb : Waiters)
	{
		if (Cb)
		{
			Cb(Error, Token);
		}
	}
}

void FEFBAdminTokenManager::ResolveServiceAccountEmail(TFunction<void(const FEFBError& Error, const FString& Email)> OnComplete)
{
	if (bShuttingDown)
	{
		if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Admin, true), FString());
		return;
	}

	if (!Credential.ClientEmail.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Admin, true), Credential.ClientEmail);
		return;
	}

#if !UE_BUILD_SHIPPING
	if (Credential.bEmulator)
	{
		const FString Proj = Credential.ProjectId.IsEmpty() ? TEXT("demo-project") : Credential.ProjectId;
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Admin, true), FString::Printf(TEXT("firebase-auth-emulator@%s.iam.gserviceaccount.com"), *Proj));
		return;
	}
#endif

	if (!Credential.bKeyless)
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Admin, TEXT("ServiceAccountEmail is required for keyless IAM signing."), true), FString());
		return;
	}

	if (EFBAdminTokenManagerPrivate::GMetadataProbeState.load(std::memory_order_acquire) < 0)
	{
		if (OnComplete) OnComplete(FEFBError::NotAvailable(EEFBService::Admin, TEXT("Google Cloud metadata server is unreachable on this host."), true), FString());
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Admin;
	Req.bIsAdmin = true;
	Req.bExpectJson = false;
	Req.bBypassCircuitBreaker = true;
	Req.AuthorizerOverride = MakeShared<FEFBNullAuthorizer>();
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::MetadataServiceAccountEmailUrl();
	Req.Http.Headers.Add(TEXT("Metadata-Flavor"), TEXT("Google"));
	Req.Http.TimeoutSeconds = 2.0f;

	TWeakPtr<FEFBAdminTokenManager> WeakSelf = AsWeak();
	TokenHttpClient->Send(Req, [WeakSelf, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		TSharedPtr<FEFBAdminTokenManager> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Self->bShuttingDown)
		{
			if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Admin, true), FString());
			return;
		}
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FString());
			return;
		}
		const FString Email = Resp.Body.TrimStartAndEnd();
		if (Email.IsEmpty())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Metadata server returned empty service account email."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FString());
			return;
		}
		Self->Credential.ClientEmail = Email;
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Admin, true), Self->Credential.ClientEmail);
	});
}

void FEFBAdminTokenManager::SignJwtPayload(const FString& PayloadJson, TFunction<void(const FEFBError& Error, const FString& SignedJwt)> OnComplete)
{
	if (bShuttingDown)
	{
		if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Admin, true), FString());
		return;
	}
	if (Credential.HasPrivateKey())
	{
		FString SignedJwt;
		FEFBError Err;
		EFBJwt::SignJwtRs256(PayloadJson, Credential.PrivateKeyPem, Credential.PrivateKeyId, SignedJwt, Err);
		if (OnComplete) OnComplete(Err, SignedJwt);
		return;
	}

#if !UE_BUILD_SHIPPING
	if (Credential.bEmulator)
	{
		// Auth Emulator accepts unsigned alg:none custom tokens (matching firebase-admin emulator behavior; compiled out of Shipping).
		const FString UnsignedJwt = EFBJwtDecode::Base64UrlEncodeString(TEXT("{\"alg\":\"none\",\"typ\":\"JWT\"}"))
			+ TEXT(".") + EFBJwtDecode::Base64UrlEncodeString(PayloadJson) + TEXT(".");
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Admin, true), UnsignedJwt);
		return;
	}
#endif

	if (!Credential.bKeyless)
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Admin, TEXT("No signing key or keyless service account available."), true), FString());
		return;
	}

	TWeakPtr<FEFBAdminTokenManager> WeakSelf = AsWeak();
	ResolveServiceAccountEmail([WeakSelf, PayloadJson, OnComplete = MoveTemp(OnComplete)](const FEFBError& EmailErr, const FString& Email) mutable
	{
		TSharedPtr<FEFBAdminTokenManager> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Self->bShuttingDown)
		{
			if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Admin, true), FString());
			return;
		}
		if (!EmailErr.IsOk())
		{
			if (OnComplete) OnComplete(EmailErr, FString());
			return;
		}

		const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
		Body->SetStringField(TEXT("payload"), PayloadJson);

		FEFBRestRequest Req;
		Req.Service = EEFBService::Admin;
		Req.bIsAdmin = true;
		Req.RetryKind = EEFBRetryKind::SafeRead;
		Req.AuthorizerOverride = Self->CreateAuthorizer();
		Req.Http.Verb = EEFHttpVerb::Post;
		Req.Http.Url = EFBRestEndpoints::IamSignJwtUrl(Email);
		Req.Http.Body = EFBAdminTokenManagerPrivate::SerializeCompactJson(Body);

		Self->TokenHttpClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
		{
			if (!Resp.IsOk())
			{
				if (OnComplete) OnComplete(Resp.Error, FString());
				return;
			}
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
			FString SignedJwt;
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("signedJwt"), SignedJwt) || SignedJwt.IsEmpty())
			{
				if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("IAM signJwt response missing signedJwt."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FString());
				return;
			}
			if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Admin, true), SignedJwt);
		});
	});
}

void FEFBAdminTokenManager::SignBlob(const TArray<uint8>& PayloadBytes, TFunction<void(const FEFBError& Error, const TArray<uint8>& SignatureBytes)> OnComplete)
{
	if (bShuttingDown)
	{
		if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Admin, true), {});
		return;
	}
	if (Credential.HasPrivateKey())
	{
		TArray<uint8> Sig;
		FEFBError Err;
		EFBJwt::SignBytesRs256(PayloadBytes.GetData(), PayloadBytes.Num(), Credential.PrivateKeyPem, Sig, Err);
		if (OnComplete) OnComplete(Err, Sig);
		return;
	}

	if (!Credential.bKeyless)
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Admin, TEXT("No signing key or keyless service account available."), true), {});
		return;
	}

	TWeakPtr<FEFBAdminTokenManager> WeakSelf = AsWeak();
	ResolveServiceAccountEmail([WeakSelf, PayloadBytes, OnComplete = MoveTemp(OnComplete)](const FEFBError& EmailErr, const FString& Email) mutable
	{
		TSharedPtr<FEFBAdminTokenManager> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Self->bShuttingDown)
		{
			if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Admin, true), {});
			return;
		}
		if (!EmailErr.IsOk())
		{
			if (OnComplete) OnComplete(EmailErr, {});
			return;
		}

		const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
		Body->SetStringField(TEXT("payload"), FBase64::Encode(PayloadBytes));

		FEFBRestRequest Req;
		Req.Service = EEFBService::Admin;
		Req.bIsAdmin = true;
		Req.RetryKind = EEFBRetryKind::SafeRead;
		Req.AuthorizerOverride = Self->CreateAuthorizer();
		Req.Http.Verb = EEFHttpVerb::Post;
		Req.Http.Url = EFBRestEndpoints::IamSignBlobUrl(Email);
		Req.Http.Body = EFBAdminTokenManagerPrivate::SerializeCompactJson(Body);

		Self->TokenHttpClient->Send(Req, [OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
		{
			if (!Resp.IsOk())
			{
				if (OnComplete) OnComplete(Resp.Error, {});
				return;
			}
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
			FString SignedBlobB64;
			TArray<uint8> SigBytes;
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()
				|| !Root->TryGetStringField(TEXT("signedBlob"), SignedBlobB64)
				|| !FBase64::Decode(SignedBlobB64, SigBytes))
			{
				if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("IAM signBlob response missing signedBlob."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), {});
				return;
			}
			if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Admin, true), SigBytes);
		});
	});
}

void FEFBAdminTokenManager::GetGoogleIdToken(const FString& TargetAudience, bool bForceRefresh, FOnTokenComplete OnComplete)
{
	if (bShuttingDown)
	{
		if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Admin, true), FString());
		return;
	}
	if (!EFBJwt::IsAdminCompiledIn())
	{
		if (OnComplete) OnComplete(FEFBError::NotAvailable(EEFBService::Admin, TEXT("ExtendedFirebaseAdmin is compiled out of this target."), true), FString());
		return;
	}
	if (TargetAudience.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Admin, TEXT("TargetAudience is required for Google ID tokens."), true), FString());
		return;
	}

	const double NowMono = Clock->NowMonotonicSeconds();
	if (!bForceRefresh)
	{
		if (const FCachedToken* Cached = GoogleIdTokenCache.Find(TargetAudience))
		{
			const double EffectiveMargin = FMath::Min(RefreshMarginSeconds, FMath::Max(10.0, Cached->ExpiresInSeconds * 0.5));
			const bool bNotExpiredUtc = Cached->ExpiresAtUtc.GetTicks() == 0
				|| (Clock->NowUtc() + FTimespan::FromSeconds(EffectiveMargin) < Cached->ExpiresAtUtc);
			if (!Cached->Value.IsEmpty() && NowMono < (Cached->ExpiresAtMonotonic - EffectiveMargin) && bNotExpiredUtc)
			{
				if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Admin, true), Cached->Value);
				return;
			}
		}
	}

	// Single-flight coalescing per TargetAudience (§9.4)
	TArray<FOnTokenComplete>& Waiters = PendingGoogleIdTokenWaiters.FindOrAdd(TargetAudience);
	const bool bAlreadyInFlight = Waiters.Num() > 0;
	Waiters.Add(MoveTemp(OnComplete));
	if (bAlreadyInFlight)
	{
		return;
	}

	if (Credential.HasPrivateKey())
	{
		FetchGoogleIdTokenFromKey(TargetAudience, /*bClockRetryAttempt=*/false);
	}
	else if (Credential.bKeyless)
	{
		if (!Credential.ClientEmail.IsEmpty())
		{
			FetchGoogleIdTokenFromIam(TargetAudience);
		}
		else
		{
			FetchGoogleIdTokenFromMetadata(TargetAudience);
		}
	}
	else
	{
		FinishGoogleIdTokenFetch(TargetAudience, FEFBError::NotAvailable(EEFBService::Admin, TEXT("Google ID tokens require a service account key or Google Cloud metadata server."), true), FString());
	}
}

void FEFBAdminTokenManager::FinishGoogleIdTokenFetch(const FString& TargetAudience, const FEFBError& Error, const FString& Token)
{
	if (Error.IsOk() && !Token.IsEmpty())
	{
		FCachedToken Entry;
		Entry.Value = Token;
		Entry.ExpiresInSeconds = 3600.0;
		Entry.ExpiresAtMonotonic = Clock->NowMonotonicSeconds() + 3600.0;
		Entry.ExpiresAtUtc = Clock->NowUtc() + FTimespan::FromHours(1);
		GoogleIdTokenCache.Add(TargetAudience, Entry);
	}

	TArray<FOnTokenComplete> Waiters;
	PendingGoogleIdTokenWaiters.RemoveAndCopyValue(TargetAudience, Waiters);
	for (FOnTokenComplete& Cb : Waiters)
	{
		if (Cb)
		{
			Cb(Error, Token);
		}
	}
}

void FEFBAdminTokenManager::FetchGoogleIdTokenFromKey(const FString& TargetAudience, bool bClockRetryAttempt)
{
	const int64 NowUnix = ServerClock->HasServerEstimate() ? ServerClock->NowServerUnixSeconds() : Clock->NowUtc().ToUnixTimestamp();
	const FString TokenUri = Credential.TokenUri.IsEmpty() ? EFBRestEndpoints::OAuth2TokenUrl() : Credential.TokenUri;

	const TSharedRef<FJsonObject> Claims = MakeShared<FJsonObject>();
	Claims->SetStringField(TEXT("iss"), Credential.ClientEmail);
	Claims->SetStringField(TEXT("target_audience"), TargetAudience);
	Claims->SetStringField(TEXT("aud"), TokenUri);
	Claims->SetNumberField(TEXT("iat"), static_cast<double>(NowUnix));
	Claims->SetNumberField(TEXT("exp"), static_cast<double>(NowUnix + 3600));

	FString SignedJwt;
	FEFBError SignErr;
	if (!EFBJwt::SignJwtRs256(EFBAdminTokenManagerPrivate::SerializeCompactJson(Claims), Credential.PrivateKeyPem, Credential.PrivateKeyId, SignedJwt, SignErr))
	{
		FinishGoogleIdTokenFetch(TargetAudience, SignErr, FString());
		return;
	}

	TMap<FString, FString> FormFields;
	FormFields.Add(TEXT("grant_type"), TEXT("urn:ietf:params:oauth:grant-type:jwt-bearer"));
	FormFields.Add(TEXT("assertion"), SignedJwt);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Admin;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.AuthorizerOverride = MakeShared<FEFBNullAuthorizer>();
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = TokenUri;
	Req.Http.ContentType = TEXT("application/x-www-form-urlencoded");
	Req.Http.Body = EFHttp::BuildFormBody(FormFields);

	TWeakPtr<FEFBAdminTokenManager> WeakSelf = AsWeak();
	TokenHttpClient->Send(Req, [WeakSelf, TargetAudience, bClockRetryAttempt](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBAdminTokenManager> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Self->bShuttingDown) return;

		if (!Resp.IsOk())
		{
			const bool bClockError = !bClockRetryAttempt
				&& Resp.Error.Reason.Equals(TEXT("invalid_grant"), ESearchCase::IgnoreCase)
				&& (Resp.Body.Contains(TEXT("iat"), ESearchCase::IgnoreCase)
					|| Resp.Body.Contains(TEXT("exp"), ESearchCase::IgnoreCase)
					|| Resp.Body.Contains(TEXT("clock"), ESearchCase::IgnoreCase)
					|| Resp.Body.Contains(TEXT("future"), ESearchCase::IgnoreCase)
					|| Resp.Body.Contains(TEXT("expired"), ESearchCase::IgnoreCase));
			const FString DateHeader = Resp.GetHeader(TEXT("Date"));
			if (bClockError && !DateHeader.IsEmpty() && Self->ServerClock->UpdateFromHttpDateHeader(DateHeader))
			{
				Self->FetchGoogleIdTokenFromKey(TargetAudience, /*bClockRetryAttempt=*/true);
				return;
			}
			Self->FinishGoogleIdTokenFetch(TargetAudience, Resp.Error, FString());
			return;
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		FString IdToken;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("id_token"), IdToken) || IdToken.IsEmpty())
		{
			Self->FinishGoogleIdTokenFetch(TargetAudience, FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("OAuth2 response missing id_token."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FString());
			return;
		}

		Self->FinishGoogleIdTokenFetch(TargetAudience, FEFBError::Ok(EEFBService::Admin, true), IdToken);
	});
}

void FEFBAdminTokenManager::FetchGoogleIdTokenFromIam(const FString& TargetAudience)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("audience"), TargetAudience);
	Body->SetBoolField(TEXT("includeEmail"), true);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Admin;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.AuthorizerOverride = CreateAuthorizer();
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::IamGenerateIdTokenUrl(Credential.ClientEmail);
	Req.Http.Body = EFBAdminTokenManagerPrivate::SerializeCompactJson(Body);

	TWeakPtr<FEFBAdminTokenManager> WeakSelf = AsWeak();
	TokenHttpClient->Send(Req, [WeakSelf, TargetAudience](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBAdminTokenManager> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Self->bShuttingDown) return;

		if (!Resp.IsOk())
		{
			Self->FinishGoogleIdTokenFetch(TargetAudience, Resp.Error, FString());
			return;
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		FString Token;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("token"), Token) || Token.IsEmpty())
		{
			Self->FinishGoogleIdTokenFetch(TargetAudience, FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("IAM generateIdToken response missing token."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FString());
			return;
		}

		Self->FinishGoogleIdTokenFetch(TargetAudience, FEFBError::Ok(EEFBService::Admin, true), Token);
	});
}

void FEFBAdminTokenManager::FetchGoogleIdTokenFromMetadata(const FString& TargetAudience)
{
	if (EFBAdminTokenManagerPrivate::GMetadataProbeState.load(std::memory_order_acquire) < 0)
	{
		FinishGoogleIdTokenFetch(TargetAudience, FEFBError::NotAvailable(EEFBService::Admin, TEXT("Google Cloud metadata server is unreachable on this host."), true), FString());
		return;
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Admin;
	Req.bIsAdmin = true;
	Req.bExpectJson = false;
	Req.AuthorizerOverride = MakeShared<FEFBNullAuthorizer>();
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::MetadataIdentityTokenUrl(TargetAudience);
	Req.Http.Headers.Add(TEXT("Metadata-Flavor"), TEXT("Google"));
	Req.Http.TimeoutSeconds = 2.0f;

	TWeakPtr<FEFBAdminTokenManager> WeakSelf = AsWeak();
	TokenHttpClient->Send(Req, [WeakSelf, TargetAudience](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBAdminTokenManager> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Self->bShuttingDown) return;

		if (!Resp.IsOk())
		{
			Self->FinishGoogleIdTokenFetch(TargetAudience, Resp.Error, FString());
			return;
		}

		const FString Token = Resp.Body.TrimStartAndEnd();
		if (Token.IsEmpty())
		{
			Self->FinishGoogleIdTokenFetch(TargetAudience, FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Metadata identity endpoint returned empty token."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FString());
			return;
		}
		Self->FinishGoogleIdTokenFetch(TargetAudience, FEFBError::Ok(EEFBService::Admin, true), Token);
	});
}
