// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBAdminTokenManager.h"
#include "Crypto/EFBAdminAuthCrypto.h"
#include "Crypto/EFBSignedUrl.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBQuery.h"
#include "EFBRestClient.h"
#include "EFBTypes.h"
#include "Services/EFBAdminTypes.h"

#include <atomic>

/** Admin Auth service over Identity Toolkit v1 + local/keyless crypto (§9.5). */
class EXTENDEDFIREBASEADMIN_API FEFBAdminAuth
{
public:
	FEFBAdminAuth(
		FString InProjectId,
		TSharedRef<FEFBAdminTokenManager> InTokenManager,
		TSharedRef<FEFBRestClient> InRestClient,
		bool bInAuthEmulatorActive = false,
		double InClockSkewSeconds = 0.0,
		double InKeyCacheFallbackSeconds = 3600.0,
		TSharedPtr<IEFBClock> InClock = nullptr);

	void GetUserByUid(const FString& Uid, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);
	void GetUserByEmail(const FString& Email, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);
	void GetUserByPhoneNumber(const FString& PhoneNumber, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);

	void CreateUser(const FEFBAdminCreateUserRequest& Request, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);
	void UpdateUser(const FEFBAdminUpdateUserRequest& Request, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);
	void SetCustomUserClaims(const FString& Uid, const FString& CustomClaimsJson, TFunction<void(const FEFBError&)> OnComplete);
	void RevokeRefreshTokens(const FString& Uid, TFunction<void(const FEFBError&)> OnComplete);
	void DeleteUser(const FString& Uid, TFunction<void(const FEFBError&)> OnComplete);
	void BatchDeleteUsers(const TArray<FString>& Uids, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete);
	void ListUsers(int32 MaxResults, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBAdminListUsersResult&)> OnComplete);

	void GeneratePasswordResetLink(const FString& Email, TFunction<void(const FEFBError&, const FString& ActionLink)> OnComplete);
	void GenerateEmailVerificationLink(const FString& Email, TFunction<void(const FEFBError&, const FString& ActionLink)> OnComplete);

	void VerifyIdToken(const FString& IdToken, bool bCheckRevoked, TFunction<void(const FEFBError&, const FEFBVerifiedIdToken&)> OnComplete);
	void CreateCustomToken(const FString& Uid, const FString& DeveloperClaimsJson, TFunction<void(const FEFBError&, const FString& CustomToken)> OnComplete, int32 ExpiresInSeconds = 3600);

	TSharedRef<FEFBIdTokenVerifier> GetIdTokenVerifier() const { return IdTokenVerifier; }

private:
	void LookupAccount(const FString& FieldName, const FString& FieldValue, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete);
	void GenerateOobLink(const FString& RequestType, const FString& Email, TFunction<void(const FEFBError&, const FString& ActionLink)> OnComplete);

	FString ProjectId;
	TSharedRef<FEFBAdminTokenManager> TokenManager;
	TSharedRef<FEFBRestClient> RestClient;
	TSharedRef<IEFBClock> Clock;
	FEFBCustomTokenMinter CustomTokenMinter;
	TSharedRef<FEFBIdTokenVerifier> IdTokenVerifier;
};

/** Admin Firestore service over Firestore v1 REST (§9.5). */
class EXTENDEDFIREBASEADMIN_API FEFBAdminFirestore
{
public:
	FEFBAdminFirestore(FString InProjectId, TSharedRef<FEFBRestClient> InRestClient, FString InDefaultDatabaseId = TEXT("(default)"));
	~FEFBAdminFirestore();

	void GetDocument(const FString& DocumentPath, TFunction<void(const FEFBError&, const FEFBDocument&)> OnComplete, const FString& DatabaseId = FString());
	void SetDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId = FString());
	void UpdateDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId = FString());
	void DeleteDocument(const FString& DocumentPath, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId = FString());

	/** Atomic commit with field transforms & preconditions. */
	void Commit(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId = FString(), const FString& TransactionId = FString());

	/** Non-atomic batchWrite returning one per-write outcome in FEFBBatchResult (§9.5, §11.11). */
	void BatchWrite(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete, const FString& DatabaseId = FString());

	void BatchGet(const TArray<FString>& DocumentPaths, TFunction<void(const FEFBError&, const TArray<FEFBDocument>&)> OnComplete, const FString& DatabaseId = FString(), const FString& TransactionId = FString());
	void RunQuery(const FEFBFirestoreQuery& Query, TFunction<void(const FEFBError&, const FEFBQueryResult&)> OnComplete, const FString& DatabaseId = FString());
	void RunAggregationQuery(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, TFunction<void(const FEFBError&, const FEFBAggregationResult&)> OnComplete, const FString& DatabaseId = FString());
	void ListDocuments(const FString& CollectionPath, int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const TArray<FEFBDocument>&, const FString& NextPageToken)> OnComplete, const FString& DatabaseId = FString());

	void BeginTransaction(bool bReadOnly, TFunction<void(const FEFBError&, const FString& TransactionId)> OnComplete, const FString& DatabaseId = FString(), const FString& RetryTransactionId = FString());
	void RollbackTransaction(const FString& TransactionId, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId = FString());

	/** Helper running a single read-modify-write transaction with automatic rollback on failure (§9.5, §11.7). */
	void RunTransaction(
		const TArray<FString>& ReadPaths,
		TFunction<bool(const TArray<FEFBDocument>& ReadDocs, FEFBWriteBatch& OutWrites, FEFBError& OutAbortError)> Mutator,
		TFunction<void(const FEFBError&)> OnComplete,
		const FString& DatabaseId = FString(),
		int32 MaxAttempts = 5);

