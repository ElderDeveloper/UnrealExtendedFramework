// Copyright Moon Punch Games. All Rights Reserved.


#include "EFSettingsWidgetBool.h"
#include "Components/CheckBox.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

void UEFSettingsWidgetBool::NativeConstruct()
{
	Super::NativeConstruct();

	if (CheckBox)
	{
		CheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &UEFSettingsWidgetBool::OnCheckStateChanged);
	}
}

void UEFSettingsWidgetBool::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	if (CheckBox)
	{
		if (const auto BoolSetting = Cast<UEFModularSettingsBool>(ChangedSetting))
		{
			CheckBox->SetIsChecked(BoolSetting->GetShownValue().ToBool());
		}
	}
}

void UEFSettingsWidgetBool::OnCheckStateChanged(bool bIsChecked)
{
	ChangeSetting([this, bIsChecked](bool bApplyImmediately)
	{
		UEFModularSettingsLibrary::SetModularBool(this, SettingsTag, bIsChecked, SettingsSource, nullptr, bApplyImmediately);
	});
}
