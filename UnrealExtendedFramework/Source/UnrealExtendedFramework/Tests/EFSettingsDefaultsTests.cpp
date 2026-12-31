// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/SaveGame/EFSettingsSaveGame.h"
#include "ModularSettings/Device/EFModularSettingsDeviceRules.h"
#include "ModularSettings/Settings/Examples/EFGraphicsSettings.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLocalPersistenceTest, "UnrealExtendedFramework.ModularSettings.LocalPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFLocalPersistenceTest::RunTest(const FString&)
{
	// Exercise the shared sync/async snapshot builder without touching the player's save slot.
	auto* Owner = NewObject<UEFModularSettingsSubsystem>(NewObject<UGameInstance>());
	Owner->DeviceRules.DeviceFamily = TEXT("Desktop");
	auto* Volume = NewObject<UEFModularSettingsFloat>(Owner);
	Volume->SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Audio.MasterVolume"));
	Volume->Scope = EEFSettingScope::User;
	Owner->RegisterSetting(Volume);
	auto* Device = NewObject<UEFModularSettingsMultiSelect>(Owner);
	Device->SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Audio.VoiceOutputDevice"));
	Device->Scope = EEFSettingScope::Device;
	Device->DefaultValue = TEXT("Default");
	Owner->RegisterSetting(Device);
	Device->ResetToDefault();
	TestTrue(TEXT("An empty option list can be reset before enumeration"), !Device->IsDirty() && Device->GetValueAsString().IsEmpty());
	Device->Values = { TEXT("USB"), TEXT("Default") };
	Device->ResetToDefault();
	TestEqual(TEXT("A later reset resolves the default"), Device->GetValueAsString(), Device->DefaultValue);
	Device->SaveCurrentValue();

	// A migration writes imported values before startup snapshots the applied rows.
	Owner->LoadedUserValues.Add(Volume->SettingTag, TEXT("0.5"));
	Owner->ApplyStoredValues();
	if (!TestTrue(TEXT("Loaded value awaits startup apply"), Volume->IsDirty() && Volume->Value == .5f)) return false;
	const auto* Imported = Owner->BuildSaveGame(/*bConfirmedOnly*/ false);
	if (!TestNotNull(TEXT("Migration snapshot"), Imported)) return false;
	TestEqual(TEXT("Imported choice survives migration"), Imported->StoredSettings.FindRef(Volume->SettingTag), FString(TEXT("0.5")));
	Volume->SaveCurrentValue();

	Volume->ResetToDefault();
	Device->SetValueFromString(TEXT("USB"));
	Device->SaveCurrentValue();
	const auto* Save = Owner->BuildSaveGame(/*bConfirmedOnly*/ true);
	if (!TestNotNull(TEXT("Instant device save"), Save)) return false;
	const auto* Bucket = Save->DeviceScopedSettings.Find(Owner->GetDeviceFamily());
	if (!TestNotNull(TEXT("Desktop bucket"), Bucket)) return false;
	TestEqual(TEXT("Instant choice is saved"), Bucket->Values.FindRef(Device->SettingTag), FString(TEXT("USB")));
	TestEqual(TEXT("Unconfirmed reset leaves volume on disk"), Save->StoredSettings.FindRef(Volume->SettingTag), FString(TEXT("0.5")));
	TestTrue(TEXT("Saving another row leaves the draft intact"), Volume->IsDirty() && Volume->Value == Volume->DefaultValue);
	Owner->RevertPendingChanges();
	TestEqual(TEXT("Cancel restores the previous volume"), Volume->Value, .5f);

	Volume->ResetToDefault();
	Volume->SaveCurrentValue();
	Device->ResetToDefault();
	const auto* Reset = Owner->BuildSaveGame(/*bConfirmedOnly*/ true);
	if (!TestNotNull(TEXT("Confirmed volume reset"), Reset)) return false;
	TestFalse(TEXT("Confirmed default is sparse"), Reset->StoredSettings.Contains(Volume->SettingTag));
	TestEqual(TEXT("Device draft retains the prior endpoint"), Reset->DeviceScopedSettings.FindRef(Owner->GetDeviceFamily()).Values.FindRef(Device->SettingTag), FString(TEXT("USB")));
	Volume->SetValue(.25f);
	Device->SaveCurrentValue();
	const auto* Defaults = Owner->BuildSaveGame(/*bConfirmedOnly*/ true);
	if (!TestNotNull(TEXT("Default device snapshot"), Defaults)) return false;
	TestTrue(TEXT("Draft cannot create an override for a default"), Defaults->StoredSettings.IsEmpty() && Defaults->DeviceScopedSettings.IsEmpty());
	const auto* Explicit = Owner->BuildSaveGame(/*bConfirmedOnly*/ false);
	if (!TestNotNull(TEXT("Explicit snapshot"), Explicit)) return false;
	TestEqual(TEXT("An explicit full snapshot keeps the current value"), Explicit->StoredSettings.FindRef(Volume->SettingTag), FString(TEXT("0.25")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFOverallQualityAloneTest, "UnrealExtendedFramework.ModularSettings.OverallQualityAlone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFOverallQualityAloneTest::RunTest(const FString&)
{
	// The setting as an older container asset holds it: four presets, no Custom, High authored, no other quality setting.
	// A world without a game instance cannot accidentally pick up the host project's quality settings.
	UWorld* IsolatedWorld = NewObject<UWorld>(GetTransientPackage());
	UEFOverallQualitySetting* Overall = NewObject<UEFOverallQualitySetting>(IsolatedWorld);
	Overall->Values = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Ultra") };
	Overall->DisplayNames.SetNum(4);
	Overall->DefaultValue = TEXT("High");
	Overall->OnRegistered();

	TestEqual(TEXT("without quality settings there is no preset to derive, so the authored default stands"), Overall->DeriveDefaultFromSubSettings(), FString());
	TestEqual(TEXT("Custom joins the options"), Overall->Values.Num(), 5);
	TestEqual(TEXT("last, where it is looked for"), Overall->Values.Last(), FString(UEFOverallQualitySetting::CustomOption));
	TestEqual(TEXT("with a name"), Overall->DisplayNames.Num(), 5);
	TestTrue(TEXT("a player cannot pick it"), Overall->IsOptionLocked(UEFOverallQualitySetting::CustomOption));
	Overall->SetValueFromString(UEFOverallQualitySetting::CustomOption);
	TestEqual(TEXT("a mix of levels can be saved as it"), Overall->GetValueAsString(), FString(UEFOverallQualitySetting::CustomOption));
	Overall->SetValueFromString(TEXT("Ultra"));
	TestEqual(TEXT("Ultra is a preset, not the custom mix"), Overall->GetValueAsString(), FString(TEXT("Ultra")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFHardwareRuleDisplayTest, "UnrealExtendedFramework.ModularSettings.HardwareRuleDisplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFHardwareRuleDisplayTest::RunTest(const FString&)
{
	FEFDeviceHardwareInfo Machine;
	Machine.GPUName = TEXT("NVIDIA GeForce RTX 3060");
	FEFModularSettingHardwareRule Large;
	Large.DisplayMegapixelsAtLeast = 6.f;
	FEFModularSettingHardwareRule Small;
	Small.DisplayMegapixelsBelow = 6.f;

	TestFalse(TEXT("an unknown display is not a large one"), EFDeviceRules::Matches(Large, Machine));
	TestFalse(TEXT("nor a small one"), EFDeviceRules::Matches(Small, Machine));
	Machine.DisplaySize = FIntPoint(3840, 2160);
	TestTrue(TEXT("4K is large"), EFDeviceRules::Matches(Large, Machine) && !EFDeviceRules::Matches(Small, Machine));
	Machine.DisplaySize = FIntPoint(2560, 1440);
	TestTrue(TEXT("1440p is not"), !EFDeviceRules::Matches(Large, Machine) && EFDeviceRules::Matches(Small, Machine));
	Large.GPUName = TEXT("RTX 4090");
	Machine.DisplaySize = FIntPoint(3840, 2160);
	TestFalse(TEXT("every condition of a rule must hold"), EFDeviceRules::Matches(Large, Machine));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
