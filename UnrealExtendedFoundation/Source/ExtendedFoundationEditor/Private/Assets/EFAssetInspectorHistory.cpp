// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetInspector.h"

#if !UE_BUILD_SHIPPING
namespace EFAssetInspector
{
	void FHistory::Append(const FEFAssetLoadEvent& Event)
	{
		if (Entries.IsEmpty()) Entries.SetNum(MaxEvents);
		const int32 Size = Event.Items.Num();
		if (Size > MaxItems)
		{
			if (Discarded < MAX_int32) ++Discarded;
			return;
		}
		while (Count >= MaxEvents || Items + Size > MaxItems)
		{
			Items -= Entries[Oldest]->Items.Num();
			Entries[Oldest].Reset();
			Oldest = (Oldest + 1) % MaxEvents;
			--Count;
			if (Discarded < MAX_int32) ++Discarded;
		}
		Entries[(Oldest + Count) % MaxEvents] = MakeShared<FEFAssetLoadEvent>(Event);
		++Count;
		Items += Size;
	}

	void FHistory::Clear()
	{
		Entries.Reset();
		Oldest = Count = Items = Discarded = 0;
	}

	void FHistory::UpdateLive(TArray<FEFAssetLoadEvent> State)
	{
		Live.Reset(State.Num());
		for (auto& Event : State) Live.Add(MakeShared<FEFAssetLoadEvent>(MoveTemp(Event)));
	}

	TArray<FEFAssetLoadEvent> FHistory::Snapshot() const
	{
		TArray<FEFAssetLoadEvent> Result;
		Result.Reserve(Count + Live.Num());
		for (int32 Index = 0; Index < Count; ++Index) Result.Add(*At(Index));
		for (const auto& Row : Live) Result.Add(*Row);
		return Result;
	}

	TMap<FGuid, FString> FHistory::Sessions() const
	{
		TMap<FGuid, FString> Labels;
		auto Add = [&Labels](const FRow& Row)
		{
			if (Row->Session.IsValid() && !Labels.Contains(Row->Session))
				Labels.Add(Row->Session, Row->World + TEXT("  ·  ") + Row->NetMode + TEXT("  ·  ") + Row->Session.ToString().Left(8));
		};
		for (const auto& Row : Live) Add(Row);
		for (int32 I = Count - 1; I >= 0; --I) Add(At(I));
		Labels.ValueSort([](const FString& A, const FString& B) { return A < B; });
		return Labels;
	}

	static bool Matches(const FEFAssetLoadEvent& E, const FString& Term)
	{
		return E.Stage.Contains(Term) || E.Code.Contains(Term) || E.Owner.Contains(Term) || E.Group.Contains(Term) ||
			E.World.Contains(Term) || E.NetMode.Contains(Term) || E.Playtest.Contains(Term) || E.Scope.Contains(Term) ||
			E.Session.ToString().Contains(Term) || LexToString(E.RequestId) == Term || LexToString(E.LeaseId) == Term ||
			LexToString(E.TransitionId) == Term || E.Items.ContainsByPredicate([&](const FEFAssetRowInfo& Item)
			{
				return Item.Path.Contains(Term) || Item.Code.Contains(Term) || Item.Actual.Contains(Term) || Item.Expected.Contains(Term);
			});
	}

	TArray<FRow> FHistory::Filter(EPage Page, const FString& Search, TOptional<FGuid> Session) const
	{
		TArray<FRow> Result;
		TArray<FString> Terms;
		Search.ParseIntoArrayWS(Terms);
		auto Add = [&](const FRow& Row)
		{
			if (Page != EPage::Sync && Session.IsSet() && Row->Session != Session.GetValue()) return;
			for (const FString& Term : Terms) if (!Matches(*Row, Term)) return;
			Result.Add(Row);
		};

		// A tab opened during a long load has no Requested record. Prefer the current wait in either case.
		TMap<FGuid, TSet<int64>> Waiting;
		for (const auto& Row : Live)
		{
			if (Page == EPage::Leases && Row->Stage == TEXT("LiveLease")) Add(Row);
			if (Page == EPage::Requests && Row->Stage == TEXT("Pending"))
			{
				Waiting.FindOrAdd(Row->Session).Add(Row->RequestId);
				Add(Row);
			}
		}
		if (Page == EPage::Requests || Page == EPage::Sync)
		{
			for (int32 I = Count - 1; I >= 0; --I)
			{
				const auto& Row = At(I);
				if ((Page == EPage::Sync) != (Row->Stage == TEXT("Sync"))) continue;
				const auto* Ids = Waiting.Find(Row->Session);
				if (Row->Stage == TEXT("Requested") && Ids && Ids->Contains(Row->RequestId)) continue;
				Add(Row);
			}
		}
		return Result;
	}
}
#endif
