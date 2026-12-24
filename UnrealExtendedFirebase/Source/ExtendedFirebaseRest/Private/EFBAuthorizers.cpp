// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAuthorizers.h"

bool IEFBRequestAuthorizer::ServiceUsesAppCheck(EEFBService Service)
{
	switch (Service)
	{
	case EEFBService::Auth:
	case EEFBService::Firestore:
	case EEFBService::Database:
	case EEFBService::Storage:
	case EEFBService::Functions:
		return true;
	default:
		// Installations and Remote Config fetch take no App Check header (§7.1).
		return false;
	}
}

bool IEFBRequestAuthorizer::ServiceUsesApiKey(EEFBService Service)
{
	switch (Service)
	{
	case EEFBService::Auth:
	case EEFBService::Firestore:
	case EEFBService::Installations:
	case EEFBService::RemoteConfig:
	case EEFBService::AppCheck:
		return true;
	default:
		// Storage, Realtime Database and callables get no API key (§7.1).
		return false;
	}
}

void FEFBNullAuthorizer::Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady)
{
	(void)Request;
	if (OnReady)
	{
		OnReady(FEFBError::Ok(Service));
	}
}

void FEFBEmulatorAuthorizer::Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady)
{
	// Both Firestore/Auth/Storage/Functions and Realtime Database emulators accept Authorization: Bearer owner,
	// keeping emulator auth out of URLs (§7.1, §14 item 7).
	Request.Headers.Add(TEXT("Authorization"), TEXT("Bearer owner"));
	if (OnReady)
	{
		OnReady(FEFBError::Ok(Service));
	}
}

FEFBApiKeyAuthorizer::FEFBApiKeyAuthorizer(FString InApiKey, bool bInUseQueryParam)
	: ApiKey(MoveTemp(InApiKey))
	, bUseQueryParam(bInUseQueryParam)
{
}

void FEFBApiKeyAuthorizer::Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady)
{
	if (!ApiKey.IsEmpty() && ServiceUsesApiKey(Service))
	{
		if (bUseQueryParam)
		{
			Request.QueryParameters.Add(TEXT("key"), ApiKey);
		}
		else
		{
			Request.Headers.Add(TEXT("X-Goog-Api-Key"), ApiKey);
		}
	}
	if (OnReady)
	{
		OnReady(FEFBError::Ok(Service));
	}
}

FEFBInstallationAuthorizer::FEFBInstallationAuthorizer(FString InRefreshToken, FString InApiKey)
	: RefreshToken(MoveTemp(InRefreshToken))
	, ApiKey(MoveTemp(InApiKey))
{
}

void FEFBInstallationAuthorizer::Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady)
{
	if (!RefreshToken.IsEmpty())
	{
		Request.Headers.Add(TEXT("Authorization"), FString::Printf(TEXT("FIS_v2 %s"), *RefreshToken));
	}
	if (!ApiKey.IsEmpty())
	{
		Request.Headers.Add(TEXT("X-Goog-Api-Key"), ApiKey);
	}
	if (OnReady)
	{
		OnReady(FEFBError::Ok(Service));
	}
}

void FEFBDelegateAuthorizer::AuthorizeShared(EEFBService Service, const TSharedRef<FEFHttpRequest>& Request, TFunction<void(const FEFBError& Error)> OnReady)
{
	if (!ApiKey.IsEmpty() && !bIsAdmin && ServiceUsesApiKey(Service) && !Request->Headers.Contains(TEXT("X-Goog-Api-Key")) && !Request->QueryParameters.Contains(TEXT("key")))
	{
		Request->Headers.Add(TEXT("X-Goog-Api-Key"), ApiKey);
	}

	if (!TokenProvider)
	{
		if (OnReady)
		{
			OnReady(FEFBError::Ok(Service, bIsAdmin));
		}
		return;
	}

	const bool bUseQueryForDb = bDatabaseUseQueryAuth;
	const bool bUseFirebaseScheme = bStorageUseFirebaseScheme;
	const bool bAllowNoUser = bAllowUnauthenticated;
	const bool bAdminFlag = bIsAdmin;

	TokenProvider(false, [Service, Request, bUseQueryForDb, bUseFirebaseScheme, bAllowNoUser, bAdminFlag, OnReady = MoveTemp(OnReady)](const FEFBError& Error, const FString& Token) mutable
	{
		if (!Error.IsOk())
		{
			if (bAllowNoUser && Error.HasCode(EFBResultCodes::NotSignedIn))
			{
				if (OnReady)
				{
					OnReady(FEFBError::Ok(Service, bAdminFlag));
				}
				return;
			}
			if (OnReady)
			{
				OnReady(Error);
			}
			return;
		}

		if (!Token.IsEmpty())
		{
			if (Service == EEFBService::Database && bUseQueryForDb && !bAdminFlag)
			{
				Request->QueryParameters.Add(TEXT("auth"), Token);
			}
			else if (Service == EEFBService::Storage && bUseFirebaseScheme && !bAdminFlag)
			{
				Request->Headers.Add(TEXT("Authorization"), FString::Printf(TEXT("Firebase %s"), *Token));
			}
			else
			{
				Request->Headers.Add(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *Token));
			}
		}

		if (OnReady)
		{
			OnReady(FEFBError::Ok(Service, bAdminFlag));
		}
	});
}

