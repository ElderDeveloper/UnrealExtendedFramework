// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsList.h"

#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

UEFModularSettingsBase* EFSettingsList::Find(const FList& Settings, const FList& LocalSettings, const FGameplayTag& Tag)
{
	if (!Tag.IsValid())
	{
		return nullptr;
	}

	for (const FList* List : { &Settings, &LocalSettings })
	{
		for (UEFModularSettingsBase* Setting : *List)
		{
			if (Setting && Setting->SettingTag == Tag)
			{
				return Setting;
			}
		}
	}
	return nullptr;
}

TArray<UEFModularSettingsBase*> EFSettingsList::GetAll(const FList& Settings, const FList& LocalSettings)
{
	TArray<UEFModularSettingsBase*> All;
	TSet<FGameplayTag> Seen;
	for (const FList* List : { &Settings, &LocalSettings })
	{
		for (UEFModularSettingsBase* Setting : *List)
		{
			if (Setting && Setting->SettingTag.IsValid() && !Seen.Contains(Setting->SettingTag))
			{
				Seen.Add(Setting->SettingTag);
				All.Add(Setting);
			}
		}
	}
	return All;
}

TArray<UEFModularSettingsBase*> EFSettingsList::GetByCategory(const FList& Settings, const FList& LocalSettings, const FName Category)
{
	return GetAll(Settings, LocalSettings).FilterByPredicate([Category](const UEFModularSettingsBase* Setting)
	{
		return Setting->ConfigCategory == Category;
	});
}

bool EFSettingsList::TakeDefinitionState(UEFModularSettingsBase& Setting, const FString& CurrentValue, const TArray<FString>& LockedOptions)
{
	UEFModularSettingsMultiSelect* MultiSelect = Cast<UEFModularSettingsMultiSelect>(&Setting);

	// The locks go first when they allow the value, because the old ones may still refuse it. Otherwise they go last:
	// an option that was locked after it was chosen stays chosen.
	const bool bLocksFirst = !LockedOptions.Contains(CurrentValue);
	if (MultiSelect && bLocksFirst)
	{
		MultiSelect->SetLockedOptions(LockedOptions);
	}

	const bool bChanged = !CurrentValue.IsEmpty() && Setting.GetValueAsString() != CurrentValue;
	if (bChanged)
	{
		Setting.SetValueFromString(CurrentValue);
		Setting.RefreshAndApply();
		Setting.SaveCurrentValue();
	}

	if (MultiSelect && !bLocksFirst)
	{
		MultiSelect->SetLockedOptions(LockedOptions);
	}
	return bChanged;
}

void EFSettingsList::EndPlay(const TArray<UEFModularSettingsBase*>& Settings, const EEndPlayReason::Type Reason)
{
	if (Reason != EEndPlayReason::LevelTransition)
	{
		for (UEFModularSettingsBase* Setting : Settings)
		{
			Setting->OnUnregistered();
		}
	}
}

bool FEFPendingSettingChanges::Request(UEFModularSettingsBase& Setting, FString NewValue)
{
	// By value: the caller may hand over an entry of the option list, which CanChangeTo can rebuild.
	if (!Setting.CanChangeTo(NewValue))
	{
		return false;
	}

	if (Setting.AreValuesEqual(Setting.GetValueAsString(), NewValue))
	{
		Waiting.Remove(Setting.SettingTag);
	}
	else
	{
		Waiting.Add(Setting.SettingTag, MoveTemp(NewValue));
	}
	return true;
}

void FEFPendingSettingChanges::Apply(TFunctionRef<UEFModularSettingsBase*(const FGameplayTag&)> FindSetting, TFunctionRef<bool(const FGameplayTag&, const FString&)> Update)
{
	// Moved out first: a listener that hears of one change may ask for another.
	const TMap<FGameplayTag, FString> Changes = MoveTemp(Waiting);
	Waiting.Reset();

	TMap<FGameplayTag, FString> Replaced;
	for (const TPair<FGameplayTag, FString>& Change : Changes)
	{
		const UEFModularSettingsBase* Setting = FindSetting(Change.Key);
		const FString Before = Setting ? Setting->GetValueAsString() : FString();
		if (Setting && Update(Change.Key, Change.Value))
		{
			Replaced.Add(Change.Key, Before);
		}
	}
	Previous = MoveTemp(Replaced);
}

TArray<FGameplayTag> FEFPendingSettingChanges::Revert()
{
	TArray<FGameplayTag> Tags;
	Waiting.GenerateKeyArray(Tags);
	Waiting.Reset();
	return Tags;
}

void FEFPendingSettingChanges::RevertToPrevious(TFunctionRef<bool(const FGameplayTag&, const FString&)> Update)
{
	const TMap<FGameplayTag, FString> Values = MoveTemp(Previous);
	Previous.Reset();
	for (const TPair<FGameplayTag, FString>& Value : Values)
	{
		Update(Value.Key, Value.Value);
	}
}
