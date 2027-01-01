// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFFoundationVersion.h"
#include "GameplayAbilitySpec.h"
#include "NativeGameplayTags.h"
#include "EGASMessages.generated.h"

class AActor;

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
namespace EGASMessages
{
	UNREALEXTENDEDGAS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(AbilityGranted);
	UNREALEXTENDEDGAS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(AbilityEnded);
}
#endif

/** A spec was granted on the authority. Activation, cost and commit are independent. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDGAS_API FEGASAbilityGrantedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Abilities") TObjectPtr<AActor> Owner = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "Abilities") FGameplayAbilitySpecHandle Handle;
	UPROPERTY(BlueprintReadOnly, Category = "Abilities") int32 Level = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Abilities") FGameplayTagContainer AssetTags;
};

/** A single authority-side ability end, including cancellation. It does not imply a commit. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDGAS_API FEGASAbilityEndedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Abilities") TObjectPtr<AActor> Owner = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "Abilities") FName AbilityClass = NAME_None;
	UPROPERTY(BlueprintReadOnly, Category = "Abilities") FGameplayTagContainer AssetTags;
};
