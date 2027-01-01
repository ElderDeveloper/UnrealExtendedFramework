// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Messages/EFGameplayTrace.h"

namespace EFGameplayInspector
{
	extern const FName TabId;
	void RegisterTab();
	void UnregisterTab();

	using FRow = TSharedPtr<const FEFGameplayTraceEntry>;

	inline uint64 ChainKey(const FEFGameplayTraceEntry& Entry)
	{
		return Entry.Origin.ChainId ? Entry.Origin.ChainId : Entry.Id;
	}

	struct FChain
	{
		TArray<FRow> Steps;
		FRow Highlight;
		int32 LastStep = 0;
		bool bDownstreamFailure = false;
		bool bAwaitingResult = false;
	};
	using FItem = TSharedPtr<FChain>;

	/** A dispatch can finish after another dispatch, or after a queued operation. Never group by adjacency. */
	class FHistory
	{
	public:
		void Append(const FEFGameplayTraceEntry& Entry);
		void Reset(int32 PreviousDrops = 0);
		TArray<FEFGameplayTraceEntry> Snapshot() const;
		TArray<FString> Channels() const;
		TArray<FItem> Filter(const FString& Query, const FString& Mode, const FString& Outcome, const FString& Stage = FString()) const;
		int32 Num() const { return Entries.Num(); }
		int32 Dropped() const { return Discarded; }

	private:
		TArray<FRow> Entries;
		int32 Oldest = 0;
		int32 Discarded = 0;
		const FRow& At(int32 Index) const { return Entries[(Oldest + Index) % Entries.Num()]; }
	};
}
