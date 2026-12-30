// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBListenerHandle.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBQuery.h"
#include "EFBTypes.h"
#include "EFBValue.h"

/**
 * Clean back-end interfaces implemented by Rest (Phase 3), Native (Phase 4), and Fake test doubles (§4.3).
 * No third-party SDK types ever appear here or in any other Public/ header.
 */

struct FEFBAuthSessionData
{
	FEFBUser User;
	FString IdToken;
	FString RefreshToken;
	int64 ExpiresInSeconds = 3600;
	FString AccountFingerprint;
};

class IEFBAuthBackend
{
public:
	virtual ~IEFBAuthBackend() = default;

	virtual void SignInAnonymously(const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) = 0;
	virtual void SignInWithEmailPassword(const FString& Email, const FString& Password, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) = 0;
	virtual void CreateUserWithEmailPassword(const FString& Email, const FString& Password, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) = 0;
	virtual void SignInWithCustomToken(const FString& CustomToken, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) = 0;
	virtual void SignInWithCredential(const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) = 0;
	virtual void LinkWithCredential(const FString& CurrentIdToken, const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) = 0;
	virtual void UnlinkProvider(const FString& CurrentIdToken, const FString& ProviderId, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone) = 0;
	virtual void RefreshIdToken(const FString& RefreshToken, TFunction<void(const FEFBError&, const FString& NewIdToken, const FString& NewRefreshToken, int64 ExpiresInSeconds)> OnDone) = 0;
	virtual void ReloadUser(const FString& CurrentIdToken, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone) = 0;
	virtual void UpdateProfile(const FString& CurrentIdToken, const FString& DisplayName, const FString& PhotoUrl, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone) = 0;
	virtual void UpdatePassword(const FString& CurrentIdToken, const FString& NewPassword, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) = 0;
	virtual void SendPasswordResetEmail(const FString& Email, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void SendEmailVerification(const FString& CurrentIdToken, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void SendVerifyAndChangeEmail(const FString& CurrentIdToken, const FString& NewEmail, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void DeleteAccount(const FString& CurrentIdToken, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void Reauthenticate(const FString& CurrentIdToken, const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
	{
		(void)CurrentIdToken;
		(void)Credential;
		if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Auth, TEXT("Reauthenticate is not implemented by this back end.")), FEFBAuthSessionData());
	}
	virtual bool IsNativeBackend() const { return false; }
	virtual void SetNativeAuthCallbacks(
		TFunction<void(const FEFBUser& User, bool bSignedIn)> OnNativeAuthStateChanged,
		TFunction<void(const FString& Token, const FDateTime& ExpirationUtc)> OnNativeIdTokenChanged)
	{
		(void)OnNativeAuthStateChanged;
		(void)OnNativeIdTokenChanged;
	}
	virtual void SignOutNative() {}
};

class IEFBFirestoreBackend
{
public:
	virtual ~IEFBFirestoreBackend() = default;

	virtual FEFBBackendCapabilities GetCapabilities() const = 0;
	virtual void GetDocument(const FString& DocumentPath, const FEFBGetOptions& Options, TFunction<void(const FEFBError&, const FEFBDocument&)> OnDone, const FString& DatabaseId) = 0;
	virtual void SetDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) = 0;
	virtual void UpdateDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) = 0;
	virtual void AddDocument(const FString& CollectionPath, const TMap<FString, FEFBValue>& Fields, TFunction<void(const FEFBError&, const FString& NewDocumentPath)> OnDone, const FString& DatabaseId) = 0;
	virtual void DeleteDocument(const FString& DocumentPath, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) = 0;
	virtual void CommitBatch(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) = 0;
	virtual void RunQuery(const FEFBFirestoreQuery& Query, const FEFBQueryOptions& Options, TFunction<void(const FEFBError&, const FEFBQueryResult&)> OnDone, const FString& DatabaseId) = 0;
	virtual void RunAggregationQuery(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, TFunction<void(const FEFBError&, const FEFBAggregationResult&)> OnDone, const FString& DatabaseId) = 0;
	virtual void RunTransaction(const TArray<FString>& ReadPaths, TFunction<FEFBError(const TMap<FString, FEFBDocument>& Reads, FEFBWriteBatch& OutWrites)> Mutator, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId, const FEFBWriteOptions& Options = FEFBWriteOptions()) = 0;
	virtual FEFBListenerHandle ListenToDocument(const FString& DocumentPath, const FEFBListenOptions& Options, TFunction<void(const FEFBError&, const FEFBSnapshot&)> OnSnapshot, const FString& DatabaseId) = 0;
	virtual FEFBListenerHandle ListenToQuery(const FEFBFirestoreQuery& Query, const FEFBListenOptions& Options, TFunction<void(const FEFBError&, const FEFBSnapshot&)> OnSnapshot, const FString& DatabaseId) = 0;
	virtual void SetNetworkEnabled(bool bEnabled, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) = 0;
	virtual void WaitForPendingWrites(TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) = 0;
	virtual void ClearPersistence(TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) = 0;
};

class IEFBDatabaseBackend
{
public:
	virtual ~IEFBDatabaseBackend() = default;

