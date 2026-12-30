// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "ModularSettings/Device/EFModularSettingsDeviceRules.h"
#include "ModularSettings/Settings/Examples/EFGraphicsSettings.h"
#include "UObject/Package.h"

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
