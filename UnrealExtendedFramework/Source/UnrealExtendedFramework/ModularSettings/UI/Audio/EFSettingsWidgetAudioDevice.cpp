// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsWidgetAudioDevice.h"

#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

void UEFSettingsWidgetAudioDevice::NativeConstruct()
{
	RefreshDeviceTypeFromSettingsTag();
	bMeterWidgetOpen = true;
	Super::NativeConstruct();

	if (UEFAudioDeviceSubsystem* AudioDeviceSubsystem = GetAudioDeviceSubsystem())
	{
		AudioDeviceSubsystem->OnAudioDevicesChanged.AddUniqueDynamic(this, &UEFSettingsWidgetAudioDevice::HandleAudioDevicesChanged);
		AudioDeviceSubsystem->OnActiveAudioDeviceChanged.AddUniqueDynamic(this, &UEFSettingsWidgetAudioDevice::HandleActiveAudioDeviceChanged);
	}

	// Settings screens commonly pause their world. Keep the meter and consent checks running.
	if (!MeterTicker.IsValid() && bMeterWidgetOpen)
	{
		MeterTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateUObject(this, &ThisClass::TickAudioMeter), FMath::Max(.01f, MeterUpdateInterval));
	}

	UpdateAudioMeter();
}

void UEFSettingsWidgetAudioDevice::NativeDestruct()
{
	bMeterWidgetOpen = false;
	SetMicrophoneMonitorEnabled(false, false, false);
	SetInputMeterEnabled(false, false);
	if (MeterTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(MeterTicker);
	MeterTicker.Reset();

	if (UEFAudioDeviceSubsystem* AudioDeviceSubsystem = GetAudioDeviceSubsystem())
	{
		AudioDeviceSubsystem->OnAudioDevicesChanged.RemoveDynamic(this, &UEFSettingsWidgetAudioDevice::HandleAudioDevicesChanged);
		AudioDeviceSubsystem->OnActiveAudioDeviceChanged.RemoveDynamic(this, &UEFSettingsWidgetAudioDevice::HandleActiveAudioDeviceChanged);
	}

	Super::NativeDestruct();
}

void UEFSettingsWidgetAudioDevice::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	Super::OnTrackedSettingsChanged_Implementation(ChangedSetting);
	UpdateAudioMeter();
}

bool UEFSettingsWidgetAudioDevice::SetInputMeterEnabled(bool bEnabled, bool bMicrophonePermissionGranted)
{
	auto* Devices = GetAudioDeviceSubsystem();
	if (bEnabled && bMeterWidgetOpen && IsVisible() && DeviceType == EEFAudioDeviceType::Input && Devices &&
		Devices->BeginInputMeter(this, bMicrophonePermissionGranted))
	{
		if (MeterOwner.IsValid() && MeterOwner.Get() != Devices) MeterOwner->EndInputMeter(this);
		MeterOwner = Devices;
		return true;
	}
	if (MeterOwner.IsValid()) MeterOwner->EndInputMeter(this);
	MeterOwner.Reset();
	if (DeviceType == EEFAudioDeviceType::Input)
	{
		DisplayedAudioLevel = 0.f;
		UpdateMeterVisuals(0.f);
	}
	return !bEnabled;
}

bool UEFSettingsWidgetAudioDevice::SetMicrophoneMonitorEnabled(bool bEnabled, bool bMicrophonePermissionGranted, bool bHeadphonesConfirmed)
{
	if (MonitorOwner.IsValid()) MonitorOwner->StopMicrophoneMonitor(this);
	MonitorOwner.Reset();
	if (!bEnabled) return true;

	auto* Devices = GetAudioDeviceSubsystem();
	if (!Devices) return false;
	if (!bMicrophonePermissionGranted)
	{
		Devices->RevokeMicrophonePermission();
		return false;
	}
	// Require Apply first. Auditioning some other active microphone would be misleading.
	if (!bMeterWidgetOpen || !IsVisible() || DeviceType != EEFAudioDeviceType::Input ||
		GetSelectedDeviceID() != Devices->GetChosenDeviceID(EEFAudioDeviceType::Input) ||
		!Devices->StartMicrophoneMonitor(this, bMicrophonePermissionGranted, bHeadphonesConfirmed)) return false;
	MonitorOwner = Devices;
	return true;
}

bool UEFSettingsWidgetAudioDevice::TickAudioMeter(float)
{
	UpdateAudioMeter();
	return bMeterWidgetOpen;
}

