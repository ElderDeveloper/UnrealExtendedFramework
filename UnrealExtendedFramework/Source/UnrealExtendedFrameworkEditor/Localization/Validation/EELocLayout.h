// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

#include "EFLocalizationLayoutProfiles.h"
#include "UObject/StrongObjectPtr.h"

struct FEELocEntry;

namespace EELocLayout
{
	enum class EState : uint8 { NoProfile, NotMeasured, Fits, Overflow };

	/** Keep the source asset alive while its font, material and preview settings are displayed. */
	struct FUsage
	{
		TStrongObjectPtr<UEFLocalizationLayoutProfiles> Asset;
		int32 Index = INDEX_NONE;
		const FEFLocalizationLayoutProfile* Get() const
		{
			return Asset.IsValid() && Asset->Profiles.IsValidIndex(Index) ? &Asset->Profiles[Index] : nullptr;
		}
	};

	TArray<FUsage> FindUsages(const FEELocEntry& Entry, const FString& Culture);
	int32 PreferredLength(const FEELocEntry& Entry, const FString& Culture);
	FString ProviderContext(const FEELocEntry& Entry, const FString& Culture);

	/** The live preview and full validation use the same parser and culture rules. */
	bool BuildSample(const FEFLocalizationLayoutProfile& Profile, const FString& Culture, const FString& Text,
		int32 Count, FString& OutSample, FString& OutReason);
	/** First missing Unicode scalar, or zero. Requires a live Slate renderer and the game thread. */
	uint32 MissingGlyph(const FSlateFontInfo& Font, const FString& Text);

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
