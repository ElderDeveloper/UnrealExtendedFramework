// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBTypes.h"
#include "EFBAdminTypes.generated.h"

/** Admin representation of a Firebase Auth user record (§9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBAdminUserRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	FString Uid;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	FString Email;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	bool bEmailVerified = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	FString PhotoUrl;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	FString PhoneNumber;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	bool bDisabled = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	FString CustomClaimsJson;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	int64 ValidSinceSeconds = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	int64 CreatedAtMs = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	int64 LastLoginAtMs = 0;
};

/** Parameters for creating a user via Admin Auth (§9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBAdminCreateUserRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString Uid;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString Email;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bEmailVerified = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString Password;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString PhotoUrl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString PhoneNumber;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bDisabled = false;
};

/** Parameters for updating a user via Admin Auth (§9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBAdminUpdateUserRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString Uid;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bSetEmail = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString Email;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bSetEmailVerified = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bEmailVerified = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bSetPassword = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString Password;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bSetDisplayName = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bSetPhotoUrl = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString PhotoUrl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bSetDisabled = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bDisabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bSetCustomClaims = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	FString CustomClaimsJson;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	bool bSetValidSince = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Auth")
	int64 ValidSinceSeconds = 0;
};

/** Page of users returned by Admin Auth ListUsers (§9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBAdminListUsersResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	TArray<FEFBAdminUserRecord> Users;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Auth")
	FString NextPageToken;
};

/** FCM HTTP v1 outgoing message specification (§9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBAdminMessage
{
	GENERATED_BODY()

	/** Target installation ID or registration token (mutually exclusive with Topic and Condition). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	FString TargetTokenOrInstallationId;

	/** Target topic name (without /topics/ prefix). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	FString Topic;

	/** Boolean topic condition expression (e.g. "'news' in topics && 'en' in topics"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	FString Condition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	FString NotificationTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	FString NotificationBody;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	FString NotificationImageUrl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	TMap<FString, FString> Data;

	/** Optional raw JSON object merged under "android". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	FString AndroidOverrideJson;

	/** Optional raw JSON object merged under "apns". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	FString ApnsOverrideJson;

	/** Optional raw JSON object merged under "webpush". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	FString WebpushOverrideJson;

	/** Validate the message without actually delivering it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Messaging")
	bool bValidateOnly = false;
};

/** Result of listing FCM topic subscriptions for a registration (§9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBTopicSubscriptionList
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Messaging")
	TArray<FString> Topics;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|Messaging")
	FString NextPageToken;
};

/** Remote Config template payload + ETag (§9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBRemoteConfigTemplate
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|RemoteConfig")
	FString TemplateJson;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|RemoteConfig")
	FString ETag;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|RemoteConfig")
	FString VersionNumber;
};

/** Remote Config template version metadata (§9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBRemoteConfigVersion
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|RemoteConfig")
	FString VersionNumber;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|RemoteConfig")
	FString UpdateTime;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|RemoteConfig")
	FString Description;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Admin|RemoteConfig")
	bool bIsLegacy = false;
};

/** Context passed into server-side Remote Config local condition evaluation (§9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBServerConfigEvalContext
{
	GENERATED_BODY()

	/** Stable user/player identifier hashed with the condition seed for percent conditions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|RemoteConfig")
	FString RandomizationId;

	/** Custom signals matched by customSignal conditions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|RemoteConfig")
	TMap<FString, FString> CustomSignals;
};

/** Server-side GA4 Measurement Protocol event (§8.9, §9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASEADMIN_API FEFBAdminAnalyticsEvent
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Analytics")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Admin|Analytics")
	TMap<FString, FString> Params;
};
