// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

enum class EEFAudioOutputState : uint8;
struct FEFAudioDeviceInfo;

/**
 * Where the game's sound belongs, from the player's choice and the devices connected now. A plain decision, kept apart
 * from the mixer and the system calls so that it is tested without a sound card; UEFAudioDeviceSubsystem keeps the mixer
 * on it.
 */
struct UNREALEXTENDEDFRAMEWORK_API FEFAudioOutputRoute
{
	/** The endpoint to play on. Empty when the system has no output device to offer. */
	FString DeviceID;

	/** The sound goes wherever the system's default device is: by choice, or in place of a chosen device that cannot play. */
	bool bFollowsDefault = true;

	/** A device was chosen, and the system's default stands in for it. */
	bool bStandIn = false;

	/**
	 * @param ChosenID   The device id the player chose; empty or "Default" follows the system.
	 * @param RefusedID  A chosen device that is connected but would not open; empty for none.
	 * @param Outputs    The output devices as listed now, the system's default flagged.
	 */
	static FEFAudioOutputRoute Resolve(const FString& ChosenID, const FString& RefusedID, const TArray<FEFAudioDeviceInfo>& Outputs);

	/** Whether a mixer on that device already plays where it should. A mixer that opened no device never does. */
	bool IsServedBy(const FString& MixerDeviceID, bool bMixerSilent) const;

	/**
	 * What to tell the player of a mixer found there. Unset while it is still on its way from another device: the last
	 * report stands until it has arrived, or a swap of a tenth of a second would read as a device that is not connected.
	 */
	TOptional<EEFAudioOutputState> Describe(const FString& MixerDeviceID, bool bMixerSilent) const;

	/** How long to wait for the nth request to move the mixer before asking again, in seconds. */
	static double RetryDelay(int32 Moves);
};
