// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootShared.h"
#include "ESGAlarm.h"
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGRetention.h"

namespace ESGLoot
{
// Offers that expire and chests that fill themselves. A row that failed waits for its own next attempt.
static int64 DueOf(const FJsonObject& Row, const TCHAR* Field)
{
	const int64 At = Int(Row,Field,-1);
	return At < 0 ? MAX_int64 : FMath::Max(At,Int(Row,TEXT("retry_at"),At));
}

static int64 NextWake(const FJsonObject& Root, int64)
{
	int64 First = MAX_int64;
	// Most rolls are receipts, so look for the cheap signs first.
	if (const auto* Rolls = Rows(Root,TEXT("rolls")))
		for (const auto& Pair : Rolls->Values)
			if (const auto* R = World::AsRow(Pair.Value); R && !R->HasField(TEXTVIEW("closed_at")) && R->HasField(TEXTVIEW("ends_at")) && Waiting(*R))
				First = FMath::Min(First,DueOf(*R,TEXT("ends_at")));
	if (const auto* Sources = Rows(Root,TEXT("sources")))
		for (const auto& Pair : Sources->Values)
			if (const auto* S = World::AsRow(Pair.Value)) First = FMath::Min(First,DueOf(*S,TEXT("restock_at")));
	return First == MAX_int64 ? -1 : First;
}

bool Wake(FESGContext& C, const FJsonObject& A)
{
	if (!HostOnly(C)) return false;
	if (!OptionalIntegers(A,{TEXT("limit")},1,128)) return C.Fail(TEXT("bad_page"));
	struct FDue { int64 At; FString Key; bool bSource; };
	TArray<FDue> Due;
	if (const auto* Rolls = Rows(*C.Root,TEXT("rolls")))
		for (const auto& Pair : Rolls->Values)
			if (const auto* R = World::AsRow(Pair.Value); R && Waiting(*R))
				if (const int64 At = DueOf(*R,TEXT("ends_at")); At <= C.Now) Due.Add({At,FString(*Pair.Key),false});
	if (const auto* Sources = Rows(*C.Root,TEXT("sources")))
		for (const auto& Pair : Sources->Values)
			if (const auto* S = World::AsRow(Pair.Value))
				if (const int64 At = DueOf(*S,TEXT("restock_at")); At <= C.Now) Due.Add({At,FString(*Pair.Key),true});
	Due.Sort([](const FDue& L, const FDue& R)
	{
		if (L.At != R.At) return L.At < R.At;
		return L.bSource != R.bSource ? !L.bSource : L.Key.Compare(R.Key,ESearchCase::CaseSensitive) < 0;
	});
	const int32 Limit = int32(Int(A,TEXT("limit"),16));
	int32 Done = 0, Stuck = 0;
	const FJsonObject Nothing;
	for (int32 I=0; I<Due.Num() && I<Limit; ++I)
	{
		const FDue& Work = Due[I];
		const TCHAR* Family = Work.bSource ? TEXT("sources") : TEXT("rolls");
		const auto* Row = Find(*C.Root,Family,Work.Key);
		// Filling a chest again has already ended the offers of its last generation.
		if (!Row || (!Work.bSource && !Overdue(*Row,C.Now))) continue;
		FString Refusal;
		if (C.Attempt([&]
		{
			if (!Work.bSource) return Finish(C,Work.Key,Nothing,EEnd::Expire);
			bool bMore = false;
			if (!Restock(C,Work.Key,true,bMore)) return false;
			if (bMore) return true;
			FJsonObject Event;
			Event.SetStringField(TEXT("source"),Work.Key);
			for (const TCHAR* K : {TEXT("generation"),TEXT("revision")}) Event.SetField(K,Find(*C.Root,TEXT("sources"),Work.Key)->TryGetField(K));
			Event.SetStringField(TEXT("change"),TEXT("restocked"));
			C.Emit(TEXT("loot_source_changed"),Event);
			return true;
		},Refusal)) { ++Done; continue; }
		// A full page is nobody's fault. This one comes first in the next page.
		if (IsNotNow(Refusal,!(Done+Stuck))) break;
		// The others go on. This one is tried again later and later, and the host reads why.
		auto& Held = Edit(C,Family,Work.Key);
		const int64 Tries = Int(Held,TEXT("tries"))+1;
		Held.SetNumberField(TEXT("tries"),Tries);
		Held.SetNumberField(TEXT("retry_at"),C.Now + FMath::Min<int64>(3600000,1000LL << FMath::Min<int64>(Tries,12)));
		FJsonObject Event;
		Event.SetStringField(Work.bSource ? TEXT("source") : TEXT("roll"),Work.Key);
		Event.SetStringField(TEXT("reason"),Refusal);
		Event.SetNumberField(TEXT("tries"),Tries);
		C.Emit(TEXT("loot_stuck"),Event);
		++Stuck;
	}
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("count"),Done);
	C.Output->SetNumberField(TEXT("stuck"),Stuck);
	const int64 Next = NextWake(*C.Root,C.Now);
	C.Output->SetBoolField(TEXT("more"),Next >= 0 && Next <= C.Now);
	C.Output->SetNumberField(TEXT("next"),Next);
	return C.Error.IsEmpty();
}

