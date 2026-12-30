// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/EFInputDeviceProfiles.h"
#include "Curves/CurveFloat.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "ModularSettings/Settings/InputBinding/EFLocalInputBindings.h"
#include "Systems/Input/EFInputDeviceSubsystem.h"

FString UEFInputDeviceProfiles::Slot() const
{
	return FString::Printf(TEXT("EFDeviceControls_%d"), OwnerId);
}

bool UEFInputDeviceProfiles::ReadLibrary()
{
	const auto Id = GetLocalPlayer()->GetPlatformUserId();
	if (!Id.IsValid()) return false;
	if (Library && OwnerId == Id.GetInternalId()) return true;
	OwnerId = Id.GetInternalId();
	Library = nullptr;
	if (UGameplayStatics::DoesSaveGameExist(Slot(), OwnerId))
	{
		auto* Loaded = Cast<UEFDeviceControlsSave>(UGameplayStatics::LoadGameFromSlot(Slot(), OwnerId));
		if (!Loaded || Loaded->Version != 1) return false;
		Library = Loaded;
	}
	else Library = NewObject<UEFDeviceControlsSave>(this);
	return true;
}

bool UEFInputDeviceProfiles::SaveDeviceProfile(FName Device, bool bIncludeKeyProfile)
{
	if (bApplying || Device.IsNone() || !ReadLibrary()) return false;
	auto* Controls = GetLocalPlayer()->GetSubsystem<UEFInputPreferencesSubsystem>();
	auto* Bindings = GetLocalPlayer()->GetSubsystem<UEFLocalInputBindings>();
	if (!Controls || (Bindings && Bindings->IsEditingBindings())) return false;
	FEFDeviceControls Entry;
	Entry.Preferences = Controls->GetPreferences();
	if (Entry.Preferences.ControllerCurve != EEFInputResponseCurve::Custom) Entry.Preferences.CustomCurve = nullptr;
	if (!Entry.Preferences.IsValid() || (Entry.Preferences.CustomCurve && !Entry.Preferences.CustomCurve->IsAsset())) return false;
	if (bIncludeKeyProfile)
	{
		if (!Bindings) return false;
		Entry.KeyProfile = Bindings->GetActiveKeyProfileId();
		if (Entry.KeyProfile.IsEmpty()) return false;
	}
	auto* Candidate = NewObject<UEFDeviceControlsSave>(this);
	Candidate->Devices = Library->Devices;
	Candidate->Devices.Add(Device, Entry);
	if (!UGameplayStatics::SaveGameToSlot(Candidate, Slot(), OwnerId)) return false;
	Library = Candidate;
	return true;
}

bool UEFInputDeviceProfiles::LoadDeviceProfile(FName Device)
{
	return !bApplying && !Device.IsNone() && ReadLibrary() && ApplyFromMemory(Device);
}

bool UEFInputDeviceProfiles::ApplyFromMemory(FName Device)
{
	const auto Id = GetLocalPlayer()->GetPlatformUserId();
	if (bApplying || !Library || !Id.IsValid() || Id.GetInternalId() != OwnerId) return false;
	TGuardValue<bool> Guard(bApplying, true);
	const auto* Entry = Library->Devices.Find(Device);
	auto* Controls = GetLocalPlayer()->GetSubsystem<UEFInputPreferencesSubsystem>();
	auto* Bindings = GetLocalPlayer()->GetSubsystem<UEFLocalInputBindings>();
	if (!Entry || !Controls || !Entry->Preferences.IsValid() || (Bindings && Bindings->IsEditingBindings())) return false;
	// Avoid writing disk from an input callback or replacing a missing key profile.
	if (!Entry->KeyProfile.IsEmpty() && (!Bindings || (Bindings->GetActiveKeyProfileId() != Entry->KeyProfile &&
		!Bindings->SetActiveKeyProfile(Entry->KeyProfile, false)))) return false;
	return Controls->SetInputPreferences(Entry->Preferences);
}

void UEFInputDeviceProfiles::DeviceChanged(FName Device)
{
	const bool bApplied = ApplyFromMemory(Device);
	OnDeviceProfileResult.Broadcast(Device, bApplied);
}

bool UEFInputDeviceProfiles::SetAutomaticDeviceProfiles(bool bEnabled)
{
	if (bApplying) return false;
	if (Devices.IsValid()) Devices->OnDeviceChanged.RemoveAll(this);
	Devices.Reset();
	if (!bEnabled) return true;
	if (!ReadLibrary()) return false;
	Devices = GetLocalPlayer()->GetSubsystem<UEFInputDeviceSubsystem>();
	if (!Devices.IsValid()) return false;
	Devices->OnDeviceChanged.AddUObject(this, &UEFInputDeviceProfiles::DeviceChanged);
	DeviceChanged(Devices->GetDeviceProfileKey());
	return true;
}

void UEFInputDeviceProfiles::Deinitialize()
{
	SetAutomaticDeviceProfiles(false);
	Library = nullptr;
	Super::Deinitialize();
}