private:
	FString ResolveDb(const FString& DatabaseId) const { return DatabaseId.IsEmpty() ? DefaultDatabaseId : DatabaseId; }

	FString ProjectId;
	TSharedRef<FEFBRestClient> RestClient;
	FString DefaultDatabaseId;
	TSharedRef<std::atomic<bool>> AliveToken;
};

/** Admin Realtime Database service over RTDB REST (§9.5). */
class EXTENDEDFIREBASEADMIN_API FEFBAdminDatabase
{
public:
	FEFBAdminDatabase(FString InDatabaseUrl, TSharedRef<FEFBRestClient> InRestClient, TSharedPtr<IEFBClock> InClock = nullptr);

	/**
	 * Optional auth_variable_override JSON string (e.g. "{\"uid\":\"player1\"}") so a server can
	 * evaluate Realtime Database security rules as a specific user instead of full admin access (§9.5).
	 */
	void SetAuthVariableOverride(const FString& OverrideJson) { AuthVariableOverrideJson = OverrideJson; }
	const FString& GetAuthVariableOverride() const { return AuthVariableOverrideJson; }

	void GetValue(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnComplete, bool bShallow = false, bool bRequestETag = false);
	void Query(const FString& Path, const FEFBDatabaseQuery& QuerySpec, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnComplete);
	void SetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnComplete, const FString& IfMatchETag = FString());
	void UpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnComplete);
	void PushValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&, const FString& GeneratedKey)> OnComplete);
	void DeleteValue(const FString& Path, TFunction<void(const FEFBError&)> OnComplete, const FString& IfMatchETag = FString());

private:
	void AttachOverride(FEFBRestRequest& Req) const;

	FString DatabaseUrl;
	TSharedRef<FEFBRestClient> RestClient;
	TSharedRef<IEFBClock> Clock;
	FString AuthVariableOverrideJson;
};

/** Admin Cloud Storage service over Cloud Storage JSON API v1 + V4 Signed URLs (§9.5). */
class EXTENDEDFIREBASEADMIN_API FEFBAdminStorage
{
public:
	FEFBAdminStorage(FString InBucket, TSharedRef<FEFBAdminTokenManager> InTokenManager, TSharedRef<FEFBRestClient> InRestClient);
	~FEFBAdminStorage();

	/** Uploads bytes (multipart with metadata for <= 256 KiB, resumable 256 KiB chunks for larger payloads, §9.5). */
	void UploadBytes(const FString& ObjectName, const TArray<uint8>& Bytes, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride = FString());
	void DownloadBytes(const FString& ObjectName, TFunction<void(const FEFBError&, const TArray<uint8>&)> OnComplete, const FString& BucketOverride = FString());
	void GetMetadata(const FString& ObjectName, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride = FString());
	void UpdateMetadata(const FString& ObjectName, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride = FString());
	void ListObjects(const FString& Prefix, int32 MaxResults, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnComplete, const FString& BucketOverride = FString());
	void DeleteObject(const FString& ObjectName, TFunction<void(const FEFBError&)> OnComplete, const FString& BucketOverride = FString());

	/** Reads firebaseStorageDownloadTokens metadata and constructs the v0 download URL if present (§9.5). */
	void GetDownloadUrl(const FString& ObjectName, TFunction<void(const FEFBError&, const FString& DownloadUrl)> OnComplete, const FString& BucketOverride = FString());

	/** Generates a Cloud Storage V4 Signed URL locally or via keyless IAM signBlob (§9.4, §9.5). */
	void GenerateSignedUrl(const FString& ObjectName, const FEFBSignedUrlOptions& Options, TFunction<void(const FEFBError&, const FString& SignedUrl)> OnComplete, const FString& BucketOverride = FString());

private:
	FString ResolveBucket(const FString& BucketOverride) const { return BucketOverride.IsEmpty() ? DefaultBucket : BucketOverride; }
	static void SendResumableChunks(
		TSharedRef<std::atomic<bool>> AliveToken,
		TSharedRef<FEFBRestClient> Client,
		const FString& UploadUrl,
		const TSharedRef<TArray<uint8>>& Bytes,
		int32 Offset,
		TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete);

	FString DefaultBucket;
	TSharedRef<FEFBAdminTokenManager> TokenManager;
	TSharedRef<FEFBRestClient> RestClient;
	TSharedRef<std::atomic<bool>> AliveToken;
};

