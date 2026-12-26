// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

namespace ESG::Attributes
{
	/** Sorted immutable input to one selection. Source kind is the registered calling module. */
	struct FPart
	{
		int64 Layer, Sequence;
		FString Key, Op, Kind, Source;
		double Value;
		double Strength() const
		{
			if (Op == TEXT("multiply")) return Value - 1;
			if (Op == TEXT("divide")) return 1 / Value - 1;
			return Op == TEXT("percent_less") ? -Value : Value;
		}
	};

	/** Pure, deterministic selector. Called per layer and operation except set.
	 * Append unique indices to Keep. Return false to refuse the fold. */
	using FSelect = bool (*)(TConstArrayView<FPart> Parts, TArray<int32>& Keep);
	EXTENDEDSQLATTRIBUTES_API bool RegisterSelector(const FString& Name, int32 Version, FSelect Function);
	EXTENDEDSQLATTRIBUTES_API void UnregisterSelector(const FString& Name, int32 Version, FSelect Function);
}
