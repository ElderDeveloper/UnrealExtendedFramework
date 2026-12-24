// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBErrors.h"
#include "EFBTypes.h"
#include "Http/EFHttpTypes.h"

/**
 * Request authorizer interface applied by FEFBRestClient before sending each attempt (§7.1).
 */
class EXTENDEDFIREBASEREST_API IEFBRequestAuthorizer
{
public:
	virtual ~IEFBRequestAuthorizer() = default;

	/** Attaches auth headers/query parameters to Request for Service, then calls OnReady. */
	virtual void Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady) = 0;

	/** Shared-ownership overload avoiding raw FEFHttpRequest& captures across async token fetches. */
	virtual void AuthorizeShared(EEFBService Service, const TSharedRef<FEFHttpRequest>& Request, TFunction<void(const FEFBError& Error)> OnReady)
	{
		Authorize(Service, *Request, MoveTemp(OnReady));
	}

	/** True for FEFBNullAuthorizer so caller-supplied Authorization headers are preserved. */
	virtual bool IsNullAuthorizer() const { return false; }

	/** True when this authorizer can refresh an expired credential and replay once on 401. */
	virtual bool SupportsRefresh() const { return false; }

	/** Forces a credential refresh (e.g. after 401/UNAUTHENTICATED). */
	virtual void RefreshCredential(TFunction<void(const FEFBError& Error)> OnRefreshed)
	{
		if (OnRefreshed)
		{
			OnRefreshed(FEFBError::NotAvailable(EEFBService::Auth, TEXT("Credential refresh not supported.")));
		}
	}

	/** Optional App Check token attachment (§7.1, §8.8). */
	virtual void AttachAppCheck(EEFBService Service, bool bLimitedUse, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady)
	{
		(void)Service;
		(void)bLimitedUse;
		(void)Request;
		if (OnReady)
		{
			OnReady(FEFBError::Ok(Service));
		}
	}

	/** Shared-ownership overload avoiding raw FEFHttpRequest& captures across async App Check fetches. */
	virtual void AttachAppCheckShared(EEFBService Service, bool bLimitedUse, const TSharedRef<FEFHttpRequest>& Request, TFunction<void(const FEFBError& Error)> OnReady)
	{
		AttachAppCheck(Service, bLimitedUse, *Request, MoveTemp(OnReady));
	}

	virtual bool SupportsAppCheckRefresh() const { return false; }

	virtual void RefreshAppCheck(bool bLimitedUse, TFunction<void(const FEFBError& Error)> OnRefreshed)
	{
		(void)bLimitedUse;
		if (OnRefreshed)
		{
			OnRefreshed(FEFBError::NotAvailable(EEFBService::AppCheck, TEXT("App Check refresh not supported.")));
		}
	}

	/** True for services that accept X-Firebase-AppCheck or Database ac= (§7.1). */
	static bool ServiceUsesAppCheck(EEFBService Service);

	/** True for services that accept API key headers/params (§7.1). */
	static bool ServiceUsesApiKey(EEFBService Service);
};

/** Adds no authorization (for public endpoints or tests). */
class EXTENDEDFIREBASEREST_API FEFBNullAuthorizer final : public IEFBRequestAuthorizer
{
public:
	virtual void Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady) override;
	virtual bool IsNullAuthorizer() const override { return true; }
};

/** Attaches "Authorization: Bearer owner" for local Firebase emulators (§7.1). */
class EXTENDEDFIREBASEREST_API FEFBEmulatorAuthorizer final : public IEFBRequestAuthorizer
{
public:
	virtual void Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady) override;
};

/** Attaches X-Goog-Api-Key (or ?key= when configured) for API-key endpoints (§7.1). */
class EXTENDEDFIREBASEREST_API FEFBApiKeyAuthorizer final : public IEFBRequestAuthorizer
{
public:
	explicit FEFBApiKeyAuthorizer(FString InApiKey, bool bInUseQueryParam = false);

	virtual void Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady) override;

private:
	FString ApiKey;
	bool bUseQueryParam = false;
};

/** Attaches "Authorization: FIS_v2 <refreshToken>" for Firebase Installations authTokens:generate (§7.1). */
class EXTENDEDFIREBASEREST_API FEFBInstallationAuthorizer final : public IEFBRequestAuthorizer
{
public:
	explicit FEFBInstallationAuthorizer(FString InRefreshToken, FString InApiKey = FString());

	virtual void Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady) override;

private:
	FString RefreshToken;
	FString ApiKey;
};

/**
 * Callback-backed authorizer used by Client User/UserQuery and Admin ServiceAccount (§7.1).
 * Handles Bearer header vs RTDB query auth=, optional API key, and optional App Check token provider.
 */
class EXTENDEDFIREBASEREST_API FEFBDelegateAuthorizer final : public IEFBRequestAuthorizer
{
public:
	using FTokenProvider = TFunction<void(bool bForceRefresh, TFunction<void(const FEFBError&, const FString& Token)>)>;
	using FAppCheckProvider = TFunction<void(bool bForceRefresh, bool bLimitedUse, TFunction<void(const FEFBError&, const FString& Token)>)>;

	FTokenProvider TokenProvider;
	FAppCheckProvider AppCheckProvider;
	FString ApiKey;
	/** When true, Database requests send auth=<token> in query; otherwise Authorization: Bearer (§7.1). */
	bool bDatabaseUseQueryAuth = false;
	/** When true, Storage v0 sends "Firebase <token>" instead of "Bearer <token>". */
	bool bStorageUseFirebaseScheme = false;
	/** When true, calls without a token still proceed unauthenticated (rules decide, §11.4). */
	bool bAllowUnauthenticated = true;
	bool bIsAdmin = false;

	virtual void Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady) override;
	virtual void AuthorizeShared(EEFBService Service, const TSharedRef<FEFHttpRequest>& Request, TFunction<void(const FEFBError& Error)> OnReady) override;
	virtual bool SupportsRefresh() const override { return static_cast<bool>(TokenProvider); }
	virtual void RefreshCredential(TFunction<void(const FEFBError& Error)> OnRefreshed) override;
	virtual void AttachAppCheck(EEFBService Service, bool bLimitedUse, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady) override;
	virtual void AttachAppCheckShared(EEFBService Service, bool bLimitedUse, const TSharedRef<FEFHttpRequest>& Request, TFunction<void(const FEFBError& Error)> OnReady) override;
	virtual bool SupportsAppCheckRefresh() const override { return static_cast<bool>(AppCheckProvider); }
	virtual void RefreshAppCheck(bool bLimitedUse, TFunction<void(const FEFBError& Error)> OnRefreshed) override;
};
