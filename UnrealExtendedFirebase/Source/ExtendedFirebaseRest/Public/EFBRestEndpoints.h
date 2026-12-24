// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBDocument.h"
#include "EFBQuery.h"
#include "EFBTypes.h"

/**
 * Single authoritative endpoint table and request body builders for every Google/Firebase REST API (§7.2, §7.3).
 */
namespace EFBRestEndpoints
{
	// Auth (Identity Toolkit & Secure Token)
	EXTENDEDFIREBASEREST_API FString IdentityToolkitUser(const FString& Method);
	EXTENDEDFIREBASEREST_API FString SecureToken();
	EXTENDEDFIREBASEREST_API FString IdentityToolkitAdmin(const FString& ProjectId, const FString& PathSuffix);

	// Firestore v1
	EXTENDEDFIREBASEREST_API FString FirestoreDatabaseRoot(const FString& ProjectId, const FString& DatabaseId = TEXT("(default)"));
	EXTENDEDFIREBASEREST_API FString FirestoreDocumentResourceName(const FString& ProjectId, const FString& DatabaseId, const FString& DocumentPath);
	EXTENDEDFIREBASEREST_API FString FirestoreDocumentUrl(const FString& ProjectId, const FString& DatabaseId, const FString& DocumentPath);
	/** Appends repeated updateMask.fieldPaths or mask.fieldPaths query keys safely (§7.4). */
	EXTENDEDFIREBASEREST_API FString AppendRepeatedQueryParam(const FString& Url, const FString& Key, const TArray<FString>& Values);
	EXTENDEDFIREBASEREST_API FString FirestoreRunQueryUrl(const FString& ProjectId, const FString& DatabaseId, const FString& ParentDocumentPath = FString());
	EXTENDEDFIREBASEREST_API FString FirestoreRunAggregationQueryUrl(const FString& ProjectId, const FString& DatabaseId, const FString& ParentDocumentPath = FString());
	EXTENDEDFIREBASEREST_API FString FirestoreCommitUrl(const FString& ProjectId, const FString& DatabaseId);
	EXTENDEDFIREBASEREST_API FString FirestoreBatchGetUrl(const FString& ProjectId, const FString& DatabaseId);
	EXTENDEDFIREBASEREST_API FString FirestoreBatchWriteUrl(const FString& ProjectId, const FString& DatabaseId);
	EXTENDEDFIREBASEREST_API FString FirestoreBeginTransactionUrl(const FString& ProjectId, const FString& DatabaseId);
	EXTENDEDFIREBASEREST_API FString FirestoreRollbackUrl(const FString& ProjectId, const FString& DatabaseId);

	/** Builds a Firestore v1 commit/batchWrite request JSON body from FEFBWriteBatch. */
	EXTENDEDFIREBASEREST_API FString BuildFirestoreCommitBody(const FString& ProjectId, const FString& DatabaseId, const FEFBWriteBatch& Batch, const FString& TransactionId = FString());

	/** Generates a 20-char random Firestore AutoId (§11.3). */
	EXTENDEDFIREBASEREST_API FString GenerateFirestoreAutoId();

	// Realtime Database
	EXTENDEDFIREBASEREST_API FString DatabaseUrl(const FString& BaseDatabaseUrl, const FString& Path);
	EXTENDEDFIREBASEREST_API FString BuildDatabaseQueryUrl(const FString& BaseDatabaseUrl, const FString& Path, const FEFBDatabaseQuery& Query, bool bPrintSilent = false);
	/** Generates a chronologically ordered 20-char Firebase RTDB push key (§8.4, §11.3). */
	EXTENDEDFIREBASEREST_API FString GenerateDatabasePushId(int64 TimestampMilliseconds);

