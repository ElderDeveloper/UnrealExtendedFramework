// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Crypto/EFBSignedUrl.h"

#include "Crypto/EFBJwt.h"
#include "EFBChecks.h"

namespace FEFBSignedUrlPrivate
{
	FString Rfc3986Encode(const FString& Input, bool bEncodeSlash = true)
	{
		static const TCHAR Hex[] = TEXT("0123456789ABCDEF");
		const FTCHARToUTF8 Utf8(*Input);
		const uint8* Bytes = reinterpret_cast<const uint8*>(Utf8.Get());
		const int32 Len = Utf8.Length();

		FString Out;
		Out.Reserve(Len * 2);
		for (int32 i = 0; i < Len; ++i)
		{
			const uint8 C = Bytes[i];
			const bool bUnreserved =
				(C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9')
				|| C == '-' || C == '_' || C == '.' || C == '~'
				|| (!bEncodeSlash && C == '/');
			if (bUnreserved)
			{
				Out.AppendChar(static_cast<TCHAR>(C));
			}
			else
			{
				Out.AppendChar(TEXT('%'));
				Out.AppendChar(Hex[(C >> 4) & 0xF]);
				Out.AppendChar(Hex[C & 0xF]);
			}
		}
		return Out;
	}

	FString BytesToLowerHex(const TArray<uint8>& Bytes)
	{
		static const TCHAR Hex[] = TEXT("0123456789abcdef");
		FString Out;
		Out.Reserve(Bytes.Num() * 2);
		for (uint8 B : Bytes)
		{
			Out.AppendChar(Hex[(B >> 4) & 0xF]);
			Out.AppendChar(Hex[B & 0xF]);
		}
		return Out;
	}

	/** Trims leading/trailing whitespace and collapses internal runs of space/tab into a single space per GCS V4 spec. */
	FString NormalizeHeaderValue(const FString& Value)
	{
		const FString Trimmed = Value.TrimStartAndEnd();
		FString Out;
		Out.Reserve(Trimmed.Len());
		bool bInWhitespace = false;
		for (TCHAR Ch : Trimmed)
		{
			if (Ch == TEXT(' ') || Ch == TEXT('\t'))
			{
				if (!bInWhitespace)
				{
					Out.AppendChar(TEXT(' '));
					bInWhitespace = true;
				}
			}
			else
			{
				Out.AppendChar(Ch);
				bInWhitespace = false;
			}
		}
		return Out;
	}
}

bool FEFBSignedUrl::BuildParts(
	const FString& Bucket,
	const FString& ObjectName,
	const FString& ClientEmail,
	const FEFBSignedUrlOptions& Options,
	FEFBSignedUrlParts& OutParts,
	FEFBError& OutError)
{
	OutParts = FEFBSignedUrlParts();

	if (Bucket.IsEmpty() || ObjectName.IsEmpty() || ClientEmail.IsEmpty())
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Bucket, object name and service account email are required for signed URLs."), true);
		return false;
	}

	const FEFBError ObjErr = EFBChecks::ValidateStorageObjectName(ObjectName);
	if (!ObjErr.IsOk())
	{
		OutError = ObjErr;
		OutError.Result.Source = EFBResultSources::FirebaseAdmin;
		return false;
	}

