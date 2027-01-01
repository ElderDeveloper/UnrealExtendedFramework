// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFAudioDeviceSubsystem.h"
#include "ModularSettings/Settings/EFModularSettingsBase.h"
#include "Messages/EFMessageSubsystem.h"
#include "EFVoiceSettings.generated.h"

/** Optional device-scoped rows for a provider's voice session. Use the standard multi-select widget. */
UCLASS(Abstract, Blueprintable, EditInlineNew)
class UNREALEXTENDEDFRAMEWORK_API UEFVoiceDeviceSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	UEFVoiceDeviceSetting();

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Voice")
	FName Provider = TEXT("EOS");

	virtual void OnRegistered() override;
	virtual void OnUnregistered() override;
	virtual void RefreshValues_Implementation() override;
	virtual void SetValueFromString(const FString& NewValue) override;
	virtual bool CanTakeValueOnThisDevice(const FString& InValue) const override;
	virtual bool AreValuesEqual(const FString& A, const FString& B) const override { return A.Equals(B, ESearchCase::CaseSensitive); }
	virtual bool Validate_Implementation(const FString& InValue) const override;
	virtual void Apply_Implementation() override;

protected:
	EEFAudioDeviceType Direction = EEFAudioDeviceType::Input;

private:
	FEFMessageListenerHandle VoiceListener;
	TWeakObjectPtr<UEFAudioDeviceSubsystem> VoiceRouteOwner;
	void UnbindVoiceRoute();

	UFUNCTION()
	void HandleRouteChanged(const FEFVoiceRouteStatus& Status);

	void Rebuild(const FEFVoiceRouteStatus& Status, const FString& Choice);
};

UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Voice Input Device")
class UNREALEXTENDEDFRAMEWORK_API UEFVoiceInputDeviceSetting : public UEFVoiceDeviceSetting
{
	GENERATED_BODY()

public:
	UEFVoiceInputDeviceSetting();
};

UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Voice Output Device")
class UNREALEXTENDEDFRAMEWORK_API UEFVoiceOutputDeviceSetting : public UEFVoiceDeviceSetting
{
	GENERATED_BODY()

public:
	UEFVoiceOutputDeviceSetting();
};

UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Microphone Gain")
class UNREALEXTENDEDFRAMEWORK_API UEFMicrophoneGainSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()

public:
	UEFMicrophoneGainSetting();

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Voice")
	FName Provider = TEXT("EOS");

	virtual void Apply_Implementation() override;
};
