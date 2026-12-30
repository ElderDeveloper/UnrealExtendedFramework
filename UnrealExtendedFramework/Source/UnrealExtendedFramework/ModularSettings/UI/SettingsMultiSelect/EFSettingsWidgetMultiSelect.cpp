// Copyright Moon Punch Games. All Rights Reserved.


#include "EFSettingsWidgetMultiSelect.h"
#include "Components/ComboBoxString.h"
#include "Internationalization/TextLocalizationManager.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

void UEFSettingsWidgetMultiSelect::NativeConstruct()
{
	Super::NativeConstruct();

	if (ComboBox)
	{
		ComboBox->OnSelectionChanged.AddUniqueDynamic(this, &UEFSettingsWidgetMultiSelect::OnSelectionChanged);
	}

	// The box keeps plain strings, which do not follow a change of the language.
	if (!TextRevisionHandle.IsValid())
	{
		TextRevisionHandle = FTextLocalizationManager::Get().OnTextRevisionChangedEvent.AddUObject(this, &UEFSettingsWidgetMultiSelect::RefreshOptions);
	}
}

void UEFSettingsWidgetMultiSelect::NativeDestruct()
{
	FTextLocalizationManager::Get().OnTextRevisionChangedEvent.Remove(TextRevisionHandle);
	TextRevisionHandle.Reset();
	Super::NativeDestruct();
}

void UEFSettingsWidgetMultiSelect::RefreshOptions()
{
	if (!ComboBox) return;

	// The box reports the selection it is given as a change of the player's.
	TGuardValue<bool> Refreshing(bIsRefreshing, true);
	VisibleValues.Reset();

	const auto* Setting = Cast<UEFModularSettingsMultiSelect>(GetTrackedSetting());
	TArray<int32> Indices;
	int32 VisibleSelection = INDEX_NONE;
	if (Setting)
	{
		// The option in effect is listed even when this device hides it, or the box would be blank.
		const int32 ShownIndex = Setting->GetShownIndex();
		Indices = Setting->GetOfferedIndices();
		if (ShownIndex != INDEX_NONE && !Indices.Contains(ShownIndex))
		{
			Indices.Add(ShownIndex);
			Indices.Sort();
		}
		VisibleSelection = Indices.Find(ShownIndex);
	}

	TArray<FString> Labels;
	for (const int32 Index : Indices)
	{
		// Two options can read the same (two equal audio devices), and the box finds an option by its text.
		const FString Base = GetOptionLabel(*Setting, Index).ToString();
		FString Label = Base;
		for (int32 Ordinal = 2; Labels.Contains(Label); ++Ordinal)
		{
			Label = FString::Printf(TEXT("%s (%d)"), *Base, Ordinal);
		}
		Labels.Add(Label);
		VisibleValues.Add(Setting->Values[Index]);
	}

	// An open list stays as it is when nothing in it has changed.
	bool bKeepList = VisibleSelection != INDEX_NONE && ComboBox->GetOptionCount() == Labels.Num();
	for (int32 Position = 0; bKeepList && Position < Labels.Num(); ++Position)
	{
		bKeepList = ComboBox->GetOptionAtIndex(Position).Equals(Labels[Position], ESearchCase::CaseSensitive);
	}
	if (!bKeepList)
	{
		// Even once cleared, the box does not draw an option that reads the same as the last one it had, and stays
		// blank. An empty one in between makes it forget.
		ComboBox->ClearOptions();
		ComboBox->AddOption(FString());
		ComboBox->SetSelectedIndex(0);
		ComboBox->RemoveOption(FString());

		for (const FString& Label : Labels)
		{
			ComboBox->AddOption(Label);
		}
	}

	ComboBox->SetSelectedIndex(VisibleSelection);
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
	const int32 Position = ComboBox ? ComboBox->FindOptionIndex(SelectedItem) : INDEX_NONE;
	if (!VisibleValues.IsValidIndex(Position))
	{
		return;
	}

	const FString Chosen = VisibleValues[Position];
	ChangeSetting([this, &Chosen](bool bApplyImmediately)
	{
		if (const auto* Setting = Cast<UEFModularSettingsMultiSelect>(GetTrackedSetting()))
		{
			const int32 Index = Setting->Values.IndexOfByPredicate([&Chosen](const FString& Value)
			{
				return Value.Equals(Chosen, ESearchCase::CaseSensitive);
			});
			UEFModularSettingsLibrary::SetModularSelectedIndex(this, SettingsTag, Index, SettingsSource, nullptr, bApplyImmediately);
		}
	});
}