	if (Options.ExpirationSeconds <= 0 || Options.ExpirationSeconds > MaxExpirationSeconds)
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Signed URL expiration must be between 1 second and 7 days (604800s)."), true);
		return false;
	}

	const FString Method = Options.Method.TrimStartAndEnd().ToUpper();
	if (Method.IsEmpty())
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Signed URL HTTP method is empty."), true);
		return false;
	}

	const FDateTime Utc = (Options.TimestampUtc.GetTicks() > 0) ? Options.TimestampUtc : FDateTime::UtcNow();
	const FString DateStamp = FString::Printf(TEXT("%04d%02d%02d"), Utc.GetYear(), Utc.GetMonth(), Utc.GetDay());
	const FString RequestTimestamp = FString::Printf(TEXT("%04d%02d%02dT%02d%02d%02dZ"),
		Utc.GetYear(), Utc.GetMonth(), Utc.GetDay(), Utc.GetHour(), Utc.GetMinute(), Utc.GetSecond());

	const FString CredentialScope = FString::Printf(TEXT("%s/auto/storage/goog4_request"), *DateStamp);
	const FString Credential = FString::Printf(TEXT("%s/%s"), *ClientEmail, *CredentialScope);

	const FString Host = TEXT("storage.googleapis.com");
	FString CleanObject = ObjectName;
	while (CleanObject.StartsWith(TEXT("/")))
	{
		CleanObject.RightChopInline(1);
	}
	const FString CanonicalUri = FString::Printf(TEXT("/%s/%s"),
		*FEFBSignedUrlPrivate::Rfc3986Encode(Bucket, true),
		*FEFBSignedUrlPrivate::Rfc3986Encode(CleanObject, false));

	// Canonical headers (sorted ASCII lowercase keys, collapsed whitespace values)
	TMap<FString, FString> HeaderMap;
	HeaderMap.Add(TEXT("host"), Host);
	if (!Options.ContentType.IsEmpty())
	{
		HeaderMap.Add(TEXT("content-type"), FEFBSignedUrlPrivate::NormalizeHeaderValue(Options.ContentType));
	}
	for (const TPair<FString, FString>& Pair : Options.ExtensionHeaders)
	{
		const FString Key = Pair.Key.TrimStartAndEnd().ToLower();
		if (Key.IsEmpty())
		{
			continue;
		}
		if (Key.Contains(TEXT("\r")) || Key.Contains(TEXT("\n")) || Pair.Value.Contains(TEXT("\r")) || Pair.Value.Contains(TEXT("\n")))
		{
			OutError = FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Signed URL extension headers must not contain CR or LF."), true);
			return false;
		}
		const FString NormalizedVal = FEFBSignedUrlPrivate::NormalizeHeaderValue(Pair.Value);
		if (Key == TEXT("host") && !NormalizedVal.Equals(Host, ESearchCase::IgnoreCase))
		{
			OutError = FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Signed URL extension headers cannot override 'host' to a different host."), true);
			return false;
		}
		HeaderMap.Add(Key, NormalizedVal);
	}

	TArray<FString> SortedHeaderKeys;
	HeaderMap.GetKeys(SortedHeaderKeys);
	SortedHeaderKeys.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });

	FString CanonicalHeaders;
	for (const FString& Key : SortedHeaderKeys)
	{
		CanonicalHeaders += FString::Printf(TEXT("%s:%s\n"), *Key, *HeaderMap[Key]);
	}
	const FString SignedHeaders = FString::Join(SortedHeaderKeys, TEXT(";"));

	// Canonical query parameters (sorted by RFC 3986 encoded key)
	TArray<TPair<FString, FString>> QueryPairs;
	QueryPairs.Add({ TEXT("X-Goog-Algorithm"), TEXT("GOOG4-RSA-SHA256") });
	QueryPairs.Add({ TEXT("X-Goog-Credential"), Credential });
	QueryPairs.Add({ TEXT("X-Goog-Date"), RequestTimestamp });
	QueryPairs.Add({ TEXT("X-Goog-Expires"), LexToString(Options.ExpirationSeconds) });
	QueryPairs.Add({ TEXT("X-Goog-SignedHeaders"), SignedHeaders });
	for (const TPair<FString, FString>& Pair : Options.QueryParameters)
	{
		QueryPairs.Add({ Pair.Key, Pair.Value });
	}

	TArray<TPair<FString, FString>> EncodedQueryPairs;
	EncodedQueryPairs.Reserve(QueryPairs.Num());
	for (const TPair<FString, FString>& Pair : QueryPairs)
	{
		EncodedQueryPairs.Add({
			FEFBSignedUrlPrivate::Rfc3986Encode(Pair.Key, true),
			FEFBSignedUrlPrivate::Rfc3986Encode(Pair.Value, true)
		});
	}
	EncodedQueryPairs.Sort([](const TPair<FString, FString>& A, const TPair<FString, FString>& B)
	{
		const int32 KeyCmp = A.Key.Compare(B.Key, ESearchCase::CaseSensitive);
		return KeyCmp != 0 ? (KeyCmp < 0) : (A.Value.Compare(B.Value, ESearchCase::CaseSensitive) < 0);
	});

	FString CanonicalQuery;
	for (int32 i = 0; i < EncodedQueryPairs.Num(); ++i)
	{
		if (i > 0) CanonicalQuery += TEXT("&");
		CanonicalQuery += EncodedQueryPairs[i].Key;
		CanonicalQuery += TEXT("=");
		CanonicalQuery += EncodedQueryPairs[i].Value;
	}

	// Canonical request: honor x-goog-content-sha256 when provided, otherwise UNSIGNED-PAYLOAD (GCS V4 spec)
	FString PayloadHash = TEXT("UNSIGNED-PAYLOAD");
	if (const FString* ExplicitHash = HeaderMap.Find(TEXT("x-goog-content-sha256")); ExplicitHash && !ExplicitHash->IsEmpty())
	{
		PayloadHash = *ExplicitHash;
	}
	const FString CanonicalRequest = FString::Printf(TEXT("%s\n%s\n%s\n%s\n%s\n%s"),
		*Method, *CanonicalUri, *CanonicalQuery, *CanonicalHeaders, *SignedHeaders, *PayloadHash);

	const FString CanonicalRequestHash = EFBJwt::Sha256Hex(CanonicalRequest);
	if (CanonicalRequestHash.IsEmpty())
	{
		OutError = FEFBError::NotAvailable(EEFBService::Storage, TEXT("SHA-256 unavailable (Admin crypto compiled out)."), true);
		return false;
	}

	OutParts.Host = Host;
	OutParts.CanonicalUri = CanonicalUri;
	OutParts.CanonicalQueryString = CanonicalQuery;
	OutParts.StringToSign = FString::Printf(TEXT("GOOG4-RSA-SHA256\n%s\n%s\n%s"),
		*RequestTimestamp, *CredentialScope, *CanonicalRequestHash);

	OutError = FEFBError::Ok(EEFBService::Storage, true);
	return true;
}

