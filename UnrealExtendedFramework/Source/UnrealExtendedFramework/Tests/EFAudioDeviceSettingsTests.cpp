// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
#include "EFFrameworkMessages.h"
#include "ModularSettings/UI/Audio/EFSettingsWidgetAudioDevice.h"
#endif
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
	Devices->BeginInputMeter(World, true);
	TestTrue(TEXT("A different consumer cannot re-enable revoked widget consent"),
		Devices->HasInputMeter(World) && !Devices->HasInputMeter(Game.Get()));
	Devices->EndInputMeter(World);
	Devices->BeginInputMeter(Game.Get(), true);

	// A default selection is a persistent sentinel. A change in the physical input must invalidate
	// the stream even when both devices stay connected and the sentinel itself never disappears.
	using EUpdate = UEFAudioDeviceSubsystem::ECacheUpdate;
	FEFAudioDeviceInfo First;
	First.DeviceType = EEFAudioDeviceType::Input;
	First.Backend = EEFAudioDeviceBackend::WindowsCoreAudio;
	First.DeviceID = TEXT("first-mic");
	First.DeviceName = TEXT("First");
	First.bIsInputDevice = First.bIsConnected = First.bIsDefaultDevice = true;
	FEFAudioDeviceInfo Second = First;
	Second.DeviceID = TEXT("second-mic");
	Second.DeviceName = TEXT("Second");
	Second.bIsDefaultDevice = false;
	Devices->ActiveInputDeviceID = TEXT("Default");
	Devices->ApplyDeviceSnapshot({First, Second}, EUpdate::Initial);
	Devices->InputLevelCaptureRetryAttempts = 3;
	Devices->ApplyDeviceSnapshot({Second, First}, EUpdate::Manual);
	TestEqual(TEXT("Reorder alone preserves backoff"), Devices->InputLevelCaptureRetryAttempts, 3);
	bool bResetBeforePublish = false;
	const auto Subscription = Devices->OnDeviceCacheChanged.AddLambda([&]()
	{
		bResetBeforePublish = Devices->InputLevelCaptureRetryAttempts == 0;
	});
	First.bIsDefaultDevice = false;
	Second.bIsDefaultDevice = true;
	Devices->ApplyDeviceSnapshot({First, Second}, EUpdate::Manual);
	Devices->OnDeviceCacheChanged.Remove(Subscription);
	TestTrue(TEXT("New default invalidates the old capture before consumers run"), bResetBeforePublish);
	TestTrue(TEXT("Switch keeps explicit visual consent"), Devices->HasInputMeter(Game.Get()));
	Devices->ActiveInputDeviceID = First.DeviceID;
	Devices->InputLevelCaptureRetryAttempts = 3;
	Devices->ApplyDeviceSnapshot({Second}, EUpdate::Manual);
	TestTrue(TEXT("Unplug clears old capture but preserves chosen endpoint"),
		!Devices->InputLevelCaptureRetryAttempts && Devices->GetChosenDeviceID(EEFAudioDeviceType::Input) == First.DeviceID);

	// Exercise the same demand tracking as the fallback without starting FFT on the editor's master mix.
	Devices->OutputStatus = FEFAudioOutputStatus();
	Devices->ActiveOutputDeviceID = TEXT("Default");
	TestTrue(TEXT("Default output is metered"), Devices->IsMeteringActiveOutput(TEXT("Default")));
	TestFalse(TEXT("The master mix cannot preview a different output"), Devices->IsMeteringActiveOutput(TEXT("headset")));
	Devices->TrackOutputMeter(Game.Get());
	Devices->TrackOutputMeter(Game.Get());
	Devices->TrackOutputMeter(World);
	TestEqual(TEXT("One registration per output consumer"), Devices->OutputMeters.Num(), 2);
	Devices->EndOutputMeter(Game.Get());
	TestTrue(TEXT("Closing one meter leaves the other active"), Devices->HasOutputMeterDemand(0.));
	Devices->EndOutputMeter(World);
	TestFalse(TEXT("Last widget releases the analyzer immediately"), Devices->HasOutputMeterDemand(0.));
	TestTrue(TEXT("Output meter lifetime is independent of input consent"), Devices->HasInputMeter(Game.Get()));
	Devices->TrackOutputMeter(nullptr);
	Devices->TrackOutputMeter(World);
	Devices->EndOutputMeter(World);
	const double Deadline = Devices->DirectOutputMeterDeadline;
	TestTrue(TEXT("Direct polling survives widget teardown"), Devices->HasOutputMeterDemand(Deadline - 0.5));
	TestFalse(TEXT("An idle direct read expires without another query"), Devices->HasOutputMeterDemand(Deadline));
	Devices->TrackOutputMeter(Game.Get());
	Devices->OutputAnalysisWorld = World;
	Devices->OnMeterWorldCleanup(World, false, true);
	TestTrue(TEXT("Travel clears widget and direct output demand"), !Devices->HasOutputMeterDemand(0.) &&
		!Devices->OutputAnalysisWorld.IsValid());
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
	FEFModularSettingDeviceRule Hidden;
	Hidden.HiddenOptions.Add(Choice);
	TArray<FString> Warnings;
	Option->ApplyDeviceRule(&Hidden, Warnings);
	TestFalse(TEXT("A known endpoint cannot bypass a hidden option"), Option->CanTakeValueOnThisDevice(Choice));
	Option->ApplyDeviceRule(nullptr, Warnings);
	TestTrue(TEXT("Removing the rule allows the endpoint"), Option->CanTakeValueOnThisDevice(Choice));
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
	Option->OnUnregistered();
	Pair.DeviceID = TEXT("new-endpoint");
	Devices->AddOrUpdateDevice(Pair);
	Devices->OnDeviceCacheChanged.Broadcast();
	TestFalse(TEXT("An unregistered row ignores hotplug"), Option->Values.Contains(Pair.DeviceID));
	Option->OnRegistered();
	TestTrue(TEXT("Registering again picks up the current endpoints"), Option->Values.Contains(Pair.DeviceID));
	Option->OnUnregistered();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	// Synthetic endpoint observations only. Do not open capture or move the game mixer.
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus) return false;
	const FGameplayTag Channel = EFFrameworkMessages::ActiveAudioDeviceChanged;
	const int32 Initial = Bus->CountListeners(Channel);
	auto* Widget = NewObject<UEFSettingsWidgetAudioDevice>(Game.Get());
	Widget->SetDeviceEventOwner(Devices);
	Widget->SetDeviceEventOwner(Devices);
	TestTrue(TEXT("Widget binds once through Foundation"), Widget->ActiveDeviceListener.IsValid() &&
		Bus->CountListeners(Channel) == Initial + 1 && !Devices->OnActiveAudioDeviceChanged.IsAlreadyBound(
			Widget, &UEFSettingsWidgetAudioDevice::HandleActiveAudioDeviceChanged));
	Widget->SetDeviceEventOwner(nullptr);
	TestEqual(TEXT("Closing the row releases the listener"), Bus->CountListeners(Channel), Initial);
	FString Seen;
	auto Listener = Bus->RegisterListenerFrom<FEFActiveAudioDeviceChangedMessage>(Devices, Channel,
		[&Seen](FGameplayTag, const FEFActiveAudioDeviceChangedMessage& Event) { Seen += Event.bInput ? TEXT("I") : TEXT("O"); });
	Devices->ObserveActiveEndpoint(EEFAudioDeviceType::Output, TEXT("private_output"), true);
	Devices->ObserveActiveEndpoint(EEFAudioDeviceType::Output, TEXT("private_output"));
	Devices->ActiveInputDeviceID = TEXT("private_microphone");
	Devices->ObserveActiveInput();
	TestTrue(TEXT("Initial reading, same endpoint and missing mic stay silent"), Seen.IsEmpty());
	Pair.DeviceType = EEFAudioDeviceType::Input;
	Pair.bIsInputDevice = true;
	Pair.DeviceID = Devices->ActiveInputDeviceID;
	Devices->AddOrUpdateDevice(Pair);
	Devices->ObserveActiveInput();
	Pair.DeviceName = TEXT("renamed");
	Devices->AddOrUpdateDevice(Pair);
	Devices->ObserveActiveInput();
	Devices->ObserveActiveEndpoint(EEFAudioDeviceType::Output, TEXT("another_output"));
	Devices->ObserveActiveEndpoint(EEFAudioDeviceType::Output, TEXT("another_output"));
	TestEqual(TEXT("One notification per confirmed device, independent of the label"), Seen, TEXT("IO"));
	Listener.Unregister();
#endif
	return true;
}
#endif
