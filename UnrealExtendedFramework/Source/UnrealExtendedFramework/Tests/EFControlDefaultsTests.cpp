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
	auto* Refreshed = NewObject<UEFTestDeviceOptions>();
	Refreshed->Values = { TEXT("USB"), TEXT("HDMI") };
	Refreshed->SelectedIndex = 1;
	Refreshed->bSwapOnRefresh = Refreshed->bRefreshBeforeApply = true;
	TestTrue(TEXT("Change survives a reorder inside EnsureFresh"), Refreshed->RequestChange(Refreshed->Values[1]));
	TestEqual(TEXT("Resolve the original ID after refresh"), Refreshed->GetValueAsString(), FString(TEXT("HDMI")));

	FEFModularSettingDeviceRule Rule;
	Rule.AllowedOptions = { TEXT("USB") };
	TArray<FString> Warnings;
	Devices->ApplyDeviceRule(&Rule, Warnings);
	Devices->Values.Add(TEXT("New headset"));
	const auto Offered = Devices->GetOfferedIndices();
	TestTrue(TEXT("Hidden options leave the original index intact"), Offered.Num() == 1 && Offered[0] == 2);
	TestFalse(TEXT("Hot-plug does not bypass the allowlist"), Devices->RequestChange(TEXT("New headset")));
	Devices->ApplyDeviceRule(nullptr, Warnings);
	TestTrue(TEXT("Reset rules release new options"), Devices->RequestChange(TEXT("New headset")));
	return true;
}
#endif
