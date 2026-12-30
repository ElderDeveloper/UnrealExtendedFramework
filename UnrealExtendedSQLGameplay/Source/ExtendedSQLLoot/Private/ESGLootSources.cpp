// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootShared.h"

namespace ESGLoot
{
static void ShowSource(FESGContext& C, const FString& Name, bool bMore = false)
{
	const auto& Row = *Find(*C.Root,TEXT("sources"),Name);
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("source"),Name);
	C.Output->SetNumberField(TEXT("generation"),Int(Row,TEXT("generation")));
	C.Output->SetNumberField(TEXT("revision"),Int(Row,TEXT("revision")));
	if (bMore) C.Output->SetBoolField(TEXT("more"),true);
}
static void SourceChanged(FESGContext& C, const FString& Name, const TCHAR* Change)
{
	ShowSource(C,Name);
	FJsonObject Event(*C.Output);
	Event.SetStringField(TEXT("change"),Change);
	C.Emit(TEXT("loot_source_changed"),Event);
}

// The rolls of this generation that still wait. A chest cannot change under an offer of its own.
// Each of them is an event, so very many are ended in several calls.
static bool EndOffers(FESGContext& C, const FString& Name, bool bCancel, const TCHAR* Reason, bool& bMore)
{
	int32 Ended = 0;
	const auto Source = Hold(*C.Root,TEXT("sources"),Name);
	const auto* Slots = Obj(*Source,TEXT("rolls"));
	if (!Slots) return true;
	for (const FString& Slot : World::SortedKeys(*Slots))
	{
		const FString Key = Str(*Slots,Slot);
		const auto* R = Find(*C.Root,TEXT("rolls"),Key);
		if (!R || Final(*R)) continue;
		if (!bCancel && !Overdue(*R,C.Now)) return C.Fail(TEXT("source_busy"));
		if (Is(*R,TEXT("delivering"))) return C.Fail(TEXT("delivery_pending"));
		if (++Ended > 128) { bMore = true; return true; }
		FJsonObject Why;
		Why.SetStringField(TEXT("reason"),Reason);
		if (!Finish(C,Key,Why,Overdue(*R,C.Now) ? EEnd::Expire : EEnd::Cancel)) return false;
	}
	return true;
}

static void Schedule(FJsonObject& Row, int64 Now)
{
	const int64 Every = Int(Row,TEXT("restock_every"));
	if (Every > 0) Row.SetNumberField(TEXT("restock_at"),Now + Every);
	else Row.RemoveField(TEXT("restock_at"));
}

bool Restock(FESGContext& C, const FString& Name, bool bCancel, bool& bMore)
{
	if (!EndOffers(C,Name,bCancel,TEXT("restocked"),bMore)) return false;
	if (bMore) return true;
	auto& Row = Edit(C,TEXT("sources"),Name);
	Row.SetNumberField(TEXT("generation"),Int(Row,TEXT("generation"))+1);
	Row.SetNumberField(TEXT("revision"),Int(Row,TEXT("revision"))+1);
	Row.RemoveField(TEXT("rolls"));
	Row.RemoveField(TEXT("retry_at"));
	Row.RemoveField(TEXT("tries"));
	// After a long pause the chest is filled once. The next time keeps its place in the rhythm.
	const int64 Every = Int(Row,TEXT("restock_every")), At = Int(Row,TEXT("restock_at"),C.Now);
	if (Every > 0) Row.SetNumberField(TEXT("restock_at"),At > C.Now ? C.Now + Every : At + ((C.Now-At)/Every+1)*Every);
	return true;
}

