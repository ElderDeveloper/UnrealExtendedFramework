// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLHistory.h"

#include "ESQLHistoryInternal.h"
#include "ESQLSubsystem.h"

FESQLChange FESQLChange::FromDelta(const FESQLDelta& Delta)
{
	FESQLChange Change;
	Change.Table = Delta.Table;
	Change.Key.Parts = Delta.Key;
	Change.Before = Delta.Before;
	Change.After = Delta.After;
	Change.Mask = static_cast<int64>(Delta.Mask);
	return Change;
}

void ESQL::FHistory::Clear()
{
	Entries.Reset();
	Bytes = 0;
	++Version;
	++Epoch;
}

void ESQL::FHistory::Record(const FESQLDelta& Delta, const FString& Command, int64 Ticket, int64 Revision)
{
	if (!Capacity || !Delta.Mask) return;
	const int64 Cost = ESQLResidentCost(Delta.Before, Delta.Key.Num(), 0) +
		ESQLResidentCost(Delta.After, Delta.Key.Num(), 0) + sizeof(FItem) +
		(Delta.Table.Len() + Command.Len() + 2LL) * sizeof(TCHAR);
	// Diagnostics must never reject a gameplay write.
	if (Cost > MaxBytes) return;
	FItem Item;
	Item.Bytes = Cost;
	Item.Entry.Revision = Revision;
	Item.Entry.Ticket = Ticket;
	Item.Entry.Command = Command;
	Item.Entry.Change = FESQLChange::FromDelta(Delta);
	Push(MoveTemp(Item));
}

void ESQL::FHistory::Push(FItem Item)
{
	if (!Capacity || Item.Bytes > MaxBytes) return;
	while (Entries.Num() >= Capacity || Bytes + Item.Bytes > MaxBytes)
	{
		Bytes -= Entries.First().Bytes;
		Entries.PopFront();
	}
	Bytes += Item.Bytes;
	Entries.Add(MoveTemp(Item));
	++Version;
}

TArray<FESQLHistoryEntry> ESQL::FHistory::Read(int32 Limit, const FString& Table) const
{
	TArray<FESQLHistoryEntry> Result;
	for (int32 I = Entries.Num() - 1; I >= 0 && Result.Num() < Limit; --I)
	{
		const auto& Entry = Entries[I].Entry;
		if (Table.IsEmpty() || Table == Entry.Change.Table) Result.Add(Entry);
	}
	return Result;
}

bool UESQLHistoryLibrary::SetCapacity(UObject* WorldContextObject, const FString& ProfileId, int32 MaxEntries)
{
	const auto Session = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	return Session && Session->SetHistoryCapacity(MaxEntries);
}

TArray<FESQLHistoryEntry> UESQLHistoryLibrary::GetHistory(UObject* WorldContextObject, const FString& ProfileId,
	const FString& Table, int32 MaxEntries)
{
	const auto Session = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	return Session ? Session->GetHistory(MaxEntries, Table) : TArray<FESQLHistoryEntry>();
}

bool UESQLHistoryLibrary::ClearHistory(UObject* WorldContextObject, const FString& ProfileId)
{
	const auto Session = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	if (!Session) return false;
	Session->ClearHistory();
	return true;
}

TArray<FString> UESQLHistoryLibrary::GetColumns(UObject* WorldContextObject, const FString& ProfileId, const FString& Table)
{
	const auto Session = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	const auto* Columns = Session ? Session->ChangeColumns(Table) : nullptr;
	return Columns ? *Columns : TArray<FString>();
}
