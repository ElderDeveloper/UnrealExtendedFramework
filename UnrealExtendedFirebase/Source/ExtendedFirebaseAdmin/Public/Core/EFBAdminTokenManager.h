// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBAdminCredentials.h"
#include "EFBAuthorizers.h"
#include "EFBErrors.h"
#include "EFBRestClient.h"
#include "EFBTypes.h"
#include "Status/EFServiceStatus.h"

/**
 * Manages OAuth2 access tokens and Google ID tokens for ExtendedFirebaseAdmin (§9.3, §9.4).
 *
 * Supports:
 *  - Service account RS256 JWT bearer exchange at https://oauth2.googleapis.com/token
 *  - Compute Engine / GKE / Cloud Run metadata server probe (2s timeout, once per process)
 *  - Local emulator "Bearer owner" mode in dev builds
 *  - Monotonic expiry caching, single-flight coalescing, backoff on failure
 *  - Single clock-offset re-sign on invalid_grant (using reply Date header, §9.3, §11.12)
 *  - Per-audience Google ID tokens for IAM-protected Cloud Functions (§9.4)
 *  - Extended.Status reporter under "FirebaseAdmin" (never exposing tokens or key ids)
 */
class EXTENDEDFIREBASEADMIN_API FEFBAdminTokenManager : public TSharedFromThis<FEFBAdminTokenManager>
{
public:
	using FOnTokenComplete = TFunction<void(const FEFBError& Error, const FString& Token)>;

	FEFBAdminTokenManager(
		const FEFBServiceAccountInfo& InCredential,
		const TArray<FString>& InScopes,
		double InRefreshMarginSeconds = 300.0,
		TSharedPtr<IEFBClock> InClock = nullptr,
		TSharedPtr<FEFBServerClock> InServerClock = nullptr);
	~FEFBAdminTokenManager();

	FEFBAdminTokenManager(const FEFBAdminTokenManager&) = delete;
	FEFBAdminTokenManager& operator=(const FEFBAdminTokenManager&) = delete;

	/** Returns a valid OAuth2 access token (or "owner" for emulator), refreshing asynchronously when expired or forced. */
	void GetAccessToken(bool bForceRefresh, FOnTokenComplete OnComplete);

	/**
	 * Returns a Google OIDC ID token for TargetAudience (for calling IAM-protected Cloud Functions, §9.4).
	 * Cached per audience for up to 1 hour.
	 */
	void GetGoogleIdToken(const FString& TargetAudience, bool bForceRefresh, FOnTokenComplete OnComplete);

	/** Creates an IEFBRequestAuthorizer backed by this token manager (attaches Bearer token or RTDB access_token). */
	TSharedRef<IEFBRequestAuthorizer> CreateAuthorizer();

	/** Returns the service account email (from key file, settings, or metadata server once resolved). */
	FString GetServiceAccountEmail() const { return Credential.ClientEmail; }

	/** Resolves the service account email asynchronously (returns immediately if cached, or queries GCE metadata when keyless). */
	void ResolveServiceAccountEmail(TFunction<void(const FEFBError& Error, const FString& Email)> OnComplete);

	const FEFBServiceAccountInfo& GetCredential() const { return Credential; }

	/** Signs a JWT payload string either locally with the private key or remotely via IAM Credentials signJwt (§9.2, §9.4). */
	void SignJwtPayload(const FString& PayloadJson, TFunction<void(const FEFBError& Error, const FString& SignedJwt)> OnComplete);

	/** Signs arbitrary bytes either locally or via IAM Credentials signBlob (§9.2, §9.4). */
	void SignBlob(const TArray<uint8>& PayloadBytes, TFunction<void(const FEFBError& Error, const TArray<uint8>& SignatureBytes)> OnComplete);

	/** Registers/unregisters the "FirebaseAdmin" reporter in Extended.Status. */
	void RegisterStatusReporter();
	void UnregisterStatusReporter();

	/** Builds a sanitized FEFServiceStatus snapshot (never contains tokens or private_key_id). */
	FEFServiceStatus BuildStatus() const;

	void Shutdown();

	/** Default union of Node & Python Admin SDK OAuth2 scopes (§9.3). */
	static TArray<FString> GetDefaultOAuthScopes();

	/** Resets the process-wide GCE metadata reachability probe state (for automation tests). */
	static void ResetMetadataProbeForTesting();

private:
	struct FCachedToken
	{
		FString Value;
		double ExpiresAtMonotonic = 0.0;
		double ExpiresInSeconds = 3600.0;
		FDateTime ExpiresAtUtc;
		FString GrantedScopes;
	};

	void StartAccessTokenRefresh(bool bClockRetryAttempt);
	void ExchangeServiceAccountJwt(bool bClockRetryAttempt);
	void FetchMetadataAccessToken();
	void FinishAccessTokenRefresh(const FEFBError& Error, const FString& Token, int64 ExpiresInSeconds, const FString& GrantedScopes = FString());

	void FetchGoogleIdTokenFromKey(const FString& TargetAudience, bool bClockRetryAttempt);
	void FetchGoogleIdTokenFromIam(const FString& TargetAudience);
	void FetchGoogleIdTokenFromMetadata(const FString& TargetAudience);
	void FinishGoogleIdTokenFetch(const FString& TargetAudience, const FEFBError& Error, const FString& Token);

	FEFBServiceAccountInfo Credential;
	TArray<FString> Scopes;
	double RefreshMarginSeconds = 300.0;
	TSharedRef<IEFBClock> Clock;
	TSharedRef<FEFBServerClock> ServerClock;
	TSharedRef<FEFBRestClient> TokenHttpClient;

	FCachedToken AccessTokenCache;
	bool bAccessTokenRefreshInFlight = false;
	TArray<FOnTokenComplete> PendingAccessTokenWaiters;
	double BackoffUntilMonotonic = 0.0;
	int32 ConsecutiveFailures = 0;
	FString LastErrorSummary;

	TMap<FString, FCachedToken> GoogleIdTokenCache;
	TMap<FString, TArray<FOnTokenComplete>> PendingGoogleIdTokenWaiters;
	int32 StatusHandle = 0;
	bool bShuttingDown = false;
};
