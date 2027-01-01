// Copyright Csaba Molnar, Daniel Butum. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFFoundationVersion.h"
#include "NativeGameplayTags.h"
#include "EGQuestTypes.h"
#include "EGQuestFactsSubsystem.h"
#include "EGQuestMessages.generated.h"

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
namespace EGQuestMessages
{
	UNREALEXTENDEDQUEST_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(FactChanged);
	UNREALEXTENDEDQUEST_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Directive);
	UNREALEXTENDEDQUEST_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayNotify);
	UNREALEXTENDEDQUEST_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(RunChanged);
}
#endif

/** Authoritative run identity and revision. Consult the audience-specific projection for objectives. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDQUEST_API FEGQuestRunChangedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Quest") FGuid RunId;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") int32 Revision = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") EEGQuestLifecycleState LifecycleState = EEGQuestLifecycleState::Inactive;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") bool bPrivate = false;
};

/** An authoritative invalidation. Query the store with a player to read private facts. No stable player IDs are sent. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDQUEST_API FEGQuestFactChangedMessage
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<UEGQuestFactsSubsystem> Store = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") FGameplayTag Tag;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") EEGQuestFactScope Scope = EEGQuestFactScope::World;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") TObjectPtr<APlayerState> Player = nullptr;
};

/** Committed stage directive. Roles are authored slot names, with no bound actors or player identifiers. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDQUEST_API FEGQuestDirectiveMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Quest") FGuid RunId;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") FEGQuestDirective Directive;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") EEGQuestDirectivePhase Phase = EEGQuestDirectivePhase::Activate;
};

/** A graph event emitted after projection. The tag is data and never selects the channel. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDQUEST_API FEGQuestGameplayNotifyMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Quest") FGuid RunId;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") FGameplayTag NotifyTag;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") float Magnitude = 0.f;
};
