// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootShared.h"

// A table, an entry or a group that gets another name in an update, or a limit that comes and goes. Misses, limits, open
// offers and other tables follow.
namespace ESGLoot
{
static bool Same(const FString& L, const FString& R) { return L.Equals(R,ESearchCase::CaseSensitive); }
static FString Join(const FString& A, const FString& B) { return A + TEXT("/") + B; }
/** Scope and name of a counter. */
static bool Halves(const FString& Key, FString& Scope, FString& Name) { return Key.Split(TEXT("/"),&Scope,&Name); }

/** Which way a counter goes that an option of an open offer names. */
static const FMove* WayOf(const TArray<FMove>& Moves, const FString& Name, const FString& Table, const FString& Entry, bool bStays)
{
	const FMove* Only = nullptr;
	int32 Known = 0;
	for (const auto& Move : Moves)
	{
		const bool bMine = Same(Move.Entry,Entry) && Same(Move.Table,Table);
		// An offer of an earlier release holds a place of its entry under the bare name.
		if (bMine && (Same(Move.From,Name) || Same(Name,Entry))) return &Move;
		if (!Same(Move.From,Name)) continue;
		Only = &Move;
		++Known;
		// The whole group moves, except for an entry that only has the same name.
		if (Move.Entry.IsEmpty() && !Same(Entry,Move.From)) return &Move;
	}
	return Known && !bStays ? Only : nullptr;
}

bool MoveCounters(FESGContext& C, const TArray<FMove>& Moves, bool bMerge, int64& Count)
{
	const auto* Counters = Moves.Num() ? Rows(*C.Root,TEXT("counters")) : nullptr;
	if (!Counters) return true;
	struct FArrival { FString From, To; TSharedRef<FJsonObject> Row; };
	TArray<FArrival> Arrivals;
	TSet<FString> Gone, Stays;
	/** The new counters. True when nothing depends on the number of awards. */
	TMap<FString,bool> Places;
	for (const FString& Key : World::SortedKeys(*Counters))
	{
		FString Scope, Name;
		const auto* Row = Obj(*Counters,Key);
		if (!Row || !Halves(Key,Scope,Name)) continue;
		const bool bEarlier = ReadCounter(Row).bEarlier;
		for (const auto& Move : Moves)
		{
			// An earlier release counted the entries of all tables under one name. Each takes its share of it along.
			const bool bShare = bEarlier && Same(Name,Move.Entry) && Same(Move.From,Join(Move.Table,Move.Entry)) && !Counters->HasField(Join(Scope,Move.From));
			if (!bShare && !Same(Move.From,Name)) continue;
			if (bShare || bEarlier || Move.bCopy) Stays.Add(Key);
			else Gone.Add(Key);
			const FString Next = Join(Scope,Move.To);
			Places.Add(Next,Move.To.Contains(TEXT("/")));
			if (Next != Key && !Arrivals.ContainsByPredicate([&](const FArrival& A){ return A.From == Key && A.To == Next; })) Arrivals.Add({Key,Next,Clone(*Row)});
		}
	}
	if (Places.IsEmpty()) return true;
	for (const FString& Key : Gone) Edit(C,TEXT("counters")).RemoveField(Key);
	TSet<FString> New;
	for (const auto& A : Arrivals)
	{
		const FCounter There = ReadCounter(Find(*C.Root,TEXT("counters"),A.To)), Here = ReadCounter(&*A.Row);
		// The count of a table took its share of the earlier one along when it began, and has gone on since.
		FString Scope, Name;
		if (Here.bEarlier && There.bStored && !There.bEarlier && Halves(A.From,Scope,Name) && A.To.EndsWith(TEXT("/") + Name,ESearchCase::CaseSensitive)) continue;
		const bool bTaken = There.Misses || There.Issued || There.Reserved || There.Open || There.Pending;
		// Two counts cannot become one. The rename belongs into the same step as the new tables.
		if (bTaken && !bMerge && !New.Contains(A.To))
		{
			C.Where = TEXT("counters/") + A.To;
			return C.Fail(TEXT("name_taken"));
		}
		New.Add(A.To);
		FLedger Ledger(*C.Root);
		FCounter& N = Ledger.At(A.To);
		if (bTaken)
		{
			// Everything that was won counts towards the common limit. The patience is the longer one of the two.
			N.Issued = There.bEarlier ? FMath::Max(There.Issued,Here.Issued) : There.Issued + Here.Issued;
			N.Misses = FMath::Max(There.Misses,Here.Misses);
			N.Due = There.Due && Here.Due ? FMath::Min(There.Due,Here.Due) : FMath::Max(There.Due,Here.Due);
		}
		else N = Here;
		N.Reserved = N.Open = N.Pending = 0;
		N.Maximum = -1;
		N.bEarlier = false;
		N.Change();
		Ledger.Save(C);
		++Count;
	}

	auto Generation = [&](const FString& Key) { return ReadCounter(Find(*C.Root,TEXT("counters"),Key)).Generation; };
	TMap<FString,int64> Last;
	for (const auto& A : Arrivals) Last.Add(A.From,ReadCounter(&*A.Row).Generation);
	const auto* Rolls = Rows(*C.Root,TEXT("rolls"));
	if (Rolls)
		for (const FString& Key : World::SortedKeys(*Rolls))
		{
			const auto* Known = Find(*C.Root,TEXT("rolls"),Key);
			if (!Known || Final(*Known)) continue;
			auto R = Clone(*Known);
			const FString Outer = Str(*R,TEXT("table_id"));
			bool bFound = false;
			for (const auto& V : Arr(*R,TEXT("options")))
			{
				auto& Option = *V->AsObject();
				const FString Table = Str(Option,TEXT("table"),Outer), Entry = Str(Option,TEXT("entry"));
				auto Point = [&](FJsonObject& Row, const TCHAR* Field, const TCHAR* Life)
				{
					FString Scope, Name;
					const FString Old = Str(Row,Field);
					const FMove* Way = Halves(Old,Scope,Name) ? WayOf(Moves,Name,Table,Entry,Stays.Contains(Old) || !Gone.Contains(Old)) : nullptr;
					const FString Next = Way ? Join(Scope,Way->To) : FString();
					if (!Way || Next == Old || !Find(*C.Root,TEXT("counters"),Next)) return;
					Row.SetStringField(Field,Next);
					// A hold of a count that was started again stays lost.
					Row.SetNumberField(Life,Int(Row,Life,1) == Last.FindRef(Old) ? Generation(Next) : 0);
					bFound = true;
				};
				Point(Option,TEXT("counter"),TEXT("generation"));
				Point(Option,TEXT("pity"),TEXT("pity_generation"));
				for (const TCHAR* List : {TEXT("helps"),TEXT("patience")})
					for (const auto& Help : Arr(Option,List)) Point(*Help->AsObject(),TEXT("pity"),TEXT("generation"));
			}
			// The next offer of a reroll counts in the new place too.
			auto Follow = [&](FJsonObject& Table, const FString& Name)
			{
				for (const auto& V : Arr(Table,TEXT("entries")))
					for (const auto& Move : Moves)
					{
						auto& E = *V->AsObject();
						if (!Move.Now || !Same(Move.Table,Name) || !Same(Move.Entry,Str(E,TEXT("id")))) continue;
						for (const TCHAR* Field : {TEXT("group"),TEXT("most_times"),TEXT("limit_by")})
							if (Move.Now->HasField(Field)) E.SetField(Field,Move.Now->TryGetField(Field));
							else E.RemoveField(Field);
						bFound = true;
					}
			};
			if (R->HasField(TEXT("table"))) Follow(Ensure(*R,TEXT("table")),Outer);
			if (const auto* Frozen = Obj(*R,TEXT("catalog"))) for (const FString& Name : World::SortedKeys(*Frozen)) Follow(Ensure(Ensure(*R,TEXT("catalog")),Name),Name);
			if (!bFound) continue;
			Edit(C,TEXT("rolls")).SetObjectField(Key,R);
			++Count;
		}

	// The holds of both places, counted again from the offers.
	TMap<FString,FCounter> Holds;
	CountHolds(*C.Root,Holds);
	FLedger Ledger(*C.Root);
	for (const FString& Key : Stays) if (!Places.Contains(Key)) Places.Add(Key,ReadCounter(Find(*C.Root,TEXT("counters"),Key)).bPlain);
	for (const auto& Place : Places)
	{
		const FCounter Real = Holds.FindRef(Place.Key);
		FCounter& N = Ledger.At(Place.Key);
		if (N.Reserved == Real.Reserved && N.Open == Real.Open && N.Pending == Real.Pending && N.bPlain == Place.Value) continue;
		N.Reserved = Real.Reserved;
		N.Open = Real.Open;
		N.Pending = Real.Pending;
		N.bPlain = Place.Value;
		N.Change();
	}
	Ledger.Save(C);
	return C.Error.IsEmpty();
}

struct FRename
{
	enum class EKind : uint8 { Table, Entry, Group };
	EKind Kind = EKind::Table;
	/** The table of an entry, or empty for every table that has it. */
	FString From, To, Table;
	bool In(const FString& Name) const { return Table.IsEmpty() || Same(Name,Table); }
};

/** Follow a table name through a definition: child tables, fallbacks, affixes and lists inside a reward. */
static bool FollowTable(TSharedPtr<FJsonValue>& V, const FRename& N, bool bNamed)
{
	if (!V) return false;
	if (V->Type == EJson::String)
	{
		if (!bNamed || !Same(V->AsString(),N.From)) return false;
		V = Text(N.To);
		return true;
	}
	bool bFound = false;
	if (V->Type == EJson::Array)
	{
		auto Items = V->AsArray();
		for (auto& Item : Items) bFound |= FollowTable(Item,N,bNamed);
		if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Items));
	}
	else if (V->Type == EJson::Object)
	{
		auto Row = MakeShared<FJsonObject>(*V->AsObject());
		for (auto& Pair : Row->Values) bFound |= FollowTable(Pair.Value,N,Pair.Key == TEXT("table") || Pair.Key == TEXT("tables") || Pair.Key == TEXT("fallback"));
		if (bFound) V = MakeShared<FJsonValueObject>(Row);
	}
	return bFound;
}

