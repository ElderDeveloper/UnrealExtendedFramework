// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFFrameworkMessages.h"
#include "Messages/EFMessageSubsystem.h"
#endif
#include "Audio/EFVoiceRouteProvider.h"
#include "Engine/World.h"
#include "Features/IModularFeatures.h"
#include "Misc/ScopeExit.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/AudioDevice/EFVoiceSettings.h"
#include "Testing/EFTestHelpers.h"

namespace EFVoiceRouteTests
{
	class FProvider final : public IEFVoiceRouteProvider
	{
	public:
		virtual FName ProviderName() const override { return TEXT("TestAudioProvider"); }

		virtual FEFVoiceRouteSnapshot Query(UGameInstance* Game) const override
		{
			return Game == Owner ? Status : FEFVoiceRouteSnapshot{};
		}

		virtual bool SubmitDevice(UGameInstance* Game, bool bInput, const FString& Id) override
		{
			if (Game != Owner) return false;
			(bInput ? InputRequests : OutputRequests).Add(Id);
			return bAccept;
		}

		virtual bool SubmitInputGain(UGameInstance* Game, float Gain) override
		{
			if (Game != Owner) return false;
			GainRequests.Add(Gain);
			return bAccept;
		}

		UGameInstance* Owner = nullptr;
		FEFVoiceRouteSnapshot Status;
		TArray<FString> InputRequests;
		TArray<FString> OutputRequests;
		TArray<float> GainRequests;
		bool bAccept = true;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioVoiceRouteTest, "UnrealExtendedFramework.AudioDevices.VoiceRoute",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAudioVoiceRouteTest::RunTest(const FString&)
{
	using EState = EEFVoiceRequestState;
	using EDirection = EEFAudioDeviceType;
	EFTest::FScopedGameInstance Game;
	auto* Devices = Game.GetSubsystem<UEFAudioDeviceSubsystem>();
	auto* Settings = Game.GetSubsystem<UEFModularSettingsSubsystem>();
	if (!TestNotNull(TEXT("Devices"), Devices) || !TestNotNull(TEXT("Settings"), Settings) ||
		!TestNotNull(TEXT("World"), Game.GetWorld())) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());

	EFVoiceRouteTests::FProvider Adapter;
	Adapter.Owner = Game.Get();
	const FName Provider = Adapter.ProviderName();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus) return false;
	const auto Changes = MakeShared<int32>(0);
	auto Listener = Bus->RegisterListenerFrom<FEFVoiceRouteChangedMessage>(Devices, EFFrameworkMessages::VoiceRouteChanged,
		[Changes, Provider](FGameplayTag, const FEFVoiceRouteChangedMessage& Message)
		{
			if (Message.Provider == Provider) ++*Changes;
		});
	const int32 Baseline = Bus->CountListeners(EFFrameworkMessages::VoiceRouteChanged);
#endif
	const FName Feature = IEFVoiceRouteProvider::FeatureName();
	const FString Output = Devices->GetChosenDeviceID(EDirection::Output);
	const FString Input = Devices->GetChosenDeviceID(EDirection::Input);
	auto* Row = NewObject<UEFVoiceInputDeviceSetting>(Settings);
	Row->ModularSettingsSubsystem = Settings;
	Row->Provider = Provider;
	Row->OnRegistered();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	TestEqual(TEXT("One route row on the bus"), Bus->CountListeners(EFFrameworkMessages::VoiceRouteChanged), Baseline + 1);
	Devices->RefreshVoiceRoute(Provider);
	TestEqual(TEXT("First snapshot once, no duplicate refresh"), *Changes, 1);
#endif
	FEFModularSettingDeviceRule Hidden;
	Hidden.HiddenOptions.Add(TEXT("mic-b"));
	TArray<FString> Warnings;
	Row->ApplyDeviceRule(&Hidden, Warnings);
	TestFalse(TEXT("Offline preferences still obey hidden options"), Row->CanTakeValueOnThisDevice(TEXT("mic-b")));
	Row->SetValueFromString(TEXT("mic-b"));
	TestEqual(TEXT("Hidden device leaves the provider default selected"), Row->GetValueAsString(), FString(TEXT("Default")));
	FEFModularSettingDeviceRule Allowed;
	Allowed.AllowedOptions = {TEXT("Default"), TEXT("mic-b")};
	Row->ApplyDeviceRule(&Allowed, Warnings);
	TestTrue(TEXT("Allowlisted device can be restored before login"), Row->CanTakeValueOnThisDevice(TEXT("mic-b")));
	TestFalse(TEXT("Unlisted ID cannot enter the pending selection"), Row->CanTakeValueOnThisDevice(TEXT("mic-a")));
	Row->SetValueFromString(TEXT("mic-b"));
	Row->Apply();
	TestTrue(TEXT("Offline choice staged"), Devices->GetVoiceRouteStatus(Provider).InputState == EState::WaitingForProvider);
	TestEqual(TEXT("Offline row preserves choice"), Row->GetValueAsString(), FString(TEXT("mic-b")));
	TestTrue(TEXT("Voice output is independent"), Devices->SelectVoiceDevice(Provider, EDirection::Output, TEXT("Default")) == EState::WaitingForProvider);
	TestTrue(TEXT("No negative gain"), Devices->SetVoiceInputGain(Provider, -0.1f) == EState::Failed);
	TestTrue(TEXT("No overdrive above 2"), Devices->SetVoiceInputGain(Provider, 2.1f) == EState::Failed);
	auto* Gain = NewObject<UEFMicrophoneGainSetting>(Settings);
	Gain->ModularSettingsSubsystem = Settings;
	Gain->Provider = Provider;
	Gain->SetValue(1.5f);
	Gain->Apply();

