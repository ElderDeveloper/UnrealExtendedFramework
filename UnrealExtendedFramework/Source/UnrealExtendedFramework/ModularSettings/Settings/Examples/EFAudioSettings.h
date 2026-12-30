// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/AudioDevice/EFAudioDeviceSubsystem.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"
#include "Internationalization/StringTableRegistry.h"
#include "EFAudioSettings.generated.h"

UCLASS(Abstract, Blueprintable, EditInlineNew)
class UNREALEXTENDEDFRAMEWORK_API UEFModularAudioDeviceSettingBase : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	UEFModularAudioDeviceSettingBase()
	{
		ConfigCategory = TEXT("Audio");
		DefaultValue = TEXT("Default");
	}

	virtual void OnRegistered() override
	{
		Super::OnRegistered();
		if (UEFAudioDeviceSubsystem* Devices = UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this))
		{
			Devices->OnDeviceCacheChanged.RemoveAll(this);
			Devices->OnDeviceCacheChanged.AddUObject(this, &UEFModularAudioDeviceSettingBase::RebuildDeviceOptions);
		}
		RefreshValues();
	}

	virtual void RefreshValues_Implementation() override
	{
		RebuildDeviceOptions();
	}

	/** Never enumerate or notify here. The subsystem publishes a fresh cache before the widget refreshes. */
	void RebuildDeviceOptions()
	{
		const FString PreviouslySelectedValue = GetValueAsString();
		Values.Reset();
		DisplayNames.Reset();

		// The system (Windows) default always comes first, and is what a fresh install selects. It is a
		// real choice rather than a placeholder: selecting it makes the subsystem follow the OS default
		// (an empty mixer device id for output), so the game keeps up when the player changes their
		// default device in Windows. The subsystem appends its own copy of this entry at the END of the
		// device list; that copy is skipped below so it is listed exactly once.
		Values.Add(DefaultValue);
		DisplayNames.Add(GetDefaultDeviceDisplayName());

		UEFAudioDeviceSubsystem* AudioDeviceSubsystem = UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this);
		if (!AudioDeviceSubsystem)
		{
			SelectedIndex = 0;
			return;
		}

		TArray<FEFAudioDeviceInfo> Devices = GetDeviceType() == EEFAudioDeviceType::Input
			? AudioDeviceSubsystem->GetInputDevices()
			: AudioDeviceSubsystem->GetOutputDevices();

		// Equal friendly names are common on identical headsets. Stable identity order keeps suffixes
		// deterministic even when the OS changes enumeration order.
		Devices.Sort([](const FEFAudioDeviceInfo& A, const FEFAudioDeviceInfo& B)
		{
			return A.DeviceName == B.DeviceName ? A.DeviceID < B.DeviceID : A.DeviceName < B.DeviceName;
		});
		for (const FEFAudioDeviceInfo& DeviceInfo : Devices)
		{
			if (IsDefaultDeviceValue(DeviceInfo.DeviceID) || DeviceInfo.Backend == EEFAudioDeviceBackend::PlatformDefault)
			{
				continue;
			}
			Values.Add(DeviceInfo.DeviceID);
			AddDeviceLabel(FText::FromString(DeviceInfo.DeviceName));
		}

		// Nothing saved yet (fresh install) -> the system default. A saved device keeps its place while it is
		// unplugged: it stays selected and listed as not connected, the subsystem plays on the system default
		// meanwhile and goes back to the device when it returns. A device the system no longer knows falls back
		// to the system default rather than to whichever device happens to be listed first.
		FString DesiredValue = PreviouslySelectedValue.IsEmpty() ? DefaultValue : PreviouslySelectedValue;
		if (!IsDefaultDeviceValue(DesiredValue))
		{
			DesiredValue = AudioDeviceSubsystem->ResolvePreferredDeviceID(GetDeviceType(), DesiredValue);
			ListKnownDevice(*AudioDeviceSubsystem, DesiredValue);
		}

		const int32 DesiredIndex = Values.Find(DesiredValue);
		SelectedIndex = DesiredIndex != INDEX_NONE ? DesiredIndex : 0;
	}

	virtual void SetValueFromString(const FString& Value) override
	{
		// The default entry is passed through untouched: resolving it could pin it to the concrete
		// device that is the default right now, which would stop it following the OS default.
		UEFAudioDeviceSubsystem* AudioDeviceSubsystem = UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this);
		const FString ResolvedValue = AudioDeviceSubsystem && !IsDefaultDeviceValue(Value)
			? AudioDeviceSubsystem->ResolvePreferredDeviceID(GetDeviceType(), Value)
			: Value;
		if (AudioDeviceSubsystem && !IsDefaultDeviceValue(ResolvedValue))
		{
			ListKnownDevice(*AudioDeviceSubsystem, ResolvedValue);
		}

		Super::SetValueFromString(ResolvedValue);
	}

	/** A saved device is taken while it is unplugged too, as long as the system still knows it (RefreshValues). */
	virtual bool CanTakeValueOnThisDevice(const FString& InValue) const override
	{
		FEFAudioDeviceInfo KnownDevice;
		const UEFAudioDeviceSubsystem* AudioDeviceSubsystem = UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this);
		return Super::CanTakeValueOnThisDevice(InValue)
			|| (AudioDeviceSubsystem && AudioDeviceSubsystem->FindKnownDevice(GetDeviceType(), InValue, KnownDevice));
	}

	virtual void Apply_Implementation() override
	{
		UEFAudioDeviceSubsystem* AudioDeviceSubsystem = UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this);
		if (!AudioDeviceSubsystem)
		{
			UE_LOG(LogTemp, Warning, TEXT("AudioDeviceSubsystem is not available for %s."), *GetName());
			return;
		}

		RefreshValues();
		if (!Values.IsValidIndex(SelectedIndex))
		{
			UE_LOG(LogTemp, Warning, TEXT("No valid audio device selection is available for %s."), *GetName());
			return;
		}

		const FString DeviceID = Values[SelectedIndex];
		const EEFAudioDeviceSelectionResult Result = GetDeviceType() == EEFAudioDeviceType::Input
			? AudioDeviceSubsystem->SelectInputDevice(DeviceID)
			: AudioDeviceSubsystem->SelectOutputDevice(DeviceID);

		if (Result != EEFAudioDeviceSelectionResult::Success)
		{
			UE_LOG(LogTemp, Warning, TEXT("Failed to apply audio device '%s' for %s: %s"), *DeviceID, *GetName(), *AudioDeviceSubsystem->GetLastError());
		}

		RefreshValues();
	}

