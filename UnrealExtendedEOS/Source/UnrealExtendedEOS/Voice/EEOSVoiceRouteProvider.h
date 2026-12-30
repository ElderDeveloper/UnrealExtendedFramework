// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Audio/EFVoiceRouteProvider.h"
#include "Engine/GameInstance.h"
#include "Voice/EEOSVoiceSubsystem.h"

/** No new voice user or login. The existing subsystem owns EOS credentials and device recovery. */
class FEEOSVoiceRouteProvider final : public IEFVoiceRouteProvider
{
public:
	static FEEOSVoiceRouteProvider& Get()
	{
		static FEEOSVoiceRouteProvider Provider;
		return Provider;
	}

	virtual FName ProviderName() const override { return TEXT("EOS"); }

	virtual FEFVoiceRouteSnapshot Query(UGameInstance* Game) const override
	{
		FEFVoiceRouteSnapshot State;
		if (UEEOSVoiceSubsystem* Voice = Find(Game))
		{
			State.bReady = State.bCanSelectInput = true;
			// When unmixed voice is rendered by Unreal it follows the game's mixer.
			State.bCanSelectOutput = !Voice->IsVoiceRoutedThroughAudioEngine();
			State.Session = Voice->GetVoiceRouteGeneration();
			State.MaximumInputGain = 2.f;
			for (const auto& Info : Voice->GetInputDevices()) State.Inputs.Add(FEFVoiceEndpoint{Info.DeviceId, Info.DisplayName});
			if (State.bCanSelectOutput)
			{
				for (const auto& Info : Voice->GetOutputDevices()) State.Outputs.Add(FEFVoiceEndpoint{Info.DeviceId, Info.DisplayName});
			}
			// IVoiceChatUser setters are void. No effective device or post-AGC gain is inferred.
		}
		return State;
	}

	virtual bool SubmitDevice(UGameInstance* Game, bool bInput, const FString& Id) override
	{
		UEEOSVoiceSubsystem* Voice = Find(Game);
		if (!Voice || (!bInput && Voice->IsVoiceRoutedThroughAudioEngine())) return false;
		if (bInput) Voice->SetInputDevice(Id);
		else Voice->SetOutputDevice(Id);
		const auto State = Voice->GetAudioSettingsSnapshot();
		return bInput ? State.bInputDeviceSubmissionMade : State.bOutputDeviceSubmissionMade;
	}

	virtual bool SubmitInputGain(UGameInstance* Game, float Gain) override
	{
		UEEOSVoiceSubsystem* Voice = Find(Game);
		if (!Voice || !FMath::IsFinite(Gain) || Gain < 0.f || Gain > 2.f) return false;
		Voice->SetInputVolume(Gain);
		return Voice->GetAudioSettingsSnapshot().bInputSubmissionMade;
	}

private:
	static UEEOSVoiceSubsystem* Find(UGameInstance* Game)
	{
		auto* Voice = IsValid(Game) ? Game->GetSubsystem<UEEOSVoiceSubsystem>() : nullptr;
		return Voice && Voice->GetAudioSettingsSnapshot().bVoiceUserAvailable ? Voice : nullptr;
	}
};