bool Source(FESGContext& C, const FJsonObject& A)
{
	const FString Name = Str(A,TEXT("source"));
	const bool bCreate = C.Operation == TEXT("loot_source"), bAccess = C.Operation == TEXT("loot_access");
	if (!HostOnly(C)) return false;
	const auto* Known = Find(*C.Root,TEXT("sources"),Name);
	const bool bLive = Known && !Known->HasField(TEXT("closed_at"));
	if (!Id(Name) || (!A.HasField(TEXT("players")) && (bCreate || bAccess)) || !IdList(A,TEXT("players")) || Arr(A,TEXT("players")).Num() > 128 ||
		!OptionalFields(A,EJson::Boolean,{TEXT("shared"),TEXT("cancel")}) || !OptionalIntegers(A,{TEXT("restock_every")},0) || bCreate == bLive) return C.Fail(TEXT("invalid_source"));
	if (!bCreate && (Int(A,TEXT("generation")) != Int(*Known,TEXT("generation")) || Int(A,TEXT("revision")) != Int(*Known,TEXT("revision")))) return C.Fail(TEXT("stale_source"));
	if (bCreate)
	{
		auto& Row = Edit(C,TEXT("sources"),Name);
		// A chest that is placed again under its old name never repeats a generation.
		for (const TCHAR* Field : {TEXT("closed_at"),TEXT("rolls"),TEXT("shared"),TEXT("restock_every"),TEXT("restock_at")}) Row.RemoveField(Field);
		Row.SetNumberField(TEXT("generation"),Int(Row,TEXT("generation"))+1);
		Row.SetNumberField(TEXT("revision"),Int(Row,TEXT("revision"))+1);
	}
	else if (!bAccess)
	{
		bool bMore = false;
		if (!Restock(C,Name,Bool(A,TEXT("cancel")),bMore)) return false;
		if (bMore) { ShowSource(C,Name,true); return true; }
	}
	auto& Row = Edit(C,TEXT("sources"),Name);
	if (bAccess) Row.SetNumberField(TEXT("revision"),Int(Row,TEXT("revision"))+1);
	else
	{
		Row.SetBoolField(TEXT("shared"),Bool(A,TEXT("shared"),Bool(Row,TEXT("shared"))));
		if (A.HasField(TEXT("restock_every"))) { Row.SetNumberField(TEXT("restock_every"),Int(A,TEXT("restock_every"))); Schedule(Row,C.Now); }
	}
	if (A.HasField(TEXT("players"))) Row.SetArrayField(TEXT("players"),Arr(A,TEXT("players")));
	SourceChanged(C,Name,bCreate ? TEXT("created") : bAccess ? TEXT("access") : TEXT("restocked"));
	return true;
}

// The chest is gone. Its results stay readable until the host prunes them.
bool CloseSource(FESGContext& C, const FJsonObject& A)
{
	const FString Name = Str(A,TEXT("source"));
	if (!HostOnly(C)) return false;
	const auto* Known = Find(*C.Root,TEXT("sources"),Name);
	if (!Known || Known->HasField(TEXT("closed_at"))) return C.Fail(TEXT("invalid_source"));
	if ((A.HasField(TEXT("generation")) && Int(A,TEXT("generation")) != Int(*Known,TEXT("generation"))) ||
		(A.HasField(TEXT("revision")) && Int(A,TEXT("revision")) != Int(*Known,TEXT("revision")))) return C.Fail(TEXT("stale_source"));
	bool bMore = false;
	if (!EndOffers(C,Name,true,TEXT("source_closed"),bMore)) return false;
	if (bMore) { ShowSource(C,Name,true); return true; }
	auto& Row = Edit(C,TEXT("sources"),Name);
	Row.SetNumberField(TEXT("revision"),Int(Row,TEXT("revision"))+1);
	Row.SetNumberField(TEXT("closed_at"),C.Now);
	Row.RemoveField(TEXT("restock_at"));
	SourceChanged(C,Name,TEXT("closed"));
	return true;
}

/** The table whose entry is meant by its name alone. Empty for a name that counts for itself: a group, or an entry with a
 * limit. Two tables with such an entry have two counts, so the question has to say which. */
static bool TableOf(FESGContext& C, const FString& Entry, FString& Table)
{
	int32 Known = 0;
	if (const auto* Catalog = Rows(*C.Root,TEXT("catalog")))
		for (const auto& Pair : Catalog->Values)
			if (const auto* Row = World::AsRow(Pair.Value))
				for (const auto& V : Arr(*Row,TEXT("entries")))
				{
					const auto& E = *V->AsObject();
					const bool bGroup = E.HasField(TEXT("group"));
					if (Str(E,bGroup ? TEXT("group") : TEXT("id")) != Entry) continue;
					if (bGroup || E.HasField(TEXT("most_times"))) { Table.Reset(); return true; }
					Table = Pair.Key;
					++Known;
				}
	if (Known > 1) C.Where = TEXT("table");
	return Known < 2 || C.Fail(TEXT("table_required"));
}

// With a table, the group may also be the name of one of its entries. An earlier release counted that one under Old.
static bool CounterKey(FESGContext& C, const FJsonObject& A, FString& Key, FString& Old)
{
	const FString Table = Str(A,TEXT("table"));
	FString Group = Str(A,TEXT("group"));
	if (!Id(Group) || !OptionalIds(A,{TEXT("scope"),TEXT("table")})) return C.Fail(TEXT("invalid_counter"));
	const FString Scope = Str(A,TEXT("scope"),C.Issuer) + TEXT("/");
	Old.Reset();
	if (!Table.IsEmpty())
	{
		const FString Entry = Group;
		Group = Table + TEXT("/") + Entry;
		if (const auto* Known = Find(*C.Root,TEXT("catalog"),Table))
			for (const auto& V : Arr(*Known,TEXT("entries")))
				if (Str(*V->AsObject(),TEXT("id")) == Entry) { Group = GroupOf(Table,*V->AsObject()); break; }
		if (Group.Contains(TEXT("/"))) Old = Scope + Entry;
	}
	else if (const FCounter Bare = ReadCounter(Find(*C.Root,TEXT("counters"),Scope + Group)); !Bare.bStored || Bare.bEarlier)
	{
		// Nobody counts under the bare name today, so a table may have an entry that is called like this.
		FString Only;
		if (!TableOf(C,Group,Only)) return false;
		if (!Only.IsEmpty())
		{
			Old = Scope + Group;
			Group = Only + TEXT("/") + Group;
		}
	}
	Key = Scope + Group;
	return true;
}

