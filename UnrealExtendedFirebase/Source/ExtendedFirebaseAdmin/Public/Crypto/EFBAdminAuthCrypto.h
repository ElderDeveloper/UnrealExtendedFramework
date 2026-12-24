// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBAdminTokenManager.h"
#include "EFBErrors.h"
#include "EFBJwtDecode.h"
#include "EFBRestClient.h"
#include "EFBTypes.h"
#include "EFBValue.h"
#include "EFBAdminAuthCrypto.generated.h"

/** Result of cryptographically verifying a Firebase Auth ID token (§9.4). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBVerifiedIdToken
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	FString Uid;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	FString Email;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	bool bEmailVerified = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	FString SignInProvider;

	/** Custom claims JSON object string (excluding standard Firebase/JWT claims). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	FString CustomClaimsJson;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	int64 AuthTimeSeconds = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	int64 IssuedAtSeconds = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	int64 ExpiresAtSeconds = 0;
};

/** Result of verifying an App Check token (§9.4). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBVerifiedAppCheckToken
{
	GENERATED_BODY()

	/** Verified Firebase App ID (from the JWT sub claim). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	FString AppId;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	int64 ExpiresAtSeconds = 0;

	/** True when bConsume was requested and the token had already been consumed (§8.6, §9.4). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	bool bAlreadyConsumed = false;
};

/** Result of minting a Firebase App Check token (§9.4). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBMintedAppCheckToken
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	FString Token;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin")
	int64 TtlSeconds = 3600;
};

/**
 * Mints Firebase Auth custom tokens (§9.4).
 * Enforces uid 1..128 chars, custom claims JSON <= 1,000 bytes, and rejects all 17 reserved claim names.
 */
class EXTENDEDFIREBASEADMIN_API FEFBCustomTokenMinter
{
public:
	explicit FEFBCustomTokenMinter(TSharedRef<FEFBAdminTokenManager> InTokenManager, TSharedPtr<IEFBClock> InClock = nullptr);

	/** Validates claims without signing; exposed for tests and Admin Auth custom claims updates. */
	static bool ValidateCustomClaimsJson(const FString& ClaimsJson, FEFBError& OutError);

	/** True if ClaimName is one of the 17 reserved Firebase custom-token claim names (§9.4). */
	static bool IsReservedClaimName(const FString& ClaimName);

	void CreateCustomToken(
		const FString& Uid,
		const FString& DeveloperClaimsJson,
		TFunction<void(const FEFBError& Error, const FString& CustomToken)> OnComplete,
		int32 ExpiresInSeconds = 3600);

private:
	TSharedRef<FEFBAdminTokenManager> TokenManager;
	TSharedRef<IEFBClock> Clock;
};

/**
 * Cryptographically verifies Firebase Auth ID tokens (§9.4).
 *
 * Fetches and caches Google's X.509 certs according to Cache-Control: max-age,
 * refetches on unknown kid at most once per minute, validates RS256, exp, iat, auth_time,
 * aud, iss, sub, optional revocation check (accounts:lookup + validSince/disabled),
 * and allows unsigned emulator tokens ONLY when Auth emulator is active in dev builds.
 */
class EXTENDEDFIREBASEADMIN_API FEFBIdTokenVerifier : public TSharedFromThis<FEFBIdTokenVerifier>
{
public:
	FEFBIdTokenVerifier(
		FString InProjectId,
		TSharedRef<FEFBRestClient> InRestClient,
		bool bInAuthEmulatorActive = false,
		double InClockSkewSeconds = 0.0,
		double InKeyCacheFallbackSeconds = 3600.0,
		TSharedPtr<IEFBClock> InClock = nullptr);

	void VerifyIdToken(
		const FString& IdToken,
		bool bCheckRevoked,
		TFunction<void(const FEFBError& Error, const FEFBVerifiedIdToken& Verified)> OnComplete);

	/** Clears cached X.509 public certs (useful in tests). */
	void ClearCertCache();

private:
	void VerifyWithCachedCerts(
		const FString& IdToken,
		const FEFBDecodedJwt& Decoded,
		bool bCheckRevoked,
		bool bAllowKidRefetch,
		TFunction<void(const FEFBError& Error, const FEFBVerifiedIdToken& Verified)> OnComplete);

