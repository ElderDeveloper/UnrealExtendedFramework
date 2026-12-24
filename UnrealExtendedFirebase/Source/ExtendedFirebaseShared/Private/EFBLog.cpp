// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBLog.h"

#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY(LogExtendedFirebase);
DEFINE_LOG_CATEGORY(LogExtendedFirebaseAdmin);

namespace EFBLogPrivate
{
#if EFB_ALLOW_DEV_FEATURES
	static TAutoConsoleVariable<int32> CVarFirebaseTrace(
		TEXT("Extended.Firebase.Trace"),
		0,
		TEXT("Log one sanitized line per Firebase request: service, method, path template, status, duration and retries."),
		ECVF_Default);
#endif

	bool LooksLikeSensitiveSegment(const FString& Segment)
	{
		if (Segment.Len() >= 20)
		{
			return true;
		}
		if (Segment.Contains(TEXT("@")) || Segment.Contains(TEXT(":")))
		{
			return true;
		}
		int32 DigitCount = 0;
		for (const TCHAR Ch : Segment)
		{
			if (FChar::IsDigit(Ch))
			{
				++DigitCount;
			}
		}
		return Segment.Len() >= 10 && DigitCount >= 4;
	}
}

bool EFBLog::IsDevFeaturesAllowed()
{
#if EFB_ALLOW_DEV_FEATURES
	return true;
#else
	return false;
#endif
}

bool EFBLog::IsTraceEnabled()
{
#if EFB_ALLOW_DEV_FEATURES
	return EFBLogPrivate::CVarFirebaseTrace.GetValueOnAnyThread() != 0;
#else
	return false;
#endif
}

bool EFBLog::IsNativeSdkCompiledIn()
{
#if WITH_EXTENDEDFIREBASE_SDK
	return true;
#else
	return false;
#endif
}

int32 EFBLog::GetCompiledSdkVersion()
{
#if defined(EFB_SDK_VERSION)
	return EFB_SDK_VERSION;
#else
	return 0;
#endif
}

bool EFBLog::IsDefaultBackendNative()
{
#if defined(EFB_DEFAULT_BACKEND_NATIVE) && EFB_DEFAULT_BACKEND_NATIVE
	return true;
#else
	return false;
#endif
}

void EFBLog::TraceRequest(const TCHAR* Service, const TCHAR* Method, const FString& PathTemplate, int32 HttpStatus, float DurationSeconds, int32 Retries)
{
#if EFB_ALLOW_DEV_FEATURES
	if (!IsTraceEnabled())
	{
		return;
	}
	UE_LOG(LogExtendedFirebase, Log, TEXT("[Trace] service=%s method=%s path=%s status=%d duration=%.3fs retries=%d"),
		Service ? Service : TEXT("Firebase"),
		Method ? Method : TEXT("GET"),
		*MakePathTemplate(PathTemplate),
		HttpStatus,
		DurationSeconds,
		Retries);
#else
	(void)Service;
	(void)Method;
	(void)PathTemplate;
	(void)HttpStatus;
	(void)DurationSeconds;
	(void)Retries;
#endif
}

namespace EFBLogPrivate
{
	bool IsEmailLocalChar(TCHAR Ch)
	{
		return FChar::IsAlnum(Ch) || Ch == TEXT('.') || Ch == TEXT('_') || Ch == TEXT('%') || Ch == TEXT('+') || Ch == TEXT('-');
	}

	bool IsEmailDomainChar(TCHAR Ch)
	{
		return FChar::IsAlnum(Ch) || Ch == TEXT('.') || Ch == TEXT('-');
	}

	bool IsBase64UrlChar(TCHAR Ch)
	{
		return FChar::IsAlnum(Ch) || Ch == TEXT('-') || Ch == TEXT('_') || Ch == TEXT('=');
	}

