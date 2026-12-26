// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGValidation.h"
#include "ESGWorld.h"
#include "ESQLAttachmentComponent.h"
#include "Misc/Base64.h"
#include "Hash/Blake3.h"

namespace ESGItems
{
using namespace ESG;
using FRow = TSharedRef<FJsonObject>;
using FList = TArray<TSharedPtr<FJsonValue>>;
static bool Includes(const FList& List, const FString& Key)
{
	return List.ContainsByPredicate([&](const auto& V) { return V->Type == EJson::String && V->AsString() == Key; });
}
static bool Accepts(const FJsonObject& Bag, const FJsonObject& D)
{
	if (Arr(Bag, TEXT("accepts")).IsEmpty()) return true;
	for (const auto& Tag : Arr(D, TEXT("tags"))) if (Tag->Type == EJson::String && Includes(Arr(Bag, TEXT("accepts")), Tag->AsString())) return true;
	return false;
}

// A piece keeps its original denominator through arbitrarily many splits and merges.
static FList Cut(FJsonObject& Stack, int64 Count)
{
	FList Taken, Kept;
	for (const auto& V : Arr(Stack, TEXT("lots")))
	{
		const auto& Lot = *V->AsObject();
		const int64 Start = Int(Lot, TEXT("start")), End = Int(Lot, TEXT("end")), Split = FMath::Min(End, Start + Count);
		if (Start < Split)
		{
			auto Piece = Clone(Lot);
			Piece->SetNumberField(TEXT("end"), Split);
			Taken.Add(MakeShared<FJsonValueObject>(Piece));
		}
		if (Split < End)
		{
			auto Piece = Clone(Lot);
			Piece->SetNumberField(TEXT("start"), Split);
			Kept.Add(MakeShared<FJsonValueObject>(Piece));
		}
		Count -= Split - Start;
	}
	Stack.SetArrayField(TEXT("lots"), Kept);
	return Taken;
}
static void Cost(FJsonObject& Stack)
{
	int64 Total = 0;
	for (const auto& V : Arr(Stack, TEXT("lots")))
	{
		const auto& Lot = *V->AsObject();
		const int64 Amount = Int(Lot, TEXT("cost"), -1), Units = Int(Lot, TEXT("units"));
		if (Amount < 0) { Stack.RemoveField(TEXT("cost")); return; }
		Total += Amount * Int(Lot, TEXT("end")) / Units - Amount * Int(Lot, TEXT("start")) / Units;
	}
	Stack.SetNumberField(TEXT("cost"), Total);
}
static void Touch(FJsonObject& S)
{
	S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
	Cost(S);
}
static bool CountValid(const FJsonObject& A)
{
	const int64 N = Int(A, TEXT("count"), A.HasField(TEXT("count")) ? 0 : 1);
	return N > 0 && N <= 1000000;
}
static TArray<FString> Ordered(const FJsonObject& Rows)
{
	TArray<FString> Keys;
	Rows.Values.GetKeys(Keys);
	Keys.Sort();
	return Keys;
}

// Physical links are stack-local. Payload references live in the Items image,
// with their bytes in the SQL attachment store. The same scope fence guards both.
static FString NewPayload(FESGContext& C)
{
	auto& State = C.State(TEXT("items"));
	const int64 Next = Int(State,TEXT("payload_sequence"))+1;
	State.SetNumberField(TEXT("payload_sequence"),Next);
	return TEXT("esg_item|") + C.Scope + TEXT("|") + LexToString(Next);
}

static bool Linked(const FJsonObject& S)
{
	const auto* Links = Obj(S,TEXT("links"));
	return Links && !Links->Values.IsEmpty();
}

static bool SplitLinks(FESGContext& C, FJsonObject& Part)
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
		Payloads.SetObjectField(Key,New);
		Links.SetStringField(Slot,Key);
	}
	return true;
}

static bool ReconcileLinks(FESGContext& C)
{
	auto& State = C.State(TEXT("items"));
	if (!State.HasField(TEXT("payloads"))) return true;
	auto& Payloads = Ensure(State,TEXT("payloads"));
	TMap<FString,int32> Counts;
	for (const auto& Pair : Ensure(State,TEXT("stacks")).Values)
	{
		const auto* Links = Obj(*Pair.Value->AsObject(),TEXT("links"));
		if (!Links) continue;
		for (const auto& Link : Links->Values)
		{
			const auto Key = Str(*Links,Link.Key);
			if (!Obj(Payloads,Key)) return C.Fail(TEXT("missing_attachment"));
			++Counts.FindOrAdd(Key);
		}
	}
	for (auto& Pair : Payloads.Values)
	{
		auto& P = *Pair.Value->AsObject();
		const int32 References = Counts.FindRef(Pair.Key);
		P.SetNumberField(TEXT("references"),References);
		if (References) P.RemoveField(TEXT("retire_at"));
		else if (!P.HasField(TEXT("retire_at"))) P.SetNumberField(TEXT("retire_at"),C.Now+Int(P,TEXT("retention")));
	}
	return true;
}

// Stack equality includes state and provenance. Commercial groupings must be
// declared explicitly and are never used to authorize a physical merge.
static bool SameField(const FJsonObject& L, const FJsonObject& R, const FString& Field)
{
	const auto Left = L.TryGetField(Field), Right = R.TryGetField(Field);
	if (!Left || !Right)
	{
		// Earlier stacks may carry an explicit empty state after a merge scan.
		const auto Present = Left ? Left : Right;
		if (Field == TEXT("state") && Present && Present->Type == EJson::Object && Present->AsObject()->Values.IsEmpty()) return true;
		return !Present;
	}
	if (Left->Type != Right->Type) return false;
	if (Left->Type == EJson::Object)
		return Json(*Left->AsObject()).Equals(Json(*Right->AsObject()), ESearchCase::CaseSensitive);
	if (Left->Type == EJson::String) return Left->AsString().Equals(Right->AsString(), ESearchCase::CaseSensitive);
	return FJsonValue::CompareEqual(*Left,*Right);
}

static bool Shape(const FJsonObject& A)
{
	if (!A.HasField(TEXT("cost_shape"))) return true;
	const auto* Lines = Obj(A,TEXT("cost_shape"));
	if (!Lines || Lines->Values.IsEmpty() || Lines->Values.Num() > 64) return false;
	for (const auto& Line : Lines->Values)
		if (!Id(Line.Key) || Int(*Lines,Line.Key) < 1 || Int(*Lines,Line.Key) > 1000000) return false;
	return true;
}

static bool Identity(const FJsonObject& A)
{
	if (!A.HasField(TEXT("identity"))) return true;
	const auto* Policy = Obj(A,TEXT("identity"));
	if (!Policy || Int(*Policy,TEXT("version")) != 1) return false;
	for (const auto& Row : Policy->Values)
	{
		if (Row.Key == TEXT("version")) continue;
		if ((Row.Key != TEXT("price") && Row.Key != TEXT("restock")) || !IdList(*Policy,Row.Key) ||
			Arr(*Policy,Row.Key).IsEmpty() || Arr(*Policy,Row.Key).Num() > 32) return false;
	}
	return true;
}

static FString Difference(const FJsonObject& D, const FJsonObject& Left, const FJsonObject& Right,
	const FString& Policy, bool& Eligible)
{
	Eligible = true;
	if (!SameField(Left,Right,TEXT("item"))) return TEXT("item");
	if (Policy == TEXT("stack"))
	{
		if (Linked(Left) || Linked(Right)) return TEXT("links");
		for (const auto* K : {TEXT("variant"),TEXT("quality"),TEXT("bound"),TEXT("confined"),TEXT("expires"),TEXT("provenance"),TEXT("cost_shape"),TEXT("state")})
			if (!SameField(Left,Right,K)) return K;
		return {};
	}
	const auto* Fields = Obj(D,TEXT("identity"));
	const auto* L = Obj(Left,TEXT("state"));
	const auto* R = Obj(Right,TEXT("state"));
	if (!Fields || !Fields->HasField(Policy) || !L || !R) { Eligible = false; return TEXT("unavailable"); }
	FString Result;
	for (const auto& V : Arr(*Fields,Policy))
	{
		const auto Name = V->AsString();
		const auto X = L->TryGetField(Name), Y = R->TryGetField(Name);
		if (!X || !Y || X->IsNull() || Y->IsNull()) { Eligible = false; return Name; }
		if (Result.IsEmpty() && !SameField(*L,*R,Name)) Result = Name;
	}
	return Result;
}

static bool Selector(const FJsonObject& P, bool Required)
{
	return (!Required || P.HasField(TEXT("stack")) || P.HasField(TEXT("item")) || P.HasField(TEXT("any")) || P.HasField(TEXT("tag"))) &&
		OptionalIds(P,{TEXT("stack"),TEXT("item"),TEXT("bound"),TEXT("variant"),TEXT("provenance"),TEXT("tag"),TEXT("owner"),TEXT("container")}) &&
		OptionalFields(P,EJson::Object,{TEXT("state"),TEXT("traits")}) && OptionalFields(P,EJson::Number,{TEXT("quality")}) &&
		OptionalFields(P,EJson::Boolean,{TEXT("unbound")}) && !(Bool(P,TEXT("unbound")) && P.HasField(TEXT("bound"))) &&
		OptionalIntegers(P,{TEXT("birth"),TEXT("revision"),TEXT("custody"),TEXT("spawn")},1) && Shape(P) && IdList(P,TEXT("any")) &&
		(!P.HasField(TEXT("any")) || !Arr(P,TEXT("any")).IsEmpty());
}

static void Changed(FJsonObject& S)
{
	S.SetNumberField(TEXT("content_revision"),Int(S,TEXT("content_revision"))+1);
}

struct FStore
{
	FESGContext& C;
	FJsonObject& State;
	FJsonObject& Bags;
	FJsonObject& Stacks;
	FJsonObject& Catalog;
	explicit FStore(FESGContext& Context) : C(Context), State(C.State(TEXT("items"))), Bags(Ensure(State, TEXT("containers"))),
		Stacks(Ensure(State, TEXT("stacks"))), Catalog(Ensure(State, TEXT("catalog"))) {}

	FString Next()
	{
		FString Key;
		do
		{
			const int64 N = Int(State, TEXT("sequence")) + 1;
			State.SetNumberField(TEXT("sequence"), N);
			Key = FString::Printf(TEXT("stack_%lld"), N);
		} while (Stacks.HasField(Key));
		return Key;
	}

	// Trace all physical ancestors. Never allow a missing parent to become a new root.
	bool Path(const FString& Start, TArray<FString>& Result) const
	{
		FString Bag = Start;
		while (const auto* B = Obj(Bags, Bag))
		{
			if (Result.Num() > 8 || Result.Contains(Bag)) return false;
			Result.Add(Bag);
			if (!B->HasField(TEXT("parent"))) return true;
			const auto* Parent = Obj(Stacks, Str(*B, TEXT("parent")));
			if (!Parent) return false;
			Bag = Str(*Parent, TEXT("container"));
		}
		return false;
	}
	FString Owner(const FString& Bag) const
	{
		TArray<FString> Chain;
		return Path(Bag, Chain) ? Str(*Obj(Bags, Chain.Last()), TEXT("owner")) : FString();
	}
	bool Access(const FString& Bag, const FJsonObject& A, bool Reading = false) const
	{
		TArray<FString> PathIDs;
		if (!Path(Bag, PathIDs)) return C.Fail(TEXT("invalid_tree"));
		const FString& Root = PathIDs.Last();
		const auto& B = *Obj(Bags, Root);
		if (Bool(B,TEXT("world")) && !Bool(A,TEXT("verified"))) return C.Fail(TEXT("access_denied"));
		if (const auto* Observed = Obj(A,TEXT("observed")))
		{
			if (Int(*Observed,Root,-1) != Int(State,TEXT("view_revision"))) return C.Fail(TEXT("moved_on"));
		}
		if (A.HasField(TEXT("observed")) && !Obj(A,TEXT("observed"))) return C.Fail(TEXT("moved_on"));
		if (Reading && !Bool(B,TEXT("shared")) && (C.bResolvedIntent || C.VisibleQuestions) && !Bool(B,TEXT("world")) && Str(B,TEXT("owner")) != C.Issuer) return C.Fail(TEXT("access_denied"));
		if (!Bool(B, TEXT("shared"))) return true;
		const auto* Grants = Obj(B, TEXT("access"));
		const auto* Token = Grants ? Obj(*Grants, C.Issuer) : nullptr;
		const auto* Proof = Obj(A, TEXT("access"));
		if (!Token || !Proof || !Bool(A, TEXT("verified")) || Int(*Proof, Root) != Int(*Token, TEXT("generation"))
			|| C.Now >= Int(*Token, TEXT("until"))) return C.Fail(TEXT("access_expired"));
		if (!Reading && Bool(*Token,TEXT("read_only"))) return C.Fail(TEXT("read_only"));
		return true;
	}
	// Only references marked as equipment grant equipment effects. A definition
	// can explicitly allow a socketed item to inherit its parent's role.
	bool InRole(const FString& Key, const FJsonObject& Grant) const
	{
		if (!Grant.HasField(TEXT("in"))) return true;
		FString Current = Key;
		for (int32 Level=0; Level<=8; ++Level)
		{
			const auto* Stack = Obj(Stacks,Current);
			if (!Stack) return false;
			const auto* Bag = Obj(Bags,Str(*Stack,TEXT("container")));
			if (!Bag) return false;
			const auto& Roles = Arr(Grant,TEXT("in"));
			if (Includes(Roles,Str(*Bag,TEXT("role"),TEXT("storage")))) return true;
			if (const auto* Pins = Obj(State,TEXT("pins")))
				for (const auto& Pair : Pins->Values)
				{
					const auto& Pin = *Pair.Value->AsObject();
					if (Str(Pin,TEXT("stack")) == Current && Includes(Roles,Str(Pin,TEXT("mode"),TEXT("hotbar")))) return true;
				}
			if (!Bool(Grant,TEXT("inherit")) || !Bag->HasField(TEXT("parent"))) return false;
			Current = Str(*Bag,TEXT("parent"));
		}
		return false;
	}
	void FollowMerge(const FString& Key, const FString& Receiver, const FString& Destination)
	{
		if (Key.IsEmpty()) return;
		for (const auto& Pair : Ensure(State,TEXT("pins")).Values)
		{
			auto& Pin = *Pair.Value->AsObject();
			if (Str(Pin,TEXT("stack")) == Key && Str(Pin,TEXT("owner")) == Owner(Destination)) Pin.SetStringField(TEXT("stack"),Receiver);
		}
	}
	bool Held(const FString& Bag) const
	{
		TArray<FString> Chain;
		if (!Path(Bag, Chain)) return true;
		for (const auto& Key : Chain)
			if (const auto* P = Obj(Stacks, Str(*Obj(Bags, Key), TEXT("parent"))); P && P->HasField(TEXT("hold"))) return true;
		return false;
	}
	bool Descends(const FJsonObject& S, const FString& Ancestor) const
	{
		TArray<FString> Chain;
		return Path(Str(S, TEXT("container")), Chain) && Chain.Contains(Ancestor);
	}
	bool Free(const FJsonObject& S, bool AllowExpired = false) const
	{
		if (S.HasField(TEXT("hold")) || Held(Str(S, TEXT("container"))) || (!AllowExpired && Int(S, TEXT("expires"), MAX_int64) <= C.Now)) return false;
		if (S.HasField(TEXT("inner")))
			for (const auto& Row : Stacks.Values)
			{
				const auto& Other = *Row.Value->AsObject();
				if (Other.HasField(TEXT("hold")) && Descends(Other, Str(S, TEXT("inner")))) return false;
			}
		return true;
	}
	static int32 NamedSlot(const FJsonObject& B, const FString& Name)
	{
		if (!Id(Name)) return INDEX_NONE;
		return Arr(B,TEXT("slot_names")).IndexOfByPredicate([&](const auto& N)
		{ return N->Type==EJson::Object && Str(*N->AsObject(),TEXT("name"))==Name; });
	}
	static bool Cells(const FJsonObject& B, const FJsonObject& D, int32 Slot, bool Turn, TArray<int32>& Out)
	{
		if (Bool(D,TEXT("slotless"))) return !Turn;
		const auto& Names = Arr(B, TEXT("slot_names"));
		if (!Names.IsEmpty())
		{
			if (Turn || !Names.IsValidIndex(Slot) || Names[Slot]->Type != EJson::Object || !Accepts(*Names[Slot]->AsObject(), D)) return false;
			Out.Add(Slot);
			for (const auto& V : Arr(D, TEXT("also_fills")))
			{
				if (V->Type != EJson::String) return false;
				const int32 Other = Names.IndexOfByPredicate([&](const auto& N)
				{ return N->Type == EJson::Object && Str(*N->AsObject(), TEXT("name")) == V->AsString(); });
				if (Other < 0 || Other==Slot || !Accepts(*Names[Other]->AsObject(), D)) return false;
				Out.AddUnique(Other);
			}
			return true;
		}
		const int32 Cols = Int(B, TEXT("columns")), Slots = Int(B, TEXT("slots"), 4096);
		const int32 W = Cols ? Int(D, Turn ? TEXT("height") : TEXT("width"), 1) : 1;
		const int32 H = Cols ? Int(D, Turn ? TEXT("width") : TEXT("height"), 1) : 1;
		if (Slot < 0 || Slot >= Slots || (Cols && Slot % Cols + W > Cols) || (Turn && !Bool(D, TEXT("rotate")))) return false;
		for (int32 Y = 0; Y < H; ++Y)
			for (int32 X = 0; X < W; ++X)
			{
				const int32 Cell = Slot + Y * Cols + X;
				if (Cell >= Slots) return false;
				Out.Add(Cell);
			}
		return true;
	}
	bool Layout(const FString& Bag)
	{
		const auto& B = *Obj(Bags, Bag);
		TSet<int32> Occupied;
		TArray<FString> Loose;
		for (const FString& Key : Ordered(Stacks))
		{
			auto& S = Ensure(Stacks, Key);
			if (Str(S, TEXT("container")) != Bag) continue;
			const auto& D = *Obj(Catalog, Str(S, TEXT("item")));
			if (!Accepts(B, D)) return C.Fail(TEXT("not_accepted"));
			if (Int(S, TEXT("count")) > Int(B, TEXT("stack_limit"), 1000000)) return C.Fail(TEXT("stack_limit"));
			if (Bool(D,TEXT("slotless")))
			{
				if (S.HasField(TEXT("slot"))) return C.Fail(TEXT("no_room"));
				S.RemoveField(TEXT("order"));
				continue;
			}
			if (!S.HasField(TEXT("slot"))) { Loose.Add(Key); continue; }
			TArray<int32> CellsUsed;
			if (!Cells(B, D, Int(S, TEXT("slot")), Bool(S, TEXT("turn")), CellsUsed)) return C.Fail(TEXT("no_room"));
			for (int32 Cell : CellsUsed)
			{
				if (Occupied.Contains(Cell)) return C.Fail(TEXT("no_room"));
				Occupied.Add(Cell);
			}
		}
		Loose.StableSort([&](const FString& X, const FString& Y)
		{
			return Int(*Obj(Stacks, X), TEXT("order")) < Int(*Obj(Stacks, Y), TEXT("order"));
		});
		bool Simple = Arr(B, TEXT("slot_names")).IsEmpty();
		for (const auto& ID : Loose)
		{
			auto& Stack = Ensure(Stacks, ID);
			Stack.RemoveField(TEXT("order"));
			const auto& D = *Obj(Catalog, Str(Stack, TEXT("item")));
			if (Int(B, TEXT("columns")) && (Int(D, TEXT("width"), 1) != 1 || Int(D, TEXT("height"), 1) != 1)) Simple = false;
		}
		int32 Trials = 0;
		const int32 End = Arr(B, TEXT("slot_names")).IsEmpty() ? Int(B, TEXT("slots"), 4096) : Arr(B, TEXT("slot_names")).Num();
		if (Simple)
		{
			int32 NextSlot = 0;
			for (const auto& ID : Loose)
			{
				while (NextSlot < End && Occupied.Contains(NextSlot)) ++NextSlot;
				if (NextSlot == End) return C.Fail(TEXT("no_room"));
				Ensure(Stacks, ID).SetNumberField(TEXT("slot"), NextSlot++);
			}
			return true;
		}
		TFunction<bool(int32)> Fit = [&](int32 Index)
		{
			if (Index == Loose.Num()) return true;
			auto& S = Ensure(Stacks, Loose[Index]);
			const auto& D = *Obj(Catalog, Str(S, TEXT("item")));
			for (int32 Slot = 0; Slot < End; ++Slot)
			{
				if (Occupied.Contains(Slot)) continue;
				for (int32 Turn = 0; Turn <= int32(Bool(D, TEXT("rotate"))); ++Turn)
				{
					if (++Trials > 8192) return false;
					TArray<int32> Used;
					if (!Cells(B, D, Slot, Turn != 0, Used) || Used.ContainsByPredicate([&](int32 N){ return Occupied.Contains(N); })) continue;
					for (int32 Cell : Used) Occupied.Add(Cell);
					if (Fit(Index + 1))
					{
						S.SetNumberField(TEXT("slot"), Slot);
						S.SetBoolField(TEXT("turn"), Turn != 0);
						return true;
					}
					for (int32 Cell : Used) Occupied.Remove(Cell);
				}
			}
			return false;
		};
		if (Loose.Num() > 128) return C.Fail(TEXT("search_limit"));
		return Fit(0) || C.Fail(Trials > 8192 ? TEXT("search_limit") : TEXT("no_room"));
	}
	bool Settle()
	{
		TMap<FString, double> Weight;
		TMap<FString, int64> Owned;
		for (const auto& Key : Ordered(Stacks))
		{
			auto& S = Ensure(Stacks, Key);
			const auto& D = *Obj(Catalog, Str(S, TEXT("item")));
			TArray<FString> Chain;
			if (!Path(Str(S, TEXT("container")), Chain)) return C.Fail(TEXT("invalid_tree"));
			const auto Player = Str(*Obj(Bags, Chain.Last()), TEXT("owner"));
			if (S.HasField(TEXT("bound")) && Str(S, TEXT("bound")) != Player) return C.Fail(TEXT("bound"));
			if (S.HasField(TEXT("confined")) && Str(S,TEXT("confined")) != Chain.Last()) return C.Fail(TEXT("confined"));
			for (const auto& Bag : Chain)
			{
				Weight.FindOrAdd(Bag) += Num(D, TEXT("weight")) * Int(S, TEXT("count"));
				if (!S.HasField(TEXT("bound")) && Bool(*Obj(Bags, Bag), TEXT("binds")))
				{
					S.SetStringField(TEXT("bound"),Player);
					Changed(S);
					Touch(S);
				}
			}
			if (Bool(D, TEXT("bind"))) S.SetStringField(TEXT("bound"), Player);
			auto& Total = Owned.FindOrAdd(Player + TEXT("/") + Str(S, TEXT("item")));
			Total += Int(S, TEXT("count"));
			if (Total > Int(D, TEXT("most_owned"), MAX_int64)) return C.Fail(TEXT("too_many"));
		}
		for (const auto& Key : Ordered(Bags))
		{
			auto& Bag = Ensure(Bags, Key);
			if (Owner(Key).IsEmpty()) return C.Fail(TEXT("invalid_tree"));
			const double W = Weight.FindRef(Key);
			if (!FMath::IsFinite(W) || W > Num(Bag, TEXT("max_weight"), 1.e100)) return C.Fail(TEXT("too_heavy"));
			Bag.SetNumberField(TEXT("weight"), W);
			if (!Layout(Key)) return false;
		}
		auto& Pins = Ensure(State, TEXT("pins"));
		for (const auto& Key : Ordered(Pins))
		{
			const auto& Pin = *Obj(Pins, Key);
			const auto* Target = Obj(Stacks, Str(Pin, TEXT("stack")));
			if (!Target || Target->HasField(TEXT("spawn")) || Owner(Str(*Target, TEXT("container"))) != Str(Pin, TEXT("owner"))) Pins.RemoveField(Key);
		}
		return true;
	}

