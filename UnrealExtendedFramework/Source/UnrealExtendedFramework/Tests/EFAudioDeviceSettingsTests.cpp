// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/AudioDevice/EFAudioDeviceSubsystem.h"
#include "ModularSettings/Settings/Examples/EFAudioSettings.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioMeterDemandTest, "UnrealExtendedFramework.AudioDevices.MeterDemand",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAudioMeterDemandTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	UEFAudioDeviceSubsystem* Devices = Game.GetSubsystem<UEFAudioDeviceSubsystem>();
	UWorld* World = Game.GetWorld();
	if (!TestNotNull(TEXT("Devices"), Devices) || !TestNotNull(TEXT("World"), World)) return false;
	World->SetGameInstance(Game.Get());

	TestTrue(TEXT("Startup does not open the microphone"), Devices->InputMeters.IsEmpty() && !Devices->InputLevelCapture.IsValid());
	TestFalse(TEXT("Missing permission denied"), Devices->BeginInputMeter(Game.Get(), false));
	TestEqual(TEXT("Passive reads, including endpoint peaks, are silent"), Devices->GetCurrentInputLevelRaw(), 0.f);
	TestTrue(TEXT("Permission alone never starts capture"), Devices->BeginInputMeter(Game.Get(), true) &&
		Devices->BeginInputMeter(Game.Get(), true) && Devices->InputMeters.Num() == 1 && !Devices->InputLevelCapture.IsValid());
	TestTrue(TEXT("Two independent consumers"), Devices->BeginInputMeter(World, true) && Devices->InputMeters.Num() == 2);
	// No real audio reads in this test, even if the machine has a working capture device.
	Devices->InputLevelCaptureRetryAttempts = 3;
	Devices->EndInputMeter(World);
	TestTrue(TEXT("One remaining consumer"), Devices->InputMeters.Num() == 1 && Devices->InputLevelCaptureRetryAttempts == 3);
	TestFalse(TEXT("Permission loss removes the consumer"), Devices->BeginInputMeter(Game.Get(), false));
	TestTrue(TEXT("Last consumer retires retries"), Devices->InputMeters.IsEmpty() && !Devices->InputLevelCaptureRetryAttempts);
	Devices->BeginInputMeter(Game.Get(), true);
	Devices->OnMeterWorldCleanup(World, false, true);
	TestTrue(TEXT("Surviving owner cannot carry consent into a new world"), Devices->InputMeters.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioDeviceOptionsTest, "UnrealExtendedFramework.AudioDevices.Options",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAudioDeviceOptionsTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Devices = Game.GetSubsystem<UEFAudioDeviceSubsystem>();
	auto* Settings = Game.GetSubsystem<UEFModularSettingsSubsystem>();
	if (!TestNotNull(TEXT("Devices"), Devices) || !TestNotNull(TEXT("Settings"), Settings) ||
		!TestNotNull(TEXT("World"), Game.GetWorld())) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	Devices->OutputDevices.Reset();
	Devices->InputDevices.Reset();
	Devices->PreferredDeviceIdAliases.Reset();
	Devices->AddPlatformDefaultFallbacks();
	TestFalse(TEXT("Default-only output cannot switch"), Devices->IsOutputDeviceSelectionSupported());
	TestFalse(TEXT("Default-only input cannot switch"), Devices->IsInputDeviceSelectionSupported());
	auto* Option = NewObject<UEFModularAudioSettingOutputDevice>(Settings);
	Option->ModularSettingsSubsystem = Settings;
	Option->OnRegistered();
	TestEqual(TEXT("Default is still offered"), Option->Values.Num(), 1);

	FEFAudioDeviceInfo Pair;
	Pair.DeviceName = TEXT("USB Headset");
	Pair.DeviceID = TEXT("test-endpoint-b");
	Pair.Backend = EEFAudioDeviceBackend::WindowsCoreAudio;
	Pair.bIsConnected = Pair.bCanBeSelected = true;
	Devices->AddOrUpdateDevice(Pair);
	Pair.DeviceID = TEXT("test-endpoint-a");
	Devices->AddOrUpdateDevice(Pair);
	Devices->RememberDeviceNames();
	Devices->OnDeviceCacheChanged.Broadcast();
	if (!TestTrue(TEXT("Hotplug published both devices"), Option->Values.Num() == 3 && Option->DisplayNames.Num() == 3)) return false;
	TestTrue(TEXT("Selectable real output"), Devices->IsOutputDeviceSelectionSupported());
	TestTrue(TEXT("Identical devices have independent labels"), Option->DisplayNames[1].ToString() != Option->DisplayNames[2].ToString());
	const FString Choice = Option->Values[2];
	Option->SetValueFromString(Choice);
	Devices->OutputDevices.RemoveAll([&Choice](const FEFAudioDeviceInfo& Device){ return Device.DeviceID == Choice; });
	Devices->OnDeviceCacheChanged.Broadcast();
	TestEqual(TEXT("Unplugged preferred ID retained"), Option->GetValueAsString(), Choice);
	Pair.DeviceID = Choice;
	Pair.DeviceName = TEXT("Renamed Headset");
	Devices->AddOrUpdateDevice(Pair);
	Devices->OnDeviceCacheChanged.Broadcast();
	TestEqual(TEXT("Reconnection preserves selection after reorder"), Option->GetValueAsString(), Choice);
	TestTrue(TEXT("New label visible"), Option->DisplayNames.IsValidIndex(Option->SelectedIndex) &&
		Option->DisplayNames[Option->SelectedIndex].ToString() == Pair.DeviceName);
	return true;
}
#endif
