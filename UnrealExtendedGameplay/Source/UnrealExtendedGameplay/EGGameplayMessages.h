// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFFoundationVersion.h"
#include "NativeGameplayTags.h"
#include "UnrealExtendedGameplay/Animation/Events/EGAnimEventTypes.h"
#include "EGGameplayMessages.generated.h"

class AActor;

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
namespace EGGameplayMessages
{
	UNREALEXTENDEDGAMEPLAY_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(AnimNotify);
	UNREALEXTENDEDGAMEPLAY_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(MeleeHit);
}
#endif

/** One local trigger or window boundary per mesh dispatch. Receiver payloads stay local. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDGAMEPLAY_API FEGAnimNotifyMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Animation") TObjectPtr<AActor> Owner = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "Animation") FGameplayTag Tag;
	UPROPERTY(BlueprintReadOnly, Category = "Animation") EEGAnimEventPhase Phase = EEGAnimEventPhase::Trigger;
	UPROPERTY(BlueprintReadOnly, Category = "Animation") int32 WindowId = INDEX_NONE;
};

/** A confirmed contact. Damage policy and damage amounts are separate. A destroyed victim can already be gone. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDGAMEPLAY_API FEGMeleeHitMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Combat") TObjectPtr<AActor> Attacker = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") TWeakObjectPtr<AActor> Target;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") FGameplayTag WindowTag;
	UPROPERTY(BlueprintReadOnly, Category = "Combat") int32 WindowId = INDEX_NONE;
};