FString FEFBSignedUrl::FinalizeFromSignature(const FEFBSignedUrlParts& Parts, const TArray<uint8>& SignatureBytes)
{
	const FString HexSig = FEFBSignedUrlPrivate::BytesToLowerHex(SignatureBytes);
	return FString::Printf(TEXT("https://%s%s?%s&X-Goog-Signature=%s"),
		*Parts.Host, *Parts.CanonicalUri, *Parts.CanonicalQueryString, *HexSig);
}

bool FEFBSignedUrl::GenerateLocal(
	const FString& Bucket,
	const FString& ObjectName,
	const FString& ClientEmail,
	const FString& PrivateKeyPem,
	const FEFBSignedUrlOptions& Options,
	FString& OutSignedUrl,
	FEFBError& OutError)
{
	OutSignedUrl.Reset();
	FEFBSignedUrlParts Parts;
	if (!BuildParts(Bucket, ObjectName, ClientEmail, Options, Parts, OutError))
	{
		return false;
	}

	const FTCHARToUTF8 ToSignUtf8(*Parts.StringToSign);
	TArray<uint8> SignatureBytes;
	if (!EFBJwt::SignBytesRs256(reinterpret_cast<const uint8*>(ToSignUtf8.Get()), ToSignUtf8.Length(), PrivateKeyPem, SignatureBytes, OutError))
	{
		return false;
	}

	OutSignedUrl = FinalizeFromSignature(Parts, SignatureBytes);
	OutError = FEFBError::Ok(EEFBService::Storage, true);
	return true;
}