	bool IsKnownRpcVerbSuffix(const FString& Verb)
	{
		static const TCHAR* const Verbs[] = {
			TEXT(":commit"), TEXT(":runQuery"), TEXT(":runAggregationQuery"), TEXT(":batchGet"), TEXT(":batchWrite"),
			TEXT(":beginTransaction"), TEXT(":rollback"), TEXT(":send"), TEXT(":generate"), TEXT(":fetch"),
			TEXT(":exchangeDebugToken"), TEXT(":exchangeCustomToken"), TEXT(":verifyAppCheckToken"),
			TEXT(":signJwt"), TEXT(":signBlob"), TEXT(":generateIdToken"), TEXT(":listVersions"),
			TEXT(":lookup"), TEXT(":update"), TEXT(":delete"), TEXT(":signUp"), TEXT(":signInWithPassword"),
			TEXT(":signInWithCustomToken"), TEXT(":signInWithIdp"), TEXT(":sendOobCode"), TEXT(":batchDelete"),
			TEXT(":batchGet"), TEXT(":query"), TEXT(":createAuthUri"), TEXT(":createOobCode")
		};
		for (const TCHAR* Known : Verbs)
		{
			if (Verb.Equals(Known, ESearchCase::CaseSensitive))
			{
				return true;
			}
		}
		return false;
	}
}

