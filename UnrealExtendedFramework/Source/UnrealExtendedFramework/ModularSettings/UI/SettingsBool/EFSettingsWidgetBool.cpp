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
		CheckBox->SetIsChecked(UEFModularSettingsLibrary::GetModularBool(this, SettingsTag, SettingsSource));
		CheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &UEFSettingsWidgetBool::OnCheckStateChanged);
	}
}

void UEFSettingsWidgetBool::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	if (CheckBox)
	{
		if (const auto BoolSetting = Cast<UEFModularSettingsBool>(ChangedSetting))
		{
			CheckBox->SetIsChecked(BoolSetting->Value);
		}
	}
}

void UEFSettingsWidgetBool::OnCheckStateChanged(bool bIsChecked)
{
	UEFModularSettingsLibrary::SetModularBool(this, SettingsTag, bIsChecked, SettingsSource, nullptr, ConfirmationType == EEFSettingConfirmationType::Instant);
}
