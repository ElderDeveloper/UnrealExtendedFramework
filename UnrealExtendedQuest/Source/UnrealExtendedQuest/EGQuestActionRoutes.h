// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "EGQuestActionRoutes.generated.h"

struct FEFGameplayAction;

UENUM(BlueprintType)
enum class EEGQuestActionAudience : uint8
{
	/** Only private quests on the responsible player's host. */
	Instigator,
	/** Shared quests in the same world. */
	Shared
};

USTRUCT(BlueprintType)
struct UNREALEXTENDEDQUEST_API FEGQuestActionRoute
{
	GENERATED_BODY()

	/** Exact outcome to accept, e.g. Extended.Action.AbilityCommitted. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	FGameplayTag ActionTag;

	/** Optional exact match on one source tag, e.g. Ability.Dash. Empty accepts any source. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	FGameplayTag SourceTag;

	/** Event seen by quest trackers, e.g. Quest.Event.DashUsed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	FGameplayTag QuestEventTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	EEGQuestActionAudience Audience = EEGQuestActionAudience::Instigator;

	/** The runtime, inspector and pre-PIE preview must agree on exact source membership. */
	bool Matches(FGameplayTag InAction, const FGameplayTagContainer& InSources) const
	{
		return ActionTag.MatchesTagExact(InAction) && QuestEventTag.IsValid() &&
			(!SourceTag.IsValid() || InSources.HasTagExact(SourceTag));
	}
};

/** Share this asset between player and world hosts. The first matching route determines the audience. */
UCLASS(BlueprintType, meta = (DisplayName = "Quest Gameplay Action Routes"))
class UNREALEXTENDEDQUEST_API UEGQuestActionRoutes : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Place specific rules above broad ones. A single action picks at most one rule in this asset. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest", meta = (TitleProperty = "QuestEventTag"))
	TArray<FEGQuestActionRoute> Routes;

	const FEGQuestActionRoute* FindRoute(const FEFGameplayAction& Action) const;
};