void UEFSettingsWidgetAudioDevice::UpdateAudioMeter()
{
	if (!bMeterWidgetOpen) return;
	if (!IsVisible())
	{
		if (MonitorOwner.IsValid()) SetMicrophoneMonitorEnabled(false, false, false);
		if (MeterOwner.IsValid()) SetInputMeterEnabled(false, false);
		return;
	}
	if (DeviceType == EEFAudioDeviceType::Input)
	{
		if (MonitorOwner.IsValid() && (!MonitorOwner->IsMicrophoneMonitorActive() ||
			MonitorOwner.Get() != GetAudioDeviceSubsystem() || GetSelectedDeviceID() != MonitorOwner->GetChosenDeviceID(DeviceType)))
			SetMicrophoneMonitorEnabled(false, false, false);

		if (!MeterOwner.IsValid()) return;
		if (!MeterOwner->HasInputMeter(this))
		{
			SetInputMeterEnabled(false, false);
			return;
		}
	}
	UpdateMeterVisuals(QueryRawTargetLevel());
}

void UEFSettingsWidgetAudioDevice::HandleAudioDevicesChanged(const TArray<FEFAudioDeviceInfo>& AudioDevices)
{
	RefreshOptions();
	UpdateAudioMeter();
}

void UEFSettingsWidgetAudioDevice::HandleActiveAudioDeviceChanged(EEFAudioDeviceType ChangedDeviceType, const FEFAudioDeviceInfo& DeviceInfo)
{
	if (ChangedDeviceType == DeviceType)
	{
		RefreshOptions();
		UpdateAudioMeter();
	}
}

void UEFSettingsWidgetAudioDevice::RefreshDeviceTypeFromSettingsTag()
{
	const FString SettingsTagName = SettingsTag.ToString();
	if (SettingsTagName.Equals(TEXT("Settings.Audio.InputDevice"), ESearchCase::CaseSensitive))
	{
		DeviceType = EEFAudioDeviceType::Input;
	}
	else if (SettingsTagName.Equals(TEXT("Settings.Audio.OutputDevice"), ESearchCase::CaseSensitive))
	{
		DeviceType = EEFAudioDeviceType::Output;
	}
}

UEFAudioDeviceSubsystem* UEFSettingsWidgetAudioDevice::GetAudioDeviceSubsystem() const
{
	return UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this);
}

FString UEFSettingsWidgetAudioDevice::GetSelectedDeviceID() const
{
	const UEFModularSettingsMultiSelect* MultiSelectSetting = Cast<UEFModularSettingsMultiSelect>(
		UEFModularSettingsLibrary::GetModularSetting(this, SettingsTag, SettingsSource));
	if (MultiSelectSetting && MultiSelectSetting->Values.IsValidIndex(MultiSelectSetting->SelectedIndex))
	{
		return MultiSelectSetting->Values[MultiSelectSetting->SelectedIndex];
	}

	return TEXT("Default");
}

float UEFSettingsWidgetAudioDevice::QueryTargetLevel() const
{
	if (UEFAudioDeviceSubsystem* AudioDeviceSubsystem = GetAudioDeviceSubsystem())
	{
		return AudioDeviceSubsystem->GetDeviceLevel(DeviceType, GetSelectedDeviceID());
	}

	return 0.0f;
}

float UEFSettingsWidgetAudioDevice::QueryRawTargetLevel() const
{
	if (UEFAudioDeviceSubsystem* AudioDeviceSubsystem = GetAudioDeviceSubsystem())
	{
		return AudioDeviceSubsystem->GetDeviceLevelRaw(DeviceType, GetSelectedDeviceID());
	}

	return 0.0f;
}

void UEFSettingsWidgetAudioDevice::UpdateMeterVisuals(float RawTargetLevel)
{
	DisplayedAudioLevel = FMath::FInterpTo(DisplayedAudioLevel, FMath::Clamp(RawTargetLevel, 0.0f, 1.0f), MeterUpdateInterval, MeterSmoothingSpeed);

	if (AudioLevelProgressBar)
	{
		AudioLevelProgressBar->SetPercent(DisplayedAudioLevel);
	}

	if (RawAudioLevelText)
	{
		RawAudioLevelText->SetText(FText::FromString(FString::Printf(TEXT("%.4f"), RawTargetLevel)));
	}
}