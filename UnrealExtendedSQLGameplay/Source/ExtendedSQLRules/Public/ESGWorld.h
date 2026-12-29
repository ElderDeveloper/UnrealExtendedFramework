// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGAllocation.h"
#include "ESGPlan.h"
#include "Misc/SecureHash.h"

namespace ESG::World
{
	using FRow = FJsonObject;
	using FContext = FESGContext;
	using FValue = TSharedPtr<FJsonValue>;

	/** A name that is put together from others can be too long for an ID. Then it ends with a digest of the whole. */
	inline FString Named(const FString& Text)
	{
		return Text.Len() <= 64 ? Text : Text.Left(47) + TEXT("_") + FMD5::HashBytes(reinterpret_cast<const uint8*>(*Text),Text.Len()*sizeof(TCHAR)).Left(16);
	}
	inline TArray<FString> SortedKeys(const FRow& Rows)
	{
		TArray<FString> Names;
		Rows.Values.GenerateKeyArray(Names);
		Names.Sort([](const FString& A, const FString& B){ return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
		return Names;
	}

	inline const FRow* AsRow(const FValue& Value)
	{
		return Value && Value->Type == EJson::Object ? Value->AsObject().Get() : nullptr;
	}

	inline int64 Positive(const FRow& Data, const FString& Name, int64 Fallback = 0, int64 MaxValue = MAX_int32)
	{
		const int64 N = Int(Data, Name, Data.HasField(Name) ? 0 : Fallback);
		return N > 0 && N <= MaxValue ? N : 0;
	}

	inline bool Steps(FContext& C, const FRow& Data, const FString& Field)
	{
		if (Data.HasField(Field) && !Data.HasTypedField<EJson::Array>(Field)) return C.Fail(TEXT("invalid_steps"));
		const TArray<FValue> Work = Arr(Data, Field);
		if (Work.Num() > 64) return C.Fail(TEXT("step_limit"));
		if (!ESG::Actions(C, Work)) return false;
		C.Output = MakeShared<FRow>();
		return true;
	}

	// v1. Input components are flat IDs or integer ordinals, separated by '|'.
	// Purpose-specific draws keep unrelated choices independent of iteration order.
	inline uint32 Draw(const FString& Stream, uint32 Limit = 1000000)
	{
		uint32 H = 2166136261u;
		for (TCHAR Ch : Stream) H = (H ^ static_cast<uint32>(Ch)) * 16777619u;
		H ^= H >> 16;
		H *= 0x7feb352du;
		H ^= H >> 15;
		H *= 0x846ca68bu;
		H ^= H >> 16;
		return static_cast<uint32>((static_cast<uint64>(H) * Limit) >> 32);
	}

	inline FString Pick(const TMap<FString, int32>& Weights, const FString& Stream)
	{
		int64 Total = 0;
		TArray<FString> Names;
		Weights.GenerateKeyArray(Names);
		Names.Sort([](const FString& A, const FString& B){ return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
		for (const FString& Key : Names) Total += FMath::Max(0, Weights.FindChecked(Key));
		if (Total <= 0 || Total > MAX_uint32) return {};
		int64 Roll = Draw(Stream, static_cast<uint32>(Total));
		for (const FString& Key : Names)
		{
			Roll -= FMath::Max(0, Weights.FindChecked(Key));
			if (Roll < 0) return Key;
		}
		return {};
	}
}
