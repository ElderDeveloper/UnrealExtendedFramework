// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Crypto/EFBJwt.h"

#include "Crypto/EFBOpenSslIncludes.h"
#include "Dom/JsonObject.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace EFBJwtPrivate
{
	FString BytesToLowerHex(const uint8* Data, int32 Num)
	{
		static const TCHAR Hex[] = TEXT("0123456789abcdef");
		FString Out;
		Out.Reserve(Num * 2);
		for (int32 i = 0; i < Num; ++i)
		{
			Out.AppendChar(Hex[(Data[i] >> 4) & 0xF]);
			Out.AppendChar(Hex[Data[i] & 0xF]);
		}
		return Out;
	}

#if WITH_EFB_ADMIN
	FString GetOpenSslErrorSummary()
	{
		const unsigned long Code = ERR_get_error();
		while (ERR_get_error() != 0) {}
		if (Code == 0)
		{
			return TEXT("OpenSSL cryptographic operation failed.");
		}
		char Buf[256];
		ERR_error_string_n(Code, Buf, sizeof(Buf));
		return FString(ANSI_TO_TCHAR(Buf));
	}

	bool VerifyDecodedWithEvpKey(const FEFBDecodedJwt& Decoded, EVP_PKEY* PublicKey, FEFBError& OutError)
	{
		if (!Decoded.bValid)
		{
			OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Unauthenticated, TEXT("Malformed JWT."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("MALFORMED_JWT"), true);
			return false;
		}
		if (!Decoded.Algorithm.Equals(TEXT("RS256"), ESearchCase::CaseSensitive))
		{
			OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Unauthenticated,
				FString::Printf(TEXT("Unsupported JWT algorithm '%s' (expected RS256)."), *Decoded.Algorithm),
				false, 0, TEXT("UNAUTHENTICATED"), TEXT("UNSUPPORTED_ALG"), true);
			return false;
		}
		if (!PublicKey)
		{
			OutError = FEFBError::InvalidArgument(EEFBService::Admin, TEXT("Public key is null."), true);
			return false;
		}
		if (EVP_PKEY_base_id(PublicKey) != EVP_PKEY_RSA)
		{
			OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Unauthenticated, TEXT("RS256 requires an RSA public key."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("UNSUPPORTED_KEY_TYPE"), true);
			return false;
		}

		ERR_clear_error();
		const FTCHARToUTF8 SigningUtf8(*Decoded.SigningInput);
		EVP_MD_CTX* Ctx = EVP_MD_CTX_new();
		if (!Ctx)
		{
			OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Failed to allocate EVP_MD_CTX."), false, 0, TEXT("INTERNAL"), FString(), true);
			return false;
		}

		bool bVerified = false;
		if (EVP_DigestVerifyInit(Ctx, nullptr, EVP_sha256(), nullptr, PublicKey) == 1
			&& EVP_DigestVerifyUpdate(Ctx, SigningUtf8.Get(), SigningUtf8.Length()) == 1)
		{
			const int Rc = EVP_DigestVerifyFinal(Ctx, Decoded.SignatureBytes.GetData(), Decoded.SignatureBytes.Num());
			bVerified = (Rc == 1);
		}
		EVP_MD_CTX_free(Ctx);
		ERR_clear_error();

		if (!bVerified)
		{
			OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Unauthenticated, TEXT("JWT RS256 signature verification failed."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("INVALID_SIGNATURE"), true);
			return false;
		}

		OutError = FEFBError::Ok(EEFBService::Admin, true);
		return true;
	}

	FString ReadBioToFString(BIO* Bio)
	{
		BUF_MEM* Mem = nullptr;
		BIO_get_mem_ptr(Bio, &Mem);
		if (!Mem || !Mem->data || Mem->length == 0)
		{
			return FString();
		}
		FUTF8ToTCHAR Conv(Mem->data, static_cast<int32>(Mem->length));
		return FString(Conv.Length(), Conv.Get());
	}
#endif
}