void CountHolds(const FJsonObject& Root, TMap<FString,FCounter>& Holds)
{
	const auto* Rolls = Rows(Root,TEXT("rolls"));
	if (!Rolls) return;
	for (const auto& Pair : Rolls->Values)
	{
		const auto* R = World::AsRow(Pair.Value);
		if (!R || Final(*R)) continue;
		for (const auto& V : Arr(*R,TEXT("options")))
		{
			const auto& Option = *V->AsObject();
			const FString Own = Str(Option,TEXT("counter")), Old = Str(Option,TEXT("pity"));
			if (!Own.IsEmpty()) Holds.FindOrAdd(Own).Reserved += Int(Option,TEXT("hold"),1);
			for (const auto& H : Arr(Option,TEXT("helps")))
			{
				auto& Pity = Holds.FindOrAdd(Str(*H->AsObject(),TEXT("pity")));
				++Pity.Open;
				Pity.Pending += Bool(*H->AsObject(),TEXT("guarantee"));
			}
			if (Old.IsEmpty()) continue;
			auto& Pity = Holds.FindOrAdd(Old);
			Pity.Open += Old != Own;
			Pity.Pending += Bool(Option,TEXT("guarantee"));
		}
	}
}

/** An open offer of an earlier release holds its entries under their bare names. Where an entry counts for its table now,
 * the hold goes along. Otherwise a guarantee that is on offer would come in the next roll as well. */
static bool AdoptHolds(FESGContext& C)
{
	const auto* Catalog = Rows(*C.Root,TEXT("catalog"));
	const auto* Rolls = Rows(*C.Root,TEXT("rolls"));
	if (!Catalog || !Rolls) return true;
	// The table that an entry belongs to. Empty when several have it, or when the name counts for itself.
	TMap<FString,FString> Tables;
	for (const auto& Pair : Catalog->Values)
		if (const auto* Table = World::AsRow(Pair.Value))
			for (const auto& V : Arr(*Table,TEXT("entries")))
			{
				const FString Group = GroupOf(FString(*Pair.Key),*V->AsObject());
				const bool bOwn = Group.Contains(TEXT("/"));
				const FString Name = bOwn ? Str(*V->AsObject(),TEXT("id")) : Group;
				Tables.Add(Name,bOwn && !Tables.Contains(Name) ? FString(*Pair.Key) : FString());
			}
	TArray<FMove> Moves;
	for (const FString& Key : World::SortedKeys(*Rolls))
	{
		const auto* Known = Find(*C.Root,TEXT("rolls"),Key);
		if (!Known || Final(*Known) || Known->HasField(TEXT("table_id"))) continue;
		auto R = Clone(*Known);
		bool bFound = false;
		for (const auto& V : Arr(*R,TEXT("options")))
		{
			auto& Option = *V->AsObject();
			const FString Entry = Str(Option,TEXT("entry")), Table = Option.HasField(TEXT("table")) ? FString() : Tables.FindRef(Entry);
			if (Table.IsEmpty()) continue;
			Option.SetStringField(TEXT("table"),Table);
			bFound = true;
			if (!Moves.ContainsByPredicate([&](const FMove& Move){ return Move.Entry == Entry; })) Moves.Add({Entry,Table + TEXT("/") + Entry,Table,Entry});
		}
		if (bFound) Edit(C,TEXT("rolls")).SetObjectField(Key,R);
	}
	int64 Count = 0;
	return MoveCounters(C,Moves,true,Count);
}

