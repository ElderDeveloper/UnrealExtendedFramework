// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Rest/EFBRestAuthBackend.h"

#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "EFBAuthorizers.h"
#include "EFBCodecs.h"
#include "EFBRestEndpoints.h"
#include "Http/EFHttpClient.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace EFBRestAuthPrivate
{
	void DeferCallback(TFunction<void()> Fn)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Fn = MoveTemp(Fn)](float) mutable
		{
			if (Fn) Fn();
			return false;
		}), 0.f);
	}
}

FEFBRestAuthBackend::FEFBRestAuthBackend(FString InApiKey, TSharedRef<FEFBRestClient> InRestClient)
	: ApiKey(MoveTemp(InApiKey))
	, RestClient(MoveTemp(InRestClient))
{
}

FEFBRestRequest FEFBRestAuthBackend::MakeAuthRequest(const FString& Method, const FString& BodyJson, EEFBRetryKind RetryKind, const FString& LanguageCode) const
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.RetryKind = RetryKind;
	Req.AuthorizerOverride = MakeShared<FEFBApiKeyAuthorizer>(ApiKey, /*bInUseQueryParam=*/true);
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::IdentityToolkitUser(Method);
	Req.Http.Body = BodyJson;
	if (!LanguageCode.IsEmpty())
	{
		Req.Http.Headers.Add(TEXT("X-Firebase-Locale"), LanguageCode);
	}
	return Req;
}

FEFBUser FEFBRestAuthBackend::ParseUserJson(const TSharedPtr<FJsonObject>& Obj)
{
	FEFBUser User;
	if (!Obj.IsValid()) return User;
	Obj->TryGetStringField(TEXT("localId"), User.Uid);
	Obj->TryGetStringField(TEXT("email"), User.Email);
	Obj->TryGetBoolField(TEXT("emailVerified"), User.bEmailVerified);
	Obj->TryGetStringField(TEXT("displayName"), User.DisplayName);
	Obj->TryGetStringField(TEXT("photoUrl"), User.PhotoUrl);
	Obj->TryGetStringField(TEXT("phoneNumber"), User.PhoneNumber);
	Obj->TryGetBoolField(TEXT("disabled"), User.bDisabled);
	Obj->TryGetStringField(TEXT("customAttributes"), User.CustomClaimsJson);

	const TArray<TSharedPtr<FJsonValue>>* Providers = nullptr;
	if (Obj->TryGetArrayField(TEXT("providerUserInfo"), Providers) && Providers)
	{
		for (const TSharedPtr<FJsonValue>& Val : *Providers)
		{
			FString Pid;
			if (Val.IsValid() && Val->Type == EJson::Object && Val->AsObject().IsValid()
				&& Val->AsObject()->TryGetStringField(TEXT("providerId"), Pid) && !Pid.IsEmpty())
			{
				User.ProviderIds.AddUnique(Pid);
			}
		}
	}
	if (User.ProviderIds.Num() > 0)
	{
		User.ProviderId = User.ProviderIds[0];
		User.bIsAnonymous = false;
	}
	return User;
}

bool FEFBRestAuthBackend::ParseSessionResponse(const FString& Body, const FString& DefaultProviderId, bool bDefaultAnonymous, const FString& Fingerprint, FEFBAuthSessionData& OutSession)
{
	OutSession = FEFBAuthSessionData();
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}

	OutSession.User = ParseUserJson(Root);
	Root->TryGetStringField(TEXT("idToken"), OutSession.IdToken);
	Root->TryGetStringField(TEXT("refreshToken"), OutSession.RefreshToken);
	FString ExpiresStr;
	if (Root->TryGetStringField(TEXT("expiresIn"), ExpiresStr))
	{
		OutSession.ExpiresInSeconds = FMath::Max<int64>(60, FCString::Atoi64(*ExpiresStr));
	}
	FString ProviderId;
	if (Root->TryGetStringField(TEXT("providerId"), ProviderId) && !ProviderId.IsEmpty())
	{
		OutSession.User.ProviderId = ProviderId;
		OutSession.User.ProviderIds.AddUnique(ProviderId);
		OutSession.User.bIsAnonymous = false;
	}
	else if (OutSession.User.ProviderId.IsEmpty())
	{
		if (!DefaultProviderId.IsEmpty())
		{
			OutSession.User.ProviderId = DefaultProviderId;
			OutSession.User.bIsAnonymous = bDefaultAnonymous;
			if (!bDefaultAnonymous)
			{
				OutSession.User.ProviderIds.AddUnique(DefaultProviderId);
			}
		}
		else if (OutSession.User.Email.IsEmpty() && OutSession.User.PhoneNumber.IsEmpty())
		{
			OutSession.User.ProviderId = TEXT("anonymous");
			OutSession.User.bIsAnonymous = true;
		}
	}
	OutSession.AccountFingerprint = Fingerprint;
	return !OutSession.IdToken.IsEmpty();
}

