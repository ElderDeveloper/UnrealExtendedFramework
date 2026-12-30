// Copyright Moon Punch Games. All Rights Reserved.

#include "ModularSettings/Settings/Examples/EFInputSettings.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "EFControlTestTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFControlDefaultsTest, "UnrealExtendedFramework.Input.Defaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFControlDefaultsTest::RunTest(const FString&)
{
	auto* Row = NewObject<UEFModularSettingsInput>();
	Row->ResetToDefault();
	Row->SetValueFromString(TEXT("Invalid_EF_Key"));
	TestFalse(TEXT("No default leaves the binding unset"), Row->CurrentKey.IsValid());
	TestFalse(TEXT("An unknown key is rejected at the change gate"), Row->RequestChange(TEXT("Invalid_EF_Key")));
	TestTrue(TEXT("A known default can be configured"), Row->SetDefaultValueFromString(EKeys::SpaceBar.ToString()));
	Row->ResetToDefault();
	Row->SaveCurrentValue();
	TestEqual(TEXT("Sparse saves compare like for like"), Row->GetValueToSave(), Row->GetDefaultValueAsString());
	TestTrue(TEXT("Alternative key accepted"), Row->RequestChange(EKeys::Enter.ToString()));
	TestTrue(TEXT("New value is pending"), Row->IsDirty() && Row->CurrentKey == EKeys::Enter);
	Row->RevertToSavedValue();
	TestTrue(TEXT("Saved key restored"), !Row->IsDirty() && Row->CurrentKey == EKeys::SpaceBar);
	auto* Devices = NewObject<UEFTestDeviceOptions>();
	Devices->Values = { TEXT("Default"), TEXT("USB") };
	Devices->SelectedIndex = 1;
	Devices->SaveCurrentValue();
	Devices->SetSelectedIndex(0);
	Devices->Values = { TEXT("Default"), TEXT("HDMI"), TEXT("USB") };
	Devices->RevertToSavedValue();
	TestTrue(TEXT("Rollback restores the device ID once after list reorder"),
		Devices->SelectedIndex == 2 && Devices->Applies == 1 && !Devices->IsDirty());
	return true;
}
#endif
