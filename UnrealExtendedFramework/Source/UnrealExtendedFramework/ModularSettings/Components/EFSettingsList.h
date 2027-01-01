// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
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

	/**
	 * Tells the settings that they go (OnUnregistered). Not on the way to another map, where the next component brings the
	 * same values and the screen would show the change in between.
	 */
	void EndPlay(const TArray<UEFModularSettingsBase*>& Settings, EEndPlayReason::Type Reason);
}

/**
 * Changes that wait until the player confirms them, as a settings row makes them that is set to "Apply On Confirm".
 *
 * They wait here and not on the setting. Its value replicates, is saved and is read by gameplay, so it stays the one in
 * effect until the change is applied. A row shows UEFModularSettingsBase::GetShownValue.
 */
struct FEFPendingSettingChanges
{
	/** Takes a change the setting accepts. Asking for the value in effect again takes the waiting change back. */
	bool Request(UEFModularSettingsBase& Setting, FString NewValue);

	/** A change that is made at once replaces one that waits. */
	void Forget(const FGameplayTag& Tag) { Waiting.Remove(Tag); }

	const FString* Find(const FGameplayTag& Tag) const { return Waiting.Find(Tag); }
	bool IsEmpty() const { return Waiting.IsEmpty(); }

	/** Recheck the complete batch, including rows removed since it was staged. */
	bool Validate(TFunctionRef<UEFModularSettingsBase*(const FGameplayTag&)> FindSetting) const;

	/** Update consumes accepted changes via Forget before notifying listeners. Refused drafts stay editable. */
	void Apply(TFunctionRef<UEFModularSettingsBase*(const FGameplayTag&)> FindSetting, TFunctionRef<bool(const FGameplayTag&, const FString&)> Update);

	/** Drops every waiting change. Returns the settings that had one. */
	TArray<FGameplayTag> Revert();

	/** Undoes the last Apply with Update. */
	void RevertToPrevious(TFunctionRef<bool(const FGameplayTag&, const FString&)> Update);

private:
	bool bApplying = false;
	TMap<FGameplayTag, FString> Waiting;
	TMap<FGameplayTag, FString> Previous;
};
