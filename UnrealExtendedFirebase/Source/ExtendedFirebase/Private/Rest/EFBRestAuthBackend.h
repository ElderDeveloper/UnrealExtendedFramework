// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "EFBRestClient.h"

class FJsonObject;

/** Identity Toolkit & Secure Token REST implementation of IEFBAuthBackend (§7.3, §8.2). */
class FEFBRestAuthBackend final : public IEFBAuthBackend
{
public:
	FEFBRestAuthBackend(FString InApiKey, TSharedRef<FEFBRestClient> InRestClient);

	virtual void SignInAnonymously(const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override;
	virtual void SignInWithEmailPassword(const FString& Email, const FString& Password, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override;
	virtual void CreateUserWithEmailPassword(const FString& Email, const FString& Password, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override;
	virtual void SignInWithCustomToken(const FString& CustomToken, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override;
	virtual void SignInWithCredential(const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override;
	virtual void LinkWithCredential(const FString& CurrentIdToken, const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override;
	virtual void Reauthenticate(const FString& CurrentIdToken, const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override;
	virtual void UnlinkProvider(const FString& CurrentIdToken, const FString& ProviderId, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone) override;
	virtual void RefreshIdToken(const FString& RefreshToken, TFunction<void(const FEFBError&, const FString& NewIdToken, const FString& NewRefreshToken, int64 ExpiresInSeconds)> OnDone) override;
	virtual void ReloadUser(const FString& CurrentIdToken, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone) override;
	virtual void UpdateProfile(const FString& CurrentIdToken, const FString& DisplayName, const FString& PhotoUrl, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone) override;
	virtual void UpdatePassword(const FString& CurrentIdToken, const FString& NewPassword, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override;
	virtual void SendPasswordResetEmail(const FString& Email, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void SendEmailVerification(const FString& CurrentIdToken, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void SendVerifyAndChangeEmail(const FString& CurrentIdToken, const FString& NewEmail, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone) override;
	virtual void DeleteAccount(const FString& CurrentIdToken, TFunction<void(const FEFBError&)> OnDone) override;

private:
	FEFBRestRequest MakeAuthRequest(const FString& Method, const FString& BodyJson, EEFBRetryKind RetryKind, const FString& LanguageCode = FString()) const;
	void SendIdpRequest(const FEFBCredential& Credential, const FString& LinkIdToken, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone);
	static bool ParseSessionResponse(const FString& Body, const FString& DefaultProviderId, bool bDefaultAnonymous, const FString& Fingerprint, FEFBAuthSessionData& OutSession);
	static FEFBUser ParseUserJson(const TSharedPtr<FJsonObject>& Obj);

	FString ApiKey;
	TSharedRef<FEFBRestClient> RestClient;
};
