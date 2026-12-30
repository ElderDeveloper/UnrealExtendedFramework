// Copyright Moon Punch Games. All Rights Reserved.


#include "EFSettingsWidgetMultiSelect.h"
#include "Components/ComboBoxString.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

void UEFSettingsWidgetMultiSelect::NativeConstruct()
{
	Super::NativeConstruct();

	if (ComboBox)
	{
		RefreshOptions();
		ComboBox->OnSelectionChanged.AddUniqueDynamic(this, &UEFSettingsWidgetMultiSelect::OnSelectionChanged);
	}
}

void UEFSettingsWidgetMultiSelect::RefreshOptions()
{
	if (!ComboBox || bIsRefreshingOptions) return;
	TGuardValue<bool> Refreshing(bIsRefreshingOptions, true);
	VisibleValues.Reset();
	ComboBox->ClearOptions();
	const auto* Setting = Cast<UEFModularSettingsMultiSelect>(
		UEFModularSettingsLibrary::GetModularSetting(this, SettingsTag, SettingsSource));
	if (!Setting) return;

	int32 VisibleSelection = INDEX_NONE;
	for (int32 Index : Setting->GetOfferedIndices())
	{
		FString Label = Setting->DisplayNames.IsValidIndex(Index)
			? Setting->DisplayNames[Index].ToString() : Setting->Values[Index];
		if (Setting->IsIndexLocked(Index))
			Label = FText::Format(NSLOCTEXT("EFSettings", "LockedOption", "{0} (Locked)"), FText::FromString(Label)).ToString();
		const FString Base = Label;
		for (int32 Ordinal = 2; ComboBox->FindOptionIndex(Label) != INDEX_NONE; ++Ordinal)
			Label = FString::Printf(TEXT("%s (%d)"), *Base, Ordinal);
		if (Index == Setting->SelectedIndex) VisibleSelection = VisibleValues.Num();
		VisibleValues.Add(Setting->Values[Index]);
		ComboBox->AddOption(Label);
	}
	if (VisibleSelection != INDEX_NONE) ComboBox->SetSelectedIndex(VisibleSelection);
}

void UEFSettingsWidgetMultiSelect::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	if (ComboBox)
	{
		if (const auto MultiSelectSetting = Cast<UEFModularSettingsMultiSelect>(ChangedSetting))
		{
			// Always refresh options to catch lock state changes
			RefreshOptions();
		}
	}
}

void UEFSettingsWidgetMultiSelect::OnSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	if (bIsRefreshingOptions || !ComboBox)
	{
		return;
	}

	const int32 VisibleIndex = ComboBox->FindOptionIndex(SelectedItem);
	const auto* Setting = Cast<UEFModularSettingsMultiSelect>(
		UEFModularSettingsLibrary::GetModularSetting(this, SettingsTag, SettingsSource));
	if (!Setting || !VisibleValues.IsValidIndex(VisibleIndex)) { RefreshOptions(); return; }
	const int32 Index = Setting->Values.IndexOfByPredicate([&](const FString& Value)
	{
		return Value.Equals(VisibleValues[VisibleIndex], ESearchCase::CaseSensitive);
	});
	if (!Setting->IsIndexOffered(Index) || Setting->IsIndexLocked(Index) ||
		!UEFModularSettingsLibrary::SetModularSelectedIndex(this, SettingsTag, Index, SettingsSource, nullptr,
			ConfirmationType == EEFSettingConfirmationType::Instant))
	{
		RefreshOptions();
	}
}