void FEFBRestAuthBackend::SignInAnonymously(const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetBoolField(TEXT("returnSecureToken"), true);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("signUp"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::NonIdempotentWrite);
	if (Options.TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = Options.TimeoutSeconds;

	RestClient->Send(Req, [Fp = Options.AccountFingerprint, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBAuthSessionData());
			return;
		}
		FEFBAuthSessionData Session;
		if (!ParseSessionResponse(Resp.Body, TEXT("anonymous"), true, Fp, Session))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid signUp response.")), FEFBAuthSessionData());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Session);
	});
}

void FEFBRestAuthBackend::SignInWithEmailPassword(const FString& Email, const FString& Password, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("email"), Email);
	Body->SetStringField(TEXT("password"), Password);
	Body->SetBoolField(TEXT("returnSecureToken"), true);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("signInWithPassword"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::IdempotentWrite);
	if (Options.TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = Options.TimeoutSeconds;

	RestClient->Send(Req, [Fp = Options.AccountFingerprint, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBAuthSessionData());
			return;
		}
		FEFBAuthSessionData Session;
		if (!ParseSessionResponse(Resp.Body, TEXT("password"), false, Fp, Session))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid signInWithPassword response.")), FEFBAuthSessionData());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Session);
	});
}

void FEFBRestAuthBackend::CreateUserWithEmailPassword(const FString& Email, const FString& Password, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("email"), Email);
	Body->SetStringField(TEXT("password"), Password);
	Body->SetBoolField(TEXT("returnSecureToken"), true);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("signUp"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::NonIdempotentWrite);
	if (Options.TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = Options.TimeoutSeconds;

	RestClient->Send(Req, [Fp = Options.AccountFingerprint, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBAuthSessionData());
			return;
		}
		FEFBAuthSessionData Session;
		if (!ParseSessionResponse(Resp.Body, TEXT("password"), false, Fp, Session))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid signUp response.")), FEFBAuthSessionData());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Session);
	});
}

void FEFBRestAuthBackend::SignInWithCustomToken(const FString& CustomToken, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("token"), CustomToken);
	Body->SetBoolField(TEXT("returnSecureToken"), true);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("signInWithCustomToken"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::IdempotentWrite);
	if (Options.TimeoutSeconds > 0.f) Req.Http.TimeoutSeconds = Options.TimeoutSeconds;

	RestClient->Send(Req, [Fp = Options.AccountFingerprint, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBAuthSessionData());
			return;
		}
		FEFBAuthSessionData Session;
		if (!ParseSessionResponse(Resp.Body, TEXT("custom"), false, Fp, Session))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid signInWithCustomToken response.")), FEFBAuthSessionData());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Session);
	});
}