	// A parent leaving a root invalidates outstanding selections and attempts
	// on its contents, even if the bag later comes back to its original slot.
	void Leaving(const FJsonObject& S)
	{
		if (!S.HasField(TEXT("inner"))) return;
		for (const auto& Row : Stacks.Values)
		{
			auto& Child = *Row.Value->AsObject();
			if (Descends(Child,Str(S,TEXT("inner"))))
			{
				Child.SetNumberField(TEXT("custody"),Int(Child,TEXT("custody"))+1);
				Touch(Child);
			}
		}
	}

	bool BindOnArrival(FJsonObject& Piece, const FJsonObject& Definition, const FString& Destination)
	{
		TArray<FString> Chain;
		if (!Path(Destination,Chain)) return C.Fail(TEXT("invalid_tree"));
		const auto Holder = Str(*Obj(Bags,Chain.Last()),TEXT("owner"));
		if (Piece.HasField(TEXT("bound")) && Str(Piece,TEXT("bound")) != Holder) return C.Fail(TEXT("bound"));
		if (Piece.HasField(TEXT("confined")) && Str(Piece,TEXT("confined")) != Chain.Last()) return C.Fail(TEXT("confined"));
		if (Str(Definition,TEXT("stays")) == TEXT("container") && !Piece.HasField(TEXT("confined"))) Piece.SetStringField(TEXT("confined"),Chain.Last());
		const bool BindOwner = Str(Definition,TEXT("stays")) == TEXT("owner") && !Bool(*Obj(Bags,Chain.Last()),TEXT("world"));
		if (!Piece.HasField(TEXT("bound")) && (BindOwner || Bool(Definition,TEXT("bind")) ||
			Chain.ContainsByPredicate([&](const FString& ID){ return Bool(*Obj(Bags,ID),TEXT("binds")); })))
		{
			Piece.SetStringField(TEXT("bound"),Holder);
			Changed(Piece);
		}
		return true;
	}

	bool Place(FRow Piece, const FString& Destination, FString Key, const FJsonObject& Line, FList* Trace = nullptr)
	{
		auto Record = [&](const FString& Survivor, int64 Count)
		{
			if (!Trace) return true;
			if (Trace->Num() >= 256) return C.Fail(TEXT("preview_limit"));
			auto Part = MakeShared<FJsonObject>();
			Part->SetStringField(TEXT("source"),Str(Line,TEXT("stack")));
			Part->SetStringField(TEXT("stack"),Survivor);
			Part->SetNumberField(TEXT("count"),Count);
			Trace->Add(MakeShared<FJsonValueObject>(Part));
			return true;
		};
		const auto* B = Obj(Bags, Destination);
		if (!B || Held(Destination)) return C.Fail(TEXT("not_free"));
		const auto& D = *Obj(Catalog, Str(*Piece, TEXT("item")));
		const int64 Limit = Int(D,TEXT("max_stack"),1), Quantity=Int(*Piece,TEXT("count"));
		// A reduced catalog cap never splits an existing stack just for moving
		// or sorting it. It must fit the destination as one intact piece. New
		// grants and partial moves have no prior identity to carry forward.
		const bool Legacy = !Key.IsEmpty() && Piece->HasField(TEXT("container")) && Quantity>Limit;
		const int64 Cap = FMath::Min(Legacy ? Quantity : Limit,Int(*B,TEXT("stack_limit"),1000000));
		if (Legacy && Quantity>Cap) return C.Fail(TEXT("stack_limit"));
		if (!BindOnArrival(*Piece,D,Destination)) return false;
		const bool WorldPlacement = Bool(*B,TEXT("world"));
		const bool Pickup = Piece->HasField(TEXT("spawn"));
		if ((WorldPlacement || Pickup || Linked(*Piece)) && Int(*Piece,TEXT("count")) > Cap) return C.Fail(TEXT("stack_limit"));
		if (WorldPlacement)
		{
			const int64 Spawn = Int(State,TEXT("spawn_sequence"))+1;
			State.SetNumberField(TEXT("spawn_sequence"),Spawn);
			Piece->SetNumberField(TEXT("spawn"),Spawn);
			C.Output->SetNumberField(TEXT("spawn"),Spawn);
		}
		else Piece->RemoveField(TEXT("spawn"));
		const bool Named=Line.HasField(TEXT("slot_name"));
		const bool Explicit = Named || Line.HasField(TEXT("slot"));
		const int64 Requested=Named ? NamedSlot(*B,Str(Line,TEXT("slot_name"))) : Int(Line,TEXT("slot"),-1);
		if (Named && (Line.HasField(TEXT("slot")) || Requested<0)) return C.Fail(TEXT("invalid_slot"));
		if (!OptionalFields(Line,EJson::Boolean,{TEXT("turn"),TEXT("separate")}) || (!Explicit && Bool(Line,TEXT("turn")))) return C.Fail(TEXT("bad_move"));
		if (Explicit && (Requested < 0 || Requested >= 4096)) return C.Fail(TEXT("no_room"));
		if (Str(*Piece, TEXT("container")) != Destination) Piece->SetNumberField(TEXT("custody"), Int(*Piece, TEXT("custody")) + 1);
		Piece->SetStringField(TEXT("container"), Destination);
		Piece->RemoveField(TEXT("slot"));
		Piece->RemoveField(TEXT("turn"));
		if (Explicit)
		{
			Piece->SetNumberField(TEXT("slot"), Requested);
			Piece->SetBoolField(TEXT("turn"), Bool(Line, TEXT("turn")));
		}
		int64 Left = Int(*Piece, TEXT("count"));
		if (!Legacy && !Bool(Line,TEXT("separate")) && !WorldPlacement && !Pickup && !Linked(*Piece) && Cap > 1 && Bool(*B, TEXT("joins"), true) && !Piece->HasField(TEXT("inner")) && !Bool(*Piece, TEXT("locked")))
		{
			for (const auto& Receiver : Ordered(Stacks))
			{
				auto& S = Ensure(Stacks, Receiver);
				bool Eligible;
				if (Str(S, TEXT("container")) != Destination || Str(S, TEXT("item")) != Str(*Piece, TEXT("item"))
					|| (Explicit && Int(S, TEXT("slot"), -1) != Requested) || S.HasField(TEXT("inner")) || Bool(S, TEXT("locked"))
					|| Int(S, TEXT("count")) >= Cap || !Free(S) || !Difference(D,S,*Piece,TEXT("stack"),Eligible).IsEmpty()) continue;
				const int64 Add = FMath::Min(Cap - Int(S, TEXT("count")), Left);
				FList Lots = Arr(S, TEXT("lots"));
				Lots.Append(Cut(*Piece, Add));
				S.SetArrayField(TEXT("lots"), Lots);
				S.SetNumberField(TEXT("count"), Int(S, TEXT("count")) + Add);
				Changed(S);
				Touch(S);
				if (!Record(Receiver,Add)) return false;
				Left -= Add;
				C.Output->SetStringField(TEXT("stack"), Receiver);
				if (!Left) { FollowMerge(Key,Receiver,Destination); return true; }
			}
		}
		if (Left > Cap * 4096 || (Explicit && Left > Cap)) return C.Fail(TEXT("no_room"));
		while (Left)
		{
			if (Key.IsEmpty()) Key = Next();
			if (Stacks.HasField(Key)) return C.Fail(TEXT("duplicate_stack"));
			const int64 Units = FMath::Min(Left, Cap);
			auto Part = Clone(*Piece);
			Part->SetNumberField(TEXT("count"), Units);
			Part->SetArrayField(TEXT("lots"), Cut(*Piece, Units));
			Touch(*Part);
			if (!Record(Key,Units)) return false;
			Stacks.SetObjectField(Key, Part);
			C.Output->SetStringField(TEXT("stack"), Key);
			Key.Reset();
			Left -= Units;
		}
		return true;
	}
	bool Give(const FJsonObject& A, int64 Start, bool Internal = false, bool Earned = false)
	{
		const auto Item = Str(A, TEXT("item")), Key = Str(A, TEXT("stack"));
		const auto* D = Obj(Catalog, Item);
		if (!D) return C.Fail(TEXT("not_known"));
		if (!Internal && !Access(Str(A, TEXT("to")), A)) return false;
		if (!Internal && !Earned && Bool(*D,TEXT("retired"))) return C.Fail(TEXT("retired_item"));
		if (!OptionalIds(A, {TEXT("stack"),TEXT("variant"),TEXT("provenance"),TEXT("bound")}) || !Shape(A) || !OptionalFields(A, EJson::Number, {TEXT("quality")}) || !OptionalFields(A, EJson::Object, {TEXT("state")})
			|| !OptionalFields(A, EJson::Boolean, {TEXT("turn")})) return C.Fail(TEXT("bad_grant"));
		if ((!Key.IsEmpty() && (!Id(Key) || Stacks.HasField(Key))) || !CountValid(A)
			|| (A.HasField(TEXT("cost")) && (Int(A, TEXT("cost"), -1) < 0 || Int(A, TEXT("cost")) > 1000000000))) return C.Fail(TEXT("bad_grant"));
		const int64 Count = Int(A, TEXT("count"), 1);
		auto S = MakeShared<FJsonObject>(), Lot = MakeShared<FJsonObject>();
		State.SetNumberField(TEXT("created"), Int(State, TEXT("created")) + 1);
		S->SetNumberField(TEXT("birth"), Int(State, TEXT("created")));
		S->SetStringField(TEXT("item"), Item);
		for (const auto* K : {TEXT("variant"),TEXT("provenance"),TEXT("bound"),TEXT("cost_shape")})
			if (A.HasField(K)) S->SetField(K,A.TryGetField(K));
		S->SetNumberField(TEXT("count"), Count);
		S->SetNumberField(TEXT("quality"), Num(A, TEXT("quality")));
		if (const auto* Data = Obj(A, TEXT("state"))) S->SetObjectField(TEXT("state"), Clone(*Data));
		if (D->HasField(TEXT("lasts"))) S->SetNumberField(TEXT("expires"), Start + Int(*D, TEXT("lasts")));
		Lot->SetNumberField(TEXT("units"), Count);
		Lot->SetNumberField(TEXT("end"), Count);
		Lot->SetStringField(TEXT("origin"), C.Request);
		Lot->SetNumberField(TEXT("birth"),Int(*S,TEXT("birth")));
		if (A.HasField(TEXT("cost"))) Lot->SetNumberField(TEXT("cost"), Int(A, TEXT("cost")));
		S->SetArrayField(TEXT("lots"), FList{MakeShared<FJsonValueObject>(Lot)});
		return Place(S, Str(A, TEXT("to")), Key, A);
	}

	bool Move(const FJsonObject& A, FList* Trace = nullptr)
	{
		if (A.HasField(TEXT("planned_for")) && (Str(A,TEXT("planned_for"))!=C.Issuer || !Obj(A,TEXT("observed")))) return C.Fail(TEXT("access_denied"));
		struct FMove { FString Key; FRow Piece; FRow Line; };
		TArray<FMove> Moves;
		FList Lines = Arr(A, TEXT("moves"));
		if (!A.HasField(TEXT("moves"))) Lines.Add(MakeShared<FJsonValueObject>(Clone(A)));
		if (!OptionalFields(A,EJson::Boolean,{TEXT("ordered")}) || !Lines.Num() || Lines.Num() > 128) return C.Fail(TEXT("bad_move"));
		TSet<FString> Moving, Affected;
		for (const auto& V : Lines)
		{
			if (V->Type != EJson::Object) return C.Fail(TEXT("bad_move"));
			const auto& L = *V->AsObject();
			const FString Key = Str(L, TEXT("stack"));
			const auto* S = Obj(Stacks, Key);
			if (!S || Str(*S, TEXT("container")) != Str(L, TEXT("from")) || Moving.Contains(Key)
				|| (L.HasField(TEXT("revision")) && Int(*S, TEXT("revision")) != Int(L, TEXT("revision"), -1))) return C.Fail(TEXT("moved_on"));
			if (!Free(*S) || !CountValid(L) || Int(L, TEXT("count")) > Int(*S, TEXT("count"))) return C.Fail(TEXT("not_free"));
			if (S->HasField(TEXT("spawn")) != L.HasField(TEXT("spawn")) || Int(L,TEXT("spawn")) != Int(*S,TEXT("spawn"))) return C.Fail(TEXT("stale_spawn"));
			if ((L.HasField(TEXT("birth")) && Int(L,TEXT("birth")) != Int(*S,TEXT("birth"))) ||
				(L.HasField(TEXT("custody")) && Int(L,TEXT("custody"),-1) != Int(*S,TEXT("custody")))) return C.Fail(TEXT("moved_on"));
			if ((S->HasField(TEXT("spawn")) || (Obj(Bags,Str(L,TEXT("to"))) && Bool(*Obj(Bags,Str(L,TEXT("to"))),TEXT("world"))))
				&& Int(L,TEXT("count"),Int(*S,TEXT("count"))) != Int(*S,TEXT("count"))) return C.Fail(TEXT("whole_only"));
			Moving.Add(Key);
			for (const auto& End : {Str(L, TEXT("from")), Str(L, TEXT("to"))})
			{
				TArray<FString> Chain;
				if (!Access(End, A)) return false;
				if (!Path(End, Chain)) return C.Fail(TEXT("invalid_tree"));
				for (const auto& Bag : Chain) Affected.Add(Bag);
			}
		}
		for (const auto& V : Lines)
		{
			const auto& L = *V->AsObject();
			const FString Key = Str(L, TEXT("stack"));
			auto& S = Ensure(Stacks, Key);
			if (Affected.Contains(Str(S, TEXT("inner")))) return C.Fail(TEXT("moving_interior"));
			const int64 Count = Int(L, TEXT("count"), Int(S, TEXT("count")));
			if (Str(L,TEXT("from")) != Str(L,TEXT("to"))) Leaving(S);
			auto Piece = Clone(S);
			const bool Whole = Count == Int(S, TEXT("count"));
			if (Whole) Stacks.RemoveField(Key);
			else
			{
				if (!SplitLinks(C,*Piece)) return false;
				Piece->SetBoolField(TEXT("locked"),false);
				Piece->SetArrayField(TEXT("lots"), Cut(S, Count));
				Piece->SetNumberField(TEXT("count"), Count);
				S.SetNumberField(TEXT("count"), Int(S, TEXT("count")) - Count);
				Changed(S);
				Touch(S);
			}
			Moves.Add(FMove{Whole ? Key : FString(), Piece, Clone(L)});
		}
		auto Anchored=[](const FMove& M){return M.Line->HasField(TEXT("slot")) || M.Line->HasField(TEXT("slot_name"));};
		Moves.StableSort([&](const FMove& A1, const FMove& A2){ return Anchored(A1) && !Anchored(A2); });
		int32 Priority = 0;
		for (const auto& M : Moves)
		{
			if (Bool(A,TEXT("ordered")) && !Anchored(M)) M.Piece->SetNumberField(TEXT("order"),++Priority);
			if (!Place(M.Piece, Str(*M.Line, TEXT("to")), M.Key, *M.Line, Trace)) return false;
		}
		return true;
	}