bool EFBJwt::IsAdminCompiledIn()
{
#if WITH_EFB_ADMIN
	return true;
#else
	return false;
#endif
}

bool EFBJwt::Sha256Raw(const uint8* Data, int32 NumBytes, TArray<uint8>& OutDigest)
{
#if WITH_EFB_ADMIN
	OutDigest.SetNumUninitialized(EVP_MAX_MD_SIZE);
	unsigned int DigestLen = 0;
	if (EVP_Digest(Data, static_cast<size_t>(FMath::Max(0, NumBytes)), OutDigest.GetData(), &DigestLen, EVP_sha256(), nullptr) != 1)
	{
		OutDigest.Reset();
		return false;
	}
	OutDigest.SetNum(static_cast<int32>(DigestLen));
	return true;
#else
	(void)Data;
	(void)NumBytes;
	OutDigest.Reset();
	return false;
#endif
}

FString EFBJwt::Sha256Hex(const FString& Utf8Text)
{
	const FTCHARToUTF8 Utf8(*Utf8Text);
	return Sha256Hex(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
}

FString EFBJwt::Sha256Hex(const uint8* Data, int32 NumBytes)
{
	TArray<uint8> Digest;
	if (!Sha256Raw(Data, NumBytes, Digest))
	{
		return FString();
	}
	return EFBJwtPrivate::BytesToLowerHex(Digest.GetData(), Digest.Num());
}

bool EFBJwt::SignBytesRs256(const uint8* Data, int32 NumBytes, const FString& PrivateKeyPem, TArray<uint8>& OutSignature, FEFBError& OutError)
{
	OutSignature.Reset();
#if WITH_EFB_ADMIN
	if (PrivateKeyPem.IsEmpty())
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Admin, TEXT("Private key PEM is empty."), true);
		return false;
	}

	ERR_clear_error();
	const FTCHARToUTF8 PemUtf8(*PrivateKeyPem);
	BIO* Bio = BIO_new_mem_buf(PemUtf8.Get(), PemUtf8.Length());
	if (!Bio)
	{
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Failed to allocate OpenSSL BIO."), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}

	EVP_PKEY* PrivateKey = PEM_read_bio_PrivateKey(Bio, nullptr, nullptr, nullptr);
	BIO_free(Bio);
	if (!PrivateKey)
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Admin,
			FString::Printf(TEXT("Failed to parse PEM private key: %s"), *EFBJwtPrivate::GetOpenSslErrorSummary()), true);
		return false;
	}
	if (EVP_PKEY_base_id(PrivateKey) != EVP_PKEY_RSA)
	{
		EVP_PKEY_free(PrivateKey);
		OutError = FEFBError::InvalidArgument(EEFBService::Admin, TEXT("RS256 signing requires an RSA private key."), true);
		return false;
	}

	EVP_MD_CTX* Ctx = EVP_MD_CTX_new();
	if (!Ctx)
	{
		EVP_PKEY_free(PrivateKey);
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Failed to allocate EVP_MD_CTX."), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}

	bool bSuccess = false;
	size_t SigLen = 0;
	if (EVP_DigestSignInit(Ctx, nullptr, EVP_sha256(), nullptr, PrivateKey) == 1
		&& EVP_DigestSignUpdate(Ctx, Data, static_cast<size_t>(FMath::Max(0, NumBytes))) == 1
		&& EVP_DigestSignFinal(Ctx, nullptr, &SigLen) == 1
		&& SigLen > 0)
	{
		OutSignature.SetNumUninitialized(static_cast<int32>(SigLen));
		if (EVP_DigestSignFinal(Ctx, OutSignature.GetData(), &SigLen) == 1)
		{
			OutSignature.SetNum(static_cast<int32>(SigLen));
			bSuccess = true;
		}
	}

	EVP_MD_CTX_free(Ctx);
	EVP_PKEY_free(PrivateKey);

	if (!bSuccess)
	{
		OutSignature.Reset();
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, EFBJwtPrivate::GetOpenSslErrorSummary(), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}

	OutError = FEFBError::Ok(EEFBService::Admin, true);
	return true;
#else
	(void)Data;
	(void)NumBytes;
	(void)PrivateKeyPem;
	OutError = FEFBError::NotAvailable(EEFBService::Admin, TEXT("ExtendedFirebaseAdmin is compiled out of this target."), true);
	return false;
#endif
}