static const FJsonObject* EntryOf(const FJsonObject& Table, const FString& Name)
{
	for (const auto& V : Arr(Table,TEXT("entries"))) if (Same(Str(*V->AsObject(),TEXT("id")),Name)) return V->AsObject().Get();
	return nullptr;
}

/** The same definition with the new name, or null when it does not mention the old one. */
static TSharedPtr<FJsonObject> Renamed(const FString& Name, const FJsonObject& Row, const FRename& N)
{
	TSharedPtr<FJsonValue> V = MakeShared<FJsonValueObject>(Clone(Row));
	if (N.Kind == FRename::EKind::Table) return FollowTable(V,N,false) ? V->AsObject() : nullptr;
	const bool bEntry = N.Kind == FRename::EKind::Entry;
	if (bEntry && (!N.In(Name) || EntryOf(Row,N.To))) return nullptr;
	const TCHAR* Field = bEntry ? TEXT("id") : TEXT("group");
	bool bFound = false;
	for (const auto& Item : Arr(*V->AsObject(),TEXT("entries")))
	{
		if (!Same(Str(*Item->AsObject(),Field),N.From)) continue;
		Item->AsObject()->SetStringField(Field,N.To);
		bFound = true;
	}
	return bFound ? V->AsObject() : nullptr;
}

