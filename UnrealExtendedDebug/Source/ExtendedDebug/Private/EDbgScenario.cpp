// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDbgScenario.h"

#if EXTENDED_DEBUG_ENABLED

#include "Containers/StringView.h"
#include "CoreGlobals.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EDbgSettings.h"
#include "Json/EFJsonTypes.h"

namespace EDbgScenario
{
	bool IsIdentifier(const FString& Id, bool bAllowDots)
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

	bool IsReservedAction(const FString& Action)
	{
		for (const TCHAR* Name : { TEXT("TimeDilation"), TEXT("ShowStatus"), TEXT("UnlockAchievement"),
			TEXT("AnalyticsConsent"), TEXT("ToggleWatches") })
		{
			if (Action.Equals(Name, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

namespace
{
	// Compare the stored spelling explicitly for both JSON keys and project identifiers.
	template <typename KeyType, typename T>
	const T* FindExact(const TMap<KeyType, T>& Fields, const FString& Key)
	{
		for (const auto& Pair : Fields)
		{
			if (FStringView(*Pair.Key, Pair.Key.Len()).Equals(FStringView(Key), ESearchCase::CaseSensitive))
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

	bool Allows(const TSet<FString>& Ids, const FString& Id)
	{
		const FString* Allowed = Ids.Find(Id);
		return Allowed && Allowed->Equals(Id, ESearchCase::CaseSensitive);
	}

	const TCHAR* CheckStep(const TSharedPtr<FJsonValue>& Value, const FEDbgScenarioPolicy& Policy, int32& MemberCount, FEDbgScenarioStep& Out)
	{
		const auto Step = Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
		if (!Step.IsValid())
		{
			return TEXT("Expected a step object.");
		}
		const auto Wait = Field(*Step, TEXT("wait"));
		const auto Arrival = Field(*Step, TEXT("arrival_map"));
		if (Step->Values.Num() != 3 + int32(Wait.IsValid()) + int32(Arrival.IsValid())
			|| (Wait.IsValid() && Wait->Type != EJson::Boolean))
		{
			return TEXT("Expected action, timeout_ms, expect and optional wait (boolean) or arrival_map.");
		}
		Out.bWait = Wait.IsValid() && Wait->AsBool();
		if (Arrival.IsValid() && (!ReadId(*Step, TEXT("arrival_map"), Out.ArrivalMap) || !Allows(Policy.ArrivalMaps, Out.ArrivalMap)))
		{
			return TEXT("Unapproved arrival map.");
		}
		if (!ReadId(*Step, TEXT("action"), Out.Action) || IsReservedAction(Out.Action) || !Allows(Policy.Actions, Out.Action))
		{
			return TEXT("Action must be an allowed project identifier.");
		}
		const auto Timeout = Field(*Step, TEXT("timeout_ms"));
		if (!IsInteger(Timeout, 1, 30000))
		{
			return TEXT("timeout_ms must be an integer from 1 to 30000.");
		}
		Out.TimeoutMs = int32(Timeout->AsNumber());
		const auto Expected = Field(*Step, TEXT("expect"));
		const auto Expect = Expected.IsValid() && Expected->Type == EJson::Object ? Expected->AsObject() : nullptr;
		if (!Expect.IsValid() || Expect->Values.IsEmpty() || Expect->Values.Num() > 8)
		{
			return TEXT("expect must contain 1 to 8 observations.");
		}
		MemberCount += Step->Values.Num() + Expect->Values.Num();
		for (const auto& Pair : Expect->Values)
		{
			const FString Name(Pair.Key.Len(), *Pair.Key);
			const EEDbgObservationType* Type = FindExact(Policy.Observations, Name);
			if (!Type || !IsIdentifier(Name, true))
			{
				return TEXT("Unknown observation identifier.");
			}
			if (!Pair.Value.IsValid() || !((*Type == EEDbgObservationType::Boolean && Pair.Value->Type == EJson::Boolean)
				|| (*Type == EEDbgObservationType::Int32 && IsInteger(Pair.Value))))
			{
				return TEXT("Observation value does not match the registered type.");
			}
			Out.Expect.Add(Name, *Type == EEDbgObservationType::Boolean
				? FEDbgValue::Boolean(Pair.Value->AsBool()) : FEDbgValue::Integer(int32(Pair.Value->AsNumber())));
		}
		return nullptr;
	}
}

bool Validate(const FString& Json, const FEDbgScenarioPolicy& Policy, FString& OutError)
{
	FEDbgScenario Ignored;
	return Parse(Json, Policy, Ignored, OutError);
}

bool Parse(const FString& Json, const FEDbgScenarioPolicy& Policy, FEDbgScenario& Out, FString& OutError)
{
	FEDbgScenario Plan;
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
	if (Seed.IsValid()) Plan.Seed = int32(Seed->AsNumber());
	if (!ReadId(*Root, TEXT("id"), Plan.Id) || !ReadId(*Root, TEXT("map"), Plan.Map) || !Plan.Map.Equals(Policy.Map, ESearchCase::CaseSensitive)
		|| !ReadId(*Root, TEXT("profile"), Plan.Profile) || !Plan.Profile.Equals(Policy.Profile, ESearchCase::CaseSensitive))
	{
		return Reject(TEXT("Invalid scenario identifier or unapproved map and profile."));
	}
	const auto Repeats = Field(*Root, TEXT("repeats"));
	if (!IsInteger(Repeats, 1, 10))
	{
		return Reject(TEXT("repeats must be an integer from 1 to 10."));
	}
	Plan.Repeats = int32(Repeats->AsNumber());
	const auto Steps = Field(*Root, TEXT("steps"));
	if (!Steps.IsValid() || Steps->Type != EJson::Array || Steps->AsArray().IsEmpty() || Steps->AsArray().Num() > 32)
	{
		return Reject(TEXT("Expected 1 to 32 steps."));
	}
	int32 MemberCount = Root->Values.Num();
	const auto& Blocks = Steps->AsArray();
	for (int32 Index = 0; Index < Blocks.Num(); ++Index)
	{
		FEDbgScenarioStep& Step = Plan.Steps.AddDefaulted_GetRef();
		if (const TCHAR* Error = CheckStep(Blocks[Index], Policy, MemberCount, Step))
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
	Out = MoveTemp(Plan);
	return true;
}

FString Serialize(const FEDbgScenario& Plan)
{
	TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("version"), 1);
	Root->SetStringField(TEXT("id"), Plan.Id);
	Root->SetStringField(TEXT("map"), Plan.Map);
	Root->SetStringField(TEXT("profile"), Plan.Profile);
	Root->SetNumberField(TEXT("repeats"), Plan.Repeats);
	if (Plan.Seed.IsSet()) Root->SetNumberField(TEXT("seed"), Plan.Seed.GetValue());
	TArray<TSharedPtr<FJsonValue>> Steps;
	for (const FEDbgScenarioStep& Step : Plan.Steps)
	{
		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("action"), Step.Action);
		Item->SetNumberField(TEXT("timeout_ms"), Step.TimeoutMs);
		if (Step.bWait) Item->SetBoolField(TEXT("wait"), true);
		if (!Step.ArrivalMap.IsEmpty()) Item->SetStringField(TEXT("arrival_map"), Step.ArrivalMap);
		TSharedPtr<FJsonObject> Expect = MakeShared<FJsonObject>();
		for (const auto& Pair : Step.Expect)
		{
			if (Pair.Value.Type == EEDbgObservationType::Boolean) Expect->SetBoolField(Pair.Key, Pair.Value.Number != 0);
			else Expect->SetNumberField(Pair.Key, Pair.Value.Number);
		}
		Item->SetObjectField(TEXT("expect"), Expect);
		Steps.Add(MakeShared<FJsonValueObject>(Item));
	}
	Root->SetArrayField(TEXT("steps"), Steps);
	return EFJson::ObjectToString(Root);
}
}

#endif // EXTENDED_DEBUG_ENABLED
