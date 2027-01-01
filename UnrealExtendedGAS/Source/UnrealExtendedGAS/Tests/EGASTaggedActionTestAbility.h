// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "EGASGameplayAbility.h"
#include "Messages/EFGameplayAction.h"
#include "EGASTaggedActionTestAbility.generated.h"

/** Constructor-only asset tags for commit/end automation. Never mutate a project ability CDO. */
UCLASS(Abstract, Transient, NotBlueprintable, HideDropdown)
class UEGASTaggedActionTestAbility : public UEGASGameplayAbility
{
	GENERATED_BODY()

public:
	UEGASTaggedActionTestAbility(const FObjectInitializer& Initializer) : Super(Initializer)
	{
		FGameplayTagContainer Tags;
		Tags.AddTag(EFGameplayActions::ItemCollected);
		Tags.AddTag(EFGameplayActions::EnemyKilled);
		SetAssetTags(Tags);
	}
};