	bool RootsFor(const FJsonObject& A, TArray<FString>& Roots) const
	{
		if (A.HasField(TEXT("roots")))
		{
			if (A.HasField(TEXT("from"))) return C.Fail(TEXT("bad_roots"));
			if (Arr(A, TEXT("roots")).IsEmpty() || Arr(A, TEXT("roots")).Num() > 32) return C.Fail(TEXT("bad_roots"));
			for (const auto& V : Arr(A, TEXT("roots")))
			{
				if (V->Type != EJson::String || !Id(V->AsString())) return C.Fail(TEXT("bad_roots"));
				Roots.AddUnique(V->AsString());
			}
		}
		else Roots.Add(Str(A, TEXT("from")));
		for (const auto& Root : Roots)
		{
			if (!Access(Root,A,C.Operation == TEXT("item_count") || C.Operation == TEXT("item_weight") || C.Operation == TEXT("item_tagged") ||
				C.Operation == TEXT("item_quote") || C.Operation == TEXT("item_job_quote"))) return false;
			if (Owner(Root) != Owner(Roots[0])) return C.Fail(TEXT("mixed_owners"));
		}
		return true;
	}
	bool Matches(const FJsonObject& P, const FString& Key, const FJsonObject& S) const
	{
		if (P.HasField(TEXT("stack")) && Str(P,TEXT("stack")) != Key) return false;
		for (const auto* K : {TEXT("item"),TEXT("quality"),TEXT("variant"),TEXT("provenance"),TEXT("bound"),TEXT("state"),TEXT("revision"),TEXT("custody"),TEXT("birth"),TEXT("cost_shape"),TEXT("container"),TEXT("spawn")})
			if (P.HasField(K) && !SameField(P,S,K)) return false;
		if (P.HasField(TEXT("unbound")) && Bool(P,TEXT("unbound")) == S.HasField(TEXT("bound"))) return false;
		if (P.HasField(TEXT("owner")) && Str(P,TEXT("owner")) != Owner(Str(S,TEXT("container")))) return false;
		if (P.HasField(TEXT("any")) && !Includes(Arr(P,TEXT("any")),Str(S,TEXT("item")))) return false;
		if (P.HasField(TEXT("tag")) && !Includes(Arr(*Obj(Catalog,Str(S,TEXT("item"))),TEXT("tags")),Str(P,TEXT("tag")))) return false;
		if (const auto* Traits = Obj(P,TEXT("traits")))
		{
			const auto* Payload = Obj(S,TEXT("state"));
			if (!Payload) return false;
			for (const auto& T : Traits->Values)
				if (!SameField(*Traits,*Payload,T.Key)) return false;
		}
		return true;
	}
	// Reuse the assignment for quotes, payment and reservations. A row records
	// the observed physical incarnation, never just a definition and amount.
	bool Allocate(const FJsonObject& A, FList& Selection)
	{
		FList Price = Arr(A, TEXT("price"));
		if (!A.HasField(TEXT("price"))) Price.Add(MakeShared<FJsonValueObject>(Clone(A)));
		TArray<FString> Supply, Roots;
		if (!RootsFor(A,Roots)) return false;
		TMap<FString,int32> Priority;
		if (Price.IsEmpty() || Price.Num() > 64) return C.Fail(TEXT("price_limit"));
		for (const auto& V : Price)
			if (V->Type != EJson::Object || !CountValid(*V->AsObject()) || !Selector(*V->AsObject(),true)) return C.Fail(TEXT("bad_price"));
		// The flow visits high numbered demand vertices first. Keep exact
		// instances ahead of substitutions without losing residual paths.
		Price.StableSort([](const auto& L, const auto& R)
		{
			return !L->AsObject()->HasField(TEXT("stack")) && R->AsObject()->HasField(TEXT("stack"));
		});
		for (const auto& Key : Ordered(Stacks))
		{
			const auto& S = *Obj(Stacks, Key);
			const int32 Rank = Roots.IndexOfByPredicate([&](const FString& Root) { return Descends(S, Root); });
			if (!S.HasField(TEXT("inner")) && Rank >= 0 && Free(S) && !Bool(S, TEXT("locked")))
			{
				if (Price.Num() > 1 && !Price.ContainsByPredicate([&](const auto& V){ return Matches(*V->AsObject(),Key,S); })) continue;
				Priority.Add(Key, Rank);
				Supply.Add(Key);
			}
		}
		Supply.StableSort([&](const FString& X, const FString& Y)
		{
			const auto& L = *Obj(Stacks, X);
			const auto& R = *Obj(Stacks, Y);
			const auto LX = Int(L, TEXT("expires"), MAX_int64), RX = Int(R, TEXT("expires"), MAX_int64);
			if (LX != RX) return LX < RX;
			if (Priority[X] != Priority[Y]) return Priority[X] < Priority[Y];
			return Int(L, TEXT("slot")) < Int(R, TEXT("slot"));
		});
		const int32 Last = Price.Num() + Supply.Num() + 1;
		const bool Single = Price.Num() == 1;
		if (Single ? Supply.Num() > 4096 : Last > 512) return C.Fail(TEXT("price_limit"));
		// A single demand has no competing choices. Consume its ordered prefix
		// directly so a full storage room never needs a quadratic flow matrix.
		TArray<int32> Capacity;
		Capacity.SetNumZeroed(Single ? Supply.Num() : (Last + 1) * (Last + 1));
		auto Edge = [&](int32 X, int32 Y) -> int32& { return Capacity[X * (Last + 1) + Y]; };
		int32 Required = 0;
		for (int32 I = 0; I < Price.Num(); ++I)
		{
			const auto& P = *Price[I]->AsObject();
			const int32 Units = Int(P, TEXT("count"), 1);
			Required += Units;
			if (!Single) Edge(0, I + 1) = Units;
			for (int32 J = 0; J < Supply.Num(); ++J)
			{
				const auto& S = *Obj(Stacks, Supply[J]);
				if (!Matches(P,Supply[J],S) || (S.HasField(TEXT("spawn")) && (!P.HasField(TEXT("spawn")) || !P.HasField(TEXT("stack"))))) continue;
				if (Single)
				{
					Capacity[J] = FMath::Min<int64>(Required, Int(S, TEXT("count")));
					Required -= Capacity[J];
					if (!Required) break;
					continue;
				}
				Edge(I + 1, Last - J - 1) = Int(S, TEXT("count"));
				Edge(Last - J - 1, Last) = Int(S, TEXT("count"));
			}
		}
		if (Single && Required) return C.Fail(TEXT("missing"));
		while (Required > 0)
		{
			TArray<int32> Prev, Queue{0};
			Prev.Init(-1, Last + 1);
			for (int32 K = 0; K < Queue.Num() && Prev[Last] < 0; ++K)
			{
				const int32 X = Queue[K];
				for (int32 Y = Last; Y > 0; --Y)
					if (Prev[Y] < 0 && Edge(X, Y) > 0) { Prev[Y] = X; Queue.Add(Y); }
			}
			if (Prev[Last] < 0) return C.Fail(TEXT("missing"));
			int32 N = Required;
			for (int32 Y = Last; Y; Y = Prev[Y]) N = FMath::Min(N, Edge(Prev[Y], Y));
			for (int32 Y = Last; Y; Y = Prev[Y]) { Edge(Prev[Y], Y) -= N; Edge(Y, Prev[Y]) += N; }
			Required -= N;
		}
		for (int32 J = 0; J < Supply.Num(); ++J)
		{
			const int32 Count = Single ? Capacity[J] : Edge(Last, Last - J - 1);
			if (!Count) continue;
			const auto& S = *Obj(Stacks,Supply[J]);
			auto Line = MakeShared<FJsonObject>();
			Line->SetStringField(TEXT("stack"),Supply[J]);
			Line->SetNumberField(TEXT("count"),Count);
			for (const auto* K : {TEXT("birth"),TEXT("revision"),TEXT("custody"),TEXT("item"),TEXT("container"),TEXT("spawn")})
				if (S.HasField(K)) Line->SetField(K,S.TryGetField(K));
			Selection.Add(MakeShared<FJsonValueObject>(Line));
		}
		if (A.HasField(TEXT("selection")))
		{
			const auto& Expected = Arr(A,TEXT("selection"));
			if (Expected.Num() != Selection.Num()) return C.Fail(TEXT("stale_selection"));
			for (int32 I=0; I<Selection.Num(); ++I)
				if (Expected[I]->Type != EJson::Object ||
					!Json(*Expected[I]->AsObject()).Equals(Json(*Selection[I]->AsObject()),ESearchCase::CaseSensitive))
					return C.Fail(TEXT("stale_selection"));
		}
		return true;
	}
	bool Take(const FJsonObject& A, FList* Escrow = nullptr)
	{
		FList Selection;
		if (!Allocate(A,Selection)) return false;
		for (const auto& V : Selection)
		{
			const auto& Line = *V->AsObject();
			const auto Key = Str(Line,TEXT("stack"));
			auto& S = Ensure(Stacks,Key);
			const auto Count = Int(Line,TEXT("count"));
			const bool Whole = Count == Int(S,TEXT("count"));
			if (Escrow)
			{
				if (Linked(S) || Owner(Str(S,TEXT("container"))) != C.Issuer || S.HasField(TEXT("spawn")) || S.HasField(TEXT("expires"))) return C.Fail(TEXT("invalid_fee"));
				auto Row = MakeShared<FJsonObject>(), Copy = Clone(S);
				Copy->SetNumberField(TEXT("count"),Count);
				Copy->SetArrayField(TEXT("lots"),Cut(S,Count));
				Cost(*Copy);
				Row->SetObjectField(TEXT("piece"),Copy);
				if (Whole) Row->SetStringField(TEXT("stack"),Key);
				Escrow->Add(MakeShared<FJsonValueObject>(Row));
			}
			if (Whole) Stacks.RemoveField(Key);
			else
			{
				if (!Escrow) Cut(S,Count);
				S.SetNumberField(TEXT("count"),Int(S,TEXT("count"))-Count);
				Changed(S);
				Touch(S);
			}
		}
		C.Output->SetArrayField(TEXT("selection"),Selection);
		return true;
	}
};


static bool CheckProviders(FESGContext& C, const FList& Requests)
{
	if (Requests.IsEmpty()) return true;
	TGuardValue<FRow> Save(C.Output,C.Output);
	FJsonObject Check;
	Check.SetArrayField(TEXT("item_grants"),Requests);
	return C.Run(TEXT("effect_check"),Check);
}

static bool ValidateDefinition(FStore& S, const FJsonObject& A)
{
	auto& C=S.C;
	const auto ID = Str(A, TEXT("item"));
	if (!Id(ID) || Num(A, TEXT("weight")) < 0 || !OptionalFields(A, EJson::Number, {TEXT("weight")})
		|| !OptionalFields(A,EJson::Boolean,{TEXT("retired")})
		|| !Identity(A) || !IdList(A,TEXT("pins")) || !OptionalFields(A,EJson::Boolean,{TEXT("portable"),TEXT("slotless")}) ||
		(A.HasField(TEXT("stays")) && Str(A,TEXT("stays"))!=TEXT("free") && Str(A,TEXT("stays"))!=TEXT("owner") && Str(A,TEXT("stays"))!=TEXT("container")) ||
		(Bool(A,TEXT("slotless")) && (A.HasField(TEXT("width")) || A.HasField(TEXT("height")) || Bool(A,TEXT("rotate")) || A.HasField(TEXT("also_fills")))) || !IdList(A, TEXT("tags")) || !IdList(A, TEXT("also_fills")) || !OptionalFields(A, EJson::Boolean, {TEXT("rotate"), TEXT("bind")})
		|| !OptionalFields(A, EJson::Array, {TEXT("gives"), TEXT("use")}) || !OptionalIds(A, {TEXT("turns_into")})) return C.Fail(TEXT("invalid_item"));
	for (const auto& K : {TEXT("max_stack"), TEXT("width"), TEXT("height"), TEXT("lasts"), TEXT("most_owned")})
		if (A.HasField(K) && (Int(A, K) < 1 || Int(A, K) > 2147483647)) return C.Fail(TEXT("invalid_item"));
	if (Int(A, TEXT("width")) > 64 || Int(A, TEXT("height")) > 64 || Int(A, TEXT("max_stack")) > 1000000) return C.Fail(TEXT("invalid_item"));
	if (A.HasField(TEXT("turns_into")) && (!A.HasField(TEXT("lasts")) || !S.Catalog.HasField(Str(A, TEXT("turns_into"))))) return C.Fail(TEXT("invalid_conversion"));
	TSet<FString> Names;
	for (const auto& V : Arr(A, TEXT("gives")))
	{
		if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_grant"));
		const auto& Grant = *V->AsObject();
		const FString Key = Str(Grant,TEXT("as"),Str(Grant,TEXT("effect")));
		if (!OptionalIds(Grant,{TEXT("as")}) || !OptionalFields(Grant,EJson::Boolean,{TEXT("inherit")}) || !OptionalFields(Grant,EJson::Object,{TEXT("inputs"),TEXT("inputs_from")}) ||
			!OptionalFields(Grant,EJson::Number,{TEXT("level"),TEXT("copies")}) ||
			(Grant.HasField(TEXT("level_from")) && (Grant.HasField(TEXT("level")) || Str(Grant,TEXT("level_from"))!=TEXT("quality"))) ||
			(Grant.HasField(TEXT("copies_from")) && (Grant.HasField(TEXT("copies")) || Str(Grant,TEXT("copies_from"))!=TEXT("count"))) || !Id(Key) || Names.Contains(Key) || !Id(Str(Grant, TEXT("effect"))) || !IdList(Grant, TEXT("in")) || ESG::OwnerOf(TEXT("effect_apply")).IsEmpty())
			return C.Fail(TEXT("invalid_grant"));
		if (const auto* Map = Obj(Grant,TEXT("inputs_from")))
			for (const auto& Pair : Map->Values)
				if (!Id(Pair.Key) || !Id(Str(*Map,Pair.Key))) return C.Fail(TEXT("invalid_grant"));
		Names.Add(Key);
	}
	if (!CheckProviders(C,Arr(A,TEXT("gives")))) return false;
	for (const auto& V : Arr(A, TEXT("use")))
		if (V->Type != EJson::Object || ESG::OwnerOf(Str(*V->AsObject(), TEXT("do"))).IsEmpty()) return C.Fail(TEXT("invalid_action"));
	return true;
}
static bool Define(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto ID=Str(A,TEXT("item"));
	if (S.Catalog.HasField(ID) || A.HasField(TEXT("retired"))) return C.Fail(TEXT("invalid_item"));
	if (!ValidateDefinition(S,A)) return false;
	S.Catalog.SetObjectField(ID, Clone(A));
	return true;
}
static bool Finish(FStore& S, const FString& Event, const FJsonObject& A);
static bool AttachmentInfo(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto* Stack = Obj(S.Stacks,Str(A,TEXT("stack")));
	const auto Slot = Str(A,TEXT("slot"));
	if (!Stack || !Id(Slot) || !S.Access(Str(*Stack,TEXT("container")),A,true)) return C.Fail(TEXT("access_denied"));
	const auto* Links = Obj(*Stack,TEXT("links"));
	const auto Key = Links ? Str(*Links,Slot) : FString();
	const auto* Payload = Obj(Ensure(S.State,TEXT("payloads")),Key);
	TArray<FString> Chain;
	if (!Payload || !S.Path(Str(*Stack,TEXT("container")),Chain)) return C.Fail(TEXT("access_denied"));
	const auto& Root = *Obj(S.Bags,Chain.Last());
	if (Str(Root,TEXT("owner")) != C.Issuer && !(Bool(Root,TEXT("shared")) && Bool(*Payload,TEXT("viewers")))) return C.Fail(TEXT("access_denied"));
	if (Bool(Root,TEXT("shared")))
	{
		// Access already verified this viewer's token. Never expose another viewer's grant.
		const auto* Tokens = Obj(Root,TEXT("access"));
		const auto* Grant = Tokens ? Obj(*Tokens,C.Issuer) : nullptr;
		if (!Grant) return C.Fail(TEXT("access_denied"));
		C.Output->SetNumberField(TEXT("until"),Int(*Grant,TEXT("until")));
	}
	for (const auto* Name : {TEXT("revision"),TEXT("birth"),TEXT("custody")})
	{
		if (A.HasField(Name) && Int(A,Name,-1) != Int(*Stack,Name)) return C.Fail(TEXT("stale_attachment"));
		C.Output->SetNumberField(Name,Int(*Stack,Name));
	}
	if ((A.HasField(TEXT("base")) && Int(A,TEXT("base")) != Int(*Payload,TEXT("base"))) ||
		(A.HasField(TEXT("key")) && !Str(A,TEXT("key")).Equals(Key,ESearchCase::CaseSensitive))) return C.Fail(TEXT("stale_attachment"));
	for (const auto* Name : {TEXT("base"),TEXT("kind"),TEXT("digest"),TEXT("size")}) C.Output->SetField(Name,Payload->TryGetField(Name));
	C.Output->SetStringField(TEXT("key"),Key);
	C.Output->SetStringField(TEXT("root"),Chain.Last());
	C.Output->SetBoolField(TEXT("value"),true);
	return true;
}

