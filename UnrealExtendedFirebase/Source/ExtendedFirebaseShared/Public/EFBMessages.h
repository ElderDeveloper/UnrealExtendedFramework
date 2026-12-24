// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBTypes.h"
#include "Status/EFServiceStatus.h"
#include "EFBMessages.generated.h"

/**
 * Message bus payloads for Extended.Firebase.* channels (§10.2).
 *
 * Security rule (§2.3 rule 10): no payload ever carries a token, key, secret, uid, email address
 * or installation id because forwarded channels become analytics events.
 */

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBAppInitializedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	FString AppName;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	FString Environment;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	EEFBActiveBackend Backend = EEFBActiveBackend::None;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	FString ProjectId;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBAppFailedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	FString AppName;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	FString ReasonCode;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBServiceStateMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	EEFBService Service = EEFBService::App;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	EEFServiceState OldState = EEFServiceState::Unavailable;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	EEFServiceState NewState = EEFServiceState::Unavailable;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBAuthStateMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	FString ProviderId;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	bool bIsAnonymous = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	EEFBAuthStateReason Reason = EEFBAuthStateReason::Unknown;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBTokenRefreshedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	FDateTime ExpirationTimeUtc;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBRemoteConfigUpdatedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	TArray<FString> UpdatedKeys;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBRemoteConfigActivatedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	bool bChanged = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBAppCheckTokenMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	FDateTime ExpirationTimeUtc;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBMessagingRegisteredMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	bool bRegistered = true;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBMessagingReceivedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messages")
	FEFBRemoteMessage Message;
};
