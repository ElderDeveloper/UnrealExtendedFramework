// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * Unverified JWT decoding and base64url helpers (§4.1, §8.2).
 *
 * Client code decodes claims from an ID token already issued to it by Firebase.
 * NEVER trust an unverified token for server authorization — use FEFBIdTokenVerifier in
 * ExtendedFirebaseAdmin for cryptographic verification (§9.4).
 */
struct EXTENDEDFIREBASESHARED_API FEFBDecodedJwt
{
	FString HeaderJson;
	FString PayloadJson;
	FString SigningInput;
	TArray<uint8> SignatureBytes;

	FString Algorithm;
	FString KeyId;
	FString Type;

	FString Issuer;
	FString Subject;
	TArray<FString> Audiences;
	int64 IssuedAt = 0;
	int64 ExpiresAt = 0;
	int64 AuthTime = 0;
	FString Email;
	bool bEmailVerified = false;
	FString SignInProvider;
	/** Custom claims JSON object (excluding standard Firebase/JWT claims). */
	FString CustomClaimsJson;

	bool bValid = false;
};

namespace EFBJwtDecode
{
	/** Base64url encoding without '=' padding (RFC 7515). */
	EXTENDEDFIREBASESHARED_API FString Base64UrlEncode(const uint8* Bytes, int32 NumBytes);
	EXTENDEDFIREBASESHARED_API FString Base64UrlEncodeString(const FString& Utf8Text);

	/** Base64url decoding (accepts padded or unpadded input). */
	EXTENDEDFIREBASESHARED_API bool Base64UrlDecode(const FString& Base64Url, TArray<uint8>& OutBytes);
	EXTENDEDFIREBASESHARED_API bool Base64UrlDecodeToString(const FString& Base64Url, FString& OutUtf8Text);

	/** Decodes a compact JWS ("header.payload.signature") without verifying the signature. */
	EXTENDEDFIREBASESHARED_API bool DecodeUnverified(const FString& CompactJwt, FEFBDecodedJwt& OutDecoded);
}