bool EFBJwt::SignRs256(const FString& HeaderJson, const FString& PayloadJson, const FString& PrivateKeyPem, FString& OutCompactJwt, FEFBError& OutError)
{
	OutCompactJwt.Reset();
	const FString HeaderB64 = EFBJwtDecode::Base64UrlEncodeString(HeaderJson);
	const FString PayloadB64 = EFBJwtDecode::Base64UrlEncodeString(PayloadJson);
	const FString SigningInput = HeaderB64 + TEXT(".") + PayloadB64;

	const FTCHARToUTF8 InputUtf8(*SigningInput);
	TArray<uint8> SigBytes;
	if (!SignBytesRs256(reinterpret_cast<const uint8*>(InputUtf8.Get()), InputUtf8.Length(), PrivateKeyPem, SigBytes, OutError))
	{
		return false;
	}

	const FString SigB64 = EFBJwtDecode::Base64UrlEncode(SigBytes.GetData(), SigBytes.Num());
	OutCompactJwt = SigningInput + TEXT(".") + SigB64;
	return true;
}

bool EFBJwt::SignJwtRs256(const FString& PayloadJson, const FString& PrivateKeyPem, const FString& KeyId, FString& OutCompactJwt, FEFBError& OutError)
{
	const TSharedRef<FJsonObject> HeaderObj = MakeShared<FJsonObject>();
	HeaderObj->SetStringField(TEXT("alg"), TEXT("RS256"));
	HeaderObj->SetStringField(TEXT("typ"), TEXT("JWT"));
	if (!KeyId.IsEmpty())
	{
		HeaderObj->SetStringField(TEXT("kid"), KeyId);
	}

	FString HeaderJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&HeaderJson);
	FJsonSerializer::Serialize(HeaderObj, Writer);
	return SignRs256(HeaderJson, PayloadJson, PrivateKeyPem, OutCompactJwt, OutError);
}

bool EFBJwt::VerifyRs256WithCertPem(const FString& CompactJwt, const FString& X509CertPem, FEFBDecodedJwt& OutDecoded, FEFBError& OutError)
{
#if WITH_EFB_ADMIN
	if (!EFBJwtDecode::DecodeUnverified(CompactJwt, OutDecoded))
	{
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Unauthenticated, TEXT("Malformed compact JWT."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("MALFORMED_JWT"), true);
		return false;
	}

	const FTCHARToUTF8 CertUtf8(*X509CertPem);
	BIO* Bio = BIO_new_mem_buf(CertUtf8.Get(), CertUtf8.Length());
	if (!Bio)
	{
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Failed to allocate OpenSSL BIO."), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}

	X509* Cert = PEM_read_bio_X509(Bio, nullptr, nullptr, nullptr);
	BIO_free(Bio);
	if (!Cert)
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Admin, TEXT("Failed to parse X.509 PEM certificate."), true);
		return false;
	}

	EVP_PKEY* PubKey = X509_get_pubkey(Cert);
	X509_free(Cert);
	if (!PubKey)
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Admin, TEXT("X.509 certificate contains no public key."), true);
		return false;
	}

	const bool bOk = EFBJwtPrivate::VerifyDecodedWithEvpKey(OutDecoded, PubKey, OutError);
	EVP_PKEY_free(PubKey);
	return bOk;
#else
	(void)CompactJwt;
	(void)X509CertPem;
	OutDecoded = FEFBDecodedJwt();
	OutError = FEFBError::NotAvailable(EEFBService::Admin, TEXT("ExtendedFirebaseAdmin is compiled out of this target."), true);
	return false;