void FEFBDelegateAuthorizer::Authorize(EEFBService Service, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady)
{
	if (!ApiKey.IsEmpty() && !bIsAdmin && ServiceUsesApiKey(Service) && !Request.Headers.Contains(TEXT("X-Goog-Api-Key")) && !Request.QueryParameters.Contains(TEXT("key")))
	{
		Request.Headers.Add(TEXT("X-Goog-Api-Key"), ApiKey);
	}

	if (!TokenProvider)
	{
		if (OnReady)
		{
			OnReady(FEFBError::Ok(Service, bIsAdmin));
		}
		return;
	}

	const bool bUseQueryForDb = bDatabaseUseQueryAuth;
	const bool bUseFirebaseScheme = bStorageUseFirebaseScheme;
	const bool bAllowNoUser = bAllowUnauthenticated;
	const bool bAdminFlag = bIsAdmin;

	// Use non-owning pointer only for synchronous callers; async callers use AuthorizeShared().
	FEFHttpRequest* RequestPtr = &Request;
	TokenProvider(false, [Service, RequestPtr, bUseQueryForDb, bUseFirebaseScheme, bAllowNoUser, bAdminFlag, OnReady = MoveTemp(OnReady)](const FEFBError& Error, const FString& Token) mutable
	{
		if (!Error.IsOk())
		{
			if (bAllowNoUser && Error.HasCode(EFBResultCodes::NotSignedIn))
			{
				if (OnReady)
				{
					OnReady(FEFBError::Ok(Service, bAdminFlag));
				}
				return;
			}
			if (OnReady)
			{
				OnReady(Error);
			}
			return;
		}

		if (!Token.IsEmpty() && RequestPtr)
		{
			if (Service == EEFBService::Database && bUseQueryForDb && !bAdminFlag)
			{
				RequestPtr->QueryParameters.Add(TEXT("auth"), Token);
			}
			else if (Service == EEFBService::Storage && bUseFirebaseScheme && !bAdminFlag)
			{
				RequestPtr->Headers.Add(TEXT("Authorization"), FString::Printf(TEXT("Firebase %s"), *Token));
			}
			else
			{
				RequestPtr->Headers.Add(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *Token));
			}
		}

		if (OnReady)
		{
			OnReady(FEFBError::Ok(Service, bAdminFlag));
		}
	});
}

void FEFBDelegateAuthorizer::RefreshCredential(TFunction<void(const FEFBError& Error)> OnRefreshed)
{
	if (!TokenProvider)
	{
		if (OnRefreshed)
		{
			OnRefreshed(FEFBError::NotAvailable(EEFBService::Auth, TEXT("No token provider configured."), bIsAdmin));
		}
		return;
	}

	TokenProvider(true, [OnRefreshed = MoveTemp(OnRefreshed)](const FEFBError& Error, const FString&) mutable
	{
		if (OnRefreshed)
		{
			OnRefreshed(Error);
		}
	});
}

void FEFBDelegateAuthorizer::AttachAppCheckShared(EEFBService Service, bool bLimitedUse, const TSharedRef<FEFHttpRequest>& Request, TFunction<void(const FEFBError& Error)> OnReady)
{
	if (bIsAdmin || !AppCheckProvider)
	{
		if (OnReady)
		{
			OnReady(FEFBError::Ok(Service, bIsAdmin));
		}
		return;
	}

	AppCheckProvider(false, bLimitedUse, [Service, Request, OnReady = MoveTemp(OnReady)](const FEFBError& Error, const FString& Token) mutable
	{
		// When no App Check provider can attest, requests go out without a token and enforcement decides (§8.8).
		if (Error.IsOk() && !Token.IsEmpty())
		{
			if (Service == EEFBService::Database)
			{
				Request->QueryParameters.Add(TEXT("ac"), Token);
			}
			else
			{
				Request->Headers.Add(TEXT("X-Firebase-AppCheck"), Token);
			}
		}
		if (OnReady)
		{
			OnReady(FEFBError::Ok(Service));
		}
	});
}

void FEFBDelegateAuthorizer::AttachAppCheck(EEFBService Service, bool bLimitedUse, FEFHttpRequest& Request, TFunction<void(const FEFBError& Error)> OnReady)
{
	if (bIsAdmin || !AppCheckProvider || !ServiceUsesAppCheck(Service))
	{
		if (OnReady)
		{
			OnReady(FEFBError::Ok(Service, bIsAdmin));
		}
		return;
	}

	FEFHttpRequest* RequestPtr = &Request;
	AppCheckProvider(false, bLimitedUse, [Service, RequestPtr, OnReady = MoveTemp(OnReady)](const FEFBError& Error, const FString& Token) mutable
	{
		// When no App Check provider can attest, requests go out without a token and enforcement decides (§8.8).
		if (Error.IsOk() && !Token.IsEmpty() && RequestPtr)
		{
			if (Service == EEFBService::Database)
			{
				RequestPtr->QueryParameters.Add(TEXT("ac"), Token);
			}
			else
			{
				RequestPtr->Headers.Add(TEXT("X-Firebase-AppCheck"), Token);
			}
		}
		if (OnReady)
		{
			OnReady(FEFBError::Ok(Service));
		}
	});
}

void FEFBDelegateAuthorizer::RefreshAppCheck(bool bLimitedUse, TFunction<void(const FEFBError& Error)> OnRefreshed)
{
	if (!AppCheckProvider)
	{
		if (OnRefreshed)
		{
			OnRefreshed(FEFBError::NotAvailable(EEFBService::AppCheck, TEXT("No App Check provider configured.")));
		}
		return;
	}

	AppCheckProvider(true, bLimitedUse, [OnRefreshed = MoveTemp(OnRefreshed)](const FEFBError& Error, const FString&) mutable
	{
		if (OnRefreshed)
		{
			OnRefreshed(Error);
		}
	});
}
