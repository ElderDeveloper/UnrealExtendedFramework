// Copyright Moon Punch Games. All Rights Reserved.
#include "EFSettingsWidgetStepper.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

void UEFSettingsWidgetStepper::NativeConstruct()
{
	Super::NativeConstruct();

	if (PreviousButton)
	{
		PreviousButton->OnClicked.AddUniqueDynamic(this, &UEFSettingsWidgetStepper::OnPreviousClicked);
	}

	if (NextButton)
	{
		NextButton->OnClicked.AddUniqueDynamic(this, &UEFSettingsWidgetStepper::OnNextClicked);
	}
}

void UEFSettingsWidgetStepper::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	UpdateText(ChangedSetting);
}

void UEFSettingsWidgetStepper::SettingsPreConstruct_Implementation()
{
	Super::SettingsPreConstruct_Implementation();

	if (ValueText)
	{
		FSlateFontInfo ValueTextFontInfo = ValueText->GetFont();
		ValueTextFontInfo.Size = ValueTextFontSize;
		ValueText->SetFont(FSlateFontInfo(ValueTextFontInfo));

		ValueText->SetText(FText::FromString(""));
	}
}

void UEFSettingsWidgetStepper::OnPreviousClicked()
{
	Step(-1);
}

void UEFSettingsWidgetStepper::OnNextClicked()
{
	Step(1);
}

void UEFSettingsWidgetStepper::Step(int32 Amount)
{
	const UEFModularSettingsBase* Setting = GetTrackedSetting();
	if (Setting && Setting->IsA<UEFModularSettingsBool>())
	{
		const bool bNewValue = !Setting->GetShownValue().ToBool();
		ChangeSetting([this, bNewValue](bool bApplyImmediately)
		{
			UEFModularSettingsLibrary::SetModularBool(this, SettingsTag, bNewValue, SettingsSource, nullptr, bApplyImmediately);
		});
	}
	else if (Setting && Setting->IsA<UEFModularSettingsMultiSelect>())
	{
		ChangeSetting([this, Amount](bool bApplyImmediately)
		{
			UEFModularSettingsLibrary::AdjustModularIndex(this, SettingsTag, Amount, true, SettingsSource, nullptr, bApplyImmediately);
		});
	}
}


void UEFSettingsWidgetStepper::UpdateText(const UEFModularSettingsBase* Setting)
{
	if (!ValueText || !Setting)
	{
		return;
	}

	if (const auto BoolSetting = Cast<UEFModularSettingsBool>(Setting))
	{
		ValueText->SetText(BoolSetting->GetShownValue().ToBool() ? EnabledText : DisabledText);
	}
	else if (const auto MultiSelectSetting = Cast<UEFModularSettingsMultiSelect>(Setting))
	{
		ValueText->SetText(MultiSelectSetting->GetOptionText(MultiSelectSetting->GetShownIndex()));
	}
}
