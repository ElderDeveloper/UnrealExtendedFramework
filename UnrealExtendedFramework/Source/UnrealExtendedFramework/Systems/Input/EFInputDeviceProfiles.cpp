// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/EFInputDeviceProfiles.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Engine/GameInstance.h"
#endif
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
	if (!Controls || Controls->IsCalibratingStick() || (Bindings && Bindings->IsEditingBindings())) return false;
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
	if (bApplying || Device.IsNone() || !ReadLibrary() || !ApplyFromMemory(Device)) return false;
	LastAppliedDevice = Device;
	return true;
}

bool UEFInputDeviceProfiles::ApplyFromMemory(FName Device)
{
	const auto Id = GetLocalPlayer()->GetPlatformUserId();
	if (bApplying || !Library || !Id.IsValid() || Id.GetInternalId() != OwnerId) return false;
	TGuardValue<bool> Guard(bApplying, true);
	const auto* Entry = Library->Devices.Find(Device);
	auto* Controls = GetLocalPlayer()->GetSubsystem<UEFInputPreferencesSubsystem>();
	auto* Bindings = GetLocalPlayer()->GetSubsystem<UEFLocalInputBindings>();
	if (!Entry || !Controls || Controls->IsCalibratingStick() || !Entry->Preferences.IsValid() ||
		(Bindings && Bindings->IsEditingBindings())) return false;
	// An Enhanced Input profile change can broadcast to listeners that remove the local player.
	const FEFDeviceControls Snapshot = *Entry;
	// Avoid writing disk from an input callback or replacing a missing key profile.
	if (!Snapshot.KeyProfile.IsEmpty() && (!Bindings || (Bindings->GetActiveKeyProfileId() != Snapshot.KeyProfile &&
		!Bindings->SetActiveKeyProfile(Snapshot.KeyProfile, false)))) return false;
	return Library && GetLocalPlayer()->GetPlatformUserId() == Id &&
		GetLocalPlayer()->GetSubsystem<UEFInputPreferencesSubsystem>() == Controls &&
		Controls->SetInputPreferences(Snapshot.Preferences);
}

void UEFInputDeviceProfiles::DeviceChanged(FName Device)
{
	// A result listener may assign a fallback profile to the active device. A nested
	// notification is folded into the outer dispatch, even when the first load failed.
	if (bNotifying) return;
	TGuardValue<bool> Guard(bNotifying, true);
	TArray<FName, TInlineAllocator<4>> Tried;
	while (Devices.IsValid())
	{
		const auto Id = GetLocalPlayer()->GetPlatformUserId();
		if (!Id.IsValid() || Id.GetInternalId() != AutomaticOwnerId)
		{
			SetAutomaticDeviceProfiles(false);
			return;
		}
		// Preserve unsaved edits on glyph-only changes. Bound callback chains, including A -> B -> A.
		if (Device == LastAppliedDevice || Tried.Contains(Device) || Tried.Num() >= 8) return;
		Tried.Add(Device);
		const bool bApplied = ApplyFromMemory(Device);
		if (!Devices.IsValid()) return;
		// Applying input preferences can switch accounts through a synchronous callback.
		if (GetLocalPlayer()->GetPlatformUserId() != Id)
		{
			SetAutomaticDeviceProfiles(false);
			return;
		}
		LastAppliedDevice = bApplied ? Device : NAME_None;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		if (auto* Bus = UEFMessageSubsystem::Get(this))
		{
			FEFInputProfileResultMessage Result;
			Result.LocalPlayerIndex = Bus->GetGameInstance()->GetLocalPlayers().IndexOfByKey(GetLocalPlayer());
			Result.bApplied = bApplied;
			Bus->PublishFrom(this, EFFrameworkMessages::InputProfileResult, Result);
		}
		if (!Devices.IsValid() || GetLocalPlayer()->GetPlatformUserId() != Id) return;
#endif
		OnDeviceProfileResult.Broadcast(Device, bApplied);
		if (!Devices.IsValid()) return;
		Device = Devices->GetDeviceProfileKey();
	}
}

bool UEFInputDeviceProfiles::SetAutomaticDeviceProfiles(bool bEnabled)
{
	if (bApplying || (bEnabled && bNotifying)) return false;
	DeviceListener.Unregister();
	if (Devices.IsValid()) Devices->OnDeviceChanged.RemoveAll(this);
	Devices.Reset();
	AutomaticOwnerId = INDEX_NONE;
	LastAppliedDevice = NAME_None;
	if (!bEnabled) return true;
	if (!ReadLibrary()) return false;
	Devices = GetLocalPlayer()->GetSubsystem<UEFInputDeviceSubsystem>();
	if (!Devices.IsValid()) return false;
	AutomaticOwnerId = OwnerId;
	DeviceListener = Devices->ListenForDeviceChanges(this, [this](FName Key) { DeviceChanged(Key); });
	if (!DeviceListener.IsValid()) Devices->OnDeviceChanged.AddUObject(this, &UEFInputDeviceProfiles::DeviceChanged);
	DeviceChanged(Devices->GetDeviceProfileKey());
	return true;
}

void UEFInputDeviceProfiles::Deinitialize()
{
	DeviceListener.Unregister();
	if (Devices.IsValid()) Devices->OnDeviceChanged.RemoveAll(this);
	Devices.Reset();
	OnDeviceProfileResult.Clear();
	Library = nullptr;
	Super::Deinitialize();
}
