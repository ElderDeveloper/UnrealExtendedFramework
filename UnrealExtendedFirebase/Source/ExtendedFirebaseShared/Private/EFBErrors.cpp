// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBErrors.h"

#include "Dom/JsonObject.h"
#include "EFBCodecs.h"
#include "EFBLog.h"
#include "Platform/EFPlatformProvider.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace EFBErrorMapperPrivate
{
	struct FGoogleStatusRow
	{
		const TCHAR* GoogleStatus;
		const TCHAR* Code;
		bool bRetryable;
	};

	static const FGoogleStatusRow GoogleStatuses[] = {
		{ TEXT("CANCELLED"),           EFBResultCodes::Cancelled,          false },
		{ TEXT("UNKNOWN"),             EFBResultCodes::Internal,           false },
		{ TEXT("INVALID_ARGUMENT"),    EFBResultCodes::InvalidArgument,    false },
		{ TEXT("DEADLINE_EXCEEDED"),   EFBResultCodes::DeadlineExceeded,   true  },
		{ TEXT("NOT_FOUND"),           EFBResultCodes::NotFound,           false },
		{ TEXT("ALREADY_EXISTS"),      EFBResultCodes::AlreadyExists,      false },
		{ TEXT("PERMISSION_DENIED"),   EFBResultCodes::PermissionDenied,   false },
		{ TEXT("UNAUTHENTICATED"),     EFBResultCodes::Unauthenticated,    false },
		{ TEXT("RESOURCE_EXHAUSTED"),  EFBResultCodes::ResourceExhausted,  true  },
		{ TEXT("FAILED_PRECONDITION"), EFBResultCodes::FailedPrecondition, false },
		{ TEXT("ABORTED"),             EFBResultCodes::Aborted,            true  },
		{ TEXT("OUT_OF_RANGE"),        EFBResultCodes::OutOfRange,         false },
		{ TEXT("UNIMPLEMENTED"),       EFBResultCodes::Unimplemented,      false },
		{ TEXT("INTERNAL"),            EFBResultCodes::Internal,           true  },
		{ TEXT("UNAVAILABLE"),         EFBResultCodes::Unavailable,        true  },
		{ TEXT("DATA_LOSS"),           EFBResultCodes::DataLoss,           false },
	};

	struct FAuthReasonRow
	{
		const TCHAR* Reason;
		const TCHAR* Code;
		bool bRetryable;
	};

	static const FAuthReasonRow AuthReasons[] = {
		{ TEXT("EMAIL_EXISTS"),                         EFBResultCodes::EmailAlreadyInUse,      false },
		{ TEXT("INVALID_LOGIN_CREDENTIALS"),            EFBResultCodes::InvalidCredentials,     false },
		{ TEXT("EMAIL_NOT_FOUND"),                      EFBResultCodes::InvalidCredentials,     false },
		{ TEXT("INVALID_PASSWORD"),                     EFBResultCodes::InvalidCredentials,     false },
		{ TEXT("USER_DISABLED"),                        EFBResultCodes::UserDisabled,           false },
		{ TEXT("USER_NOT_FOUND"),                       EFBResultCodes::UserNotFound,           false },
		{ TEXT("TOKEN_EXPIRED"),                        EFBResultCodes::SessionExpired,         false },
		{ TEXT("INVALID_REFRESH_TOKEN"),                EFBResultCodes::SessionExpired,         false },
		{ TEXT("INVALID_GRANT"),                        EFBResultCodes::SessionExpired,         false },
		{ TEXT("INVALID_ID_TOKEN"),                     EFBResultCodes::Unauthenticated,        false },
		{ TEXT("WEAK_PASSWORD"),                        EFBResultCodes::WeakPassword,           false },
		{ TEXT("PASSWORD_DOES_NOT_MEET_REQUIREMENTS"),  EFBResultCodes::WeakPassword,           false },
		{ TEXT("INVALID_EMAIL"),                        EFBResultCodes::InvalidEmail,           false },
		{ TEXT("TOO_MANY_ATTEMPTS_TRY_LATER"),          EFBResultCodes::TooManyAttempts,        true  },
		{ TEXT("OPERATION_NOT_ALLOWED"),                EFBResultCodes::OperationNotAllowed,    false },
		{ TEXT("ADMIN_RESTRICTED_OPERATION"),           EFBResultCodes::OperationNotAllowed,    false },
		{ TEXT("CREDENTIAL_TOO_OLD_LOGIN_AGAIN"),       EFBResultCodes::RequiresRecentLogin,    false },
		{ TEXT("INVALID_CUSTOM_TOKEN"),                 EFBResultCodes::InvalidCustomToken,     false },
		{ TEXT("CREDENTIAL_MISMATCH"),                  EFBResultCodes::InvalidCustomToken,     false },
		{ TEXT("INVALID_IDP_RESPONSE"),                 EFBResultCodes::InvalidCredentials,     false },
		{ TEXT("FEDERATED_USER_ID_ALREADY_LINKED"),     EFBResultCodes::CredentialAlreadyInUse, false },
		{ TEXT("ACCOUNT_EXISTS_WITH_DIFFERENT_CREDENTIAL"), EFBResultCodes::CredentialAlreadyInUse, false },
		{ TEXT("MISSING_OR_INVALID_NONCE"),             EFBResultCodes::InvalidCredentials,     false },
		{ TEXT("QUOTA_EXCEEDED"),                       EFBResultCodes::QuotaExceeded,          true  },
	};

	struct FNativeErrorRow
	{
		EEFBService Service;
		int32 NativeCode;
		const TCHAR* Name;
		const TCHAR* Code;
		bool bRetryable;
	};

	// Aligned with Firebase C++ SDK 14.2.0 product error enums (verified against SDK headers, §5.1, §6.2).
	static const FNativeErrorRow NativeRows[] = {
		// Auth (firebase::auth::AuthError, 14.2.0 firebase/auth/types.h)
		{ EEFBService::Auth, -1, TEXT("kAuthErrorUnimplemented"),                         EFBResultCodes::Unimplemented,          false },
		{ EEFBService::Auth, 1,  TEXT("kAuthErrorFailure"),                               EFBResultCodes::Internal,               false },
		{ EEFBService::Auth, 2,  TEXT("kAuthErrorInvalidCustomToken"),                    EFBResultCodes::InvalidCustomToken,     false },
		{ EEFBService::Auth, 3,  TEXT("kAuthErrorCustomTokenMismatch"),                   EFBResultCodes::InvalidCustomToken,     false },
		{ EEFBService::Auth, 4,  TEXT("kAuthErrorInvalidCredential"),                     EFBResultCodes::InvalidCredentials,     false },
		{ EEFBService::Auth, 5,  TEXT("kAuthErrorUserDisabled"),                          EFBResultCodes::UserDisabled,           false },
		{ EEFBService::Auth, 6,  TEXT("kAuthErrorAccountExistsWithDifferentCredentials"), EFBResultCodes::CredentialAlreadyInUse, false },
		{ EEFBService::Auth, 7,  TEXT("kAuthErrorOperationNotAllowed"),                   EFBResultCodes::OperationNotAllowed,    false },
		{ EEFBService::Auth, 8,  TEXT("kAuthErrorEmailAlreadyInUse"),                     EFBResultCodes::EmailAlreadyInUse,      false },
		{ EEFBService::Auth, 9,  TEXT("kAuthErrorRequiresRecentLogin"),                   EFBResultCodes::RequiresRecentLogin,    false },
		{ EEFBService::Auth, 10, TEXT("kAuthErrorCredentialAlreadyInUse"),                EFBResultCodes::CredentialAlreadyInUse, false },
		{ EEFBService::Auth, 11, TEXT("kAuthErrorInvalidEmail"),                          EFBResultCodes::InvalidEmail,           false },
		{ EEFBService::Auth, 12, TEXT("kAuthErrorWrongPassword"),                         EFBResultCodes::InvalidCredentials,     false },
		{ EEFBService::Auth, 13, TEXT("kAuthErrorTooManyRequests"),                       EFBResultCodes::TooManyAttempts,        true  },
		{ EEFBService::Auth, 14, TEXT("kAuthErrorUserNotFound"),                          EFBResultCodes::UserNotFound,           false },
		{ EEFBService::Auth, 15, TEXT("kAuthErrorProviderAlreadyLinked"),                 EFBResultCodes::CredentialAlreadyInUse, false },
		{ EEFBService::Auth, 16, TEXT("kAuthErrorNoSuchProvider"),                        EFBResultCodes::NotFound,               false },
		{ EEFBService::Auth, 17, TEXT("kAuthErrorInvalidUserToken"),                      EFBResultCodes::SessionExpired,         false },
		{ EEFBService::Auth, 18, TEXT("kAuthErrorUserTokenExpired"),                      EFBResultCodes::SessionExpired,         false },
		{ EEFBService::Auth, 19, TEXT("kAuthErrorNetworkRequestFailed"),                  EFBResultCodes::Unavailable,            true  },
		{ EEFBService::Auth, 20, TEXT("kAuthErrorInvalidApiKey"),                         EFBResultCodes::NotConfigured,          false },
		{ EEFBService::Auth, 21, TEXT("kAuthErrorAppNotAuthorized"),                      EFBResultCodes::PermissionDenied,       false },
		{ EEFBService::Auth, 22, TEXT("kAuthErrorUserMismatch"),                          EFBResultCodes::InvalidCredentials,     false },
		{ EEFBService::Auth, 23, TEXT("kAuthErrorWeakPassword"),                          EFBResultCodes::WeakPassword,           false },
		{ EEFBService::Auth, 24, TEXT("kAuthErrorNoSignedInUser"),                        EFBResultCodes::NotSignedIn,            false },
		{ EEFBService::Auth, 25, TEXT("kAuthErrorApiNotAvailable"),                       EFBResultCodes::NotAvailable,           false },
		{ EEFBService::Auth, 39, TEXT("kAuthErrorQuotaExceeded"),                         EFBResultCodes::QuotaExceeded,          true  },

		// Firestore (firebase::firestore::Error — canonical gRPC codes 1..16)
		{ EEFBService::Firestore, 1,  TEXT("kErrorCancelled"),          EFBResultCodes::Cancelled,          false },
		{ EEFBService::Firestore, 2,  TEXT("kErrorUnknown"),            EFBResultCodes::Internal,           false },
		{ EEFBService::Firestore, 3,  TEXT("kErrorInvalidArgument"),    EFBResultCodes::InvalidArgument,    false },
		{ EEFBService::Firestore, 4,  TEXT("kErrorDeadlineExceeded"),   EFBResultCodes::DeadlineExceeded,   true  },
		{ EEFBService::Firestore, 5,  TEXT("kErrorNotFound"),           EFBResultCodes::NotFound,           false },
		{ EEFBService::Firestore, 6,  TEXT("kErrorAlreadyExists"),      EFBResultCodes::AlreadyExists,      false },
		{ EEFBService::Firestore, 7,  TEXT("kErrorPermissionDenied"),   EFBResultCodes::PermissionDenied,   false },
		{ EEFBService::Firestore, 8,  TEXT("kErrorResourceExhausted"),  EFBResultCodes::ResourceExhausted,  true  },
		{ EEFBService::Firestore, 9,  TEXT("kErrorFailedPrecondition"), EFBResultCodes::FailedPrecondition, false },
		{ EEFBService::Firestore, 10, TEXT("kErrorAborted"),            EFBResultCodes::Aborted,            true  },
		{ EEFBService::Firestore, 11, TEXT("kErrorOutOfRange"),         EFBResultCodes::OutOfRange,         false },
		{ EEFBService::Firestore, 12, TEXT("kErrorUnimplemented"),      EFBResultCodes::Unimplemented,      false },
		{ EEFBService::Firestore, 13, TEXT("kErrorInternal"),           EFBResultCodes::Internal,           true  },
		{ EEFBService::Firestore, 14, TEXT("kErrorUnavailable"),        EFBResultCodes::Unavailable,        true  },
		{ EEFBService::Firestore, 15, TEXT("kErrorDataLoss"),           EFBResultCodes::DataLoss,           false },
		{ EEFBService::Firestore, 16, TEXT("kErrorUnauthenticated"),    EFBResultCodes::Unauthenticated,    false },

		// Realtime Database (firebase::database::Error)
		{ EEFBService::Database, 1,  TEXT("kErrorDisconnected"),      EFBResultCodes::Unavailable,       true  },
		{ EEFBService::Database, 2,  TEXT("kErrorExpiredToken"),      EFBResultCodes::SessionExpired,    false },
		{ EEFBService::Database, 3,  TEXT("kErrorInvalidToken"),      EFBResultCodes::Unauthenticated,   false },
		{ EEFBService::Database, 4,  TEXT("kErrorMaxRetries"),        EFBResultCodes::Aborted,           true  },
		{ EEFBService::Database, 5,  TEXT("kErrorNetworkError"),      EFBResultCodes::Unavailable,       true  },
		{ EEFBService::Database, 6,  TEXT("kErrorOperationFailed"),   EFBResultCodes::Internal,          false },
		{ EEFBService::Database, 7,  TEXT("kErrorOverriddenBySet"),   EFBResultCodes::Aborted,           false },
		{ EEFBService::Database, 8,  TEXT("kErrorPermissionDenied"),  EFBResultCodes::PermissionDenied,  false },
		{ EEFBService::Database, 9,  TEXT("kErrorUnavailable"),       EFBResultCodes::Unavailable,       true  },
		{ EEFBService::Database, 10, TEXT("kErrorUnknownError"),      EFBResultCodes::Internal,          false },
		{ EEFBService::Database, 11, TEXT("kErrorWriteCanceled"),     EFBResultCodes::Cancelled,         false },

		// Storage (firebase::storage::Error)
		{ EEFBService::Storage, 1,  TEXT("kErrorUnknown"),              EFBResultCodes::Internal,          false },
		{ EEFBService::Storage, 2,  TEXT("kErrorObjectNotFound"),       EFBResultCodes::NotFound,          false },
		{ EEFBService::Storage, 3,  TEXT("kErrorBucketNotFound"),       EFBResultCodes::NotFound,          false },
		{ EEFBService::Storage, 4,  TEXT("kErrorProjectNotFound"),      EFBResultCodes::NotFound,          false },
		{ EEFBService::Storage, 5,  TEXT("kErrorQuotaExceeded"),        EFBResultCodes::QuotaExceeded,     true  },
		{ EEFBService::Storage, 6,  TEXT("kErrorUnauthenticated"),      EFBResultCodes::Unauthenticated,   false },
		{ EEFBService::Storage, 7,  TEXT("kErrorUnauthorized"),         EFBResultCodes::PermissionDenied,  false },
		{ EEFBService::Storage, 8,  TEXT("kErrorRetryLimitExceeded"),   EFBResultCodes::DeadlineExceeded,  true  },
		{ EEFBService::Storage, 9,  TEXT("kErrorNonMatchingChecksum"),  EFBResultCodes::DataLoss,          true  },
		{ EEFBService::Storage, 10, TEXT("kErrorDownloadSizeExceeded"), EFBResultCodes::OutOfRange,        false },
		{ EEFBService::Storage, 11, TEXT("kErrorCancelled"),            EFBResultCodes::Cancelled,         false },

		// Functions (firebase::functions::Error — canonical gRPC codes 1..16)
		{ EEFBService::Functions, 1,  TEXT("kErrorCancelled"),          EFBResultCodes::Cancelled,          false },
		{ EEFBService::Functions, 2,  TEXT("kErrorUnknown"),            EFBResultCodes::Internal,           false },
		{ EEFBService::Functions, 3,  TEXT("kErrorInvalidArgument"),    EFBResultCodes::InvalidArgument,    false },
		{ EEFBService::Functions, 4,  TEXT("kErrorDeadlineExceeded"),   EFBResultCodes::DeadlineExceeded,   true  },
		{ EEFBService::Functions, 5,  TEXT("kErrorNotFound"),           EFBResultCodes::NotFound,           false },
		{ EEFBService::Functions, 6,  TEXT("kErrorAlreadyExists"),      EFBResultCodes::AlreadyExists,      false },
		{ EEFBService::Functions, 7,  TEXT("kErrorPermissionDenied"),   EFBResultCodes::PermissionDenied,   false },
		{ EEFBService::Functions, 8,  TEXT("kErrorResourceExhausted"),  EFBResultCodes::ResourceExhausted,  true  },
		{ EEFBService::Functions, 9,  TEXT("kErrorFailedPrecondition"), EFBResultCodes::FailedPrecondition, false },
		{ EEFBService::Functions, 10, TEXT("kErrorAborted"),            EFBResultCodes::Aborted,            true  },
		{ EEFBService::Functions, 11, TEXT("kErrorOutOfRange"),         EFBResultCodes::OutOfRange,         false },
		{ EEFBService::Functions, 12, TEXT("kErrorUnimplemented"),      EFBResultCodes::Unimplemented,      false },
		{ EEFBService::Functions, 13, TEXT("kErrorInternal"),           EFBResultCodes::Internal,           true  },
		{ EEFBService::Functions, 14, TEXT("kErrorUnavailable"),        EFBResultCodes::Unavailable,        true  },
		{ EEFBService::Functions, 15, TEXT("kErrorDataLoss"),           EFBResultCodes::DataLoss,           false },
		{ EEFBService::Functions, 16, TEXT("kErrorUnauthenticated"),    EFBResultCodes::Unauthenticated,    false },

		// App Check (firebase::app_check::AppCheckError)
		{ EEFBService::AppCheck, 1, TEXT("kAppCheckErrorServerUnreachable"), EFBResultCodes::Unavailable,    true  },
		{ EEFBService::AppCheck, 2, TEXT("kAppCheckErrorInvalidConfiguration"), EFBResultCodes::NotConfigured, false },
		{ EEFBService::AppCheck, 3, TEXT("kAppCheckErrorSystemKeychain"),    EFBResultCodes::Internal,       false },
		{ EEFBService::AppCheck, 4, TEXT("kAppCheckErrorUnsupportedProvider"), EFBResultCodes::NotAvailable, false },
		{ EEFBService::AppCheck, 5, TEXT("kAppCheckErrorUnknown"),           EFBResultCodes::AppCheckFailed, false },

		// Remote Config (firebase::remote_config::RemoteConfigError)
		{ EEFBService::RemoteConfig, -1, TEXT("kRemoteConfigErrorUnimplemented"),              EFBResultCodes::Unimplemented, false },
		{ EEFBService::RemoteConfig, 1,  TEXT("kRemoteConfigErrorConfigUpdateStreamError"),    EFBResultCodes::Unavailable,   true  },
		{ EEFBService::RemoteConfig, 2,  TEXT("kRemoteConfigErrorConfigUpdateMessageInvalid"), EFBResultCodes::Internal,      false },
		{ EEFBService::RemoteConfig, 3,  TEXT("kRemoteConfigErrorConfigUpdateNotFetched"),     EFBResultCodes::Unavailable,   true  },
		{ EEFBService::RemoteConfig, 4,  TEXT("kRemoteConfigErrorConfigUpdateUnavailable"),    EFBResultCodes::Unavailable,   true  },

		// Messaging (firebase::messaging::Error)
		{ EEFBService::Messaging, 1, TEXT("kErrorFailedToRegisterForRemoteNotifications"), EFBResultCodes::PermissionDenied,   false },
		{ EEFBService::Messaging, 2, TEXT("kErrorInvalidTopicName"),                     EFBResultCodes::InvalidArgument,    false },
		{ EEFBService::Messaging, 3, TEXT("kErrorNoRegistrationToken"),                  EFBResultCodes::FailedPrecondition, false },
		{ EEFBService::Messaging, 4, TEXT("kErrorUnknown"),                              EFBResultCodes::Internal,           false },

		// Installations (firebase::installations::Error)
		{ EEFBService::Installations, 1, TEXT("kErrorUnknown"),              EFBResultCodes::Internal,         false },
		{ EEFBService::Installations, 2, TEXT("kErrorNoAccess"),             EFBResultCodes::PermissionDenied, false },
		{ EEFBService::Installations, 3, TEXT("kErrorInvalidConfiguration"), EFBResultCodes::NotConfigured,    false },
	};

	TSharedPtr<FJsonObject> TryParseJsonObject(const FString& Body)
	{
		if (Body.IsEmpty())
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
		if (FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
		{
			return Root;
		}
		return nullptr;
	}
}

FString FEFBError::ToString() const
{
	if (IsOk())
	{
		return FString::Printf(TEXT("%s: OK"), EFBTypes::ServiceToString(Service));
	}
	return FString::Printf(TEXT("%s.%s%s: %s"),
		EFBTypes::ServiceToString(Service),
		*Result.Code,
		HttpStatus > 0 ? *FString::Printf(TEXT(" (HTTP %d)"), HttpStatus) : TEXT(""),
		*Result.Message);
}

FEFBError FEFBError::Ok(EEFBService InService, bool bAdmin)
{
	FEFBError Err;
	Err.Service = InService;
	Err.Result = FEFResult::Success(bAdmin ? EFBResultSources::FirebaseAdmin : EFBResultSources::Firebase);
	Err.WriteOutcome = EEFBWriteOutcome::Applied;
	return Err;
}

FEFBError FEFBError::Make(EEFBService InService, const FString& InCode, const FString& InMessage,
	bool bInRetryable, int32 InHttpStatus, const FString& InStatus,
	const FString& InReason, bool bAdmin, EEFBWriteOutcome InWriteOutcome)
{
	FEFBError Err;
	Err.Service = InService;
	Err.HttpStatus = InHttpStatus;
	Err.Status = InStatus;
	Err.Reason = InReason;
	Err.WriteOutcome = InWriteOutcome;
	const FString CleanMsg = EFBLog::SanitizeForLog(InMessage);
	Err.Result = FEFResult::Failure(
		bAdmin ? EFBResultSources::FirebaseAdmin : EFBResultSources::Firebase,
		InCode,
		CleanMsg,
		bInRetryable,
		InHttpStatus);
	return Err;
}

FEFBError FEFBError::FromEFResult(EEFBService InService, const FEFResult& InResult, bool bAdmin)
{
	FEFBError Err;
	Err.Service = InService;
	Err.Result = InResult;
	if (Err.Result.Source.IsNone())
	{
		Err.Result.Source = bAdmin ? EFBResultSources::FirebaseAdmin : EFBResultSources::Firebase;
	}
	Err.Result.Message = EFBLog::SanitizeForLog(Err.Result.Message);
	Err.HttpStatus = InResult.HttpStatus;
	Err.WriteOutcome = InResult.IsSuccess() ? EEFBWriteOutcome::Applied : EEFBWriteOutcome::NotApplied;
	return Err;
}

FEFBError FEFBError::Cancelled(EEFBService InService, bool bAdmin)
{
	return Make(InService, EFBResultCodes::Cancelled, TEXT("Operation was cancelled."), false, 0, TEXT("CANCELLED"), FString(), bAdmin);
}

FEFBError FEFBError::NotAvailable(EEFBService InService, const FString& What, bool bAdmin)
{
	return Make(InService, EFBResultCodes::NotAvailable,
		What.IsEmpty() ? TEXT("Service or capability is not available on this back end.") : What,
		false, 0, TEXT("UNIMPLEMENTED"), FString(), bAdmin);
}

FEFBError FEFBError::NotConfigured(EEFBService InService, const FString& Detail, bool bAdmin)
{
	return Make(InService, EFBResultCodes::NotConfigured,
		Detail.IsEmpty() ? TEXT("Firebase is not configured.") : Detail,
		false, 0, TEXT("FAILED_PRECONDITION"), FString(), bAdmin);
}

FEFBError FEFBError::NotSignedIn(EEFBService InService, bool bAdmin)
{
	return Make(InService, EFBResultCodes::NotSignedIn, TEXT("No signed-in user."), false, 0, TEXT("UNAUTHENTICATED"), FString(), bAdmin);
}

FEFBError FEFBError::InvalidArgument(EEFBService InService, const FString& Problem, bool bAdmin)
{
	return Make(InService, EFBResultCodes::InvalidArgument, Problem, false, 0, TEXT("INVALID_ARGUMENT"), FString(), bAdmin);
}

FEFBError FEFBError::TimedOut(EEFBService InService, float TimeoutSeconds, bool bAdmin, EEFBWriteOutcome InWriteOutcome)
{
	return Make(InService, EFBResultCodes::DeadlineExceeded,
		FString::Printf(TEXT("Operation timed out after %.1fs."), TimeoutSeconds),
		true, 0, TEXT("DEADLINE_EXCEEDED"), FString(), bAdmin, InWriteOutcome);
}

int32 FEFBBatchResult::SucceededCount() const
{
	int32 Count = 0;
	for (const FEFBBatchItemResult& Item : Items)
	{
		if (Item.Error.IsOk())
		{
			++Count;
		}
	}
	return Count;
}

int32 FEFBBatchResult::FailedCount() const
{
	return Items.Num() - SucceededCount();
}

FString EFBErrorMapper::MapGoogleStatus(const FString& Status, bool& OutRetryable)
{
	const FString Upper = Status.TrimStartAndEnd().ToUpper();
	for (const EFBErrorMapperPrivate::FGoogleStatusRow& Row : EFBErrorMapperPrivate::GoogleStatuses)
	{
		if (Upper == Row.GoogleStatus)
		{
			OutRetryable = Row.bRetryable;
			return Row.Code;
		}
	}
	OutRetryable = false;
	return EFBResultCodes::Internal;
}

FString EFBErrorMapper::MapHttpStatus(int32 HttpStatus, bool& OutRetryable)
{
	OutRetryable = false;
	switch (HttpStatus)
	{
	case 400: return EFBResultCodes::InvalidArgument;
	case 401: return EFBResultCodes::Unauthenticated;
	case 402: OutRetryable = true; return EFBResultCodes::QuotaExceeded;
	case 403: return EFBResultCodes::PermissionDenied;
	case 404: return EFBResultCodes::NotFound;
	case 408: OutRetryable = true; return EFBResultCodes::DeadlineExceeded;
	case 409: return EFBResultCodes::AlreadyExists;
	case 412: return EFBResultCodes::FailedPrecondition;
	case 413: return EFBResultCodes::InvalidArgument;
	case 429: OutRetryable = true; return EFBResultCodes::ResourceExhausted;
	case 499: return EFBResultCodes::Cancelled;
	case 501: return EFBResultCodes::Unimplemented;
	case 503: OutRetryable = true; return EFBResultCodes::Unavailable;
	case 504: OutRetryable = true; return EFBResultCodes::DeadlineExceeded;
	default:
		if (HttpStatus >= 500 && HttpStatus <= 599)
		{
			OutRetryable = true;
			return EFBResultCodes::Unavailable;
		}
		return EFBResultCodes::Internal;
	}
}

FString EFBErrorMapper::MapAuthReason(const FString& RawMessage, FString& OutExtractedReason, bool& OutRetryable)
{
	FString Reason = RawMessage.TrimStartAndEnd();
	int32 ColonIdx = INDEX_NONE;
	if (Reason.FindChar(TEXT(':'), ColonIdx))
	{
		Reason.LeftInline(ColonIdx);
		Reason.TrimEndInline();
	}
	OutExtractedReason = Reason;

	for (const EFBErrorMapperPrivate::FAuthReasonRow& Row : EFBErrorMapperPrivate::AuthReasons)
	{
		if (Reason.Equals(Row.Reason, ESearchCase::IgnoreCase))
		{
			OutRetryable = Row.bRetryable;
			return Row.Code;
		}
	}

	OutRetryable = false;
	return EFBResultCodes::Internal;
}

bool EFBErrorMapper::IsAppCheckRejection(int32 HttpStatus, const FString& ResponseBody)
{
	if (HttpStatus != 401 && HttpStatus != 403)
	{
		return false;
	}
	return ResponseBody.Contains(TEXT("App Check"), ESearchCase::IgnoreCase)
		|| ResponseBody.Contains(TEXT("AppCheck"), ESearchCase::IgnoreCase)
		|| ResponseBody.Contains(TEXT("app_check"), ESearchCase::IgnoreCase)
		|| ResponseBody.Contains(TEXT("FIREBASE_APP_CHECK"), ESearchCase::IgnoreCase);
}

bool EFBErrorMapper::IsDatabaseTokenExpiredBody(const FString& ResponseBody)
{
	return ResponseBody.Contains(TEXT("Auth token is expired"), ESearchCase::IgnoreCase)
		|| ResponseBody.Contains(TEXT("Invalid auth"), ESearchCase::IgnoreCase)
		|| ResponseBody.Contains(TEXT("Could not parse auth token"), ESearchCase::IgnoreCase)
		|| ResponseBody.Contains(TEXT("Invalid claim"), ESearchCase::IgnoreCase)
		|| ResponseBody.Contains(TEXT("Auth token is invalid"), ESearchCase::IgnoreCase);
}

bool EFBErrorMapper::IsTerminalAuthSessionError(const FString& ReasonOrCode)
{
	return ReasonOrCode.Equals(TEXT("USER_DISABLED"), ESearchCase::IgnoreCase)
		|| ReasonOrCode.Equals(TEXT("USER_NOT_FOUND"), ESearchCase::IgnoreCase)
		|| ReasonOrCode.Equals(TEXT("TOKEN_EXPIRED"), ESearchCase::IgnoreCase)
		|| ReasonOrCode.Equals(TEXT("INVALID_REFRESH_TOKEN"), ESearchCase::IgnoreCase)
		|| ReasonOrCode.Equals(EFBResultCodes::UserDisabled, ESearchCase::IgnoreCase)
		|| ReasonOrCode.Equals(EFBResultCodes::UserNotFound, ESearchCase::IgnoreCase)
		|| ReasonOrCode.Equals(EFBResultCodes::SessionExpired, ESearchCase::IgnoreCase);
}

FEFBError EFBErrorMapper::FromCallableResponse(int32 HttpStatus, const FString& ResponseBody)
{
	const TSharedPtr<FJsonObject> Root = EFBErrorMapperPrivate::TryParseJsonObject(ResponseBody);
	const TSharedPtr<FJsonObject>* ErrorObj = nullptr;
	if (Root.IsValid() && Root->TryGetObjectField(TEXT("error"), ErrorObj) && ErrorObj && ErrorObj->IsValid())
	{
		FString Status;
		(*ErrorObj)->TryGetStringField(TEXT("status"), Status);
		FString Message;
		(*ErrorObj)->TryGetStringField(TEXT("message"), Message);

		// App Check rejections on callables often carry JSON {"error":{"status":"UNAUTHENTICATED","message":"...App Check..."}}.
		if (IsAppCheckRejection(HttpStatus, ResponseBody)
			|| ((Status.Equals(TEXT("UNAUTHENTICATED"), ESearchCase::IgnoreCase) || Status.Equals(TEXT("PERMISSION_DENIED"), ESearchCase::IgnoreCase))
				&& (Message.Contains(TEXT("App Check"), ESearchCase::IgnoreCase) || Message.Contains(TEXT("AppCheck"), ESearchCase::IgnoreCase) || Message.Contains(TEXT("app_check"), ESearchCase::IgnoreCase))))
		{
			return FEFBError::Make(EEFBService::Functions, EFBResultCodes::AppCheckFailed,
				Message.IsEmpty() ? TEXT("Callable rejected by App Check.") : Message,
				false, HttpStatus, Status.IsEmpty() ? TEXT("UNAUTHENTICATED") : Status, TEXT("APP_CHECK_FAILED"));
		}

		// Callable protocol: body status wins over HTTP status; unknown status is INTERNAL (§6.2, §7.3).
		bool bRetryable = false;
		const FString Code = Status.IsEmpty()
			? FString(EFBResultCodes::Internal)
			: MapGoogleStatus(Status, bRetryable);

		FEFBError Err = FEFBError::Make(EEFBService::Functions, Code,
			Message.IsEmpty() ? FString::Printf(TEXT("Callable failed (%s)."), *Status) : Message,
			bRetryable, HttpStatus, Status.IsEmpty() ? TEXT("INTERNAL") : Status);

		if (const TSharedPtr<FJsonValue> DetailsVal = (*ErrorObj)->TryGetField(TEXT("details")))
		{
			if (DetailsVal->Type == EJson::String)
			{
				FString DetailsStr;
				if (DetailsVal->TryGetString(DetailsStr))
				{
					Err.Details = EFBLog::SanitizeForLog(DetailsStr);
				}
			}
			else if (DetailsVal->Type != EJson::Null && DetailsVal->Type != EJson::None)
			{
				Err.Details = EFBLog::SanitizeForLog(EFBCodecs::SerializeJsonValue(DetailsVal.ToSharedRef()));
			}
		}
		return Err;
	}

	if (HttpStatus >= 200 && HttpStatus < 300)
	{
		return FEFBError::Ok(EEFBService::Functions);
	}

	if (IsAppCheckRejection(HttpStatus, ResponseBody))
	{
		return FEFBError::Make(EEFBService::Functions, EFBResultCodes::AppCheckFailed,
			TEXT("Callable rejected by App Check."), false, HttpStatus, TEXT("UNAUTHENTICATED"), TEXT("APP_CHECK_FAILED"));
	}

	bool bRetryable = false;
	const FString Code = MapHttpStatus(HttpStatus, bRetryable);
	return FEFBError::Make(EEFBService::Functions, Code,
		FString::Printf(TEXT("Callable HTTP error %d."), HttpStatus),
		bRetryable, HttpStatus);
}

FEFBError EFBErrorMapper::FromRestResponse(EEFBService Service, int32 HttpStatus, const FString& ResponseBody, bool bAdmin, bool bIsWrite)
{
	const EEFBWriteOutcome WriteOutcome = bIsWrite
		? ((HttpStatus == 499 || HttpStatus == 504 || HttpStatus == 0) ? EEFBWriteOutcome::Unknown : EEFBWriteOutcome::NotApplied)
		: EEFBWriteOutcome::NotApplied;

	if (Service == EEFBService::Functions && !bAdmin)
	{
		FEFBError Err = FromCallableResponse(HttpStatus, ResponseBody);
		if (!Err.IsOk())
		{
			Err.WriteOutcome = WriteOutcome;
		}
		return Err;
	}

	if (HttpStatus >= 200 && HttpStatus < 300)
	{
		return FEFBError::Ok(Service, bAdmin);
	}

	if (IsAppCheckRejection(HttpStatus, ResponseBody))
	{
		return FEFBError::Make(Service, EFBResultCodes::AppCheckFailed,
			TEXT("Request rejected by App Check."), false, HttpStatus, TEXT("UNAUTHENTICATED"), TEXT("APP_CHECK_FAILED"), bAdmin, WriteOutcome);
	}

	const TSharedPtr<FJsonObject> Root = EFBErrorMapperPrivate::TryParseJsonObject(ResponseBody);

	// Realtime Database: {"error": "<text>"} (§6.2)
	if (Service == EEFBService::Database)
	{
		FString DbErrorText;
		if (Root.IsValid())
		{
			Root->TryGetStringField(TEXT("error"), DbErrorText);
		}
		if (DbErrorText.IsEmpty())
		{
			DbErrorText = ResponseBody.Left(256);
		}

		if (HttpStatus == 401)
		{
			if (IsDatabaseTokenExpiredBody(DbErrorText))
			{
				return FEFBError::Make(Service, EFBResultCodes::Unauthenticated, DbErrorText, false, HttpStatus, TEXT("UNAUTHENTICATED"), TEXT("TOKEN_EXPIRED"), bAdmin, WriteOutcome);
			}
			return FEFBError::Make(Service, EFBResultCodes::PermissionDenied, DbErrorText, false, HttpStatus, TEXT("PERMISSION_DENIED"), TEXT("RULES_DENIED"), bAdmin, WriteOutcome);
		}
		if (HttpStatus == 400 && DbErrorText.Contains(TEXT("Index not defined"), ESearchCase::IgnoreCase))
		{
			return FEFBError::Make(Service, EFBResultCodes::FailedPrecondition, DbErrorText, false, HttpStatus, TEXT("FAILED_PRECONDITION"), TEXT("INDEX_NOT_DEFINED"), bAdmin, WriteOutcome);
		}
		if (DbErrorText.Contains(TEXT("WRITE_TOO_BIG"), ESearchCase::IgnoreCase))
		{
			return FEFBError::Make(Service, EFBResultCodes::InvalidArgument, DbErrorText, false, HttpStatus, TEXT("INVALID_ARGUMENT"), TEXT("WRITE_TOO_BIG"), bAdmin, WriteOutcome);
		}

		bool bRetryable = false;
		const FString Code = MapHttpStatus(HttpStatus, bRetryable);
		return FEFBError::Make(Service, Code, DbErrorText.IsEmpty() ? FString::Printf(TEXT("Database HTTP %d"), HttpStatus) : DbErrorText,
			bRetryable, HttpStatus, FString(), FString(), bAdmin, WriteOutcome);
	}

	// Firebase Storage v0: classified by HTTP status (§6.2, §7.3)
	if (Service == EEFBService::Storage && !bAdmin)
	{
		FString Message;
		if (Root.IsValid())
		{
			const TSharedPtr<FJsonObject>* ErrObj = nullptr;
			if (Root->TryGetObjectField(TEXT("error"), ErrObj) && ErrObj && ErrObj->IsValid())
			{
				(*ErrObj)->TryGetStringField(TEXT("message"), Message);
			}
		}
		bool bRetryable = false;
		const FString Code = MapHttpStatus(HttpStatus, bRetryable);
		if (HttpStatus == 402 || (HttpStatus == 429 && ResponseBody.Contains(TEXT("quota"), ESearchCase::IgnoreCase)))
		{
			return FEFBError::Make(Service, EFBResultCodes::QuotaExceeded,
				Message.IsEmpty() ? TEXT("Storage quota exceeded.") : Message,
				true, HttpStatus, TEXT("RESOURCE_EXHAUSTED"), TEXT("QUOTA_EXCEEDED"), bAdmin, WriteOutcome);
		}
		return FEFBError::Make(Service, Code,
			Message.IsEmpty() ? FString::Printf(TEXT("Storage HTTP %d."), HttpStatus) : Message,
			bRetryable, HttpStatus, FString(), FString(), bAdmin, WriteOutcome);
	}

	// OAuth2 error envelope: {"error": "invalid_grant", "error_description": "..."}
	if (Root.IsValid() && Root->HasTypedField<EJson::String>(TEXT("error")))
	{
		FString OAuthErr, OAuthDesc;
		Root->TryGetStringField(TEXT("error"), OAuthErr);
		Root->TryGetStringField(TEXT("error_description"), OAuthDesc);

		FString ExtractedReason;
		bool bRetryable = false;
		FString Code = MapAuthReason(OAuthErr, ExtractedReason, bRetryable);
		if (Code == EFBResultCodes::Internal)
		{
			Code = MapHttpStatus(HttpStatus, bRetryable);
		}
		return FEFBError::Make(Service, Code,
			OAuthDesc.IsEmpty() ? OAuthErr : OAuthDesc,
			bRetryable, HttpStatus, FString(), OAuthErr, bAdmin, WriteOutcome);
	}

	// Google standard envelope: {"error": {"code", "message", "status", "details"}}
	const TSharedPtr<FJsonObject>* ErrObj = nullptr;
	if (Root.IsValid() && Root->TryGetObjectField(TEXT("error"), ErrObj) && ErrObj && ErrObj->IsValid())
	{
		FString Status, Message;
		(*ErrObj)->TryGetStringField(TEXT("status"), Status);
		(*ErrObj)->TryGetStringField(TEXT("message"), Message);

		// Identity Toolkit / Secure Token client calls carry reason in error.message (usually HTTP 400).
		if (Service == EEFBService::Auth && !Message.IsEmpty())
		{
			FString ExtractedReason;
			bool bAuthRetry = false;
			const FString AuthCode = MapAuthReason(Message, ExtractedReason, bAuthRetry);
			if (AuthCode != EFBResultCodes::Internal)
			{
				return FEFBError::Make(Service, AuthCode, Message, bAuthRetry, HttpStatus, Status, ExtractedReason, bAdmin, WriteOutcome);
			}
		}

		bool bRetryable = false;
		FString Code = !Status.IsEmpty() ? MapGoogleStatus(Status, bRetryable) : MapHttpStatus(HttpStatus, bRetryable);

		// Quota detection on 429 / RESOURCE_EXHAUSTED (§11.3)
		if ((HttpStatus == 429 || Code == EFBResultCodes::ResourceExhausted)
			&& (Message.Contains(TEXT("quota"), ESearchCase::IgnoreCase) || ResponseBody.Contains(TEXT("QUOTA"), ESearchCase::IgnoreCase)))
		{
			Code = EFBResultCodes::QuotaExceeded;
			bRetryable = true;
		}

		return FEFBError::Make(Service, Code,
			Message.IsEmpty() ? FString::Printf(TEXT("HTTP %d (%s)."), HttpStatus, *Status) : Message,
			bRetryable, HttpStatus, Status, FString(), bAdmin, WriteOutcome);
	}

	bool bRetryable = false;
	const FString Code = MapHttpStatus(HttpStatus, bRetryable);
	return FEFBError::Make(Service, Code,
		FString::Printf(TEXT("HTTP error %d."), HttpStatus),
		bRetryable, HttpStatus, FString(), FString(), bAdmin, WriteOutcome);
}

FEFBError EFBErrorMapper::FromNativeCode(EEFBService Service, int32 NativeCode, const FString& NativeMessage, bool bIsWrite)
{
	if (NativeCode == 0)
	{
		return FEFBError::Ok(Service, false);
	}

	for (const EFBErrorMapperPrivate::FNativeErrorRow& Row : EFBErrorMapperPrivate::NativeRows)
	{
		if (Row.Service == Service && Row.NativeCode == NativeCode)
		{
			FEFBError Err = FEFBError::Make(Service, Row.Code,
				NativeMessage.IsEmpty() ? FString(Row.Name) : NativeMessage,
				Row.bRetryable, 0, FString(), Row.Name, false,
				bIsWrite && (FString(Row.Code) == EFBResultCodes::DeadlineExceeded || FString(Row.Code) == EFBResultCodes::Unavailable)
					? EEFBWriteOutcome::Unknown
					: EEFBWriteOutcome::NotApplied);
			Err.NativeCode = NativeCode;
			return Err;
		}
	}

	FEFBError Unknown = FEFBError::Make(Service, EFBResultCodes::Internal,
		NativeMessage.IsEmpty() ? FString::Printf(TEXT("Native error %d."), NativeCode) : NativeMessage,
		false, 0, FString(), FString(), false, EEFBWriteOutcome::NotApplied);
	Unknown.NativeCode = NativeCode;
	return Unknown;
}

FEFResult EFBErrorMapper::ToPlatformResult(const FEFBError& Error)
{
	if (Error.IsOk())
	{
		return FEFResult::Success(EFBResultSources::Firebase);
	}
	if (Error.HasCode(EFBResultCodes::NotFound))
	{
		return FEFResult::Failure(EFBResultSources::Firebase, EFPlatformResultCodes::NotFound, Error.Result.Message, false, Error.HttpStatus);
	}
	if (Error.HasCode(EFBResultCodes::Unauthenticated) || Error.HasCode(EFBResultCodes::NotSignedIn) || Error.HasCode(EFBResultCodes::SessionExpired))
	{
		return FEFResult::Failure(EFBResultSources::Firebase, EFPlatformResultCodes::NotSignedIn, Error.Result.Message, false, Error.HttpStatus);
	}
	return Error.Result;
}

TArray<FEFBErrorMappingEntry> EFBErrorMapper::GetAllErrorMappings()
{
	TArray<FEFBErrorMappingEntry> Entries;

	for (const EFBErrorMapperPrivate::FGoogleStatusRow& Row : EFBErrorMapperPrivate::GoogleStatuses)
	{
		FEFBErrorMappingEntry& Entry = Entries.AddDefaulted_GetRef();
		Entry.Service = EEFBService::Firestore;
		Entry.SourceKey = Row.GoogleStatus;
		Entry.NativeCode = 0;
		Entry.bHasNativeCode = false;
		Entry.NormalizedCode = Row.Code;
		Entry.bRetryable = Row.bRetryable;
	}

	for (const EFBErrorMapperPrivate::FAuthReasonRow& Row : EFBErrorMapperPrivate::AuthReasons)
	{
		FEFBErrorMappingEntry& Entry = Entries.AddDefaulted_GetRef();
		Entry.Service = EEFBService::Auth;
		Entry.SourceKey = Row.Reason;
		Entry.NativeCode = 0;
		Entry.bHasNativeCode = false;
		Entry.NormalizedCode = Row.Code;
		Entry.bRetryable = Row.bRetryable;
	}

	for (const EFBErrorMapperPrivate::FNativeErrorRow& Row : EFBErrorMapperPrivate::NativeRows)
	{
		FEFBErrorMappingEntry& Entry = Entries.AddDefaulted_GetRef();
		Entry.Service = Row.Service;
		Entry.SourceKey = Row.Name;
		Entry.NativeCode = Row.NativeCode;
		Entry.bHasNativeCode = true;
		Entry.NormalizedCode = Row.Code;
		Entry.bRetryable = Row.bRetryable;
	}

	return Entries;
}
