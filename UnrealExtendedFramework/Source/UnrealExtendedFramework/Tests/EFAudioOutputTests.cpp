// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioMixerDevice.h"
#include "AudioThread.h"
#include "Engine/World.h"
#include "ModularSettings/Settings/AudioDevice/EFAudioDeviceSubsystem.h"
#include "ModularSettings/Settings/AudioDevice/EFAudioOutputRoute.h"
#include "Testing/EFTestHelpers.h"

namespace EFAudioOutputTests
{
	FEFAudioDeviceInfo Endpoint(const TCHAR* Id, bool bDefault, EEFAudioDeviceBackend Backend = EEFAudioDeviceBackend::WindowsCoreAudio)
	{
		FEFAudioDeviceInfo Device;
		Device.DeviceID = Id;
		Device.DeviceName = Id;
		Device.bIsDefaultDevice = bDefault;
		Device.bIsConnected = true;
		Device.bCanBeSelected = true;
		Device.Backend = Backend;
		return Device;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioOutputRouteTest, "UnrealExtendedFramework.AudioDevices.OutputRoute",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFAudioOutputRouteTest::RunTest(const FString&)
{
	using namespace EFAudioOutputTests;
	const TArray<FEFAudioDeviceInfo> Devices = {
		Endpoint(TEXT("Default"), true, EEFAudioDeviceBackend::PlatformDefault),
		Endpoint(TEXT("voice-headset"), false, EEFAudioDeviceBackend::UnrealVoiceChat),
		Endpoint(TEXT("{headset}"), false),
		Endpoint(TEXT("{speakers}"), true) };

	FEFAudioOutputRoute Route = FEFAudioOutputRoute::Resolve(TEXT("Default"), FString(), Devices);
	TestEqual(TEXT("the default choice plays on the endpoint that is the system's default, by its own id"), Route.DeviceID, FString(TEXT("{speakers}")));
	TestTrue(TEXT("and goes where the default goes"), Route.bFollowsDefault);
	TestFalse(TEXT("it stands in for nothing"), Route.bStandIn);
	TestEqual(TEXT("nothing chosen yet is the default choice"), FEFAudioOutputRoute::Resolve(FString(), FString(), Devices).DeviceID, FString(TEXT("{speakers}")));

	Route = FEFAudioOutputRoute::Resolve(TEXT("{HEADSET}"), FString(), Devices);
	TestEqual(TEXT("a chosen device plays"), Route.DeviceID, FString(TEXT("{headset}")));
	TestFalse(TEXT("and a change of the system's default leaves it alone"), Route.bFollowsDefault);

	Route = FEFAudioOutputRoute::Resolve(TEXT("{unplugged}"), FString(), Devices);
	TestEqual(TEXT("the system's default plays in place of a device that is not connected"), Route.DeviceID, FString(TEXT("{speakers}")));
	TestTrue(TEXT("as a stand-in"), Route.bStandIn && Route.bFollowsDefault);

	Route = FEFAudioOutputRoute::Resolve(TEXT("{headset}"), TEXT("{headset}"), Devices);
	TestTrue(TEXT("and in place of one that would not open"), Route.DeviceID == TEXT("{speakers}") && Route.bStandIn);
	TestTrue(TEXT("a voice backend's device is nothing the mixer can play on"),
		FEFAudioOutputRoute::Resolve(TEXT("voice-headset"), FString(), Devices).bStandIn);

	Route = FEFAudioOutputRoute::Resolve(TEXT("Default"), FString(), { Devices[0], Devices[1] });
	TestTrue(TEXT("without an endpoint there is nowhere to play"), Route.DeviceID.IsEmpty() && !Route.IsServedBy(FString(), false));

	Route = FEFAudioOutputRoute::Resolve(TEXT("Default"), FString(), Devices);
	TestTrue(TEXT("a mixer on the device is where it should be"), Route.IsServedBy(TEXT("{Speakers}"), false));
	TestFalse(TEXT("one that opened no device is not, though it still names the last one"), Route.IsServedBy(TEXT("{speakers}"), true));
	TestFalse(TEXT("nor is one on another device"), Route.IsServedBy(TEXT("{headset}"), false));
	TestTrue(TEXT("the player hears of a mixer that has arrived"), Route.Describe(TEXT("{speakers}"), false) == EEFAudioOutputState::Playing);
	TestTrue(TEXT("and of one without a device"), Route.Describe(TEXT("{speakers}"), true) == EEFAudioOutputState::Silent);
	TestFalse(TEXT("one still on its way is no news"), Route.Describe(TEXT("{headset}"), false).IsSet());
	TestTrue(TEXT("a stand-in is named as one"), FEFAudioOutputRoute::Resolve(TEXT("{unplugged}"), FString(), Devices).Describe(TEXT("{speakers}"), false)
		== EEFAudioOutputState::PlayingOnDefault);

	TestTrue(TEXT("a request is given time before the next"), FEFAudioOutputRoute::RetryDelay(1) >= 2.0);
	TestTrue(TEXT("later ones wait longer, within reason"), FEFAudioOutputRoute::RetryDelay(3) > FEFAudioOutputRoute::RetryDelay(1)
		&& FEFAudioOutputRoute::RetryDelay(50) <= 10.0);
	return true;
}

#if PLATFORM_WINDOWS
/**
 * The mixer sent to a device that does not exist runs on silently, which is how the engine leaves a game whose device failed
 * to open. Nothing in Windows changes after that, so only the subsystem's own check can bring the sound back.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioOutputRecoveryTest, "UnrealExtendedFramework.AudioDevices.OutputRecovers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFAudioOutputRecoveryTest::RunTest(const FString&)
{
	const TSharedRef<EFTest::FScopedGameInstance> Game = MakeShared<EFTest::FScopedGameInstance>();
	UEFAudioDeviceSubsystem* Devices = Game->GetSubsystem<UEFAudioDeviceSubsystem>();
	if (!TestNotNull(TEXT("a game instance has the device subsystem"), Devices))
	{
		return false;
	}
	const UWorld* World = Game->GetWorld();
	const FAudioDevice* AudioDevice = World ? World->GetAudioDeviceRaw() : nullptr;
	const bool bHasEndpoint = Devices->GetOutputDevices().ContainsByPredicate([](const FEFAudioDeviceInfo& Device)
	{
		return Device.Backend == EEFAudioDeviceBackend::WindowsCoreAudio && Device.bIsDefaultDevice;
	});
	if (!AudioDevice || !bHasEndpoint)
	{
		AddInfo(TEXT("No audio here (-nosound, or a machine without an output device): nothing to lose or to recover."));
		return true;
	}

	const TSharedRef<bool> bWasSilent = MakeShared<bool>(false);
	const Audio::FDeviceId AudioDeviceId = AudioDevice->DeviceID;
	auto IsPlaying = [Game, Devices] { return Devices->GetOutputStatus().State == EEFAudioOutputState::Playing; };

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the sound to be found playing"), IsPlaying, 15.f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([AudioDeviceId]
	{
		FAudioThread::RunCommandOnAudioThread([AudioDeviceId]
		{
			if (FAudioDevice* Device = FAudioDeviceManager::Get() ? FAudioDeviceManager::Get()->GetAudioDeviceRaw(AudioDeviceId) : nullptr)
			{
				static_cast<Audio::FMixerDevice*>(Device)->GetAudioMixerPlatform()->RequestDeviceSwap(
					TEXT("{0.0.0.00000000}.{00000000-0000-0000-0000-000000000000}"), true, TEXT("FEFAudioOutputRecoveryTest"));
			}
		});
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the lost output to be noticed"), [Game, Devices, bWasSilent]
	{
		*bWasSilent |= Devices->GetOutputStatus().State == EEFAudioOutputState::Silent;
		return *bWasSilent;
	}, 15.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the sound to come back by itself"), IsPlaying, 15.f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Game, Devices]
	{
		TestFalse(TEXT("on a device with a name"), Devices->GetOutputStatus().DeviceName.IsEmpty());
		return true;
	}));
	return true;
}
#endif

#endif // WITH_DEV_AUTOMATION_TESTS