void FEFBRestAuthBackend::SendIdpRequest(const FEFBCredential& Credential, const FString& LinkIdToken, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
{
	const bool bLinking = !LinkIdToken.IsEmpty();

	if (Credential.Kind == EEFBCredentialKind::GameCenter)
	{
		const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
		Body->SetStringField(TEXT("playerId"), Credential.GameCenterPlayerId);
		Body->SetStringField(TEXT("publicKeyUrl"), Credential.GameCenterPublicKeyUrl);
		Body->SetStringField(TEXT("signature"), Credential.GameCenterSignature);
		Body->SetStringField(TEXT("salt"), Credential.GameCenterSalt);
		Body->SetNumberField(TEXT("timestamp"), static_cast<double>(Credential.GameCenterTimestamp));
		if (bLinking) Body->SetStringField(TEXT("idToken"), LinkIdToken);

		FEFBRestRequest Req = MakeAuthRequest(TEXT("signInWithGameCenter"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::IdempotentWrite);
		RestClient->Send(Req, [Fp = Credential.AccountFingerprint, bLinking, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
		{
			if (!Resp.IsOk())
			{
				FEFBError Err = Resp.Error;
				if (bLinking && (Err.HasCode(EFBResultCodes::EmailAlreadyInUse) || Err.HasCode(EFBResultCodes::CredentialAlreadyInUse)))
				{
					Err.Result.Code = EFBResultCodes::CredentialAlreadyInUse;
					Err.ConflictProvider = TEXT("gc.apple.com");
				}
				if (OnDone) OnDone(Err, FEFBAuthSessionData());
				return;
			}
			FEFBAuthSessionData Session;
			if (!ParseSessionResponse(Resp.Body, TEXT("gc.apple.com"), false, Fp, Session))
			{
				if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid signInWithGameCenter response.")), FEFBAuthSessionData());
				return;
			}
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Session);
		});
		return;
	}

	TMap<FString, FString> PostBodyMap;
	if (Credential.Kind == EEFBCredentialKind::PlayGamesAuthCode)
	{
		if (!Credential.Token.IsEmpty())
		{
			PostBodyMap.Add(TEXT("server_auth_code"), Credential.Token);
		}
		PostBodyMap.Add(TEXT("providerId"), Credential.ProviderId.IsEmpty() ? TEXT("playgames.google.com") : Credential.ProviderId);
	}
	else
	{
		if (!Credential.Token.IsEmpty())
		{
			PostBodyMap.Add(TEXT("id_token"), Credential.Token);
		}
		if (!Credential.AccessToken.IsEmpty())
		{
			PostBodyMap.Add(TEXT("access_token"), Credential.AccessToken);
		}
		if (!Credential.RawNonce.IsEmpty())
		{
			PostBodyMap.Add(TEXT("nonce"), Credential.RawNonce);
		}
		PostBodyMap.Add(TEXT("providerId"), Credential.ProviderId);
	}

	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("requestUri"), TEXT("http://localhost"));
	Body->SetStringField(TEXT("postBody"), EFHttp::BuildFormBody(PostBodyMap));
	Body->SetBoolField(TEXT("returnSecureToken"), true);
	Body->SetBoolField(TEXT("returnIdpCredential"), true);
	if (bLinking)
	{
		Body->SetStringField(TEXT("idToken"), LinkIdToken);
	}

	const FString EffectiveProvider = PostBodyMap.FindRef(TEXT("providerId"));
	FEFBRestRequest Req = MakeAuthRequest(TEXT("signInWithIdp"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::IdempotentWrite);
	RestClient->Send(Req, [ProviderId = EffectiveProvider, Fp = Credential.AccountFingerprint, bLinking, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			FEFBError Err = Resp.Error;
			// Normalize link conflicts (§8.2)
			if (bLinking && (Err.HasCode(EFBResultCodes::EmailAlreadyInUse) || Err.HasCode(EFBResultCodes::CredentialAlreadyInUse)))
			{
				Err.Result.Code = EFBResultCodes::CredentialAlreadyInUse;
				Err.ConflictProvider = ProviderId;
			}
			if (OnDone) OnDone(Err, FEFBAuthSessionData());
			return;
		}
		FEFBAuthSessionData Session;
		if (!ParseSessionResponse(Resp.Body, ProviderId, false, Fp, Session))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid signInWithIdp response.")), FEFBAuthSessionData());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Session);
	});
}

void FEFBRestAuthBackend::SignInWithCredential(const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
{
	FEFBSignInOptions Opts;
	Opts.AccountFingerprint = Credential.AccountFingerprint;

	switch (Credential.Kind)
	{
	case EEFBCredentialKind::CustomToken:
		SignInWithCustomToken(Credential.Token, Opts, MoveTemp(OnDone));
		return;
	case EEFBCredentialKind::EmailPassword:
		SignInWithEmailPassword(Credential.Email, Credential.Password, Opts, MoveTemp(OnDone));
		return;
	case EEFBCredentialKind::IdpToken:
	case EEFBCredentialKind::PlayGamesAuthCode:
	case EEFBCredentialKind::GameCenter:
		SendIdpRequest(Credential, FString(), MoveTemp(OnDone));
		return;
	default:
		EFBRestAuthPrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
		{
			if (OnDone) OnDone(FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Unsupported or empty credential kind.")), FEFBAuthSessionData());
		});
		return;
	}
}

void FEFBRestAuthBackend::Reauthenticate(const FString&, const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
{
	// Identity Toolkit REST re-authenticates by executing the credential sign-in to obtain a fresh auth_time token (§8.2).
	SignInWithCredential(Credential, MoveTemp(OnDone));
}

void FEFBRestAuthBackend::LinkWithCredential(const FString& CurrentIdToken, const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
{
	if (Credential.Kind == EEFBCredentialKind::EmailPassword)
	{
		// Linking email/password goes through accounts:signUp with idToken (§7.3, §8.2).
		const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
		Body->SetStringField(TEXT("idToken"), CurrentIdToken);
		Body->SetStringField(TEXT("email"), Credential.Email);
		Body->SetStringField(TEXT("password"), Credential.Password);
		Body->SetBoolField(TEXT("returnSecureToken"), true);

		FEFBRestRequest Req = MakeAuthRequest(TEXT("signUp"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::NonIdempotentWrite);
		RestClient->Send(Req, [Fp = Credential.AccountFingerprint, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
		{
			if (!Resp.IsOk())
			{
				FEFBError Err = Resp.Error;
				if (Err.HasCode(EFBResultCodes::EmailAlreadyInUse))
				{
					Err.Result.Code = EFBResultCodes::CredentialAlreadyInUse;
					Err.ConflictProvider = TEXT("password");
				}
				if (OnDone) OnDone(Err, FEFBAuthSessionData());
				return;
			}
			FEFBAuthSessionData Session;
			if (!ParseSessionResponse(Resp.Body, TEXT("password"), false, Fp, Session))
			{
				if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid link response.")), FEFBAuthSessionData());
				return;
			}
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Session);
		});
		return;
	}

	SendIdpRequest(Credential, CurrentIdToken, MoveTemp(OnDone));
}

void FEFBRestAuthBackend::UnlinkProvider(const FString& CurrentIdToken, const FString& ProviderId, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("idToken"), CurrentIdToken);
	TArray<TSharedPtr<FJsonValue>> Arr;
	Arr.Add(MakeShared<FJsonValueString>(ProviderId));
	Body->SetArrayField(TEXT("deleteProvider"), Arr);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("update"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::IdempotentWrite);
	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBUser());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid accounts:update response for UnlinkProvider.")), FEFBUser());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), ParseUserJson(Root));
	});
}

void FEFBRestAuthBackend::RefreshIdToken(const FString& RefreshToken, TFunction<void(const FEFBError&, const FString&, const FString&, int64)> OnDone)
{
	TMap<FString, FString> Form;
	Form.Add(TEXT("grant_type"), TEXT("refresh_token"));
	Form.Add(TEXT("refresh_token"), RefreshToken);

	FEFBRestRequest Req;
	Req.Service = EEFBService::Auth;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.AuthorizerOverride = MakeShared<FEFBApiKeyAuthorizer>(ApiKey, /*bInUseQueryParam=*/true);
	Req.Http.Verb = EEFHttpVerb::Post;
	Req.Http.Url = EFBRestEndpoints::SecureToken();
	Req.Http.ContentType = TEXT("application/x-www-form-urlencoded");
	Req.Http.Body = EFHttp::BuildFormBody(Form);
	Req.TracePathTemplate = TEXT("/securetoken/v1/token");

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FString(), FString(), 0);
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		FString NewId, NewRefresh, ExpStr;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("id_token"), NewId) || NewId.IsEmpty())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid Secure Token response.")), FString(), FString(), 0);
			return;
		}
		Root->TryGetStringField(TEXT("refresh_token"), NewRefresh);
		Root->TryGetStringField(TEXT("expires_in"), ExpStr);
		const int64 ExpiresIn = FMath::Max<int64>(60, FCString::Atoi64(*ExpStr));
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), NewId, NewRefresh, ExpiresIn);
	});
}

