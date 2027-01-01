// Copyright Moon Punch Games. All Rights Reserved.

#include "EFVoiceSettings.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Messages/EFMessageSubsystem.h"
#endif
#include "NativeGameplayTags.h"

#define LOCTEXT_NAMESPACE "EFVoiceSettings"

namespace EFVoiceSettingsTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Input, "Settings.Audio.VoiceInputDevice");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Output, "Settings.Audio.VoiceOutputDevice");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Gain, "Settings.Audio.MicrophoneGain");
}

UEFVoiceInputDeviceSetting::UEFVoiceInputDeviceSetting()
{
	Direction = EEFAudioDeviceType::Input;
	DisplayName = LOCTEXT("VoiceInput", "Voice input device");
	SettingTag = EFVoiceSettingsTags::Input;
}

UEFVoiceOutputDeviceSetting::UEFVoiceOutputDeviceSetting()
{
	Direction = EEFAudioDeviceType::Output;
	DisplayName = LOCTEXT("VoiceOutput", "Voice output device");
	SettingTag = EFVoiceSettingsTags::Output;
}

UEFVoiceDeviceSetting::UEFVoiceDeviceSetting()
{
	ConfigCategory = TEXT("Audio");
	Scope = EEFSettingScope::Device;
	DefaultValue = TEXT("Default");
}

void UEFVoiceDeviceSetting::OnRegistered()
{
	Super::OnRegistered();
	UnbindVoiceRoute();
	if (auto* Devices = UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this))
	{
		VoiceRouteOwner = Devices;
		Devices->RefreshVoiceRoute(Provider);
		if (VoiceRouteOwner.Get() != Devices) return; // Refresh can notify listeners synchronously.
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
		if (auto* Bus = UEFMessageSubsystem::Get(Devices))
		{
			VoiceListener = Bus->RegisterListenerFrom<FEFVoiceRouteChangedMessage>(Devices, EFFrameworkMessages::VoiceRouteChanged,
				[this](FGameplayTag, const FEFVoiceRouteChangedMessage& Message)
				{
					if (Message.Provider == Provider && VoiceRouteOwner.IsValid())
						HandleRouteChanged(VoiceRouteOwner->GetVoiceRouteStatus(Provider));
				}, this);
		}
#endif
		if (!VoiceListener.IsValid()) Devices->OnVoiceRouteChanged.AddUniqueDynamic(this, &ThisClass::HandleRouteChanged);
	}
	RefreshValues();
}

void UEFVoiceDeviceSetting::UnbindVoiceRoute()
{
	VoiceListener.Unregister();
	if (auto* Devices = VoiceRouteOwner.Get())
		Devices->OnVoiceRouteChanged.RemoveDynamic(this, &ThisClass::HandleRouteChanged);
	VoiceRouteOwner.Reset();
}

void UEFVoiceDeviceSetting::OnUnregistered()
{
	UnbindVoiceRoute();
	Super::OnUnregistered();
}

void UEFVoiceDeviceSetting::RefreshValues_Implementation()
{
	const auto* Devices = UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this);
	Rebuild(Devices ? Devices->GetVoiceRouteStatus(Provider) : FEFVoiceRouteStatus{}, GetValueAsString());
}

void UEFVoiceDeviceSetting::HandleRouteChanged(const FEFVoiceRouteStatus& Status)
{
	if (Status.Provider != Provider) return;
	Rebuild(Status, GetValueAsString());
	NotifyValueChanged();
}

void UEFVoiceDeviceSetting::Rebuild(const FEFVoiceRouteStatus& Status, const FString& Choice)
{
	Values.Reset();
	DisplayNames.Reset();
	Values.Add(TEXT("Default"));
	DisplayNames.Add(LOCTEXT("VoiceDefault", "Provider default"));
	const bool bInput = Direction == EEFAudioDeviceType::Input;
	const auto& Options = bInput ? Status.Inputs : Status.Outputs;
	const auto AddOption = [this](const FString& Id, const FText& Label)
	{
		FText Unique = Label;
		int32 Ordinal = 1;
		while (DisplayNames.ContainsByPredicate([&Unique](const FText& Existing)
		{
			return Existing.ToString() == Unique.ToString();
		}))
		{
			Unique = FText::Format(LOCTEXT("VoiceOrdinal", "{0} ({1})"), Label, FText::AsNumber(++Ordinal));
		}
		Values.Add(Id);
		DisplayNames.Add(Unique);
	};
	if (bInput ? Status.bCanSelectInput : Status.bCanSelectOutput)
	{
		for (const auto& Option : Options) AddOption(Option.Id, FText::FromString(Option.Label));
	}

	SelectedIndex = Values.IndexOfByPredicate([&Choice](const FString& Id)
	{
		return Id.Equals(Choice, ESearchCase::CaseSensitive);
	});
	if (SelectedIndex == INDEX_NONE)
	{
		if (Choice.IsEmpty() || Choice == TEXT("Default")) SelectedIndex = 0;
		else
		{
			// Keep the saved ID through an offline startup without putting its raw value on screen.
			SelectedIndex = Values.Num();
			AddOption(Choice, LOCTEXT("VoiceDisconnected", "Saved device (not connected)"));
		}
	}
}

bool UEFVoiceDeviceSetting::CanTakeValueOnThisDevice(const FString& InValue) const
{
	if (InValue.IsEmpty() || InValue.Len() > 1024 || InValue.Contains(TEXT("\r")) || InValue.Contains(TEXT("\n"))) return false;
	// A disconnected ID may be absent from the offered list, but still obeys the project's restrictions.
	return IsOptionOffered(InValue);
}

bool UEFVoiceDeviceSetting::Validate_Implementation(const FString& InValue) const
{
	// Loading preserves an offline device. A new UI request must identify one actual, unlocked option.
	return CanTakeValueOnThisDevice(InValue) && !IsOptionLocked(InValue) &&
		Values.ContainsByPredicate([&InValue](const FString& Id) { return Id.Equals(InValue, ESearchCase::CaseSensitive); });
}

void UEFVoiceDeviceSetting::SetValueFromString(const FString& NewValue)
{
	const FString Choice = NewValue.IsEmpty() ? FString(TEXT("Default")) : NewValue;
	if (!CanTakeValueOnThisDevice(Choice) || IsOptionLocked(Choice)) return;
	const FString Previous = GetValueAsString();
	const auto* Devices = UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this);
	Rebuild(Devices ? Devices->GetVoiceRouteStatus(Provider) : FEFVoiceRouteStatus{}, Choice);
	if (!Previous.Equals(GetValueAsString(), ESearchCase::CaseSensitive)) MarkDirty();
}

void UEFVoiceDeviceSetting::Apply_Implementation()
{
	if (auto* Devices = UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this))
	{
		Devices->SelectVoiceDevice(Provider, Direction, GetValueAsString());
	}
}

UEFMicrophoneGainSetting::UEFMicrophoneGainSetting()
{
	ConfigCategory = TEXT("Audio");
	Scope = EEFSettingScope::Device;
	DisplayName = LOCTEXT("VoiceGain", "Microphone gain");
	SettingTag = EFVoiceSettingsTags::Gain;
	Min = DisplayMin = 0.f;
	Value = DefaultValue = 1.f;
	Max = 2.f;
	DisplayMax = 200.f;
}

void UEFMicrophoneGainSetting::Apply_Implementation()
{
	if (auto* Devices = UEFAudioDeviceSubsystem::GetAudioDeviceSubsystem(this))
	{
		Devices->SetVoiceInputGain(Provider, Value);
	}
}

#undef LOCTEXT_NAMESPACE