/** Definitions that still use the old name are published again, so all their checks run once more. */
static bool MoveTables(FESGContext& C, const FRename& N, int64& Count)
{
	const auto* Catalog = Rows(*C.Root,TEXT("catalog"));
	if (!Catalog) return true;
	auto Plan = MakeShared<FJsonObject>(), Changed = MakeShared<FJsonObject>();
	const bool bTable = N.Kind == FRename::EKind::Table;
	for (const FString& Name : World::SortedKeys(*Catalog))
	{
		auto Next = Renamed(Name,*Obj(*Catalog,Name),N);
		const bool bItself = bTable && Same(Name,N.From);
		// The update may have published the new table already.
		if (bItself && Catalog->HasField(N.To)) continue;
		if (bItself)
		{
			if (!Next) Next = Clone(*Obj(*Catalog,Name));
			Next->SetStringField(TEXT("table"),N.To);
		}
		if (Next) Changed->SetObjectField(bItself ? N.To : Name,Next);
	}
	if (bTable && Catalog->HasField(N.From)) Plan->SetArrayField(TEXT("remove"),{Text(N.From)});
	if (Changed->Values.IsEmpty() && !Plan->HasField(TEXT("remove"))) return true;
	Plan->SetObjectField(TEXT("tables"),Changed);
	Count += Changed->Values.Num();
	return Republish(C,*Plan);
}