static bool AttachmentPut(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto StackKey = Str(A,TEXT("stack")), Slot = Str(A,TEXT("slot"));
	if (!C.ExtraWrites || !C.bResolvedIntent || !Obj(S.Stacks,StackKey) || !Id(Slot) || !Id(Str(A,TEXT("kind"))) ||
		!OptionalFields(A,EJson::Boolean,{TEXT("viewers"),TEXT("portable"),TEXT("fork")}) || !OptionalIds(A,{TEXT("split")}) ||
		!OptionalIntegers(A,{TEXT("retention")},0,MAX_int32)) return C.Fail(TEXT("invalid_attachment"));
	auto& Stack = Ensure(S.Stacks,StackKey);
	const auto Container = Str(Stack,TEXT("container"));
	if (!S.Access(Container,A) || S.Owner(Container) != C.Issuer || !S.Free(Stack) || Bool(Stack,TEXT("locked"))) return C.Fail(TEXT("access_denied"));
	for (const auto* Name : {TEXT("birth"),TEXT("revision"),TEXT("custody")})
		if (Int(A,Name,-1) != Int(Stack,Name)) return C.Fail(TEXT("stale_attachment"));
	auto& Links = Ensure(Stack,TEXT("links"));
	auto& Payloads = Ensure(S.State,TEXT("payloads"));
	const auto Previous = Str(Links,Slot);
	const auto* Old = Obj(Payloads,Previous);
	const int64 Base = Int(A,TEXT("base"),-1);
	if (Base != (Old ? Int(*Old,TEXT("base")) : 0) || (!Previous.IsEmpty() && !Old)) return C.Fail(TEXT("stale_attachment"));
	if (!Old && Links.Values.Num() >= 16) return C.Fail(TEXT("attachment_limit"));
	if (Old && Int(*Old,TEXT("references")) > 1 && !Bool(A,TEXT("fork"))) return C.Fail(TEXT("shared_attachment"));
	const auto Policy = Str(A,TEXT("split"),Old ? Str(*Old,TEXT("split")) : FString(TEXT("refuse")));
	if (Policy != TEXT("share") && Policy != TEXT("copy") && Policy != TEXT("refuse")) return C.Fail(TEXT("invalid_attachment"));
	TArray<uint8> Bytes;
	if (!FBase64::Decode(Str(A,TEXT("data")),Bytes) || Bytes.IsEmpty() || Bytes.Num() > FESQLAttachmentStore::MaxBytes ||
		!LexToString(FBlake3::HashBuffer(Bytes.GetData(),Bytes.Num())).Equals(Str(A,TEXT("digest")),ESearchCase::CaseSensitive))
		return C.Fail(TEXT("invalid_attachment"));
	const auto Key = !Old || Bool(A,TEXT("fork")) ? NewPayload(C) : Previous;
	const int64 Prior = Key == Previous ? Base : 0;
	auto Data = Old ? Clone(*Old) : MakeShared<FJsonObject>();
	Data->SetNumberField(TEXT("base"),Prior+1);
	Data->SetStringField(TEXT("kind"),Str(A,TEXT("kind")));
	Data->SetStringField(TEXT("digest"),Str(A,TEXT("digest")));
	Data->SetNumberField(TEXT("size"),Bytes.Num());
	Data->SetStringField(TEXT("split"),Policy);
	for (const auto* Name : {TEXT("viewers"),TEXT("portable"),TEXT("retention")}) if (A.HasField(Name)) Data->SetField(Name,A.TryGetField(Name));
	if (!FESQLAttachmentStore::AppendPut(*C.ExtraWrites,Key,Prior,MoveTemp(Bytes))) return C.Fail(TEXT("invalid_attachment"));
	Payloads.SetObjectField(Key,Data);
	Links.SetStringField(Slot,Key);
	Changed(Stack);
	Touch(Stack);
	C.Output->SetStringField(TEXT("key"),Key);
	C.Output->SetNumberField(TEXT("base"),Prior+1);
	C.Output->SetNumberField(TEXT("revision"),Int(Stack,TEXT("revision")));
	FJsonObject Notice;
	Notice.SetStringField(TEXT("stack"),StackKey);
	Notice.SetStringField(TEXT("slot"),Slot);
	return Finish(S,TEXT("item_attachment_changed"),Notice);
}

static bool AttachmentCollect(FESGContext& C, const FJsonObject& A)
{
	if (!C.ExtraWrites || C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
	const auto Key = Str(A,TEXT("key"));
	auto& Payloads = Ensure(C.State(TEXT("items")),TEXT("payloads"));
	const auto* Payload = Obj(Payloads,Key);
	if (!Payload || Int(*Payload,TEXT("base")) != Int(A,TEXT("base"))) return C.Fail(TEXT("stale_attachment"));
	if (Int(*Payload,TEXT("references")) || C.Now < Int(*Payload,TEXT("retire_at"),MAX_int64)) return C.Fail(TEXT("attachment_retained"));
	auto& Delete = C.ExtraWrites->Statements.AddDefaulted_GetRef();
	Delete.Sql = TEXT("DELETE FROM main.sql_attachment_index WHERE attachment_key=:key AND revision=:base");
	Delete.Parameters.Add(TEXT("key"),FESQLValue::Text(Key));
	Delete.Parameters.Add(TEXT("base"),FESQLValue::Integer(Int(*Payload,TEXT("base"))));
	Delete.ExpectedChanges = 1;
	Delete.RefusalReason = TEXT("stale_attachment");
	Payloads.RemoveField(Key);
	C.Emit(TEXT("item_attachment_retired"),A);
	return true;
}

static bool ExportCheck(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	TArray<FString> Roots;
	if (!S.RootsFor(A,Roots)) return false;
	for (const auto& Root : Roots)
		if (S.Owner(Root) != C.Issuer || Obj(S.Bags,Root)->HasField(TEXT("parent")) || Bool(*Obj(S.Bags,Root),TEXT("world")))
			return C.Fail(TEXT("access_denied"));
	for (const auto* Family : {TEXT("jobs"),TEXT("attempts")})
		for (const auto& Pair : Ensure(S.State,Family).Values)
		{
			const auto& Record = *Pair.Value->AsObject();
			const auto Status = Str(Record,TEXT("status"));
			if (Str(Record,TEXT("issuer")) == C.Issuer && (Status==TEXT("active") || Status==TEXT("pending") || Status==TEXT("claim") || Status==TEXT("refund_due")))
				return C.Fail(TEXT("outstanding_claim"));
		}
	FList Items, Payloads, Pins, Grants;
	TSet<FString> Selected, Seen;
	for (const auto& Name : Ordered(S.Stacks))
	{
		const auto& Stack = *Obj(S.Stacks,Name);
		if (!Roots.ContainsByPredicate([&](const FString& Root){ return S.Descends(Stack,Root); })) continue;
		const auto& D = *Obj(S.Catalog,Str(Stack,TEXT("item")));
		if (!S.Free(Stack) || !Bool(D,TEXT("portable"),true) || Stack.HasField(TEXT("confined"))) return C.Fail(TEXT("excluded_cargo"));
		Selected.Add(Name);
		Items.Add(MakeShared<FJsonValueString>(Name));
		if (const auto* Links = Obj(Stack,TEXT("links")))
			for (const auto& Slot : Ordered(*Links))
			{
				const auto Key = Str(*Links,Slot);
				const auto* P = Obj(Ensure(S.State,TEXT("payloads")),Key);
				if (!P || !Bool(*P,TEXT("portable"))) return C.Fail(TEXT("excluded_attachment"));
				if (Seen.Contains(Key)) continue;
				Seen.Add(Key);
				auto Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("key"),Key);
				Entry->SetNumberField(TEXT("base"),Int(*P,TEXT("base")));
				Entry->SetStringField(TEXT("digest"),Str(*P,TEXT("digest")));
				Entry->SetNumberField(TEXT("size"),Int(*P,TEXT("size")));
				Payloads.Add(MakeShared<FJsonValueObject>(Entry));
			}
	}
	for (const auto& Pair : Ensure(S.State,TEXT("pins")).Values)
		if (Selected.Contains(Str(*Pair.Value->AsObject(),TEXT("stack")))) Pins.Add(Pair.Value);
	C.Output->SetBoolField(TEXT("value"),true);
	C.Output->SetArrayField(TEXT("stacks"),Items);
	C.Output->SetArrayField(TEXT("attachments"),Payloads);
	C.Output->SetArrayField(TEXT("pins"),Pins);
	for (const auto& Pair : Ensure(S.State,TEXT("grants")).Values)
	{
		FString Stack, Tail;
		if (Pair.Key.Split(TEXT("/"), &Stack,&Tail) && Selected.Contains(Stack)) Grants.Add(MakeShared<FJsonValueString>(Pair.Key));
	}
	C.Output->SetArrayField(TEXT("grants"),Grants);
	return true;
}

static bool Watch(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("container"));
	TArray<FString> Chain;
	if (!S.Path(Name,Chain) || !S.Access(Name,A,true)) return C.Fail(TEXT("access_denied"));
	const auto& Root = *Obj(S.Bags,Chain.Last());
	if (!Bool(Root,TEXT("shared")) && Str(Root,TEXT("owner")) != C.Issuer) return C.Fail(TEXT("access_denied"));
	const int64 Revision = Int(S.State,TEXT("view_revision"));
	if (!OptionalIntegers(A,{TEXT("limit")},1,64) || !OptionalIntegers(A,{TEXT("offset")},0,MAX_int32) ||
		((Int(A,TEXT("offset")) || A.HasField(TEXT("revision"))) && Int(A,TEXT("revision"),-1) != Revision)) return C.Fail(TEXT("stale_page"));
	const int32 Limit = Int(A,TEXT("limit"),32);
	int32 Total = 0;
	FList Rows;
	for (const auto& Key : Ordered(S.Stacks))
	{
		const auto& Stack = *Obj(S.Stacks,Key);
		if (Str(Stack,TEXT("container")) != Name || Total++ < Int(A,TEXT("offset"))) continue;
		if (Rows.Num() == Limit) continue;
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("stack"),Key);
		for (const auto* Field : {TEXT("item"),TEXT("count"),TEXT("quality"),TEXT("variant"),TEXT("revision"),TEXT("slot"),TEXT("turn"),TEXT("inner"),TEXT("spawn")})
			if (Stack.HasField(Field)) Row->SetField(Field,Stack.TryGetField(Field));
		Row->SetBoolField(TEXT("available"),S.Free(Stack) && !Bool(Stack,TEXT("locked")));
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}
	if (Int(A,TEXT("offset")) > Total) return C.Fail(TEXT("stale_page"));
	C.Output->SetNumberField(TEXT("count"),Total);
	C.Output->SetNumberField(TEXT("revision"),Revision);
	C.Output->SetStringField(TEXT("root"),Chain.Last());
	C.Output->SetStringField(TEXT("container"),Name);
	C.Output->SetNumberField(TEXT("offset"),Int(A,TEXT("offset")));
	if (const auto* Proof = Obj(A,TEXT("access"))) C.Output->SetNumberField(TEXT("generation"),Int(*Proof,Chain.Last()));
	if (Total > Int(A,TEXT("offset"))+Rows.Num()) C.Output->SetNumberField(TEXT("next"),Int(A,TEXT("offset"))+Rows.Num());
	C.Output->SetArrayField(TEXT("rows"),Rows);
	return true;
}

static bool Revoke(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("container")), Viewer = Str(A,TEXT("viewer"));
	const auto* B = Obj(S.Bags,Name);
	if (C.bResolvedIntent || !B || !Bool(*B,TEXT("shared")) || !Id(Viewer)) return C.Fail(TEXT("access_denied"));
	auto& Grants = Ensure(Ensure(S.Bags,Name),TEXT("access"));
	const auto* Existing = Obj(Grants,Viewer);
	if (!Existing || Int(*Existing,TEXT("generation")) != Int(A,TEXT("generation"))) return C.Fail(TEXT("access_expired"));
	Grants.RemoveField(Viewer);
	C.Emit(TEXT("item_access_revoked"),A);
	return true;
}

static bool PinRead(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Owner = Str(A,TEXT("owner"),C.Issuer), Slot = Str(A,TEXT("pin"));
	if (Owner != C.Issuer || !Id(Slot)) return C.Fail(TEXT("access_denied"));
	const auto* Pin = Obj(Ensure(S.State,TEXT("pins")),Owner+TEXT("/")+Slot);
	if (Pin) C.Output = Clone(*Pin);
	C.Output->SetBoolField(TEXT("value"),Pin != nullptr);
	return true;
}

static bool Bag(FESGContext& C, const FJsonObject& A, bool Create)
{
	FStore S(C);
	const auto ID = Str(A, TEXT("container"));
	if (!Id(ID) || S.Bags.HasField(ID) == Create) return C.Fail(TEXT("invalid_container"));
	auto& B = Ensure(S.Bags, ID);
	if (Create)
	{
		if (A.HasField(TEXT("parent")))
		{
			if (A.HasField(TEXT("world"))) return C.Fail(TEXT("invalid_container"));
			const auto Key = Str(A, TEXT("parent"));
			if (!Obj(S.Stacks, Key)) return C.Fail(TEXT("missing"));
			auto& Parent = Ensure(S.Stacks, Key);
			if (!S.Access(Str(Parent,TEXT("container")),A)) return false;
			if (!S.Free(Parent) || Parent.HasField(TEXT("inner")) || Int(Parent, TEXT("count")) != 1) return C.Fail(TEXT("not_free"));
			B.SetStringField(TEXT("parent"), Key);
			Parent.SetStringField(TEXT("inner"), ID);
			Touch(Parent);
		}
		else
		{
			if (!Id(Str(A, TEXT("owner")))) return C.Fail(TEXT("bad_owner"));
			B.SetStringField(TEXT("owner"), Str(A, TEXT("owner")));
			if (!OptionalFields(A,EJson::Boolean,{TEXT("world")})) return C.Fail(TEXT("invalid_container"));
			if (Bool(A,TEXT("world"))) B.SetBoolField(TEXT("world"),true);
			if (A.HasField(TEXT("shared")))
			{
				if (!A.HasTypedField<EJson::Boolean>(TEXT("shared"))) return C.Fail(TEXT("invalid_container"));
				B.SetBoolField(TEXT("shared"), Bool(A, TEXT("shared")));
			}
		}
	}
	if (!Create && !S.Access(ID,A)) return false;
	if (!Create && A.HasField(TEXT("world"))) return C.Fail(TEXT("invalid_container"));
	if (S.Held(ID)) return C.Fail(TEXT("not_free"));
	for (const auto& K : {TEXT("slots"), TEXT("columns"), TEXT("stack_limit")})
		if (A.HasField(K) && (Int(A, K) < 1 || Int(A, K) > 4096)) return C.Fail(TEXT("invalid_limit"));
	if (!OptionalFields(A, EJson::Number, {TEXT("max_weight")}) || !OptionalFields(A, EJson::Boolean, {TEXT("joins"), TEXT("binds")})
		|| !OptionalFields(A, EJson::Array, {TEXT("slot_names")}) || !IdList(A, TEXT("accepts")) || !OptionalIds(A, {TEXT("role")})
		|| Num(A, TEXT("max_weight")) < 0 || Arr(A, TEXT("slot_names")).Num() > 4096) return C.Fail(TEXT("invalid_limit"));
	TSet<FString> Names;
	for (const auto& V : Arr(A, TEXT("slot_names")))
	{
		if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_slot"));
		const auto Name = Str(*V->AsObject(), TEXT("name"));
		if (!Id(Name) || Names.Contains(Name) || !IdList(*V->AsObject(), TEXT("accepts"))) return C.Fail(TEXT("invalid_slot"));
		Names.Add(Name);
	}
	for (const auto& K : {TEXT("slots"), TEXT("columns"), TEXT("stack_limit"), TEXT("max_weight"), TEXT("joins"), TEXT("binds"), TEXT("role"), TEXT("slot_names"), TEXT("accepts")})
		if (A.HasField(K)) B.SetField(K, A.TryGetField(K));
	return Finish(S, TEXT("item_container_changed"), A);
}
static bool AddBag(FESGContext& C, const FJsonObject& A) { return Bag(C, A, true); }
static bool Resize(FESGContext& C, const FJsonObject& A) { return Bag(C, A, false); }
static bool RemoveBag(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Key = Str(A, TEXT("container"));
	const auto* B = Obj(S.Bags, Key);
	if (!B || S.Held(Key)) return C.Fail(TEXT("not_free"));
	if (!S.Access(Key,A)) return false;
	for (const auto& Pair : S.Stacks.Values)
		if (S.Descends(*Pair.Value->AsObject(), Key)) return C.Fail(TEXT("not_empty"));
	if (B->HasField(TEXT("parent")))
	{
		auto& Parent = Ensure(S.Stacks, Str(*B, TEXT("parent")));
		Parent.RemoveField(TEXT("inner"));
		Touch(Parent);
	}
	S.Bags.RemoveField(Key);
	return Finish(S,TEXT("item_container_removed"),A);
}

