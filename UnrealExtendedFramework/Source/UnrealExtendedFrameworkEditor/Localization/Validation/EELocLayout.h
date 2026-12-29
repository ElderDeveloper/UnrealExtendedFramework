// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

struct FEELocEntry;
struct FEFLocalizationLayoutProfile;

namespace EELocLayout
{
	enum class EState : uint8 { NoProfile, NotMeasured, Fits, Overflow };

	struct FResult
	{
		EState State;
		FString Message;
	};

	/** Prepare the actual display strings separately, including on a headless automation run. */
	bool BuildSamples(const FEFLocalizationLayoutProfile& Profile, const FString& Culture, const FString& Text,
		TArray<FString>& OutSamples, FString& OutReason);

	/** Reports the worst result across all matching usages. Never treats unavailable metrics as a pass. */
	FResult Measure(const FEELocEntry& Entry, const FString& Culture, const FString& Text);
	inline FString Describe(const FEELocEntry& Entry, const FString& Culture, const FString& Text)
	{
		return Measure(Entry, Culture, Text).Message;
	}
}

#endif // WITH_EDITOR
