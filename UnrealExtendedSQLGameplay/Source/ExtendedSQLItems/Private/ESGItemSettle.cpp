// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemStore.h"
#include "ESGPlan.h"
#include "Hash/CityHash.h"

// The end of every operation: places, weights, bindings and limits of the containers that it touched, then
// attachments, worn effects, view revisions and events. Nothing here looks at an untouched container.
namespace ESGItems
{
// ---- Attached payloads. Their references live in the rows, the bytes in the SQL attachment store. The same
// fence of the scope guards both.

FString NewPayload(FESGContext& C)
{
	auto& State = C.State(TEXT("items"));
	const int64 Next = Int(State,TEXT("payload_sequence")) + 1;
	State.SetNumberField(TEXT("payload_sequence"),Next);
	return TEXT("esg_item|") + C.Scope + TEXT("|") + LexToString(Next);
}

bool SplitLinks(FESGContext& C, FJsonObject& Part)
{
	if (!Linked(Part)) return true;
	auto& Payloads = Ensure(C.State(TEXT("items")),TEXT("payloads"));
	auto& Links = Ensure(Part,TEXT("links"));
	for (const auto& Slot : Ordered(Links))
	{
		const auto Original = Str(Links,Slot);
		const auto* Data = Obj(Payloads,Original);
		if (!Data || Str(*Data,TEXT("split")) == TEXT("refuse")) return C.Fail(TEXT("linked_item"));
		if (Str(*Data,TEXT("split")) == TEXT("share")) continue;
		if (!C.ExtraWrites) return C.Fail(TEXT("requires_sql"));
		const auto Key = NewPayload(C);
		auto& Index = C.ExtraWrites->Statements.AddDefaulted_GetRef();
		Index.Sql = TEXT("INSERT INTO main.sql_attachment_index(attachment_key,revision,stamp,byte_count) ")
			TEXT("SELECT :key,1,:stamp,byte_count FROM main.sql_attachment_index WHERE attachment_key=:prior AND revision=:base");
		Index.Parameters.Add(TEXT("key"),FESQLValue::Text(Key));
		Index.Parameters.Add(TEXT("prior"),FESQLValue::Text(Original));
		Index.Parameters.Add(TEXT("base"),FESQLValue::Integer(Int(*Data,TEXT("base"))));
		Index.Parameters.Add(TEXT("stamp"),FESQLValue::Text(FGuid::NewGuid().ToString()));
		Index.ExpectedChanges = 1;
		Index.RefusalReason = TEXT("stale_attachment");
		auto& Copy = C.ExtraWrites->Statements.AddDefaulted_GetRef();
		Copy.Sql = TEXT("INSERT INTO main.sql_attachment_data(attachment_key,payload) ")
			TEXT("SELECT :key,payload FROM main.sql_attachment_data WHERE attachment_key=:prior");
		Copy.Parameters.Add(TEXT("key"),FESQLValue::Text(Key));
		Copy.Parameters.Add(TEXT("prior"),FESQLValue::Text(Original));
		Copy.ExpectedChanges = 1;
		Copy.RefusalReason = TEXT("stale_attachment");
		auto New = Clone(*Data);
		New->SetNumberField(TEXT("base"),1);
		New->RemoveField(TEXT("references"));
		Payloads.SetObjectField(Key,New);
		Links.SetStringField(Slot,Key);
	}
	return true;
}

// Every stack that this operation touched may have brought or taken a reference.
bool FStore::CountLinks()
{
	TMap<FString,int32> Delta;
	for (const auto& Pair : Touched)
	{
		for (const auto& Key : Pair.Value.Links) --Delta.FindOrAdd(Key);
		const auto* S = Stack(Pair.Key);
		if (const auto* Links = S ? Obj(*S,TEXT("links")) : nullptr)
			for (const auto& Link : Links->Values) ++Delta.FindOrAdd(Str(*Links,FString(*Link.Key)));
	}
	for (const auto& Pair : Delta)
	{
		if (!Obj(Rows(TEXT("payloads")),Pair.Key))
		{
			if (Pair.Value >= 0) return C.Fail(TEXT("missing_attachment"));
			continue;
		}
		if (!Pair.Value) continue;
		auto& P = Ensure(Family(TEXT("payloads")),Pair.Key);
		const int64 References = Int(P,TEXT("references")) + Pair.Value;
		P.SetNumberField(TEXT("references"),References);
		if (References) P.RemoveField(TEXT("retire_at"));
		else P.SetNumberField(TEXT("retire_at"),C.Now + Int(P,TEXT("retention")));
	}
	return true;
}

// ---- Places

bool FStore::Arrange(const FRules& B, const TArray<FString>& Loose, TBitArray<>& Taken, TArray<int32>& Slots, TBitArray<>& Turns)
{
	const int32 End = B.Places;
	TArray<const FJsonObject*> Items;
	bool bSimple = !B.HasNames();
	for (const auto& Key : Loose)
	{
		Items.Add(&DefinitionOf(*Stack(Key)));
		if (B.Columns && (Int(*Items.Last(),TEXT("width"),1) != 1 || Int(*Items.Last(),TEXT("height"),1) != 1)) bSimple = false;
	}
	Turns.Init(false,Loose.Num());
	Slots.Init(INDEX_NONE,Loose.Num());
	if (bSimple)
	{
		int32 Next = 0;
		for (int32& Slot : Slots)
		{
			while (Next < End && Taken[Next]) ++Next;
			if (Next >= End) return C.Fail(TEXT("no_room"));
			Slot = Next++;
		}
	}
	else
	{
		// Named places in their authored order, or the cells of a grid row by row, unturned first. A small list
		// may go back and try again. A long one takes the first place that fits.
		const bool bPatient = Loose.Num() <= 128;
		const int32 Most = bPatient ? 8192 : 1000000;
		int32 Trials = 0;
		auto Try = [&](int32 I, int32 Slot, bool bTurn, TArray<int32>& Used)
		{
			Used.Reset();
			return Cells(B,*Items[I],Slot,bTurn,Used) && !Used.ContainsByPredicate([&](int32 Cell) { return Taken[Cell]; });
		};
		TFunction<bool(int32)> Fit = [&](int32 I)
		{
			if (I == Loose.Num()) return true;
			for (int32 Slot=0; Slot<End; ++Slot)
			{
				if (Taken[Slot]) continue;
				for (int32 Turn=0; Turn<=int32(Bool(*Items[I],TEXT("rotate"))); ++Turn)
				{
					if (++Trials > Most) return false;
					TArray<int32> Used;
					if (!Try(I,Slot,Turn != 0,Used)) continue;
					for (int32 Cell : Used) Taken[Cell] = true;
					Slots[I] = Slot;
					Turns[I] = Turn != 0;
					if (!bPatient || Fit(I + 1)) return true;
					for (int32 Cell : Used) Taken[Cell] = false;
				}
			}
			return false;
		};
		bool bPlaced = true;
		if (bPatient) bPlaced = Fit(0);
		else for (int32 I=0; I<Loose.Num() && bPlaced; ++I) bPlaced = Fit(I);
		if (!bPlaced) return C.Fail(!bPatient || Trials > Most ? TEXT("search_limit") : TEXT("no_room"));
	}
	return true;
}

bool FStore::Layout(const FString& Name, bool bAll)
{
	const FRules B = Rules(*Bag(Name));
	TArray<FString> Mine, Loose, Spare;
	for (const auto& Pair : In(Name).Stacks)
	{
		if (bAll || Touched.Contains(Pair.Key)) Mine.Add(Pair.Key);
		if (!Pair.Value.bSlotless && Pair.Value.Slot < 0) Loose.Add(Pair.Key);
	}
	Mine.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	TSet<FString> Checked;
	for (const auto& Key : Mine)
	{
		const auto& S = *Stack(Key);
		const auto& D = DefinitionOf(S);
		if (!Accepts(B.Accepts,D)) return C.Fail(TEXT("not_accepted"));
		if (Int(S,TEXT("count")) > B.StackLimit) return C.Fail(TEXT("stack_limit"));
		if (Bool(D,TEXT("slotless")))
		{
			if (S.HasField(TEXT("slot"))) return C.Fail(TEXT("no_room"));
			if (S.HasField(TEXT("order"))) Spare.Add(Key);
		}
		else Checked.Add(Key);
	}
	TBitArray<> Taken(false,B.Places);
	for (const auto& Pair : In(Name).Stacks)
	{
		const auto& E = Pair.Value;
		if (E.bSlotless || E.Slot < 0) continue;
		// What did not change still lies on valid cells. Only a named place can reserve others with it.
		TArray<int32,TInlineAllocator<16>> Used;
		if (B.HasNames() || Checked.Contains(Pair.Key))
		{
			const auto& S = *Stack(Pair.Key);
			TArray<int32> Own;
			if (!Cells(B,DefinitionOf(S),E.Slot,Bool(S,TEXT("turn")),Own)) return C.Fail(TEXT("no_room"));
			Used.Append(Own);
		}
		else if (!B.Columns) Used.Add(E.Slot);
		else for (int32 Y=0; Y<E.Height; ++Y) for (int32 X=0; X<E.Width; ++X) Used.Add(E.Slot + Y * B.Columns + X);
		for (const int32 Cell : Used)
		{
			if (Cell >= B.Places || Taken[Cell]) return C.Fail(TEXT("no_room"));
			Taken[Cell] = true;
		}
	}
	TMap<FString,int64> Order;
	for (const auto& Key : Loose) Order.Add(Key,Int(*Stack(Key),TEXT("order")));
	Loose.Sort([&](const FString& L, const FString& R) { return Order[L] != Order[R] ? Order[L] < Order[R] : L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	for (const auto& Key : Spare) Edit(Key).RemoveField(TEXT("order"));
	if (Loose.IsEmpty()) return true;
	TArray<int32> Slots;
	TBitArray<> Turns;
	if (!Arrange(B,Loose,Taken,Slots,Turns)) return false;
	for (int32 I=0; I<Loose.Num(); ++I)
	{
		auto& S = Edit(Loose[I]);
		S.RemoveField(TEXT("order"));
		S.SetNumberField(TEXT("slot"),Slots[I]);
		if (Turns[I]) S.SetBoolField(TEXT("turn"),true);
	}
	return true;
}

// ---- Limits and pins

int64 FStore::Promised(const FString& Who, const FString& Item) const
{
	int64 Units = 0;
	auto Count = [&](const FJsonObject& Row, int64 Times)
	{
		// What will lie in an open chest belongs to nobody.
		const FString To = Str(Row,TEXT("to"));
		if (Str(Row,TEXT("item")) == Item && (Who.IsEmpty() || !Bag(To) || Player(Root(To)) == Who)) Units += Times * Int(Row,TEXT("count"),1);
	};
	for (const auto& Pair : Rows(TEXT("attempts")).Values)
	{
		const auto& Attempt = *Pair.Value->AsObject();
		if (Attempt.HasField(TEXT("closed_at")) || (!Who.IsEmpty() && Str(Attempt,TEXT("issuer")) != Who)) continue;
		for (const auto& V : Arr(Attempt,TEXT("escrow"))) if (const auto* Piece = Obj(*V->AsObject(),TEXT("piece"))) Count(*Piece,1);
	}
	for (const auto& Pair : Rows(TEXT("jobs")).Values)
	{
		const auto& Job = *Pair.Value->AsObject();
		if (Job.HasField(TEXT("closed_at")) || (!Who.IsEmpty() && Str(Job,TEXT("owner"),Str(Job,TEXT("issuer"))) != Who)) continue;
		for (const auto& V : Arr(Job,TEXT("claims"))) Count(*V->AsObject(),1);
		const FString Status = Str(Job,TEXT("status"));
		if (Status != TEXT("active") && Status != TEXT("waiting") && Status != TEXT("paused")) continue;
		const int64 Left = Int(Job,TEXT("units"),1) - Int(Job,TEXT("done"));
		if (const auto* Product = Obj(Job,TEXT("output"))) Count(*Product,Left);
		for (const auto& V : Arr(Job,TEXT("byproducts"))) Count(*V->AsObject(),Left);
	}
	return Units;
}

// Only somebody who gets more can break a limit. Whoever has too many, for example after a journey or a release, can
// still move, use and lose them.
bool FStore::CheckLimits(const TMap<FString,int64>& More)
{
	if (bUnlimited) return true;
	for (const auto& Pair : More)
	{
		if (Pair.Value <= 0) continue;
		FString Who, Item;
		Pair.Key.Split(TEXT("/"),&Who,&Item);
		const int64 Most = Int(*Definition(Item),TEXT("most_owned"),Never);
		int64 Total = Promised(Who,Item);
		auto Add = [&](const FString&, const FEntry& E, const FString&) { if (E.Item == Item) Total += E.Count; };
		for (const auto& Row : Rows(TEXT("containers")).Values)
			if (const auto& B = *Row.Value->AsObject(); !B.HasField(TEXT("parent")) && (Who.IsEmpty() || Player(FString(*Row.Key)) == Who)) Each(FString(*Row.Key),Add);
		if (Total > Most) return C.Fail(TEXT("too_many"));
	}
	return true;
}

// A pin follows its stack while the owner stays. When the stack is gone a definition can name what replaces it.
bool FStore::CheckPins()
{
	TArray<FString> Lost;
	for (const auto& Pair : Rows(TEXT("pins")).Values)
	{
		const auto& Pin = *Pair.Value->AsObject();
		const FString Key = Str(Pin,TEXT("stack"));
		if (!Touched.Contains(Key)) continue;
		const auto* Target = Stack(Key);
		if (!Target || Target->HasField(TEXT("spawn")) || Owner(Str(*Target,TEXT("container"))) != Str(Pin,TEXT("owner"))) Lost.Add(FString(*Pair.Key));
	}
	Lost.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	for (const auto& Name : Lost)
	{
		const auto& Pin = *Obj(Rows(TEXT("pins")),Name);
		const auto Old = Touched.FindRef(Str(Pin,TEXT("stack"))).Row;
		const FString Who = Str(Pin,TEXT("owner"));
		const auto* D = Old ? Definition(Str(*Old,TEXT("item"))) : nullptr;
		const auto* Policy = D ? Obj(*D,TEXT("identity")) : nullptr;
		FString Best;
		int32 BestSlot = 0;
		if (Policy && Policy->HasField(TEXT("pin")))
			for (const auto& Top : Ordered(Rows(TEXT("containers"))))
			{
				if (Player(Top) != Who || Bag(Top)->HasField(TEXT("parent")) || Best.Len()) continue;
				Each(Top,[&](const FString& Key, const FEntry& E, const FString&)
				{
					bool bEligible = false;
					if (E.bHeld || Spoiled(E) || E.Item != Str(*Old,TEXT("item")) || !Difference(*D,*Old,*Stack(Key),TEXT("pin"),bEligible).IsEmpty() || !bEligible) return;
					if (Best.IsEmpty() || E.Slot < BestSlot || (E.Slot == BestSlot && Key < Best)) { Best = Key; BestSlot = E.Slot; }
				});
			}
		auto& Pins = Family(TEXT("pins"));
		if (Best.IsEmpty()) Pins.RemoveField(Name);
		else
		{
			Ensure(Pins,Name).SetStringField(TEXT("stack"),Best);
			Review(Best);
		}
	}
	return true;
}

/** A container for all the stacks that an operation left in it. A sort of thousands looks at it once. */
struct FPlace
{
	FString Top, Owner, Who;
	bool bWorld = false, bBinds = false, bConfines = false;
};
static const FPlace* PlaceOf(FStore& S, TMap<FString,FPlace>& Known, const FString& Container)
{
	if (const auto* Found = Known.Find(Container)) return Found;
	TArray<FString> Chain;
	if (!S.Path(Container,Chain)) return nullptr;
	const auto& Root = *S.Bag(Chain.Last());
	FPlace P;
	P.Top = Chain.Last();
	P.Owner = Str(Root,TEXT("owner"));
	P.Who = S.Player(P.Top);
	P.bWorld = Bool(Root,TEXT("world"));
	P.bConfines = !P.bWorld && S.Rules(Root).Role != TEXT("luggage");
	P.bBinds = Chain.ContainsByPredicate([&](const FString& Name) { return S.Rules(*S.Bag(Name)).bBinds; });
	return &Known.Add(Container,MoveTemp(P));
}

bool FStore::Settle()
{
	TArray<FString> Keys;
	Touched.GetKeys(Keys);
	Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	TSet<FString> Direct = Ruled;
	TMap<FString,int64> More;
	TMap<FString,FPlace> Places;
	// How many more of a limited item a player has now, or the whole world.
	auto Count = [&](const FString& Item, const FString& Who, int64 Units)
	{
		const auto* D = Definition(Item);
		if (!D || !D->HasField(TEXT("most_owned"))) return;
		const bool bEverywhere = Str(*D,TEXT("owned_by")) == TEXT("world");
		if (bEverywhere || !Who.IsEmpty()) More.FindOrAdd((bEverywhere ? FString() : Who) + TEXT("/") + Item) += Units;
	};
	for (const auto& Pair : Promises)
	{
		FString Who, Item;
		if (Pair.Key.Split(TEXT("/"),&Who,&Item)) Count(Item,Who,Pair.Value);
	}
	const auto& Visitors = Rows(TEXT("visitors"));
	for (const auto& Key : Keys)
	{
		const FBefore& Was = Touched.FindChecked(Key);
		if (!Was.Container.IsEmpty() && !Direct.Contains(Was.Container) && Bag(Was.Container)) Direct.Add(Was.Container);
		if (Was.bExisted) Count(Was.Item,Was.Who,-Was.Count);
		const auto* S = Stack(Key);
		if (!S)
		{
			// Whatever took this stack away, a bag never leaves its interior without a parent.
			const auto* Interior = Was.Row ? Bag(Str(*Was.Row,TEXT("inner"))) : nullptr;
			if (Interior && Str(*Interior,TEXT("parent")) == Key) return C.Fail(TEXT("not_empty"));
			continue;
		}
		const FString In_ = Str(*S,TEXT("container")), Item = Str(*S,TEXT("item"));
		const auto* D = Definition(Item);
		if (!D) return C.Fail(TEXT("missing_definition"));
		Direct.Add(In_);
		const auto* Place = PlaceOf(*this,Places,In_);
		if (!Place) return C.Fail(TEXT("invalid_tree"));
		// An empty bag counts as a level too.
		TArray<FString> Around_;
		if (S->HasField(TEXT("inner")) && !Path(Str(*S,TEXT("inner")),Around_)) return C.Fail(TEXT("invalid_tree"));
		Count(Item,Place->Who,Int(*S,TEXT("count")));
		const FString Bound = Str(*S,TEXT("bound")), Confined = Str(*S,TEXT("confined"));
		// Older saves bound such an item to the ground or to an open chest, also inside a bag. It never had a player.
		const bool bMistaken = !Bound.IsEmpty() && Bound != Place->Owner && Was.bExisted && Was.Who.IsEmpty() && Bound == Was.Holder && BindsIn(*D,In_,false);
		if (!Bound.IsEmpty() && Bound != Place->Owner && !bMistaken) return C.Fail(TEXT("bound"));
		if (!Confined.IsEmpty() && Confined != Place->Top) return C.Fail(TEXT("confined"));
		// What comes in a bag is bound and confined like everything else that arrives.
		const bool bBind = !Place->Who.IsEmpty() && (Bound.IsEmpty() || bMistaken) && BindsIn(*D,In_,Place->bBinds);
		const bool bConfine = Place->bConfines && Confined.IsEmpty() && Str(*D,TEXT("stays")) == TEXT("container");
		// The record of a journey belongs to the character who brought it. The marks stay on the units, whoever has them now.
		// When that journey is called off, its home has them again and must not take them in twice.
		bool bLeft = false;
		if (!Place->Who.IsEmpty() && Was.Who != Place->Who && Was.bExisted && S->HasField(TEXT("record")))
		{
			const auto* Visit = Obj(Visitors,Place->Who);
			const auto& Lots = Arr(*S,TEXT("lots"));
			bLeft = !(Visit && Lots.Num() && Str(*Lots[0]->AsObject(),TEXT("mark")).StartsWith(Str(*Visit,TEXT("trip")) + TEXT("/")));
		}
		if (!bMistaken && !bBind && !bConfine && !bLeft) continue;
		auto& Row = Edit(Key);
		if (bMistaken) Row.RemoveField(TEXT("bound"));
		if (bBind) Row.SetStringField(TEXT("bound"),Place->Who);
		if (bConfine) Row.SetStringField(TEXT("confined"),Place->Top);
		if (bLeft) for (const auto* K : {TEXT("record"),TEXT("home")}) Row.RemoveField(K);
		if (!bMistaken && !bBind && !bConfine) continue;
		Changed(Row);
		Touch(Row);
	}
	if (!CheckLimits(More)) return false;
	TSet<FString> Around;
	for (const auto& Name : Direct)
	{
		TArray<FString> Chain;
		if (!Bag(Name)) continue;
		if (!Path(Name,Chain) || Str(*Bag(Chain.Last()),TEXT("owner")).IsEmpty()) return C.Fail(TEXT("invalid_tree"));
		Around.Append(Chain);
	}
	TArray<FString> Names = Around.Array();
	Names.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	TMap<FString,int64> Weights;
	for (const auto& Name : Names)
	{
		// The host learns which container could not hold its contents.
		auto Refuse = [&] { C.Where = TEXT("items/containers/") + Name; return false; };
		int64 Weight = 0;
		const auto& B = *Bag(Name);
		if (!Weigh(Name,Weights,Weight) || Weight > Rules(B).Weight) { C.Fail(TEXT("too_heavy")); return Refuse(); }
		if (const double Shown = double(Weight) / Grain; Num(B,TEXT("weight"),-1.) != Shown) EditBag(Name).SetNumberField(TEXT("weight"),Shown);
		if (Direct.Contains(Name) && !Layout(Name,Ruled.Contains(Name))) return Refuse();
	}
	// Something changed here. A conversion that found no room may fit now.
	for (const auto& Name : Direct)
	{
		TArray<FString> Waiting;
		for (const auto& Pair : In(Name).Stacks) if (Spoiled(Pair.Value)) Waiting.Add(Pair.Key);
		for (const auto& Key : Waiting)
			if (Stack(Key)->HasField(TEXT("retry_at"))) Ensure(Stacks(),Key).RemoveField(TEXT("retry_at"));
	}
	return CheckPins();
}

// ---- What others learn

// Every root counts its own changes with numbers of one sequence. A plan or a page is stale only when
// something changed in a root that it names.
void FStore::Publish()
{
	TSet<FString> Tops;
	TMap<FString,FPlace> Places;
	for (const auto& Pair : Touched)
	{
		if (!Pair.Value.Root.IsEmpty()) Tops.Add(Pair.Value.Root);
		const auto* S = Stack(Pair.Key);
		if (const auto* Place = S ? PlaceOf(*this,Places,Str(*S,TEXT("container"))) : nullptr) Tops.Add(Place->Top);
	}
	for (const auto& Name : Ruled) Tops.Add(Root(Name));
	int64 View = 0;
	for (const auto& Top : Tops)
	{
		if (!Bag(Top)) continue;
		if (!View) View = Advance(TEXT("view_revision"));
		EditBag(Top).SetNumberField(TEXT("view"),View);
	}
}

// A plan has room for 256 events. A backpack with two hundred kinds of things has more to tell. What does not fit
// waits as a row and follows at the end of the plan, or with the next alarm.
static constexpr int32 DirectEvents = 64, MostEvents = 224;

bool TellRest(FESGContext& C)
{
	auto Waiting = [&] { const auto* Items = Obj(*C.Root,TEXT("items")); return Items ? Obj(*Items,TEXT("reports")) : nullptr; };
	if (!Waiting()) return true;
	for (const auto& Key : Ordered(*Waiting()))
	{
		if (C.Events.Num() >= MostEvents) break;
		auto Event = Clone(*Obj(*Waiting(),Key));
		const FString Name = Str(*Event,TEXT("event"));
		for (const auto* K : {TEXT("event"),TEXT("since")}) Event->RemoveField(K);
		Ensure(C.State(TEXT("items")),TEXT("reports")).RemoveField(Key);
		C.EmitOwned(Name,Event);
	}
	return C.Error.IsEmpty();
}

// Many steps of one plan can add to the same report. Count them in one event as long as no isolated part of
// the plan began or ended between them, because its refusal could not take the number back.
static void EmitChange(FESGContext& C, const TCHAR* Name, const FString& Who, const FString& Item, const FString& Cause, int64 Units, const FString& Container, const FString& Stack)
{
	struct FBook { TWeakPtr<FJsonObject> Root; TMap<FString,int32> At; };
	static FBook Book;
	const TSharedPtr<FJsonObject> Root = C.Root;
	const bool bShared = IsInGameThread();
	if (bShared && Book.Root.Pin() != Root) { Book.Root = Root; Book.At.Reset(); }
	const FString Key = FString::Join(TArray<FString>{Name,Who,Item,Cause,Container,C.Operation},TEXT("/"));
	if (const int32* At = bShared ? Book.At.Find(Key) : nullptr; At && C.Events.IsValidIndex(*At))
	{
		auto& Known = *C.Events[*At]->AsObject();
		Known.SetNumberField(TEXT("count"),Int(Known,TEXT("count")) + Units);
		if (Str(Known,TEXT("stack")) != Stack) Known.RemoveField(TEXT("stack"));
		return;
	}
	const FNote Note = FNote().Id(TEXT("owner"),Who).Id(TEXT("item"),Item).Number(TEXT("count"),Units).Id(TEXT("cause"),Cause)
		.Id(TEXT("operation"),C.Operation).Id(TEXT("container"),Container).Id(TEXT("stack"),Stack);
	if (C.Events.Num() >= DirectEvents)
	{
		// What was lost comes before what was gained, also later.
		const FString Line = FString::Printf(TEXT("%s_%016llx"),FCString::Strcmp(Name,TEXT("item_lost")) ? TEXT("gained") : TEXT("a_lost"),CityHash64(reinterpret_cast<const char*>(*(Key + C.Issuer)),(Key.Len() + C.Issuer.Len()) * sizeof(TCHAR)));
		auto& Reports = Ensure(C.State(TEXT("items")),TEXT("reports"));
		if (Reports.HasField(Line))
		{
			auto& Row = Ensure(Reports,Line);
			Row.SetNumberField(TEXT("count"),Int(Row,TEXT("count")) + Units);
			if (Str(Row,TEXT("stack")) != Stack) Row.RemoveField(TEXT("stack"));
			return;
		}
		Note.Row->SetStringField(TEXT("event"),Name);
		Note.Row->SetStringField(TEXT("actor"),C.Issuer);
		Note.Row->SetNumberField(TEXT("since"),C.Now);
		Reports.SetObjectField(Line,Note.Row);
		return;
	}
	C.EmitOwned(Name,Note.Row);
	if (bShared) Book.At.Add(Key,C.Events.Num() - 1);
}

// item_gained and item_lost: once per owner, item and reason, with the contents of a bag that changed hands.
// What stays with the same owner is no gain. Nobody owns the ground.
void FStore::Report(const FString& Cause)
{
	struct FLine { int64 Units = 0; FString From, To, Stack; int32 Stacks = 0; };
	TMap<FString,FLine> Lines;
	TMap<FString,FPlace> Places;
	for (const auto& Pair : Touched)
	{
		const auto& B = Pair.Value;
		if (B.bExisted && !B.Owner.IsEmpty())
		{
			auto& L = Lines.FindOrAdd(B.Owner + TEXT("/") + B.Item);
			L.Units -= B.Count;
			L.From = L.From.IsEmpty() || B.Container < L.From ? B.Container : L.From;
		}
		const auto* S = Stack(Pair.Key);
		const FString Container = S ? Str(*S,TEXT("container")) : FString();
		const auto* Place = S ? PlaceOf(*this,Places,Container) : nullptr;
		if (!Place || Place->bWorld) continue;
		auto& L = Lines.FindOrAdd(Place->Owner + TEXT("/") + Str(*S,TEXT("item")));
		L.Units += Int(*S,TEXT("count"));
		const bool bMore = !B.bExisted || B.Container != Container || B.Root != Place->Top || Int(*S,TEXT("count")) > B.Count;
		if (!bMore) continue;
		if (L.To.IsEmpty() || Container < L.To) L.To = Container;
		if (L.Stack.IsEmpty() || Pair.Key < L.Stack) L.Stack = Pair.Key;
		++L.Stacks;
	}
	TArray<FString> Keys;
	Lines.GetKeys(Keys);
	Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	// First what was lost, then what came for it.
	for (const bool bLost : {true,false})
		for (const auto& Key : Keys)
		{
			const auto& L = Lines[Key];
			if (!L.Units || (L.Units < 0) != bLost) continue;
			FString Who, Item;
			Key.Split(TEXT("/"),&Who,&Item);
			const FString* Why = Causes.Find(Key);
			if (!Why) Why = Causes.Find(Who + TEXT("/"));
			EmitChange(C,bLost ? TEXT("item_lost") : TEXT("item_gained"),Who,Item,Why ? *Why : Cause,FMath::Abs(L.Units),bLost ? L.From : L.To,!bLost && L.Stacks == 1 ? L.Stack : FString());
		}
}

bool FStore::Finish(const TCHAR* Event, FRow Note, const FString& Cause)
{
	if (!Settle() || !CountLinks()) return false;
	Publish();
	Verify();
	TSet<FString> Affected = Reviewed;
	for (const auto& Pair : Touched) Affected.Add(Pair.Key);
	if (!bGrantsLater && !Regrant(*this,Affected)) return false;
	if (Event) C.EmitOwned(Event,Note);
	if (!Cause.IsEmpty()) Report(Cause);
	return C.Error.IsEmpty();
}

// ---- Records

// A name whose record is gone starts above every number that was forgotten, so an old release never ends a new
// reservation.
void Forget(FESGContext& C, int64 Generation)
{
	auto& State = C.State(TEXT("items"));
	if (Generation > Int(State,TEXT("generation_floor"))) State.SetNumberField(TEXT("generation_floor"),Generation);
}

void Close(FStore& S, const TCHAR* Family, const FString& Key, std::initializer_list<const TCHAR*> Keep)
{
	auto Row = MakeShared<FJsonObject>();
	if (const auto* Old = Obj(S.Rows(Family),Key))
		for (const TCHAR* Name : Keep) if (Old->HasField(Name)) Row->SetField(Name,Old->TryGetField(Name));
	Row->SetNumberField(TEXT("closed_at"),S.C.Now);
	Row->SetNumberField(TEXT("ended"),S.Advance(TEXT("ended")));
	S.Family(Family).SetObjectField(Key,Row);
	// The host forgets old records with rule_prune. A world that nobody cleans still stays small.
	static constexpr int32 Most = 256;
	const bool bNumbers = FCString::Strcmp(Family,TEXT("generations")) == 0;
	TArray<TPair<int64,FString>> Closed;
	for (const auto& Pair : S.Rows(Family).Values)
		if (const auto* Other = World::AsRow(Pair.Value); Other && Other->HasField(TEXT("closed_at"))) Closed.Emplace(Int(*Other,TEXT("ended")),Pair.Key);
	if (Closed.Num() <= Most) return;
	Closed.Sort();
	for (int32 I=0; I<Closed.Num()-Most; ++I)
	{
		if (bNumbers) Forget(S.C,Int(*Obj(S.Rows(Family),Closed[I].Value),TEXT("generation")));
		S.Family(Family).RemoveField(Closed[I].Value);
	}
}

void Defer(FJsonObject& Row, const FString& Reason, int64 Now)
{
	const int64 Tries = Int(Row,TEXT("tries")) + 1;
	Row.SetNumberField(TEXT("tries"),Tries);
	Row.SetStringField(TEXT("reason"),Id(Reason) ? Reason : FString(TEXT("refused")));
	Row.SetNumberField(TEXT("retry_at"),Now + 1000 * (int64(1) << FMath::Min<int64>(Tries,12)));
}
}