#endif
}

bool EFBJwt::VerifyRs256WithPublicKeyPem(const FString& CompactJwt, const FString& PublicKeyPem, FEFBDecodedJwt& OutDecoded, FEFBError& OutError)
{
#if WITH_EFB_ADMIN
	if (!EFBJwtDecode::DecodeUnverified(CompactJwt, OutDecoded))
	{
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Unauthenticated, TEXT("Malformed compact JWT."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("MALFORMED_JWT"), true);
		return false;
	}

	const FTCHARToUTF8 KeyUtf8(*PublicKeyPem);
	BIO* Bio = BIO_new_mem_buf(KeyUtf8.Get(), KeyUtf8.Length());
	if (!Bio)
	{
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Failed to allocate OpenSSL BIO."), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}

	EVP_PKEY* PubKey = PEM_read_bio_PUBKEY(Bio, nullptr, nullptr, nullptr);
	BIO_free(Bio);
	if (!PubKey)
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Admin, TEXT("Failed to parse public key PEM."), true);
		return false;
	}

	const bool bOk = EFBJwtPrivate::VerifyDecodedWithEvpKey(OutDecoded, PubKey, OutError);
	EVP_PKEY_free(PubKey);
	return bOk;
#else
	(void)CompactJwt;
	(void)PublicKeyPem;
	OutDecoded = FEFBDecodedJwt();
	OutError = FEFBError::NotAvailable(EEFBService::Admin, TEXT("ExtendedFirebaseAdmin is compiled out of this target."), true);
	return false;
#endif
}

