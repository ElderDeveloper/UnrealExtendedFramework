// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemStore.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace ESGItems
{
bool Includes(const FList& List, const FString& Key)
{
	return List.ContainsByPredicate([&](const auto& V) { return V->Type == EJson::String && V->AsString() == Key; });
}

TSet<FString> Words(const TCHAR* Text)
{
	TArray<FString> List;
	FString(Text).ParseIntoArrayWS(List);
	return TSet<FString>(List);
}

bool Known(FESGContext& C, const FJsonObject& Row, const TSet<FString>& Fields)
{
	for (const auto& Pair : Row.Values)
		if (!FString(*Pair.Key).StartsWith(TEXT("_")) && (!Id(FString(*Pair.Key)) || !Fields.Contains(FString(*Pair.Key))))
			return C.Fail(TEXT("unknown_argument_") + (Id(FString(*Pair.Key)) ? FString(*Pair.Key) : FString(TEXT("name"))));
	return true;
}

TArray<FString> Ordered(const FJsonObject& Rows)
{
	TArray<FString> Keys;
	ESG::JsonKeys(Rows.Values, Keys);
	Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	return Keys;
}

bool CountValid(const FJsonObject& A)
{
	const int64 N = Int(A,TEXT("count"),A.HasField(TEXT("count")) ? 0 : 1);
	return N > 0 && N <= MaxUnits;
}

bool Weighable(double Weight, double Most)
{
	const double Grains = Weight * Grain;
	return Weight >= 0 && Weight <= Most && FMath::Abs(Grains - FMath::RoundToDouble(Grains)) < 1.e-3;
}

// ---- Rows

const FJsonObject& FStore::Rows(const TCHAR* Name) const
{
	static const FJsonObject None;
	const auto* Items = Obj(*C.Root,TEXT("items"));
	const auto* Found = Items ? Obj(*Items,Name) : nullptr;
	return Found ? *Found : None;
}

const FJsonObject& FStore::DefinitionOf(const FJsonObject& Row) const
{
	static const FJsonObject None;
	const auto* D = Definition(Str(Row,TEXT("item")));
	return D ? *D : None;
}

int64 FStore::Header(const TCHAR* Name) const
{
	const auto* Items = Obj(*C.Root,TEXT("items"));
	return Items ? Int(*Items,Name) : 0;
}

int64 FStore::Time(const FJsonObject& D) const
{
	const FString Clock = Str(D,TEXT("clock"));
	if (Clock.IsEmpty()) return C.Now;
	const auto* Rules = Obj(*C.Root,TEXT("rules"));
	const auto* Calendars = Rules ? Obj(*Rules,TEXT("calendars")) : nullptr;
	const auto* Calendar = Calendars ? Obj(*Calendars,Clock) : nullptr;
	return Calendar ? Int(*Calendar,TEXT("cursor")) : 0;
}

int64 FStore::Advance(const TCHAR* Counter)
{
	auto& State = C.State(TEXT("items"));
	const int64 N = Int(State,Counter) + 1;
	State.SetNumberField(Counter,N);
	return N;
}

FString FStore::Next()
{
	FString Key;
	do Key = FString::Printf(TEXT("stack_%lld"),Advance(TEXT("sequence")));
	while (Stack(Key));
	return Key;
}

// ---- The index of places

static TSharedPtr<FJsonObject> ItemFamily(const FESGContext& C, const TCHAR* Name)
{
	const auto* Items = Obj(*C.Root,TEXT("items"));
	const TSharedPtr<FJsonObject>* Row = nullptr;
	return Items && Items->TryGetObjectField(Name,Row) ? *Row : nullptr;
}

static FEntry Mirror(const FJsonObject& S, const FJsonObject* D)
{
	FEntry E;
	E.Item = Str(S,TEXT("item"));
	E.Inner = Str(S,TEXT("inner"));
	E.Count = Int(S,TEXT("count"));
	E.Expires = Int(S,TEXT("expires"),Never);
	E.Slot = int32(Int(S,TEXT("slot"),INDEX_NONE));
	E.bHeld = S.HasField(TEXT("hold"));
	E.bLocked = Bool(S,TEXT("locked"));
	E.bSpawn = S.HasField(TEXT("spawn"));
	if (!D) return E;
	const bool bTurn = Bool(S,TEXT("turn"));
	E.Width = int32(Int(*D,bTurn ? TEXT("height") : TEXT("width"),1));
	E.Height = int32(Int(*D,bTurn ? TEXT("width") : TEXT("height"),1));
	E.bSlotless = Bool(*D,TEXT("slotless"));
	E.Weight = Scaled(FMath::Clamp(Num(*D,TEXT("weight")),0.,MaxWeight)) * E.Count;
	return E;
}

FBucket& FIndex::Own(const FString& Bag)
{
	auto& Slot = Bags.FindOrAdd(Bag);
	if (!Slot) Slot = MakeShared<FBucket>();
	else if (!Slot.IsUnique()) Slot = MakeShared<FBucket>(*Slot);
	return *Slot;
}

static void Insert(FBucket& Bucket, const FString& Key, FEntry Entry)
{
	Bucket.Weight += Entry.Weight;
	if (!Entry.Inner.IsEmpty()) Bucket.Inners.Add(Entry.Inner);
	Bucket.Stacks.Add(Key,MoveTemp(Entry));
}

static void Drop(FBucket& Bucket, const FString& Key)
{
	FEntry Entry;
	if (!Bucket.Stacks.RemoveAndCopyValue(Key,Entry)) return;
	Bucket.Weight -= Entry.Weight;
	if (!Entry.Inner.IsEmpty()) Bucket.Inners.Remove(Entry.Inner);
}

static TSharedRef<FIndex> Survey(const TSharedPtr<FJsonObject>& Stacks, const TSharedPtr<FJsonObject>& Catalog)
{
	auto I = MakeShared<FIndex>();
	I->Stacks = Stacks;
	I->Catalog = Catalog;
	if (Stacks)
		for (const auto& Pair : Stacks->Values)
			if (const auto* S = World::AsRow(Pair.Value))
				Insert(I->Own(Str(*S,TEXT("container"))),FString(*Pair.Key),Mirror(*S,Catalog ? Obj(*Catalog,Str(*S,TEXT("item"))) : nullptr));
	return I;
}

// The newest indexes by the rows that they describe. A plan starts on the rows that an earlier one left, so
// it finds the index of that plan. Plans and questions run on the game thread only.
static TArray<TSharedRef<FIndex>>& Surveys()
{
	static TArray<TSharedRef<FIndex>> All;
	return All;
}
static void Keep(const TSharedRef<FIndex>& I)
{
	auto& All = Surveys();
	All.RemoveAll([](const TSharedRef<FIndex>& Old) { return !Old->Stacks.IsValid(); });
	if (All.Num() >= 16) All.RemoveAt(0);
	All.Add(I);
}

FIndex& FStore::Index()
{
	const auto Stacks = ItemFamily(C,TEXT("stacks")), Catalog = ItemFamily(C,TEXT("catalog"));
	auto Fits = [&](const FIndex& I) { return I.Stacks.Pin() == Stacks && I.Catalog.Pin() == Catalog; };
	if (Seen && Stacks && Fits(*Seen)) return *Seen;
	if (!IsInGameThread() || !Stacks)
	{
		Seen = Survey(Stacks,Catalog);
		return *Seen;
	}
	for (const auto& I : Surveys())
		if (Fits(*I)) { Seen = I; return *Seen; }
	// The definitions changed below the same stacks. Weights and sizes may be new.
	Surveys().RemoveAll([&](const TSharedRef<FIndex>& Old) { return Old->Stacks.Pin() == Stacks; });
	Seen = Survey(Stacks,Catalog);
	Keep(Seen.ToSharedRef());
	return *Seen;
}

void FStore::Sync(FIndex& I)
{
	if (I.Stale.IsEmpty()) return;
	const auto& Stacks = Rows(TEXT("stacks"));
	for (const auto& Pair : I.Stale)
	{
		if (!Pair.Value.IsEmpty()) Drop(I.Own(Pair.Value),Pair.Key);
		if (const auto* S = Obj(Stacks,Pair.Key)) Insert(I.Own(Str(*S,TEXT("container"))),Pair.Key,Mirror(*S,Definition(Str(*S,TEXT("item")))));
	}
	I.Stale.Reset();
}

const FBucket& FStore::In(const FString& Name)
{
	static const FBucket None;
	auto& I = Index();
	Sync(I);
	const auto* Found = I.Bags.Find(Name);
	return Found ? **Found : None;
}

// The first change of a plan copies the family of the stacks. The index follows to the copy.
FJsonObject& FStore::Stacks()
{
	Index();
	const auto Before = ItemFamily(C,TEXT("stacks"));
	auto& Rows = Family(TEXT("stacks"));
	if (&Rows != Before.Get())
	{
		if (Before) Sync(*Seen);
		auto Copy = MakeShared<FIndex>(*Seen);
		Copy->Stacks = ItemFamily(C,TEXT("stacks"));
		Copy->Catalog = ItemFamily(C,TEXT("catalog"));
		Seen = Copy;
		if (IsInGameThread()) Keep(Copy);
	}
	return Rows;
}

void FStore::Verify()
{
#if !UE_BUILD_SHIPPING
	static const bool bVerify = FParse::Param(FCommandLine::Get(),TEXT("ESGVerifyImages"));
	if (!bVerify) return;
	auto& I = Index();
	Sync(I);
	const auto Fresh = Survey(ItemFamily(C,TEXT("stacks")),ItemFamily(C,TEXT("catalog")));
	auto Differs = [](const FBucket& A, const FBucket& B)
	{
		if (A.Weight != B.Weight || A.Stacks.Num() != B.Stacks.Num() || A.Inners.Num() != B.Inners.Num()) return true;
		for (const auto& Pair : A.Stacks)
		{
			const auto* E = B.Stacks.Find(Pair.Key);
			const auto& Mine = Pair.Value;
			if (!E || E->Item != Mine.Item || E->Inner != Mine.Inner || E->Count != Mine.Count || E->Weight != Mine.Weight || E->Expires != Mine.Expires ||
				E->Slot != Mine.Slot || E->Width != Mine.Width || E->Height != Mine.Height || E->bHeld != Mine.bHeld || E->bLocked != Mine.bLocked ||
				E->bSlotless != Mine.bSlotless || E->bSpawn != Mine.bSpawn) return true;
		}
		return false;
	};
	static const FBucket None;
	for (const auto& Pair : Fresh->Bags)
	{
		const auto* Mine = I.Bags.Find(Pair.Key);
		if (Differs(Mine ? **Mine : None,*Pair.Value)) UE_LOG(LogExtendedSQLGameplay,Error,TEXT("The place index of %s is wrong after %s"),*Pair.Key,*C.Operation);
	}
	for (const auto& Pair : I.Bags)
		if (!Fresh->Bags.Contains(Pair.Key) && Pair.Value->Stacks.Num()) UE_LOG(LogExtendedSQLGameplay,Error,TEXT("The place index keeps stacks of %s after %s"),*Pair.Key,*C.Operation);
#endif
}

void FStore::Remember(const FString& Key)
{
	if (Touched.Contains(Key)) return;
	FBefore B;
	const auto& All = Rows(TEXT("stacks"));
	if (const auto* S = Obj(All,Key))
	{
		B.bExisted = true;
		B.Item = Str(*S,TEXT("item"));
		B.Container = Str(*S,TEXT("container"));
		B.Count = Int(*S,TEXT("count"));
		B.Root = Root(B.Container);
		if (const auto* Top = Bag(B.Root))
		{
			B.Holder = Str(*Top,TEXT("owner"));
			if (!Bool(*Top,TEXT("world"))) B.Owner = B.Holder;
			B.Who = Player(B.Root);
		}
		if (const auto* Links = Obj(*S,TEXT("links")))
			for (const auto& Link : Links->Values) B.Links.Add(Str(*Links,FString(*Link.Key)));
		B.Row = All.TryGetField(Key)->AsObject();
	}
	Touched.Add(Key,MoveTemp(B));
}

FJsonObject& FStore::Edit(const FString& Key)
{
	Remember(Key);
	auto& Row = Ensure(Stacks(),Key);
	if (!Seen->Stale.Contains(Key)) Seen->Stale.Add(Key,Str(Row,TEXT("container")));
	return Row;
}

void FStore::Add(const FString& Key, FRow Row)
{
	Remember(Key);
	Stacks().SetObjectField(Key,Row);
	Seen->Stale.FindOrAdd(Key);
}

void FStore::Remove(const FString& Key)
{
	Remember(Key);
	auto& All = Stacks();
	if (!Seen->Stale.Contains(Key)) Seen->Stale.Add(Key,Str(*Obj(All,Key),TEXT("container")));
	All.RemoveField(Key);
}

void FStore::Rename(const FString& From, const FString& To)
{
	const FRow Row = Clone(*Stack(From));
	Remove(From);
	Add(To,Row);
	for (const auto& Name : Ordered(Rows(TEXT("pins"))))
		if (Str(*Obj(Rows(TEXT("pins")),Name),TEXT("stack")) == From) Ensure(Family(TEXT("pins")),Name).SetStringField(TEXT("stack"),To);
	if (Reviewed.Remove(From)) Reviewed.Add(To);
	for (const auto& Part : Transfers)
		if (auto& T = *Part->AsObject(); Str(T,TEXT("stack")) == From) T.SetStringField(TEXT("stack"),To);
	if (Str(*C.Output,TEXT("stack")) == From) C.Output->SetStringField(TEXT("stack"),To);
}

// ---- Containers

void FStore::Each(const FString& Name, TFunctionRef<void(const FString&, const FEntry&, const FString&)> Visit)
{
	TArray<FString> Open{Name};
	for (int32 I=0; I<Open.Num() && I<=Unbounded; ++I)
	{
		const FString Current = Open[I];
		const auto& Bucket = In(Current);
		for (const auto& Pair : Bucket.Stacks) Visit(Pair.Key,Pair.Value,Current);
		for (const auto& Inner : Bucket.Inners) Open.AddUnique(Inner);
	}
}

// Never allow a missing parent to become a new root.
bool FStore::Path(const FString& Start, TArray<FString>& Result) const
{
	const auto& Bags = Rows(TEXT("containers"));
	const auto& All = Rows(TEXT("stacks"));
	FString Name = Start;
	while (const auto* B = Obj(Bags,Name))
	{
		if (Result.Num() > 8 || Result.Contains(Name)) return false;
		Result.Add(Name);
		if (!B->HasField(TEXT("parent"))) return true;
		const auto* Parent = Obj(All,Str(*B,TEXT("parent")));
		if (!Parent) return false;
		Name = Str(*Parent,TEXT("container"));
	}
	return false;
}

FString FStore::Root(const FString& Name) const
{
	TArray<FString> Chain;
	return Path(Name,Chain) ? Chain.Last() : FString();
}

FString FStore::Owner(const FString& Name) const
{
	const FString Top = Root(Name);
	return Top.IsEmpty() ? Top : Str(*Bag(Top),TEXT("owner"));
}

FString FStore::Player(const FString& Top) const
{
	const auto* B = Bag(Top);
	return !B || Bool(*B,TEXT("world")) || Bool(*B,TEXT("shared")) ? FString() : Str(*B,TEXT("owner"));
}

bool FStore::Within(const FString& Name, const FString& Ancestor) const
{
	TArray<FString> Chain;
	return Path(Name,Chain) && Chain.Contains(Ancestor);
}

bool FStore::Weigh(const FString& Name, TMap<FString,int64>& Cache, int64& Out)
{
	if (const auto* Known = Cache.Find(Name)) { Out = *Known; return true; }
	const auto& Bucket = In(Name);
	const TArray<FString> Inners = Bucket.Inners.Array();
	Out = Bucket.Weight;
	for (const auto& Inner : Inners)
	{
		int64 Part = 0;
		if (!Weigh(Inner,Cache,Part) || Part > Whole - Out) return false;
		Out += Part;
	}
	if (Out > Whole) return false;
	Cache.Add(Name,Out);
	return true;
}

TSharedPtr<FJsonValue> FStore::Rule(const FJsonObject& B, const TCHAR* Name) const
{
	if (auto Own = B.TryGetField(Name)) return Own;
	const auto* Kind = B.HasField(TEXT("kind")) ? Obj(Rows(TEXT("kinds")),Str(B,TEXT("kind"))) : nullptr;
	return Kind ? Kind->TryGetField(Name) : TSharedPtr<FJsonValue>();
}

FRules FStore::Rules(const FJsonObject& B) const
{
	FRules R;
	const auto* Kind = B.HasField(TEXT("kind")) ? Obj(Rows(TEXT("kinds")),Str(B,TEXT("kind"))) : nullptr;
	auto From = [&](const TCHAR* Name) -> const FJsonObject* { return B.HasField(Name) ? &B : Kind && Kind->HasField(Name) ? Kind : nullptr; };
	auto Number = [&](const TCHAR* Name, int64 Default) { const auto* Row = From(Name); return Row ? Int(*Row,Name,Default) : Default; };
	R.bWorld = Bool(B,TEXT("world"));
	R.bShared = Bool(B,TEXT("shared"));
	if (const auto* Row = From(TEXT("slot_names"))) R.Names = &Arr(*Row,TEXT("slot_names"));
	if (const auto* Row = From(TEXT("accepts"))) R.Accepts = &Arr(*Row,TEXT("accepts"));
	R.Places = R.HasNames() ? R.Names->Num() : int32(Number(TEXT("slots"),Unbounded));
	R.Columns = R.HasNames() ? 0 : int32(Number(TEXT("columns"),0));
	R.StackLimit = Number(TEXT("stack_limit"),MaxUnits);
	if (const auto* Row = From(TEXT("max_weight"))) R.Weight = FMath::RoundToInt64(FMath::Min(Num(*Row,TEXT("max_weight")),1.e11) * Grain);
	// Things on the ground stay apart unless the container says otherwise.
	const auto* Joins = From(TEXT("joins"));
	R.bJoins = Joins ? Bool(*Joins,TEXT("joins"),true) : !R.bWorld;
	const auto* Binds = From(TEXT("binds"));
	R.bBinds = Binds && Bool(*Binds,TEXT("binds"));
	const auto* Role = From(TEXT("role"));
	R.Role = Role ? Str(*Role,TEXT("role")) : FString(TEXT("storage"));
	const auto* Deposits = From(TEXT("deposits"));
	R.Deposits = Deposits ? Str(*Deposits,TEXT("deposits")) : FString(TEXT("all"));
	return R;
}

// ---- Rights

int64 FStore::View(const FString& Top) const
{
	const auto* B = Bag(Top);
	return B ? Int(*B,TEXT("view")) : 0;
}

bool FStore::Access(const FString& Name, const FJsonObject& A, bool Reading)
{
	TArray<FString> Chain;
	if (!Path(Name,Chain)) return C.Fail(TEXT("invalid_tree"));
	const FString& Top = Chain.Last();
	const auto& B = *Bag(Top);
	const bool bWorld = Bool(B,TEXT("world")), bShared = Bool(B,TEXT("shared"));
	if (bWorld && !Bool(A,TEXT("verified"))) return C.Fail(TEXT("access_denied"));
	if (A.HasField(TEXT("observed")))
	{
		const auto* Observed = Obj(A,TEXT("observed"));
		if (!Observed || Int(*Observed,Top,-1) != View(Top)) return C.Fail(TEXT("moved_on"));
	}
	if (Reading && !bShared && !bWorld && (C.bResolvedIntent || C.VisibleQuestions) && Str(B,TEXT("owner")) != C.Issuer) return C.Fail(TEXT("access_denied"));
	if (!bShared) return true;
	const auto* Grants = Obj(B,TEXT("access"));
	const auto* Token = Grants ? Obj(*Grants,C.Issuer) : nullptr;
	const auto* Proof = Obj(A,TEXT("access"));
	if (!Token || !Proof || !Bool(A,TEXT("verified")) || Int(*Proof,Top) != Int(*Token,TEXT("generation"))
		|| C.Now >= Int(*Token,TEXT("until"))) return C.Fail(TEXT("access_expired"));
	if (!Reading && Bool(*Token,TEXT("read_only"))) return C.Fail(TEXT("read_only"));
	return true;
}

bool FStore::Held(const FString& Name) const
{
	TArray<FString> Chain;
	if (!Path(Name,Chain)) return true;
	for (const auto& Key : Chain)
		if (const auto* P = Stack(Str(*Bag(Key),TEXT("parent"))); P && P->HasField(TEXT("hold"))) return true;
	return false;
}

bool FStore::Free(const FJsonObject& S, bool Late)
{
	if (S.HasField(TEXT("hold")) || Held(Str(S,TEXT("container"))) || (!Late && Usable(S) <= 0)) return false;
	if (!S.HasField(TEXT("inner"))) return true;
	bool bInside = false;
	Each(Str(S,TEXT("inner")),[&](const FString&, const FEntry& E, const FString&) { bInside |= E.bHeld; });
	return !bInside;
}

bool FStore::Allows(const FJsonObject& S, const FString& Action) const
{
	if (!S.HasField(TEXT("bound")) && !S.HasField(TEXT("confined"))) return true;
	const auto& D = DefinitionOf(S);
	return !D.HasField(TEXT("allows")) || Includes(Arr(D,TEXT("allows")),Action);
}

// Only references marked as equipment grant equipment effects. A definition can explicitly allow a socketed
// item to inherit its parent's role.
bool FStore::InRole(const FString& Key, const FJsonObject& Grant) const
{
	if (!Grant.HasField(TEXT("in"))) return true;
	const auto& Roles = Arr(Grant,TEXT("in"));
	FString Current = Key;
	for (int32 Level=0; Level<=8; ++Level)
	{
		const auto* S = Stack(Current);
		const auto* B = S ? Bag(Str(*S,TEXT("container"))) : nullptr;
		if (!B) return false;
		if (Includes(Roles,Rules(*B).Role)) return true;
		for (const auto& Pair : Rows(TEXT("pins")).Values)
		{
			const auto& Pin = *Pair.Value->AsObject();
			if (Str(Pin,TEXT("stack")) == Current && Includes(Roles,Str(Pin,TEXT("mode"),TEXT("hotbar")))) return true;
		}
		if (!Bool(Grant,TEXT("inherit")) || !B->HasField(TEXT("parent"))) return false;
		Current = Str(*B,TEXT("parent"));
	}
	return false;
}

// ---- Placing

int32 FStore::NamedSlot(const FRules& B, const FString& Name)
{
	if (!Id(Name) || !B.Names) return INDEX_NONE;
	return B.Names->IndexOfByPredicate([&](const auto& N) { return N->Type == EJson::Object && Str(*N->AsObject(),TEXT("name")) == Name; });
}

bool FStore::Accepts(const FList* Tags, const FJsonObject& D)
{
	if (!Tags || Tags->IsEmpty()) return true;
	for (const auto& Tag : Arr(D,TEXT("tags"))) if (Tag->Type == EJson::String && Includes(*Tags,Tag->AsString())) return true;
	return false;
}

bool FStore::Cells(const FRules& B, const FJsonObject& D, int32 Slot, bool Turn, TArray<int32>& Out)
{
	if (Bool(D,TEXT("slotless"))) return !Turn;
	auto Takes = [&](int32 I) { const auto& N = *(*B.Names)[I]->AsObject(); return Accepts(&Arr(N,TEXT("accepts")),D); };
	if (B.HasNames())
	{
		if (Turn || !B.Names->IsValidIndex(Slot) || (*B.Names)[Slot]->Type != EJson::Object || !Takes(Slot)) return false;
		Out.Add(Slot);
		for (const auto& V : Arr(D,TEXT("also_fills")))
		{
			// The place beside it only has to stay empty, so it need not accept the item. A container without such a place
			// has nothing to keep free.
			const int32 Other = V->Type == EJson::String ? NamedSlot(B,V->AsString()) : INDEX_NONE;
			if (Other == Slot) return false;
			if (Other >= 0) Out.AddUnique(Other);
		}
		return true;
	}
	const int32 Cols = B.Columns;
	const int32 W = Cols ? int32(Int(D,Turn ? TEXT("height") : TEXT("width"),1)) : 1;
	const int32 H = Cols ? int32(Int(D,Turn ? TEXT("width") : TEXT("height"),1)) : 1;
	if (Slot < 0 || Slot >= B.Places || (Cols && Slot % Cols + W > Cols) || (Turn && !Bool(D,TEXT("rotate")))) return false;
	for (int32 Y=0; Y<H; ++Y)
		for (int32 X=0; X<W; ++X)
		{
			const int32 Cell = Slot + Y * Cols + X;
			if (Cell >= B.Places) return false;
			Out.Add(Cell);
		}
	return true;
}

static bool BindsItself(const FJsonObject& D) { return Bool(D,TEXT("bind")) || Str(D,TEXT("stays")) == TEXT("owner"); }

bool FStore::BindsIn(const FJsonObject& D, const FString& Container, bool bVault) const
{
	const FString Start = Str(D,TEXT("binds_on"),TEXT("arrival"));
	return bVault || (BindsItself(D) && (Start == TEXT("arrival") || (Start == TEXT("equip") && Rules(*Bag(Container)).Role == TEXT("equipment"))));
}

bool FStore::BindOnArrival(FJsonObject& Piece, const FJsonObject& D, const FString& Destination)
{
	TArray<FString> Chain;
	if (!Path(Destination,Chain)) return C.Fail(TEXT("invalid_tree"));
	const FString& Top = Chain.Last();
	const FString Holder = Str(*Bag(Top),TEXT("owner")), Who = Player(Top);
	if (Piece.HasField(TEXT("bound")) && BindsItself(D) && Piece.HasField(TEXT("container")))
	{
		// Older saves bound such an item to the ground or to a shared chest. It never had a player.
		const FString From = Root(Str(Piece,TEXT("container")));
		if (Bag(From) && Player(From).IsEmpty() && Str(Piece,TEXT("bound")) == Str(*Bag(From),TEXT("owner"))) Piece.RemoveField(TEXT("bound"));
	}
	if (Piece.HasField(TEXT("bound")) && Str(Piece,TEXT("bound")) != Holder) return C.Fail(TEXT("bound"));
	if (Piece.HasField(TEXT("confined")) && Str(Piece,TEXT("confined")) != Top) return C.Fail(TEXT("confined"));
	if (Str(D,TEXT("stays")) == TEXT("container") && !Piece.HasField(TEXT("confined")) && !Bool(*Bag(Top),TEXT("world")) && Rules(*Bag(Top)).Role != TEXT("luggage")) Piece.SetStringField(TEXT("confined"),Top);
	if (Who.IsEmpty() || Piece.HasField(TEXT("bound"))) return true;
	if (BindsIn(D,Destination,Chain.ContainsByPredicate([&](const FString& Name) { return Rules(*Bag(Name)).bBinds; })))
	{
		Piece.SetStringField(TEXT("bound"),Who);
		Changed(Piece);
	}
	return true;
}

void FStore::Record(const FPiece& P, const FString& Key, const FJsonObject& Row, int64 Count)
{
	++TransferCount;
	if (Transfers.Num() >= 256) return;
	auto Part = MakeShared<FJsonObject>();
	if (!P.Source.IsEmpty()) Part->SetStringField(TEXT("source"),P.Source);
	Part->SetStringField(TEXT("stack"),Key);
	Part->SetNumberField(TEXT("count"),Count);
	// A preview shows what each contribution cost.
	if (Row.HasField(TEXT("cost"))) Part->SetField(TEXT("moved_cost"),Row.TryGetField(TEXT("cost")));
	if (Row.HasField(TEXT("spawn"))) Part->SetField(TEXT("spawn"),Row.TryGetField(TEXT("spawn")));
	Transfers.Add(Value(Part));
}

bool FStore::Enter(FPiece& P, const FString& To, bool bLocked)
{
	static const FJsonObject Automatic;
	const auto& Line_ = P.Line ? *P.Line : Automatic;
	auto& Row = *P.Row;
	const auto* B = Bag(To);
	if (!B || Held(To)) return C.Fail(TEXT("not_free"));
	const auto R = Rules(*B);
	const auto& D = DefinitionOf(Row);
	const int64 Limit = Int(D,TEXT("max_stack"),1), Quantity = Int(Row,TEXT("count"));
	// A reduced cap never splits an existing stack just for moving or sorting it. It must fit the destination
	// as one intact piece. New grants and partial moves have no prior identity to carry forward.
	const bool bLegacy = !P.Key.IsEmpty() && Row.HasField(TEXT("container")) && Quantity > Limit;
	P.Cap = FMath::Min(bLegacy ? Quantity : Limit,R.StackLimit);
	if (bLegacy && Quantity > P.Cap) return C.Fail(TEXT("stack_limit"));
	if (!BindOnArrival(Row,D,To)) return false;
	if (Linked(Row) && Quantity > P.Cap) return C.Fail(TEXT("stack_limit"));
	if (R.bWorld)
	{
		const int64 Spawn = Advance(TEXT("spawn_sequence"));
		Row.SetNumberField(TEXT("spawn"),Spawn);
		C.Output->SetNumberField(TEXT("spawn"),Spawn);
	}
	else Row.RemoveField(TEXT("spawn"));
	const bool bNamed = Line_.HasField(TEXT("slot_name"));
	P.bExplicit = bNamed || Line_.HasField(TEXT("slot"));
	const int64 Requested = bNamed ? NamedSlot(R,Str(Line_,TEXT("slot_name"))) : Int(Line_,TEXT("slot"),-1);
	if (bNamed && (Line_.HasField(TEXT("slot")) || Requested < 0)) return C.Fail(TEXT("invalid_slot"));
	if (!OptionalFields(Line_,EJson::Boolean,{TEXT("turn"),TEXT("separate")}) || (!P.bExplicit && Bool(Line_,TEXT("turn")))) return C.Fail(TEXT("bad_move"));
	if (P.bExplicit && (Requested < 0 || Requested >= Unbounded)) return C.Fail(TEXT("no_room"));
	if (Str(Row,TEXT("container")) != To) Row.SetNumberField(TEXT("custody"),Int(Row,TEXT("custody")) + 1);
	Row.SetStringField(TEXT("container"),To);
	Row.RemoveField(TEXT("slot"));
	Row.RemoveField(TEXT("turn"));
	if (P.bExplicit)
	{
		Row.SetNumberField(TEXT("slot"),Requested);
		Row.SetBoolField(TEXT("turn"),Bool(Line_,TEXT("turn")));
	}
	P.bJoins = !bLegacy && !Bool(Line_,TEXT("separate")) && !Linked(Row) && P.Cap > 1 && R.bJoins && !Row.HasField(TEXT("inner")) && !Bool(Row,TEXT("locked"));
	P.bLocked = bLocked;
	return true;
}

/** Cut a part of a row. The row keeps the rest. */
static FRow Divide(const FJsonObject& D, FJsonObject& Row, int64 Units, int64 Skip = 0)
{
	const int64 Total = Int(Row,TEXT("count"));
	auto Part = Clone(Row);
	Part->SetArrayField(TEXT("lots"),Cut(Row,Units,Skip));
	Part->SetNumberField(TEXT("count"),Units);
	Row.SetNumberField(TEXT("count"),Total - Units);
	// The part is a new thing. A journey knows the one that keeps the ID.
	for (const auto* K : {TEXT("record"),TEXT("home")}) Part->RemoveField(K);
	SplitState(D,Row,*Part,Units,Total);
	Refresh(D,Row);
	Refresh(D,*Part);
	return Part;
}

bool FStore::Blend(const FString& Receiver, FJsonObject& Part, int64 Units)
{
	auto& S = Edit(Receiver);
	const int64 Held = Int(S,TEXT("count"));
	if (!MixState(C,DefinitionOf(S),S,Held,Part,Units)) return false;
	auto Lots = Arr(S,TEXT("lots"));
	Lots.Append(Arr(Part,TEXT("lots")));
	S.SetArrayField(TEXT("lots"),Lots);
	S.SetNumberField(TEXT("count"),Held + Units);
	if (S.HasField(TEXT("spawn"))) S.SetNumberField(TEXT("spawn"),Int(Part,TEXT("spawn")));
	Tighten(S);
	Changed(S);
	Touch(S);
	return true;
}

bool FStore::Join(FPiece& P)
{
	int64 Left = Int(*P.Row,TEXT("count"));
	if (!P.bJoins || !Left) return true;
	const FString To = Str(*P.Row,TEXT("container")), Item = Str(*P.Row,TEXT("item"));
	const int64 Requested = P.bExplicit ? Int(*P.Row,TEXT("slot")) : -1;
	const auto& D = DefinitionOf(*P.Row);
	TArray<TPair<int32,FString>> Open;
	for (const auto& Pair : In(To).Stacks)
	{
		const auto& E = Pair.Value;
		if (E.Count >= P.Cap || E.bHeld || (E.bLocked && !P.bLocked) || !E.Inner.IsEmpty() || Spoiled(E) || (P.bExplicit && E.Slot != Requested) || E.Item != Item) continue;
		Open.Emplace(E.Slot,Pair.Key);
	}
	Open.Sort([](const auto& L, const auto& R) { return L.Key != R.Key ? L.Key < R.Key : L.Value.Compare(R.Value,ESearchCase::CaseSensitive) < 0; });
	for (const auto& Receiver : Open)
	{
		const FString& Key = Receiver.Value;
		bool bEligible = true;
		const auto& Known = *Stack(Key);
		if (!Difference(D,Known,*P.Row,TEXT("stack"),bEligible).IsEmpty()) continue;
		const int64 Held = Int(Known,TEXT("count")), Units = FMath::Min(P.Cap - Held,Left);
		// Many separate deadlines or origins would make one row too large. They go into a stack of their own.
		if (Units <= 0 || Arr(Known,TEXT("lots")).Num() + Arr(*P.Row,TEXT("lots")).Num() > MaxSeparateLots || !Mixes(D,Known,*P.Row,Units,Left)) continue;
		const FRow Part = Units == Left ? P.Row : Divide(D,*P.Row,Units);
		Record(P,Key,*Part,Units);
		if (!Blend(Key,*Part,Units)) return false;
		Left -= Units;
		P.Into = Key;
		C.Output->SetStringField(TEXT("stack"),Key);
		if (!Left)
		{
			P.Row->SetNumberField(TEXT("count"),0);
			FollowMerge(P.Key,Key,To);
			break;
		}
	}
	return true;
}

bool FStore::Put(FPiece& P)
{
	const int64 Total = Int(*P.Row,TEXT("count"));
	if (Total > P.Cap * 4096 || (P.bExplicit && Total > P.Cap)) return C.Fail(TEXT("no_room"));
	const auto& D = DefinitionOf(*P.Row);
	for (int64 Left = Total; Left > 0;)
	{
		const FString Key = P.Key.IsEmpty() ? Next() : P.Key;
		P.Key.Reset();
		if (Stack(Key)) return C.Fail(TEXT("duplicate_stack"));
		const int64 Units = FMath::Min(Left,P.Cap);
		const FRow Part = Units == Left ? P.Row : Divide(D,*P.Row,Units);
		// On the ground every stack has a number of its own.
		if (Units < Left && Part->HasField(TEXT("spawn")))
		{
			P.Row->SetNumberField(TEXT("spawn"),Advance(TEXT("spawn_sequence")));
			C.Output->RemoveField(TEXT("spawn"));
		}
		// Automatic places are given in this order. The field leaves the row with its place.
		if (!Part->HasField(TEXT("slot")) && !Part->HasField(TEXT("order"))) Part->SetNumberField(TEXT("order"),++Arrivals);
		Tighten(*Part);
		Touch(*Part);
		Record(P,Key,*Part,Units);
		Add(Key,Part);
		P.Made.Add(Key);
		C.Output->SetStringField(TEXT("stack"),Key);
		Left -= Units;
	}
	return true;
}

void FStore::FollowMerge(const FString& Key, const FString& Receiver, const FString& Destination)
{
	if (Key.IsEmpty()) return;
	const FString Who = Owner(Destination);
	TArray<FString> Moved;
	for (const auto& Pair : Rows(TEXT("pins")).Values)
	{
		const auto& Pin = *Pair.Value->AsObject();
		if (Str(Pin,TEXT("stack")) == Key && Str(Pin,TEXT("owner")) == Who) Moved.Add(FString(*Pair.Key));
	}
	for (const auto& Pin : Moved) Ensure(Family(TEXT("pins")),Pin).SetStringField(TEXT("stack"),Receiver);
	if (Moved.Num()) Review(Receiver);
}

TSharedPtr<FJsonObject> FStore::Lift(const FString& Key, int64 Count, bool bLate, bool bKeep)
{
	const auto& Known = *Stack(Key);
	if (Count == Int(Known,TEXT("count")))
	{
		const FRow Row = Clone(Known);
		Remove(Key);
		if (Arr(*Row,TEXT("lots")).Num() > MaxLots) Tighten(*Row);
		return Row;
	}
	const int64 Skip = bLate ? 0 : Late(Known);
	auto& S = Edit(Key);
	const FRow Part = Divide(DefinitionOf(S),S,Count,Skip);
	for (auto* Side : {&S,&*Part}) if (Arr(*Side,TEXT("lots")).Num() > 1) Tighten(*Side);
	if (bKeep && !SplitLinks(C,*Part)) return nullptr;
	// A lock belongs to the stack that the player locked, not to a part that leaves it on purpose.
	Part->RemoveField(TEXT("locked"));
	Changed(S);
	Touch(S);
	return Part;
}

// A parent leaving a container invalidates outstanding selections and attempts on its contents, even if the
// bag later comes back to its original slot.
void FStore::Leaving(const FString& Key)
{
	const FString Inner = Str(*Stack(Key),TEXT("inner"));
	if (Inner.IsEmpty()) return;
	TArray<FString> Inside;
	Each(Inner,[&](const FString& Child, const FEntry&, const FString&) { Inside.Add(Child); });
	for (const auto& Child : Inside)
	{
		auto& S = Edit(Child);
		S.SetNumberField(TEXT("custody"),Int(S,TEXT("custody")) + 1);
		Touch(S);
	}
}

void FStore::Review(const FString& Key)
{
	if (Reviewed.Contains(Key)) return;
	Reviewed.Add(Key);
	const auto* S = Stack(Key);
	if (!S || !S->HasField(TEXT("inner"))) return;
	Each(Str(*S,TEXT("inner")),[&](const FString& Child, const FEntry&, const FString&) { Reviewed.Add(Child); });
}

void FStore::Reopen(const FString& Name, bool bContents)
{
	Ruled.Add(Name);
	if (!bContents) return;
	Each(Name,[&](const FString& Child, const FEntry&, const FString&) { Reviewed.Add(Child); });
}

bool FStore::Give(const FJsonObject& A, int64 Start, bool Internal, bool Earned)
{
	const auto Item = Str(A,TEXT("item")), Key = Str(A,TEXT("stack")), To = Str(A,TEXT("to"));
	const auto* D = Definition(Item);
	if (!D) return C.Fail(TEXT("not_known"));
	if (!Internal && !Access(To,A)) return false;
	if (!Internal && !Earned && Bool(*D,TEXT("retired"))) return C.Fail(TEXT("retired_item"));
	if (!OptionalIds(A,{TEXT("stack"),TEXT("variant"),TEXT("provenance"),TEXT("bound")}) || !ValidShape(A) || !OptionalFields(A,EJson::Number,{TEXT("quality")}) ||
		!OptionalFields(A,EJson::Object,{TEXT("state"),TEXT("cost_parts")}) || !OptionalFields(A,EJson::Boolean,{TEXT("turn"),TEXT("join_locked")})) return C.Fail(TEXT("bad_grant"));
	// Beyond this a number no longer counts by ones, and two of them could add up to infinity.
	if (FMath::Abs(Num(A,TEXT("quality"))) > double(Whole)) return C.Fail(TEXT("out_of_range"));
	if ((!Key.IsEmpty() && Stack(Key)) || !CountValid(A) || (A.HasField(TEXT("cost")) && (Int(A,TEXT("cost"),-1) < 0 || Int(A,TEXT("cost")) > (Earned ? MaxLotCost : MaxCost) || A.HasField(TEXT("cost_parts")))))
		return C.Fail(TEXT("bad_grant"));
	const int64 Count = Int(A,TEXT("count"),1), Birth = Advance(TEXT("created"));
	auto S = MakeShared<FJsonObject>(), Lot = MakeShared<FJsonObject>();
	S->SetNumberField(TEXT("birth"),Birth);
	S->SetStringField(TEXT("item"),Item);
	for (const auto* K : {TEXT("variant"),TEXT("provenance"),TEXT("bound"),TEXT("cost_shape")})
		if (A.HasField(K)) S->SetField(K,A.TryGetField(K));
	S->SetNumberField(TEXT("count"),Count);
	if (A.HasField(TEXT("quality"))) S->SetNumberField(TEXT("quality"),Num(A,TEXT("quality")));
	if (const auto* Data = Obj(A,TEXT("state"))) S->SetObjectField(TEXT("state"),Clone(*Data));
	if (D->HasField(TEXT("lasts"))) S->SetNumberField(TEXT("expires"),Deadline(*D,D->HasField(TEXT("clock")) ? Time(*D) : Start));
	Lot->SetNumberField(TEXT("units"),Count);
	Lot->SetNumberField(TEXT("end"),Count);
	Lot->SetStringField(TEXT("origin"),C.Request);
	Lot->SetNumberField(TEXT("birth"),Birth);
	if (A.HasField(TEXT("cost"))) Lot->SetNumberField(TEXT("cost"),Int(A,TEXT("cost")));
	if (const auto* Parts = Obj(A,TEXT("cost_parts")))
	{
		int64 Total = 0;
		for (const auto& Part : Parts->Values)
		{
			const int64 Amount = Int(*Parts,FString(*Part.Key),-1);
			if (!Id(FString(*Part.Key)) || Amount < 0 || Amount > (Earned ? MaxLotCost : MaxCost) || Parts->Values.Num() > 64) return C.Fail(TEXT("bad_grant"));
			Total += Amount;
		}
		Lot->SetObjectField(TEXT("parts"),Clone(*Parts));
		Lot->SetNumberField(TEXT("cost"),Total);
	}
	S->SetArrayField(TEXT("lots"),FList{Value(Lot)});
	if (Earned) FitState(C,*D,*S);
	if (!ValidState(C,*D,*S)) return false;
	Refresh(*D,*S);
	FPiece P(S);
	P.Key = Key;
	P.Line = &A;
	if (!Place(P,To,Bool(A,TEXT("join_locked")))) return false;
	if (D->HasField(TEXT("inner"))) for (const FString& Made : P.Made) if (!Furnish(Made)) return false;
	return true;
}

bool FStore::Move(const FJsonObject& A)
{
	static const TSet<FString> Fields = Words(TEXT("do stack from to count slot slot_name turn separate revision birth custody spawn join_locked"));
	if (A.HasField(TEXT("planned_for")) && (Str(A,TEXT("planned_for")) != C.Issuer || !Obj(A,TEXT("observed")))) return C.Fail(TEXT("access_denied"));
	const bool bList = A.HasField(TEXT("moves"));
	const FList Lines = bList ? Arr(A,TEXT("moves")) : FList{Value(Clone(A))};
	if (!OptionalFields(A,EJson::Boolean,{TEXT("ordered")}) || !Lines.Num() || (Lines.Num() > 128 && !bEverything)) return C.Fail(TEXT("bad_move"));
	struct FRequest { const FJsonObject* L = nullptr; FString Key, From, To; int64 Count = 0; };
	TArray<FRequest> Requests;
	TMap<FString,int64> Asked;
	TSet<FString> Affected;
	for (int32 I=0; I<Lines.Num(); ++I)
	{
		Line = I;
		if (Lines[I]->Type != EJson::Object) return C.Fail(TEXT("bad_move"));
		const auto& L = *Lines[I]->AsObject();
		if (bList && !Known(C,L,Fields)) return false;
		FRequest R{&L,Str(L,TEXT("stack")),Str(L,TEXT("from")),Str(L,TEXT("to")),0};
		const auto* S = Stack(R.Key);
		if (!S || Str(*S,TEXT("container")) != R.From || (L.HasField(TEXT("revision")) && Int(*S,TEXT("revision")) != Int(L,TEXT("revision"),-1))) return C.Fail(TEXT("moved_on"));
		// The same stack may go to several places. Without a count a line takes everything that is left of it.
		int64& Sum = Asked.FindOrAdd(R.Key);
		const int64 Total = Int(*S,TEXT("count")), Left = (bEverything ? Total : Usable(*S)) - Sum;
		R.Count = Int(L,TEXT("count"),Left);
		if (!Free(*S,bEverything) || !CountValid(L) || R.Count < 1 || R.Count > Left) return C.Fail(TEXT("not_free"));
		Sum += R.Count;
		if (S->HasField(TEXT("spawn")) != L.HasField(TEXT("spawn")) || Int(L,TEXT("spawn")) != Int(*S,TEXT("spawn"))) return C.Fail(TEXT("stale_spawn"));
		if ((L.HasField(TEXT("birth")) && Int(L,TEXT("birth")) != Int(*S,TEXT("birth"))) ||
			(L.HasField(TEXT("custody")) && Int(L,TEXT("custody"),-1) != Int(*S,TEXT("custody")))) return C.Fail(TEXT("moved_on"));
		const auto* Target = Bag(R.To);
		if ((S->HasField(TEXT("spawn")) || (Target && Bool(*Target,TEXT("world")))) && R.Count != Total) return C.Fail(TEXT("whole_only"));
		TArray<FString> Before, After;
		if (!Access(R.From,A) || !Access(R.To,A)) return false;
		if (!Path(R.From,Before) || !Path(R.To,After)) return C.Fail(TEXT("invalid_tree"));
		for (const auto& Name : Before) Affected.Add(Name);
		for (const auto& Name : After) Affected.Add(Name);
		const FString From = Str(*Bag(Before.Last()),TEXT("owner")), To = Str(*Bag(After.Last()),TEXT("owner")), Item = Str(*S,TEXT("item"));
		const bool bFromGround = Bool(*Bag(Before.Last()),TEXT("world")), bToGround = Bool(*Bag(After.Last()),TEXT("world"));
		if (Before.Last() != After.Last() && !Allows(*S,bToGround ? TEXT("drop") : From != To ? TEXT("trade") : TEXT("move"))) return C.Fail(TEXT("not_allowed"));
		for (const auto& Name : After)
		{
			if (Before.Contains(Name)) break;
			const FString Rights = Rules(*Bag(Name)).Deposits;
			if (Rights == TEXT("none") || (Rights == TEXT("owner") && To != C.Issuer)) return C.Fail(TEXT("no_deposits"));
		}
		if (From != To || bFromGround || bToGround)
		{
			const bool bFromChest = Bool(*Bag(Before.Last()),TEXT("shared")), bToChest = Bool(*Bag(After.Last()),TEXT("shared"));
			const TCHAR* const Lost = bToGround ? TEXT("drop") : bToChest ? TEXT("deposit") : TEXT("trade");
			const TCHAR* const Gained = bFromGround ? TEXT("pickup") : bFromChest ? TEXT("withdraw") : TEXT("trade");
			for (const FString& Name : {Item,FString()})
			{
				Causes.Add(From + TEXT("/") + Name,Lost);
				Causes.Add(To + TEXT("/") + Name,Gained);
			}
		}
		Requests.Add(MoveTemp(R));
	}
	TArray<FPiece> Pieces;
	TMap<FString,TArray<int32>> Spread;
	TSet<FString> Left;
	for (int32 I=0; I<Requests.Num(); ++I)
	{
		Line = I;
		const auto& R = Requests[I];
		const auto& S = *Stack(R.Key);
		if (Affected.Contains(Str(S,TEXT("inner")))) return C.Fail(TEXT("moving_interior"));
		const bool bWhole = R.Count == Int(S,TEXT("count")), bOnly = Asked[R.Key] == R.Count;
		if (R.From != R.To) Leaving(R.Key);
		const auto Part = Lift(R.Key,R.Count,bEverything);
		if (!Part) return false;
		auto& P = Pieces.Emplace_GetRef(Part.ToSharedRef());
		P.Source = R.Key;
		P.Line = R.L;
		P.Number = I;
		if (bWhole && bOnly) P.Key = R.Key;
		else if (!bOnly) Spread.FindOrAdd(R.Key).Add(I);
		if (bWhole) Left.Add(R.Key);
	}
	const bool bOrdered = Bool(A,TEXT("ordered"));
	auto Anchored = [](const FPiece& P) { return P.Line->HasField(TEXT("slot")) || P.Line->HasField(TEXT("slot_name")); };
	auto Locked = [&](const FPiece& P) { return Bool(A,TEXT("join_locked")) || Bool(*P.Line,TEXT("join_locked")); };
	TArray<FPiece*> Loose;
	for (auto& P : Pieces)
	{
		Line = P.Number;
		if (!Anchored(P)) Loose.Add(&P);
		else if (!Place(P,Requests[P.Number].To,Locked(P))) return false;
	}
	for (auto* P : Loose)
	{
		Line = P->Number;
		if (!Enter(*P,Requests[P->Number].To,Locked(*P))) return false;
	}
	// Fill what lies there from the last line to the first. The rest finds its places in the order of the request.
	if (!bOrdered)
		for (int32 I=Loose.Num()-1; I>=0; --I)
		{
			Line = Loose[I]->Number;
			if (!Join(*Loose[I])) return false;
		}
	for (auto* P : Loose)
	{
		Line = P->Number;
		if (!Join(*P) || !Put(*P)) return false;
	}
	// A stack that went to several places lives on in its first part, in the order of the request.
	for (const auto& Pair : Spread)
	{
		if (!Left.Contains(Pair.Key)) continue;
		const FPiece* Heir = nullptr;
		for (const int32 I : Pair.Value) if (Pieces[I].Made.Num()) { Heir = &Pieces[I]; break; }
		if (Heir) Rename(Heir->Made[0],Pair.Key);
		else FollowMerge(Pair.Key,Pieces[Pair.Value[0]].Into,Requests[Pair.Value[0]].To);
	}
	return true;
}

// ---- Payment

bool FStore::RootsFor(const FJsonObject& A, TArray<FString>& Roots)
{
	static const TSet<FString> Questions = Words(TEXT("item_count item_weight item_tagged item_quote item_job_quote item_export_check"));
	if (int32(A.HasField(TEXT("roots"))) + A.HasField(TEXT("from")) + A.HasField(TEXT("roles")) > 1) return C.Fail(TEXT("bad_roots"));
	if (A.HasField(TEXT("roots")))
	{
		if (Arr(A,TEXT("roots")).IsEmpty() || Arr(A,TEXT("roots")).Num() > 32) return C.Fail(TEXT("bad_roots"));
		for (const auto& V : Arr(A,TEXT("roots")))
		{
			if (V->Type != EJson::String || !Id(V->AsString())) return C.Fail(TEXT("bad_roots"));
			Roots.AddUnique(V->AsString());
		}
	}
	else if (A.HasField(TEXT("roles")))
	{
		// Every container of one owner with one of these roles, in the order of the roles.
		const FString Who = Str(A,TEXT("owner"),C.Issuer);
		if (Arr(A,TEXT("roles")).IsEmpty() || !IdList(A,TEXT("roles"))) return C.Fail(TEXT("bad_roots"));
		const auto& Bags = Rows(TEXT("containers"));
		for (const auto& Role : Arr(A,TEXT("roles")))
			for (const auto& Name : Ordered(Bags))
			{
				const auto& B = *Obj(Bags,Name);
				if (Str(B,TEXT("owner")) == Who && !Bool(B,TEXT("world")) && !Bool(B,TEXT("shared")) && Rules(B).Role == Role->AsString()) Roots.AddUnique(Name);
			}
		if (Roots.IsEmpty() || Roots.Num() > 32) return C.Fail(TEXT("bad_roots"));
	}
	else if (!A.HasField(TEXT("from")) && A.HasField(TEXT("owner")))
	{
		// Everything that the player has. What is worn comes last.
		Roots = PlacesOf(Str(A,TEXT("owner")),FJsonObject());
		const auto& Bags = Rows(TEXT("containers"));
		for (const auto& Name : Ordered(Bags))
			if (const auto& B = *Obj(Bags,Name); Str(B,TEXT("owner")) == Str(A,TEXT("owner")) && !Bool(B,TEXT("world")) && !Bool(B,TEXT("shared"))) Roots.AddUnique(Name);
		if (Roots.Num() > 32) return C.Fail(TEXT("bad_roots"));
	}
	else Roots.Add(Str(A,TEXT("from")));
	for (const auto& Name : Roots)
	{
		if (!Access(Name,A,Questions.Contains(C.Operation))) return false;
		if (Owner(Name) != Owner(Roots[0])) return C.Fail(TEXT("mixed_owners"));
	}
	return true;
}

TArray<FString> FStore::PlacesOf(const FString& Who, const FJsonObject& A) const
{
	TArray<FString> Out;
	const auto& Bags = Rows(TEXT("containers"));
	const auto& Wanted = Arr(A,TEXT("roles"));
	for (int32 I=0; I<FMath::Max(1,Wanted.Num()); ++I)
		for (const auto& Name : Ordered(Bags))
		{
			const auto& B = *Obj(Bags,Name);
			if (Str(B,TEXT("owner")) != Who || Bool(B,TEXT("world")) || Bool(B,TEXT("shared"))) continue;
			const FString Role = Rules(B).Role;
			if (Wanted.Num() ? Role == Wanted[I]->AsString() : Role != TEXT("equipment") && Role != TEXT("socket") && Role != TEXT("sockets")) Out.AddUnique(Name);
		}
	return Out;
}

bool FStore::Furnish(const FString& Key)
{
	const FString Kind = Str(DefinitionOf(*Stack(Key)),TEXT("inner"));
	// More of them than now fit on a stack wait until they are divided.
	if (Kind.IsEmpty() || Stack(Key)->HasField(TEXT("inner")) || Int(*Stack(Key),TEXT("count")) != 1) return true;
	if (!Obj(Rows(TEXT("kinds")),Kind)) return C.Fail(TEXT("unknown_container_kind"));
	const int64 Number = Advance(TEXT("container_sequence"));
	const FString Name = TEXT("inner_") + LexToString(Number);
	if (Bag(Name)) return C.Fail(TEXT("invalid_container"));
	auto& B = EditBag(Name);
	B.SetNumberField(TEXT("birth"),Number);
	B.SetStringField(TEXT("parent"),Key);
	B.SetStringField(TEXT("kind"),Kind);
	auto& Row = Edit(Key);
	Row.SetStringField(TEXT("inner"),Name);
	Touch(Row);
	return true;
}
bool FStore::Carries(const FEntry& E)
{
	if (E.Inner.IsEmpty()) return false;
	const auto* D = Definition(E.Item);
	return !D || !D->HasField(TEXT("inner")) || In(E.Inner).Stacks.Num() > 0;
}

static bool InRange(const TSharedPtr<FJsonValue>& Have, const TSharedPtr<FJsonValue>& Want)
{
	if (!Have) return false;
	if (Want->Type != EJson::Object) return Same(*Have,*Want);
	const auto& Range = *Want->AsObject();
	return Have->Type == EJson::Number && Have->AsNumber() >= Num(Range,TEXT("at_least"),-MAX_dbl) && Have->AsNumber() <= Num(Range,TEXT("at_most"),MAX_dbl);
}

bool FStore::Matches(const FJsonObject& P, const FString& Key, const FJsonObject& S)
{
	if (P.HasField(TEXT("stack")) && Str(P,TEXT("stack")) != Key) return false;
	for (const auto* K : {TEXT("item"),TEXT("variant"),TEXT("provenance"),TEXT("bound"),TEXT("state"),TEXT("revision"),TEXT("custody"),TEXT("birth"),TEXT("cost_shape"),TEXT("container"),TEXT("spawn")})
		if (P.HasField(K) && !SameField(P,S,K)) return false;
	if (const auto Quality = P.TryGetField(TEXT("quality")); Quality && !InRange(S.TryGetField(TEXT("quality")),Quality)) return false;
	if (P.HasField(TEXT("unbound")) && Bool(P,TEXT("unbound")) == S.HasField(TEXT("bound"))) return false;
	if (P.HasField(TEXT("owner")) && Str(P,TEXT("owner")) != Owner(Str(S,TEXT("container")))) return false;
	if (P.HasField(TEXT("within")) && !Within(Str(S,TEXT("container")),Str(P,TEXT("within")))) return false;
	if (P.HasField(TEXT("outside")) && Within(Str(S,TEXT("container")),Str(P,TEXT("outside")))) return false;
	if (P.HasField(TEXT("any")) && !Includes(Arr(P,TEXT("any")),Str(S,TEXT("item")))) return false;
	if (P.HasField(TEXT("tag")) && !Includes(Arr(DefinitionOf(S),TEXT("tags")),Str(P,TEXT("tag")))) return false;
	if (const auto* Traits = Obj(P,TEXT("traits")))
	{
		const auto* Payload = Obj(S,TEXT("state"));
		if (!Payload) return false;
		for (const auto& T : Traits->Values)
			if (!InRange(Payload->TryGetField(T.Key),T.Value)) return false;
	}
	if (P.HasField(TEXT("like")))
	{
		const auto* Sample = Stack(Str(P,TEXT("like")));
		bool bEligible = false;
		if (!Sample || !Difference(DefinitionOf(*Sample),*Sample,S,Str(P,TEXT("policy"),TEXT("restock")),bEligible).IsEmpty() || !bEligible) return false;
	}
	return true;
}

// One assignment for quotes, payment and reservations. Copies are offered in the order of preference and one
// is kept whenever it lets the price grow, if need be by passing earlier copies on to other lines. So the
// preferred copies pay, whatever the order of the lines, and an exact line always gets its stack.
bool FStore::Allocate(const FJsonObject& A, TArray<FPayment>& Payments, FList* Shortage)
{
	FList Price = Arr(A,TEXT("price"));
	if (!A.HasField(TEXT("price"))) Price.Add(Value(Clone(A)));
	else
		// Beside a list of lines these words would do nothing.
		for (const auto* K : {TEXT("item"),TEXT("any"),TEXT("tag"),TEXT("like"),TEXT("count"),TEXT("quality"),TEXT("traits"),TEXT("variant"),TEXT("provenance")})
			if (A.HasField(K)) { C.Where = K; return C.Fail(TEXT("bad_price")); }
	TArray<FString> Roots;
	if (!RootsFor(A,Roots)) return false;
	if (Price.IsEmpty() || Price.Num() > 64) return C.Fail(TEXT("price_limit"));
	TArray<int64> Need;
	int64 Missing = 0;
	for (int32 I=0; I<Price.Num(); ++I)
	{
		Line = I;
		if (Price[I]->Type != EJson::Object || !CountValid(*Price[I]->AsObject()) || !Selector(C,*Price[I]->AsObject(),true,A.HasField(TEXT("price"))))
		{
			if (A.HasField(TEXT("price"))) C.Where = FString::Printf(TEXT("price[%d]"),I);
			return C.Fail(TEXT("bad_price"));
		}
		Need.Add(Int(*Price[I]->AsObject(),TEXT("count"),1));
		Missing += Need.Last();
	}
	const FString Action = Str(A,TEXT("purpose"),C.Operation == TEXT("item_hold") ? TEXT("hold") : C.Operation == TEXT("item_use") ? TEXT("use") : TEXT("pay"));
	const bool bSpareLocked = Str(A,TEXT("locked")) == TEXT("never");
	struct FOffer { FString Key; int64 Units = 0, Expires = Never; uint64 Lines = 0; int32 Root = 0, Slot = 0; bool bLocked = false; };
	TArray<FOffer> Offers;
	// Most stacks fail on the item alone. Decide that once per item.
	TMap<FString,uint64> ByItem;
	auto Possible = [&](const FString& Item)
	{
		if (const auto* Known = ByItem.Find(Item)) return *Known;
		uint64 Mask = 0;
		const auto* D = Definition(Item);
		for (int32 I=0; I<Price.Num(); ++I)
		{
			const auto& P = *Price[I]->AsObject();
			if ((!P.HasField(TEXT("item")) || Str(P,TEXT("item")) == Item) && (!P.HasField(TEXT("any")) || Includes(Arr(P,TEXT("any")),Item)) &&
				(!P.HasField(TEXT("tag")) || (D && Includes(Arr(*D,TEXT("tags")),Str(P,TEXT("tag")))))) Mask |= 1ull << I;
		}
		return ByItem.Add(Item,Mask);
	};
	TSet<FString> Counted;
	for (int32 R=0; R<Roots.Num(); ++R)
		Each(Roots[R],[&](const FString& Key, const FEntry& E, const FString&)
		{
			const uint64 Mask = Possible(E.Item);
			if (!Mask || E.bHeld || Carries(E) || Counted.Contains(Key) || Spared.Contains(Key)) return;
			Counted.Add(Key);
			const auto& S = *Stack(Key);
			FOffer O{Key,Usable(S),E.Expires,0,R,E.Slot,E.bLocked};
			for (int32 I=0; I<Price.Num(); ++I)
			{
				const auto& P = *Price[I]->AsObject();
				const bool bNamed = P.HasField(TEXT("stack"));
				if (!(Mask & 1ull << I) || (bNamed && Str(P,TEXT("stack")) != Key) || (E.bSpawn && (!bNamed || !P.HasField(TEXT("spawn")))) ||
					(E.bLocked && bSpareLocked && !bNamed)) continue;
				if (Matches(P,Key,S)) O.Lines |= 1ull << I;
			}
			if (O.Lines && O.Units > 0 && !Held(Str(S,TEXT("container"))) && Allows(S,Action)) Offers.Add(MoveTemp(O));
		});
	Offers.Sort([](const FOffer& L, const FOffer& R)
	{
		if (L.bLocked != R.bLocked) return R.bLocked;
		if (L.Expires != R.Expires) return L.Expires < R.Expires;
		if (L.Root != R.Root) return L.Root < R.Root;
		if (L.Slot != R.Slot) return L.Slot < R.Slot;
		return L.Key.Compare(R.Key,ESearchCase::CaseSensitive) < 0;
	});
	TArray<TMap<int32,int64>> Given;
	Given.SetNum(Price.Num());
	for (int32 J=0; J<Offers.Num() && Missing > 0; ++J)
	{
		int64 Left = Offers[J].Units;
		while (Left > 0 && Missing > 0)
		{
			// Look for a line that still needs units, over lines that can pass one of their copies on.
			TArray<int32,TInlineAllocator<64>> Queue, From, Through;
			From.Init(INDEX_NONE,Price.Num());
			Through.Init(INDEX_NONE,Price.Num());
			uint64 Visited = Offers[J].Lines;
			for (int32 I=0; I<Price.Num(); ++I) if (Visited & 1ull << I) Queue.Add(I);
			int32 End = INDEX_NONE;
			for (int32 Q=0; Q<Queue.Num() && End < 0; ++Q)
			{
				const int32 At = Queue[Q];
				if (Need[At] > 0) { End = At; break; }
				TArray<int32> Copies;
				Given[At].GetKeys(Copies);
				Copies.Sort();
				for (const int32 K : Copies)
				{
					const uint64 Fresh = Offers[K].Lines & ~Visited;
					if (!Fresh) continue;
					Visited |= Fresh;
					for (int32 I=0; I<Price.Num(); ++I) if (Fresh & 1ull << I) { Queue.Add(I); From[I] = At; Through[I] = K; }
				}
			}
			if (End < 0) break;
			int64 Units = FMath::Min(Left,Need[End]);
			for (int32 I=End; From[I]>=0; I=From[I]) Units = FMath::Min(Units,Given[From[I]][Through[I]]);
			Need[End] -= Units;
			int32 First = End;
			for (; From[First]>=0; First=From[First])
			{
				auto& Passed = Given[From[First]].FindChecked(Through[First]);
				Passed -= Units;
				if (!Passed) Given[From[First]].Remove(Through[First]);
				Given[First].FindOrAdd(Through[First]) += Units;
			}
			Given[First].FindOrAdd(J) += Units;
			Left -= Units;
			Missing -= Units;
		}
	}
	if (Missing > 0)
	{
		for (int32 I=0; I<Need.Num(); ++I)
		{
			if (!Need[I]) continue;
			if (!Shortage)
			{
				Line = I;
				if (A.HasField(TEXT("price"))) C.Where = FString::Printf(TEXT("price[%d]"),I);
				break;
			}
			auto Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("line"),I);
			Row->SetNumberField(TEXT("need"),Int(*Price[I]->AsObject(),TEXT("count"),1));
			Row->SetNumberField(TEXT("missing"),Need[I]);
			for (const auto* K : {TEXT("item"),TEXT("tag")}) if (Price[I]->AsObject()->HasField(K)) Row->SetField(K,Price[I]->AsObject()->TryGetField(K));
			Shortage->Add(Value(Row));
		}
		return Shortage || C.Fail(TEXT("missing"));
	}
	for (int32 J=0; J<Offers.Num(); ++J)
	{
		FPayment Pay;
		for (int32 I=0; I<Given.Num(); ++I)
			if (const auto* Units = Given[I].Find(J)) { Pay.Count += *Units; Pay.Lines.Add(I,*Units); }
		if (!Pay.Count) continue;
		Pay.Stack = Offers[J].Key;
		Payments.Add(MoveTemp(Pay));
	}
	if (!A.HasField(TEXT("selection"))) return true;
	const auto& Expected = Arr(A,TEXT("selection"));
	const auto Chosen = Selection(Payments);
	if (Expected.Num() != Chosen.Num()) return C.Fail(TEXT("stale_selection"));
	for (int32 I=0; I<Chosen.Num(); ++I)
		if (Expected[I]->Type != EJson::Object || !Same(*Expected[I],*Chosen[I])) return C.Fail(TEXT("stale_selection"));
	return true;
}

