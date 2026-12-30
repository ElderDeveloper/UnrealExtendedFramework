// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/EFInputDeviceProfiles.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFDeviceProfileRoundTrip, "UnrealExtendedFramework.Input.DeviceProfileSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFDeviceProfileRoundTrip::RunTest(const FString&)
{
	auto* Data = NewObject<UEFDeviceControlsSave>();
	Data->Devices.Add(TEXT("KeyboardMouse")).Preferences.MouseSensitivityX = 2.5f;
	auto& Pad = Data->Devices.Add(TEXT("GenericGamepad"));
	Pad.KeyProfile = TEXT("Southpaw");
	Pad.Preferences.StickCenter = FVector2D(0.05, 0.12);
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Serialize without touching a user's slots"), UGameplayStatics::SaveGameToMemory(Data, Bytes))) return false;
	const auto* Loaded = Cast<UEFDeviceControlsSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestTrue(TEXT("Schema and count"), Loaded && Loaded->Version == 1 && Loaded->Devices.Num() == 2)) return false;
	const auto* Restored = Loaded->Devices.Find(TEXT("GenericGamepad"));
	TestTrue(TEXT("Profile and calibration persist"), Restored && Restored->KeyProfile == Pad.KeyProfile &&
		Restored->Preferences.StickCenter.Equals(Pad.Preferences.StickCenter) && Restored->Preferences.IsValid());
	TestTrue(TEXT("Device settings stay separate"), Restored && Restored->Preferences.MouseSensitivityX == 1.f);
	return true;
}
#endif
