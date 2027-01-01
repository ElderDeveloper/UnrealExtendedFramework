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
	// The change waits, in every scope, for UEFModularSettingsSubsystem::ApplyAllChanges or RevertPendingChanges.
	OnConfirm   UMETA(DisplayName="Apply On Confirm")
};

class UTextBlock;

/**
 * Base class for all setting widgets: one row of a settings page.
 * Automatically binds to the Setting's OnSettingsChanged event.
 *
 * A row follows its setting. It is collapsed where a device rule hides the setting, and disabled where the player may not
 * change it: a device rule locks it, or it is a world setting on a client. It shows the setting of the player who owns the
 * widget, so each split-screen player has their own.
 */
UCLASS(Abstract)
class UNREALEXTENDEDFRAMEWORK_API UEFSettingsWidgetBase : public UUserWidget
{
	GENERATED_BODY()

public:
	
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Settings")
	UTextBlock* SettingsLabel;
	
	/** Show the setting's value here. Its GetShownValue includes a change that waits for a confirmation. */
	UFUNCTION(BlueprintNativeEvent, Category = "Settings")
	void OnTrackedSettingsChanged(UEFModularSettingsBase* ChangedSetting);
	
	UFUNCTION(BlueprintNativeEvent,BlueprintCallable, Category = "Settings")
	void SettingsPreConstruct();

	/** The setting this row shows: SettingsTag in SettingsSource, of the player who owns the widget. Null until it exists. */
	UFUNCTION(BlueprintPure, Category = "Settings")
	UEFModularSettingsBase* GetTrackedSetting() const;

	/** Shows the setting as it is now. */
	UFUNCTION(BlueprintCallable, Category = "Settings")
	void RefreshFromSetting();
	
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

	/**
	 * What the player did to the row: Change makes it, and gets whether to apply it at once, as the library's setters take
	 * it. The row then shows what came of it, so a change the setting refused does not stay on screen.
	 * Does nothing while the row itself is being updated: a widget reports that as a change too.
	 */
	void ChangeSetting(TFunctionRef<void(bool bApplyImmediately)> Change);

	/** An option's name as a row shows it, marked when the option is locked. */
	static FText GetOptionLabel(const UEFModularSettingsMultiSelect& Setting, int32 Index);

protected:
	void TryBindToSettingsSources();

	bool bIsRefreshing = false;

private:
	friend struct FEFSettingsTestAccess;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FEFSettingsRowSourcesTest;
#endif

	void CheckSettingSource();
	FDelegateHandle SourceWatch;
	TWeakObjectPtr<UEFModularSettingsBase> ShownSetting;

	void ShowSetting(UEFModularSettingsBase& Setting);
	void ShowAvailability(const UEFModularSettingsBase& Setting);

	/** The visibility to go back to, while a device rule hides the setting. */
	TOptional<ESlateVisibility> VisibilityWhenShown;

	/** Set while the row is disabled because the setting cannot be changed here. */
	bool bDisabledBySetting = false;

	void UnbindSettingsSources();
	TWeakObjectPtr<UEFModularSettingsSubsystem> BoundLocal;
	TWeakObjectPtr<class UEFWorldSettingsComponent> BoundWorld;
	TWeakObjectPtr<class UEFPlayerSettingsComponent> BoundPlayer;
	TWeakObjectPtr<UWorld> BindingWorld;
};
