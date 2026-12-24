// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Crypto/EFBAdminAuthCrypto.h"

#include "Crypto/EFBJwt.h"
#include "Dom/JsonObject.h"
#include "EFBLog.h"
#include "EFBRestEndpoints.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace EFBAdminAuthCryptoPrivate
{
	FString SerializeCompactJson(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Obj, Writer);
		return Out;
	}

	double ParseMaxAgeSeconds(const FString& CacheControlHeader, double FallbackSeconds)
	{
		if (CacheControlHeader.IsEmpty())
		{
			return FallbackSeconds;
		}
		TArray<FString> Directives;
		CacheControlHeader.ParseIntoArray(Directives, TEXT(","), true);
		for (FString& Directive : Directives)
		{
			Directive.TrimStartAndEndInline();
			// Match exact directive "max-age=" (not "s-maxage=")
			if (Directive.StartsWith(TEXT("max-age="), ESearchCase::IgnoreCase))
			{
				FString Rest = Directive.Mid(8).TrimStartAndEnd();
				int32 EndIdx = 0;
				while (EndIdx < Rest.Len() && FChar::IsDigit(Rest[EndIdx]))
				{
					++EndIdx;
				}
				if (EndIdx > 0)
				{
					const int64 Parsed = FCString::Atoi64(*Rest.Left(EndIdx));
					return Parsed > 0 ? static_cast<double>(Parsed) : FallbackSeconds;
				}
			}
		}
		return FallbackSeconds;
	}

	int64 ParseDurationStringSeconds(const FString& DurationStr, int64 DefaultSeconds)
	{
		FString Clean = DurationStr.TrimStartAndEnd();
		if (Clean.EndsWith(TEXT("s"), ESearchCase::IgnoreCase))
		{
			Clean.LeftChopInline(1);
		}
		double Val = 0.0;
		return (LexTryParseString(Val, *Clean) && FMath::IsFinite(Val) && Val > 0.0) ? FMath::RoundToInt64(Val) : DefaultSeconds;
	}
}

// ---------------------------------------------------------------------------
// FEFBCustomTokenMinter
// ---------------------------------------------------------------------------

FEFBCustomTokenMinter::FEFBCustomTokenMinter(TSharedRef<FEFBAdminTokenManager> InTokenManager, TSharedPtr<IEFBClock> InClock)
	: TokenManager(MoveTemp(InTokenManager))
	, Clock(InClock.IsValid() ? InClock.ToSharedRef() : FEFBServerClock::GetDefaultClock())
{
}

bool FEFBCustomTokenMinter::IsReservedClaimName(const FString& ClaimName)
{
	static const TSet<FString> Reserved = {
		TEXT("acr"), TEXT("amr"), TEXT("at_hash"), TEXT("aud"), TEXT("auth_time"),
		TEXT("azp"), TEXT("cnf"), TEXT("c_hash"), TEXT("exp"), TEXT("iat"),
		TEXT("iss"), TEXT("jti"), TEXT("nbf"), TEXT("nonce"), TEXT("sub"),
		TEXT("firebase"), TEXT("user_id")
	};
	return Reserved.Contains(ClaimName);
}

bool FEFBCustomTokenMinter::ValidateCustomClaimsJson(const FString& ClaimsJson, FEFBError& OutError)
{
	if (ClaimsJson.IsEmpty())
	{
		OutError = FEFBError::Ok(EEFBService::Auth, true);
		return true;
	}

	const FTCHARToUTF8 Utf8(*ClaimsJson);
	if (Utf8.Length() > 1000)
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Custom claims JSON exceeds the 1,000-byte Firebase limit."), true);
		return false;
	}

	TSharedPtr<FJsonObject> Obj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ClaimsJson);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Custom claims must be a valid JSON object."), true);
		return false;
	}

	for (const auto& Pair : Obj->Values)
	{
		const FString Key(Pair.Key);
		if (IsReservedClaimName(Key))
		{
			OutError = FEFBError::InvalidArgument(EEFBService::Auth,
				FString::Printf(TEXT("Custom claim name '%s' is reserved by Firebase Auth."), *Key), true);
			return false;
		}
	}

	OutError = FEFBError::Ok(EEFBService::Auth, true);
	return true;
}

