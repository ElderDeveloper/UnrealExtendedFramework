// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBErrors.h"

/** Options for Cloud Storage V4 Signed URLs (§9.4). */
struct EXTENDEDFIREBASEADMIN_API FEFBSignedUrlOptions
{
	/** HTTP verb permitted by the signed URL (GET, PUT, DELETE, HEAD). */
	FString Method = TEXT("GET");

	/** Validity duration in seconds (1 to 604800 = 7 days max, §9.4). */
	int32 ExpirationSeconds = 900;

	/** Optional Content-Type bound into signed headers (typically for PUT uploads). */
	FString ContentType;

	/** Optional extra query parameters included in the canonical request. */
	TMap<FString, FString> QueryParameters;

	/** Optional extra signed headers (names are lowercased). */
	TMap<FString, FString> ExtensionHeaders;

	/** Signing timestamp in UTC; defaults to FDateTime::UtcNow() when zero. */
	FDateTime TimestampUtc;
};

/** Intermediate canonical parts shared between local private-key signing and keyless IAM signBlob signing (§9.4). */
struct EXTENDEDFIREBASEADMIN_API FEFBSignedUrlParts
{
	FString Host;
	FString CanonicalUri;
	FString CanonicalQueryString;
	FString StringToSign;
};

/** Cloud Storage V4 signed URL generator (GOOG4-RSA-SHA256, UNSIGNED-PAYLOAD, §9.4). */
namespace FEFBSignedUrl
{
	inline constexpr int32 MaxExpirationSeconds = 604800; // 7 days

	/** Builds the V4 canonical request and StringToSign without performing signing yet. */
	EXTENDEDFIREBASEADMIN_API bool BuildParts(
		const FString& Bucket,
		const FString& ObjectName,
		const FString& ClientEmail,
		const FEFBSignedUrlOptions& Options,
		FEFBSignedUrlParts& OutParts,
		FEFBError& OutError);

	/** Finalizes a V4 signed URL from Parts and raw RSA-SHA256 signature bytes. */
	EXTENDEDFIREBASEADMIN_API FString FinalizeFromSignature(const FEFBSignedUrlParts& Parts, const TArray<uint8>& SignatureBytes);

	/** Generates a complete Cloud Storage V4 signed URL locally using a service account private key PEM. */
	EXTENDEDFIREBASEADMIN_API bool GenerateLocal(
		const FString& Bucket,
		const FString& ObjectName,
		const FString& ClientEmail,
		const FString& PrivateKeyPem,
		const FEFBSignedUrlOptions& Options,
		FString& OutSignedUrl,
		FEFBError& OutError);
}
