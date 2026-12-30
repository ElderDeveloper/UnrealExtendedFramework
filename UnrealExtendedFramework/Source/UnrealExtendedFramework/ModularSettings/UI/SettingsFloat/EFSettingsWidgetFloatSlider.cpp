// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsWidgetFloatSlider.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"


void UEFSettingsWidgetFloatSlider::NativeConstruct()
{
	Super::NativeConstruct();

	if (Slider)
	{
		Slider->OnValueChanged.AddUniqueDynamic(this, &UEFSettingsWidgetFloatSlider::OnValueChanged);
	}
}


void UEFSettingsWidgetFloatSlider::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	UpdateSliderBar();
}


void UEFSettingsWidgetFloatSlider::SettingsPreConstruct_Implementation()
{
	Super::SettingsPreConstruct_Implementation();

	if (ValueText)
	{
		FSlateFontInfo ValueTextFontInfo = ValueText->GetFont();
		ValueTextFontInfo.Size = ValueTextFontSize;
		ValueText->SetFont(FSlateFontInfo(ValueTextFontInfo));
	}
}


void UEFSettingsWidgetFloatSlider::OnValueChanged(float NewValue)
{
	SetValue(NewValue);
}


void UEFSettingsWidgetFloatSlider::SetValue(float NewValue)
{
	if (const UEFModularSettingsFloat* FloatSetting = Cast<UEFModularSettingsFloat>(GetTrackedSetting()))
	{
		const float TargetValue = FMath::GetMappedRangeValueClamped(FVector2D(FloatSetting->DisplayMin, FloatSetting->DisplayMax), FVector2D(FloatSetting->Min, FloatSetting->Max), NewValue);
		ChangeSetting([this, TargetValue](bool bApplyImmediately)
		{
			UEFModularSettingsLibrary::SetModularFloat(this, SettingsTag, TargetValue, SettingsSource, nullptr, bApplyImmediately);
		});
	}
}


void UEFSettingsWidgetFloatSlider::UpdateSliderBar()
{
	if (Slider)
	{
		if (const UEFModularSettingsFloat* FloatSetting = Cast<UEFModularSettingsFloat>(GetTrackedSetting()))
		{
			TGuardValue<bool> Refreshing(bIsRefreshing, true);

			// The range first: a device rule can move it.
			Slider->SetMinValue(FloatSetting->DisplayMin);
			Slider->SetMaxValue(FloatSetting->DisplayMax);

			const float DisplayValue = FloatSetting->ToDisplayValue(FCString::Atof(*FloatSetting->GetShownValue()));
			if (!FMath::IsNearlyEqual(Slider->GetValue(), DisplayValue, UE_KINDA_SMALL_NUMBER))
			{
				Slider->SetValue(DisplayValue);
			}

			if (ValueText)
			{
				if (bRemoveValueFractions)
				{
					ValueText->SetText(FText::AsNumber(FMath::RoundToInt(DisplayValue)));
				}
				else
				{
					FNumberFormattingOptions OneFractionFormat;
					OneFractionFormat.SetMinimumFractionalDigits(1);
					OneFractionFormat.SetMaximumFractionalDigits(1);

					ValueText->SetText(FText::AsNumber(DisplayValue, &OneFractionFormat));
				}
			}
		}
	}
}