void FEFBCustomTokenMinter::CreateCustomToken(
	const FString& Uid,
	const FString& DeveloperClaimsJson,
	TFunction<void(const FEFBError& Error, const FString& CustomToken)> OnComplete,
	int32 ExpiresInSeconds)
{
	if (Uid.IsEmpty() || Uid.Len() > 128)
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Custom token uid must be 1 to 128 characters."), true), FString());
		return;
	}

	if (ExpiresInSeconds <= 0 || ExpiresInSeconds > 3600)
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Custom token expiration must be between 1 and 3600 seconds."), true), FString());
		return;
	}

	FEFBError ClaimsErr;
	if (!ValidateCustomClaimsJson(DeveloperClaimsJson, ClaimsErr))
	{
		if (OnComplete) OnComplete(ClaimsErr, FString());
		return;
	}

	TSharedRef<FEFBAdminTokenManager> TokMgr = TokenManager;
	TSharedRef<IEFBClock> LocalClock = Clock;
	TokenManager->ResolveServiceAccountEmail(
		[TokMgr, LocalClock, Uid, DeveloperClaimsJson, ExpiresInSeconds, OnComplete = MoveTemp(OnComplete)](const FEFBError& EmailErr, const FString& Issuer) mutable
	{
		if (!EmailErr.IsOk() || Issuer.IsEmpty())
		{
			if (OnComplete) OnComplete(!EmailErr.IsOk() ? EmailErr : FEFBError::NotConfigured(EEFBService::Auth, TEXT("Service account email is required to mint custom tokens."), true), FString());
			return;
		}

		const int64 NowUnix = LocalClock->NowUtc().ToUnixTimestamp();
		const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("aud"), TEXT("https://identitytoolkit.googleapis.com/google.identity.identitytoolkit.v1.IdentityToolkit"));
		Payload->SetStringField(TEXT("iss"), Issuer);
		Payload->SetStringField(TEXT("sub"), Issuer);
		Payload->SetStringField(TEXT("uid"), Uid);
		Payload->SetNumberField(TEXT("iat"), static_cast<double>(NowUnix));
		Payload->SetNumberField(TEXT("exp"), static_cast<double>(NowUnix + ExpiresInSeconds));

		if (!DeveloperClaimsJson.IsEmpty())
		{
			TSharedPtr<FJsonObject> ClaimsObj;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(DeveloperClaimsJson);
			if (FJsonSerializer::Deserialize(Reader, ClaimsObj) && ClaimsObj.IsValid())
			{
				Payload->SetObjectField(TEXT("claims"), ClaimsObj);
			}
		}

		TokMgr->SignJwtPayload(EFBAdminAuthCryptoPrivate::SerializeCompactJson(Payload), MoveTemp(OnComplete));
	});
}

// ---------------------------------------------------------------------------
// FEFBIdTokenVerifier
// ---------------------------------------------------------------------------

FEFBIdTokenVerifier::FEFBIdTokenVerifier(
	FString InProjectId,
	TSharedRef<FEFBRestClient> InRestClient,
	bool bInAuthEmulatorActive,
	double InClockSkewSeconds,
	double InKeyCacheFallbackSeconds,
	TSharedPtr<IEFBClock> InClock)
	: ProjectId(MoveTemp(InProjectId))
	, RestClient(MoveTemp(InRestClient))
	, bAuthEmulatorActive(bInAuthEmulatorActive)
	, ClockSkewSeconds(FMath::Max(0.0, InClockSkewSeconds))
	, KeyCacheFallbackSeconds(FMath::Max(60.0, InKeyCacheFallbackSeconds))
	, Clock(InClock.IsValid() ? InClock.ToSharedRef() : FEFBServerClock::GetDefaultClock())
{
}

void FEFBIdTokenVerifier::ClearCertCache()
{
	CachedCertsByKid.Reset();
	CertCacheExpiresAtMonotonic = 0.0;
	LastKidRefetchMonotonic = -1000.0;
}