void FEFBRestAuthBackend::ReloadUser(const FString& CurrentIdToken, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("idToken"), CurrentIdToken);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("lookup"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::SafeRead);
	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBUser());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		const TArray<TSharedPtr<FJsonValue>>* Users = nullptr;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid accounts:lookup response.")), FEFBUser());
			return;
		}
		if (!Root->TryGetArrayField(TEXT("users"), Users) || !Users || Users->Num() == 0 || !(*Users)[0].IsValid() || (*Users)[0]->Type != EJson::Object)
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::UserNotFound, TEXT("User not found.")), FEFBUser());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), ParseUserJson((*Users)[0]->AsObject()));
	});
}

void FEFBRestAuthBackend::UpdateProfile(const FString& CurrentIdToken, const FString& DisplayName, const FString& PhotoUrl, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("idToken"), CurrentIdToken);
	// Omit empty fields so updating only one field preserves the other (matches Native SDK semantics, §8.2).
	if (!DisplayName.IsEmpty())
	{
		Body->SetStringField(TEXT("displayName"), DisplayName);
	}
	if (!PhotoUrl.IsEmpty())
	{
		Body->SetStringField(TEXT("photoUrl"), PhotoUrl);
	}
	Body->SetBoolField(TEXT("returnSecureToken"), false);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("update"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::IdempotentWrite);
	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBUser());
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Resp.Body);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid accounts:update response for UpdateProfile.")), FEFBUser());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), ParseUserJson(Root));
	});
}