// Equipment grants carry a stable source even if the inventory is re-sorted.
static bool Finish(FStore& S, const FString& Event, const FJsonObject& A)
{
	if (!S.Settle() || !ReconcileLinks(S.C)) return false;
	S.State.SetNumberField(TEXT("view_revision"),Int(S.State,TEXT("view_revision"))+1);
	auto& C = S.C;
	auto Saved = C.Output;
	auto Next = MakeShared<FJsonObject>();
	FList Retained;
	const bool Repair = C.Operation==TEXT("item_reconcile_grants") || C.Operation==TEXT("item_migrate");
	const auto* Effects = Obj(*C.Root,TEXT("effects"));
	const auto* Live = Effects ? Obj(*Effects,TEXT("live")) : nullptr;
	auto& Prior = Ensure(S.State, TEXT("grants"));
	// A recovery pass uses live handles to rebuild a missing index and
	// withdraws orphaned effects through their owner module.
	if (Repair)
	{
		if (Effects && Obj(*C.Root,TEXT("attributes")))
		{
			FJsonObject Prune;
			Prune.SetBoolField(TEXT("prune_missing"),true);
			if (!C.Run(TEXT("effect_repair_grant"),Prune)) return false;
		}
		Prior.Values.Reset();
		if (Live)
			for (const auto& Handle : Ordered(*Live))
			{
				const auto& Member = *Obj(*Live,Handle);
				if (!Bool(Member,TEXT("equipment_grant"))) continue;
				const auto ID = Str(Member,TEXT("source"))+TEXT("/")+Str(Member,TEXT("grant"))+TEXT("/")+Str(Member,TEXT("owner"));
				if (Prior.HasField(ID)) return C.Fail(TEXT("duplicate_grant"));
				auto& Record = Ensure(Prior,ID);
				for (const auto* Field : {TEXT("owner"),TEXT("handle"),TEXT("generation"),TEXT("revision")})
					if (Member.HasField(Field)) Record.SetField(Field,Member.TryGetField(Field));
			}
	}
	TMap<FString,FRow> Wanted;
	TArray<FString> Order;
	for (const auto& Key : Ordered(S.Stacks))
	{
		const auto& Stack = *Obj(S.Stacks, Key);
		const auto& D = *Obj(S.Catalog, Str(Stack, TEXT("item")));
		const auto BagKey = Str(Stack, TEXT("container"));
		for (const auto& V : Arr(D, TEXT("gives")))
		{
			if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_grant"));
			const auto& Grant = *V->AsObject();
			if (!S.InRole(Key,Grant)) continue;
			const auto Name = Str(Grant,TEXT("as"),Str(Grant,TEXT("effect")));
			if (!Id(Name)) return C.Fail(TEXT("invalid_grant"));
			const auto OwnerID = S.Owner(BagKey), ID = Key + TEXT("/") + Name + TEXT("/") + OwnerID;
			if (Wanted.Contains(ID)) return C.Fail(TEXT("duplicate_grant"));
			auto Call = Clone(Grant);
			if (Grant.HasField(TEXT("level_from"))) Call->SetNumberField(TEXT("level"),Num(Stack,TEXT("quality")));
			if (Grant.HasField(TEXT("copies_from"))) Call->SetNumberField(TEXT("copies"),Int(Stack,TEXT("count")));
			if (const auto* Bindings=Obj(Grant,TEXT("inputs_from")))
			{
				const auto* Data = Obj(Stack,TEXT("state"));
				for (const auto& Pair : Bindings->Values)
				{
					const auto Property = Str(*Bindings,Pair.Key);
					if (!Data || !Data->HasTypedField<EJson::Number>(Property)) return C.Fail(TEXT("missing_grant_input"));
					Ensure(*Call,TEXT("inputs")).SetNumberField(Pair.Key,Num(*Data,Property));
				}
			}
			Call->SetStringField(TEXT("owner"), OwnerID);
			Call->SetStringField(TEXT("source"), Key);
			Call->SetStringField(TEXT("grant"), Name);
			Wanted.Add(ID,Call);
			Order.Add(ID);
		}
	}
	// Only the indexed equipment member may be withdrawn. Release departing
	// sources before admission so a simultaneous swap can reuse a full group.
	for (const auto& ID : Ordered(Prior))
	{
		const auto& Old=*Obj(Prior,ID);
		const auto* M=Live ? Obj(*Live,Str(Old,TEXT("handle"))) : nullptr;
		if (!M) continue;
		if (!Bool(*M,TEXT("equipment_grant")) || Str(*M,TEXT("handle"))!=Str(Old,TEXT("handle")) ||
			Str(*M,TEXT("source"))+TEXT("/")+Str(*M,TEXT("grant"))+TEXT("/")+Str(*M,TEXT("owner"))!=ID)
			return C.Fail(TEXT("grant_conflict"));
		if (const auto* Call=Wanted.Find(ID))
		{
			if (Str(*M,TEXT("effect"))!=Str(**Call,TEXT("effect"))) return C.Fail(TEXT("grant_conflict"));
			Retained.Add(Live->TryGetField(Str(Old,TEXT("handle"))));
		}
		else if (!C.Run(TEXT("effect_remove"),Old)) return false;
	}
	if (!CheckProviders(C,Retained)) return false;
	for (const auto& ID : Order)
	{
		auto& Call=*Wanted.FindChecked(ID);
		const auto* Old=Obj(Prior,ID);
		const auto* M=Old && Live ? Obj(*Live,Str(*Old,TEXT("handle"))) : nullptr;
		FString Operation=TEXT("effect_apply");
		if (M)
		{
			const bool ChangedInputs=Num(*M,TEXT("level"),1)!=Num(Call,TEXT("level"),1) ||
				Num(*M,TEXT("copies"),1)!=Num(Call,TEXT("copies"),1) || !SameField(*M,Call,TEXT("inputs"));
			if (!ChangedInputs && !Repair) { Next->SetObjectField(ID,Clone(*Old)); continue; }
			Operation=ChangedInputs ? TEXT("effect_amend") : TEXT("effect_repair_grant");
			Call.SetStringField(TEXT("handle"),Str(*M,TEXT("handle")));
		}
		if (!C.Run(Operation,Call) || !C.Output->HasField(TEXT("handle"))) return C.Fail(TEXT("invalid_grant"));
		Next->SetObjectField(ID,Clone(*C.Output));
	}
	S.State.SetObjectField(TEXT("grants"), Next);
	C.Output = Saved;
	C.Emit(Event, A);
	return true;
}
static bool ReconcileGrants(FESGContext& C,const FJsonObject& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
	FStore S(C);
	return Finish(S,TEXT("item_grants_reconciled"),A);
}
static bool Session(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Key = Str(A, TEXT("container"));
	const auto* B = Obj(S.Bags, Key);
	if (!B || !Bool(*B, TEXT("shared"))) return C.Fail(TEXT("invalid_container"));
	auto& Bag = Ensure(S.Bags, Key);
	auto& Grants = Ensure(Bag, TEXT("access"));
	if (C.Operation == TEXT("item_close"))
	{
		const auto* Current = Obj(Grants, C.Issuer);
		if (!Current || Int(*Current, TEXT("generation")) != Int(A, TEXT("generation"))) return C.Fail(TEXT("access_expired"));
		Grants.RemoveField(C.Issuer);
		C.Emit(TEXT("item_closed"), A);
		return true;
	}
	if (!OptionalFields(A,EJson::Boolean,{TEXT("read_only")}) || !Bool(A, TEXT("verified")) || Int(A, TEXT("ttl")) < 1 || Int(A, TEXT("ttl")) > MAX_int32) return C.Fail(TEXT("access_denied"));
	auto& Entry = Ensure(Grants, C.Issuer);
	const int64 Generation = Int(S.State, TEXT("access_sequence")) + 1;
	S.State.SetNumberField(TEXT("access_sequence"), Generation);
	Entry.SetNumberField(TEXT("generation"), Generation);
	Entry.SetBoolField(TEXT("read_only"),Bool(A,TEXT("read_only")));
	Entry.SetNumberField(TEXT("until"), C.Now + Int(A, TEXT("ttl")));
	C.Output = Clone(Entry);
	C.Emit(TEXT("item_opened"), A);
	return true;
}
static bool Give(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	return S.Give(A, C.Now) && Finish(S, TEXT("item_given"), A);
}
static bool Move(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	if (!S.Move(A) || !Finish(S,TEXT("item_moved"),A)) return false;
	C.Output->SetNumberField(TEXT("view_revision"),Int(S.State,TEXT("view_revision")));
	return true;
}
static bool Take(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	return S.Take(A) && Finish(S, TEXT("item_taken"), A);
}
static bool Quote(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	FList Selection;
	if (!S.Allocate(A,Selection)) return false;
	C.Output->SetArrayField(TEXT("selection"),Selection);
	C.Output->SetBoolField(TEXT("value"),true);
	return true;
}
static bool Compare(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Policy = Str(A,TEXT("policy"),TEXT("stack"));
	if (!OptionalIds(A,{TEXT("policy")}) || (Policy != TEXT("stack") && Policy != TEXT("restock") && Policy != TEXT("price")) ||
		Int(A,TEXT("version"),A.HasField(TEXT("version")) ? 0 : 1) != 1) return C.Fail(TEXT("invalid_policy"));
	const auto* Left = Obj(S.Stacks,Str(A,TEXT("left")));
	const auto* Right = Obj(S.Stacks,Str(A,TEXT("right")));
	if (!Left || !Right) return C.Fail(TEXT("missing"));
	for (const auto* Side : {Left,Right}) if (!S.Access(Str(*Side,TEXT("container")),A,true)) return false;
	bool Eligible;
	const auto& D = *Obj(S.Catalog,Str(*Left,TEXT("item")));
	auto DifferenceKey = Difference(D,*Left,*Right,Policy,Eligible);
	if (Policy == TEXT("stack") && DifferenceKey.IsEmpty())
	{
		if (Left->HasField(TEXT("spawn")) || Right->HasField(TEXT("spawn"))) DifferenceKey = TEXT("spawn");
		else if (Int(D,TEXT("max_stack"),1) <= 1) DifferenceKey = TEXT("max_stack");
		else if (Left->HasField(TEXT("inner")) || Right->HasField(TEXT("inner"))) DifferenceKey = TEXT("inner");
		else if (Bool(*Left,TEXT("locked")) || Bool(*Right,TEXT("locked"))) DifferenceKey = TEXT("locked");
		else if (!S.Free(*Left) || !S.Free(*Right)) DifferenceKey = TEXT("not_free");
	}
	C.Output->SetStringField(TEXT("policy"),Policy);
	C.Output->SetNumberField(TEXT("version"),1);
	C.Output->SetBoolField(TEXT("eligible"),Eligible);
	C.Output->SetBoolField(TEXT("value"),Eligible && DifferenceKey.IsEmpty());
	if (!DifferenceKey.IsEmpty()) C.Output->SetStringField(TEXT("difference"),DifferenceKey);
	return true;
}
static bool Count(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	if (!A.HasField(TEXT("roots")) && !S.Bags.HasField(Str(A,TEXT("from")))) return C.Fail(TEXT("not_known"));
	TArray<FString> Roots;
	if (!Selector(A,false)) return C.Fail(TEXT("bad_price"));
	if (!S.RootsFor(A,Roots)) return false;
	int64 Total = 0, Available = 0, Reserved = 0;
	double Weight = 0.;
	int64 Earliest = MAX_int64, Ready = MAX_int64;
	FString First, Unblocked;
	for (const auto& Key : Ordered(S.Stacks))
	{
		const auto& Stack = *Obj(S.Stacks,Key);
		if (!Roots.ContainsByPredicate([&](const FString& Root){ return S.Descends(Stack,Root); })) continue;
		Weight += Num(*Obj(S.Catalog,Str(Stack,TEXT("item"))),TEXT("weight")) * Int(Stack,TEXT("count"));
		if (!S.Matches(A,Key,Stack)) continue;
		Total += Int(Stack,TEXT("count"));
		const int64 Deadline = Int(Stack,TEXT("expires"),MAX_int64);
		if (Deadline < Earliest) { Earliest = Deadline; First = Key; }
		if (Deadline < Ready && S.Free(Stack,true) && !Stack.HasField(TEXT("inner"))) { Ready = Deadline; Unblocked = Key; }
		if (Stack.HasField(TEXT("hold")) || S.Held(Str(Stack,TEXT("container")))) Reserved += Int(Stack,TEXT("count"));
		if (S.Free(Stack) && !Stack.HasField(TEXT("inner")) && !Bool(Stack,TEXT("locked"))) Available += Int(Stack,TEXT("count"));
	}
	C.Output->SetNumberField(TEXT("count"),Total);
	C.Output->SetNumberField(TEXT("available"),Available);
	C.Output->SetNumberField(TEXT("reserved"),Reserved);
	// Expose the next deadline and a separately actionable alarm so a held
	// perishable does not suppress later wakeups. A host can schedule the latter.
	auto Alarm = [&](const FString& Field, const FString& Key)
	{
		if (Key.IsEmpty()) return;
		const auto& Stack = *Obj(S.Stacks,Key);
		auto Next = MakeShared<FJsonObject>();
		Next->SetStringField(TEXT("stack"),Key);
		for (const auto* K : {TEXT("expires"),TEXT("birth"),TEXT("custody"),TEXT("spawn")})
			if (Stack.HasField(K)) Next->SetField(K,Stack.TryGetField(K));
		C.Output->SetObjectField(Field,Next);
	};
	Alarm(TEXT("next_expiry"),First);
	Alarm(TEXT("next_unheld_expiry"),Unblocked);
	C.Output->SetNumberField(TEXT("weight"),Weight);
	if (C.Operation == TEXT("item_weight")) C.Output->SetNumberField(TEXT("value"),Weight);
	if (C.Operation == TEXT("item_tagged")) C.Output->SetBoolField(TEXT("value"),Total>0);
	return true;
}
static bool Grants(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const bool Private = C.bResolvedIntent || C.VisibleQuestions;
	if (!OptionalIds(A,{TEXT("owner"),TEXT("stack"),TEXT("grant"),TEXT("effect")})) return C.Fail(TEXT("invalid_grant"));
	if (Private && Str(A,TEXT("owner"),C.Issuer) != C.Issuer) return C.Fail(TEXT("access_denied"));
	const auto& Records = Ensure(S.State, TEXT("grants"));
	const auto* Effects=Obj(*C.Root,TEXT("effects"));
	const auto* Live=Effects ? Obj(*Effects,TEXT("live")) : nullptr;
	int32 Total = 0;
	FList Rows;
	for (const auto& Key : Ordered(Records))
	{
		const auto& Grant = *Obj(Records,Key);
		if (Private && Str(Grant,TEXT("owner")) != C.Issuer) continue;
		if (A.HasField(TEXT("owner")) && Str(A, TEXT("owner")) != Str(Grant, TEXT("owner"))) continue;
		if (A.HasField(TEXT("stack")) && !Key.StartsWith(Str(A, TEXT("stack")) + TEXT("/"))) continue;
		if (A.HasField(TEXT("grant")) && !Key.Contains(TEXT("/") + Str(A, TEXT("grant")) + TEXT("/"))) continue;
		const auto* Member=Live ? Obj(*Live,Str(Grant,TEXT("handle"))) : nullptr;
		if (!Member || !Bool(*Member,TEXT("equipment_grant")) ||
			Key!=Str(*Member,TEXT("source"))+TEXT("/")+Str(*Member,TEXT("grant"))+TEXT("/")+Str(*Member,TEXT("owner")))
			return C.Fail(TEXT("grant_conflict"));
		if (A.HasField(TEXT("effect")) && Str(A,TEXT("effect"))!=Str(*Member,TEXT("effect"))) continue;
		++Total;
		if (Private) continue;
		auto Row=MakeShared<FJsonObject>();
		for (const auto* Field : {TEXT("owner"),TEXT("source"),TEXT("grant"),TEXT("effect")})
			Row->SetStringField(Field,Str(*Member,Field));
		for (const auto* Field : {TEXT("level"),TEXT("copies")})
			Row->SetNumberField(Field,Num(*Member,Field,1));
		if (const auto* Inputs=Obj(*Member,TEXT("inputs"))) Row->SetObjectField(TEXT("inputs"),Clone(*Inputs));
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}
	C.Output->SetNumberField(TEXT("count"), Total);
	if (!Private) C.Output->SetArrayField(TEXT("grants"),MoveTemp(Rows));
	return true;
}
static bool Room(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto BagKey = Str(A, TEXT("to")), Item = Str(A, TEXT("item"));
	const auto* B = Obj(S.Bags, BagKey);
	const auto* D = Obj(S.Catalog, Item);
	if (!B || !D) return C.Fail(TEXT("not_known"));
	if (!S.Access(BagKey, A,true)) return false;
	if (Bool(*D,TEXT("retired"))) return C.Fail(TEXT("retired_item"));
	if (Int(*D, TEXT("width"), 1) != 1 || Int(*D, TEXT("height"), 1) != 1 || B->HasField(TEXT("slot_names"))) return C.Fail(TEXT("needs_plan"));
	if (!OptionalIds(A,{TEXT("bound"),TEXT("variant"),TEXT("provenance")}) || !OptionalFields(A,EJson::Object,{TEXT("state")}) ||
		!OptionalFields(A,EJson::Number,{TEXT("quality")}) || !Shape(A)) return C.Fail(TEXT("bad_grant"));
	auto Example = Clone(A);
	Example->SetNumberField(TEXT("quality"),Num(A,TEXT("quality")));
	if (D->HasField(TEXT("lasts"))) Example->SetNumberField(TEXT("expires"),C.Now+Int(*D,TEXT("lasts")));
	if (!S.BindOnArrival(*Example,*D,BagKey)) return false;
	int64 Units = 0;
	const int64 Limit = FMath::Min(Int(*D, TEXT("max_stack"), 1), Int(*B, TEXT("stack_limit"), 1000000));
	int64 Slots = Int(*B, TEXT("slots"), 4096);
	for (const auto& Pair : S.Stacks.Values)
	{
		const auto& Stack = *Pair.Value->AsObject();
		if (Str(Stack, TEXT("container")) != BagKey) continue;
		TArray<int32> Used;
		FStore::Cells(*B, *Obj(S.Catalog, Str(Stack, TEXT("item"))), Int(Stack, TEXT("slot")), Bool(Stack, TEXT("turn")), Used);
		Slots -= Used.Num();
		bool Eligible;
		if (!Bool(*B,TEXT("world")) && Bool(*B, TEXT("joins"), true) && Str(Stack, TEXT("item")) == Item && S.Free(Stack) && !Stack.HasField(TEXT("inner")) &&
			!Bool(Stack,TEXT("locked")) && Difference(*D,Stack,*Example,TEXT("stack"),Eligible).IsEmpty())
			Units += FMath::Max<int64>(0,Limit - Int(Stack, TEXT("count")));
	}
	Units += Slots * Limit;
	if (Bool(*D,TEXT("slotless"))) Units = 1000000;
	if (B->HasField(TEXT("max_weight")) && Num(*D, TEXT("weight")) > 0)
	{
		const double Free = (Num(*B, TEXT("max_weight")) - Num(*B, TEXT("weight"))) / Num(*D, TEXT("weight"));
		if (Free < Units) Units = FMath::Max<int64>(0, int64(Free));
	}
	if (!Accepts(*B, *D) || S.Held(BagKey)) Units = 0;
	C.Output->SetNumberField(TEXT("count"), Units);
	C.Output->SetBoolField(TEXT("upper_bound"), true);
	return true;
}
struct FPiece { FString ID; FRow Stack; };
static bool SortParts(FStore& S, const FJsonObject& A, TArray<FPiece>& Parts)
{
	auto& C = S.C;
	const auto Key = Str(A, TEXT("container"));
	if (!Obj(S.Bags, Key) || S.Held(Key)) return C.Fail(TEXT("not_free"));
	if (!S.Access(Key, A)) return false;
	for (const auto& ID : Ordered(S.Stacks))
	{
		auto& Stack = Ensure(S.Stacks, ID);
		if (Str(Stack, TEXT("container")) != Key || Stack.HasField(TEXT("spawn")) || Bool(Stack, TEXT("locked")) || !S.Free(Stack) || Stack.HasField(TEXT("inner"))) continue;
		Parts.Add(FPiece{ID, Clone(Stack)});
	}
	const FString Method = Str(A, TEXT("sort"), TEXT("stack"));
	if (!OptionalIds(A,{TEXT("sort")}) || (Method != TEXT("stack") && Method != TEXT("title") && Method != TEXT("quality") && Method != TEXT("value"))) return C.Fail(TEXT("invalid_sort"));
	Parts.StableSort([&](const FPiece& L, const FPiece& R)
	{
		const auto& DL = *Obj(S.Catalog, Str(*L.Stack, TEXT("item")));
		const auto& DR = *Obj(S.Catalog, Str(*R.Stack, TEXT("item")));
		if (Method == TEXT("title")) return Str(DL, TEXT("title"), Str(DL, TEXT("item"))).Compare(Str(DR, TEXT("title"), Str(DR, TEXT("item"))), ESearchCase::CaseSensitive) < 0;
		if (Method == TEXT("quality")) return Num(*L.Stack, TEXT("quality")) > Num(*R.Stack, TEXT("quality"));
		if (Method == TEXT("value")) return Num(DL, TEXT("value")) > Num(DR, TEXT("value"));
		return L.ID.Compare(R.ID, ESearchCase::CaseSensitive) < 0;
	});
	return true;
}
static bool Tidy(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Key = Str(A, TEXT("container"));
	TArray<FPiece> Parts;
	if (!SortParts(S,A,Parts)) return false;
	for (const auto& Part : Parts) S.Stacks.RemoveField(Part.ID);
	FJsonObject Auto;
	int32 Order = 0;
	for (auto& Part : Parts)
	{
		Part.Stack->SetNumberField(TEXT("order"), ++Order);
		if (!S.Place(Part.Stack, Key, Part.ID, Auto)) return false;
	}
	return Finish(S, TEXT("item_tidied"), A);
}