bool FEFBIdTokenVerifier::ValidateClaims(const FEFBDecodedJwt& Decoded, FEFBVerifiedIdToken& OutVerified, FEFBError& OutError) const
{
	const int64 NowUnix = Clock->NowUtc().ToUnixTimestamp();
	const int64 Skew = FMath::RoundToInt64(ClockSkewSeconds);

	if (Decoded.ExpiresAt <= 0 || NowUnix >= (Decoded.ExpiresAt + Skew))
	{
		OutError = FEFBError::Make(EEFBService::Auth, EFBResultCodes::SessionExpired, TEXT("Firebase ID token has expired."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("TOKEN_EXPIRED"), true);
		return false;
	}
	if (Decoded.IssuedAt <= 0 || Decoded.IssuedAt > (NowUnix + Skew))
	{
		OutError = FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated, TEXT("Firebase ID token iat claim is missing or in the future."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_IAT"), true);
		return false;
	}
	if (Decoded.AuthTime <= 0 || Decoded.AuthTime > (NowUnix + Skew))
	{
		OutError = FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated, TEXT("Firebase ID token auth_time claim is missing or in the future."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_AUTH_TIME"), true);
		return false;
	}
	if (Decoded.Audiences.Num() != 1 || !Decoded.Audiences[0].Equals(ProjectId, ESearchCase::CaseSensitive))
	{
		OutError = FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated, TEXT("Firebase ID token audience does not match project id."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_AUDIENCE"), true);
		return false;
	}
	const FString ExpectedIssuer = FString::Printf(TEXT("https://securetoken.google.com/%s"), *ProjectId);
	if (!Decoded.Issuer.Equals(ExpectedIssuer, ESearchCase::CaseSensitive))
	{
		OutError = FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated, TEXT("Firebase ID token issuer does not match project."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_ISSUER"), true);
		return false;
	}
	if (Decoded.Subject.IsEmpty() || Decoded.Subject.Len() > 128)
	{
		OutError = FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated, TEXT("Firebase ID token sub claim must be 1 to 128 characters."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_SUB"), true);
		return false;
	}

	OutVerified.Uid = Decoded.Subject;
	OutVerified.Email = Decoded.Email;
	OutVerified.bEmailVerified = Decoded.bEmailVerified;
	OutVerified.SignInProvider = Decoded.SignInProvider;
	OutVerified.CustomClaimsJson = Decoded.CustomClaimsJson;
	OutVerified.AuthTimeSeconds = Decoded.AuthTime;
	OutVerified.IssuedAtSeconds = Decoded.IssuedAt;
	OutVerified.ExpiresAtSeconds = Decoded.ExpiresAt;

	OutError = FEFBError::Ok(EEFBService::Auth, true);
	return true;
}

void FEFBIdTokenVerifier::VerifyIdToken(
	const FString& IdToken,
	bool bCheckRevoked,
	TFunction<void(const FEFBError& Error, const FEFBVerifiedIdToken& Verified)> OnComplete)
{
	if (ProjectId.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::NotConfigured(EEFBService::Auth, TEXT("ProjectId is required to verify ID tokens."), true), FEFBVerifiedIdToken());
		return;
	}

	FEFBDecodedJwt Decoded;
	if (!EFBJwtDecode::DecodeUnverified(IdToken, Decoded))
	{
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated, TEXT("Malformed Firebase ID token."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("MALFORMED_JWT"), true), FEFBVerifiedIdToken());
		return;
	}

	// Emulator unsigned ID tokens (alg: none) ONLY when Auth emulator is active in dev builds (§9.4).
	if (Decoded.Algorithm.Equals(TEXT("none"), ESearchCase::IgnoreCase))
	{
		if (bAuthEmulatorActive && EFBLog::IsDevFeaturesAllowed())
		{
			FEFBVerifiedIdToken Verified;
			FEFBError ClaimErr;
			if (!ValidateClaims(Decoded, Verified, ClaimErr))
			{
				if (OnComplete) OnComplete(ClaimErr, FEFBVerifiedIdToken());
				return;
			}
			if (bCheckRevoked)
			{
				CheckRevocation(Verified, MoveTemp(OnComplete));
			}
			else if (OnComplete)
			{
				OnComplete(FEFBError::Ok(EEFBService::Auth, true), Verified);
			}
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated, TEXT("Unsigned JWT ('alg: none') is rejected."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("UNSUPPORTED_ALG"), true), FEFBVerifiedIdToken());
		return;
	}

	if (!Decoded.Algorithm.Equals(TEXT("RS256"), ESearchCase::CaseSensitive))
	{
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated, TEXT("Firebase ID token must use RS256."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("UNSUPPORTED_ALG"), true), FEFBVerifiedIdToken());
		return;
	}

	if (Decoded.KeyId.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated, TEXT("Firebase ID token missing kid header."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("MISSING_KID"), true), FEFBVerifiedIdToken());
		return;
	}

	const double NowMono = Clock->NowMonotonicSeconds();
	if (CachedCertsByKid.Num() == 0 || NowMono >= CertCacheExpiresAtMonotonic)
	{
		TWeakPtr<FEFBIdTokenVerifier> WeakSelf = AsWeak();
		FetchCerts([WeakSelf, IdToken, Decoded, bCheckRevoked, OnComplete = MoveTemp(OnComplete)](const FEFBError& FetchErr) mutable
		{
			TSharedPtr<FEFBIdTokenVerifier> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Auth, true), FEFBVerifiedIdToken());
				return;
			}
			if (!FetchErr.IsOk())
			{
				if (OnComplete) OnComplete(FetchErr, FEFBVerifiedIdToken());
				return;
			}
			Self->VerifyWithCachedCerts(IdToken, Decoded, bCheckRevoked, /*bAllowKidRefetch=*/false, MoveTemp(OnComplete));
		});
		return;
	}

	VerifyWithCachedCerts(IdToken, Decoded, bCheckRevoked, /*bAllowKidRefetch=*/true, MoveTemp(OnComplete));
}

