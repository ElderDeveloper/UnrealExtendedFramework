// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

/** Price curves of a project. A tree names one with price_policy and price_policy_version. */
namespace ESG::Progression
{
	/** Price of the next rank. Base is the price of the rank itself, Paid counts the earlier paid ranks of its category,
	 * Rank the ranks already held. Pure, on any thread, never negative, and never lower for a higher Paid. */
	using FPricePolicy = int64 (*)(int64 Base, int64 Increase, int64 Step, int64 Paid, int32 Rank);
	EXTENDEDSQLPROGRESSION_API bool RegisterPricePolicy(const FString& Name, int32 Version, FPricePolicy Policy);
	EXTENDEDSQLPROGRESSION_API void UnregisterPricePolicy(const FString& Name, int32 Version);
	EXTENDEDSQLPROGRESSION_API FPricePolicy FindPricePolicy(const FString& Name, int32 Version);
}
