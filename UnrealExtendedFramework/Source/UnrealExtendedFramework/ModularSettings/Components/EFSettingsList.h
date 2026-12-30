// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

class UEFModularSettingsBase;

/**
 * What the player and the world settings component share.
 *
 * Each keeps two lists. Settings is replicated: the server fills it, and a client's copy is the server's, so anything a
 * client adds to it is gone with the next update. The settings a client builds itself, from the replicated definitions,
 * are therefore kept in LocalSettings.
 */
namespace EFSettingsList
{
	using FList = TArray<TObjectPtr<UEFModularSettingsBase>>;

	/**
	 * The setting with this tag: a replicated one first, then one that was built here. A replicated setting whose tag
	 * comes from its asset has none on a client (only the value replicates), and is skipped.
	 */
	UEFModularSettingsBase* Find(const FList& Settings, const FList& LocalSettings, const FGameplayTag& Tag);

	/** Every setting once, by the same order. */
	TArray<UEFModularSettingsBase*> GetAll(const FList& Settings, const FList& LocalSettings);

	/** Every setting of a category once. */
	TArray<UEFModularSettingsBase*> GetByCategory(const FList& Settings, const FList& LocalSettings, FName Category);

	/**
	 * Brings a setting to the state its replicated definition describes, and applies the value. An empty value says
	 * nothing about it. Returns whether the value changed.
	 */
	bool TakeDefinitionState(UEFModularSettingsBase& Setting, const FString& CurrentValue, const TArray<FString>& LockedOptions);
}