void FEFBIdTokenVerifier::VerifyWithCachedCerts(
	const FString& IdToken,
	const FEFBDecodedJwt& Decoded,
	bool bCheckRevoked,
	bool bAllowKidRefetch,
	TFunction<void(const FEFBError& Error, const FEFBVerifiedIdToken& Verified)> OnComplete)
{
	const FString* CertPem = CachedCertsByKid.Find(Decoded.KeyId);
	if (!CertPem)
	{
		// Unknown kid: refetch certs once, capped at once per minute (§9.4).
		const double NowMono = Clock->NowMonotonicSeconds();
		if (bAllowKidRefetch && (NowMono - LastKidRefetchMonotonic) >= 60.0)
		{
			LastKidRefetchMonotonic = NowMono;
			TWeakPtr<FEFBIdTokenVerifier> WeakSelf = AsWeak();
			FetchCerts([WeakSelf, IdToken, Decoded, bCheckRevoked, OnComplete = MoveTemp(OnComplete)](const FEFBError& FetchErr) mutable
			{
				TSharedPtr<FEFBIdTokenVerifier> Self = WeakSelf.Pin();
				if (!Self.IsValid())
				{
					if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::Auth, true), FEFBVerifiedIdToken());
					return;
				}
				if (!FetchErr.IsOk())
				{
					if (OnComplete) OnComplete(FetchErr, FEFBVerifiedIdToken());
					return;
				}
				Self->VerifyWithCachedCerts(IdToken, Decoded, bCheckRevoked, /*bAllowKidRefetch=*/false, MoveTemp(OnComplete));
			});
			return;
		}

		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Unauthenticated, TEXT("Firebase ID token kid not found in Google public certificates."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("UNKNOWN_KID"), true), FEFBVerifiedIdToken());
		return;
	}

	FEFBDecodedJwt VerifiedDecoded;
	FEFBError VerifyErr;
	if (!EFBJwt::VerifyRs256WithCertPem(IdToken, *CertPem, VerifiedDecoded, VerifyErr))
	{
		if (OnComplete) OnComplete(VerifyErr, FEFBVerifiedIdToken());
		return;
	}

	FEFBVerifiedIdToken Verified;
	FEFBError ClaimErr;
	if (!ValidateClaims(VerifiedDecoded, Verified, ClaimErr))
	{
		if (OnComplete) OnComplete(ClaimErr, FEFBVerifiedIdToken());
		return;
	}

	if (bCheckRevoked)
	{
		CheckRevocation(Verified, MoveTemp(OnComplete));
		return;
	}

	if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Auth, true), Verified);
}

void FEFBIdTokenVerifier::FetchCerts(TFunction<void(const FEFBError& Error)> OnDone)
{
	PendingCertFetchWaiters.Add(MoveTemp(OnDone));
	if (bCertFetchInFlight)
	{
		return;
	}
	bCertFetchInFlight = true;

	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.AuthorizerOverride = MakeShared<FEFBNullAuthorizer>();
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::IdTokenPublicCertsUrl();

	TWeakPtr<FEFBIdTokenVerifier> WeakSelf = AsWeak();
	RestClient->Send(Req, [WeakSelf](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBIdTokenVerifier> Self = WeakSelf.Pin();
		if (!Self.IsValid()) return;

		Self->bCertFetchInFlight = false;
		FEFBError ResultErr = FEFBError::Ok(EEFBService::Auth, true);
		if (!Resp.IsOk())
		{
			ResultErr = Resp.Error;
		}
		else
		{
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
			{
				ResultErr = FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Failed to parse Google x509 public certs JSON."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true);
			}
			else
			{
				TMap<FString, FString> NewCerts;
				for (const auto& Pair : Root->Values)
				{
					FString Pem;
					if (Pair.Value.IsValid() && Pair.Value->TryGetString(Pem) && !Pem.IsEmpty())
					{
						NewCerts.Add(FString(Pair.Key), Pem);
					}
				}
				Self->CachedCertsByKid = MoveTemp(NewCerts);
				const double MaxAge = EFBAdminAuthCryptoPrivate::ParseMaxAgeSeconds(Resp.GetHeader(TEXT("Cache-Control")), Self->KeyCacheFallbackSeconds);
				Self->CertCacheExpiresAtMonotonic = Self->Clock->NowMonotonicSeconds() + MaxAge;
			}
		}

		TArray<TFunction<void(const FEFBError&)>> Waiters = MoveTemp(Self->PendingCertFetchWaiters);
		Self->PendingCertFetchWaiters.Reset();
		for (auto& Cb : Waiters)
		{
			if (Cb) Cb(ResultErr);
		}
	});
}

