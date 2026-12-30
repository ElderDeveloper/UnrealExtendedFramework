// Copyright Moon Punch Games. All Rights Reserved.


#include "EFSettingsWidgetMultiSelectStepper.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

void UEFSettingsWidgetMultiSelectStepper::NativeConstruct()
{
	Super::NativeConstruct();

	if (PreviousButton)
	{
		PreviousButton->OnClicked.AddUniqueDynamic(this, &UEFSettingsWidgetMultiSelectStepper::OnPreviousClicked);
	}

	if (NextButton)
	{
		NextButton->OnClicked.AddUniqueDynamic(this, &UEFSettingsWidgetMultiSelectStepper::OnNextClicked);
	}
}

void UEFSettingsWidgetMultiSelectStepper::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	UpdateText(ChangedSetting);
}

void UEFSettingsWidgetMultiSelectStepper::SettingsPreConstruct_Implementation()
{
	Super::SettingsPreConstruct_Implementation();
	
	if (ValueText)
	{
		FSlateFontInfo ValueTextFontInfo = ValueText->GetFont();
		ValueTextFontInfo.Size = ValueTextFontSize;
		ValueText->SetFont(FSlateFontInfo(ValueTextFontInfo));
		
		ValueText->SetText(FText::FromString("0"));
	}
}

void UEFSettingsWidgetMultiSelectStepper::OnPreviousClicked()
{
	Step(-1);
}

void UEFSettingsWidgetMultiSelectStepper::OnNextClicked()
{
	Step(1);
}

void UEFSettingsWidgetMultiSelectStepper::Step(int32 Amount)
{
	ChangeSetting([this, Amount](bool bApplyImmediately)
	{
		UEFModularSettingsLibrary::AdjustModularIndex(this, SettingsTag, Amount, true, SettingsSource, nullptr, bApplyImmediately);
	});
}

void UEFSettingsWidgetMultiSelectStepper::UpdateText(const UEFModularSettingsBase* Setting)
{
	if (ValueText)
	{
		if (const auto MultiSelectSetting = Cast<UEFModularSettingsMultiSelect>(Setting))
		{
			const int32 ShownIndex = MultiSelectSetting->GetShownIndex();
			if (MultiSelectSetting->IsIndexLocked(ShownIndex))
			{
				ValueText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.5f))); // Dimmed
			}
			else
			{
				ValueText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
			}

			ValueText->SetText(GetOptionLabel(*MultiSelectSetting, ShownIndex));
		}
	}
}
