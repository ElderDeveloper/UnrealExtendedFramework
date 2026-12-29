// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if EXTENDED_DEBUG_ENABLED

enum class EEDbgObservationType : uint8
{
	Boolean,
	Int32
};

/** Trusted project identifiers. Map and Profile name one test setup, never file or asset paths. */
struct FEDbgScenarioPolicy
{
	FString Map;
	FString Profile;
	TSet<FString> Actions;
	TMap<FString, EEDbgObservationType> Observations;
};

namespace EDbgScenario
{
	/**
	 * Checks a version 1 scenario against the supplied policy on the game thread.
	 * Input is JSON text (up to 16,384 TCHARs). Does not load files, register actions or run the test.
	 * On failure OutError describes the first problem without echoing untrusted content.
	 */
	EXTENDEDDEBUG_API bool Validate(const FString& Json, const FEDbgScenarioPolicy& Policy, FString& OutError);
}

#endif // EXTENDED_DEBUG_ENABLED