	virtual FEFBBackendCapabilities GetCapabilities() const = 0;
	virtual void GetValue(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone, bool bShallow = false) = 0;
	virtual void Query(const FString& Path, const FEFBDatabaseQuery& QuerySpec, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone) = 0;
	virtual void SetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void UpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void PushValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&, const FString& GeneratedKey)> OnDone) = 0;
	virtual void RemoveValue(const FString& Path, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void SetPriority(const FString& Path, const FEFBValue& Priority, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void RunTransaction(const FString& Path, TFunction<bool(const FEFBValue& Current, FEFBValue& OutNext)> Mutator, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone) = 0;
	virtual FEFBListenerHandle ListenToPath(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnSnapshot) = 0;
	virtual void OnDisconnectSetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void OnDisconnectUpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void OnDisconnectRemoveValue(const FString& Path, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void OnDisconnectCancel(const FString& Path, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual int32 GetActiveListenerCount() const { return 0; }
	virtual void RemoveAllListeners(bool bNotifyCancelled) = 0;
	virtual void NotifyResumeFromBackground() {}
};

class IEFBStorageBackend
{
public:
	virtual ~IEFBStorageBackend() = default;

	virtual FEFBBackendCapabilities GetCapabilities() const = 0;
	virtual FEFBTransferHandle PutBytes(const FString& ObjectPath, const TArray<uint8>& Bytes, const FEFBTransferOptions& Options, TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) = 0;
	virtual FEFBTransferHandle PutFile(const FString& ObjectPath, const FString& LocalFilePath, const FEFBTransferOptions& Options, TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) = 0;
	virtual FEFBTransferHandle GetBytes(const FString& ObjectPath, const FEFBTransferOptions& Options, TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&, const TArray<uint8>&)> OnDone) = 0;
	virtual FEFBTransferHandle GetFile(const FString& ObjectPath, const FString& LocalFilePath, const FEFBTransferOptions& Options, TFunction<void(const FEFBTransferProgress&)> OnProgress, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void GetDownloadUrl(const FString& ObjectPath, TFunction<void(const FEFBError&, const FString&)> OnDone) = 0;
	virtual void GetMetadata(const FString& ObjectPath, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) = 0;
	virtual void UpdateMetadata(const FString& ObjectPath, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnDone) = 0;
	virtual void List(const FString& Prefix, int32 MaxResults, const FString& PageToken, bool bIncludeMetadata, TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnDone, bool bRecursive = false) = 0;
	virtual void DeleteObject(const FString& ObjectPath, TFunction<void(const FEFBError&)> OnDone) = 0;
	virtual void CancelAllTransfers() = 0;
	virtual bool IsNativeBackend() const { return false; }
};

class IEFBFunctionsBackend
{
public:
	virtual ~IEFBFunctionsBackend() = default;

	virtual void CallFunction(const FString& FunctionName, const FEFBValue& Payload, const FEFBCallOptions& Options, TFunction<void(const FEFBError&, const FEFBCallResult&)> OnDone) = 0;
	virtual void CallFunctionByUrl(const FString& Url, const FEFBValue& Payload, const FEFBCallOptions& Options, TFunction<void(const FEFBError&, const FEFBCallResult&)> OnDone) = 0;
};

struct FEFBRemoteConfigFetchOutcome
{
	FString State; // UPDATE, NO_CHANGE, NO_TEMPLATE, EMPTY_CONFIG
	FString ETag;
	FString TemplateVersion;
	TMap<FString, FString> Entries;
};

class IEFBRemoteConfigBackend
{
public:
	using FOnConfigUpdate = TFunction<void(const FEFBError&, const TArray<FString>& UpdatedKeys)>;

	virtual ~IEFBRemoteConfigBackend() = default;

	virtual FEFBBackendCapabilities GetCapabilities() const = 0;
	virtual bool IsNativeBackend() const { return false; }
	/** An invalid registration means the stream could not start. Notifications may arrive on any thread. */
	virtual FEFBListenerHandle ListenForUpdates(FOnConfigUpdate OnUpdate) { return {}; }
	virtual void Fetch(
		const FString& InstallationId,
		const FString& InstallationToken,
		const FString& PreviousETag,
		const FString& LanguageCode,
		const TMap<FString, FString>& CustomSignals,
		float FetchTimeoutSeconds,
		TFunction<void(const FEFBError&, const FEFBRemoteConfigFetchOutcome&)> OnDone) = 0;
	virtual void ActivateNative(TFunction<void(const FEFBError&, bool bChanged, const TMap<FString, FString>& Entries)> OnDone)
	{
		if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::RemoteConfig, TEXT("ActivateNative is only supported on the Native back end.")), false, {});
	}
};

class IEFBAppCheckBackend
{
public:
	virtual ~IEFBAppCheckBackend() = default;

	virtual bool IsNativeBackend() const { return false; }
	virtual void ExchangeDebugToken(const FString& DebugToken, bool bLimitedUse, TFunction<void(const FEFBError&, const FString& Token, int64 TtlSeconds)> OnDone) = 0;
	virtual void ExchangeCustomToken(const FString& CustomToken, bool bLimitedUse, TFunction<void(const FEFBError&, const FString& Token, int64 TtlSeconds)> OnDone) = 0;
	virtual void GetNativeToken(bool bForceRefresh, bool bLimitedUse, TFunction<void(const FEFBError&, const FString& Token, int64 TtlSeconds)> OnDone)
	{
		(void)bForceRefresh;
		(void)bLimitedUse;
		if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::AppCheck, TEXT("GetNativeToken is only supported on the Native back end.")), FString(), 0);
	}
	virtual void SetNativeAutoRefreshEnabled(bool bEnabled) { (void)bEnabled; }
};

struct FEFBInstallationRecord
{
	FString Fid;
	FString RefreshToken;
	FString AuthToken;
	double AuthTokenExpiresAtMonotonic = 0.0;
};

class IEFBInstallationsBackend
{
public:
	virtual ~IEFBInstallationsBackend() = default;

	virtual void RegisterInstallation(const FString& ProposedFid, TFunction<void(const FEFBError&, const FEFBInstallationRecord&)> OnDone) = 0;
	virtual void GenerateAuthToken(const FString& Fid, const FString& RefreshToken, TFunction<void(const FEFBError&, const FString& Token, int64 ExpiresInSeconds)> OnDone) = 0;
	virtual void DeleteInstallation(const FString& Fid, const FString& RefreshToken, TFunction<void(const FEFBError&)> OnDone) = 0;
};
