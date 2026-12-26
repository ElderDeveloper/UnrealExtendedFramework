// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGContext.h"
#include <initializer_list>

/** Optional means absent. An explicit null, wrong type or out-of-range integer never selects a default. */
namespace ESG
{
	inline bool OptionalFields(const FJsonObject& Row, EJson Type, std::initializer_list<const TCHAR*> Names)
	{
		for (const TCHAR* Name : Names)
			if (auto Value = Row.TryGetField(Name); Value && (Value->Type != Type || (Type == EJson::Number && !FMath::IsFinite(Value->AsNumber()))))
				return false;
		return true;
	}

	inline bool OptionalIntegers(const FJsonObject& Row, std::initializer_list<const TCHAR*> Names, int64 Low = -9007199254740991LL, int64 High = 9007199254740991LL)
	{
		for (const TCHAR* Name : Names)
		{
			if (!Row.HasField(Name)) continue;
			const int64 Value = Int(Row, Name, MIN_int64);
			if (Value == MIN_int64 || Value < Low || Value > High) return false;
		}
		return true;
	}

	inline bool OptionalIds(const FJsonObject& Row, std::initializer_list<const TCHAR*> Names)
	{
		for (const TCHAR* Name : Names)
			if (Row.HasField(Name) && !Id(Str(Row, Name))) return false;
		return true;
	}

	inline bool IdList(const FJsonObject& Row, const FString& Name)
	{
		if (!Row.HasField(Name)) return true;
		if (!Row.HasTypedField<EJson::Array>(Name)) return false;
		TSet<FString> Seen;
		for (const auto& Entry : Arr(Row, Name))
		{
			if (!Entry || Entry->Type != EJson::String || !Id(Entry->AsString()) || Seen.Contains(Entry->AsString())) return false;
			Seen.Add(Entry->AsString());
		}
		return true;
	}
}