void FEFBIdTokenVerifier::CheckRevocation(
	const FEFBVerifiedIdToken& Verified,
	TFunction<void(const FEFBError& Error, const FEFBVerifiedIdToken& Verified)> OnComplete)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> LocalIds;
	LocalIds.Add(MakeShared<FJsonValueString>(Verified.Uid));
	Body->SetArrayField(TEXT("localId"), LocalIds);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::IdentityToolkitAdmin(ProjectId, TEXT("accounts:lookup"));
	Req.Http.Body = EFBAdminAuthCryptoPrivate::SerializeCompactJson(Body);

	RestClient->Send(Req, [Verified, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBVerifiedIdToken());
			return;
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Malformed accounts:lookup JSON during revocation check."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBVerifiedIdToken());
			return;
		}
		const TArray<TSharedPtr<FJsonValue>>* Users = nullptr;
		if (!Root->TryGetArrayField(TEXT("users"), Users) || !Users || Users->Num() == 0
			|| !(*Users)[0].IsValid() || !(*Users)[0]->AsObject().IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::UserNotFound, TEXT("User record not found during revocation check."), false, 404, TEXT("NOT_FOUND"), TEXT("USER_NOT_FOUND"), true), FEFBVerifiedIdToken());
			return;
		}

		const TSharedPtr<FJsonObject> UserObj = (*Users)[0]->AsObject();
		bool bDisabled = false;
		if (UserObj->TryGetBoolField(TEXT("disabled"), bDisabled) && bDisabled)
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::UserDisabled, TEXT("User account is disabled."), false, 403, TEXT("PERMISSION_DENIED"), TEXT("USER_DISABLED"), true), FEFBVerifiedIdToken());
			return;
		}

		FString ValidSinceStr;
		if (UserObj->TryGetStringField(TEXT("validSince"), ValidSinceStr) && !ValidSinceStr.IsEmpty())
		{
			const int64 ValidSinceSec = FCString::Atoi64(*ValidSinceStr);
			if (ValidSinceSec > 0 && Verified.AuthTimeSeconds < ValidSinceSec)
			{
				if (OnComplete) OnComplete(FEFBError::Make(EEFBService::Auth, EFBResultCodes::SessionExpired, TEXT("Firebase ID token has been revoked."), false, 401, TEXT("UNAUTHENTICATED"), TEXT("ID_TOKEN_REVOKED"), true), FEFBVerifiedIdToken());
				return;
			}
		}

		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::Auth, true), Verified);
	});
}

// ---------------------------------------------------------------------------
// FEFBAppCheckVerifier
// ---------------------------------------------------------------------------

FEFBAppCheckVerifier::FEFBAppCheckVerifier(
	FString InProjectId,
	FString InProjectNumber,
	TSharedRef<FEFBRestClient> InRestClient,
	double InClockSkewSeconds,
	TSharedPtr<IEFBClock> InClock)
	: ProjectId(MoveTemp(InProjectId))
	, ProjectNumber(MoveTemp(InProjectNumber))
	, RestClient(MoveTemp(InRestClient))
	, ClockSkewSeconds(FMath::Max(0.0, InClockSkewSeconds))
	, Clock(InClock.IsValid() ? InClock.ToSharedRef() : FEFBServerClock::GetDefaultClock())
{
}

void FEFBAppCheckVerifier::ClearJwksCache()
{
	CachedJwksByKid.Reset();
	JwksExpiresAtMonotonic = 0.0;
	LastRefetchMonotonic = -1000.0;
}

void FEFBAppCheckVerifier::VerifyToken(
	const FString& AppCheckToken,
	bool bConsume,
	TFunction<void(const FEFBError& Error, const FEFBVerifiedAppCheckToken& Verified)> OnComplete)
{
	FEFBDecodedJwt Decoded;
	if (!EFBJwtDecode::DecodeUnverified(AppCheckToken, Decoded))
	{
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::AppCheckFailed, TEXT("Malformed App Check token."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("MALFORMED_JWT"), true), FEFBVerifiedAppCheckToken());
		return;
	}

	if (!Decoded.Algorithm.Equals(TEXT("RS256"), ESearchCase::CaseSensitive)
		|| !Decoded.Type.Equals(TEXT("JWT"), ESearchCase::IgnoreCase)
		|| Decoded.KeyId.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::AppCheckFailed, TEXT("App Check token header must specify RS256, typ=JWT and kid."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_HEADER"), true), FEFBVerifiedAppCheckToken());
		return;
	}

	const double NowMono = Clock->NowMonotonicSeconds();
	if (CachedJwksByKid.Num() == 0 || NowMono >= JwksExpiresAtMonotonic)
	{
		TWeakPtr<FEFBAppCheckVerifier> WeakSelf = AsWeak();
		FetchJwks([WeakSelf, AppCheckToken, Decoded, bConsume, OnComplete = MoveTemp(OnComplete)](const FEFBError& Err) mutable
		{
			TSharedPtr<FEFBAppCheckVerifier> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::AppCheck, true), FEFBVerifiedAppCheckToken());
				return;
			}
			if (!Err.IsOk())
			{
				if (OnComplete) OnComplete(Err, FEFBVerifiedAppCheckToken());
				return;
			}
			Self->VerifyWithCachedJwks(AppCheckToken, Decoded, bConsume, /*bAllowRefetch=*/false, MoveTemp(OnComplete));
		});
		return;
	}

	VerifyWithCachedJwks(AppCheckToken, Decoded, bConsume, /*bAllowRefetch=*/true, MoveTemp(OnComplete));
}