	void FetchCerts(TFunction<void(const FEFBError& Error)> OnDone);
	void CheckRevocation(const FEFBVerifiedIdToken& Verified, TFunction<void(const FEFBError& Error, const FEFBVerifiedIdToken& Verified)> OnComplete);
	bool ValidateClaims(const FEFBDecodedJwt& Decoded, FEFBVerifiedIdToken& OutVerified, FEFBError& OutError) const;

	FString ProjectId;
	TSharedRef<FEFBRestClient> RestClient;
	bool bAuthEmulatorActive = false;
	double ClockSkewSeconds = 0.0;
	double KeyCacheFallbackSeconds = 3600.0;
	TSharedRef<IEFBClock> Clock;

	TMap<FString, FString> CachedCertsByKid;
	double CertCacheExpiresAtMonotonic = 0.0;
	double LastKidRefetchMonotonic = -1000.0;
	bool bCertFetchInFlight = false;
	TArray<TFunction<void(const FEFBError&)>> PendingCertFetchWaiters;
};

/**
 * Cryptographically verifies Firebase App Check tokens against Google's JWKS (§9.4).
 * Optional bConsume calls v1beta/projects/{p}:verifyAppCheckToken for replay protection.
 */
class EXTENDEDFIREBASEADMIN_API FEFBAppCheckVerifier : public TSharedFromThis<FEFBAppCheckVerifier>
{
public:
	FEFBAppCheckVerifier(
		FString InProjectId,
		FString InProjectNumber,
		TSharedRef<FEFBRestClient> InRestClient,
		double InClockSkewSeconds = 0.0,
		TSharedPtr<IEFBClock> InClock = nullptr);

	void VerifyToken(
		const FString& AppCheckToken,
		bool bConsume,
		TFunction<void(const FEFBError& Error, const FEFBVerifiedAppCheckToken& Verified)> OnComplete);

	void ClearJwksCache();

private:
	struct FJwkEntry
	{
		FString Kid;
		FString ModulusN;
		FString ExponentE;
	};

	void VerifyWithCachedJwks(
		const FString& AppCheckToken,
		const FEFBDecodedJwt& Decoded,
		bool bConsume,
		bool bAllowRefetch,
		TFunction<void(const FEFBError& Error, const FEFBVerifiedAppCheckToken& Verified)> OnComplete);

	void FetchJwks(TFunction<void(const FEFBError& Error)> OnDone);
	void ConsumeToken(const FString& AppCheckToken, const FEFBVerifiedAppCheckToken& Verified, TFunction<void(const FEFBError& Error, const FEFBVerifiedAppCheckToken& Verified)> OnComplete);

	FString ProjectId;
	FString ProjectNumber;
	TSharedRef<FEFBRestClient> RestClient;
	double ClockSkewSeconds = 0.0;
	TSharedRef<IEFBClock> Clock;

	TMap<FString, FJwkEntry> CachedJwksByKid;
	double JwksExpiresAtMonotonic = 0.0;
	double LastRefetchMonotonic = -1000.0;
	bool bJwksFetchInFlight = false;
	TArray<TFunction<void(const FEFBError&)>> PendingJwksFetchWaiters;
};

/**
 * Mints Firebase App Check tokens for desktop Custom providers (§8.8, §9.4).
 * Signs a 5-minute custom token and exchanges it via apps/{app}:exchangeCustomToken.
 */
class EXTENDEDFIREBASEADMIN_API FEFBAppCheckTokenMinter
{
public:
	FEFBAppCheckTokenMinter(
		FString InProjectId,
		TSharedRef<FEFBAdminTokenManager> InTokenManager,
		TSharedRef<FEFBRestClient> InRestClient,
		TSharedPtr<IEFBClock> InClock = nullptr);

	/** TtlSeconds must be between 1800 (30 min) and 604800 (7 days), default 3600 (1 hour). */
	void CreateToken(
		const FString& AppId,
		int32 TtlSeconds,
		TFunction<void(const FEFBError& Error, const FEFBMintedAppCheckToken& Minted)> OnComplete);

private:
	FString ProjectId;
	TSharedRef<FEFBAdminTokenManager> TokenManager;
	TSharedRef<FEFBRestClient> RestClient;
	TSharedRef<IEFBClock> Clock;
};
