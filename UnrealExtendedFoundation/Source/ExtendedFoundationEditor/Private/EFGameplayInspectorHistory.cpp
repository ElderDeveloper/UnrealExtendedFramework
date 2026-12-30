// Copyright Moon Punch Games. All Rights Reserved.

#include "EFGameplayInspector.h"

namespace EFGameplayInspector
{
	void FHistory::Append(const FEFGameplayTraceEntry& Entry)
	{
		FRow Row = MakeShared<FEFGameplayTraceEntry>(Entry);
		if (Entries.Num() < EFGameplayTrace::MaxRows)
		{
			Entries.Add(MoveTemp(Row));
			return;
		}
		Entries[Oldest] = MoveTemp(Row);
		Oldest = (Oldest + 1) % Entries.Num();
		if (Discarded < MAX_int32) ++Discarded;
	}

	void FHistory::Reset(int32 PreviousDrops)
	{
		Entries.Reset();
		Oldest = 0;
		Discarded = PreviousDrops;
	}

	TArray<FEFGameplayTraceEntry> FHistory::Snapshot() const
	{
		TArray<FEFGameplayTraceEntry> Result;
		Result.Reserve(Entries.Num());
		for (int32 Index = 0; Index < Entries.Num(); ++Index) Result.Add(*At(Index));
		return Result;
	}

	static int32 Priority(EEFTraceOutcome Outcome)
	{
		switch (Outcome)
		{
		case EEFTraceOutcome::Changed: return 5;
		case EEFTraceOutcome::Duplicate: return 4;
		case EEFTraceOutcome::Rejected: return 3;
		case EEFTraceOutcome::Skipped: return 2;
		case EEFTraceOutcome::Accepted: return 1;
		default: return 0;
		}
	}

	static bool Contains(const FEFGameplayTraceEntry& E, const FString& Term)
	{
		return E.Stage.Contains(Term) || E.Detail.Contains(Term) || E.Context.Contains(Term) ||
			E.World.Contains(Term) || E.NetMode.Contains(Term) || E.Playtest.Contains(Term) ||
			E.Asset.Contains(Term) || E.Blueprint.Contains(Term) || E.NativeClass.Contains(Term) ||
			FString(EFGameplayTrace::Label(E.Outcome)).Contains(Term) || LexToString(E.Id) == Term;
	}

	TArray<FItem> FHistory::Filter(const FString& Query, const FString& Mode, const FString& Outcome) const
	{
		TMap<uint64, FItem> ById;
		TArray<FItem> Items;
		for (int32 Index = 0; Index < Entries.Num(); ++Index)
		{
			const FRow& Row = At(Index);
			FItem& Chain = ById.FindOrAdd(Row->Id);
			if (!Chain)
			{
				Chain = MakeShared<FChain>();
				Items.Add(Chain);
			}
			Chain->Steps.Add(Row);
			if (!Chain->Highlight || Priority(Row->Outcome) > Priority(Chain->Highlight->Outcome))
				Chain->Highlight = Row;
		}
		TArray<FString> Terms;
		Query.ParseIntoArrayWS(Terms);
		Items.RemoveAll([&](const FItem& Item)
		{
			const auto& Steps = Item->Steps;
			if (!Mode.IsEmpty() && !Steps.ContainsByPredicate([&](const FRow& R){ return R->NetMode == Mode; })) return true;
			if (!Outcome.IsEmpty() && !Steps.ContainsByPredicate([&](const FRow& R){ return Outcome == EFGameplayTrace::Label(R->Outcome); })) return true;
			for (const FString& Term : Terms)
			{
				if (!Steps.ContainsByPredicate([&](const FRow& R){ return Contains(*R, Term); })) return true;
			}
			return false;
		});
		return Items;
	}
}
