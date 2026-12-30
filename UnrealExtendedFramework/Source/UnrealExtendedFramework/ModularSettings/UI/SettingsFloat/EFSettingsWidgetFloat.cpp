// Copyright Moon Punch Games. All Rights Reserved.


#include "EFSettingsWidgetFloat.h"
#include "Components/SpinBox.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

void UEFSettingsWidgetFloat::NativeConstruct()
{
	Super::NativeConstruct();

	if (SpinBox)
	{
		SpinBox->OnValueChanged.AddUniqueDynamic(this, &UEFSettingsWidgetFloat::OnValueChanged);
	}
}

void UEFSettingsWidgetFloat::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	if (SpinBox)
	{
		if (const auto FloatSetting = Cast<UEFModularSettingsFloat>(ChangedSetting))
		{
			// The range first: a device rule can move it, and the box keeps its value inside.
			SpinBox->SetMinValue(FloatSetting->Min);
			SpinBox->SetMaxValue(FloatSetting->Max);
			SpinBox->SetMinSliderValue(FloatSetting->Min);
			SpinBox->SetMaxSliderValue(FloatSetting->Max);

			const float Shown = FCString::Atof(*FloatSetting->GetShownValue());
			if (!FMath::IsNearlyEqual(SpinBox->GetValue(), Shown, UE_KINDA_SMALL_NUMBER))
			{
				SpinBox->SetValue(Shown);
			}
		}
	}
}

void UEFSettingsWidgetFloat::OnValueChanged(float NewValue)
{
	ChangeSetting([this, NewValue](bool bApplyImmediately)
	{
		UEFModularSettingsLibrary::SetModularFloat(this, SettingsTag, NewValue, SettingsSource, nullptr, bApplyImmediately);
	});
}
