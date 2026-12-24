// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAudioOutputRoute.h"

#include "EFAudioDeviceSubsystem.h"

FEFAudioOutputRoute FEFAudioOutputRoute::Resolve(const FString& ChosenID, const FString& RefusedID, const TArray<FEFAudioDeviceInfo>& Outputs)
{
	// Only the system's own endpoints can be played on: the list also holds the "Default" entry, and a voice backend's
	// devices the mixer knows nothing about.
	auto IsEndpoint = [](const FEFAudioDeviceInfo& Device)
	{
		return Device.Backend == EEFAudioDeviceBackend::WindowsCoreAudio && Device.bIsConnected;
	};

	FEFAudioOutputRoute Route;
	Route.bStandIn = !ChosenID.IsEmpty() && !ChosenID.Equals(TEXT("Default"), ESearchCase::IgnoreCase);
	if (Route.bStandIn && !ChosenID.Equals(RefusedID, ESearchCase::IgnoreCase))
	{
		if (const FEFAudioDeviceInfo* Chosen = Outputs.FindByPredicate([&](const FEFAudioDeviceInfo& Device)
		{
			return IsEndpoint(Device) && Device.DeviceID.Equals(ChosenID, ESearchCase::IgnoreCase);
		}))
		{
			Route.DeviceID = Chosen->DeviceID;
			Route.bFollowsDefault = false;
			Route.bStandIn = false;
			return Route;
		}
	}

	if (const FEFAudioDeviceInfo* SystemDefault = Outputs.FindByPredicate([&](const FEFAudioDeviceInfo& Device)
	{
		return IsEndpoint(Device) && Device.bIsDefaultDevice;
	}))
	{
		// The endpoint itself, never the engine's empty "current default": a swap to an empty id leaves the engine
		// without the session events that report a format change or an exclusive application (RegisterForSessionEvents).
		Route.DeviceID = SystemDefault->DeviceID;
	}
	return Route;
}

bool FEFAudioOutputRoute::IsServedBy(const FString& MixerDeviceID, const bool bMixerSilent) const
{
	return !bMixerSilent && !DeviceID.IsEmpty() && DeviceID.Equals(MixerDeviceID, ESearchCase::IgnoreCase);
}

TOptional<EEFAudioOutputState> FEFAudioOutputRoute::Describe(const FString& MixerDeviceID, const bool bMixerSilent) const
{
	if (bMixerSilent)
	{
		return EEFAudioOutputState::Silent;
	}
	if (!IsServedBy(MixerDeviceID, bMixerSilent))
	{
		return {};
	}
	return bStandIn ? EEFAudioOutputState::PlayingOnDefault : EEFAudioOutputState::Playing;
}

double FEFAudioOutputRoute::RetryDelay(const int32 Moves)
{
	// A swap takes the engine up to about a second. A device another application holds is asked for ever more rarely.
	return FMath::Clamp(2.0 * Moves, 2.0, 10.0);
}
