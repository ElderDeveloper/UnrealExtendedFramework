// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "ModularSettings/Settings/InputBinding/EFInputBindingModel.h"
#include "Systems/Input/EFInputDeviceSubsystem.h"
#include "Systems/Input/EFInputMappingTypes.h"

namespace EFInputPrompt
{
	struct FActionFilter
	{
		const UInputAction* Action;
		EEFInputDeviceType Device;
		TArray<FKey> LiveKeys;
	};

	void Collect(const UInputMappingContext* MappingContext, const UEnhancedInputUserSettings* UserSettings,
		ULocalPlayer* LocalPlayer, TArray<FEFInputPromptEntry>& OutPrompts, const FActionFilter* Filter = nullptr);

	/** A default key can occur more than once. A gate supplies the exact slot and hardware ID. */
	template<class TMappingSet>
	bool ResolveRow(const TMappingSet& Mappings, const UInputAction* Action, const FKey& AuthoredKey,
		const FEFInputBindingTarget* Gate, FEFInputPromptBinding& Binding)
	{
		bool bFound = false;
		for (const auto& Mapping : Mappings)
		{
			if (Mapping.GetAssociatedInputAction() != Action || Mapping.GetDefaultKey() != AuthoredKey) continue;
			const FName Hardware = EFInputBinding::DeviceId(Mapping);
			if (Gate && (Gate->Slot != Mapping.GetSlot() || Gate->HardwareDeviceId != Hardware)) continue;
			if (bFound) return false;
			bFound = true;
			Binding.Target.Slot = Mapping.GetSlot();
			Binding.Target.HardwareDeviceId = Hardware;
			Binding.Chord.Key = Mapping.GetCurrentKey();
		}
		return bFound && Binding.Chord.Key.IsValid();
	}

	inline bool MatchesDevice(const FKey& Key, EEFInputDeviceType Device)
	{
		using EDevice = EEFInputDeviceType;
		const EDevice Kind = UEFInputDeviceSubsystem::ClassifyKey(Key);
		if (Kind == EDevice::Unknown || Device == EDevice::Unknown) return false;
		if (Kind == Device) return true;
		return Kind == EDevice::GenericGamepad && (Device == EDevice::Xbox || Device == EDevice::PlayStation);
	}
}