	IModularFeatures::Get().RegisterModularFeature(Feature, &Adapter);
	ON_SCOPE_EXIT { IModularFeatures::Get().UnregisterModularFeature(Feature, &Adapter); };
	TestTrue(TEXT("Discovers optional provider"), Devices->GetVoiceProviders().Contains(Provider));
	Devices->RefreshVoiceRoute(Provider);
	TestTrue(TEXT("No new voice user while offline"), Adapter.InputRequests.IsEmpty() && Adapter.GainRequests.IsEmpty());

	auto& Session = Adapter.Status;
	Session.bReady = Session.bCanSelectInput = Session.bCanSelectOutput = true;
	Session.Inputs.Add({TEXT("mic-a"), TEXT("USB")});
	auto State = Devices->RefreshVoiceRoute(Provider);
	TestTrue(TEXT("Missing endpoint waits"), State.InputState == EState::WaitingForDevice && Adapter.InputRequests.IsEmpty());
	TestTrue(TEXT("Unsupported gain retained"), State.GainState == EState::Unsupported && Adapter.GainRequests.IsEmpty());
	TestTrue(TEXT("Default is submitted as empty ID"), State.OutputState == EState::Submitted &&
		Adapter.OutputRequests.Num() == 1 && Adapter.OutputRequests[0].IsEmpty());

	Session.Inputs.Add({TEXT("mic-b"), TEXT("USB")});
	Session.MaximumInputGain = 2.f;
	State = Devices->RefreshVoiceRoute(Provider);
	TestFalse(TEXT("Newly discovered devices still obey the allowlist"), Row->CanTakeValueOnThisDevice(TEXT("mic-a")));
	TestFalse(TEXT("Player requests obey the allowlist"), Row->RequestChange(TEXT("mic-a")));
	TestTrue(TEXT("Connected device submitted once"), Adapter.InputRequests.Num() == 1 && Adapter.InputRequests[0] == TEXT("mic-b"));
	TestTrue(TEXT("Provider gain enabled"), State.GainState == EState::Submitted && Adapter.GainRequests.Num() == 1 &&
		Adapter.GainRequests[0] == 1.5f);
	TestTrue(TEXT("Identical friendly names are selectable"), Row->DisplayNames.Num() == 3 &&
		Row->DisplayNames[1].ToString() != Row->DisplayNames[2].ToString());
	Row->ApplyDeviceRule(nullptr, Warnings);
	TestTrue(TEXT("Dropping the allowlist re-enables the endpoint"), Row->CanTakeValueOnThisDevice(TEXT("mic-a")));
	TestFalse(TEXT("Provider identifiers are case-sensitive"), Row->AreValuesEqual(TEXT("mic-b"), TEXT("MIC-B")));
	TestFalse(TEXT("A differently cased id is not an offered device"), Row->RequestChange(TEXT("MIC-B")));
	TestTrue(TEXT("Dispatch is not confirmation"), State.InputState == EState::Submitted);
	Session.EffectiveInput = FString(TEXT("mic-b"));
	Session.EffectiveInputGain = 1.5f;
	State = Devices->RefreshVoiceRoute(Provider);
	TestTrue(TEXT("Independent confirmation"), State.InputState == EState::Confirmed && State.GainState == EState::Confirmed);
	TestEqual(TEXT("No repeated request on poll"), Adapter.InputRequests.Num(), 1);