void FEFBAppCheckVerifier::VerifyWithCachedJwks(
	const FString& AppCheckToken,
	const FEFBDecodedJwt& Decoded,
	bool bConsume,
	bool bAllowRefetch,
	TFunction<void(const FEFBError& Error, const FEFBVerifiedAppCheckToken& Verified)> OnComplete)
{
	const FJwkEntry* Jwk = CachedJwksByKid.Find(Decoded.KeyId);
	if (!Jwk)
	{
		const double NowMono = Clock->NowMonotonicSeconds();
		if (bAllowRefetch && (NowMono - LastRefetchMonotonic) >= 60.0)
		{
			LastRefetchMonotonic = NowMono;
			TWeakPtr<FEFBAppCheckVerifier> WeakSelf = AsWeak();
			FetchJwks([WeakSelf, AppCheckToken, Decoded, bConsume, OnComplete = MoveTemp(OnComplete)](const FEFBError& Err) mutable
			{
				TSharedPtr<FEFBAppCheckVerifier> Self = WeakSelf.Pin();
				if (!Self.IsValid())
				{
					if (OnComplete) OnComplete(FEFBError::Cancelled(EEFBService::AppCheck, true), FEFBVerifiedAppCheckToken());
					return;
				}
				if (!Err.IsOk())
				{
					if (OnComplete) OnComplete(Err, FEFBVerifiedAppCheckToken());
					return;
				}
				Self->VerifyWithCachedJwks(AppCheckToken, Decoded, bConsume, /*bAllowRefetch=*/false, MoveTemp(OnComplete));
			});
			return;
		}
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::AppCheckFailed, TEXT("App Check token kid not found in JWKS."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("UNKNOWN_KID"), true), FEFBVerifiedAppCheckToken());
		return;
	}

	FEFBDecodedJwt VerifiedDecoded;
	FEFBError SigErr;
	if (!EFBJwt::VerifyRs256WithJwkRsa(AppCheckToken, Jwk->ModulusN, Jwk->ExponentE, VerifiedDecoded, SigErr))
	{
		SigErr.Service = EEFBService::AppCheck;
		SigErr.Result.Code = EFBResultCodes::AppCheckFailed;
		if (OnComplete) OnComplete(SigErr, FEFBVerifiedAppCheckToken());
		return;
	}

	const int64 NowUnix = Clock->NowUtc().ToUnixTimestamp();
	const int64 Skew = FMath::RoundToInt64(ClockSkewSeconds);
	if (VerifiedDecoded.ExpiresAt <= 0 || NowUnix >= (VerifiedDecoded.ExpiresAt + Skew))
	{
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::AppCheckFailed, TEXT("App Check token has expired."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("TOKEN_EXPIRED"), true), FEFBVerifiedAppCheckToken());
		return;
	}
	if (VerifiedDecoded.IssuedAt <= 0 || VerifiedDecoded.IssuedAt > (NowUnix + Skew))
	{
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::AppCheckFailed, TEXT("App Check token iat claim is missing or in the future."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_IAT"), true), FEFBVerifiedAppCheckToken());
		return;
	}

	if (!ProjectNumber.IsEmpty())
	{
		const FString ExpectedIss = FString::Printf(TEXT("https://firebaseappcheck.googleapis.com/%s"), *ProjectNumber);
		if (!VerifiedDecoded.Issuer.Equals(ExpectedIss, ESearchCase::CaseSensitive))
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::AppCheckFailed, TEXT("App Check issuer does not match project number."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_ISSUER"), true), FEFBVerifiedAppCheckToken());
			return;
		}
	}
	else if (!VerifiedDecoded.Issuer.StartsWith(TEXT("https://firebaseappcheck.googleapis.com/"), ESearchCase::CaseSensitive))
	{
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::AppCheckFailed, TEXT("App Check issuer prefix invalid."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_ISSUER"), true), FEFBVerifiedAppCheckToken());
		return;
	}

	const FString AudByNumber = ProjectNumber.IsEmpty() ? FString() : FString::Printf(TEXT("projects/%s"), *ProjectNumber);
	const FString AudById = ProjectId.IsEmpty() ? FString() : FString::Printf(TEXT("projects/%s"), *ProjectId);
	const bool bAudMatches = (!AudByNumber.IsEmpty() && VerifiedDecoded.Audiences.Contains(AudByNumber))
		|| (!AudById.IsEmpty() && VerifiedDecoded.Audiences.Contains(AudById));
	if (!bAudMatches)
	{
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::AppCheckFailed, TEXT("App Check aud claim does not match project."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_AUDIENCE"), true), FEFBVerifiedAppCheckToken());
		return;
	}

	if (VerifiedDecoded.Subject.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::AppCheckFailed, TEXT("App Check sub (app id) claim is empty."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_SUB"), true), FEFBVerifiedAppCheckToken());
		return;
	}

	FEFBVerifiedAppCheckToken Verified;
	Verified.AppId = VerifiedDecoded.Subject;
	Verified.ExpiresAtSeconds = VerifiedDecoded.ExpiresAt;

	if (bConsume)
	{
		ConsumeToken(AppCheckToken, Verified, MoveTemp(OnComplete));
		return;
	}

	if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::AppCheck, true), Verified);
}

void FEFBAppCheckVerifier::FetchJwks(TFunction<void(const FEFBError& Error)> OnDone)
{
	PendingJwksFetchWaiters.Add(MoveTemp(OnDone));
	if (bJwksFetchInFlight)
	{
		return;
	}
	bJwksFetchInFlight = true;

	FEFBRestRequest Req;
	Req.Service = EEFBService::AppCheck;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.AuthorizerOverride = MakeShared<FEFBNullAuthorizer>();
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::AppCheckJwksUrl();

	TWeakPtr<FEFBAppCheckVerifier> WeakSelf = AsWeak();
	RestClient->Send(Req, [WeakSelf](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBAppCheckVerifier> Self = WeakSelf.Pin();
		if (!Self.IsValid()) return;

		Self->bJwksFetchInFlight = false;
		FEFBError ResultErr = FEFBError::Ok(EEFBService::AppCheck, true);
		if (!Resp.IsOk())
		{
			ResultErr = Resp.Error;
		}
		else
		{
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
			const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetArrayField(TEXT("keys"), Keys) || !Keys)
			{
				ResultErr = FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::Internal, TEXT("Invalid App Check JWKS JSON."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true);
			}
			else
			{
				TMap<FString, FJwkEntry> NewJwks;
				for (const TSharedPtr<FJsonValue>& Val : *Keys)
				{
					if (!Val.IsValid() || !Val->AsObject().IsValid()) continue;
					const TSharedPtr<FJsonObject> K = Val->AsObject();
					FJwkEntry Entry;
					K->TryGetStringField(TEXT("kid"), Entry.Kid);
					K->TryGetStringField(TEXT("n"), Entry.ModulusN);
					K->TryGetStringField(TEXT("e"), Entry.ExponentE);
					if (!Entry.Kid.IsEmpty() && !Entry.ModulusN.IsEmpty() && !Entry.ExponentE.IsEmpty())
					{
						NewJwks.Add(Entry.Kid, Entry);
					}
				}
				Self->CachedJwksByKid = MoveTemp(NewJwks);
				// Cache for at most 6 hours (§9.4)
				const double MaxAge = FMath::Min(21600.0, EFBAdminAuthCryptoPrivate::ParseMaxAgeSeconds(Resp.GetHeader(TEXT("Cache-Control")), 21600.0));
				Self->JwksExpiresAtMonotonic = Self->Clock->NowMonotonicSeconds() + MaxAge;
			}
		}

		TArray<TFunction<void(const FEFBError&)>> Waiters = MoveTemp(Self->PendingJwksFetchWaiters);
		Self->PendingJwksFetchWaiters.Reset();
		for (auto& Cb : Waiters)
		{
			if (Cb) Cb(ResultErr);
		}
	});
}

