// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBErrors.h"
#include "EFBJwtDecode.h"

/**
 * OpenSSL EVP cryptographic primitives for ExtendedFirebaseAdmin (§9.4).
 *
 * Uses EVP_PKEY, EVP_DigestSign* and EVP_DigestVerify* (compatible with UE's OpenSSL 1.1.1t and 3.x).
 * Refuses "none" and symmetric algorithms like "HS256".
 */
namespace EFBJwt
{
	/** True when Admin functionality was compiled into this target (WITH_EFB_ADMIN == 1). */
	EXTENDEDFIREBASEADMIN_API bool IsAdminCompiledIn();

	/** Computes raw 32-byte SHA-256 digest via OpenSSL EVP. */
	EXTENDEDFIREBASEADMIN_API bool Sha256Raw(const uint8* Data, int32 NumBytes, TArray<uint8>& OutDigest);

	/** Computes lowercase hex SHA-256 digest of UTF-8 text. */
	EXTENDEDFIREBASEADMIN_API FString Sha256Hex(const FString& Utf8Text);
	EXTENDEDFIREBASEADMIN_API FString Sha256Hex(const uint8* Data, int32 NumBytes);

	/** Signs arbitrary bytes with RS256 (PKCS#1 v1.5 + SHA-256) using a PKCS#8 / PEM RSA private key. */
	EXTENDEDFIREBASEADMIN_API bool SignBytesRs256(const uint8* Data, int32 NumBytes, const FString& PrivateKeyPem, TArray<uint8>& OutSignature, FEFBError& OutError);

	/** Builds and signs a compact RS256 JWS ("base64url(header).base64url(payload).base64url(sig)"). */
	EXTENDEDFIREBASEADMIN_API bool SignRs256(const FString& HeaderJson, const FString& PayloadJson, const FString& PrivateKeyPem, FString& OutCompactJwt, FEFBError& OutError);

	/** Convenience builder creating {"alg":"RS256","typ":"JWT","kid":...} header + PayloadJson signed with RS256. */
	EXTENDEDFIREBASEADMIN_API bool SignJwtRs256(const FString& PayloadJson, const FString& PrivateKeyPem, const FString& KeyId, FString& OutCompactJwt, FEFBError& OutError);

	/** Verifies a compact RS256 JWS against an X.509 PEM certificate (e.g. Google securetoken x509 certs). */
	EXTENDEDFIREBASEADMIN_API bool VerifyRs256WithCertPem(const FString& CompactJwt, const FString& X509CertPem, FEFBDecodedJwt& OutDecoded, FEFBError& OutError);

	/** Verifies a compact RS256 JWS against an RSA public key PEM. */
	EXTENDEDFIREBASEADMIN_API bool VerifyRs256WithPublicKeyPem(const FString& CompactJwt, const FString& PublicKeyPem, FEFBDecodedJwt& OutDecoded, FEFBError& OutError);

	/** Verifies a compact RS256 JWS against a JWK RSA modulus (n) and exponent (e) in Base64url (e.g. App Check JWKS). */
	EXTENDEDFIREBASEADMIN_API bool VerifyRs256WithJwkRsa(const FString& CompactJwt, const FString& ModulusBase64Url, const FString& ExponentBase64Url, FEFBDecodedJwt& OutDecoded, FEFBError& OutError);

	/** Generates a runtime RSA-2048 keypair, self-signed X.509 cert, and JWK n/e values for offline tests (§16.1). */
	EXTENDEDFIREBASEADMIN_API bool GenerateTestRsa2048KeyPair(
		FString& OutPrivateKeyPem,
		FString& OutPublicKeyPem,
		FString& OutSelfSignedCertPem,
		FString& OutJwkModulusBase64Url,
		FString& OutJwkExponentBase64Url,
		FEFBError& OutError);
}
