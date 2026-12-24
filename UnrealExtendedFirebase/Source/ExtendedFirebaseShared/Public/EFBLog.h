// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

EXTENDEDFIREBASESHARED_API DECLARE_LOG_CATEGORY_EXTERN(LogExtendedFirebase, Log, All);
EXTENDEDFIREBASESHARED_API DECLARE_LOG_CATEGORY_EXTERN(LogExtendedFirebaseAdmin, Log, All);

namespace EFBLog
{
	/** True in Debug, DebugGame and Development builds; false in Test and Shipping (§10.5, D14). */
	EXTENDEDFIREBASESHARED_API bool IsDevFeaturesAllowed();

	/** True when Extended.Firebase.Trace is enabled in a build with development features (§6.4). */
	EXTENDEDFIREBASESHARED_API bool IsTraceEnabled();

	/** True when the optional Firebase C++ SDK was linked into this build (runtime check without leaking macros). */
	EXTENDEDFIREBASESHARED_API bool IsNativeSdkCompiledIn();

	/** Numeric SDK version compiled in (major*10000 + minor*100 + patch), or 0 when no SDK. */
	EXTENDEDFIREBASESHARED_API int32 GetCompiledSdkVersion();

	/** True when the target's compiled default back end is Native. */
	EXTENDEDFIREBASESHARED_API bool IsDefaultBackendNative();

	/** Logs one sanitized trace line when Extended.Firebase.Trace is active (§6.4). */
	EXTENDEDFIREBASESHARED_API void TraceRequest(const TCHAR* Service, const TCHAR* Method, const FString& PathTemplate, int32 HttpStatus, float DurationSeconds, int32 Retries);

	/** Removes query strings, bearer tokens, emails and sensitive key fragments from text before logging. */
	EXTENDEDFIREBASESHARED_API FString SanitizeForLog(const FString& Text);

	/** Replaces likely document/user/token path segments with {id} for safe trace lines. */
	EXTENDEDFIREBASESHARED_API FString MakePathTemplate(const FString& UrlOrPath);
}