	Session.EffectiveInput.Reset();
	Session.EffectiveInputGain.Reset();
	State = Devices->RefreshVoiceRoute(Provider);
	TestTrue(TEXT("Lost confirmation leaves both requests pending"), State.InputState == EState::Submitted &&
		State.GainState == EState::Submitted);
	Devices->RefreshVoiceRoute(Provider);
	TestTrue(TEXT("Unknown values are not a device or gain change"), Adapter.InputRequests.Num() == 1 &&
		Adapter.GainRequests.Num() == 1);
	Session.EffectiveInput = FString(TEXT("mic-b"));
	Session.EffectiveInputGain = 1.5f;
	State = Devices->RefreshVoiceRoute(Provider);
	TestTrue(TEXT("Confirmation recovers without a write"), State.InputState == EState::Confirmed &&
		State.GainState == EState::Confirmed && Adapter.InputRequests.Num() == 1 && Adapter.GainRequests.Num() == 1);
	Session.EffectiveInput.Reset();
	Session.EffectiveInputGain.Reset();
	Session.Inputs.Pop();
	Devices->RefreshVoiceRoute(Provider);
	TestEqual(TEXT("Disconnected selection retained"), Row->GetValueAsString(), FString(TEXT("mic-b")));
	Session.Inputs.Add({TEXT("mic-b"), TEXT("Reconnected")});
	Devices->RefreshVoiceRoute(Provider);
	TestEqual(TEXT("Retry on replug"), Adapter.InputRequests.Num(), 2);
	++Session.Session;
	Devices->RefreshVoiceRoute(Provider);
	TestTrue(TEXT("Relog resubmits each preference once"), Adapter.InputRequests.Num() == 3 &&
		Adapter.OutputRequests.Num() == 2 && Adapter.GainRequests.Num() == 2);
	Adapter.bAccept = false;
	TestTrue(TEXT("Refusal visible"), Devices->SetVoiceInputGain(Provider, 1.f) == EState::Failed);
	Devices->RefreshVoiceRoute(Provider);
	TestEqual(TEXT("Failed request does not spin"), Adapter.GainRequests.Num(), 3);
	Adapter.bAccept = true;
	TestTrue(TEXT("Explicit retry allowed"), Devices->SetVoiceInputGain(Provider, 1.f) == EState::Submitted);
	Session.bCanSelectOutput = false;
	TestTrue(TEXT("Output managed by game mixer"), Devices->RefreshVoiceRoute(Provider).OutputState == EState::Unsupported);
	TestEqual(TEXT("Voice output never changes game output"), Devices->GetChosenDeviceID(EDirection::Output), Output);
	TestEqual(TEXT("Voice capture never changes meter input"), Devices->GetChosenDeviceID(EDirection::Input), Input);
	Session.Inputs.Add({TEXT("private-endpoint-id"), FString()});
	State = Devices->RefreshVoiceRoute(Provider);
	const auto* Unnamed = State.Inputs.FindByPredicate([](const FEFVoiceRouteOption& Option)
	{
		return Option.Id == TEXT("private-endpoint-id");
	});
	TestTrue(TEXT("A missing label does not reveal provider identifiers"),
		Unnamed && !Unnamed->Label.IsEmpty() && Unnamed->Label != Unnamed->Id);
	Row->OnUnregistered();
	Session.Inputs.Add({TEXT("added-later"), TEXT("New input")});
	Devices->RefreshVoiceRoute(Provider);
	TestFalse(TEXT("An unregistered row no longer receives route events"), Row->Values.Contains(TEXT("added-later")));
	Row->OnRegistered();
	TestTrue(TEXT("Registering again picks up the current session"), Row->Values.Contains(TEXT("added-later")));
	Row->OnUnregistered();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	TestEqual(TEXT("Route observation released"), Bus->CountListeners(EFFrameworkMessages::VoiceRouteChanged), Baseline);
	Listener.Unregister();
#endif
	TestFalse(TEXT("No automatic microphone loopback"), Devices->IsMicrophoneMonitorActive());
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFAudioLocalTests, "UnrealExtendedFramework.AudioDevices.LocalTests",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFAudioLocalTests::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Devices = Game.GetSubsystem<UEFAudioDeviceSubsystem>();
	if (!TestNotNull(TEXT("Devices"), Devices) || !TestNotNull(TEXT("World"), Game.GetWorld())) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());

	TestFalse(TEXT("No headphones, no sidetone"), Devices->StartMicrophoneMonitor(Game.Get(), true, false));
	TestTrue(TEXT("Visual only"), Devices->BeginInputMeter(Game.Get(), true) && !Devices->IsMicrophoneMonitorActive());
	TestFalse(TEXT("No permission, no sidetone"), Devices->StartMicrophoneMonitor(Game.Get(), false, true));
	TestFalse(TEXT("Permission loss clears prior visual consent"), Devices->IsInputMeterEnabled());
	TestFalse(TEXT("Missing consumer rejected"), Devices->StartMicrophoneMonitor(nullptr, true, true));
	Devices->BeginInputMeter(Game.Get(), true);
	Devices->RevokeMicrophonePermission();
	TestFalse(TEXT("No outstanding local demand"), Devices->IsInputMeterEnabled() || Devices->IsMicrophoneMonitorActive());
	TestFalse(TEXT("No clip, no output test"), Devices->TestOutput(nullptr));
	Devices->StopOutputTest();
	Devices->OutputHardwareProbe.BindLambda([](const FString&)
	{
		FEFAudioOutputHardware Result;
		Result.bFormatKnown = true;
		Result.SampleRate = 48000;
		Result.Channels = 6;
		Result.SpatialObjects = EEFSpatialAudioSupport::Unavailable;
		return Result;
	});
	const auto Hardware = Devices->GetOutputCapabilities();
	TestTrue(TEXT("Surround channel count alone cannot imply spatial support"), Hardware.Channels == 6 &&
		Hardware.SampleRate == 48000 && Hardware.SpatialObjects == EEFSpatialAudioSupport::Unavailable);
	Devices->OutputHardwareProbe.Unbind();
	return !HasAnyErrors();
}
#endif