// Translate one approved gesture into an ordinary, revision-checked item_move.
// Authorize both ends before looking up any stack, including swap partners.
static bool PlanMove(FESGContext& C, const FJsonObject& A)
{
	if (C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	const auto Gesture=Str(A,TEXT("gesture"));
	const bool Sorting=Gesture==TEXT("sort"), Swapping=Gesture==TEXT("swap"), Splitting=Gesture==TEXT("split");
	const bool Drag=Gesture==TEXT("drag") || Gesture==TEXT("equip");
	const bool Automatic=Gesture==TEXT("free") || Gesture==TEXT("quick");
	if ((!Sorting && !Swapping && !Splitting && !Drag && !Automatic && Gesture!=TEXT("pickup") && Gesture!=TEXT("drop")) ||
		!OptionalIds(A,{TEXT("stack"),TEXT("other"),TEXT("from"),TEXT("to"),TEXT("container"),TEXT("slot_name"),TEXT("sort")}) ||
		!OptionalIntegers(A,{TEXT("slot")},0,4095) || !OptionalFields(A,EJson::Boolean,{TEXT("turn"),TEXT("other_turn"),TEXT("verified")}) ||
		!OptionalIntegers(A,{TEXT("revision"),TEXT("other_revision"),TEXT("spawn"),TEXT("custody"),TEXT("birth")},1) ||
		!CountValid(A) || (A.HasField(TEXT("slot_name")) && A.HasField(TEXT("slot")))) return C.Fail(TEXT("bad_gesture"));
	const auto From=Str(A,Sorting ? TEXT("container") : TEXT("from"));
	const auto To=Str(A,TEXT("to"),From);
	const bool Anchored=A.HasField(TEXT("slot_name")) || A.HasField(TEXT("slot"));
	if ((!Sorting && (!A.HasField(TEXT("stack")) || !A.HasField(TEXT("revision")))) ||
		(Sorting && (A.HasField(TEXT("from")) || A.HasField(TEXT("to")) || A.HasField(TEXT("stack")) || A.HasField(TEXT("count")) || A.HasField(TEXT("revision")) || A.HasField(TEXT("spawn")) || A.HasField(TEXT("birth")) || A.HasField(TEXT("custody")))) ||
		(!Sorting && (A.HasField(TEXT("sort")) || A.HasField(TEXT("container")))) || (Drag && !Anchored) ||
		(!Anchored && !Swapping && A.HasField(TEXT("turn"))) || (Anchored && (Sorting || Automatic || Swapping)) ||
		(Swapping && (A.HasField(TEXT("count")) || !A.HasField(TEXT("other")) || !A.HasField(TEXT("other_revision")))) ||
		(!Swapping && (A.HasField(TEXT("other")) || A.HasField(TEXT("other_revision")) || A.HasField(TEXT("other_turn")))) ||
		(Gesture==TEXT("quick") && From==To)) return C.Fail(TEXT("bad_gesture"));

	// The private copy owns its event sink and any attachment-copy statements.
	// Nothing from the proposed transfer is attached to the enclosing command.
	FESGContext Trial=C;
	FESQLCommand Discarded;
	Trial.Root=Clone(*C.Root);
	Trial.Output=MakeShared<FJsonObject>();
	Trial.Operation=TEXT("item_move");
	Trial.ExtraWrites=&Discarded;
	Trial.Authority.Reset();
	Trial.Events.Reset();
	FStore S(Trial);
	auto Plan=MakeShared<FJsonObject>();
	Plan->SetStringField(TEXT("do"),TEXT("item_move"));
	Plan->SetStringField(TEXT("planned_for"),C.Issuer);
	const int64 Revision=Int(S.State,TEXT("view_revision"));
	auto& Observed=Ensure(*Plan,TEXT("observed"));
	TMap<FString,double> Initial;
	for (const auto& End : {From,To})
	{
		TArray<FString> Chain;
		if (!S.Path(End,Chain)) return C.Fail(TEXT("access_denied"));
		const auto& Root=*Obj(S.Bags,Chain.Last());
		if (!Bool(Root,TEXT("shared")) && !Bool(Root,TEXT("world")) && Str(Root,TEXT("owner"))!=C.Issuer) return C.Fail(TEXT("access_denied"));
		if (!S.Access(End,A)) return C.Fail(Trial.Error);
		Observed.SetNumberField(Chain.Last(),Revision);
		if (Bool(Root,TEXT("shared")))
			Ensure(*Plan,TEXT("access")).SetNumberField(Chain.Last(),Int(*Obj(A,TEXT("access")),Chain.Last()));
		for (const auto& Bag : Chain) Initial.Add(Bag,Num(*Obj(S.Bags,Bag),TEXT("weight")));
	}
	const bool FromWorld=Bool(*Obj(S.Bags,From),TEXT("world"));
	const bool ToWorld=Bool(*Obj(S.Bags,To),TEXT("world"));
	if ((FromWorld && Gesture!=TEXT("pickup")) || (ToWorld && Gesture!=TEXT("drop")) ||
		(Gesture==TEXT("pickup") && !FromWorld) || (Gesture==TEXT("drop") && !ToWorld)) return C.Fail(TEXT("bad_gesture"));

	FList Lines;
	auto Add=[&](const FString& Key,const FJsonObject& Data,const FString& Destination)
	{
		auto Line=MakeShared<FJsonObject>();
		Line->SetStringField(TEXT("stack"),Key);
		Line->SetStringField(TEXT("from"),Str(Data,TEXT("container")));
		Line->SetStringField(TEXT("to"),Destination);
		for (const auto* K : {TEXT("birth"),TEXT("custody"),TEXT("revision"),TEXT("count"),TEXT("spawn")})
			if (Data.HasField(K)) Line->SetField(K,Data.TryGetField(K));
		Lines.Add(MakeShared<FJsonValueObject>(Line));
		return Line;
	};
	if (Sorting)
	{
		TArray<FPiece> Parts;
		if (!SortParts(S,A,Parts)) return C.Fail(Trial.Error);
		if (Parts.IsEmpty()) return C.Fail(TEXT("fixed_places"));
		if (Parts.Num()>128) return C.Fail(TEXT("bad_move"));
		for (const auto& Part : Parts) Add(Part.ID,*Part.Stack,From);
		Plan->SetBoolField(TEXT("ordered"),true);
	}
	else
	{
		const auto Key=Str(A,TEXT("stack"));
		const auto* Source=Obj(S.Stacks,Key);
		if (!Source || Str(*Source,TEXT("container"))!=From || Int(*Source,TEXT("revision"))!=Int(A,TEXT("revision")) ||
			Source->HasField(TEXT("spawn"))!=A.HasField(TEXT("spawn")) || Int(*Source,TEXT("spawn"))!=Int(A,TEXT("spawn")) ||
			(A.HasField(TEXT("birth")) && Int(*Source,TEXT("birth"))!=Int(A,TEXT("birth"))) ||
			(A.HasField(TEXT("custody")) && Int(*Source,TEXT("custody"))!=Int(A,TEXT("custody")))) return C.Fail(TEXT("moved_on"));
		if (Gesture==TEXT("quick") && Bool(*Source,TEXT("locked"))) return C.Fail(TEXT("not_free"));
		const int64 Count=Int(A,TEXT("count"),Int(*Source,TEXT("count")));
		if (Count>Int(*Source,TEXT("count")) || (Splitting && Count>=Int(*Source,TEXT("count")))) return C.Fail(TEXT("bad_quantity"));
		auto Line=Add(Key,*Source,To);
		Line->SetNumberField(TEXT("count"),Count);
		if (Splitting || Gesture==TEXT("free")) Line->SetBoolField(TEXT("separate"),true);
		if (Swapping)
		{
			const auto Other=Str(A,TEXT("other"));
			const auto* Receiver=Obj(S.Stacks,Other);
			if (Key==Other || !Receiver || Str(*Receiver,TEXT("container"))!=To ||
				Int(*Receiver,TEXT("revision"))!=Int(A,TEXT("other_revision"))) return C.Fail(TEXT("moved_on"));
			if (!Source->HasField(TEXT("slot")) || !Receiver->HasField(TEXT("slot"))) return C.Fail(TEXT("bad_gesture"));
			auto Back=Add(Other,*Receiver,From);
			Back->SetNumberField(TEXT("slot"),Int(*Source,TEXT("slot")));
			Back->SetBoolField(TEXT("turn"),Bool(A,TEXT("other_turn"),Bool(*Receiver,TEXT("turn"))));
			Line->SetNumberField(TEXT("slot"),Int(*Receiver,TEXT("slot")));
			Line->SetBoolField(TEXT("turn"),Bool(A,TEXT("turn"),Bool(*Source,TEXT("turn"))));
		}
		else if (Anchored)
		{
			int64 Slot=Int(A,TEXT("slot"));
			if (A.HasField(TEXT("slot_name")))
			{
				Slot=FStore::NamedSlot(*Obj(S.Bags,To),Str(A,TEXT("slot_name")));
				if (Slot<0) return C.Fail(TEXT("invalid_slot"));
			}
			Line->SetNumberField(TEXT("slot"),Slot);
			Line->SetBoolField(TEXT("turn"),Bool(A,TEXT("turn")));
		}
	}
	Plan->SetArrayField(TEXT("moves"),Lines);
	// A successful preview never grants reach. The host supplies it again on commit.
	Plan->SetBoolField(TEXT("verified"),Bool(A,TEXT("verified")));
	FList Trace;
	if (!S.Move(*Plan,&Trace) || !Finish(S,TEXT("item_moved"),*Plan)) return C.Fail(Trial.Error);
	Plan->RemoveField(TEXT("verified"));

	for (const auto& V : Trace)
	{
		auto& Part=*V->AsObject();
		const auto& Final=*Obj(S.Stacks,Str(Part,TEXT("stack")));
		for (const auto* K : {TEXT("item"),TEXT("container"),TEXT("slot"),TEXT("turn"),TEXT("birth"),TEXT("revision"),TEXT("custody"),TEXT("spawn")})
			if (Final.HasField(K)) Part.SetField(K,Final.TryGetField(K));
		Part.SetNumberField(TEXT("total"),Int(Final,TEXT("count")));
		TArray<int32> Used;
		if (!FStore::Cells(*Obj(S.Bags,Str(Final,TEXT("container"))),*Obj(S.Catalog,Str(Final,TEXT("item"))),Int(Final,TEXT("slot")),Bool(Final,TEXT("turn")),Used))
			return C.Fail(TEXT("no_room"));
		FList Cells;
		for (int32 Cell : Used) Cells.Add(MakeShared<FJsonValueNumber>(Cell));
		Part.SetArrayField(TEXT("cells"),Cells);
	}
	auto& Weights=Ensure(*C.Output,TEXT("weights"));
	for (const auto& Pair : Initial)
		Weights.SetNumberField(Pair.Key,Num(*Obj(S.Bags,Pair.Key),TEXT("weight"))-Pair.Value);
	C.Output->SetObjectField(TEXT("plan"),Plan);
	C.Output->SetArrayField(TEXT("transfers"),Trace);
	C.Output->SetNumberField(TEXT("revision"),Revision);
	C.Output->SetBoolField(TEXT("value"),true);
	return true;
}

static bool Pin(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Owner = Str(A,TEXT("owner"),C.Issuer), Slot = Str(A,TEXT("pin")), Key = Str(A,TEXT("stack")), Mode = Str(A,TEXT("mode"),TEXT("hotbar"));
	if (!Id(Slot) || !Id(Owner) || (C.bResolvedIntent && Owner != C.Issuer) || !OptionalIds(A,{TEXT("owner"),TEXT("mode")}) ||
		(Mode != TEXT("hotbar") && Mode != TEXT("equipment"))) return C.Fail(TEXT("invalid_pin"));
	auto& Pins = Ensure(S.State,TEXT("pins"));
	const auto Index = Owner + TEXT("/") + Slot;
	const auto* Existing = Obj(Pins,Index);
	const auto* Prior = Existing ? Obj(S.Stacks,Str(*Existing,TEXT("stack"))) : nullptr;
	if (Prior && !S.Free(*Prior)) return C.Fail(TEXT("not_free"));
	if (A.HasField(TEXT("stack")))
	{
		const auto* Target = Obj(S.Stacks,Key);
		if (!Target || S.Owner(Str(*Target,TEXT("container"))) != Owner || Target->HasField(TEXT("spawn"))) return C.Fail(TEXT("not_yours"));
		if (!S.Access(Str(*Target,TEXT("container")),A)) return false;
		if (!S.Free(*Target) || (A.HasField(TEXT("revision")) && Int(A,TEXT("revision")) != Int(*Target,TEXT("revision")))) return C.Fail(TEXT("not_free"));
		const auto& D = *Obj(S.Catalog,Str(*Target,TEXT("item")));
		if (D.HasField(TEXT("pins")) && !Includes(Arr(D,TEXT("pins")),Slot)) return C.Fail(TEXT("invalid_pin"));
		auto PinData = MakeShared<FJsonObject>();
		PinData->SetStringField(TEXT("stack"),Key);
		PinData->SetStringField(TEXT("owner"),Owner);
		PinData->SetStringField(TEXT("pin"),Slot);
		PinData->SetStringField(TEXT("mode"),Mode);
		Pins.SetObjectField(Index,PinData);
	}
	else Pins.RemoveField(Index);
	return Finish(S,TEXT("item_pin_changed"),A);
}
static bool Inspect(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto ID = Str(A, TEXT("stack"));
	const auto* Target = Obj(S.Stacks, ID);
	if (!Target) return C.Fail(TEXT("missing"));
	if (!S.Access(Str(*Target, TEXT("container")), A,true)) return false;
	if ((C.bResolvedIntent || C.VisibleQuestions) && S.Owner(Str(*Target,TEXT("container"))) != C.Issuer) return C.Fail(TEXT("access_denied"));
	C.Output = Clone(*Target);
	const auto* Definition=Obj(S.Catalog,Str(*Target,TEXT("item")));
	if (!Definition) return C.Fail(TEXT("missing_definition"));
	if (Bool(*Definition,TEXT("retired"))) C.Output->SetBoolField(TEXT("retired"),true);
	if (Int(*Target,TEXT("count"))>Int(*Definition,TEXT("max_stack"),1)) C.Output->SetBoolField(TEXT("oversized"),true);
	TArray<int32> Used;
	if (!FStore::Cells(*Obj(S.Bags,Str(*Target,TEXT("container"))),*Definition,
		Int(*Target,TEXT("slot")),Bool(*Target,TEXT("turn")),Used)) return C.Fail(TEXT("invalid_tree"));
	FList Covered;
	for (int32 Cell : Used) Covered.Add(MakeShared<FJsonValueNumber>(Cell));
	C.Output->SetArrayField(TEXT("cells"),Covered);
	C.Output->SetStringField(TEXT("stack"), ID);
	C.Output->SetStringField(TEXT("owner"), S.Owner(Str(*Target, TEXT("container"))));
	C.Output->SetBoolField(TEXT("available"), S.Free(*Target) && !Bool(*Target, TEXT("locked")));
	return true;
}

static bool Change(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Key = Str(A, TEXT("stack"));
	if (!Obj(S.Stacks, Key)) return C.Fail(TEXT("missing"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("locked")}) || !OptionalFields(A, EJson::Number, {TEXT("quality")})
		|| (!A.HasField(TEXT("quality")) && !A.HasField(TEXT("locked")))) return C.Fail(TEXT("invalid_change"));
	auto& D = Ensure(S.Stacks, Key);
	if (!S.Access(Str(D, TEXT("container")), A)) return false;
	if (!S.Free(D) || Int(A, TEXT("revision")) != Int(D, TEXT("revision"))) return C.Fail(TEXT("changed_already"));
	if (D.HasField(TEXT("spawn")) && Int(D,TEXT("spawn")) != Int(A,TEXT("spawn"))) return C.Fail(TEXT("stale_spawn"));
	if (A.HasTypedField<EJson::Boolean>(TEXT("locked"))) D.SetBoolField(TEXT("locked"), Bool(A, TEXT("locked")));
	if (A.HasTypedField<EJson::Number>(TEXT("quality")))
	{
		D.SetNumberField(TEXT("quality"), Num(A, TEXT("quality")));
		Changed(D);
	}
	Touch(D);
	return Finish(S, TEXT("item_changed"), A);
}