protected:
	virtual EEFAudioDeviceType GetDeviceType() const
	{
		return EEFAudioDeviceType::Output;
	}

	virtual FText GetDefaultDeviceDisplayName() const
	{
		return LOCTABLE("ExtendedFramework", "Settings.DefaultAudioDevice");
	}

	/** ComboBoxString looks up the first label match. Keep every label unique, even literal numbered names. */
	void AddDeviceLabel(const FText& Name)
	{
		FText Label = Name;
		int32 Index = 1;
		while (DisplayNames.ContainsByPredicate([&Label](const FText& Existing)
		{
			return Existing.ToString() == Label.ToString();
		}))
		{
			Label = FText::Format(NSLOCTEXT("ExtendedFramework", "AudioDeviceOrdinal", "{0} ({1})"), Name, FText::AsNumber(++Index));
		}
		DisplayNames.Add(Label);
	}

	/** Lists a device that is not connected, so the selection can rest on it. One already listed stays as it is. */
	void ListKnownDevice(const UEFAudioDeviceSubsystem& AudioDeviceSubsystem, const FString& DeviceID)
	{
		FEFAudioDeviceInfo KnownDevice;
		if (!Values.Contains(DeviceID) && AudioDeviceSubsystem.FindKnownDevice(GetDeviceType(), DeviceID, KnownDevice))
		{
			Values.Add(DeviceID);
			AddDeviceLabel(KnownDevice.bIsConnected
				? FText::FromString(KnownDevice.DeviceName)
				: FText::Format(LOCTABLE("ExtendedFramework", "Settings.AudioDeviceNotConnected"), FText::FromString(KnownDevice.DeviceName)));
		}
	}

	/** True for the "follow the OS default device" value (empty counts too, as the subsystem treats it). */
	bool IsDefaultDeviceValue(const FString& Value) const
	{
		return Value.IsEmpty() || Value.Equals(DefaultValue, ESearchCase::IgnoreCase);
	}
};



UCLASS(Blueprintable,EditInlineNew,  DisplayName= "Extended Master Volume")
class UNREALEXTENDEDFRAMEWORK_API UEFModularAudioSettingMasterVolume : public UEFModularSettingsFloat
{
	GENERATED_BODY()
public:
	UEFModularAudioSettingMasterVolume() : UEFModularSettingsFloat()
	{
		DefaultValue = 1.0f;
		ConfigCategory = TEXT("Audio");
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.MasterVolume");
		SettingTag = FGameplayTag::RequestGameplayTag(FName("Settings.Audio.MasterVolume"));
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundMix> GlobalSoundMix;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundClass> SoundClass;

	virtual void Apply_Implementation() override
	{
		if (GlobalSoundMix && SoundClass)
		{
			UGameplayStatics::SetSoundMixClassOverride(GetWorld(), GlobalSoundMix.Get(), SoundClass.Get(), Value, 1.0f, 0.0f);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("GlobalSoundMix or SoundClass is not valid!"));
		}
	}
};



UCLASS(Blueprintable,EditInlineNew,  DisplayName= "Extended Music Volume")
class UNREALEXTENDEDFRAMEWORK_API UEFModularAudioSettingMusicVolume : public UEFModularSettingsFloat
{
	GENERATED_BODY()
public:
	UEFModularAudioSettingMusicVolume() : UEFModularSettingsFloat()
	{
		DefaultValue = 1.0f;
		ConfigCategory = TEXT("Audio");
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.MusicVolume");
		SettingTag = FGameplayTag::RequestGameplayTag(FName("Settings.Audio.MusicVolume"));
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundMix> GlobalSoundMix;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundClass> SoundClass;
	
	virtual void Apply_Implementation() override
	{
		if (GlobalSoundMix && SoundClass)
		{
			UGameplayStatics::SetSoundMixClassOverride(GetWorld(), GlobalSoundMix.Get(), SoundClass.Get(), Value, 1.0f, 0.0f);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("GlobalSoundMix or SoundClass is not valid!"));
		}
	}
};



