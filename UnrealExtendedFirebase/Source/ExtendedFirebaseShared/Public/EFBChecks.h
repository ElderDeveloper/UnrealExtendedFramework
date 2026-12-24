// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBQuery.h"
#include "EFBValue.h"

/**
 * Input validation, size limits, field-path escaping and percent encoding (§6.5).
 *
 * Every public service validates arguments through this namespace before reaching any back end
 * so REST and Native fail identically and the C++ SDK never receives an argument it would throw on (§11.2).
 */
namespace EFBChecks
{
	inline constexpr int32 MaxFirestoreIdBytes = 1500;
	inline constexpr int32 MaxFirestoreDocNameBytes = 6 * 1024;
	inline constexpr int32 MaxFirestoreDocBytes = 1024 * 1024;
	inline constexpr int32 MaxFirestoreFieldValueBytes = (1024 * 1024) - 89;
	inline constexpr int32 MaxFirestoreNestingDepth = 20;
	inline constexpr int32 MaxFirestoreTransformsPerDoc = 500;
	inline constexpr int32 MaxFirestoreCommitBytes = 10 * 1024 * 1024;
	inline constexpr int32 MaxFirestoreInValues = 30;
	inline constexpr int32 MaxFirestoreNotInValues = 10;

	inline constexpr int32 MaxDatabaseKeyBytes = 768;
	inline constexpr int32 MaxDatabaseDepth = 31; // fewer than 32 levels
	inline constexpr int32 MaxDatabaseStringBytes = 10 * 1024 * 1024;
	inline constexpr int32 MaxDatabaseWriteBytes = 16 * 1024 * 1024;

	inline constexpr int32 MaxStorageObjectNameBytes = 1024;
	inline constexpr int32 MaxStorageCustomMetadataBytes = 8 * 1024;

	inline constexpr int32 MaxUidChars = 128;
	inline constexpr int32 MaxCustomClaimsBytes = 1000;

	inline constexpr int32 MaxRemoteConfigSignals = 100;
	inline constexpr int32 MaxRemoteConfigSignalKeyChars = 250;
	inline constexpr int32 MaxRemoteConfigSignalValueChars = 500;

	inline constexpr int32 MaxTopicNameChars = 900;
	inline constexpr int32 MaxTopicsPerInstance = 2000;

	/** Percent-encodes every byte except A-Z, a-z, 0-9, '_' and '-' (§6.5). */
	EXTENDEDFIREBASESHARED_API FString PercentEncodeSegment(const FString& Value);

	/** Quotes a Firestore field path segment with backticks when not [A-Za-z_][A-Za-z0-9_]* (§6.5). */
	EXTENDEDFIREBASESHARED_API FString EscapeFieldSegment(const FString& Segment);

	/** Formats dot-separated Firestore field path segments (escaping special segments, §6.5). */
	EXTENDEDFIREBASESHARED_API FString FormatFieldPath(const TArray<FString>& Segments);

	/** Splits and re-formats a raw Firestore field path string safely (supports backticked segments). */
	EXTENDEDFIREBASESHARED_API bool ParseAndFormatFieldPath(const FString& RawFieldPath, FString& OutFormatted, FString& OutError);

	// Firestore
	EXTENDEDFIREBASESHARED_API FEFBError ValidateDocumentId(const FString& DocumentId);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateDocumentPath(const FString& DocumentPath);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateCollectionPath(const FString& CollectionPath);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateFieldName(const FString& FieldName);
	EXTENDEDFIREBASESHARED_API int64 ComputeFirestoreValueSize(const FEFBValue& Value);
	EXTENDEDFIREBASESHARED_API int64 ComputeFirestoreDocumentSize(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateFirestoreValue(const FEFBValue& Value, int32 CurrentDepth = 1, bool bInsideArray = false);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateFirestoreFields(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms = TArray<FEFBFieldTransform>());
	EXTENDEDFIREBASESHARED_API FEFBError ValidateFirestoreBatch(const FEFBWriteBatch& Batch);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateFirestoreQuery(const FEFBFirestoreQuery& Query);

	// Realtime Database
	EXTENDEDFIREBASESHARED_API FEFBError ValidateDatabaseKey(const FString& Key);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateDatabasePath(const FString& Path, bool bAllowEmptyRoot = true);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateDatabaseValue(const FEFBValue& Value, int32 BaseDepth = 0);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateDatabaseQuery(const FEFBDatabaseQuery& Query);

	// Storage
	EXTENDEDFIREBASESHARED_API FEFBError ValidateStorageObjectName(const FString& ObjectName);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateStorageCustomMetadata(const TMap<FString, FString>& CustomMetadata);

	// Authentication
	EXTENDEDFIREBASESHARED_API FEFBError ValidateUid(const FString& Uid);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateEmailSyntax(const FString& Email);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateCustomClaimsJson(const FString& ClaimsJson);
	EXTENDEDFIREBASESHARED_API bool IsReservedCustomClaim(const FString& ClaimName);

	// Remote Config
	EXTENDEDFIREBASESHARED_API FEFBError ValidateCustomSignals(const TMap<FString, FString>& Signals);

	// Messaging
	EXTENDEDFIREBASESHARED_API FEFBError ValidateTopicName(const FString& TopicName);

	// Platform layer
	EXTENDEDFIREBASESHARED_API FEFBError ValidatePlatformId(const FString& Id);
	EXTENDEDFIREBASESHARED_API FEFBError ValidateCloudFileName(const FString& FileName);
}
