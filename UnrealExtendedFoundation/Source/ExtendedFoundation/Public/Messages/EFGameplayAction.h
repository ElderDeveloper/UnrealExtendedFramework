// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "NativeGameplayTags.h"
#include "EFGameplayAction.generated.h"

class AActor;
class UWorld;

/** One typed channel for confirmed actions. ActionTag identifies the outcome inside the payload. */
namespace EFGameplayActions
{
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Channel);
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(InteractionCompleted);
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(PlacementApplied);
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(AbilityCommitted);
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(EnemyKilled);
	EXTENDEDFOUNDATION_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(ItemCollected);
}

/** A local notification from the authority after gameplay has confirmed an outcome. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFGameplayAction
{
	GENERATED_BODY()

	/** The outcome, e.g. Extended.Action.ItemCollected. Projects can define additional tags. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
	FGameplayTag ActionTag;

	/** The actor responsible for the action, typically a pawn, controller or player state. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
	TObjectPtr<AActor> Instigator = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
	TObjectPtr<AActor> Target = nullptr;

	/** Source identity such as an interaction ID, placement mode, ability asset tags or item type. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
	FGameplayTagContainer SourceTags;

	/** Optional stable key for distinct targets, items or other game-specific context. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
	FName ContextName = NAME_None;

	/** Positive amount, e.g. the number of items added to an inventory. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action", meta = (ClampMin = "0.0"))
	float Magnitude = 1.0f;

	/** Stable stream ID for actions that can be retried. Supply a positive sequence with this ID. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
	FName PublisherId = NAME_None;

	/** Monotonically increasing within PublisherId. Reuse the same number on a retry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action", meta = (ClampMin = "0"))
	int64 Sequence = 0;

	/** Call at both ends because the generic message bus also accepts arbitrary payloads. */
	bool IsValidForWorld(const UWorld* World) const;

	/** Dispatch synchronously in the instigator's game instance. No network request is made. */
	bool Publish() const;

	/** As Publish, with an optional Blueprint/native producer for local development tools. */
	bool PublishFrom(const UObject* Source) const;
};