// A row without a date would stay for ever. Counters keep a mark, because each table still takes its share of them.
bool Adopt(FESGContext& C, TFunctionRef<bool()> Spend)
{
	TArray<FString> Old;
	auto Collect = [&](const TCHAR* Family, TFunctionRef<bool(const FJsonValue&)> Wanted)
	{
		Old.Reset();
		if (const auto* All = Rows(*C.Root,Family)) for (const auto& Pair : All->Values) if (Pair.Value && Wanted(*Pair.Value)) Old.Add(FString(*Pair.Key));
		Old.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	};
	Collect(TEXT("rolls"),[](const FJsonValue& V){ return V.Type == EJson::Object && Final(*V.AsObject()) && !V.AsObject()->HasField(TEXT("closed_at")); });
	for (const FString& Key : Old)
	{
		if (!Spend()) return false;
		auto& Row = Edit(C,TEXT("rolls"),Key);
		const auto* Paid = Obj(Row,TEXT("receipt"));
		Row.SetNumberField(TEXT("closed_at"),Paid ? Int(*Paid,TEXT("at"),C.Now) : C.Now);
	}
	Collect(TEXT("dispatches"),[](const FJsonValue& V){ return V.Type == EJson::Object && !Is(*V.AsObject(),TEXT("delivering")) && !V.AsObject()->HasField(TEXT("closed_at")); });
	for (const FString& Key : Old)
	{
		if (!Spend()) return false;
		Edit(C,TEXT("dispatches"),Key).SetNumberField(TEXT("closed_at"),C.Now);
	}
	// A proof was only the ticket that it had settled.
	Collect(TEXT("confirmations"),[](const FJsonValue& V){ return V.Type == EJson::String; });
	for (const FString& Key : Old)
	{
		if (!Spend()) return false;
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("dispatch"),Str(*Rows(*C.Root,TEXT("confirmations")),Key));
		Row->SetNumberField(TEXT("closed_at"),C.Now);
		Edit(C,TEXT("confirmations")).SetObjectField(Key,Row);
	}
	Collect(TEXT("counters"),[](const FJsonValue& V){ return V.Type == EJson::Object && V.AsObject()->Values.Num() && !V.AsObject()->HasField(TEXT("at")) && !V.AsObject()->HasField(TEXT("order")); });
	if (Old.IsEmpty()) return true;
	if (!AdoptHolds(C)) return false;
	TSet<FString> Used;
	if (const auto* Catalog = Rows(*C.Root,TEXT("catalog")))
		for (const auto& Pair : Catalog->Values)
			if (const auto* Table = World::AsRow(Pair.Value)) for (const auto& V : Arr(*Table,TEXT("entries"))) Used.Add(GroupOf(FString(*Pair.Key),*V->AsObject()));
	for (const FString& Key : Old)
	{
		if (!Spend()) return false;
		FString Scope, Name;
		Key.Split(TEXT("/"),&Scope,&Name);
		FLedger Ledger(*C.Root);
		FCounter& N = Ledger.At(Key);
		// How often an ordinary entry was given is only a statistic. A limit or a group needs the number.
		N.bPlain = N.Maximum < 0 && !Used.Contains(Name);
		N.Change();
		Ledger.Save(C);
	}
	return true;
}

/** Before anyone plays: offers whose rewards are gone wait for the host, those that work again return,
 * and every counter agrees with the offers that hold something of it. */