bool EFBJwt::VerifyRs256WithJwkRsa(const FString& CompactJwt, const FString& ModulusBase64Url, const FString& ExponentBase64Url, FEFBDecodedJwt& OutDecoded, FEFBError& OutError)
{
#if WITH_EFB_ADMIN
	if (!EFBJwtDecode::DecodeUnverified(CompactJwt, OutDecoded))
	{
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Unauthenticated, TEXT("Malformed compact JWT."), false, 0, TEXT("UNAUTHENTICATED"), TEXT("MALFORMED_JWT"), true);
		return false;
	}

	TArray<uint8> ModBytes, ExpBytes;
	if (!EFBJwtDecode::Base64UrlDecode(ModulusBase64Url, ModBytes) || ModBytes.Num() == 0
		|| !EFBJwtDecode::Base64UrlDecode(ExponentBase64Url, ExpBytes) || ExpBytes.Num() == 0)
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Admin, TEXT("Invalid JWK RSA modulus or exponent."), true);
		return false;
	}

	ERR_clear_error();
	BIGNUM* N = BN_bin2bn(ModBytes.GetData(), ModBytes.Num(), nullptr);
	BIGNUM* E = BN_bin2bn(ExpBytes.GetData(), ExpBytes.Num(), nullptr);
	if (!N || !E)
	{
		BN_free(N);
		BN_free(E);
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Failed to allocate BIGNUMs for JWK RSA key."), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}

	EVP_PKEY* PubKey = nullptr;
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
	OSSL_PARAM_BLD* ParamBld = OSSL_PARAM_BLD_new();
	OSSL_PARAM* Params = nullptr;
	EVP_PKEY_CTX* FromDataCtx = EVP_PKEY_CTX_new_from_name(nullptr, "RSA", nullptr);
	if (ParamBld && FromDataCtx
		&& OSSL_PARAM_BLD_push_BN(ParamBld, OSSL_PKEY_PARAM_RSA_N, N) == 1
		&& OSSL_PARAM_BLD_push_BN(ParamBld, OSSL_PKEY_PARAM_RSA_E, E) == 1
		&& (Params = OSSL_PARAM_BLD_to_param(ParamBld)) != nullptr
		&& EVP_PKEY_fromdata_init(FromDataCtx) == 1
		&& EVP_PKEY_fromdata(FromDataCtx, &PubKey, EVP_PKEY_PUBLIC_KEY, Params) == 1)
	{
		// PubKey created cleanly via OpenSSL 3.x EVP API
	}
	else
	{
		if (PubKey) { EVP_PKEY_free(PubKey); PubKey = nullptr; }
	}
	if (Params) OSSL_PARAM_free(Params);
	if (ParamBld) OSSL_PARAM_BLD_free(ParamBld);
	if (FromDataCtx) EVP_PKEY_CTX_free(FromDataCtx);
	BN_free(N);
	BN_free(E);
	if (!PubKey)
	{
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Failed to construct RSA key from JWK."), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}
#else
	RSA* Rsa = RSA_new();
	if (!Rsa || RSA_set0_key(Rsa, N, E, nullptr) != 1)
	{
		// RSA_set0_key does NOT take ownership on failure, so free N and E unconditionally here.
		BN_free(N);
		BN_free(E);
		if (Rsa)
		{
			RSA_free(Rsa);
		}
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Failed to construct RSA key from JWK."), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}

	PubKey = EVP_PKEY_new();
	if (!PubKey || EVP_PKEY_assign_RSA(PubKey, Rsa) != 1)
	{
		if (PubKey)
		{
			EVP_PKEY_free(PubKey);
		}
		RSA_free(Rsa);
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Failed to bind RSA key to EVP_PKEY."), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}
#endif

	const bool bOk = EFBJwtPrivate::VerifyDecodedWithEvpKey(OutDecoded, PubKey, OutError);
	EVP_PKEY_free(PubKey);
	return bOk;
#else
	(void)CompactJwt;
	(void)ModulusBase64Url;
	(void)ExponentBase64Url;
	OutDecoded = FEFBDecodedJwt();
	OutError = FEFBError::NotAvailable(EEFBService::Admin, TEXT("ExtendedFirebaseAdmin is compiled out of this target."), true);
	return false;
#endif
}

bool EFBJwt::GenerateTestRsa2048KeyPair(
	FString& OutPrivateKeyPem,
	FString& OutPublicKeyPem,
	FString& OutSelfSignedCertPem,
	FString& OutJwkModulusBase64Url,
	FString& OutJwkExponentBase64Url,
	FEFBError& OutError)
{
	OutPrivateKeyPem.Reset();
	OutPublicKeyPem.Reset();
	OutSelfSignedCertPem.Reset();
	OutJwkModulusBase64Url.Reset();
	OutJwkExponentBase64Url.Reset();

#if WITH_EFB_ADMIN
	ERR_clear_error();
	EVP_PKEY_CTX* Pctx = EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr);
	EVP_PKEY* Pkey = nullptr;
	if (!Pctx
		|| EVP_PKEY_keygen_init(Pctx) <= 0
		|| EVP_PKEY_CTX_set_rsa_keygen_bits(Pctx, 2048) <= 0
		|| EVP_PKEY_keygen(Pctx, &Pkey) <= 0)
	{
		if (Pctx) EVP_PKEY_CTX_free(Pctx);
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, EFBJwtPrivate::GetOpenSslErrorSummary(), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}
	EVP_PKEY_CTX_free(Pctx);

	// PKCS#8 private key PEM
	if (BIO* PrivBio = BIO_new(BIO_s_mem()))
	{
		if (PEM_write_bio_PKCS8PrivateKey(PrivBio, Pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1)
		{
			OutPrivateKeyPem = EFBJwtPrivate::ReadBioToFString(PrivBio);
		}
		BIO_free(PrivBio);
	}

	// SubjectPublicKeyInfo PEM
	if (BIO* PubBio = BIO_new(BIO_s_mem()))
	{
		if (PEM_write_bio_PUBKEY(PubBio, Pkey) == 1)
		{
			OutPublicKeyPem = EFBJwtPrivate::ReadBioToFString(PubBio);
		}
		BIO_free(PubBio);
	}

	// Extract JWK modulus n and exponent e
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
	{
		BIGNUM* N = nullptr;
		BIGNUM* E = nullptr;
		if (EVP_PKEY_get_bn_param(Pkey, OSSL_PKEY_PARAM_RSA_N, &N) == 1
			&& EVP_PKEY_get_bn_param(Pkey, OSSL_PKEY_PARAM_RSA_E, &E) == 1
			&& N && E)
		{
			TArray<uint8> ModBytes;
			ModBytes.SetNumUninitialized(BN_num_bytes(N));
			BN_bn2bin(N, ModBytes.GetData());
			OutJwkModulusBase64Url = EFBJwtDecode::Base64UrlEncode(ModBytes.GetData(), ModBytes.Num());

			TArray<uint8> ExpBytes;
			ExpBytes.SetNumUninitialized(BN_num_bytes(E));
			BN_bn2bin(E, ExpBytes.GetData());
			OutJwkExponentBase64Url = EFBJwtDecode::Base64UrlEncode(ExpBytes.GetData(), ExpBytes.Num());
		}
		BN_free(N);
		BN_free(E);
	}
#else
	if (const RSA* Rsa = EVP_PKEY_get0_RSA(Pkey))
	{
		const BIGNUM* N = nullptr;
		const BIGNUM* E = nullptr;
		RSA_get0_key(Rsa, &N, &E, nullptr);
		if (N && E)
		{
			TArray<uint8> ModBytes;
			ModBytes.SetNumUninitialized(BN_num_bytes(N));
			BN_bn2bin(N, ModBytes.GetData());
			OutJwkModulusBase64Url = EFBJwtDecode::Base64UrlEncode(ModBytes.GetData(), ModBytes.Num());

			TArray<uint8> ExpBytes;
			ExpBytes.SetNumUninitialized(BN_num_bytes(E));
			BN_bn2bin(E, ExpBytes.GetData());
			OutJwkExponentBase64Url = EFBJwtDecode::Base64UrlEncode(ExpBytes.GetData(), ExpBytes.Num());
		}
	}
#endif

	// Self-signed X.509 certificate PEM
	if (X509* Cert = X509_new())
	{
		const bool bSigned =
			X509_set_version(Cert, 2) == 1
			&& ASN1_INTEGER_set(X509_get_serialNumber(Cert), 1) == 1
			&& X509_gmtime_adj(X509_get_notBefore(Cert), -60) != nullptr
			&& X509_gmtime_adj(X509_get_notAfter(Cert), 86400) != nullptr
			&& X509_set_pubkey(Cert, Pkey) == 1
			&& X509_NAME_add_entry_by_txt(X509_get_subject_name(Cert), "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("efb-test-key"), -1, -1, 0) == 1
			&& X509_set_issuer_name(Cert, X509_get_subject_name(Cert)) == 1
			&& X509_sign(Cert, Pkey, EVP_sha256()) > 0;

		if (bSigned)
		{
			if (BIO* CertBio = BIO_new(BIO_s_mem()))
			{
				if (PEM_write_bio_X509(CertBio, Cert) == 1)
				{
					OutSelfSignedCertPem = EFBJwtPrivate::ReadBioToFString(CertBio);
				}
				BIO_free(CertBio);
			}
		}
		X509_free(Cert);
	}

	EVP_PKEY_free(Pkey);
	ERR_clear_error();

	if (OutPrivateKeyPem.IsEmpty() || OutPublicKeyPem.IsEmpty() || OutSelfSignedCertPem.IsEmpty()
		|| OutJwkModulusBase64Url.IsEmpty() || OutJwkExponentBase64Url.IsEmpty())
	{
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::Internal, TEXT("Failed to serialize generated RSA-2048 keypair."), false, 0, TEXT("INTERNAL"), FString(), true);
		return false;
	}

	OutError = FEFBError::Ok(EEFBService::Admin, true);
	return true;
#else
	OutError = FEFBError::NotAvailable(EEFBService::Admin, TEXT("ExtendedFirebaseAdmin is compiled out of this target."), true);
	return false;
#endif
}