bool Times(FESGContext& C, const FJsonObject& A)
{
	FString Key, Old;
	if (!CounterKey(C,A,Key,Old)) return false;
	FLedger Ledger(*C.Root);
	const FCounter& N = Ledger.At(Key,Old);
	if ((C.bResolvedIntent || C.VisibleQuestions) &&
		(N.Visible == TEXT("host") || (N.Visible == TEXT("holder") && Str(A,TEXT("scope"),C.Issuer) != C.Issuer))) return C.Fail(TEXT("private"));
	const TPair<const TCHAR*,int64> Fields[] = {{TEXT("misses"),N.Misses},{TEXT("reserved"),N.Reserved},{TEXT("issued"),N.Issued},
		{TEXT("revision"),N.Revision},{TEXT("pending"),N.Pending},{TEXT("generation"),N.Generation},{TEXT("value"),N.Issued}};
	for (const auto& Field : Fields) C.Output->SetNumberField(Field.Key,Field.Value);
	return true;
}

bool Reset(FESGContext& C, const FJsonObject& A)
{
	FString Key, Old;
	if (!HostOnly(C) || !CounterKey(C,A,Key,Old)) return false;
	FLedger Ledger(*C.Root);
	const FCounter N = Ledger.At(Key,Old);
	const auto* Row = Find(*C.Root,TEXT("counters"),Key);
	if (!(Row || N.Revision) || N.Generation != Int(A,TEXT("generation")) || N.Revision != Int(A,TEXT("revision"),-1)) return C.Fail(TEXT("stale_counter"));
	if (N.Reserved || N.Open || N.Pending) return C.Fail(TEXT("counter_busy"));
	auto Next = MakeShared<FJsonObject>();
	Next->SetNumberField(TEXT("generation"),N.Generation+1);
	Next->SetNumberField(TEXT("revision"),N.Revision+1);
	C.Output = Clone(*Next);
	if (!N.Visible.IsEmpty()) Next->SetStringField(TEXT("visible"),N.Visible);
	Next->SetNumberField(TEXT("at"),C.Now);
	Edit(C,TEXT("counters")).SetObjectField(Key,Next);
	C.Output->SetStringField(TEXT("scope"),Str(A,TEXT("scope"),C.Issuer));
	C.Output->SetStringField(TEXT("group"),Str(A,TEXT("group")));
	if (A.HasField(TEXT("table"))) C.Output->SetStringField(TEXT("table"),Str(A,TEXT("table")));
	C.Emit(TEXT("loot_counter_reset"),*C.Output);
	return true;
}

// A run is over or a player has left for good. All counts of this scope leave together.
// One that still holds a reward for an open offer stays until the offer is closed.
bool Forget(FESGContext& C, const FJsonObject& A)
{
	const FString Scope = Str(A,TEXT("scope"));
	if (!HostOnly(C)) return false;
	if (!Id(Scope) || !OptionalIds(A,{TEXT("table")}) || !OptionalIntegers(A,{TEXT("limit")},1,1024)) return C.Fail(TEXT("invalid_counter"));
	const FString Prefix = Scope + TEXT("/") + (A.HasField(TEXT("table")) ? Str(A,TEXT("table")) + TEXT("/") : FString());
	const int64 Limit = Int(A,TEXT("limit"),256);
	TArray<FString> Gone;
	int32 Kept = 0;
	if (const auto* All = Rows(*C.Root,TEXT("counters")))
		for (const auto& Pair : All->Values)
		{
			if (!FString(*Pair.Key).StartsWith(Prefix,ESearchCase::CaseSensitive)) continue;
			const FCounter N = ReadCounter(World::AsRow(Pair.Value));
			if (N.Reserved || N.Open || N.Pending) ++Kept;
			else Gone.Add(FString(*Pair.Key));
		}
	Gone.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	const bool bMore = Gone.Num() > Limit;
	if (bMore) Gone.SetNum(int32(Limit));
	if (Gone.Num())
	{
		auto& Counters = Edit(C,TEXT("counters"));
		for (const FString& Key : Gone) Counters.RemoveField(Key);
	}
	C.Output->SetStringField(TEXT("scope"),Scope);
	C.Output->SetNumberField(TEXT("count"),Gone.Num());
	C.Output->SetNumberField(TEXT("kept"),Kept);
	C.Output->SetBoolField(TEXT("more"),bMore);
	if (Gone.Num()) C.Emit(TEXT("loot_counters_forgotten"),*C.Output);
	return true;
}
}