UCLASS(Blueprintable,EditInlineNew,  DisplayName= "Extended SFX Volume")
class UNREALEXTENDEDFRAMEWORK_API UEFModularAudioSettingSFXVolume : public UEFModularSettingsFloat
{
	GENERATED_BODY()
public:
	UEFModularAudioSettingSFXVolume() : UEFModularSettingsFloat()
	{
		DefaultValue = 1.0f;
		ConfigCategory = TEXT("Audio");
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.SFXVolume");
		SettingTag = FGameplayTag::RequestGameplayTag(FName("Settings.Audio.SFXVolume"));
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundMix> GlobalSoundMix;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundClass> SoundClass;
	
	virtual void Apply_Implementation() override
	{
		if (GlobalSoundMix && SoundClass)
		{
			UGameplayStatics::SetSoundMixClassOverride(GetWorld(), GlobalSoundMix.Get(), SoundClass.Get(), Value, 1.0f, 0.0f);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("GlobalSoundMix or SoundClass is not valid!"));
		}
	}
};



UCLASS(Blueprintable,EditInlineNew,  DisplayName= "Extended Voice Volume")
class UNREALEXTENDEDFRAMEWORK_API UEFModularAudioSettingVoiceVolume : public UEFModularSettingsFloat
{
	GENERATED_BODY()
public:
	UEFModularAudioSettingVoiceVolume() : UEFModularSettingsFloat()
	{
		DefaultValue = 1.0f;
		ConfigCategory = TEXT("Audio");
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.VoiceVolume");
		SettingTag = FGameplayTag::RequestGameplayTag(FName("Settings.Audio.VoiceVolume"));
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundMix> GlobalSoundMix;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundClass> SoundClass;

	virtual void Apply_Implementation() override
	{
		if (GlobalSoundMix && SoundClass)
		{
			UGameplayStatics::SetSoundMixClassOverride(GetWorld(), GlobalSoundMix.Get(), SoundClass.Get(), Value, 1.0f, 0.0f);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("GlobalSoundMix or SoundClass is not valid!"));
		}
	}
};



UCLASS(Blueprintable,EditInlineNew,  DisplayName= "Extended Ambient Volume")
class UNREALEXTENDEDFRAMEWORK_API UEFModularAudioSettingAmbientVolume : public UEFModularSettingsFloat
{
	GENERATED_BODY()
public:
	UEFModularAudioSettingAmbientVolume() : UEFModularSettingsFloat()
	{
		DefaultValue = 1.0f;
		ConfigCategory = TEXT("Audio");
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.AmbientVolume");
		SettingTag = FGameplayTag::RequestGameplayTag(FName("Settings.Audio.AmbientVolume"));
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundMix> GlobalSoundMix;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	TObjectPtr<USoundClass> SoundClass;

	virtual void Apply_Implementation() override
	{
		if (GlobalSoundMix && SoundClass)
		{
			UGameplayStatics::SetSoundMixClassOverride(GetWorld(), GlobalSoundMix.Get(), SoundClass.Get(), Value, 1.0f, 0.0f);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("GlobalSoundMix or SoundClass is not valid!"));
		}
	}
};	



UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Output Device")
class UNREALEXTENDEDFRAMEWORK_API UEFModularAudioSettingOutputDevice : public UEFModularAudioDeviceSettingBase
{
	GENERATED_BODY()

public:
	UEFModularAudioSettingOutputDevice()
	{
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.OutputDevice");
		SettingTag = FGameplayTag::RequestGameplayTag(FName("Settings.Audio.OutputDevice"));
	}

protected:
	virtual EEFAudioDeviceType GetDeviceType() const override
	{
		return EEFAudioDeviceType::Output;
	}

	virtual FText GetDefaultDeviceDisplayName() const override
	{
		return LOCTABLE("ExtendedFramework", "Settings.DefaultOutputDevice");
	}
};



UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Input Device")
class UNREALEXTENDEDFRAMEWORK_API UEFModularAudioSettingInputDevice : public UEFModularAudioDeviceSettingBase
{
	GENERATED_BODY()

public:
	UEFModularAudioSettingInputDevice()
	{
		DisplayName = LOCTABLE("ExtendedFramework", "Settings.InputDevice");
		SettingTag = FGameplayTag::RequestGameplayTag(FName("Settings.Audio.InputDevice"));
	}

protected:
	virtual EEFAudioDeviceType GetDeviceType() const override
	{
		return EEFAudioDeviceType::Input;
	}

	virtual FText GetDefaultDeviceDisplayName() const override
	{
		return LOCTABLE("ExtendedFramework", "Settings.DefaultInputDevice");
	}
};