void FEFBRestAuthBackend::UpdatePassword(const FString& CurrentIdToken, const FString& NewPassword, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("idToken"), CurrentIdToken);
	Body->SetStringField(TEXT("password"), NewPassword);
	Body->SetBoolField(TEXT("returnSecureToken"), true);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("update"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::NonIdempotentWrite);
	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBAuthSessionData());
			return;
		}
		FEFBAuthSessionData Session;
		if (!ParseSessionResponse(Resp.Body, TEXT("password"), false, FString(), Session))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Auth, EFBResultCodes::Internal, TEXT("Invalid accounts:update response for UpdatePassword.")), FEFBAuthSessionData());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Session);
	});
}

void FEFBRestAuthBackend::SendPasswordResetEmail(const FString& Email, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("requestType"), TEXT("PASSWORD_RESET"));
	Body->SetStringField(TEXT("email"), Email);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("sendOobCode"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::NonIdempotentWrite, LanguageCode);
	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}

void FEFBRestAuthBackend::SendEmailVerification(const FString& CurrentIdToken, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("requestType"), TEXT("VERIFY_EMAIL"));
	Body->SetStringField(TEXT("idToken"), CurrentIdToken);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("sendOobCode"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::NonIdempotentWrite, LanguageCode);
	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}

void FEFBRestAuthBackend::SendVerifyAndChangeEmail(const FString& CurrentIdToken, const FString& NewEmail, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("requestType"), TEXT("VERIFY_AND_CHANGE_EMAIL"));
	Body->SetStringField(TEXT("idToken"), CurrentIdToken);
	Body->SetStringField(TEXT("newEmail"), NewEmail);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("sendOobCode"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::NonIdempotentWrite, LanguageCode);
	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}

void FEFBRestAuthBackend::DeleteAccount(const FString& CurrentIdToken, TFunction<void(const FEFBError&)> OnDone)
{
	const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("idToken"), CurrentIdToken);

	FEFBRestRequest Req = MakeAuthRequest(TEXT("delete"), EFBCodecs::SerializeJsonObject(Body), EEFBRetryKind::IdempotentWrite);
	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		// USER_NOT_FOUND on a repeated delete (> 1 attempt) counts as Applied (§11.3)
		if (!Resp.IsOk() && Resp.Attempts > 1 && Resp.Error.HasCode(EFBResultCodes::UserNotFound))
		{
			if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth));
			return;
		}
		if (OnDone) OnDone(Resp.Error);
	});
}
