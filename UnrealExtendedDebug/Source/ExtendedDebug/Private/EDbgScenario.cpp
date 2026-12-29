// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDbgScenario.h"

#if EXTENDED_DEBUG_ENABLED

#include "CoreGlobals.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EDbgSettings.h"
#include "Json/EFJsonTypes.h"

namespace EDbgScenario
{
namespace
{
	bool IsIdentifier(const FString& Id, bool bAllowDots = false)
	{
		if (Id.IsEmpty() || Id.Len() > 64)
		{
			return false;
		}
		bool bStart = true;
		for (const TCHAR C : Id)
		{
			if (bAllowDots && !bStart && C == TEXT('.'))
			{
				bStart = true;
				continue;
			}
			const bool bLetter = (C >= TEXT('A') && C <= TEXT('Z')) || (C >= TEXT('a') && C <= TEXT('z'));
			if (!bLetter && (bStart || !((C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('_'))))
			{
				return false;
			}
			bStart = false;
		}
		return !bStart;
	}

	// Compare the stored spelling explicitly for both JSON keys and project identifiers.
	template <typename T>
	const T* FindExact(const TMap<FString, T>& Fields, const FString& Key)
	{
		for (const auto& Pair : Fields)
		{
			if (Pair.Key.Equals(Key, ESearchCase::CaseSensitive))
			{
				return &Pair.Value;
			}
		}
		return nullptr;
	}

	TSharedPtr<FJsonValue> Field(const FJsonObject& Object, const TCHAR* Key)
	{
		const auto* Value = FindExact(Object.Values, Key);
		return Value ? *Value : nullptr;
	}

	bool ReadId(const FJsonObject& Object, const TCHAR* Key, FString& Out)
	{
		const auto Value = Field(Object, Key);
		return Value.IsValid() && Value->Type == EJson::String && Value->TryGetString(Out) && IsIdentifier(Out);
	}

	bool IsInteger(const TSharedPtr<FJsonValue>& Value, int32 Min = MIN_int32, int32 Max = MAX_int32)
	{
		if (!Value.IsValid() || Value->Type != EJson::Number)
		{
			return false;
		}
		const double Number = Value->AsNumber();
		return FMath::IsFinite(Number) && Number >= Min && Number <= Max && Number == static_cast<int32>(Number);
	}

	bool IsProjectAction(const FString& Action, const FEDbgScenarioPolicy& Policy)
	{
		// Built-in cheats are reserved even if accidentally included by the game.
		for (const TCHAR* Name : { TEXT("TimeDilation"), TEXT("ShowStatus"), TEXT("UnlockAchievement"),
			TEXT("AnalyticsConsent"), TEXT("ToggleWatches") })
		{
			if (Action.Equals(Name, ESearchCase::IgnoreCase))
			{
				return false;
			}
		}
		const FString* Allowed = Policy.Actions.Find(Action);
		return Allowed && Allowed->Equals(Action, ESearchCase::CaseSensitive);
	}

	const TCHAR* CheckStep(const TSharedPtr<FJsonValue>& Value, const FEDbgScenarioPolicy& Policy, int32& MemberCount)
	{
		const auto Step = Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
		if (!Step.IsValid() || Step->Values.Num() != 3)
		{
			return TEXT("Expected exactly action, timeout_ms and expect.");
		}
		FString Action;
		if (!ReadId(*Step, TEXT("action"), Action) || !IsProjectAction(Action, Policy))
		{
			return TEXT("Action must be an allowed project identifier.");
		}
		if (!IsInteger(Field(*Step, TEXT("timeout_ms")), 1, 30000))
		{
			return TEXT("timeout_ms must be an integer from 1 to 30000.");
		}
		const auto Expected = Field(*Step, TEXT("expect"));
		const auto Expect = Expected.IsValid() && Expected->Type == EJson::Object ? Expected->AsObject() : nullptr;
		if (!Expect.IsValid() || Expect->Values.IsEmpty() || Expect->Values.Num() > 8)
		{
			return TEXT("expect must contain 1 to 8 observations.");
		}
		MemberCount += Step->Values.Num() + Expect->Values.Num();
		for (const auto& Pair : Expect->Values)
		{
			const EEDbgObservationType* Type = FindExact(Policy.Observations, Pair.Key);
			if (!Type || !IsIdentifier(Pair.Key, true))
			{
				return TEXT("Unknown observation identifier.");
			}
			if (!Pair.Value.IsValid() || !((*Type == EEDbgObservationType::Boolean && Pair.Value->Type == EJson::Boolean)
				|| (*Type == EEDbgObservationType::Int32 && IsInteger(Pair.Value))))
			{
				return TEXT("Observation value does not match the registered type.");
			}
		}
		return nullptr;
	}
}

bool Validate(const FString& Json, const FEDbgScenarioPolicy& Policy, FString& OutError)
{
	auto Reject = [&OutError](const TCHAR* Reason)
	{
		OutError = Reason;
		return false;
	};
	if (!IsInGameThread() || !UEDbgSettings::Get()->bEnabled)
	{
		return Reject(TEXT("Scenario validation requires Extended Debug enabled on the game thread."));
	}
	if (Json.IsEmpty() || Json.Len() > 16384)
	{
		return Reject(TEXT("Expected 1 to 16384 characters of scenario JSON."));
	}
	TSharedPtr<FJsonObject> Root;
	if (!EFJson::ParseObject(Json, Root))
	{
		return Reject(TEXT("Expected a valid JSON object."));
	}
	if (!IsInteger(Field(*Root, TEXT("version")), 1, 1))
	{
		return Reject(TEXT("Only scenario version 1 is supported."));
	}
	const auto Seed = Field(*Root, TEXT("seed"));
	if (Root->Values.Num() != (Seed.IsValid() ? 7 : 6) || (Seed.IsValid() && !IsInteger(Seed)))
	{
		return Reject(TEXT("Expected version, id, map, profile, repeats, steps and optionally an int32 seed."));
	}
	FString Id, Map, Profile;
	if (!ReadId(*Root, TEXT("id"), Id) || !ReadId(*Root, TEXT("map"), Map) || !Map.Equals(Policy.Map, ESearchCase::CaseSensitive)
		|| !ReadId(*Root, TEXT("profile"), Profile) || !Profile.Equals(Policy.Profile, ESearchCase::CaseSensitive))
	{
		return Reject(TEXT("Invalid scenario identifier or unapproved map and profile."));
	}
	if (!IsInteger(Field(*Root, TEXT("repeats")), 1, 10))
	{
		return Reject(TEXT("repeats must be an integer from 1 to 10."));
	}
	const auto Steps = Field(*Root, TEXT("steps"));
	if (!Steps.IsValid() || Steps->Type != EJson::Array || Steps->AsArray().IsEmpty() || Steps->AsArray().Num() > 32)
	{
		return Reject(TEXT("Expected 1 to 32 steps."));
	}
	int32 MemberCount = Root->Values.Num();
	const auto& Blocks = Steps->AsArray();
	for (int32 Index = 0; Index < Blocks.Num(); ++Index)
	{
		if (const TCHAR* Error = CheckStep(Blocks[Index], Policy, MemberCount))
		{
			OutError = FString::Printf(TEXT("Step %d. %s"), Index + 1, Error);
			return false;
		}
	}
	// JSON objects collapse duplicate keys. No string accepted by v1 can contain a colon,
	// so every colon must correspond to exactly one validated object member.
	for (const TCHAR C : Json)
	{
		if (C == 0)
		{
			return Reject(TEXT("Embedded null character in scenario JSON."));
		}
		MemberCount -= C == TEXT(':') ? 1 : 0;
	}
	if (MemberCount != 0)
	{
		return Reject(TEXT("Duplicate JSON members are not allowed."));
	}
	OutError.Reset();
	return true;
}
}

#endif // EXTENDED_DEBUG_ENABLED