/** Where an entry of some table still counts under this bare name: as an entry with a limit of its own, or as a member of a group. */
static FString CountsAs(const FESGContext& C, const FString& Name, bool bMember)
{
	if (const auto* Catalog = Rows(*C.Root,TEXT("catalog")))
		for (const FString& Table : World::SortedKeys(*Catalog))
			for (const auto& V : Arr(*Obj(*Catalog,Table),TEXT("entries")))
			{
				const auto& E = *V->AsObject();
				if (E.HasField(TEXT("group")) == bMember && Same(GroupOf(Table,E),Name)) return Table + TEXT(".entries.") + Str(E,TEXT("id"));
			}
	return {};
}

/** An open offer names its entries, and one that can be rerolled carries its tables with it. */
static void MoveOffers(FESGContext& C, const FRename& N, int64& Count)
{
	const auto* Rolls = Rows(*C.Root,TEXT("rolls"));
	if (!Rolls) return;
	for (const FString& Key : World::SortedKeys(*Rolls))
	{
		const auto* Known = Find(*C.Root,TEXT("rolls"),Key);
		if (!Known || Final(*Known)) continue;
		auto R = Clone(*Known);
		const FString Outer = Str(*R,TEXT("table_id"));
		const bool bTable = N.Kind == FRename::EKind::Table;
		bool bFound = false;
		for (const auto& V : Arr(*R,TEXT("options")))
		{
			auto& Option = *V->AsObject();
			if (bTable && Same(Str(Option,TEXT("table")),N.From)) { Option.SetStringField(TEXT("table"),N.To); bFound = true; }
			// Entries that a roll has brought along belong to no table.
			const FString Table = Str(Option,TEXT("table"),Outer);
			if (N.Kind != FRename::EKind::Entry || Table.IsEmpty() || !N.In(Table) || !Same(Str(Option,TEXT("entry")),N.From)) continue;
			Option.SetStringField(TEXT("entry"),N.To);
			bFound = true;
		}
		if (bTable && Same(Outer,N.From)) { R->SetStringField(TEXT("table_id"),N.To); bFound = true; }
		if (const auto* Table = Obj(*R,TEXT("table")))
			if (const auto Next = Renamed(Str(*Table,TEXT("table")),*Table,N)) { R->SetObjectField(TEXT("table"),Next); bFound = true; }
		if (const auto* Frozen = Obj(*R,TEXT("catalog")))
		{
			auto Tables = MakeShared<FJsonObject>();
			for (const FString& Name : World::SortedKeys(*Frozen))
			{
				const auto Next = Renamed(Name,*Obj(*Frozen,Name),N);
				const bool bItself = bTable && Same(Name,N.From);
				bFound |= Next.IsValid() || bItself;
				Tables->SetObjectField(bItself ? N.To : Name,Next ? Next : Clone(*Obj(*Frozen,Name)).ToSharedPtr());
			}
			R->SetObjectField(TEXT("catalog"),Tables);
		}
		if (!bFound) continue;
		Edit(C,TEXT("rolls")).SetObjectField(Key,R);
		++Count;
	}
}

/** Rename an entry in one table, or in all that have it. The update may have published the new name already. */
static bool RenameEntry(FESGContext& C, const FRename& N, TArray<FMove>& Moves, int64& Count)
{
	const auto* Catalog = Rows(*C.Root,TEXT("catalog"));
	if (Catalog) for (const FString& Name : World::SortedKeys(*Catalog))
	{
		const auto& Table = *Obj(*Catalog,Name);
		const auto* Old = N.In(Name) ? EntryOf(Table,N.From) : nullptr;
		const auto* New = N.In(Name) ? EntryOf(Table,N.To) : nullptr;
		if (Old && New)
		{
			C.Where = Name + TEXT(".entries.") + N.To;
			return C.Fail(TEXT("name_taken"));
		}
		if (!Old && !New) continue;
		auto Entry = MakeShared<FJsonObject>(Old ? *Old : *New);
		Entry->SetStringField(TEXT("id"),N.From);
		const FString Last = GroupOf(Name,*Entry);
		Entry->SetStringField(TEXT("id"),N.To);
		const FString Next = GroupOf(Name,*Entry);
		// A limit that came with the same update has not taken the counts of the old name along.
		const FString Own = Join(Name,N.From);
		Moves.Add({Own,Next,Name,N.From});
		if (Last != Own && Last != Next) Moves.Add({Last,Next,Name,N.From});
	}
	if (Moves.IsEmpty()) return C.Fail(TEXT("missing_entry"));
	if (!MoveTables(C,N,Count)) return false;
	// One limit of several tables stays one. They get the new name together, or none does.
	if (!Moves.ContainsByPredicate([&](const FMove& Move){ return Same(Move.From,N.From); })) return true;
	if (const FString Other = CountsAs(C,N.From,false); !Other.IsEmpty())
	{
		C.Where = Other;
		return C.Fail(TEXT("limit_shared"));
	}
	const bool bGroup = !CountsAs(C,N.From,true).IsEmpty();
	for (auto& Move : Moves) Move.bCopy = bGroup && Same(Move.From,N.From);
	return true;
}