void FEFBAppCheckVerifier::ConsumeToken(
	const FString& AppCheckToken,
	const FEFBVerifiedAppCheckToken& Verified,
	TFunction<void(const FEFBError& Error, const FEFBVerifiedAppCheckToken& Verified)> OnComplete)
{
	// v1beta:verifyAppCheckToken takes ONLY {"app_check_token": ...} (no limited_use field).
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("app_check_token"), AppCheckToken);

	FEFBRestRequest Req;
	Req.Service = EEFBService::AppCheck;
	Req.bIsAdmin = true;
	Req.RetryKind = EEFBRetryKind::NonIdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::AppCheckVerifyTokenUrl(ProjectId);
	Req.Http.Body = EFBAdminAuthCryptoPrivate::SerializeCompactJson(Body);

	RestClient->Send(Req, [Verified, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnComplete) OnComplete(Resp.Error, FEFBVerifiedAppCheckToken());
			return;
		}

		FEFBVerifiedAppCheckToken OutVerified = Verified;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::Internal, TEXT("Invalid verifyAppCheckToken JSON response."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBVerifiedAppCheckToken());
			return;
		}
		Root->TryGetBoolField(TEXT("alreadyConsumed"), OutVerified.bAlreadyConsumed);
		if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::AppCheck, true), OutVerified);
	});
}

// ---------------------------------------------------------------------------
// FEFBAppCheckTokenMinter
// ---------------------------------------------------------------------------

FEFBAppCheckTokenMinter::FEFBAppCheckTokenMinter(
	FString InProjectId,
	TSharedRef<FEFBAdminTokenManager> InTokenManager,
	TSharedRef<FEFBRestClient> InRestClient,
	TSharedPtr<IEFBClock> InClock)
	: ProjectId(MoveTemp(InProjectId))
	, TokenManager(MoveTemp(InTokenManager))
	, RestClient(MoveTemp(InRestClient))
	, Clock(InClock.IsValid() ? InClock.ToSharedRef() : FEFBServerClock::GetDefaultClock())
{
}