static bool Hold(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto ID = Str(A, TEXT("hold"));
	auto& Holds = Ensure(S.State, TEXT("holds"));
	auto& Generations = Ensure(S.State, TEXT("generations"));
	FList Requested = Arr(A,TEXT("stacks"));
	if (A.HasField(TEXT("price")))
	{
		if (A.HasField(TEXT("stacks"))) return C.Fail(TEXT("invalid_hold"));
		if (!S.Allocate(A,Requested)) return false;
	}
	if ((Bool(A,TEXT("job_hold")) && C.Operation != TEXT("item_job_start")) || !OptionalIds(A,{TEXT("purpose")}) || !Id(ID) || Holds.HasField(ID) || Requested.IsEmpty() || Requested.Num() > 128
		|| (A.HasField(TEXT("until")) && (Int(A, TEXT("until")) <= C.Now || Bool(A, TEXT("job_hold"))))) return C.Fail(TEXT("invalid_hold"));
	FList Selection;
	TSet<FString> Seen;
	for (const auto& V : Requested)
	{
		const auto* Line = V->Type == EJson::Object ? V->AsObject().Get() : nullptr;
		const FString Key = Line ? Str(*Line, TEXT("stack")) : V->Type == EJson::String ? V->AsString() : FString();
		if (!Obj(S.Stacks, Key)) return C.Fail(TEXT("missing"));
		auto& Stack = Ensure(S.Stacks, Key);
		if (!S.Access(Str(Stack, TEXT("container")), A)) return false;
		const auto* Upgrade = Obj(A,TEXT("upgrade"));
		if (!S.Free(Stack) || Bool(Stack,TEXT("locked")) || Seen.Contains(Key) ||
			(Bool(A,TEXT("job_hold")) && Stack.HasField(TEXT("inner")) && (!Upgrade || Str(*Upgrade,TEXT("stack")) != Key))) return C.Fail(TEXT("not_free"));
		if (Line && (!Selector(*Line,true) || !S.Matches(*Line,Key,Stack))) return C.Fail(TEXT("moved_on"));
		if (Stack.HasField(TEXT("spawn")) && (!Line || !Line->HasField(TEXT("spawn")))) return C.Fail(TEXT("stale_spawn"));
		const int64 Held = Line && Line->HasField(TEXT("count")) ? Int(*Line, TEXT("count")) : Int(Stack, TEXT("count"));
		if (Held < 1 || Held > Int(Stack, TEXT("count"))) return C.Fail(TEXT("bad_quantity"));
		if (Held < Int(Stack,TEXT("count")) && Stack.HasField(TEXT("spawn"))) return C.Fail(TEXT("whole_only"));
		Seen.Add(Key);
		FString HeldKey = Key;
		if (Held < Int(Stack, TEXT("count")))
		{
			if (Held>Int(*Obj(S.Catalog,Str(Stack,TEXT("item"))),TEXT("max_stack"),1)) return C.Fail(TEXT("stack_limit"));
			auto Piece = Clone(Stack);
			if (!SplitLinks(C,*Piece)) return false;
			Piece->RemoveField(TEXT("slot"));
			Piece->RemoveField(TEXT("turn"));
			Piece->SetNumberField(TEXT("count"), Held);
			Piece->SetArrayField(TEXT("lots"), Cut(Stack, Held));
			Stack.SetNumberField(TEXT("count"), Int(Stack, TEXT("count")) - Held);
			Changed(Stack);
			Touch(Stack);
			HeldKey = S.Next();
			S.Stacks.SetObjectField(HeldKey, Piece);
		}
		auto& Reserved = Ensure(S.Stacks, HeldKey);
		Reserved.SetStringField(TEXT("hold"), ID);
		Touch(Reserved);
		Selection.Add(MakeShared<FJsonValueString>(HeldKey));
	}
	auto Record = Clone(A);
	Record->SetArrayField(TEXT("stacks"), Selection);
	Generations.SetNumberField(ID, Int(Generations, ID) + 1);
	Record->SetNumberField(TEXT("generation"), Int(Generations, ID));
	Record->SetStringField(TEXT("issuer"), C.Issuer);
	Holds.SetObjectField(ID, Record);
	C.Output->SetNumberField(TEXT("generation"), Int(Generations, ID));
	C.Output->SetArrayField(TEXT("stacks"), Selection);
	return Finish(S, TEXT("item_reserved"), *Record);
}
static bool Release(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto ID = Str(A, TEXT("hold"));
	auto& Holds = Ensure(S.State, TEXT("holds"));
	const auto* Record = Obj(Holds, ID);
	const bool Expiring = C.Operation == TEXT("item_hold_expire");
	if (!Record || (!Expiring && Str(*Record, TEXT("issuer")) != C.Issuer) || Int(*Record, TEXT("generation")) != Int(A, TEXT("generation"))
		|| (Expiring && Int(*Record, TEXT("until"), MAX_int64) > C.Now)
		|| (Bool(*Record, TEXT("job_hold")) && C.Caller != TEXT("items"))) return C.Fail(TEXT("wrong_hold"));
	for (const auto& V : Arr(*Record, TEXT("stacks")))
	{
		auto& Stack = Ensure(S.Stacks, V->AsString());
		if (Str(Stack, TEXT("hold")) != ID) return C.Fail(TEXT("wrong_hold"));
		Stack.RemoveField(TEXT("hold"));
		Touch(Stack);
	}
	Holds.RemoveField(ID);
	if (C.Operation != TEXT("item_hold_settle")) S.State.SetNumberField(TEXT("view_revision"),Int(S.State,TEXT("view_revision"))+1);
	C.Emit(Expiring ? TEXT("item_hold_expired") : TEXT("item_released"), A);
	return true;
}
static bool HoldSettle(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto ID = Str(A,TEXT("hold"));
	auto& Holds = Ensure(S.State,TEXT("holds"));
	const auto* Existing = Obj(Holds,ID);
	if (!Existing || Bool(*Existing,TEXT("job_hold")) || Str(*Existing,TEXT("issuer")) != C.Issuer ||
		Int(*Existing,TEXT("generation")) != Int(A,TEXT("generation")) || C.Now >= Int(*Existing,TEXT("until"),MAX_int64) ||
		(Existing->HasField(TEXT("purpose")) && Str(*Existing,TEXT("purpose")) != Str(A,TEXT("purpose")))) return C.Fail(TEXT("wrong_hold"));
	const auto Record = Clone(*Existing);
	const bool Transfer = A.HasField(TEXT("to"));
	if (Transfer == Bool(A,TEXT("consume")) || !OptionalIds(A,{TEXT("to")}) || !OptionalFields(A,EJson::Boolean,{TEXT("consume")}))
		return C.Fail(TEXT("invalid_hold"));
	if (!Release(C,A)) return false;
	FList Moves;
	for (const auto& V : Arr(*Record,TEXT("stacks")))
	{
		const auto* Stack = Obj(S.Stacks,V->AsString());
		if (!Stack) return C.Fail(TEXT("missing"));
		auto Step = MakeShared<FJsonObject>();
		Step->SetStringField(TEXT("from"),Str(*Stack,TEXT("container")));
		Step->SetStringField(TEXT("stack"),V->AsString());
		Step->SetNumberField(TEXT("count"),Int(*Stack,TEXT("count")));
		if (Stack->HasField(TEXT("spawn"))) Step->SetNumberField(TEXT("spawn"),Int(*Stack,TEXT("spawn")));
		if (Transfer)
		{
			Step->SetStringField(TEXT("to"),Str(A,TEXT("to")));
			Moves.Add(MakeShared<FJsonValueObject>(Step));
		}
		else
		{
			for (const auto* K : {TEXT("verified"),TEXT("access"),TEXT("observed")}) if (A.HasField(K)) Step->SetField(K,A.TryGetField(K));
			if (!S.Take(*Step)) return false;
		}
	}
	if (Transfer)
	{
		auto Work = Clone(A);
		Work->SetArrayField(TEXT("moves"),Moves);
		if (!S.Move(*Work)) return false;
	}
	return Finish(S,TEXT("item_hold_settled"),*Record);
}
static bool Expire(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Key = Str(A, TEXT("stack"));
	const auto* Stack = Obj(S.Stacks, Key);
	if (!Stack || Int(*Stack, TEXT("expires"), MAX_int64) > C.Now || !S.Free(*Stack, true) || Stack->HasField(TEXT("inner"))) return C.Fail(TEXT("blocked"));
	if (Stack->HasField(TEXT("spawn")) && Int(*Stack,TEXT("spawn")) != Int(A,TEXT("spawn"))) return C.Fail(TEXT("stale_spawn"));
	for (const auto* Field : {TEXT("birth"),TEXT("custody"),TEXT("expires")})
		if (A.HasField(Field) && Int(A,Field,-1) != Int(*Stack,Field)) return C.Fail(TEXT("stale_expiry"));
	const auto& D = *Obj(S.Catalog, Str(*Stack, TEXT("item")));
	FJsonObject Grant;
	Grant.SetStringField(TEXT("to"), Str(*Stack, TEXT("container")));
	Grant.SetNumberField(TEXT("count"), Int(*Stack, TEXT("count")));
	Grant.SetStringField(TEXT("item"), Str(D, TEXT("turns_into")));
	const int64 Start = Int(*Stack, TEXT("expires"));
	S.Stacks.RemoveField(Key);
	if (D.HasField(TEXT("turns_into")) && !S.Give(Grant, Start, true)) return false;
	return Finish(S, TEXT("item_expired"), A);
}
static bool Use(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto* Target = Obj(S.Stacks, Str(A, TEXT("stack")));
	if (!Target) return C.Fail(TEXT("missing"));
	if (A.HasField(TEXT("revision")) && Int(*Target, TEXT("revision")) != Int(A, TEXT("revision"), -1)) return C.Fail(TEXT("moved_on"));
	const auto Recipient = S.Owner(Str(*Target, TEXT("container")));
	const auto Steps = Arr(*Obj(S.Catalog, Str(*Target, TEXT("item"))), TEXT("use"));
	if (!Steps.Num() || A.HasField(TEXT("price")) || !Take(C, A)) return C.Fail(TEXT("not_usable"));
	for (const auto& V : Steps)
	{
		if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_action"));
		auto Step = Clone(*V->AsObject());
		const auto Op = Str(*Step, TEXT("do"));
		if (Op == TEXT("effect_apply") || Op == TEXT("effect_hit") || Op == TEXT("effect_use"))
		{
			if (!Step->HasField(TEXT("owner"))) Step->SetStringField(TEXT("owner"), Recipient);
			if (!Step->HasField(TEXT("source"))) Step->SetStringField(TEXT("source"), Str(A, TEXT("stack")));
		}
		if (!C.Run(Op, *Step)) return false;
	}
	return true;
}


static bool ValidProduct(FStore& S, const FJsonObject& Line)
{
	const auto* Definition=Obj(S.Catalog,Str(Line,TEXT("item")));
	return Definition && !Bool(*Definition,TEXT("retired")) && CountValid(Line) && !Line.HasField(TEXT("stack")) &&
		OptionalIntegers(Line,{TEXT("cost")},0,1000000000) && OptionalFields(Line,EJson::Number,{TEXT("quality")}) &&
		OptionalFields(Line,EJson::Object,{TEXT("state")}) && OptionalIds(Line,{TEXT("variant"),TEXT("provenance"),TEXT("bound")}) && Shape(Line);
}

static bool Recipe(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	auto& Recipes = Ensure(S.State,TEXT("recipes"));
	const auto Key = Str(A,TEXT("recipe"));
	const auto* Prior = Obj(Recipes,Key);
	if (C.bResolvedIntent || !Id(Key) || Int(A,TEXT("revision"),-1) != (Prior ? Int(*Prior,TEXT("revision")) : 0))
		return C.Fail(TEXT("stale_recipe"));
	const auto* Product = Obj(A,TEXT("output"));
	if (!Product || !ValidProduct(S,*Product) || !OptionalFields(A,EJson::Array,{TEXT("byproducts")}) ||
		Arr(A,TEXT("byproducts")).Num() > 15 || !Id(Str(A,TEXT("lane"))) || !Id(Str(A,TEXT("route"))) ||
		!OptionalIds(A,{TEXT("learned_fact"),TEXT("level_fact"),TEXT("variant")}) ||
		!OptionalIntegers(A,{TEXT("duration"),TEXT("min_level")},0,MAX_int32) || (A.HasField(TEXT("min_level")) && !A.HasField(TEXT("level_fact"))) ||
		(A.HasField(TEXT("fee")) && (!Id(Str(A,TEXT("currency"))) || !OptionalIntegers(A,{TEXT("fee")},1,MAX_int32))) ||
		Arr(A,TEXT("price")).IsEmpty() || Arr(A,TEXT("price")).Num()>64) return C.Fail(TEXT("invalid_recipe"));
	for (const auto& V : Arr(A,TEXT("price")))
		if (V->Type != EJson::Object || !Selector(*V->AsObject(),true) || !CountValid(*V->AsObject())) return C.Fail(TEXT("invalid_recipe"));
	for (const auto& V : Arr(A,TEXT("byproducts")))
		if (V->Type != EJson::Object || !ValidProduct(S,*V->AsObject())) return C.Fail(TEXT("invalid_recipe"));
	auto Next = Clone(A);
	Next->SetNumberField(TEXT("revision"),Int(A,TEXT("revision"))+1);
	Recipes.SetObjectField(Key,Next);
	C.Output->SetNumberField(TEXT("revision"),Int(*Next,TEXT("revision")));
	return true;
}

static bool PrepareRecipe(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto* D = Obj(Ensure(S.State,TEXT("recipes")),Str(A,TEXT("recipe")));
	if (!D || !OptionalIds(A,{TEXT("variant"),TEXT("route"),TEXT("to")}) || !OptionalIntegers(A,{TEXT("batch")},1,64) ||
		Str(*D,TEXT("variant")) != Str(A,TEXT("variant")) || Str(*D,TEXT("route")) != Str(A,TEXT("route")) || !Obj(S.Bags,Str(A,TEXT("to"))))
		return C.Fail(TEXT("invalid_route"));
	if (!S.Access(Str(A,TEXT("to")),A)) return false;
	int64 Level = 0;
	for (const auto* Field : {TEXT("learned_fact"),TEXT("level_fact")})
	{
		if (!D->HasField(Field)) continue;
		FJsonObject Query;
		Query.SetStringField(TEXT("key"),Str(*D,Field));
		if (!C.Run(TEXT("rule_read"),Query)) return false;
		if (FCString::Strcmp(Field,TEXT("learned_fact")) == 0)
		{
			if (Int(*C.Output,TEXT("value")) < 1) return C.Fail(TEXT("not_learned"));
		}
		else Level = Int(*C.Output,TEXT("value"));
	}
	if (Level < Int(*D,TEXT("min_level"))) return C.Fail(TEXT("low_level"));
	const int64 Batch = Int(A,TEXT("batch"),1);
	const int64 Fee = Batch * Int(*D,TEXT("fee")), Duration = Batch * Int(*D,TEXT("duration"));
	if (Fee > MAX_int32 || Duration > MAX_int32) return C.Fail(TEXT("invalid_batch"));
	auto Plan = MakeShared<FJsonObject>();
	for (const auto* Field : {TEXT("recipe"),TEXT("revision"),TEXT("route"),TEXT("lane"),TEXT("variant"),TEXT("currency")})
		if (D->HasField(Field)) Plan->SetField(Field,D->TryGetField(Field));
	for (const auto* Field : {TEXT("from"),TEXT("roots"),TEXT("access"),TEXT("verified"),TEXT("observed")})
		if (A.HasField(Field)) Plan->SetField(Field,A.TryGetField(Field));
	Plan->SetNumberField(TEXT("batch"),Batch);
	Plan->SetNumberField(TEXT("duration"),Duration);
	Plan->SetNumberField(TEXT("level"),Level);
	Plan->SetStringField(TEXT("payer"),C.Issuer);
	if (Fee) Plan->SetNumberField(TEXT("fee"),Fee);
	FList Requirements, Extras;
	for (const auto& V : Arr(*D,TEXT("price")))
	{
		auto Line = Clone(*V->AsObject());
		Line->SetNumberField(TEXT("count"),Batch*Int(*Line,TEXT("count"),1));
		if (!CountValid(*Line)) return C.Fail(TEXT("invalid_batch"));
		Requirements.Add(MakeShared<FJsonValueObject>(Line));
	}
	Plan->SetArrayField(TEXT("price"),Requirements);
	FList Selected;
	if (!S.Allocate(*Plan,Selected)) return false;
	if (Selected.Num()>128) return C.Fail(TEXT("invalid_hold"));
	Plan->SetArrayField(TEXT("selection"),Selected);
	auto Scale = [&](const FJsonObject& Template)
	{
		auto Product = Clone(Template);
		Product->SetStringField(TEXT("to"),Str(A,TEXT("to")));
		Product->SetNumberField(TEXT("count"),Batch*Int(Template,TEXT("count"),1));
		if (Template.HasField(TEXT("cost"))) Product->SetNumberField(TEXT("cost"),Batch*Int(Template,TEXT("cost")));
		return Product;
	};
	const auto Output = Scale(*Obj(*D,TEXT("output")));
	if (S.State.HasField(TEXT("catalog_revision"))) Plan->SetNumberField(TEXT("catalog_revision"),Int(S.State,TEXT("catalog_revision")));
	if (!ValidProduct(S,*Output)) return C.Fail(TEXT("invalid_batch"));
	Plan->SetObjectField(TEXT("output"),Output);
	for (const auto& V : Arr(*D,TEXT("byproducts")))
	{
		const auto Product = Scale(*V->AsObject());
		if (!ValidProduct(S,*Product)) return C.Fail(TEXT("invalid_batch"));
		Extras.Add(MakeShared<FJsonValueObject>(Product));
	}
	Plan->SetArrayField(TEXT("byproducts"),Extras);
	const FString Canonical = Json(*Plan);
	const FTCHARToUTF8 Utf8(*Canonical);
	Plan->SetStringField(TEXT("quote"),LexToString(FBlake3::HashBuffer(Utf8.Get(),Utf8.Length())));
	Plan->SetBoolField(TEXT("value"),true);
	C.Output = Plan;
	return true;
}

