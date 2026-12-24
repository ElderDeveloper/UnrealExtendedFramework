// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBJwtDecode.h"

#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace EFBJwtDecodePrivate
{
	bool IsReservedClaim(const FString& Name)
	{
		static const TCHAR* const Reserved[] = {
			TEXT("acr"), TEXT("amr"), TEXT("at_hash"), TEXT("aud"), TEXT("auth_time"),
			TEXT("azp"), TEXT("cnf"), TEXT("c_hash"), TEXT("exp"), TEXT("iat"),
			TEXT("iss"), TEXT("jti"), TEXT("nbf"), TEXT("nonce"), TEXT("sub"),
			TEXT("firebase"), TEXT("user_id"), TEXT("email"), TEXT("email_verified"),
			TEXT("name"), TEXT("picture"), TEXT("phone_number")
		};
		for (const TCHAR* Item : Reserved)
		{
			if (Name.Equals(Item, ESearchCase::CaseSensitive))
			{
				return true;
			}
		}
		return false;
	}
}

FString EFBJwtDecode::Base64UrlEncode(const uint8* Bytes, int32 NumBytes)
{
	if (!Bytes || NumBytes <= 0)
	{
		return FString();
	}
	FString Base64 = FBase64::Encode(Bytes, static_cast<uint32>(NumBytes));
	Base64.ReplaceInline(TEXT("+"), TEXT("-"));
	Base64.ReplaceInline(TEXT("/"), TEXT("_"));
	while (Base64.EndsWith(TEXT("=")))
	{
		Base64.LeftChopInline(1);
	}
	return Base64;
}

