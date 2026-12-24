// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Http/EFHttpTypes.h"

/** Per-call retry safety classification matching the table in §11.3. */
enum class EEFBRetryKind : uint8
{
	/** Reads, queries, lists, lookups, token refreshes, App Check/Installations exchanges. */
	SafeRead,
	/** Writes safe to repeat after send (Firestore set/update/delete, RTDB PUT/PATCH/DELETE/push, Storage fixed upload, topic subscribe/unsubscribe). */
	IdempotentWrite,
	/** Writes that MUST NOT repeat after send (Firestore increment, accounts:signUp, sendOobCode, FCM send, non-idempotent callables). */
	NonIdempotentWrite,
	/** Quota-sensitive calls capped at 1 retry on 429/RESOURCE_EXHAUSTED (§11.3). */
	QuotaSensitive
};

namespace EFBRetryPolicy
{
	/** Configures FEFHttpRequest retry fields according to Kind and MaxRetries (§11.3). */
	EXTENDEDFIREBASEREST_API void ApplyToHttpRequest(FEFHttpRequest& Request, EEFBRetryKind Kind, int32 ConfiguredMaxRetries);

	/** True when a 200 OK body looks like a proxy/captive-portal page instead of expected JSON (§7.4, §11.2). */
	EXTENDEDFIREBASEREST_API bool LooksLikeCaptivePortalOrNonJson(const FString& Body, const FString& ContentType);

	/** True when a failure counts toward the per-service circuit breaker (network error, timeout, 429, 5xx, §11.10). */
	EXTENDEDFIREBASEREST_API bool CountsForCircuitBreaker(EEFHttpResult HttpResult, int32 StatusCode);
}
