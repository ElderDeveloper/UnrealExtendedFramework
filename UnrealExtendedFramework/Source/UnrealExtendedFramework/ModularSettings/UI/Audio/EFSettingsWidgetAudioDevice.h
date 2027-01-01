// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Messages/EFMessageSubsystem.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/AudioDevice/EFAudioDeviceSubsystem.h"
#include "UnrealExtendedFramework/ModularSettings/UI/SettingsMultiSelect/EFSettingsWidgetMultiSelect.h"
#include "EFSettingsWidgetAudioDevice.generated.h"

class UProgressBar;
class UTextBlock;

UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFSettingsWidgetAudioDevice : public UEFSettingsWidgetMultiSelect
{
	GENERATED_BODY()

public:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting) override;

	/** Call after the player opts into a microphone test and platform permission is granted.
	 * Disable on permission loss or when hiding the panel. Destruction always releases this consumer. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	bool SetInputMeterEnabled(bool bEnabled, bool bMicrophonePermissionGranted);

	/** Separate explicit opt-in for local sidetone. Call only from a user action with headphones. */
	UFUNCTION(BlueprintCallable, Category = "Audio|Devices|Meter")
	bool SetMicrophoneMonitorEnabled(bool bEnabled, bool bMicrophonePermissionGranted, bool bHeadphonesConfirmed);

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Settings")
	UProgressBar* AudioLevelProgressBar;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Settings")
	UTextBlock* RawAudioLevelText;

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	EEFAudioDeviceType DeviceType = EEFAudioDeviceType::Output;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio", meta = (ClampMin = "0.01"))
	float MeterUpdateInterval = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio", meta = (ClampMin = "0.0"))
	float MeterSmoothingSpeed = 8.0f;

	UFUNCTION()
	void UpdateAudioMeter();

	UFUNCTION()
	void HandleAudioDevicesChanged(const TArray<FEFAudioDeviceInfo>& AudioDevices);

	UFUNCTION()
	void HandleActiveAudioDeviceChanged(EEFAudioDeviceType ChangedDeviceType, const FEFAudioDeviceInfo& DeviceInfo);

	void RefreshActiveDevice(EEFAudioDeviceType ChangedDeviceType);
	void RefreshDeviceTypeFromSettingsTag();
	UEFAudioDeviceSubsystem* GetAudioDeviceSubsystem() const;
	FString GetSelectedDeviceID() const;
	float QueryTargetLevel() const;
	float QueryRawTargetLevel() const;
	void UpdateMeterVisuals(float RawTargetLevel);
	bool IsMeterVisible() const;
	void SetDeviceEventOwner(UEFAudioDeviceSubsystem* Devices);

	bool TickAudioMeter(float DeltaTime);
	FTSTicker::FDelegateHandle MeterTicker;
	TWeakObjectPtr<UEFAudioDeviceSubsystem> MonitorOwner;
	TWeakObjectPtr<UEFAudioDeviceSubsystem> MeterOwner;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FEFAudioDeviceOptionsTest;
#endif
	FEFMessageListenerHandle ActiveDeviceListener;
	TWeakObjectPtr<UEFAudioDeviceSubsystem> DeviceEventOwner;
	bool bMeterWidgetOpen = false;
	float DisplayedAudioLevel = 0.0f;
};