	// Firebase Storage v0 (client) & Cloud Storage JSON v1 (admin)
	EXTENDEDFIREBASEREST_API FString FirebaseStorageObjectUrl(const FString& Bucket, const FString& ObjectName);
	EXTENDEDFIREBASEREST_API FString FirebaseStorageUploadUrl(const FString& Bucket, const FString& ObjectName);
	EXTENDEDFIREBASEREST_API FString FirebaseStorageListUrl(const FString& Bucket);
	EXTENDEDFIREBASEREST_API FString FirebaseStorageDownloadUrl(const FString& Bucket, const FString& ObjectName, const FString& DownloadToken);
	EXTENDEDFIREBASEREST_API FString CloudStorageObjectUrl(const FString& Bucket, const FString& ObjectName);
	EXTENDEDFIREBASEREST_API FString CloudStorageUploadUrl(const FString& Bucket, const FString& ObjectName, const FString& UploadType);
	EXTENDEDFIREBASEREST_API FString CloudStorageListUrl(const FString& Bucket);

	/** Builds a multipart/related upload body (JSON metadata part + binary data part) for Storage v0 / JSON v1 (§7.3). */
	EXTENDEDFIREBASEREST_API TArray<uint8> BuildMultipartUploadBody(const FString& MetadataJson, const TArray<uint8>& PayloadBytes, const FString& PayloadContentType, const FString& Boundary);

	// Callable Functions
	EXTENDEDFIREBASEREST_API FString CallableFunctionUrl(const FString& ProjectId, const FString& Region, const FString& FunctionName);

	// Installations
	EXTENDEDFIREBASEREST_API FString InstallationsCreateUrl(const FString& ProjectId);
	EXTENDEDFIREBASEREST_API FString InstallationsGenerateTokenUrl(const FString& ProjectId, const FString& Fid);
	EXTENDEDFIREBASEREST_API FString InstallationsDeleteUrl(const FString& ProjectId, const FString& Fid);
	/** Generates a valid 22-char base64url FID starting with c, d, e or f (§7.3). */
	EXTENDEDFIREBASEREST_API FString GenerateInstallationFid();

	// Remote Config
	EXTENDEDFIREBASEREST_API FString RemoteConfigClientFetchUrl(const FString& ProjectId);
	EXTENDEDFIREBASEREST_API FString RemoteConfigAdminTemplateUrl(const FString& ProjectId);
	EXTENDEDFIREBASEREST_API FString RemoteConfigAdminListVersionsUrl(const FString& ProjectId);
	EXTENDEDFIREBASEREST_API FString RemoteConfigAdminRollbackUrl(const FString& ProjectId);
	EXTENDEDFIREBASEREST_API FString RemoteConfigAdminServerTemplateUrl(const FString& ProjectId);

	// App Check
	EXTENDEDFIREBASEREST_API FString AppCheckExchangeDebugTokenUrl(const FString& ProjectId, const FString& AppId);
	EXTENDEDFIREBASEREST_API FString AppCheckExchangeCustomTokenUrl(const FString& ProjectId, const FString& AppId);
	EXTENDEDFIREBASEREST_API FString AppCheckJwksUrl();
	EXTENDEDFIREBASEREST_API FString AppCheckVerifyTokenUrl(const FString& ProjectId);

	// FCM HTTP v1 (Admin)
	EXTENDEDFIREBASEREST_API FString FcmSendUrl(const FString& ProjectId);
	EXTENDEDFIREBASEREST_API FString FcmTopicSubscriptionsUrl(const FString& ProjectId, const FString& Registration, const FString& TopicName = FString());

	// GA4 Measurement Protocol
	EXTENDEDFIREBASEREST_API FString Ga4CollectUrl(bool bEuEndpoint, bool bDebugEndpoint);

	// OAuth2, IAM Credentials & Metadata Server (Admin)
	EXTENDEDFIREBASEREST_API FString OAuth2TokenUrl();
	EXTENDEDFIREBASEREST_API FString IdTokenPublicCertsUrl();
	EXTENDEDFIREBASEREST_API FString IamSignJwtUrl(const FString& ServiceAccountEmail);
	EXTENDEDFIREBASEREST_API FString IamSignBlobUrl(const FString& ServiceAccountEmail);
	EXTENDEDFIREBASEREST_API FString IamGenerateIdTokenUrl(const FString& ServiceAccountEmail);
	EXTENDEDFIREBASEREST_API FString MetadataAccessTokenUrl(const FString& Scopes = FString());
	EXTENDEDFIREBASEREST_API FString MetadataIdentityTokenUrl(const FString& Audience);
	EXTENDEDFIREBASEREST_API FString MetadataServiceAccountEmailUrl();
}
