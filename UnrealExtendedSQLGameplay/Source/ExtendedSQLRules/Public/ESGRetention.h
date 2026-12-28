// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

/** A scope is read as a whole and has a row limit. Every feature therefore says which of its records are
 * finished, and rule_prune removes them when the host asks for it with a date of its own choice. */
namespace ESG::Retention
{
	struct FBudget
	{
		int32 Left = 0;
		bool bMore = false;
		TMap<FString,int32> Removed;
	};
	/** Remove only records that can no longer influence a decision, a claim or an open player's view. */
	using FPrune = void (*)(FESGContext& Context, int64 Before, FBudget& Budget);
	EXTENDEDSQLRULES_API bool Register(const FString& Feature, FPrune Prune);
	EXTENDEDSQLRULES_API void Unregister(const FString& Feature);

	/** Drop the rows of one family that Closed accepts, in key order and within the budget. */
	EXTENDEDSQLRULES_API void Drop(FESGContext& Context, const FString& Feature, const TCHAR* Family, FBudget& Budget,
		TFunctionRef<bool(const FString& Key, const FJsonObject& Row)> Closed);
	/** True when a row carries an end that lies before the given tick. A row without one stays. */
	EXTENDEDSQLRULES_API bool Ended(const FJsonObject& Row, int64 Before, const TCHAR* Field = TEXT("closed_at"));
}