/** A renamed table counts its entries under its new name. */
static void RenameOwn(const FESGContext& C, const FRename& N, TArray<FMove>& Moves)
{
	const auto* Counters = Rows(*C.Root,TEXT("counters"));
	if (!Counters) return;
	TSet<FString> Known;
	FString Scope, Name, Table, Entry;
	for (const FString& Key : World::SortedKeys(*Counters))
	{
		if (!Halves(Key,Scope,Name) || !Halves(Name,Table,Entry) || !Same(Table,N.From) || Known.Contains(Entry)) continue;
		Known.Add(Entry);
		Moves.Add({Name,Join(N.To,Entry),Table,Entry});
	}
}

bool Rename(FESGContext& C, const FJsonObject& A)
{
	FRename N;
	const FString Kind = Str(A,TEXT("kind"));
	N.From = Str(A,TEXT("from"));
	N.To = Str(A,TEXT("to"));
	N.Table = Str(A,TEXT("table"));
	N.Kind = Kind == TEXT("entry") ? FRename::EKind::Entry : Kind == TEXT("group") ? FRename::EKind::Group : FRename::EKind::Table;
	const bool bEntry = N.Kind == FRename::EKind::Entry;
	if (!HostOnly(C)) return false;
	if (!Id(N.From) || !Id(N.To) || Same(N.From,N.To) || !OptionalIds(A,{TEXT("table")}) || (Kind != TEXT("table") && Kind != TEXT("entry") && Kind != TEXT("group")) ||
		(!bEntry && A.HasField(TEXT("table")))) return C.Fail(TEXT("invalid_rename"));
	int64 Count = 0;
	TArray<FMove> Moves;
	if (bEntry)
	{
		if (!RenameEntry(C,N,Moves,Count)) return false;
	}
	else if (!MoveTables(C,N,Count)) return false;
	if (N.Kind == FRename::EKind::Table) RenameOwn(C,N,Moves);
	// An entry with a limit may have the same name as the group. It keeps the count, and the group takes a copy along.
	if (N.Kind == FRename::EKind::Group) Moves.Add({N.From,N.To,FString(),FString(),!CountsAs(C,N.From,false).IsEmpty()});
	if (!MoveCounters(C,Moves,false,Count)) return false;
	MoveOffers(C,N,Count);
	// Rewards of quests, encounters and jobs open tables by name, and conditions ask how often a group was won. Their word
	// follows when nobody counts under the old one any more.
	const bool bAll = N.Kind == FRename::EKind::Table || ((!bEntry || N.Table.IsEmpty()) && CountsAs(C,N.From,true).IsEmpty() && CountsAs(C,N.From,false).IsEmpty());
	if (bAll)
	{
		FJsonObject Others;
		Others.SetStringField(TEXT("kind"),N.Kind == FRename::EKind::Table ? TEXT("table") : TEXT("loot_group"));
		Others.SetStringField(TEXT("from"),N.From);
		Others.SetStringField(TEXT("to"),N.To);
		if (!C.Run(TEXT("rule_rename"),Others)) return false;
		Count += Int(*C.Output,TEXT("count"));
	}
	C.Output = MakeShared<FJsonObject>();
	for (const TCHAR* Field : {TEXT("kind"),TEXT("from"),TEXT("to"),TEXT("table")}) if (A.HasField(Field)) C.Output->SetStringField(Field,Str(A,Field));
	C.Output->SetNumberField(TEXT("count"),Count);
	C.Emit(TEXT("loot_renamed"),*C.Output);
	return C.Error.IsEmpty();
}
}
