// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Sound/SoundEffectSubmix.h"
#include "EFAccessibilitySubmix.generated.h"

#if !UE_BUILD_SHIPPING
struct FEFStereoMeter;
#endif

USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFAccessibilitySubmixSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Accessibility")
	bool bMono = false;

	/** -1 = left, +1 = right. Attenuates the opposite side after mono folding. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Accessibility", meta = (ClampMin = "-1", ClampMax = "1"))
	float Balance = 0.f;

	/** Night, Normal or Wide. Unknown names select Normal. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Accessibility")
	FName DynamicRange = TEXT("Normal");

	/** Use a render snapshot so a PIE session cannot edit the authored preset. */
	FEFAccessibilitySubmixSettings ForPlayback(bool bFold, float Pan, FName Range) const;

#if !UE_BUILD_SHIPPING
	// Copied with the preset's settings. The renderer never dereferences a UObject.
	TSharedPtr<FEFStereoMeter, ESPMode::ThreadSafe> Meter;
#endif
};

/** One instance per audio render stream. Sizes are interleaved sample counts. */
class UNREALEXTENDEDFRAMEWORK_API FEFAccessibilityDSP
{
public:
	void Init(float SampleRate);
	void SetControls(const FEFAccessibilitySubmixSettings& Controls);
	void Process(const float* Input, int32 InputSamples, int32 Inputs, float* Output, int32 OutputSamples, int32 Outputs);

private:
	struct FGains
	{
		float Mono = 0.f;
		float Balance = 0.f;
		float Night = 0.f;
		float Wide = 0.f;
	};
	FGains Current;
	FGains Target;
	int32 RampFrames = 1;
	int32 RemainingFrames = 0;
	float Release = 0.f;
	float Envelope = 0.f;
#if !UE_BUILD_SHIPPING
	TSharedPtr<FEFStereoMeter, ESPMode::ThreadSafe> Meter;
#endif
};

class UNREALEXTENDEDFRAMEWORK_API FEFAccessibilitySubmix : public FSoundEffectSubmix
{
public:
	virtual void Init(const FSoundEffectSubmixInitData& InitData) override;
	virtual void OnPresetChanged() override;
	virtual void OnProcessAudio(const FSoundEffectSubmixInputData& InData, FSoundEffectSubmixOutputData& OutData) override;

private:
	FEFAccessibilityDSP Processor;
};

/** Install on a stereo submix and assign the same preset to the audio mix profile. */
UCLASS(BlueprintType)
class UNREALEXTENDEDFRAMEWORK_API UEFAccessibilitySubmixPreset : public USoundEffectSubmixPreset
{
	GENERATED_BODY()

public:
	EFFECT_PRESET_METHODS(EFAccessibilitySubmix)

	virtual void PostInitProperties() override;

	UFUNCTION(BlueprintCallable, Category = "Audio|Accessibility")
	void SetControls(bool bMono, float Balance, FName DynamicRange);

	/** Last completed stereo block, linear post-effect amplitude. False if unavailable or shipping. */
	UFUNCTION(BlueprintPure, Category = "Audio|Accessibility")
	bool GetStereoMeter(float& PeakLeft, float& PeakRight, float& RMSLeft, float& RMSRight) const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Accessibility", meta = (ShowOnlyInnerProperties))
	FEFAccessibilitySubmixSettings Settings;
};
