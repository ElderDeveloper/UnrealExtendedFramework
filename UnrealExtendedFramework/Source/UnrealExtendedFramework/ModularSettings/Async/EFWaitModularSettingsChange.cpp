// Copyright Moon Punch Games. All Rights Reserved.

#include "EFWaitModularSettingsChange.h"
#include "ModularSettings/Settings/EFModularSettingsBase.h"

UEFWaitModularSettingsChange* UEFWaitModularSettingsChange::WaitForModularSettingsChange(UObject* WorldContextObject, FGameplayTag SettingTag)
{
	auto* Node = NewObject<UEFWaitModularSettingsChange>();
	Node->SettingTag = SettingTag;
	Node->WorldContextObject = WorldContextObject;
	return Node;
}

void UEFWaitModularSettingsChange::ReceiveChange(UEFModularSettingsBase* ChangedSetting)
{
	if (ChangedSetting && ChangedSetting->SettingTag == SettingTag)
	{
		OnTriggered.Broadcast(ChangedSetting);
	}
}
