// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBRetryPolicy.h"

void EFBRetryPolicy::ApplyToHttpRequest(FEFHttpRequest& Request, EEFBRetryKind Kind, int32 ConfiguredMaxRetries)
{
	const int32 ClampedRetries = FMath::Clamp(ConfiguredMaxRetries, 0, 10);
	Request.bLogFailuresAsWarnings = false; // FEFBRestClient handles sanitized error logging (§7).

	switch (Kind)
	{
	case EEFBRetryKind::SafeRead:
		Request.MaxRetries = ClampedRetries;
		Request.bRetryOnServerErrors = true;
		Request.bAllowRetryForNonIdempotentVerbs = true; // Safe reads like Firestore :runQuery use POST.
		break;

	case EEFBRetryKind::IdempotentWrite:
		Request.MaxRetries = ClampedRetries;
		Request.bRetryOnServerErrors = true;
		Request.bAllowRetryForNonIdempotentVerbs = true;
		break;

	case EEFBRetryKind::NonIdempotentWrite:
		// Never repeat after send (§11.3). Pre-send connection errors are retried selectively by FEFBRestClient.
		Request.MaxRetries = 0;
		Request.bRetryOnServerErrors = false;
		Request.bAllowRetryForNonIdempotentVerbs = false;
		break;

	case EEFBRetryKind::QuotaSensitive:
		Request.MaxRetries = FMath::Min(ClampedRetries, 1);
		Request.bRetryOnServerErrors = true;
		Request.bAllowRetryForNonIdempotentVerbs = true;
		break;
	}
}

bool EFBRetryPolicy::LooksLikeCaptivePortalOrNonJson(const FString& Body, const FString& ContentType)
{
	const FString Trimmed = Body.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return false;
	}

	if (ContentType.Contains(TEXT("text/html"), ESearchCase::IgnoreCase)
		|| Trimmed.StartsWith(TEXT("<!DOCTYPE"), ESearchCase::IgnoreCase)
		|| Trimmed.StartsWith(TEXT("<html"), ESearchCase::IgnoreCase)
		|| Trimmed.StartsWith(TEXT("<head"), ESearchCase::IgnoreCase)
		|| Trimmed.StartsWith(TEXT("<body"), ESearchCase::IgnoreCase))
	{
		return true;
	}

	const TCHAR First = Trimmed[0];
	const TCHAR Last = Trimmed[Trimmed.Len() - 1];
	if (First == TEXT('{'))
	{
		return Last != TEXT('}');
	}
	if (First == TEXT('['))
	{
		return Last != TEXT(']');
	}
	if (First == TEXT('"'))
	{
		return Trimmed.Len() < 2 || Last != TEXT('"');
	}
	if (Trimmed == TEXT("true") || Trimmed == TEXT("false") || Trimmed == TEXT("null"))
	{
		return false;
	}
	if (First == TEXT('-') || FChar::IsDigit(First))
	{
		double Parsed = 0.0;
		return !LexTryParseString(Parsed, *Trimmed) || !FMath::IsFinite(Parsed);
	}
	return true;
}

bool EFBRetryPolicy::CountsForCircuitBreaker(EEFHttpResult HttpResult, int32 StatusCode)
{
	if (HttpResult == EEFHttpResult::ConnectionError || HttpResult == EEFHttpResult::TimedOut)
	{
		return true;
	}
	return StatusCode == 429 || (StatusCode >= 500 && StatusCode <= 599);
}
