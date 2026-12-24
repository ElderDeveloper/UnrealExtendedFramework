// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBTypes.h"
#include "Result/EFResult.h"
#include "EFBErrors.generated.h"

/** Normalised error codes shared across Native, REST and Admin (§6.2). */
namespace EFBResultCodes
{
	// Canonical Google RPC / Firestore statuses
	inline constexpr const TCHAR* NotFound = TEXT("NotFound");
	inline constexpr const TCHAR* AlreadyExists = TEXT("AlreadyExists");
	inline constexpr const TCHAR* PermissionDenied = TEXT("PermissionDenied");
	inline constexpr const TCHAR* Unauthenticated = TEXT("Unauthenticated");
	inline constexpr const TCHAR* ResourceExhausted = TEXT("ResourceExhausted");
	inline constexpr const TCHAR* FailedPrecondition = TEXT("FailedPrecondition");
	inline constexpr const TCHAR* Aborted = TEXT("Aborted");
	inline constexpr const TCHAR* Unavailable = TEXT("Unavailable");
	inline constexpr const TCHAR* DeadlineExceeded = TEXT("DeadlineExceeded");
	inline constexpr const TCHAR* InvalidArgument = TEXT("InvalidArgument");
	inline constexpr const TCHAR* OutOfRange = TEXT("OutOfRange");
	inline constexpr const TCHAR* Unimplemented = TEXT("Unimplemented");
	inline constexpr const TCHAR* Internal = TEXT("Internal");
	inline constexpr const TCHAR* DataLoss = TEXT("DataLoss");

	// Foundation codes
	inline constexpr const TCHAR* Cancelled = EFResultCodes::Cancelled;
	inline constexpr const TCHAR* TimedOut = EFResultCodes::TimedOut;
	inline constexpr const TCHAR* NotAvailable = EFResultCodes::NotAvailable;

	// Plugin-level codes
	inline constexpr const TCHAR* NotConfigured = TEXT("NotConfigured");
	inline constexpr const TCHAR* NotSignedIn = TEXT("NotSignedIn");
	inline constexpr const TCHAR* AppCheckFailed = TEXT("AppCheckFailed");
	inline constexpr const TCHAR* QuotaExceeded = TEXT("QuotaExceeded");

	// Authentication normalised reasons (§6.2, §8.2)
	inline constexpr const TCHAR* EmailAlreadyInUse = TEXT("EmailAlreadyInUse");
	inline constexpr const TCHAR* InvalidCredentials = TEXT("InvalidCredentials");
	inline constexpr const TCHAR* UserDisabled = TEXT("UserDisabled");
	inline constexpr const TCHAR* UserNotFound = TEXT("UserNotFound");
	inline constexpr const TCHAR* WeakPassword = TEXT("WeakPassword");
	inline constexpr const TCHAR* InvalidEmail = TEXT("InvalidEmail");
	inline constexpr const TCHAR* TooManyAttempts = TEXT("TooManyAttempts");
	inline constexpr const TCHAR* OperationNotAllowed = TEXT("OperationNotAllowed");
	inline constexpr const TCHAR* RequiresRecentLogin = TEXT("RequiresRecentLogin");
	inline constexpr const TCHAR* CredentialAlreadyInUse = TEXT("CredentialAlreadyInUse");
	inline constexpr const TCHAR* SessionExpired = TEXT("SessionExpired");
	inline constexpr const TCHAR* InvalidCustomToken = TEXT("InvalidCustomToken");
}

namespace EFBResultSources
{
	inline const FName Firebase(TEXT("Firebase"));
	inline const FName FirebaseAdmin(TEXT("FirebaseAdmin"));
}

