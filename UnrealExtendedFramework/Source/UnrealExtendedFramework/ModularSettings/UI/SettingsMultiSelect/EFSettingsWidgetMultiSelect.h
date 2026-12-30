// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UnrealExtendedFramework/ModularSettings/UI/EFSettingsWidgetBase.h"
#include "EFSettingsWidgetMultiSelect.generated.h"

/**
 * 
 */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFSettingsWidgetMultiSelect : public UEFSettingsWidgetBase
{
	GENERATED_BODY()

public:
	
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Settings")
	class UComboBoxString* ComboBox;

	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting) override;

protected:
	/** Lists the options this device offers, and selects the one the setting is on. */
	void RefreshOptions();

	// Stable option values for the displayed rows, independent of hidden and reordered entries.
	TArray<FString> VisibleValues;

	FDelegateHandle TextRevisionHandle;

	UFUNCTION()
	void OnSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);
};