void FEFBAppCheckTokenMinter::CreateToken(
	const FString& AppId,
	int32 TtlSeconds,
	TFunction<void(const FEFBError& Error, const FEFBMintedAppCheckToken& Minted)> OnComplete)
{
	if (ProjectId.IsEmpty() || AppId.IsEmpty())
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::AppCheck, TEXT("ProjectId and AppId are required to mint App Check tokens."), true), FEFBMintedAppCheckToken());
		return;
	}
	if (TtlSeconds < 1800 || TtlSeconds > 604800)
	{
		if (OnComplete) OnComplete(FEFBError::InvalidArgument(EEFBService::AppCheck, TEXT("App Check token TTL must be between 1800s (30m) and 604800s (7d)."), true), FEFBMintedAppCheckToken());
		return;
	}

	TSharedRef<FEFBAdminTokenManager> TokMgr = TokenManager;
	TSharedRef<FEFBRestClient> Client = RestClient;
	TSharedRef<IEFBClock> LocalClock = Clock;
	const FString Proj = ProjectId;

	TokenManager->ResolveServiceAccountEmail(
		[TokMgr, Client, LocalClock, Proj, AppId, TtlSeconds, OnComplete = MoveTemp(OnComplete)](const FEFBError& EmailErr, const FString& Issuer) mutable
	{
		if (!EmailErr.IsOk() || Issuer.IsEmpty())
		{
			if (OnComplete) OnComplete(!EmailErr.IsOk() ? EmailErr : FEFBError::NotConfigured(EEFBService::AppCheck, TEXT("Service account email is required to mint App Check tokens."), true), FEFBMintedAppCheckToken());
			return;
		}

		const int64 NowUnix = LocalClock->NowUtc().ToUnixTimestamp();
		const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("iss"), Issuer);
		Payload->SetStringField(TEXT("sub"), Issuer);
		Payload->SetStringField(TEXT("aud"), TEXT("https://firebaseappcheck.googleapis.com/google.firebase.appcheck.v1.TokenExchangeService"));
		Payload->SetStringField(TEXT("app_id"), AppId);
		Payload->SetNumberField(TEXT("iat"), static_cast<double>(NowUnix));
		Payload->SetNumberField(TEXT("exp"), static_cast<double>(NowUnix + 300)); // 5 minutes (§9.4)
		Payload->SetStringField(TEXT("ttl"), FString::Printf(TEXT("%ds"), TtlSeconds));

		TokMgr->SignJwtPayload(EFBAdminAuthCryptoPrivate::SerializeCompactJson(Payload),
			[Client, Proj, AppId, TtlSeconds, OnComplete = MoveTemp(OnComplete)](const FEFBError& SignErr, const FString& CustomToken) mutable
		{
			if (!SignErr.IsOk())
			{
				if (OnComplete) OnComplete(SignErr, FEFBMintedAppCheckToken());
				return;
			}

			const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
			Body->SetStringField(TEXT("customToken"), CustomToken);

			FEFBRestRequest Req;
			Req.Service = EEFBService::AppCheck;
			Req.bIsAdmin = true;
			Req.RetryKind = EEFBRetryKind::SafeRead;
			Req.Http.Verb = EEFHttpVerb::Post;
			Req.Http.Url = EFBRestEndpoints::AppCheckExchangeCustomTokenUrl(Proj, AppId);
			Req.Http.Body = EFBAdminAuthCryptoPrivate::SerializeCompactJson(Body);

			Client->Send(Req, [TtlSeconds, OnComplete = MoveTemp(OnComplete)](const FEFBRestResponse& Resp) mutable
			{
				if (!Resp.IsOk())
				{
					if (OnComplete) OnComplete(Resp.Error, FEFBMintedAppCheckToken());
					return;
				}

				TSharedPtr<FJsonObject> Root;
				const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
				FEFBMintedAppCheckToken Minted;
				FString TtlStr;
				if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("token"), Minted.Token) || Minted.Token.IsEmpty())
				{
					if (OnComplete) OnComplete(FEFBError::Make(EEFBService::AppCheck, EFBResultCodes::Internal, TEXT("App Check exchangeCustomToken response missing token."), false, Resp.StatusCode, TEXT("INTERNAL"), FString(), true), FEFBMintedAppCheckToken());
					return;
				}
				Root->TryGetStringField(TEXT("ttl"), TtlStr);
				Minted.TtlSeconds = EFBAdminAuthCryptoPrivate::ParseDurationStringSeconds(TtlStr, TtlSeconds);

				if (OnComplete) OnComplete(FEFBError::Ok(EEFBService::AppCheck, true), Minted);
			});
		});
	});
}