/** Structured error returned by every Firebase client and Admin operation (§6.2). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBError
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Error")
	FEFResult Result;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Error")
	EEFBService Service = EEFBService::App;

	/** Google canonical status name when known (e.g. PERMISSION_DENIED, UNAVAILABLE). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Error")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Error")
	int32 HttpStatus = 0;

	/** Native SDK error enum numeric value when originating from the C++ SDK. */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Error")
	int32 NativeCode = 0;

	/** Service-specific reason code (e.g. EMAIL_EXISTS, INVALID_LOGIN_CREDENTIALS). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Error")
	FString Reason;

	/** Sanitized diagnostic details (never contains tokens, keys or uids). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Error")
	FString Details;

	/** For write operations: whether the write may have been applied server-side (§11.8). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Error")
	EEFBWriteOutcome WriteOutcome = EEFBWriteOutcome::NotApplied;

	/** Populated on CredentialAlreadyInUse when the conflicting provider is known (§8.2). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Error")
	FString ConflictProvider;

	bool IsOk() const { return Result.IsSuccess(); }
	bool IsRetryable() const { return Result.bRetryable; }
	bool HasCode(const TCHAR* InCode) const { return Result.HasCode(InCode); }
	FEFResult ToEFResult() const { return Result; }
	FString ToString() const;

	static FEFBError Ok(EEFBService InService = EEFBService::App, bool bAdmin = false);
	static FEFBError Make(EEFBService InService, const FString& InCode, const FString& InMessage,
		bool bInRetryable = false, int32 InHttpStatus = 0, const FString& InStatus = FString(),
		const FString& InReason = FString(), bool bAdmin = false, EEFBWriteOutcome InWriteOutcome = EEFBWriteOutcome::NotApplied);
	static FEFBError FromEFResult(EEFBService InService, const FEFResult& InResult, bool bAdmin = false);
	static FEFBError Cancelled(EEFBService InService = EEFBService::App, bool bAdmin = false);
	static FEFBError NotAvailable(EEFBService InService, const FString& What, bool bAdmin = false);
	static FEFBError NotConfigured(EEFBService InService = EEFBService::App, const FString& Detail = FString(), bool bAdmin = false);
	static FEFBError NotSignedIn(EEFBService InService = EEFBService::Auth, bool bAdmin = false);
	static FEFBError InvalidArgument(EEFBService InService, const FString& Problem, bool bAdmin = false);
	static FEFBError TimedOut(EEFBService InService, float TimeoutSeconds, bool bAdmin = false, EEFBWriteOutcome InWriteOutcome = EEFBWriteOutcome::Unknown);
};

/** One item's outcome inside a non-atomic Admin batch operation (§4.7, §11.11). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBBatchItemResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase")
	int32 Index = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase")
	FString ItemId;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase")
	FEFBError Error;
};

/** Per-item outcomes for non-atomic batches (Admin batchWrite, batchDelete, multi-target FCM, account erasure). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBBatchResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase")
	TArray<FEFBBatchItemResult> Items;

	int32 SucceededCount() const;
	int32 FailedCount() const;
	bool AllSucceeded() const { return FailedCount() == 0; }
};

/** Entry in the unified error mapping table walked by offline tests (§6.2, §16.1). */
struct EXTENDEDFIREBASESHARED_API FEFBErrorMappingEntry
{
	EEFBService Service = EEFBService::App;
	FString SourceKey;
	int32 NativeCode = 0;
	bool bHasNativeCode = false;
	FString NormalizedCode;
	bool bRetryable = false;
};

namespace EFBErrorMapper
{
	/** Maps a Google canonical status string (e.g. NOT_FOUND, PERMISSION_DENIED) to EFBResultCodes. */
	EXTENDEDFIREBASESHARED_API FString MapGoogleStatus(const FString& Status, bool& OutRetryable);

	/** Maps an HTTP status code to EFBResultCodes. */
	EXTENDEDFIREBASESHARED_API FString MapHttpStatus(int32 HttpStatus, bool& OutRetryable);

	/** Maps an Identity Toolkit / Secure Token error reason (CODE or "CODE : detail") to EFBResultCodes. */
	EXTENDEDFIREBASESHARED_API FString MapAuthReason(const FString& RawMessage, FString& OutExtractedReason, bool& OutRetryable);

	/** Parses and maps a REST error response for any Firebase service (§6.2). */
	EXTENDEDFIREBASESHARED_API FEFBError FromRestResponse(EEFBService Service, int32 HttpStatus, const FString& ResponseBody, bool bAdmin = false, bool bIsWrite = false);

	/** Maps a callable function response body (body status wins over HTTP status, §7.3, §8.6). */
	EXTENDEDFIREBASESHARED_API FEFBError FromCallableResponse(int32 HttpStatus, const FString& ResponseBody);

	/** Maps a native C++ SDK error code for the given service to the exact same EFBResultCodes (§6.2). */
	EXTENDEDFIREBASESHARED_API FEFBError FromNativeCode(EEFBService Service, int32 NativeCode, const FString& NativeMessage, bool bIsWrite = false);

	/** True when an Auth error code/reason indicates the refresh token is permanently dead (§11.5). */
	EXTENDEDFIREBASESHARED_API bool IsTerminalAuthSessionError(const FString& ReasonOrCode);

	/** True when a REST 401/403 response indicates an App Check rejection (§7.1). */
	EXTENDEDFIREBASESHARED_API bool IsAppCheckRejection(int32 HttpStatus, const FString& ResponseBody);

	/** True when a Realtime Database 401 indicates an expired/invalid token rather than a rules denial (§7.1). */
	EXTENDEDFIREBASESHARED_API bool IsDatabaseTokenExpiredBody(const FString& ResponseBody);

	/** Converts a Firebase error code to an EFPlatformResultCodes code where the platform layer requires it (§6.2). */
	EXTENDEDFIREBASESHARED_API FEFResult ToPlatformResult(const FEFBError& Error);

	/** Full mapping table for deterministic test walking (§6.2, §16.1). */
	EXTENDEDFIREBASESHARED_API TArray<FEFBErrorMappingEntry> GetAllErrorMappings();
}
