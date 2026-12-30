// Copyright Moon Punch Games. All Rights Reserved.


#include "EFSettingsWidgetBoolStepper.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

void UEFSettingsWidgetBoolStepper::NativeConstruct()
{
	Super::NativeConstruct();

	if (PreviousButton)
	{
		PreviousButton->OnClicked.AddUniqueDynamic(this, &UEFSettingsWidgetBoolStepper::OnButtonClicked);
	}

	if (NextButton)
	{
		NextButton->OnClicked.AddUniqueDynamic(this, &UEFSettingsWidgetBoolStepper::OnButtonClicked);
	}

	if (!GetTrackedSetting())
	{
		UpdateText(false);
	}
}

void UEFSettingsWidgetBoolStepper::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	if (const auto BoolSetting = Cast<UEFModularSettingsBool>(ChangedSetting))
	{
		UpdateText(BoolSetting->GetShownValue().ToBool());
	}
}

void UEFSettingsWidgetBoolStepper::SettingsPreConstruct_Implementation()
{
	Super::SettingsPreConstruct_Implementation();
	
	if (ValueText)
	{
		FSlateFontInfo ValueTextFontInfo = ValueText->GetFont();
		ValueTextFontInfo.Size = ValueTextFontSize;
		ValueText->SetFont(FSlateFontInfo(ValueTextFontInfo));

		ValueText->SetText(DisabledText);
	}
}

void UEFSettingsWidgetBoolStepper::OnButtonClicked()
{
	const UEFModularSettingsBase* Setting = GetTrackedSetting();
	if (!Setting)
	{
		return;
	}

	// Toggle the value on screen
	const bool bNewValue = !Setting->GetShownValue().ToBool();
	ChangeSetting([this, bNewValue](bool bApplyImmediately)
	{
		UEFModularSettingsLibrary::SetModularBool(this, SettingsTag, bNewValue, SettingsSource, nullptr, bApplyImmediately);
	});
}

void UEFSettingsWidgetBoolStepper::UpdateText(bool bValue)
{
	if (ValueText)
	{
		ValueText->SetText(bValue ? EnabledText : DisabledText);
	}
}
