// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "../EFModularSettingsLibrary.h"
#include "../Settings/EFModularSettingsBase.h"
#include "EFSettingsWidgetBase.generated.h"

UENUM(BlueprintType)
enum class EEFSettingConfirmationType : uint8
{
	Instant     UMETA(DisplayName="Apply Instantly"),
	OnConfirm   UMETA(DisplayName="Apply On Confirm")
};

class UTextBlock;
/**
 * Base class for all setting widgets.
 * Automatically binds to the Setting's OnSettingsChanged event.
 */
UCLASS(Abstract)
class UNREALEXTENDEDFRAMEWORK_API UEFSettingsWidgetBase : public UUserWidget
{
	GENERATED_BODY()

public:
	
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Settings")
	UTextBlock* SettingsLabel;
	
	UFUNCTION(BlueprintNativeEvent, Category = "Settings")
	void OnTrackedSettingsChanged(UEFModularSettingsBase* ChangedSetting);
	
	UFUNCTION(BlueprintNativeEvent,BlueprintCallable, Category = "Settings")
	void SettingsPreConstruct();
	
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

protected:
	
	UPROPERTY(BlueprintReadOnly,EditAnywhere, Category = "Settings")
	FGameplayTag SettingsTag;
	
	UPROPERTY(BlueprintReadOnly,EditAnywhere, Category = "Settings", meta = (ExposeOnSpawn = "true"))
	FText SettingsDisplayName = FText::FromString("Settings Label");
	
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Settings")
	EEFSettingsSource SettingsSource = EEFSettingsSource::Auto;
	
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Settings")
	EEFSettingConfirmationType ConfirmationType = EEFSettingConfirmationType::Instant;

	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Settings")
	float SettingsLabelFontSize = 13.5f;
	
	UFUNCTION()
	void OnSettingChanged(UEFModularSettingsBase* ChangedSetting);

protected:
	void TryBindToSettingsSources();

	FTimerHandle BindingRetryTimer;

private:
	void UnbindSettingsSources();
	TWeakObjectPtr<UEFModularSettingsSubsystem> BoundLocal;
	TWeakObjectPtr<class UEFWorldSettingsComponent> BoundWorld;
	TWeakObjectPtr<class UEFPlayerSettingsComponent> BoundPlayer;
	TWeakObjectPtr<UWorld> BindingWorld;
};