static bool JobStatus(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto* Job = Obj(Ensure(S.State,TEXT("jobs")),Str(A,TEXT("job")));
	if (!Job || Str(*Job,TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("unknown_job"));
	for (const auto* Field : {TEXT("job"),TEXT("lane"),TEXT("recipe"),TEXT("revision"),TEXT("route"),TEXT("variant"),TEXT("batch"),TEXT("fee"),TEXT("level"),TEXT("duration"),TEXT("due"),TEXT("status"),TEXT("quote")})
		if (Job->HasField(Field)) C.Output->SetField(Field,Job->TryGetField(Field));
	C.Output->SetStringField(TEXT("value"),Str(*Job,TEXT("status")));
	return true;
}

static bool StartJob(FESGContext& C, const FJsonObject& Input)
{
	auto Work = Clone(Input);
	if (Input.HasField(TEXT("recipe")))
	{
		if (!PrepareRecipe(C,Input)) return false;
		if (!Str(*C.Output,TEXT("quote")).Equals(Str(Input,TEXT("quote")),ESearchCase::CaseSensitive)) return C.Fail(TEXT("stale_quote"));
		Work = C.Output;
		Work->SetStringField(TEXT("job"),Str(Input,TEXT("job")));
		C.Output = MakeShared<FJsonObject>();
	}
	else if (Input.HasField(TEXT("byproducts"))) return C.Fail(TEXT("invalid_job"));
	const auto& A = *Work;
	FStore S(C);
	auto& Jobs = Ensure(S.State, TEXT("jobs"));
	const auto Key = Str(A, TEXT("job"));
	if (!OptionalIntegers(A, {TEXT("duration")}, 0, MAX_int32) || !OptionalIds(A, {TEXT("lane")})
		|| !Id(Key) || Jobs.HasField(Key) || A.HasField(TEXT("output")) == A.HasField(TEXT("upgrade")) || Int(A, TEXT("duration")) < 0 || Int(A, TEXT("duration")) > MAX_int32) return C.Fail(TEXT("invalid_job"));
	auto Job = Clone(A);
	if (const auto* Upgrade = Obj(A, TEXT("upgrade")))
	{
		const auto* Target = Obj(S.Stacks, Str(*Upgrade, TEXT("stack")));
		if (!Target || Int(*Target, TEXT("count")) != 1 || Int(*Upgrade, TEXT("revision")) != Int(*Target, TEXT("revision"))
			|| !Upgrade->HasTypedField<EJson::Number>(TEXT("quality")) || Num(*Upgrade, TEXT("quality")) <= Num(*Target, TEXT("quality"))
			|| !OptionalFields(A, EJson::Array, {TEXT("stacks")})) return C.Fail(TEXT("invalid_upgrade"));
		FList Selection = Arr(A, TEXT("stacks"));
		if (A.HasField(TEXT("price")))
		{
			if (A.HasField(TEXT("stacks"))) return C.Fail(TEXT("invalid_job"));
			if (!S.Allocate(A,Selection)) return false;
			Job->RemoveField(TEXT("price"));
		}
		auto Line = MakeShared<FJsonObject>();
		Line->SetStringField(TEXT("stack"), Str(*Upgrade, TEXT("stack")));
		Selection.Add(MakeShared<FJsonValueObject>(Line));
		Job->SetArrayField(TEXT("stacks"), Selection);
	}
	else
	{
		const auto* Grant = Obj(A, TEXT("output"));
		if (!Grant || !CountValid(*Grant) || !Obj(S.Catalog, Str(*Grant, TEXT("item"))) || !Obj(S.Bags, Str(*Grant, TEXT("to")))) return C.Fail(TEXT("invalid_output"));
		if (Bool(*Obj(S.Catalog,Str(*Grant,TEXT("item"))),TEXT("retired"))) return C.Fail(TEXT("retired_item"));
	}
	for (const auto& J : Jobs.Values)
	{
		const auto& Other = *J.Value->AsObject();
		if (Str(Other, TEXT("status")) == TEXT("active") && Str(Other, TEXT("lane")) == Str(A, TEXT("lane"))) return C.Fail(TEXT("busy"));
	}
	Job->SetStringField(TEXT("hold"), Key);
	Job->SetBoolField(TEXT("job_hold"), true);
	if (A.HasField(TEXT("fee")))
	{
		if (!OptionalIntegers(A, {TEXT("fee")}, 1, MAX_int32) || !Id(Str(A, TEXT("currency")))) return C.Fail(TEXT("invalid_fee"));
		FJsonObject Debit;
		Debit.SetStringField(TEXT("key"), Str(A, TEXT("currency")));
		Debit.SetNumberField(TEXT("amount"), -Int(A, TEXT("fee")));
		if (!C.Run(TEXT("rule_change"), Debit)) return false;
	}
	if (!Hold(C, *Job)) return false;
	Job->SetArrayField(TEXT("stacks"), Arr(*C.Output, TEXT("stacks")));
	Job->SetNumberField(TEXT("generation"), Int(*C.Output, TEXT("generation")));
	Job->SetNumberField(TEXT("due"), C.Now + Int(A, TEXT("duration")));
	Job->SetStringField(TEXT("status"), TEXT("active"));
	Job->SetStringField(TEXT("issuer"), C.Issuer);
	Jobs.SetObjectField(Key, Job);
	C.Emit(TEXT("item_job_started"), A);
	return true;
}
static bool AdvanceJob(FESGContext& C, const FJsonObject& A, const FString& State)
{
	FStore S(C);
	auto& Jobs = Ensure(S.State, TEXT("jobs"));
	const auto Key = Str(A, TEXT("job"));
	if (!Obj(Jobs, Key)) return C.Fail(TEXT("unknown_job"));
	auto& Job = Ensure(Jobs, Key);
	if (Str(Job, TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("not_yours"));
	if (State == TEXT("collected"))
	{
		if (Str(Job, TEXT("status")) != TEXT("claim")) return C.Fail(TEXT("not_ready"));
		FList Deliveries;
		Deliveries.Add(Job.TryGetField(TEXT("output")));
		Deliveries.Append(Arr(Job,TEXT("byproducts")));
		for (const auto& V : Deliveries)
		{
			auto Output = Clone(*V->AsObject());
			if (A.HasField(TEXT("to"))) Output->SetStringField(TEXT("to"),Str(A,TEXT("to")));
			Output->RemoveField(TEXT("access"));
			if (const auto* Access = Obj(A,TEXT("access"))) Output->SetObjectField(TEXT("access"),Clone(*Access));
			Output->SetBoolField(TEXT("verified"),Bool(A,TEXT("verified")));
			if (!S.Give(*Output,C.Now,false,true) || !Finish(S,TEXT("item_given"),*Output)) return false;
		}
	}
	else
	{
		if (Str(Job, TEXT("status")) != TEXT("active") || (State == TEXT("claim") && C.Now < Int(Job, TEXT("due")))) return C.Fail(TEXT("not_ready"));
		if (!C.Run(TEXT("item_release"), Job)) return false;
		if (State == TEXT("cancelled") && Job.HasField(TEXT("fee")))
		{
			FJsonObject Refund;
			Refund.SetStringField(TEXT("key"), Str(Job, TEXT("currency")));
			Refund.SetNumberField(TEXT("amount"), Int(Job, TEXT("fee")));
			if (!C.Run(TEXT("rule_change"), Refund)) return false;
		}
		if (State == TEXT("claim"))
		{
			for (const auto& V : Arr(Job, TEXT("stacks")))
			{
				auto& Stack = Ensure(S.Stacks, V->AsString());
				if (!S.Free(Stack)) return C.Fail(TEXT("not_free"));
				if (const auto* Upgrade = Obj(Job, TEXT("upgrade")); Upgrade && Str(*Upgrade, TEXT("stack")) == V->AsString())
				{
					Stack.SetNumberField(TEXT("quality"), Num(*Upgrade, TEXT("quality")));
					Changed(Stack);
					Touch(Stack);
					continue;
				}
				if (Stack.HasField(TEXT("inner"))) return C.Fail(TEXT("not_free"));
				S.Stacks.RemoveField(V->AsString());
			}
		}
	}
	const FString Final = State == TEXT("claim") && Job.HasField(TEXT("upgrade")) ? FString(TEXT("upgraded")) : State;
	Job.SetStringField(TEXT("status"), Final);
	return Finish(S, TEXT("item_job_") + Final, A);
}
static bool CompleteJob(FESGContext& C, const FJsonObject& A) { return AdvanceJob(C, A, TEXT("claim")); }
static bool CollectJob(FESGContext& C, const FJsonObject& A) { return AdvanceJob(C, A, TEXT("collected")); }
static bool CancelJob(FESGContext& C, const FJsonObject& A) { return AdvanceJob(C, A, TEXT("cancelled")); }

static void ShowAttempt(FESGContext& C, const FJsonObject& Record)
{
	C.Output = MakeShared<FJsonObject>();
	for (const auto* Name : {TEXT("attempt"),TEXT("stack"),TEXT("status"),TEXT("deadline"),TEXT("reason"),TEXT("draw"),TEXT("score")})
		if (Record.HasField(Name)) C.Output->SetField(Name,Record.TryGetField(Name));
	C.Output->SetStringField(TEXT("value"),Str(Record,TEXT("status")));
	C.Output->SetBoolField(TEXT("protected"),Record.HasField(TEXT("protection")));
}
static bool AttemptStatus(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto* Record = Obj(Ensure(S.State,TEXT("attempts")),Str(A,TEXT("attempt")));
	if (!Record || Str(*Record,TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("invalid_attempt"));
	ShowAttempt(C,*Record);
	return true;
}

static bool StartAttempt(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	auto& Attempts = Ensure(S.State,TEXT("attempts"));
	const auto Key = Str(A,TEXT("attempt")), Target = Str(A,TEXT("stack"));
	const auto* Item = Obj(S.Stacks,Target);
	const auto Failure = Str(A,TEXT("failure"),TEXT("none"));
	if (!OptionalFields(A,EJson::Number,{TEXT("chance"),TEXT("requires")}) || Num(A,TEXT("chance")) < 0 || Num(A,TEXT("chance")) > 1 ||
		!OptionalIds(A,{TEXT("failure"),TEXT("container")}) || (Failure != TEXT("none") && Failure != TEXT("damage") && Failure != TEXT("destroy")) ||
		!OptionalIntegers(A,{TEXT("seed")},MIN_int32,MAX_int32) || !OptionalFields(A,EJson::Object,{TEXT("fee"),TEXT("protection")}) ||
		!Id(Key) || Attempts.HasField(Key) || !A.HasField(TEXT("fee")) || !Item || !S.Free(*Item) || Int(*Item,TEXT("count")) != 1 ||
		Item->HasField(TEXT("inner")) || Item->HasField(TEXT("spawn")) || A.HasField(TEXT("draw")) || A.HasField(TEXT("score")) ||
		Int(A,TEXT("deadline")) <= C.Now) return C.Fail(TEXT("invalid_attempt"));
	if (!S.Access(Str(*Item,TEXT("container")),A)) return false;
	if (Bool(*Item,TEXT("locked"))) return C.Fail(TEXT("not_free"));
	if (S.Owner(Str(*Item,TEXT("container"))) != C.Issuer) return C.Fail(TEXT("not_yours"));
	if (!Selector(A,true) || !S.Matches(A,Target,*Item)) return C.Fail(TEXT("moved_on"));
	auto Record = Clone(A);
	Record->SetStringField(TEXT("issuer"),C.Issuer);
	Record->SetNumberField(TEXT("custody"),Int(*Item,TEXT("custody")));
	Record->SetNumberField(TEXT("birth"),Int(*Item,TEXT("birth")));
	Record->SetNumberField(TEXT("content_revision"),Int(*Item,TEXT("content_revision")));
	Record->SetStringField(TEXT("container"),Str(*Item,TEXT("container")));
	Record->SetStringField(TEXT("status"),TEXT("pending"));
	Record->RemoveField(TEXT("reason"));
	// Escrow the actual lot slices. A later refund cannot fabricate a generic
	// replacement or silently change the fee's quality, provenance or cost.
	FList Escrow;
	for (const auto* Name : {TEXT("fee"),TEXT("protection")})
	{
		const auto* Charge = Obj(A,Name);
		if (!Charge) continue;
		if (!S.Take(*Charge,&Escrow)) return false;
		if (Escrow.Num() > 128 || !S.Stacks.HasField(Target)) return C.Fail(TEXT("invalid_fee"));
		C.Emit(TEXT("item_taken"),*Charge);
	}
	Record->SetArrayField(TEXT("escrow"),Escrow);
	Attempts.SetObjectField(Key,Record);
	ShowAttempt(C,*Record);
	return Finish(S,TEXT("item_attempt_started"),*C.Output);
}

static bool RestoreAttempt(FStore& S, const FJsonObject& Record, const FJsonObject& A)
{
	auto& C = S.C;
	// A losing settlement request must never double as a refund claim.
	if (A.HasField(TEXT("draw")) || A.HasField(TEXT("score")) || A.HasField(TEXT("disconnect")) ||
		(!A.HasField(TEXT("to")) && !Bool(A,TEXT("refund")))) return C.Fail(TEXT("settled"));
	if (!OptionalIds(A,{TEXT("to")})) return C.Fail(TEXT("invalid_container"));
	if (!Record.HasField(TEXT("escrow")))
	{
		// Legacy pending rows stored only a fungible fee.
		const auto* Fee = Obj(Record,TEXT("fee"));
		if (!Fee || !Id(Str(*Fee,TEXT("item")))) return C.Fail(TEXT("invalid_fee"));
		FJsonObject Grant;
		Grant.SetStringField(TEXT("to"),Str(A,TEXT("to"),Str(*Fee,TEXT("from"))));
		if (S.Owner(Str(Grant,TEXT("to"))) != C.Issuer) return C.Fail(TEXT("not_yours"));
		Grant.SetStringField(TEXT("item"),Str(*Fee,TEXT("item")));
		Grant.SetNumberField(TEXT("count"),Int(*Fee,TEXT("count"),1));
		if (const auto* Access = Obj(A,TEXT("access"))) Grant.SetObjectField(TEXT("access"),Clone(*Access));
		Grant.SetBoolField(TEXT("verified"),Bool(A,TEXT("verified")));
		return S.Give(Grant,C.Now,false,true);
	}
	FJsonObject Auto;
	for (const auto& V : Arr(Record,TEXT("escrow")))
	{
		const auto& Row = *V->AsObject();
		const auto* Copy = Obj(Row,TEXT("piece"));
		if (!Copy) return C.Fail(TEXT("invalid_fee"));
		const auto Destination = Str(A,TEXT("to"),Str(*Copy,TEXT("container")));
		if (!S.Access(Destination,A)) return false;
		if (S.Owner(Destination) != C.Issuer || Bool(*Obj(S.Bags,Destination),TEXT("world"))) return C.Fail(TEXT("not_yours"));
		auto Key = Str(Row,TEXT("stack"));
		if (S.Stacks.HasField(Key)) Key.Reset();
		auto Piece = Clone(*Copy);
		Piece->SetNumberField(TEXT("custody"),Int(*Piece,TEXT("custody"))+1);
		if (!S.Place(Piece,Destination,Key,Auto)) return false;
	}
	return true;
}

static bool EndAttempt(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	auto& Attempts = Ensure(S.State,TEXT("attempts"));
	const auto Key = Str(A,TEXT("attempt"));
	if (!Obj(Attempts,Key)) return C.Fail(TEXT("invalid_attempt"));
	auto& Record = Ensure(Attempts,Key);
	if (Str(Record,TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("not_yours"));
	if (!OptionalFields(A,EJson::Boolean,{TEXT("disconnect"),TEXT("refund")})) return C.Fail(TEXT("invalid_attempt"));
	const auto Target = Str(Record,TEXT("stack"));
	const auto* Item = Obj(S.Stacks,Target);
	FString Status, Reason;
	if (Str(Record,TEXT("status")) == TEXT("refund_due"))
	{
		if (!RestoreAttempt(S,Record,A)) return false;
		Status = TEXT("refunded");
	}
	else if (Str(Record,TEXT("status")) != TEXT("pending")) return C.Fail(TEXT("settled"));
	else if (A.HasField(TEXT("to")) || A.HasField(TEXT("refund"))) return C.Fail(TEXT("not_ready"));
	else if (C.Now >= Int(Record,TEXT("deadline"))) { Status = TEXT("forfeited"); Reason = TEXT("timeout"); }
	else if (!Item || Int(*Item,TEXT("birth")) != Int(Record,TEXT("birth")) || Int(*Item,TEXT("custody")) != Int(Record,TEXT("custody")) ||
		Int(*Item,TEXT("content_revision")) != Int(Record,TEXT("content_revision")) || !S.Free(*Item) || Bool(*Item,TEXT("locked")) || Int(*Item,TEXT("count")) != 1 ||
		Item->HasField(TEXT("inner")) || Str(*Item,TEXT("container")) != Str(Record,TEXT("container")) ||
		S.Owner(Str(*Item,TEXT("container"))) != C.Issuer)
	{
		Status = TEXT("forfeited");
		Reason = TEXT("target_changed");
	}
	else if (Bool(A,TEXT("disconnect")))
	{
		if (A.HasField(TEXT("draw")) || A.HasField(TEXT("score"))) return C.Fail(TEXT("invalid_attempt"));
		Status = TEXT("refund_due");
		Reason = TEXT("disconnect");
	}
	else
	{
		if (!S.Access(Str(*Item,TEXT("container")),A)) return false;
		if (!OptionalFields(A,EJson::Number,{TEXT("score")}) || (Record.HasField(TEXT("requires")) && !A.HasField(TEXT("score"))))
			return C.Fail(TEXT("invalid_score"));
		Record.SetNumberField(TEXT("score"),Num(A,TEXT("score")));
		const bool Qualified = Num(A,TEXT("score")) >= Num(Record,TEXT("requires"));
		bool Success = false;
		if (Qualified)
		{
			double Draw = Num(A,TEXT("draw"),-1);
			if (Record.HasField(TEXT("seed")))
			{
				if (A.HasField(TEXT("draw"))) return C.Fail(TEXT("invalid_attempt"));
				const auto Stream = TEXT("item_attempt_v1|") + C.Issuer + TEXT("|") + Key + TEXT("|") + LexToString(Int(Record,TEXT("seed")));
				Draw = double(ESG::World::Draw(Stream,MAX_uint32))/double(MAX_uint32);
			}
			if (Draw < 0 || Draw >= 1) return C.Fail(TEXT("missing_draw"));
			Record.SetNumberField(TEXT("draw"),Draw);
			Success = Draw < Num(Record,TEXT("chance"),1);
		}
		auto& Updated = Ensure(S.Stacks,Target);
		if (Success)
		{
			const double Prior = Num(Updated,TEXT("quality"));
			if (Prior+1 <= Prior) return C.Fail(TEXT("invalid_quality"));
			Updated.SetNumberField(TEXT("quality"),Prior+1);
			Changed(Updated);
			Touch(Updated);
			Status = TEXT("success");
		}
		else
		{
			Reason = Qualified ? TEXT("roll") : TEXT("score");
			if (Record.HasField(TEXT("protection"))) Status = TEXT("protected");
			else if (Str(Record,TEXT("failure")) == TEXT("destroy"))
			{
				S.Stacks.RemoveField(Target);
				Status = TEXT("destroyed");
			}
			else if (Str(Record,TEXT("failure")) == TEXT("damage"))
			{
				Updated.SetNumberField(TEXT("quality"),FMath::Max(0.,Num(Updated,TEXT("quality"))-1.));
				Changed(Updated);
				Touch(Updated);
				Status = TEXT("damaged");
			}
			else Status = TEXT("failed");
		}
	}
	if (Status != TEXT("refund_due")) Record.RemoveField(TEXT("escrow"));
	Record.SetStringField(TEXT("status"),Status);
	if (!Reason.IsEmpty()) Record.SetStringField(TEXT("reason"),Reason);
	ShowAttempt(C,Record);
	return Finish(S,TEXT("item_attempt_") + Status,*C.Output);
}
#include "ESGItemMigration.inl"
}
void RegisterESGItems()
{
	FESGContext::Register(TEXT("items"), TEXT("item_migrate"), &ESGItems::Migrate);
	FESGContext::Register(TEXT("items"), TEXT("item_attachment_put"), &ESGItems::AttachmentPut);
	FESGContext::Register(TEXT("items"), TEXT("item_attachment_info"), &ESGItems::AttachmentInfo);
	FESGContext::Register(TEXT("items"), TEXT("item_attachment_collect"), &ESGItems::AttachmentCollect);
	FESGContext::Register(TEXT("items"), TEXT("item_export_check"), &ESGItems::ExportCheck);
	FESGContext::Register(TEXT("items"), TEXT("item_watch"), &ESGItems::Watch);
	FESGContext::Register(TEXT("items"), TEXT("item_revoke"), &ESGItems::Revoke);
	FESGContext::Register(TEXT("items"), TEXT("item_pin_read"), &ESGItems::PinRead);
	FESGContext::Register(TEXT("items"), TEXT("item_hold_settle"), &ESGItems::HoldSettle);
	FESGContext::Register(TEXT("items"), TEXT("item_reconcile_grants"), &ESGItems::ReconcileGrants);
	FESGContext::Register(TEXT("items"), TEXT("item_open"), &ESGItems::Session);
	FESGContext::Register(TEXT("items"), TEXT("item_close"), &ESGItems::Session);
	FESGContext::Register(TEXT("items"), TEXT("item_define"), &ESGItems::Define);
	FESGContext::Register(TEXT("items"), TEXT("item_container_add"), &ESGItems::AddBag);
	FESGContext::Register(TEXT("items"), TEXT("item_container_set"), &ESGItems::Resize);
	FESGContext::Register(TEXT("items"), TEXT("item_container_remove"), &ESGItems::RemoveBag);
	FESGContext::Register(TEXT("items"), TEXT("item_give"), &ESGItems::Give);
	FESGContext::Register(TEXT("items"), TEXT("item_move"), &ESGItems::Move);
	FESGContext::Register(TEXT("items"), TEXT("item_plan_move"), &ESGItems::PlanMove);
	FESGContext::Register(TEXT("items"), TEXT("item_take"), &ESGItems::Take);
	FESGContext::Register(TEXT("items"), TEXT("item_count"), &ESGItems::Count);
	FESGContext::Register(TEXT("items"), TEXT("item_compare"), &ESGItems::Compare);
	FESGContext::Register(TEXT("items"), TEXT("item_quote"), &ESGItems::Quote);
	FESGContext::Register(TEXT("items"), TEXT("item_attempt_status"), &ESGItems::AttemptStatus);
	FESGContext::Register(TEXT("items"), TEXT("item_weight"), &ESGItems::Count);
	FESGContext::Register(TEXT("items"), TEXT("item_tagged"), &ESGItems::Count);
	FESGContext::Register(TEXT("items"), TEXT("item_gives"), &ESGItems::Grants);
	FESGContext::Register(TEXT("items"), TEXT("item_room"), &ESGItems::Room);
	FESGContext::Register(TEXT("items"), TEXT("item_tidy"), &ESGItems::Tidy);
	FESGContext::Register(TEXT("items"), TEXT("item_inspect"), &ESGItems::Inspect);
	FESGContext::Register(TEXT("items"), TEXT("item_pin"), &ESGItems::Pin);
	FESGContext::Register(TEXT("items"), TEXT("item_change"), &ESGItems::Change);
	FESGContext::Register(TEXT("items"), TEXT("item_hold"), &ESGItems::Hold);
	FESGContext::Register(TEXT("items"), TEXT("item_hold_expire"), &ESGItems::Release);
	FESGContext::Register(TEXT("items"), TEXT("item_release"), &ESGItems::Release);
	FESGContext::Register(TEXT("items"), TEXT("item_expire"), &ESGItems::Expire);
	FESGContext::Register(TEXT("items"), TEXT("item_use"), &ESGItems::Use);
	FESGContext::Register(TEXT("items"), TEXT("item_recipe"), &ESGItems::Recipe);
	FESGContext::Register(TEXT("items"), TEXT("item_job_quote"), &ESGItems::PrepareRecipe);
	FESGContext::Register(TEXT("items"), TEXT("item_job_status"), &ESGItems::JobStatus);
	FESGContext::Register(TEXT("items"), TEXT("item_job_start"), &ESGItems::StartJob);
	FESGContext::Register(TEXT("items"), TEXT("item_job_complete"), &ESGItems::CompleteJob);
	FESGContext::Register(TEXT("items"), TEXT("item_job_collect"), &ESGItems::CollectJob);
	FESGContext::Register(TEXT("items"), TEXT("item_job_cancel"), &ESGItems::CancelJob);
	FESGContext::Register(TEXT("items"), TEXT("item_attempt_start"), &ESGItems::StartAttempt);
	FESGContext::Register(TEXT("items"), TEXT("item_attempt_end"), &ESGItems::EndAttempt);
}
