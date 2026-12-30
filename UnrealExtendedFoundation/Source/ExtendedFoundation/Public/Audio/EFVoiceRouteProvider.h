// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Features/IModularFeature.h"

class UGameInstance;

/** Voice-device IDs are provider-local. Empty ID means follow the provider default. */
struct FEFVoiceEndpoint
{
	FString Id;
	FString Label;
};

struct FEFVoiceRouteSnapshot
{
	bool bReady = false;
	/** Changes when the logged-in voice user changes. Do not use player IDs here. */
	uint64 Session = 0;
	bool bCanSelectInput = false;
	bool bCanSelectOutput = false;
	/** Negative when the provider cannot set microphone gain. Unity gain is 1. */
	float MaximumInputGain = -1.f;
	TArray<FEFVoiceEndpoint> Inputs, Outputs;
	/** Set only with positive backend confirmation, never from a requested value. */
	TOptional<FString> EffectiveInput, EffectiveOutput;
	TOptional<float> EffectiveInputGain;
};

/**
 * Optional game-thread adapter. Register once per provider using IModularFeatures, unregister
 * before module shutdown. Operate only on the supplied game's existing voice session.
 * A true return means submitted, not proof the OS or service applied the change.
 */
class IEFVoiceRouteProvider : public IModularFeature
{
public:
	static FName FeatureName() { return TEXT("ExtendedFoundation.VoiceRoute"); }
	virtual FName ProviderName() const = 0;
	virtual FEFVoiceRouteSnapshot Query(UGameInstance* Game) const = 0;
	virtual bool SubmitDevice(UGameInstance* Game, bool bInput, const FString& Id) = 0;
	virtual bool SubmitInputGain(UGameInstance* Game, float Gain) = 0;
};