static void Open(FESGContext& C, int64& Budget, bool& bMore)
{
	auto Spend = [&] { if (Budget > 0) { --Budget; return true; } bMore = true; return false; };
	if (!Adopt(C,Spend)) return;
	if (const auto* Rolls = Rows(*C.Root,TEXT("rolls")))
	{
		TArray<FString> Wrong;
		for (const auto& Pair : Rolls->Values)
		{
			const auto* R = World::AsRow(Pair.Value);
			if (!R || !Waiting(*R) || (Is(*R,TEXT("quarantined")) && !Bool(*R,TEXT("missing_reward")))) continue;
			if (Available(C,*R) == Is(*R,TEXT("quarantined"))) Wrong.Add(FString(*Pair.Key));
		}
		Wrong.Sort();
		for (const FString& Key : Wrong)
		{
			if (!Spend()) return;
			auto& R = Edit(C,TEXT("rolls"),Key);
			const bool bBack = Is(R,TEXT("quarantined"));
			R.SetStringField(TEXT("status"),bBack ? TEXT("open") : TEXT("quarantined"));
			R.SetNumberField(TEXT("revision"),Int(R,TEXT("revision"))+1);
			if (bBack) R.RemoveField(TEXT("missing_reward"));
			else
			{
				R.SetBoolField(TEXT("missing_reward"),true);
				Opening::Report(C,TEXT("loot/rolls/") + Key,TEXT("missing_provider"));
			}
		}
	}
	const auto* Counters = Rows(*C.Root,TEXT("counters"));
	if (!Counters) return;
	TMap<FString,FCounter> Holds;
	CountHolds(*C.Root,Holds);
	TArray<FString> Wrong;
	for (const auto& Pair : Counters->Values)
	{
		if (Pair.Key == TEXT("timeline")) continue;
		const auto* Row = World::AsRow(Pair.Value);
		if (!Row) continue;
		const FCounter N = ReadCounter(Row);
		const auto* Real = Holds.Find(FString(*Pair.Key));
		if (!Row->Values.Num() || N.Reserved != (Real ? Real->Reserved : 0) || N.Open != (Real ? Real->Open : 0) || N.Pending != (Real ? Real->Pending : 0)) Wrong.Add(FString(*Pair.Key));
	}
	Wrong.Sort();
	for (const FString& Key : Wrong)
	{
		if (!Spend()) return;
		// An earlier release left an empty row for every entry that a roll had looked at.
		if (!Find(*C.Root,TEXT("counters"),Key)->Values.Num()) { Edit(C,TEXT("counters")).RemoveField(Key); continue; }
		const FCounter Real = Holds.FindRef(Key);
		FLedger Ledger(*C.Root);
		FCounter& N = Ledger.At(Key);
		N.Reserved = Real.Reserved;
		N.Open = Real.Open;
		N.Pending = Real.Pending;
		N.Change();
		Ledger.Save(C);
		Opening::Report(C,TEXT("loot/counters/") + Key,TEXT("holds_repaired"));
	}
}

// Open offers, unconfirmed deliveries, limits and misses stay. Everything else can go once it is old enough.
static void Prune(FESGContext& C, int64 Before, Retention::FBudget& Budget)
{
	const FString Loot(TEXT("loot"));
	Adopt(C,[]{ return true; });
	auto Closed = [&](const FString&, const FJsonObject& Row) { return Retention::Ended(Row,Before); };
	// A name that leaves can come back. What is drawn under it then is something new.
	TArray<FString> Names;
	auto Leave = [&](const TCHAR* Family)
	{
		for (const FString& Name : Names) if (!Find(*C.Root,Family,Name)) NextUse(C,Name);
		Names.Reset();
	};
	Retention::Drop(C,Loot,TEXT("rolls"),Budget,[&](const FString& Key, const FJsonObject& Row)
	{
		if (!Final(Row) || !Retention::Ended(Row,Before)) return false;
		if (!Row.HasField(TEXT("source"))) Names.Add(Key);
		return true;
	});
	Leave(TEXT("rolls"));
	Retention::Drop(C,Loot,TEXT("dispatches"),Budget,Closed);
	Retention::Drop(C,Loot,TEXT("confirmations"),Budget,Closed);
	// The generation of a closed chest protects its old rolls. So they go first.
	if (!Budget.bMore) Retention::Drop(C,Loot,TEXT("sources"),Budget,[&](const FString& Key, const FJsonObject& Row)
	{
		if (!Retention::Ended(Row,Before)) return false;
		Names.Add(Key);
		return true;
	});
	Leave(TEXT("sources"));
	Retention::Drop(C,Loot,TEXT("counters"),Budget,[&](const FString& Key, const FJsonObject& Row)
	{
		if (Key == TEXT("timeline")) return false;
		const FCounter N = ReadCounter(&Row);
		return N.bPlain && !N.Misses && !N.Reserved && !N.Open && !N.Pending && N.Maximum < 0 && Retention::Ended(Row,Before,TEXT("at"));
	});
}
}

void RegisterESGLootUpkeep()
{
	FESGAlarmSource Offers;
	Offers.Next = &ESGLoot::NextWake;
	Offers.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"loot_wake","limit":%d})"),Limit); };
	Offers.Limit = 32;
	ESG::RegisterAlarm(TEXT("loot"),Offers);
	ESG::Opening::Register(TEXT("loot"),&ESGLoot::Open);
	ESG::Retention::Register(TEXT("loot"),&ESGLoot::Prune);
}
void UnregisterESGLootUpkeep()
{
	ESG::UnregisterAlarm(TEXT("loot"));
	ESG::Opening::Unregister(TEXT("loot"));
	ESG::Retention::Unregister(TEXT("loot"));
}
