// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/EFInputDeviceSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputDeviceTest, "UnrealExtendedFramework.Input.Devices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFInputDeviceTest::RunTest(const FString&)
{
	using EDevice = EEFInputDeviceType;
	using FService = UEFInputDeviceSubsystem;
	auto* First = NewObject<FService>(NewObject<ULocalPlayer>(GEngine));
	auto* Second = NewObject<FService>(NewObject<ULocalPlayer>(GEngine));
	int32 Changes = 0;
	const auto Handle = First->OnDeviceChanged.AddLambda([&](FName Key)
	{
		++Changes;
		TestEqual(TEXT("Listeners see committed profile"), First->GetDeviceProfileKey(), Key);
	});

	TestTrue(TEXT("Function keys are keyboard input"), FService::ClassifyKey(EKeys::F9) == EDevice::KeyboardMouse);
	TestTrue(TEXT("Unmapped keys ignored"), FService::ClassifyKey(FKey()) == EDevice::Unknown);
	First->ObserveAxis(EKeys::Gamepad_LeftX, -0.1f, 3);
	First->ReportInputDevice(EDevice::Unknown);
	TestEqual(TEXT("No signal from idle stick drift"), Changes, 0);
	First->ObserveAxis(EKeys::Gamepad_LeftX, -0.5f, 3);
	First->ObserveKey(EKeys::Gamepad_FaceButton_Bottom, 3);
	TestEqual(TEXT("One transition for repeated pad input"), Changes, 1);
	TestTrue(TEXT("No inferred vendor"), First->GetCurrentInputDevice() == EDevice::GenericGamepad);
	TestTrue(TEXT("Independent local players"), Second->GetCurrentInputDevice() == EDevice::KeyboardMouse);

	First->ObserveKey(EKeys::F9, 0);
	First->ObserveAxis(EKeys::Gamepad_LeftX, -0.9f, 3);
	TestEqual(TEXT("Held stick cannot steal keyboard focus"), Changes, 2);
	First->ObserveAxis(EKeys::Gamepad_LeftX, 0.05f, 3);
	First->ObserveAxis(EKeys::Gamepad_LeftX, 0.5f, 3);
	TestEqual(TEXT("New gesture reactivates gamepad"), Changes, 3);

	First->SetDeviceProfileKey(EDevice::PlayStation, TEXT("Pad"));
	TestEqual(TEXT("Configuring inactive category emits nothing"), Changes, 3);
	First->SetGamepadTypeOverride(EDevice::PlayStation);
	TestTrue(TEXT("Glyph override applied"), First->GetCurrentInputDevice() == EDevice::PlayStation);
	TestEqual(TEXT("Custom profile selected"), First->GetDeviceProfileKey(), FName(TEXT("Pad")));
	First->SetDeviceProfileKey(EDevice::PlayStation, NAME_None);
	TestEqual(TEXT("Default profile restored"), First->GetDeviceProfileKey(), FName(TEXT("PlayStation")));
	First->SetGamepadTypeOverride(EDevice::Unknown);
	TestTrue(TEXT("Override removed"), First->GetCurrentInputDevice() == EDevice::GenericGamepad);
	First->ReportInputDevice(EDevice::Touch);
	TestEqual(TEXT("Touch profile"), First->GetDeviceProfileKey(), FName(TEXT("Touch")));
	TestEqual(TEXT("Profile changes broadcast exactly once"), Changes, 7);
	First->OnDeviceChanged.Remove(Handle);
	return true;
}
#endif