// A row records the observed physical incarnation, never just a definition and amount.
FList FStore::Selection(const TArray<FPayment>& Payments) const
{
	FList Rows;
	for (const auto& Pay : Payments)
	{
		const auto& S = *Stack(Pay.Stack);
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("stack"),Pay.Stack);
		Row->SetNumberField(TEXT("count"),Pay.Count);
		for (const auto* K : {TEXT("birth"),TEXT("revision"),TEXT("custody"),TEXT("item"),TEXT("container"),TEXT("spawn")})
			if (S.HasField(K)) Row->SetField(K,S.TryGetField(K));
		Rows.Add(Value(Row));
	}
	return Rows;
}

/** The empty container that came with a stack leaves the world together with it. */
bool FStore::Spend(const FString& Key, int64 Count, bool bLate)
{
	const auto Part = Lift(Key,Count,bLate,false);
	if (!Part) return false;
	if (const FString Inner = Str(*Part,TEXT("inner")); !Inner.IsEmpty() && !Stack(Key) && Bag(Inner)) Family(TEXT("containers")).RemoveField(Inner);
	return true;
}

bool FStore::Take(const FJsonObject& A, FList* Escrow)
{
	TArray<FPayment> Payments;
	if (!Allocate(A,Payments)) return false;
	const auto Chosen = Selection(Payments);
	for (const auto& Pay : Payments)
	{
		if (!Escrow) { Spend(Pay.Stack,Pay.Count); continue; }
		const auto& S = *Stack(Pay.Stack);
		if (Linked(S) || Owner(Str(S,TEXT("container"))) != C.Issuer || S.HasField(TEXT("spawn")) || S.HasField(TEXT("inner"))) return C.Fail(TEXT("invalid_fee"));
		const bool bWhole = Pay.Count == Int(S,TEXT("count"));
		const auto Piece = Lift(Pay.Stack,Pay.Count);
		if (!Piece) return false;
		auto Row = MakeShared<FJsonObject>();
		Row->SetObjectField(TEXT("piece"),Piece.ToSharedRef());
		if (bWhole) Row->SetStringField(TEXT("stack"),Pay.Stack);
		Escrow->Add(Value(Row));
	}
	C.Output->SetArrayField(TEXT("selection"),Chosen);
	return true;
}
}
