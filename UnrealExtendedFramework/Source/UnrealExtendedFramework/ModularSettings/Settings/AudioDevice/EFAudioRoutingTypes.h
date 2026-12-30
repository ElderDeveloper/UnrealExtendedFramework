// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFAudioRoutingTypes.generated.h"

UENUM(BlueprintType)
enum class EEFVoiceRequestState : uint8
{
	Unset,
	WaitingForProvider,
	WaitingForDevice,
	Unsupported,
	/** The adapter accepted the request. The effective route may still differ. */
	Submitted,
	/** The adapter separately reported a matching effective route. */
	Confirmed,
	Failed
};

USTRUCT(BlueprintType)
struct FEFVoiceRouteOption
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	FString Id;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	FString Label;

	bool operator==(const FEFVoiceRouteOption& Other) const
	{
		return Id.Equals(Other.Id, ESearchCase::CaseSensitive) && Label.Equals(Other.Label, ESearchCase::CaseSensitive);
	}
};

/** Device IDs belong to this provider only. Empty means unset. "Default" follows the provider's default. */
USTRUCT(BlueprintType)
struct FEFVoiceRouteStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	FName Provider;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	bool bReady = false;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	bool bCanSelectInput = false;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	bool bCanSelectOutput = false;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	TArray<FEFVoiceRouteOption> Inputs;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	TArray<FEFVoiceRouteOption> Outputs;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	FString RequestedInput;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	FString RequestedOutput;

	/** Negative when gain is unavailable. */
	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	float MaximumInputGain = -1.f;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	float RequestedGain = -1.f;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	EEFVoiceRequestState InputState = EEFVoiceRequestState::Unset;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	EEFVoiceRequestState OutputState = EEFVoiceRequestState::Unset;

	UPROPERTY(BlueprintReadOnly, Category = "Voice")
	EEFVoiceRequestState GainState = EEFVoiceRequestState::Unset;

	uint64 Session = 0;

	bool operator==(const FEFVoiceRouteStatus& Other) const
	{
		return Provider == Other.Provider && Session == Other.Session && bReady == Other.bReady
			&& bCanSelectInput == Other.bCanSelectInput && bCanSelectOutput == Other.bCanSelectOutput
			&& Inputs == Other.Inputs && Outputs == Other.Outputs && MaximumInputGain == Other.MaximumInputGain
			&& RequestedInput.Equals(Other.RequestedInput, ESearchCase::CaseSensitive)
			&& RequestedOutput.Equals(Other.RequestedOutput, ESearchCase::CaseSensitive) && RequestedGain == Other.RequestedGain
			&& InputState == Other.InputState && OutputState == Other.OutputState && GainState == Other.GainState;
	}
};

UENUM(BlueprintType)
enum class EEFSpatialAudioSupport : uint8
{
	Unknown,
	Unavailable,
	Available
};

/** Endpoint mix format and hardware/OS availability. No inference about the game's enabled DSP. */
USTRUCT(BlueprintType)
struct FEFAudioOutputHardware
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	bool bFormatKnown = false;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	int32 SampleRate = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	int32 Channels = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	EEFSpatialAudioSupport SpatialObjects = EEFSpatialAudioSupport::Unknown;

	UPROPERTY(BlueprintReadOnly, Category = "Audio")
	int32 MaxDynamicObjects = 0;
};

/** Optional platform override, called on the game thread. Use BindUObject for a weak owner. */
DECLARE_DELEGATE_RetVal_OneParam(FEFAudioOutputHardware, FEFOutputHardwareProbe, const FString& /* DeviceID */);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEFVoiceRouteChanged, const FEFVoiceRouteStatus&, Status);
