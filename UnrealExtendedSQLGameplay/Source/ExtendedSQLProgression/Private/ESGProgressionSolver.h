// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

/** The cheapest legal order of purchases, on plain numbers. The search reads nothing but its input and keeps no
 * state, so it may run on any thread. The same input always gives the same answer. */
namespace ESG::Progression
{
	static constexpr int32 MaxCurrencies = 4;
	static constexpr int32 MaxSteps = 256;
	/** Above every price that valid terms can give, and small enough to add up a whole route. */
	static constexpr int64 LargestCost = 4000000000000LL;

	/** Price of the next rank: Base + Increase x (earlier paid ranks of the category) + Step x (ranks held). */
	struct FPriceTerms
	{
		int64 Base = 0, Increase = 0, Step = 0;
		/** Base price by rank. The last entry holds for all further ranks. */
		TArray<int64> ByRank;
		/** Optional pure policy of the project. It must never fall when the count rises. */
		int64 (*Policy)(int64 Base, int64 Increase, int64 Step, int64 PaidBefore, int32 Rank) = nullptr;
		int64 At(int64 Paid, int32 Rank) const
		{
			const int64 First = ByRank.IsEmpty() ? Base : ByRank[FMath::Min(Rank, ByRank.Num() - 1)];
			return FMath::Clamp<int64>(Policy ? Policy(First, Increase, Step, Paid, Rank) : First + Increase * Paid + Step * Rank, 0, LargestCost);
		}
	};
	struct FCost
	{
		int64 V[MaxCurrencies] = {};
		void Add(const FCost& O) { for (int32 I = 0; I < MaxCurrencies; ++I) V[I] += O.V[I]; }
		bool operator==(const FCost& O) const { return !FMemory::Memcmp(V, O.V, sizeof(V)); }
		/** Nowhere more expensive. */
		bool Covers(const FCost& O) const { for (int32 I = 0; I < MaxCurrencies; ++I) if (V[I] > O.V[I]) return false; return true; }
	};
	/** Enough of the listed ranks must be there. */
	struct FGate
	{
		struct FNeed { int32 Node = 0, Rank = 1; };
		TArray<FNeed> Needs;
		int32 Count = 1;
		/** Temporary ranks count too, or purchased ranks alone. */
		bool bEffective = false, bPurchased = false;
		/** Still needed while the rank is used, not only when it is bought. */
		bool bKeep = true;
	};
	struct FStop
	{
		int32 Cap = 1, Owned = 0, Temporary = 0, Purchased = 0, Category = 0, Neighbors = 1;
		/** Ranks that a condition outside the tree allows today. It is only asked for a purchase. */
		int32 Allowed = MAX_int32;
		bool bEntry = false;
		TArray<int32> From, Excludes;
		TArray<FGate> Gates;
		FPriceTerms Price[MaxCurrencies];
	};
	struct FPuzzle
	{
		/** Sorted by name. Their order is the last tie-break between equal routes. */
		TArray<FStop> Nodes;
		/** Paid ranks by category before the first step. */
		TArray<int64> Paid;
		int32 Currencies = 1;
		/** Points per unit of each currency. Without them several currencies cannot be compared. */
		int64 Weight[MaxCurrencies] = {1, 0, 0, 0};
		bool bComparable = true;
		int32 Target = 0, Rank = 1, Budget = 4096;
	};
	enum class ESolved : uint8 { Found, Unreachable, Steps, Expansions };
	struct FAnswer
	{
		struct FRoute { TArray<int32> Path; TArray<FCost> Costs; FCost Total; };
		/** The cheapest route. Without a comparison every route that no other one beats in all currencies. */
		TArray<FRoute> Routes;
		ESolved Result = ESolved::Unreachable;
		int32 Work = 0;
	};

	/** State of a build while steps are added. Shared by the search and by a route that somebody chose. */
	struct FWalk
	{
		const FPuzzle& P;
		TArray<int32> Added;
		TArray<int64> Paid;
		explicit FWalk(const FPuzzle& In) : P(In), Paid(In.Paid) { Added.SetNumZeroed(In.Nodes.Num()); }
		int32 Owned(int32 Node) const { return P.Nodes[Node].Owned + Added[Node]; }
		/** Why the next rank cannot be bought, or null. */
		const TCHAR* Blocked(int32 Node) const;
		FCost Cost(int32 Node) const;
		void Buy(int32 Node, const FCost& Cost);
	};
	FAnswer Solve(const FPuzzle& Puzzle);
}
