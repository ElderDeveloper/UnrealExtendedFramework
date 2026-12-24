// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimBudget.h"

FEAnimCost FEAnimCost::operator+(const FEAnimCost& B) const
{
	return {Game + B.Game, GPU + B.GPU, Render + B.Render,
		Upload > MAX_int64 - B.Upload ? MAX_int64 : Upload + B.Upload,
		Resident > MAX_int64 - B.Resident ? MAX_int64 : Resident + B.Resident};
}

bool FEAnimCost::Valid() const
{
	return Game >= 0 && GPU >= 0 && Render >= 0 && Upload >= 0 && Resident >= 0 &&
		FMath::IsFinite(Game) && FMath::IsFinite(GPU) && FMath::IsFinite(Render);
}

FName FEAnimCost::Limit(const FEAnimCost& Budget) const
{
	if (!Valid()) return TEXT("Invalid");
	if (Game > Budget.Game) return TEXT("GameThread");
	if (GPU > Budget.GPU) return TEXT("GPU");
	if (Render > Budget.Render) return TEXT("RenderThread");
	if (Upload > Budget.Upload) return TEXT("Upload");
	if (Resident > Budget.Resident) return TEXT("Resident");
	return NAME_None;
}

FEAnimDecision FEAnimBudget::Select(TConstArrayView<TArray<FEAnimCandidate>> Groups, const FEAnimCost& Budget, int32 MaxProbes)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ExtendedAnimation_Select);
	FEAnimDecision Result;
	if (!Budget.Valid() || Groups.IsEmpty()) return Result;
	TArray<int32> Path;
	Path.Init(INDEX_NONE, Groups.Num());
	TMap<FName, int32> Users;
	TMap<FName,FEAnimCost> Fixed;
	TSet<FName> Conflicts;
	for (const auto& Options : Groups)
		for (const auto& C : Options)
			if (!C.Shared.IsNone())
			{
				if (const auto* Old=Fixed.Find(C.Shared))
				{
					if (*Old!=C.Common) Conflicts.Add(C.Shared);
				}
				else Fixed.Add(C.Shared,C.Common);
			}
	TSet<uint64> Recorded;
	TArray<FEAnimCost> Prefix;
	Prefix.SetNum(Groups.Num() + 1);
	int32 Depth = 0;
	double Best = TNumericLimits<double>::Max();
	auto Score = [&](const FEAnimCost& Cost)
	{
		return Cost.Game / FMath::Max(Budget.Game, 1.e-9) + Cost.GPU / FMath::Max(Budget.GPU, 1.e-9)
			+ Cost.Render / FMath::Max(Budget.Render, 1.e-9) + double(Cost.Upload) / FMath::Max<int64>(1,Budget.Upload)
			+ double(Cost.Resident) / FMath::Max<int64>(1,Budget.Resident);
	};
	// Iterative search avoids a call stack proportional to group count.
	while (Depth >= 0)
	{
		const auto& Options = Groups[Depth];
		int32& Index = Path[Depth];
		if (Index >= 0 && !Options[Index].Shared.IsNone()) --Users.FindChecked(Options[Index].Shared);
		bool bDescend = false;
		while (++Index < Options.Num())
		{
			if (Result.Probes >= MaxProbes) { Result.bExhausted = true; return Result; }
			++Result.Probes;
			const auto& Option = Options[Index];
			auto Reject = [&](FName Why)
			{
				++Result.Rejected.FindOrAdd(Why);
				const uint64 Key=(uint64(Depth)<<32)|uint32(Index);
				if (!Recorded.Contains(Key))
				{
					Recorded.Add(Key);
					Result.Limits.Add({Depth,Index,Why});
				}
			};
			FName Reason;
			if (!Option.bQualified) Reason = TEXT("Unqualified");
			else if (!Option.bAvailable) Reason = TEXT("Unavailable");
			else if (!Option.bAccurate) Reason = TEXT("Tolerance");
			else if (!Option.bOnTime) Reason = TEXT("Deadline");
			else if (!Option.Cost.Valid() || !Option.Common.Valid()) Reason = TEXT("Invalid");
			else if (Conflicts.Contains(Option.Shared)) Reason = TEXT("SharedCostMismatch");
			if (!Reason.IsNone()) { Reject(Reason); continue; }
			auto Cost = Prefix[Depth] + Option.Cost;
			if (!Option.Shared.IsNone() && !Users.FindRef(Option.Shared)) Cost = Cost + Option.Common;
			Reason = Cost.Limit(Budget);
			if (!Reason.IsNone()) { Reject(Reason); continue; }
			if (Score(Cost) >= Best) continue;
			if (Depth + 1 == Groups.Num())
			{
				Best = Score(Cost);
				Result.Indices = Path;
				Result.Total = Cost;
				continue;
			}
			if (!Option.Shared.IsNone()) ++Users.FindOrAdd(Option.Shared);
			Prefix[++Depth] = Cost;
			bDescend = true;
			break;
		}
		if (!bDescend) { Index = INDEX_NONE; --Depth; }
	}
	return Result;
}

bool FEAnimBudget::NeedsVisual(int32 Id, int64 Frame, int32 Every, bool bVisible, bool bCaster, bool bRequired)
{
	return bRequired || ((bVisible || bCaster) && (Every <= 1 || (Frame + Id) % Every == 0));
}