/** Admin Cloud Messaging service over FCM HTTP v1 (§9.5). Uses new registrations/.../topicSubscriptions API. */
class EXTENDEDFIREBASEADMIN_API FEFBAdminMessaging
{
public:
	FEFBAdminMessaging(FString InProjectId, TSharedRef<FEFBRestClient> InRestClient);
	~FEFBAdminMessaging();

	/** Sends a single FCM v1 message. Never retried automatically (§11.3). */
	void Send(const FEFBAdminMessage& Message, TFunction<void(const FEFBError&, const FString& MessageId)> OnComplete);

	/** Sends multiple messages using bounded concurrency and returns per-target outcomes (§9.5). */
	void SendEach(const TArray<FEFBAdminMessage>& Messages, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete);

	/** Subscribes an installation id or registration token to Topic; ALREADY_EXISTS counts as Ok (§9.5). */
	void SubscribeToTopic(const FString& Registration, const FString& Topic, TFunction<void(const FEFBError&)> OnComplete);
	void UnsubscribeFromTopic(const FString& Registration, const FString& Topic, TFunction<void(const FEFBError&)> OnComplete);
	void ListTopicSubscriptions(const FString& Registration, int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBTopicSubscriptionList&)> OnComplete);

private:
	FString ProjectId;
	TSharedRef<FEFBRestClient> RestClient;
	TSharedRef<std::atomic<bool>> AliveToken;
};

/** Admin Remote Config service over Remote Config v1 + Server Template local evaluator (§9.5). */
class EXTENDEDFIREBASEADMIN_API FEFBAdminRemoteConfig
{
public:
	FEFBAdminRemoteConfig(FString InProjectId, TSharedRef<FEFBRestClient> InRestClient);

	void GetTemplate(TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete);
	void ValidateTemplate(const FEFBRemoteConfigTemplate& Template, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete);
	void PublishTemplate(const FEFBRemoteConfigTemplate& Template, bool bForce, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete);
	void ListVersions(int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const TArray<FEFBRemoteConfigVersion>&, const FString& NextPageToken)> OnComplete);
	void Rollback(const FString& VersionNumber, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete);

	/** Fetches the server template (namespaces/firebase-server/serverRemoteConfig, Preview, §9.5). */
	void GetServerTemplate(TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete);

	/**
	 * Evaluates a server Remote Config template JSON locally for the given Context (§9.5).
	 * Supports: and, or, true, false, customSignal, and percent (SHA-256 micro-percent hash).
	 */
	static bool EvaluateServerTemplate(
		const FString& ServerTemplateJson,
		const FEFBServerConfigEvalContext& Context,
		TMap<FString, FString>& OutResolvedParameters,
		FEFBError& OutError);

	/** Computes the exact Firebase micro-percent bucket [0, 99999999] via SHA-256 of "<seed>.<id>" or "<id>" (§9.5). */
	static int64 ComputePercentMicroBucket(const FString& Seed, const FString& RandomizationId);

private:
	FString ProjectId;
	TSharedRef<FEFBRestClient> RestClient;
};

/** Admin App Check service: verify, consume (replay protection), and mint tokens (§9.4, §9.5). */
class EXTENDEDFIREBASEADMIN_API FEFBAdminAppCheck
{
public:
	FEFBAdminAppCheck(
		FString InProjectId,
		FString InProjectNumber,
		TSharedRef<FEFBAdminTokenManager> InTokenManager,
		TSharedRef<FEFBRestClient> InRestClient,
		double InClockSkewSeconds = 0.0,
		TSharedPtr<IEFBClock> InClock = nullptr);

	void VerifyToken(const FString& AppCheckToken, bool bConsume, TFunction<void(const FEFBError&, const FEFBVerifiedAppCheckToken&)> OnComplete);
	void CreateToken(const FString& AppId, int32 TtlSeconds, TFunction<void(const FEFBError&, const FEFBMintedAppCheckToken&)> OnComplete);

	TSharedRef<FEFBAppCheckVerifier> GetVerifier() const { return Verifier; }

private:
	TSharedRef<FEFBAppCheckVerifier> Verifier;
	FEFBAppCheckTokenMinter Minter;
};

/** Admin server-side GA4 Measurement Protocol sender (§8.9, §9.5). */
class EXTENDEDFIREBASEADMIN_API FEFBAdminAnalytics
{
public:
	FEFBAdminAnalytics(FString InMeasurementId, bool bInEuEndpoint, TSharedRef<FEFBRestClient> InRestClient, FString InApiSecretOverride = FString());

	/** Sends server-verified events with the player's client_id (secret loaded from env/credential store unless overridden). */
	void SendEvents(
		const FString& ClientId,
		const FString& UserId,
		const TArray<FEFBAdminAnalyticsEvent>& Events,
		TFunction<void(const FEFBError&)> OnComplete,
		bool bDebugValidate = false);

	/** Resolves the GA4 API secret from override, FIREBASE_GA4_API_SECRET env, or FEFCredentialStore (§8.9, §9.2). */
	FString ResolveApiSecret() const;

private:
	FString MeasurementId;
	bool bEuEndpoint = false;
	TSharedRef<FEFBRestClient> RestClient;
	FString ApiSecretOverride;
};
