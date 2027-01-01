// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsWidgetAudioDevice.h"

#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
#include "EFFrameworkMessages.h"
#endif
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Widgets/SWidget.h"
#include "UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"

void UEFSettingsWidgetAudioDevice::NativeConstruct()
{
	RefreshDeviceTypeFromSettingsTag();
	bMeterWidgetOpen = true;
	Super::NativeConstruct();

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
	SetDeviceEventOwner(nullptr);
	SetMicrophoneMonitorEnabled(false, false, false);
	SetInputMeterEnabled(false, false);
	if (MeterTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(MeterTicker);
	MeterTicker.Reset();

	Super::NativeDestruct();
}

void UEFSettingsWidgetAudioDevice::SetDeviceEventOwner(UEFAudioDeviceSubsystem* Devices)
{
	if (Devices && DeviceEventOwner.Get() == Devices) return;
	ActiveDeviceListener.Unregister();
	if (auto* Previous = DeviceEventOwner.Get())
	{
		Previous->EndOutputMeter(this);
		Previous->OnAudioDevicesChanged.RemoveDynamic(this, &ThisClass::HandleAudioDevicesChanged);
		Previous->OnActiveAudioDeviceChanged.RemoveDynamic(this, &ThisClass::HandleActiveAudioDeviceChanged);
	}
	DeviceEventOwner = Devices;
	if (Devices)
	{
		Devices->OnAudioDevicesChanged.AddUniqueDynamic(this, &ThisClass::HandleAudioDevicesChanged);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
		if (auto* Bus = UEFMessageSubsystem::Get(Devices))
		{
			ActiveDeviceListener = Bus->RegisterListenerFrom<FEFActiveAudioDeviceChangedMessage>(Devices,
				EFFrameworkMessages::ActiveAudioDeviceChanged, [this](FGameplayTag, const FEFActiveAudioDeviceChangedMessage& Event)
				{
					if (DeviceEventOwner.IsValid())
						RefreshActiveDevice(Event.bInput ? EEFAudioDeviceType::Input : EEFAudioDeviceType::Output);
				}, this);
		}
#endif
		if (!ActiveDeviceListener.IsValid())
			Devices->OnActiveAudioDeviceChanged.AddUniqueDynamic(this, &ThisClass::HandleActiveAudioDeviceChanged);
	}
}

void UEFSettingsWidgetAudioDevice::OnTrackedSettingsChanged_Implementation(UEFModularSettingsBase* ChangedSetting)
{
	Super::OnTrackedSettingsChanged_Implementation(ChangedSetting);
	RefreshDeviceTypeFromSettingsTag();
	UpdateAudioMeter();
}

bool UEFSettingsWidgetAudioDevice::IsMeterVisible() const
{
	if (!bMeterWidgetOpen || !IsVisible()) return false;
	// The core ticker still runs when a parent panel is collapsed, even if the
	// device row itself keeps Visible as its own visibility setting.
	for (auto Widget = GetCachedWidget(); Widget; Widget = Widget->GetParentWidget())
	{
		if (!Widget->GetVisibility().IsVisible()) return false;
	}
	return true;
}

bool UEFSettingsWidgetAudioDevice::SetInputMeterEnabled(bool bEnabled, bool bMicrophonePermissionGranted)
{
	auto* Devices = GetAudioDeviceSubsystem();
	if (bEnabled && IsMeterVisible() && DeviceType == EEFAudioDeviceType::Input && Devices &&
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
	if (!IsMeterVisible() || DeviceType != EEFAudioDeviceType::Input ||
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
	const bool bVisible = IsMeterVisible();
	UEFAudioDeviceSubsystem* Devices = GetAudioDeviceSubsystem();
	SetDeviceEventOwner(Devices);
	if (Devices && (!bVisible || DeviceType != EEFAudioDeviceType::Output)) Devices->EndOutputMeter(this);
	if (!bVisible || DeviceType != EEFAudioDeviceType::Input)
	{
		if (MonitorOwner.IsValid()) SetMicrophoneMonitorEnabled(false, false, false);
		if (MeterOwner.IsValid()) SetInputMeterEnabled(false, false);
		if (bVisible)
		{
			UpdateMeterVisuals(Devices ? Devices->ReadDeviceLevel(DeviceType, GetSelectedDeviceID(), this) : 0.f);
		}
		return;
	}
	if (MonitorOwner.IsValid() && (!MonitorOwner->IsMicrophoneMonitorActive() ||
		MonitorOwner.Get() != Devices || GetSelectedDeviceID() != MonitorOwner->GetChosenDeviceID(DeviceType)))
		SetMicrophoneMonitorEnabled(false, false, false);

	if (!MeterOwner.IsValid()) return;
	if (MeterOwner.Get() != Devices || !MeterOwner->HasInputMeter(this))
	{
		SetInputMeterEnabled(false, false);
		return;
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
	RefreshActiveDevice(ChangedDeviceType);
}

void UEFSettingsWidgetAudioDevice::RefreshActiveDevice(EEFAudioDeviceType ChangedDeviceType)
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
