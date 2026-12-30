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
