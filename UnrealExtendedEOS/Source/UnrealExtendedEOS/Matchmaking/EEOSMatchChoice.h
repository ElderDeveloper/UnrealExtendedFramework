// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Sessions/EEOSCapacity.h"

namespace EEOSMatchChoice
{
	inline bool IsJoinable(const FOnlineSessionSearchResult& Result)
	{
		return Result.IsValid() && Result.Session.SessionInfo.IsValid() && Result.Session.SessionInfo->IsValid()
			&& !Result.Session.GetSessionIdStr().IsEmpty();
	}

	/** Free places in a result, or -1 when EOS did not say. */
	inline int32 FreePlaces(const FOnlineSessionSearchResult& Result, EEOSSessionBackend Backend)
	{
		const FEEOSCapacitySnapshot Capacity = EEOSCapacity::Read(Result.Session, Backend);
		return Capacity.bKnown ? Capacity.AvailableSlots : -1;
	}

	/**
	 * The match to offer, or INDEX_NONE when none has room. Of those with room, the one that lacks the fewest players
	 * comes first, so that matches fill up; equal ones keep the order of the search. A match whose free places are
	 * unknown is the last resort. Ping plays no part: for EOS the engine fills it with the time the search took.
	 */
	inline int32 Pick(const TArray<FOnlineSessionSearchResult>& Results, EEOSSessionBackend Backend, const TSet<FString>& Rejected)
	{
		int32 Best = INDEX_NONE, BestFree = -1;
		for (int32 Index = 0; Index < Results.Num(); ++Index)
		{
			if (!IsJoinable(Results[Index]) || Rejected.Contains(Results[Index].Session.GetSessionIdStr())) continue;
			const int32 Free = FreePlaces(Results[Index], Backend);
			if (Free == 0) continue;
			const bool bBetter = Best == INDEX_NONE || (Free > 0 && (BestFree < 0 || Free < BestFree));
			if (bBetter) { Best = Index; BestFree = Free; }
		}
		return Best;
	}
}
