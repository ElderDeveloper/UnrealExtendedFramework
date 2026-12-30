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
		if (Term.StartsWith(TEXT("playtest:"))) return !E.Playtest.IsEmpty() && E.Playtest.Equals(Term.Mid(9), ESearchCase::CaseSensitive);
		if (Term.StartsWith(TEXT("op:"))) return E.Operation && Term.Mid(3) == LexToString(E.Operation);
		if (Term.StartsWith(TEXT("step:")))
			return !E.Playtest.IsEmpty() && Term.Mid(5) == FString::Printf(TEXT("%d.%d"), E.Attempt, E.Step);
		return E.Stage.Contains(Term) || E.Detail.Contains(Term) || E.Context.Contains(Term) ||
			E.World.Contains(Term) || E.NetMode.Contains(Term) || E.Playtest.Contains(Term) ||
			E.Asset.Contains(Term) || E.Blueprint.Contains(Term) || E.NativeClass.Contains(Term) ||
			FString(EFGameplayTrace::Label(E.Outcome)).Contains(Term) || LexToString(E.Id) == Term;
	}

	TArray<FItem> FHistory::Filter(const FString& Query, const FString& Mode, const FString& Outcome, const FString& Stage) const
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
			Chain->LastStep = Index;
			if (Row->Outcome == EEFTraceOutcome::Rejected &&
				(Row->Stage.StartsWith(TEXT("SQL.")) || Row->Stage.StartsWith(TEXT("Save.")) || Row->Stage.StartsWith(TEXT("Cloud."))))
				Chain->bDownstreamFailure = true;
			if (!Chain->Highlight || Priority(Row->Outcome) > Priority(Chain->Highlight->Outcome))
				Chain->Highlight = Row;
		}
		TArray<FString> Terms;
		Query.ParseIntoArrayWS(Terms);
		Items.RemoveAll([&](const FItem& Item)
		{
			const auto& Steps = Item->Steps;
			if (!Stage.IsEmpty() && !Steps.ContainsByPredicate([&](const FRow& R){ return R->Stage.StartsWith(Stage); })) return true;
			if (!Mode.IsEmpty() && !Steps.ContainsByPredicate([&](const FRow& R){ return R->NetMode == Mode; })) return true;
			if (!Outcome.IsEmpty() && !Steps.ContainsByPredicate([&](const FRow& R){ return Outcome == EFGameplayTrace::Label(R->Outcome); })) return true;
			for (const FString& Term : Terms)
			{
				if (!Steps.ContainsByPredicate([&](const FRow& R){ return Contains(*R, Term); })) return true;
			}
			return false;
		});
		for (const FItem& Item : Items)
		{
			// A recorder can stop mid-operation. Missing results are observations, never proof of failure.
			TSet<uint64> Open;
			for (const FRow& Row : Item->Steps)
			{
				if (!Row->Operation) continue;
				const FString& Name = Row->Stage;
				if (Name == TEXT("SQL.Request") || Name == TEXT("Save.Request") ||
					Name == TEXT("Cloud.Request") || Name == TEXT("Cloud.SteamRequest"))
					Open.Add(Row->Operation);
				else if (Name == TEXT("SQL.Result") || Name == TEXT("Save.Result") ||
					Name == TEXT("Cloud.Result") || Name == TEXT("Cloud.SteamResult"))
					Open.Remove(Row->Operation);
			}
			Item->bAwaitingResult = !Open.IsEmpty();
		}
		// An older action may have just received its save or cloud result.
		Items.Sort([](const FItem& A, const FItem& B) { return A->LastStep < B->LastStep; });
		return Items;
	}
}
