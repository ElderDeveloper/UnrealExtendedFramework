// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

struct EXTENDEDANIMATION_API FEAnimCost
{
	double Game = 0;
	double GPU = 0;
	double Render = 0;
	int64 Upload = 0;
	int64 Resident = 0;
	FEAnimCost operator+(const FEAnimCost& B) const;
	FName Limit(const FEAnimCost& Budget) const;
	bool Valid() const;
	bool operator==(const FEAnimCost&) const = default;
};

struct EXTENDEDANIMATION_API FEAnimCandidate
{
	FName Name;
	FEAnimCost Cost;
	// A nonempty key covers the entire immutable shared dependency. Its cost
	// must be identical in all candidates using the key.
	FName Shared;
	FEAnimCost Common;
	bool bAvailable = true;
	bool bQualified = true;
	bool bAccurate = true;
	bool bOnTime = true;
};

struct EXTENDEDANIMATION_API FEAnimDecision
{
	TArray<int32> Indices;
	FEAnimCost Total;
	int32 Probes = 0;
	bool bExhausted = false;
	TMap<FName,int32> Rejected;
	struct FLimit { int32 Group, Candidate; FName Resource; };
	TArray<FLimit> Limits;
	FName Status() const
	{
		if (Indices.Num()) return bExhausted ? TEXT("FeasiblePartialSearch") : TEXT("Optimal");
		return bExhausted ? TEXT("SearchExhausted") : TEXT("Deficit");
	}
};

struct EXTENDEDANIMATION_API FEAnimBudget
{
	static FEAnimDecision Select(TConstArrayView<TArray<FEAnimCandidate>> Groups, const FEAnimCost& Budget, int32 MaxProbes);
	static bool NeedsVisual(int32 Id, int64 Frame, int32 Every, bool bVisible, bool bCaster, bool bRequired);
};