FString EFBLog::SanitizeForLog(const FString& Text)
{
	FString Out = Text;

	// Strip query strings and fragments on embedded URLs so key=, auth=, token=, ac= never appear.
	int32 SearchStart = 0;
	while (true)
	{
		int32 HttpPos = Out.Find(TEXT("http://"), ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchStart);
		int32 HttpsPos = Out.Find(TEXT("https://"), ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchStart);
		int32 Pos = INDEX_NONE;
		if (HttpPos != INDEX_NONE && HttpsPos != INDEX_NONE)
		{
			Pos = FMath::Min(HttpPos, HttpsPos);
		}
		else
		{
			Pos = HttpPos != INDEX_NONE ? HttpPos : HttpsPos;
		}
		if (Pos == INDEX_NONE)
		{
			break;
		}

		int32 EndPos = Pos;
		while (EndPos < Out.Len()
			&& !FChar::IsWhitespace(Out[EndPos])
			&& Out[EndPos] != TEXT('"') && Out[EndPos] != TEXT('\'')
			&& Out[EndPos] != TEXT(')') && Out[EndPos] != TEXT(']')
			&& Out[EndPos] != TEXT('>') && Out[EndPos] != TEXT(',')
			&& Out[EndPos] != TEXT(';'))
		{
			++EndPos;
		}

		FString UrlPart = Out.Mid(Pos, EndPos - Pos);
		int32 CutIdx = INDEX_NONE;
		int32 QueryIdx = INDEX_NONE;
		if (UrlPart.FindChar(TEXT('?'), QueryIdx))
		{
			CutIdx = QueryIdx;
		}
		int32 FragIdx = INDEX_NONE;
		if (UrlPart.FindChar(TEXT('#'), FragIdx))
		{
			CutIdx = (CutIdx == INDEX_NONE) ? FragIdx : FMath::Min(CutIdx, FragIdx);
		}
		if (CutIdx != INDEX_NONE)
		{
			UrlPart.LeftInline(CutIdx);
		}
		Out = Out.Left(Pos) + UrlPart + Out.Mid(EndPos);
		SearchStart = Pos + UrlPart.Len();
	}

	// Redact PEM private key blocks.
	const int32 PemStart = Out.Find(TEXT("-----BEGIN"));
	if (PemStart != INDEX_NONE)
	{
		Out = Out.Left(PemStart) + TEXT("[REDACTED_KEY]");
	}

	// Redact Bearer / Firebase / FIS_v2 tokens if echoed back in an error string.
	static const TCHAR* const AuthPrefixes[] = { TEXT("Bearer "), TEXT("Firebase "), TEXT("FIS_v2 ") };
	for (const TCHAR* Prefix : AuthPrefixes)
	{
		const int32 PrefixLen = FCString::Strlen(Prefix);
		int32 At = 0;
		while ((At = Out.Find(Prefix, ESearchCase::IgnoreCase, ESearchDir::FromStart, At)) != INDEX_NONE)
		{
			int32 TokEnd = At + PrefixLen;
			while (TokEnd < Out.Len() && !FChar::IsWhitespace(Out[TokEnd]) && Out[TokEnd] != TEXT('"') && Out[TokEnd] != TEXT(',') && Out[TokEnd] != TEXT(')'))
			{
				++TokEnd;
			}
			Out = Out.Left(At + PrefixLen) + TEXT("[REDACTED]") + Out.Mid(TokEnd);
			At += PrefixLen + 10;
		}
	}

	// Redact raw 3-part compact JWTs starting with "eyJ" (base64url("{")) even outside Authorization headers.
	{
		int32 At = 0;
		while ((At = Out.Find(TEXT("eyJ"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At)) != INDEX_NONE)
		{
			int32 Cur = At;
			int32 DotCount = 0;
			int32 FirstDot = INDEX_NONE;
			int32 SecondDot = INDEX_NONE;
			while (Cur < Out.Len() && (EFBLogPrivate::IsBase64UrlChar(Out[Cur]) || Out[Cur] == TEXT('.')))
			{
				if (Out[Cur] == TEXT('.'))
				{
					++DotCount;
					if (DotCount == 1) FirstDot = Cur;
					else if (DotCount == 2) SecondDot = Cur;
				}
				++Cur;
			}
			if (DotCount == 2 && FirstDot > At + 4 && SecondDot > FirstDot + 4)
			{
				Out = Out.Left(At) + TEXT("[REDACTED_JWT]") + Out.Mid(Cur);
				At += 14;
			}
			else
			{
				At = FMath::Max(At + 3, Cur);
			}
		}
	}

	// Redact JSON secret field values if echoed verbatim.
	static const TCHAR* const SecretJsonKeys[] = {
		TEXT("\"idToken\""), TEXT("\"refreshToken\""), TEXT("\"access_token\""),
		TEXT("\"password\""), TEXT("\"private_key\""), TEXT("\"api_secret\""),
		TEXT("\"token\""), TEXT("\"id_token\"")
	};
	for (const TCHAR* Key : SecretJsonKeys)
	{
		const int32 KeyLen = FCString::Strlen(Key);
		int32 At = 0;
		while ((At = Out.Find(Key, ESearchCase::IgnoreCase, ESearchDir::FromStart, At)) != INDEX_NONE)
		{
			int32 Cur = At + KeyLen;
			while (Cur < Out.Len() && (FChar::IsWhitespace(Out[Cur]) || Out[Cur] == TEXT(':')))
			{
				++Cur;
			}
			if (Cur < Out.Len() && Out[Cur] == TEXT('"'))
			{
				int32 ValEnd = Cur + 1;
				while (ValEnd < Out.Len() && Out[ValEnd] != TEXT('"'))
				{
					if (Out[ValEnd] == TEXT('\\') && ValEnd + 1 < Out.Len())
					{
						++ValEnd;
					}
					++ValEnd;
				}
				if (ValEnd < Out.Len())
				{
					Out = Out.Left(Cur + 1) + TEXT("[REDACTED]") + Out.Mid(ValEnd);
					At = Cur + 12;
					continue;
				}
			}
			At += KeyLen;
		}
	}

	// Redact email addresses (local@domain.tld) so user emails never leak into logs (§6.4, §14 item 7).
	{
		int32 At = 0;
		while ((At = Out.Find(TEXT("@"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At)) != INDEX_NONE)
		{
			int32 LocalStart = At;
			while (LocalStart > 0 && EFBLogPrivate::IsEmailLocalChar(Out[LocalStart - 1]))
			{
				--LocalStart;
			}
			int32 DomainEnd = At + 1;
			bool bHasDotInDomain = false;
			while (DomainEnd < Out.Len() && EFBLogPrivate::IsEmailDomainChar(Out[DomainEnd]))
			{
				if (Out[DomainEnd] == TEXT('.'))
				{
					bHasDotInDomain = true;
				}
				++DomainEnd;
			}
			while (DomainEnd > At + 1 && Out[DomainEnd - 1] == TEXT('.'))
			{
				--DomainEnd;
			}
			const int32 LocalLen = At - LocalStart;
			const int32 DomainLen = DomainEnd - (At + 1);
			if (LocalLen >= 1 && DomainLen >= 3 && bHasDotInDomain)
			{
				Out = Out.Left(LocalStart) + TEXT("[REDACTED_EMAIL]") + Out.Mid(DomainEnd);
				At = LocalStart + 16;
			}
			else
			{
				++At;
			}
		}
	}

	return Out;
}

FString EFBLog::MakePathTemplate(const FString& UrlOrPath)
{
	FString Work = UrlOrPath;
	int32 QueryIdx = INDEX_NONE;
	if (Work.FindChar(TEXT('?'), QueryIdx))
	{
		Work.LeftInline(QueryIdx);
	}
	int32 FragIdx = INDEX_NONE;
	if (Work.FindChar(TEXT('#'), FragIdx))
	{
		Work.LeftInline(FragIdx);
	}

	FString Prefix;
	bool bIsRtdbHost = false;
	const int32 SchemeIdx = Work.Find(TEXT("://"));
	if (SchemeIdx != INDEX_NONE)
	{
		const int32 PathStart = Work.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, SchemeIdx + 3);
		if (PathStart == INDEX_NONE)
		{
			return Work;
		}
		Prefix = Work.Left(PathStart);
		bIsRtdbHost = Prefix.Contains(TEXT(".firebaseio.com"), ESearchCase::IgnoreCase)
			|| Prefix.Contains(TEXT(".firebasedatabase.app"), ESearchCase::IgnoreCase)
			|| Work.EndsWith(TEXT(".json"), ESearchCase::IgnoreCase);
		Work.RightChopInline(PathStart);
	}
	else if (Work.EndsWith(TEXT(".json"), ESearchCase::IgnoreCase))
	{
		bIsRtdbHost = true;
	}

	TArray<FString> Segments;
	Work.ParseIntoArray(Segments, TEXT("/"), false);

	auto RedactSegmentKeepingRpcVerb = [](const FString& Seg) -> FString
	{
		int32 LastColon = INDEX_NONE;
		if (Seg.FindLastChar(TEXT(':'), LastColon) && LastColon > 0)
		{
			const FString Suffix = Seg.Mid(LastColon);
			if (EFBLogPrivate::IsKnownRpcVerbSuffix(Suffix))
			{
				return FString(TEXT("{id}")) + Suffix;
			}
		}
		if (Seg.EndsWith(TEXT(".json"), ESearchCase::IgnoreCase))
		{
			return TEXT("{id}.json");
		}
		return TEXT("{id}");
	};

	static const TCHAR* const ResourceContainers[] = {
		TEXT("projects"), TEXT("databases"), TEXT("registrations"),
		TEXT("installations"), TEXT("apps"), TEXT("accounts"), TEXT("o"), TEXT("b"),
		TEXT("users"), TEXT("entries"), TEXT("items"), TEXT("serviceAccounts"), TEXT("topicSubscriptions")
	};

	bool bRedactNext = false;
	bool bInFirestoreDocuments = false;
	int32 FirestoreDepthAfterDocs = 0;
	int32 RtdbDepth = 0;

	for (int32 Index = 0; Index < Segments.Num(); ++Index)
	{
		FString& Seg = Segments[Index];
		if (Seg.IsEmpty())
		{
			continue;
		}

		// Realtime Database paths: keep only the root collection name (if short & non-sensitive), redact deeper user/doc segments.
		if (bIsRtdbHost)
		{
			++RtdbDepth;
			if (RtdbDepth > 1 || EFBLogPrivate::LooksLikeSensitiveSegment(Seg) || Seg.EndsWith(TEXT(".json"), ESearchCase::IgnoreCase))
			{
				if (RtdbDepth == 1 && Seg.Equals(TEXT(".json"), ESearchCase::IgnoreCase))
				{
					continue;
				}
				Seg = RedactSegmentKeepingRpcVerb(Seg);
			}
			continue;
		}

		// Firestore paths after /documents/: odd depth = collection name, even depth = document ID (always redacted).
		if (bInFirestoreDocuments)
		{
			++FirestoreDepthAfterDocs;
			if ((FirestoreDepthAfterDocs % 2) == 0 || EFBLogPrivate::LooksLikeSensitiveSegment(Seg))
			{
				Seg = RedactSegmentKeepingRpcVerb(Seg);
			}
			continue;
		}

		if (bRedactNext)
		{
			Seg = RedactSegmentKeepingRpcVerb(Seg);
			bRedactNext = false;
			continue;
		}

		if (Seg.Equals(TEXT("documents"), ESearchCase::CaseSensitive) || Seg.StartsWith(TEXT("documents:"), ESearchCase::CaseSensitive))
		{
			bInFirestoreDocuments = true;
			FirestoreDepthAfterDocs = 0;
			continue;
		}

		bool bIsContainer = false;
		for (const TCHAR* Container : ResourceContainers)
		{
			if (Seg.Equals(Container, ESearchCase::CaseSensitive))
			{
				bIsContainer = true;
				break;
			}
		}

		if (bIsContainer)
		{
			bRedactNext = true;
		}
		else if (EFBLogPrivate::LooksLikeSensitiveSegment(Seg))
		{
			Seg = RedactSegmentKeepingRpcVerb(Seg);
		}
	}

	return Prefix + FString::Join(Segments, TEXT("/"));
}