FString EFBJwtDecode::Base64UrlEncodeString(const FString& Utf8Text)
{
	const FTCHARToUTF8 Utf8(*Utf8Text);
	return Base64UrlEncode(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
}

bool EFBJwtDecode::Base64UrlDecode(const FString& Base64Url, TArray<uint8>& OutBytes)
{
	OutBytes.Reset();
	if (Base64Url.IsEmpty())
	{
		return true;
	}

	FString Standard = Base64Url;
	Standard.ReplaceInline(TEXT("-"), TEXT("+"));
	Standard.ReplaceInline(TEXT("_"), TEXT("/"));
	const int32 Rem = Standard.Len() % 4;
	if (Rem == 1)
	{
		return false;
	}
	if (Rem == 2)
	{
		Standard += TEXT("==");
	}
	else if (Rem == 3)
	{
		Standard += TEXT("=");
	}

	return FBase64::Decode(Standard, OutBytes);
}

bool EFBJwtDecode::Base64UrlDecodeToString(const FString& Base64Url, FString& OutUtf8Text)
{
	TArray<uint8> Bytes;
	if (!Base64UrlDecode(Base64Url, Bytes))
	{
		return false;
	}
	if (Bytes.IsEmpty())
	{
		OutUtf8Text.Reset();
		return true;
	}
	const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
	OutUtf8Text = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
	return true;
}

bool EFBJwtDecode::DecodeUnverified(const FString& CompactJwt, FEFBDecodedJwt& OutDecoded)
{
	OutDecoded = FEFBDecodedJwt();

	int32 FirstDot = INDEX_NONE;
	int32 SecondDot = INDEX_NONE;
	if (!CompactJwt.FindChar(TEXT('.'), FirstDot) || FirstDot <= 0)
	{
		return false;
	}
	SecondDot = CompactJwt.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromStart, FirstDot + 1);
	if (SecondDot == INDEX_NONE || SecondDot <= FirstDot + 1)
	{
		return false;
	}
	// Reject tokens with more than 3 dot-separated segments.
	// Guard SecondDot + 1 < Len() because FString::Find clamps StartPosition to Len() - 1,
	// which would otherwise re-match the trailing dot of an unsigned ('alg: none') JWT ("hdr.pay.").
	if (SecondDot + 1 < CompactJwt.Len()
		&& CompactJwt.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromStart, SecondDot + 1) != INDEX_NONE)
	{
		return false;
	}

	const FString HeaderPart = CompactJwt.Left(FirstDot);
	const FString PayloadPart = CompactJwt.Mid(FirstDot + 1, SecondDot - FirstDot - 1);
	const FString SignaturePart = CompactJwt.Mid(SecondDot + 1);

	if (!Base64UrlDecodeToString(HeaderPart, OutDecoded.HeaderJson)
		|| !Base64UrlDecodeToString(PayloadPart, OutDecoded.PayloadJson))
	{
		return false;
	}

	if (!SignaturePart.IsEmpty() && !Base64UrlDecode(SignaturePart, OutDecoded.SignatureBytes))
	{
		return false;
	}

	TSharedPtr<FJsonObject> HeaderObj;
	TSharedPtr<FJsonObject> PayloadObj;
	{
		const TSharedRef<TJsonReader<>> HReader = TJsonReaderFactory<>::Create(OutDecoded.HeaderJson);
		if (!FJsonSerializer::Deserialize(HReader, HeaderObj) || !HeaderObj.IsValid())
		{
			return false;
		}
		const TSharedRef<TJsonReader<>> PReader = TJsonReaderFactory<>::Create(OutDecoded.PayloadJson);
		if (!FJsonSerializer::Deserialize(PReader, PayloadObj) || !PayloadObj.IsValid())
		{
			return false;
		}
	}

	OutDecoded.SigningInput = CompactJwt.Left(SecondDot);
	HeaderObj->TryGetStringField(TEXT("alg"), OutDecoded.Algorithm);
	HeaderObj->TryGetStringField(TEXT("kid"), OutDecoded.KeyId);
	HeaderObj->TryGetStringField(TEXT("typ"), OutDecoded.Type);

	PayloadObj->TryGetStringField(TEXT("iss"), OutDecoded.Issuer);
	PayloadObj->TryGetStringField(TEXT("sub"), OutDecoded.Subject);
	PayloadObj->TryGetStringField(TEXT("email"), OutDecoded.Email);
	PayloadObj->TryGetBoolField(TEXT("email_verified"), OutDecoded.bEmailVerified);

	double Num = 0.0;
	if (PayloadObj->TryGetNumberField(TEXT("iat"), Num)) OutDecoded.IssuedAt = static_cast<int64>(Num);
	if (PayloadObj->TryGetNumberField(TEXT("exp"), Num)) OutDecoded.ExpiresAt = static_cast<int64>(Num);
	if (PayloadObj->TryGetNumberField(TEXT("auth_time"), Num)) OutDecoded.AuthTime = static_cast<int64>(Num);

	if (const TSharedPtr<FJsonValue> AudVal = PayloadObj->TryGetField(TEXT("aud")))
	{
		FString SingleAud;
		if (AudVal->TryGetString(SingleAud))
		{
			OutDecoded.Audiences.Add(SingleAud);
		}
		else if (AudVal->Type == EJson::Array)
		{
			for (const TSharedPtr<FJsonValue>& Elem : AudVal->AsArray())
			{
				FString AudStr;
				if (Elem.IsValid() && Elem->TryGetString(AudStr))
				{
					OutDecoded.Audiences.Add(AudStr);
				}
			}
		}
	}

	const TSharedPtr<FJsonObject>* FirebaseObj = nullptr;
	if (PayloadObj->TryGetObjectField(TEXT("firebase"), FirebaseObj) && FirebaseObj && FirebaseObj->IsValid())
	{
		(*FirebaseObj)->TryGetStringField(TEXT("sign_in_provider"), OutDecoded.SignInProvider);
	}

	const TSharedRef<FJsonObject> CustomClaims = MakeShared<FJsonObject>();
	bool bHasCustom = false;
	for (const auto& Pair : PayloadObj->Values)
	{
		const FString Key(Pair.Key);
		if (!EFBJwtDecodePrivate::IsReservedClaim(Key))
		{
			CustomClaims->SetField(Key, Pair.Value);
			bHasCustom = true;
		}
	}
	if (bHasCustom)
	{
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutDecoded.CustomClaimsJson);
		FJsonSerializer::Serialize(CustomClaims, Writer);
	}

	OutDecoded.bValid = true;
	return true;
}
