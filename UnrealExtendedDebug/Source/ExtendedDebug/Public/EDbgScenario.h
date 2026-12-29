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
	TSet<FString> ArrivalMaps;
};

/** A typed observation, stored as an integer to avoid string conversions and numeric coercion. */
struct FEDbgValue
{
	EEDbgObservationType Type = EEDbgObservationType::Boolean;
	int32 Number = 0;

	static FEDbgValue Boolean(bool bValue) { return { EEDbgObservationType::Boolean, bValue ? 1 : 0 }; }
	static FEDbgValue Integer(int32 Value) { return { EEDbgObservationType::Int32, Value }; }
	bool operator==(const FEDbgValue& Other) const { return Type == Other.Type && Number == Other.Number; }
	FString ToString() const { return Type == EEDbgObservationType::Boolean ? FString(Number ? TEXT("true") : TEXT("false")) : FString::FromInt(Number); }
};

struct FEDbgScenarioStep
{
	FString Action;
	int32 TimeoutMs = 2000;
	TMap<FString, FEDbgValue> Expect;
	/** After a successful acknowledgement, poll for convergence until this block's deadline. */
	bool bWait = false;
	/** Optional approved map reached through the project's action. */
	FString ArrivalMap;
};

struct FEDbgScenario
{
	FString Id;
	FString Map;
	FString Profile;
	TOptional<int32> Seed;
	int32 Repeats = 1;
	TArray<FEDbgScenarioStep> Steps;
};

namespace EDbgScenario
{
	/**
	 * Checks a version 1 scenario against the supplied policy on the game thread.
	 * Input is JSON text (up to 16,384 TCHARs). Does not load files, register actions or run the test.
	 * On failure OutError describes the first problem without echoing untrusted content.
	 */
	EXTENDEDDEBUG_API bool Validate(const FString& Json, const FEDbgScenarioPolicy& Policy, FString& OutError);
	/** Parse into a fresh, validated plan. No partial plan is returned on failure. */
	EXTENDEDDEBUG_API bool Parse(const FString& Json, const FEDbgScenarioPolicy& Policy, FEDbgScenario& Out, FString& OutError);
	/** Canonical version 1 document for a draft. Revalidate before persistence or execution. */
	EXTENDEDDEBUG_API FString Serialize(const FEDbgScenario& Plan);
	EXTENDEDDEBUG_API bool IsIdentifier(const FString& Id, bool bAllowDots = false);
	EXTENDEDDEBUG_API bool IsReservedAction(const FString& Action);
}

#endif // EXTENDED_DEBUG_ENABLED
