// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemWork.h"
#include "ESGPlan.h"

namespace ESGItems
{
static const TCHAR* const MovedOn = TEXT("moved_on");

/** The reason of an operation, or the one that the plan gives. */
static FString Cause(const FJsonObject& A, const TCHAR* Default) { return Str(A,TEXT("cause"),Default); }
/** A cause that the plan gives counts for every line of a move. */
static void KeepCause(FStore& S, const FJsonObject& A) { if (A.HasField(TEXT("cause"))) S.Causes.Reset(); }

/** The transfers of an operation for its answer. */
static void Answer(FStore& S)
{
	auto& C = S.C;
	if (S.Transfers.IsEmpty()) return;
	TSet<FString> Stacks;
	for (const auto& V : S.Transfers)
	{
		auto& Part = *V->AsObject();
		Part.RemoveField(TEXT("moved_cost"));
		Stacks.Add(Str(Part,TEXT("stack")));
		if (const auto* Final = S.Stack(Str(Part,TEXT("stack"))))
			for (const auto* K : {TEXT("item"),TEXT("container"),TEXT("slot"),TEXT("revision")}) if (Final->HasField(K)) Part.SetField(K,Final->TryGetField(K));
	}
	// A receipt keeps this answer. A large grant only says how much more there was.
	const bool bMore = S.TransferCount > 64;
	if (bMore) S.Transfers.SetNum(FMath::Min(S.Transfers.Num(),64));
	C.Output->SetArrayField(TEXT("transfers"),S.Transfers);
	if (bMore) C.Output->SetNumberField(TEXT("transfer_count"),S.TransferCount);
}

// ---- Containers

static bool Bag(FESGContext& C, const FJsonObject& A, bool Create)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("container"));
	if (!Id(Name) || (S.Bag(Name) != nullptr) == Create) return C.Fail(TEXT("invalid_container"));
	if (!ValidLimits(C,A)) return false;
	if (A.HasField(TEXT("kind")) && !Obj(S.Rows(TEXT("kinds")),Str(A,TEXT("kind")))) return C.Fail(TEXT("unknown_container_kind"));
	bool bContents = false;
	if (Create)
	{
		const auto Key = Str(A,TEXT("parent"));
		if (A.HasField(TEXT("parent")))
		{
			if (A.HasField(TEXT("world")) || A.HasField(TEXT("shared"))) return C.Fail(TEXT("invalid_container"));
			const auto* Parent = S.Stack(Key);
			if (!Parent) return C.Fail(TEXT("missing"));
			const FString Around = Str(*Parent,TEXT("container"));
			if (!S.Access(Around,A)) return false;
			if (A.HasField(TEXT("owner")) && Str(A,TEXT("owner")) != S.Owner(Around)) return C.Fail(TEXT("bad_owner"));
			if (!S.Free(*Parent) || Parent->HasField(TEXT("inner")) || Int(*Parent,TEXT("count")) != 1) return C.Fail(TEXT("not_free"));
		}
		else if (!Id(Str(A,TEXT("owner")))) return C.Fail(TEXT("bad_owner"));
		if (!OptionalFields(A,EJson::Boolean,{TEXT("world"),TEXT("shared")})) return C.Fail(TEXT("invalid_container"));
		auto& B = S.EditBag(Name);
		// A name can serve again. The number tells whoever still means the earlier container.
		B.SetNumberField(TEXT("birth"),S.Advance(TEXT("container_sequence")));
		if (A.HasField(TEXT("parent")))
		{
			B.SetStringField(TEXT("parent"),Key);
			auto& Row = S.Edit(Key);
			Row.SetStringField(TEXT("inner"),Name);
			Touch(Row);
		}
		else
		{
			B.SetStringField(TEXT("owner"),Str(A,TEXT("owner")));
			if (Bool(A,TEXT("world"))) B.SetBoolField(TEXT("world"),true);
			if (A.HasField(TEXT("shared"))) B.SetBoolField(TEXT("shared"),Bool(A,TEXT("shared")));
		}
	}
	// Only the host gives a container away or closes it for others. That needs no look into it.
	else if ((C.bResolvedIntent || C.VisibleQuestions || !(A.HasField(TEXT("owner")) || A.HasField(TEXT("shared")))) && !S.Access(Name,A)) return false;
	if (S.Held(Name)) return C.Fail(TEXT("not_free"));
	const FSpots Was = Create ? FSpots() : NotePlaces(S,Name);
	if (!Create)
	{
		static const TSet<FString> Clearable = Words(TEXT("slots columns stack_limit max_weight joins binds role slot_names accepts deposits travels kind"));
		const auto& Old = *S.Bag(Name);
		const FString Owner = Str(A,TEXT("owner"));
		const bool bOwner = A.HasField(TEXT("owner")) && Owner != Str(Old,TEXT("owner")), bShared = A.HasField(TEXT("shared")) && Bool(A,TEXT("shared")) != Bool(Old,TEXT("shared"));
		if ((bOwner || bShared) && (Old.HasField(TEXT("parent")) || Bool(Old,TEXT("world")) || (bOwner && !Id(Owner)))) return C.Fail(TEXT("invalid_container"));
		// Whose container it is and who may look into it are permissions. The decision of a guest never changes one.
		if ((bOwner || bShared) && C.bResolvedIntent) return C.Fail(TEXT("host_only"));
		for (const auto& V : Arr(A,TEXT("clear")))
			if (V->Type != EJson::String || !Clearable.Contains(V->AsString()) || A.HasField(V->AsString())) return C.Fail(TEXT("invalid_limit"));
		const FRules Before = S.Rules(Old);
		if (bOwner || bShared || (Bool(A,TEXT("binds")) && !Before.bBinds))
		{
			// Everything inside changes hands, gets bound, or belongs to nobody while others may take it. Reserved
			// things stay where they are promised.
			TArray<FString> Inside;
			bool bHeld = false;
			S.Each(Name,[&](const FString& Key, const FEntry& E, const FString&) { Inside.Add(Key); bHeld |= E.bHeld; });
			if (bOwner && bHeld) return C.Fail(TEXT("not_free"));
			for (const auto& Key : Inside)
			{
				if (bOwner && !S.Allows(*S.Stack(Key),TEXT("trade"))) return C.Fail(TEXT("not_allowed"));
				auto& Row = S.Edit(Key);
				if (!bOwner) continue;
				Row.SetNumberField(TEXT("custody"),Int(Row,TEXT("custody")) + 1);
				Touch(Row);
			}
		}
		auto& B = S.EditBag(Name);
		if (bOwner) B.SetStringField(TEXT("owner"),Owner);
		if (bShared) B.SetBoolField(TEXT("shared"),Bool(A,TEXT("shared")));
		// Whoever looked into it did so with the rights of the earlier owner.
		if (bOwner || bShared) B.RemoveField(TEXT("access"));
		for (const auto& V : Arr(A,TEXT("clear"))) B.RemoveField(V->AsString());
		bContents = bOwner || bShared || A.HasField(TEXT("role")) || A.HasField(TEXT("kind")) || A.HasField(TEXT("clear"));
	}
	auto& B = S.EditBag(Name);
	CopyLimits(A,B);
	if (A.HasField(TEXT("kind"))) B.SetStringField(TEXT("kind"),Str(A,TEXT("kind")));
	if (!Create) KeepPlaces(S,Name,Was);
	S.Reopen(Name,bContents);
	const auto Note = FNote().Id(TEXT("container"),Name).Id(TEXT("owner"),S.Owner(Name)).From(A,{TEXT("kind"),TEXT("parent"),TEXT("slots"),TEXT("role")}).Flag(TEXT("added"),Create);
	return S.Finish(TEXT("item_container_changed"),Note.Row,Cause(A,TEXT("trade")));
}
static bool AddBag(FESGContext& C, const FJsonObject& A) { return Bag(C,A,true); }
static bool Resize(FESGContext& C, const FJsonObject& A) { return Bag(C,A,false); }

static bool RemoveBag(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("container")), Contents = Str(A,TEXT("contents"),TEXT("refuse"));
	const auto* B = S.Bag(Name);
	if (!B || S.Held(Name)) return C.Fail(TEXT("not_free"));
	if (!S.Access(Name,A)) return false;
	TArray<FString> Inside, Direct, Bags{Name};
	bool bHeld = false;
	S.Each(Name,[&](const FString& Key, const FEntry& E, const FString& In)
	{
		Inside.Add(Key);
		if (In == Name) Direct.Add(Key);
		if (!E.Inner.IsEmpty()) Bags.Add(E.Inner);
		bHeld |= E.bHeld;
	});
	const FString Owner = S.Owner(Name), Parent = Str(*B,TEXT("parent"));
	// Somebody still has a claim on what is reserved, whatever the owner of the container wants.
	if (Inside.Num() && (Contents == TEXT("refuse") || bHeld)) return C.Fail(TEXT("not_empty"));
	if (Inside.Num() && Contents == TEXT("move"))
	{
		auto Work = MakeShared<FJsonObject>();
		FList Lines;
		Direct.Sort([&](const FString& L, const FString& R) { return S.In(Name).Stacks[L].Slot != S.In(Name).Stacks[R].Slot ? S.In(Name).Stacks[L].Slot < S.In(Name).Stacks[R].Slot : L < R; });
		for (const auto& Key : Direct)
		{
			auto Line = MakeShared<FJsonObject>();
			Line->SetStringField(TEXT("stack"),Key);
			Line->SetStringField(TEXT("from"),Name);
			Line->SetStringField(TEXT("to"),Str(A,TEXT("to")));
			if (S.Stack(Key)->HasField(TEXT("spawn"))) Line->SetField(TEXT("spawn"),S.Stack(Key)->TryGetField(TEXT("spawn")));
			Lines.Add(Value(Line));
		}
		for (const auto* K : {TEXT("verified"),TEXT("access")}) if (A.HasField(K)) Work->SetField(K,A.TryGetField(K));
		Work->SetArrayField(TEXT("moves"),Lines);
		S.bEverything = true;
		if (!S.Move(*Work)) return false;
		KeepCause(S,A);
		Bags = {Name};
	}
	else S.RemoveAll(Inside);
	if (!Parent.IsEmpty())
	{
		auto& Row = S.Edit(Parent);
		Row.RemoveField(TEXT("inner"));
		Touch(Row);
	}
	for (const auto& Gone : Bags) S.Family(TEXT("containers")).RemoveField(Gone);
	const auto Note = FNote().Id(TEXT("container"),Name).Id(TEXT("owner"),Owner).Id(TEXT("contents"),Contents).Number(TEXT("stacks"),Inside.Num());
	C.Output->SetNumberField(TEXT("stacks"),Inside.Num());
	return S.Finish(TEXT("item_container_removed"),Note.Row,Cause(A,Contents == TEXT("move") ? TEXT("move") : TEXT("destroyed")));
}

static bool Session(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("container"));
	const auto* B = S.Bag(Name);
	if (!B || !Bool(*B,TEXT("shared"))) return C.Fail(TEXT("invalid_container"));
	const auto* Grants = Obj(*B,TEXT("access"));
	if (C.Operation == TEXT("item_close"))
	{
		const auto* Current = Grants ? Obj(*Grants,C.Issuer) : nullptr;
		if (!Current || Int(*Current,TEXT("generation")) != Int(A,TEXT("generation"))) return C.Fail(TEXT("access_expired"));
		Ensure(S.EditBag(Name),TEXT("access")).RemoveField(C.Issuer);
		C.EmitOwned(TEXT("item_closed"),FNote().Id(TEXT("container"),Name).Row);
		return true;
	}
	if (!OptionalFields(A,EJson::Boolean,{TEXT("read_only")}) || !Bool(A,TEXT("verified")) || Int(A,TEXT("ttl")) < 1 || Int(A,TEXT("ttl")) > MAX_int32) return C.Fail(TEXT("access_denied"));
	const int64 Generation = S.Advance(TEXT("access_sequence"));
	auto& Tokens = Ensure(S.EditBag(Name),TEXT("access"));
	for (const auto& Viewer : Ordered(Tokens))
		if (Int(*Obj(Tokens,Viewer),TEXT("until")) <= C.Now) Tokens.RemoveField(Viewer);
	auto& Entry = Ensure(Tokens,C.Issuer);
	Entry.SetNumberField(TEXT("generation"),Generation);
	Entry.SetBoolField(TEXT("read_only"),Bool(A,TEXT("read_only")));
	Entry.SetNumberField(TEXT("until"),C.Now + Int(A,TEXT("ttl")));
	C.Output = Clone(Entry);
	C.EmitOwned(TEXT("item_opened"),FNote().Id(TEXT("container"),Name).From(Entry,{TEXT("until"),TEXT("read_only")}).Row);
	return true;
}

static bool Revoke(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("container")), Viewer = Str(A,TEXT("viewer"));
	const auto* B = S.Bag(Name);
	if (C.bResolvedIntent || !B || !Bool(*B,TEXT("shared")) || !Id(Viewer)) return C.Fail(TEXT("access_denied"));
	const auto* Grants = Obj(*B,TEXT("access"));
	const auto* Existing = Grants ? Obj(*Grants,Viewer) : nullptr;
	if (!Existing || Int(*Existing,TEXT("generation")) != Int(A,TEXT("generation"))) return C.Fail(TEXT("access_expired"));
	Ensure(S.EditBag(Name),TEXT("access")).RemoveField(Viewer);
	C.EmitOwned(TEXT("item_access_revoked"),FNote().Id(TEXT("container"),Name).Id(TEXT("viewer"),Viewer).Row);
	return true;
}

// ---- Give, move and take

static bool GiveOne(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	if (!S.Give(A,C.Now)) return false;
	const FString Container = Str(A,TEXT("to")), Owner = S.Owner(Container);
	C.Output->SetStringField(TEXT("container"),Container);
	C.Output->SetNumberField(TEXT("count"),Int(A,TEXT("count"),1));
	auto Note = FNote().Id(TEXT("item"),Str(A,TEXT("item"))).Number(TEXT("count"),Int(A,TEXT("count"),1)).Id(TEXT("to"),Container).Id(TEXT("container"),Container)
		.Id(TEXT("owner"),Owner).Id(TEXT("stack"),S.TransferCount == 1 ? Str(*C.Output,TEXT("stack")) : FString()).Id(TEXT("cause"),Cause(A,TEXT("grant")));
	if (!S.Finish(TEXT("item_given"),Note.Row,Cause(A,TEXT("grant")))) return false;
	Answer(S);
	return true;
}

static bool Give(FESGContext& C, const FJsonObject& A)
{
	const auto& Others = Arr(A,TEXT("or_to"));
	const bool bPerson = !A.HasField(TEXT("to"));
	if (Others.IsEmpty() && !bPerson) return GiveOne(C,A);
	// The whole grant goes to the first container that takes all of it. Only a definite refusal leads on.
	static const TSet<FString> Definite = Words(TEXT("no_room too_heavy not_accepted stack_limit not_free too_many bound confined"));
	TArray<FString> Places;
	if (bPerson) Places = FStore(C).PlacesOf(Str(A,TEXT("owner"),C.Issuer),A);
	else Places.Add(Str(A,TEXT("to")));
	for (const auto& V : Others) if (V->Type == EJson::String) Places.AddUnique(V->AsString());
	for (const auto& Place : Places)
	{
		auto One = Clone(A);
		for (const auto* K : {TEXT("or_to"),TEXT("owner"),TEXT("roles")}) One->RemoveField(K);
		One->SetStringField(TEXT("to"),Place);
		if (Places.Num() == 1) return GiveOne(C,*One);
		FString Refusal;
		if (C.Attempt([&] { C.Output = MakeShared<FJsonObject>(); return GiveOne(C,*One); },Refusal)) return true;
		if (!Definite.Contains(Refusal)) return C.Fail(Refusal);
	}
	return C.Fail(TEXT("no_place"));
}

static bool Move(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto& Lines = Arr(A,TEXT("moves"));
	const auto& First = Lines.Num() && Lines[0]->Type == EJson::Object ? *Lines[0]->AsObject() : A;
	const auto* Source = S.Stack(Str(First,TEXT("stack")));
	auto Note = FNote().Number(TEXT("lines"),FMath::Max(1,Lines.Num()));
	if (Lines.Num() <= 1)
	{
		Note.From(First,{TEXT("stack"),TEXT("from"),TEXT("to")}).Id(TEXT("item"),Source ? Str(*Source,TEXT("item")) : FString());
		Note.Number(TEXT("count"),Int(First,TEXT("count"),Source ? S.Usable(*Source) : 0));
	}
	if (!S.Move(A))
	{
		if (Lines.Num()) C.Where = FString::Printf(TEXT("moves[%d]"),S.Line);
		return false;
	}
	KeepCause(S,A);
	if (!S.Finish(TEXT("item_moved"),Note.Row,Cause(A,TEXT("move")))) return false;
	C.Output->SetNumberField(TEXT("view_revision"),S.Header(TEXT("view_revision")));
	Answer(S);
	return true;
}

static bool Take(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	if (!S.Take(A)) return false;
	const auto& Chosen = Arr(*C.Output,TEXT("selection"));
	int64 Units = 0;
	TSet<FString> Items;
	FString Owner;
	for (const auto& V : Chosen)
	{
		const auto& Row = *V->AsObject();
		Units += Int(Row,TEXT("count"));
		Items.Add(Str(Row,TEXT("item")));
		Owner = S.Owner(Str(Row,TEXT("container")));
	}
	auto Note = FNote().Id(TEXT("owner"),Owner).Number(TEXT("count"),Units).Number(TEXT("stacks"),Chosen.Num()).Id(TEXT("cause"),Cause(A,TEXT("spent"))).From(A,{TEXT("from"),TEXT("purpose")});
	if (Items.Num() == 1) Note.Id(TEXT("item"),*Items.CreateConstIterator());
	if (Chosen.Num() == 1) Note.Id(TEXT("stack"),Str(*Chosen[0]->AsObject(),TEXT("stack")));
	return S.Finish(TEXT("item_taken"),Note.Row,Cause(A,TEXT("spent")));
}

// ---- Tidy

struct FPart { FString Key, Title; double Rank = 0.; };
/** The stacks that a sort may move, in their new order. What is locked, reserved, a bag or overdue stays. */
static bool SortParts(FStore& S, const FJsonObject& A, TArray<FPart>& Parts)
{
	auto& C = S.C;
	const auto Name = Str(A,TEXT("container")), Method = Str(A,TEXT("sort"),TEXT("stack"));
	if (!S.Bag(Name) || S.Held(Name)) return C.Fail(TEXT("not_free"));
	if (!S.Access(Name,A)) return false;
	// Each named place has its own meaning. Nothing there is out of order.
	if (S.Rules(*S.Bag(Name)).HasNames()) return C.Fail(TEXT("fixed_places"));
	if (!OptionalIds(A,{TEXT("sort")}) || (Method != TEXT("stack") && Method != TEXT("title") && Method != TEXT("quality") && Method != TEXT("value"))) return C.Fail(TEXT("invalid_sort"));
	for (const auto& Pair : S.In(Name).Stacks)
	{
		const auto& E = Pair.Value;
		if (E.bSpawn || E.bLocked || E.bHeld || !E.Inner.IsEmpty() || S.Spoiled(E)) continue;
		auto& Part = Parts.AddDefaulted_GetRef();
		Part.Key = Pair.Key;
		const auto* D = S.Definition(E.Item);
		if (Method == TEXT("title")) Part.Title = D ? Str(*D,TEXT("title"),E.Item) : E.Item;
		else if (Method == TEXT("quality")) Part.Rank = -Num(*S.Stack(Pair.Key),TEXT("quality"));
		else if (Method == TEXT("value")) Part.Rank = D ? -Num(*D,TEXT("value")) : 0.;
	}
	Parts.Sort([](const FPart& L, const FPart& R)
	{
		if (L.Rank != R.Rank) return L.Rank < R.Rank;
		if (const int32 Order = L.Title.Compare(R.Title,ESearchCase::CaseSensitive)) return Order < 0;
		return L.Key.Compare(R.Key,ESearchCase::CaseSensitive) < 0;
	});
	return true;
}

static bool Tidy(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("container"));
	TArray<FPart> Parts;
	if (!SortParts(S,A,Parts)) return false;
	const FRules B = S.Rules(*S.Bag(Name));
	int32 Merged = 0, Moved = 0;
	// Combine first. Of each kind only one stack is open at a time, so a full storage room takes one pass.
	TMap<FString,FString> Open;
	TArray<FString> Rest, Loose;
	for (const auto& Part : Parts)
	{
		const auto& Row = *S.Stack(Part.Key);
		const auto& D = S.DefinitionOf(Row);
		const int64 Cap = FMath::Min(Int(D,TEXT("max_stack"),1),B.StackLimit);
		int64 Left = Int(Row,TEXT("count"));
		if (B.bJoins && Cap > 1 && Left < Cap && !Linked(Row))
		{
			const FString Kind = MatchKey(D,Row);
			const FString Receiver = Open.FindRef(Kind);
			if (!Receiver.IsEmpty())
			{
				const auto& Known = *S.Stack(Receiver);
				const int64 Units = FMath::Min(Cap - Int(Known,TEXT("count")),Left);
				bool bEligible = true;
				if (Units > 0 && Difference(D,Known,Row,TEXT("stack"),bEligible).IsEmpty() && Mixes(D,Known,Row,Units,Left) &&
					Arr(Known,TEXT("lots")).Num() + Arr(Row,TEXT("lots")).Num() <= MaxSeparateLots)
				{
					const auto Units_ = S.Lift(Part.Key,Units);
					if (!Units_ || !S.Blend(Receiver,*Units_,Units)) return false;
					++Merged;
					Left -= Units;
					if (!Left) S.FollowMerge(Part.Key,Receiver,Name);
				}
			}
			if (!Left) continue;
			const FString Still = Open.FindRef(Kind);
			if (Still.IsEmpty() || Int(*S.Stack(Still),TEXT("count")) >= Cap) Open.Add(Kind,Part.Key);
		}
		Rest.Add(Part.Key);
	}
	const TSet<FString> Free(Rest);
	TBitArray<> Taken(false,B.Places);
	for (const auto& Pair : S.In(Name).Stacks)
	{
		const auto& E = Pair.Value;
		if (E.bSlotless || E.Slot < 0 || Free.Contains(Pair.Key)) continue;
		for (int32 Y=0; Y<(B.Columns ? E.Height : 1); ++Y)
			for (int32 X=0; X<(B.Columns ? E.Width : 1); ++X)
				if (const int32 Cell = E.Slot + Y * B.Columns + X; Cell < B.Places) Taken[Cell] = true;
	}
	for (const auto& Key : Rest) if (!Bool(S.DefinitionOf(*S.Stack(Key)),TEXT("slotless"))) Loose.Add(Key);
	TArray<int32> Slots;
	TBitArray<> Turns;
	if (Loose.Num() && !S.Arrange(B,Loose,Taken,Slots,Turns)) return false;
	for (int32 I=0; I<Loose.Num(); ++I)
	{
		// What already lies in its place keeps its revision, so sorting twice changes nothing.
		const auto& Known = *S.Stack(Loose[I]);
		if (Int(Known,TEXT("slot"),-1) == Slots[I] && Bool(Known,TEXT("turn")) == Turns[I]) continue;
		auto& Row = S.Edit(Loose[I]);
		Row.SetNumberField(TEXT("slot"),Slots[I]);
		if (Turns[I]) Row.SetBoolField(TEXT("turn"),true);
		else Row.RemoveField(TEXT("turn"));
		Touch(Row);
		++Moved;
	}
	C.Output->SetNumberField(TEXT("merged"),Merged);
	C.Output->SetNumberField(TEXT("moved"),Moved);
	const auto Note = FNote().Id(TEXT("container"),Name).Id(TEXT("owner"),S.Owner(Name)).Id(TEXT("sort"),Str(A,TEXT("sort"),TEXT("stack"))).Number(TEXT("merged"),Merged).Number(TEXT("moved"),Moved);
	return S.Finish(TEXT("item_tidied"),Note.Row,TEXT("tidy"));
}

// ---- Preview of a gesture

// Translate one approved gesture into an ordinary, revision-checked item_move. Authorize both ends before
// looking up any stack, including swap partners.
static bool PlanMove(FESGContext& C, const FJsonObject& A)
{
	if (C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	const auto Gesture = Str(A,TEXT("gesture"));
	const bool Sorting = Gesture == TEXT("sort"), Swapping = Gesture == TEXT("swap"), Splitting = Gesture == TEXT("split");
	const bool Drag = Gesture == TEXT("drag") || Gesture == TEXT("equip");
	const bool Automatic = Gesture == TEXT("free") || Gesture == TEXT("quick");
	if ((!Sorting && !Swapping && !Splitting && !Drag && !Automatic && Gesture != TEXT("pickup") && Gesture != TEXT("drop")) ||
		!OptionalIds(A,{TEXT("stack"),TEXT("other"),TEXT("from"),TEXT("to"),TEXT("container"),TEXT("slot_name"),TEXT("sort")}) ||
		!OptionalIntegers(A,{TEXT("slot")},0,Unbounded - 1) || !OptionalFields(A,EJson::Boolean,{TEXT("turn"),TEXT("other_turn"),TEXT("verified")}) ||
		!OptionalIntegers(A,{TEXT("revision"),TEXT("other_revision"),TEXT("spawn"),TEXT("custody"),TEXT("birth")},1) ||
		!CountValid(A) || (A.HasField(TEXT("slot_name")) && A.HasField(TEXT("slot")))) return C.Fail(TEXT("bad_gesture"));
	const auto From = Str(A,Sorting ? TEXT("container") : TEXT("from"));
	const auto To = Str(A,TEXT("to"),From);
	const bool Anchored = A.HasField(TEXT("slot_name")) || A.HasField(TEXT("slot"));
	if ((!Sorting && (!A.HasField(TEXT("stack")) || !A.HasField(TEXT("revision")))) ||
		(Sorting && (A.HasField(TEXT("from")) || A.HasField(TEXT("to")) || A.HasField(TEXT("stack")) || A.HasField(TEXT("count")) || A.HasField(TEXT("revision")) || A.HasField(TEXT("spawn")) || A.HasField(TEXT("birth")) || A.HasField(TEXT("custody")))) ||
		(!Sorting && (A.HasField(TEXT("sort")) || A.HasField(TEXT("container")))) || (Drag && !Anchored) ||
		(!Anchored && !Swapping && A.HasField(TEXT("turn"))) || (Anchored && (Sorting || Automatic || Swapping)) ||
		(Swapping && (A.HasField(TEXT("count")) || !A.HasField(TEXT("other")) || !A.HasField(TEXT("other_revision")))) ||
		(!Swapping && (A.HasField(TEXT("other")) || A.HasField(TEXT("other_revision")) || A.HasField(TEXT("other_turn")))) ||
		(Gesture == TEXT("quick") && From == To)) return C.Fail(TEXT("bad_gesture"));

	// The private view owns its event sink and any attachment-copy statements. Nothing from the proposed
	// transfer is attached to the enclosing command.
	FESGContext Trial = C;
	FESQLCommand Discarded;
	Trial.Root = ESG::Share(*C.Root);
	Trial.Output = MakeShared<FJsonObject>();
	Trial.Operation = TEXT("item_move");
	Trial.ExtraWrites = &Discarded;
	Trial.Authority.Reset();
	Trial.Events.Reset();
	FStore S(Trial);
	// A preview that explains itself answers a refusal with the reason and the line instead of failing.
	auto Refuse = [&](const FString& Reason)
	{
		if (!Bool(A,TEXT("explain"))) return C.Fail(Reason);
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetBoolField(TEXT("value"),false);
		C.Output->SetStringField(TEXT("reason"),Reason);
		C.Output->SetNumberField(TEXT("line"),S.Line);
		return true;
	};
	auto Plan = MakeShared<FJsonObject>();
	Plan->SetStringField(TEXT("do"),TEXT("item_move"));
	Plan->SetStringField(TEXT("planned_for"),C.Issuer);
	auto& Observed = Ensure(*Plan,TEXT("observed"));
	const int64 Revision = S.Header(TEXT("view_revision"));
	TMap<FString,double> Initial;
	for (const auto& End : {From,To})
	{
		TArray<FString> Chain;
		if (!S.Path(End,Chain)) return C.Fail(TEXT("access_denied"));
		const auto& Root = *S.Bag(Chain.Last());
		const bool bShared = Bool(Root,TEXT("shared"));
		if (!bShared && !Bool(Root,TEXT("world")) && Str(Root,TEXT("owner")) != C.Issuer) return C.Fail(TEXT("access_denied"));
		if (!S.Access(End,A)) return C.Fail(Trial.Error);
		Observed.SetNumberField(Chain.Last(),S.View(Chain.Last()));
		if (bShared) Ensure(*Plan,TEXT("access")).SetNumberField(Chain.Last(),Int(*Obj(A,TEXT("access")),Chain.Last()));
		for (const auto& Bag : Chain) Initial.Add(Bag,Num(*S.Bag(Bag),TEXT("weight")));
	}
	const bool FromWorld = Bool(*S.Bag(From),TEXT("world")), ToWorld = Bool(*S.Bag(To),TEXT("world"));
	if ((FromWorld && Gesture != TEXT("pickup")) || (ToWorld && Gesture != TEXT("drop")) ||
		(Gesture == TEXT("pickup") && !FromWorld) || (Gesture == TEXT("drop") && !ToWorld)) return C.Fail(TEXT("bad_gesture"));

	FList Lines;
	auto Add = [&](const FString& Key, const FJsonObject& Data, const FString& Destination)
	{
		auto Line = MakeShared<FJsonObject>();
		Line->SetStringField(TEXT("stack"),Key);
		Line->SetStringField(TEXT("from"),Str(Data,TEXT("container")));
		Line->SetStringField(TEXT("to"),Destination);
		for (const auto* K : {TEXT("birth"),TEXT("custody"),TEXT("revision"),TEXT("count"),TEXT("spawn")})
			if (Data.HasField(K)) Line->SetField(K,Data.TryGetField(K));
		Lines.Add(Value(Line));
		return Line;
	};
	if (Sorting)
	{
		TArray<FPart> Parts;
		if (!SortParts(S,A,Parts)) return Refuse(Trial.Error);
		if (Parts.IsEmpty()) return Refuse(TEXT("fixed_places"));
		if (Parts.Num() > 128) return Refuse(TEXT("bad_move"));
		for (const auto& Part : Parts) Add(Part.Key,*S.Stack(Part.Key),From);
		Plan->SetBoolField(TEXT("ordered"),true);
	}
	else
	{
		const auto Key = Str(A,TEXT("stack"));
		const auto* Source = S.Stack(Key);
		if (!Source || Str(*Source,TEXT("container")) != From || Int(*Source,TEXT("revision")) != Int(A,TEXT("revision")) ||
			Source->HasField(TEXT("spawn")) != A.HasField(TEXT("spawn")) || Int(*Source,TEXT("spawn")) != Int(A,TEXT("spawn")) ||
			(A.HasField(TEXT("birth")) && Int(*Source,TEXT("birth")) != Int(A,TEXT("birth"))) ||
			(A.HasField(TEXT("custody")) && Int(*Source,TEXT("custody")) != Int(A,TEXT("custody")))) return Refuse(MovedOn);
		if (Gesture == TEXT("quick") && Bool(*Source,TEXT("locked"))) return Refuse(TEXT("not_free"));
		const int64 Held = S.Usable(*Source), Count = Int(A,TEXT("count"),Held);
		if (Count > Held || Count < 1 || (Splitting && Count >= Int(*Source,TEXT("count")))) return Refuse(Held < 1 ? TEXT("not_free") : TEXT("bad_quantity"));
		auto Line = Add(Key,*Source,To);
		Line->SetNumberField(TEXT("count"),Count);
		if (Splitting || Gesture == TEXT("free")) Line->SetBoolField(TEXT("separate"),true);
		if (Bool(A,TEXT("join_locked"))) Line->SetBoolField(TEXT("join_locked"),true);
		if (Swapping)
		{
			const auto Other = Str(A,TEXT("other"));
			const auto* Receiver = S.Stack(Other);
			if (Key == Other || !Receiver || Str(*Receiver,TEXT("container")) != To || Int(*Receiver,TEXT("revision")) != Int(A,TEXT("other_revision"))) return Refuse(MovedOn);
			if (!Source->HasField(TEXT("slot")) || !Receiver->HasField(TEXT("slot"))) return Refuse(TEXT("bad_gesture"));
			auto Back = Add(Other,*Receiver,From);
			Back->SetNumberField(TEXT("slot"),Int(*Source,TEXT("slot")));
			Back->SetBoolField(TEXT("turn"),Bool(A,TEXT("other_turn"),Bool(*Receiver,TEXT("turn"))));
			Line->SetNumberField(TEXT("slot"),Int(*Receiver,TEXT("slot")));
			Line->SetBoolField(TEXT("turn"),Bool(A,TEXT("turn"),Bool(*Source,TEXT("turn"))));
		}
		else if (Anchored)
		{
			int64 Slot = Int(A,TEXT("slot"));
			if (A.HasField(TEXT("slot_name")))
			{
				Slot = FStore::NamedSlot(S.Rules(*S.Bag(To)),Str(A,TEXT("slot_name")));
				if (Slot < 0) return Refuse(TEXT("invalid_slot"));
			}
			Line->SetNumberField(TEXT("slot"),Slot);
			Line->SetBoolField(TEXT("turn"),Bool(A,TEXT("turn")));
		}
	}
	Plan->SetArrayField(TEXT("moves"),Lines);
	// A successful preview never grants reach. The host supplies it again on commit.
	Plan->SetBoolField(TEXT("verified"),Bool(A,TEXT("verified")));
	if (!S.Move(*Plan) || !S.Finish(TEXT("item_moved"),MakeShared<FJsonObject>(),TEXT("move"))) return Refuse(Trial.Error);
	if (S.TransferCount > S.Transfers.Num()) return Refuse(TEXT("preview_limit"));
	Plan->RemoveField(TEXT("verified"));

	for (const auto& V : S.Transfers)
	{
		auto& Part = *V->AsObject();
		const auto& Final = *S.Stack(Str(Part,TEXT("stack")));
		for (const auto* K : {TEXT("item"),TEXT("container"),TEXT("slot"),TEXT("turn"),TEXT("birth"),TEXT("revision"),TEXT("custody"),TEXT("spawn"),TEXT("cost")})
			if (Final.HasField(K)) Part.SetField(K,Final.TryGetField(K));
		Part.SetNumberField(TEXT("total"),Int(Final,TEXT("count")));
		TArray<int32> Used;
		if (!FStore::Cells(S.Rules(*S.Bag(Str(Final,TEXT("container")))),S.DefinitionOf(Final),int32(Int(Final,TEXT("slot"))),Bool(Final,TEXT("turn")),Used)) return Refuse(TEXT("no_room"));
		FList Cells;
		for (int32 Cell : Used) Cells.Add(MakeShared<FJsonValueNumber>(Cell));
		Part.SetArrayField(TEXT("cells"),Cells);
	}
	auto& Weights = Ensure(*C.Output,TEXT("weights"));
	for (const auto& Pair : Initial) Weights.SetNumberField(Pair.Key,double(FMath::RoundToInt64((Num(*S.Bag(Pair.Key),TEXT("weight")) - Pair.Value) * Grain)) / Grain);
	C.Output->SetObjectField(TEXT("plan"),Plan);
	C.Output->SetArrayField(TEXT("transfers"),S.Transfers);
	C.Output->SetNumberField(TEXT("revision"),Revision);
	C.Output->SetBoolField(TEXT("value"),true);
	return true;
}

// ---- Pins and loadouts

static bool Pin(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Owner = Str(A,TEXT("owner"),C.Issuer), Slot = Str(A,TEXT("pin")), Key = Str(A,TEXT("stack")), Mode = Str(A,TEXT("mode"),TEXT("hotbar"));
	if (!Id(Slot) || !Id(Owner) || (C.bResolvedIntent && Owner != C.Issuer) || !OptionalIds(A,{TEXT("owner"),TEXT("mode")}) ||
		(Mode != TEXT("hotbar") && Mode != TEXT("equipment"))) return C.Fail(TEXT("invalid_pin"));
	const auto Index = Owner + TEXT("/") + Slot;
	if (const auto* Existing = Obj(S.Rows(TEXT("pins")),Index))
	{
		// Taking a reserved piece of equipment off would change what it gives. A hotbar place changes nothing.
		const FString Old = Str(*Existing,TEXT("stack"));
		const auto* Prior = S.Stack(Old);
		if (Prior && Str(*Existing,TEXT("mode")) == TEXT("equipment") && !S.Free(*Prior,true)) return C.Fail(TEXT("not_free"));
		S.Review(Old);
	}
	auto Note = FNote().Id(TEXT("owner"),Owner).Id(TEXT("pin"),Slot).Id(TEXT("mode"),Mode).Id(TEXT("stack"),Key);
	if (A.HasField(TEXT("stack")))
	{
		const auto* Target = S.Stack(Key);
		if (!Target || S.Owner(Str(*Target,TEXT("container"))) != Owner || Target->HasField(TEXT("spawn"))) return C.Fail(TEXT("not_yours"));
		if (!S.Access(Str(*Target,TEXT("container")),A)) return false;
		if (!S.Free(*Target) || (A.HasField(TEXT("revision")) && Int(A,TEXT("revision")) != Int(*Target,TEXT("revision")))) return C.Fail(TEXT("not_free"));
		const auto& D = S.DefinitionOf(*Target);
		if (D.HasField(TEXT("pins")) && !Includes(Arr(D,TEXT("pins")),Slot)) return C.Fail(TEXT("invalid_pin"));
		if (!S.Allows(*Target,TEXT("pin"))) return C.Fail(TEXT("not_allowed"));
		if (Mode == TEXT("equipment") && Str(D,TEXT("binds_on")) == TEXT("equip") && !Target->HasField(TEXT("bound")))
		{
			auto& Row = S.Edit(Key);
			Row.SetStringField(TEXT("bound"),Owner);
			Changed(Row);
			Touch(Row);
		}
		auto PinData = MakeShared<FJsonObject>();
		PinData->SetStringField(TEXT("stack"),Key);
		PinData->SetStringField(TEXT("owner"),Owner);
		PinData->SetStringField(TEXT("pin"),Slot);
		PinData->SetStringField(TEXT("mode"),Mode);
		S.Family(TEXT("pins")).SetObjectField(Index,PinData);
		S.Review(Key);
		Note.Id(TEXT("item"),Str(*S.Stack(Key),TEXT("item")));
	}
	else if (Obj(S.Rows(TEXT("pins")),Index)) S.Family(TEXT("pins")).RemoveField(Index);
	return S.Finish(TEXT("item_pin_changed"),Note.Row,FString());
}

// A preset names a stack for each place and says what may stand in for it. Loading one is an ordinary move of
// things that the player still has, so it can never make a second copy.
static bool Preset(FESGContext& C, const FJsonObject& A)
{
	static const TSet<FString> SlotFields = Words(TEXT("slot stack item any tag quality traits variant like policy"));
	FStore S(C);
	const auto Owner = Str(A,TEXT("owner"),C.Issuer), Name = Str(A,TEXT("preset")), Index = Owner + TEXT("/") + Name;
	if (!Id(Name) || !Id(Owner) || (C.bResolvedIntent && Owner != C.Issuer)) return C.Fail(TEXT("invalid_preset"));
	const auto* Old = Obj(S.Rows(TEXT("presets")),Index);
	if (C.Operation == TEXT("item_preset_remove"))
	{
		if (!Old) return C.Fail(TEXT("invalid_preset"));
		S.Family(TEXT("presets")).RemoveField(Index);
		return true;
	}
	int32 Mine = 0;
	for (const auto& Pair : S.Rows(TEXT("presets")).Values) Mine += Str(*Pair.Value->AsObject(),TEXT("owner")) == Owner;
	const auto Gear = Str(A,TEXT("container"));
	const auto* B = S.Bag(Gear);
	if (!B || S.Player(Gear) != Owner || !S.Rules(*B).HasNames() || (!Old && Mine >= 32)) return C.Fail(TEXT("invalid_preset"));
	const FRules R = S.Rules(*B);
	FList Slots;
	if (A.HasField(TEXT("slots")))
	{
		TSet<FString> Seen;
		for (const auto& V : Arr(A,TEXT("slots")))
		{
			if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_preset"));
			const auto& Row = *V->AsObject();
			if (!Known(C,Row,SlotFields)) return false;
			auto Wish = Clone(Row);
			Wish->RemoveField(TEXT("slot"));
			if (FStore::NamedSlot(R,Str(Row,TEXT("slot"))) < 0 || Seen.Contains(Str(Row,TEXT("slot"))) || !Selector(C,*Wish,true)) return C.Fail(TEXT("invalid_preset"));
			Seen.Add(Str(Row,TEXT("slot")));
			Slots.Add(V);
		}
	}
	else
	{
		// Remember what is worn now, and accept another copy of the same item for each of them.
		TMap<int32,FString> Worn;
		for (const auto& Pair : S.In(Gear).Stacks) if (Pair.Value.Slot >= 0) Worn.Add(Pair.Value.Slot,Pair.Key);
		for (int32 I=0; I<R.Names->Num(); ++I)
		{
			const auto* Key = Worn.Find(I);
			if (!Key) continue;
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("slot"),Str(*(*R.Names)[I]->AsObject(),TEXT("name")));
			Row->SetStringField(TEXT("stack"),*Key);
			Row->SetStringField(TEXT("item"),Str(*S.Stack(*Key),TEXT("item")));
			Slots.Add(Value(Row));
		}
	}
	if (Slots.IsEmpty() || Slots.Num() > 64) return C.Fail(TEXT("invalid_preset"));
	auto Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("owner"),Owner);
	Row->SetStringField(TEXT("container"),Gear);
	Row->SetArrayField(TEXT("slots"),Slots);
	if (A.HasField(TEXT("title"))) Row->SetField(TEXT("title"),A.TryGetField(TEXT("title")));
	S.Family(TEXT("presets")).SetObjectField(Index,Row);
	C.Output->SetArrayField(TEXT("slots"),Slots);
	return true;
}

static bool Wear(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Owner = Str(A,TEXT("owner"),C.Issuer);
	const auto* Saved = Obj(S.Rows(TEXT("presets")),Owner + TEXT("/") + Str(A,TEXT("preset")));
	if (!Saved || (C.bResolvedIntent && Owner != C.Issuer)) return C.Fail(TEXT("invalid_preset"));
	const FString Gear = Str(*Saved,TEXT("container"));
	TArray<FString> Roots;
	if (!S.Bag(Gear) || !S.RootsFor(A,Roots)) return C.Fail(TEXT("invalid_preset"));
	if (S.Owner(Gear) != Owner || S.Owner(Roots[0]) != Owner) return C.Fail(TEXT("not_yours"));
	const auto Mine = S.In(Gear).Stacks;
	const FRules R = S.Rules(*S.Bag(Gear));
	// Every copy that may be worn, the ones that are worn already first.
	TArray<FString> Copies;
	TSet<FString> Used;
	auto Collect = [&](const FString& Root) { S.Each(Root,[&](const FString& Key, const FEntry& E, const FString&) { if (!E.bHeld && !E.bSpawn && !S.Spoiled(E)) Copies.AddUnique(Key); }); };
	Collect(Gear);
	for (const auto& Root : Roots) Collect(Root);
	Copies.Sort([](const FString& L, const FString& Q) { return L.Compare(Q,ESearchCase::CaseSensitive) < 0; });
	FList Lines, Missing;
	TMap<FString,FString> Chosen;
	auto Pick = [&](const FJsonObject& Wish, bool bExact)
	{
		const FString Slot = Str(Wish,TEXT("slot"));
		if (Chosen.Contains(Slot)) return;
		auto Match = Clone(Wish);
		Match->RemoveField(TEXT("slot"));
		Match->RemoveField(TEXT("stack"));
		FString Best;
		for (const auto& Key : Copies)
		{
			const auto& Row = *S.Stack(Key);
			if (Used.Contains(Key) || (bExact ? Str(Wish,TEXT("stack")) != Key : !Selector(C,*Match,true) || !S.Matches(*Match,Key,Row))) continue;
			if (!S.Free(Row)) continue;
			// Among equal substitutes prefer one that already lies in this place.
			const auto* Here = Mine.Find(Key);
			if (Best.IsEmpty() || (Here && Here->Slot == FStore::NamedSlot(R,Slot))) Best = Key;
		}
		if (Best.IsEmpty()) return;
		Used.Add(Best);
		Chosen.Add(Slot,Best);
	};
	for (const bool bExact : {true,false})
		for (const auto& V : Arr(*Saved,TEXT("slots")))
			if (!bExact || V->AsObject()->HasField(TEXT("stack"))) Pick(*V->AsObject(),bExact);
	for (const auto& V : Arr(*Saved,TEXT("slots")))
	{
		const FString Slot = Str(*V->AsObject(),TEXT("slot"));
		const auto* Key = Chosen.Find(Slot);
		if (!Key) { Missing.Add(Value(Slot)); continue; }
		const FString From = Str(*S.Stack(*Key),TEXT("container"));
		if (From == Gear && Mine[*Key].Slot == FStore::NamedSlot(R,Slot)) continue;
		auto Line = MakeShared<FJsonObject>();
		Line->SetStringField(TEXT("stack"),*Key);
		Line->SetStringField(TEXT("from"),From);
		Line->SetStringField(TEXT("to"),Gear);
		Line->SetStringField(TEXT("slot_name"),Slot);
		// A whole stack, such as arrows, or as many as the place holds.
		const auto& Row = *S.Stack(*Key);
		if (const int64 Most = FMath::Min(Int(S.DefinitionOf(Row),TEXT("max_stack"),1),R.StackLimit); Int(Row,TEXT("count")) > Most) Line->SetNumberField(TEXT("count"),Most);
		Lines.Add(Value(Line));
	}
	if (Missing.Num() && !Bool(A,TEXT("partial"))) return C.Fail(TEXT("missing"));
	// Whatever else is worn goes back into the bags. If it does not fit, nothing changes at all.
	TArray<FString> Off;
	TSet<int32> Kept;
	for (const auto& V : Missing) Kept.Add(FStore::NamedSlot(R,V->AsString()));
	for (const auto& Pair : Mine) if (!Used.Contains(Pair.Key) && !Kept.Contains(Pair.Value.Slot)) Off.Add(Pair.Key);
	Off.Sort([](const FString& L, const FString& Q) { return L.Compare(Q,ESearchCase::CaseSensitive) < 0; });
	for (const auto& Key : Off)
	{
		auto Line = MakeShared<FJsonObject>();
		Line->SetStringField(TEXT("stack"),Key);
		Line->SetStringField(TEXT("from"),Gear);
		Line->SetStringField(TEXT("to"),Roots[0]);
		Lines.Add(Value(Line));
	}
	C.Output->SetNumberField(TEXT("moved"),Lines.Num());
	C.Output->SetArrayField(TEXT("missing"),Missing);
	if (Lines.IsEmpty()) return true;
	auto Work = MakeShared<FJsonObject>();
	for (const auto* K : {TEXT("verified"),TEXT("access"),TEXT("observed")}) if (A.HasField(K)) Work->SetField(K,A.TryGetField(K));
	Work->SetArrayField(TEXT("moves"),Lines);
	if (!S.Move(*Work)) return false;
	const auto Note = FNote().Id(TEXT("owner"),Owner).Id(TEXT("preset"),Str(A,TEXT("preset"))).Id(TEXT("container"),Gear).Number(TEXT("moved"),Lines.Num());
	return S.Finish(TEXT("item_preset_worn"),Note.Row,TEXT("move"));
}

// ---- Change of one stack

bool Patch(FStore& S, const FString& Key, const FJsonObject& A, FNote& Note, bool bFit)
{
	auto& C = S.C;
	const auto& D = S.DefinitionOf(*S.Stack(Key));
	const auto* Fields = FieldsOf(D);
	auto& Row = S.Edit(Key);
	auto Write = [&](const FString& Name, TSharedPtr<FJsonValue> V)
	{
		const auto* F = Fields ? Obj(*Fields,Name) : nullptr;
		if (!F && Name != TEXT("quality")) return bFit || C.Fail(TEXT("undeclared_field"));
		if (F && bFit)
		{
			V = Nearest(C,*F,V);
			if (!V) return true;
		}
		else if (F && !Typed(C,*F,V)) return false;
		if (Name == TEXT("quality"))
		{
			if (!V || V->Type != EJson::Number) return C.Fail(TEXT("invalid_change"));
			if (!FMath::IsFinite(V->AsNumber())) return C.Fail(TEXT("invalid_change"));
			if (FMath::Abs(V->AsNumber()) > double(Whole)) return C.Fail(TEXT("out_of_range"));
			Row.SetField(Name,V);
		}
		else
		{
			Ensure(Row,TEXT("state")).SetField(Name,V);
			if (Mixing(D,Name) == TEXT("origin")) for (const auto& Lot : Arr(Row,TEXT("lots"))) Ensure(*Lot->AsObject(),TEXT("state")).SetField(Name,V);
		}
		if (V->Type == EJson::Number || V->Type == EJson::Boolean || Id(V->AsString())) Note.Row->SetField(Name == TEXT("quality") ? Name : TEXT("state_") + Name,V);
		return true;
	};
	if (A.HasField(TEXT("quality")) && !Write(TEXT("quality"),A.TryGetField(TEXT("quality")))) return false;
	if (const auto* Set = Obj(A,TEXT("set")))
		for (const auto& Name : Ordered(*Set)) if (!Write(Name,Set->TryGetField(Name))) return false;
	if (const auto* Add = Obj(A,TEXT("add")))
		for (const auto& Name : Ordered(*Add))
		{
			const auto* State = Obj(Row,TEXT("state"));
			const auto Known = Name == TEXT("quality") ? Row.TryGetField(Name) : State ? State->TryGetField(Name) : TSharedPtr<FJsonValue>();
			if (!Add->HasTypedField<EJson::Number>(Name) || (Known && Known->Type != EJson::Number)) { if (bFit) continue; return C.Fail(TEXT("invalid_change")); }
			const double Held = Known ? Known->AsNumber() : FieldValue(Row,Fields ? Obj(*Fields,Name) : nullptr,Name);
			if (!Write(Name,MakeShared<FJsonValueNumber>(Held + Num(*Add,Name)))) return false;
		}
	for (const auto& V : Arr(A,TEXT("clear")))
	{
		const FString Name = V->Type == EJson::String ? V->AsString() : FString();
		if (!Fields || !Obj(*Fields,Name) || Name == TEXT("quality")) { if (bFit) continue; return C.Fail(TEXT("undeclared_field")); }
		if (Obj(Row,TEXT("state"))) Ensure(Row,TEXT("state")).RemoveField(Name);
		for (const auto& Lot : Arr(Row,TEXT("lots"))) if (Obj(*Lot->AsObject(),TEXT("state"))) Ensure(*Lot->AsObject(),TEXT("state")).RemoveField(Name);
	}
	Changed(Row);
	return true;
}

static bool Change(FESGContext& C, const FJsonObject& A)
{
	const bool bClearVariant = A.HasField(TEXT("clear_variant"));
	if (bClearVariant && (C.bResolvedIntent || C.VisibleQuestions)) return C.Fail(TEXT("host_only"));
	FStore S(C);
	const auto Key = Str(A,TEXT("stack"));
	const auto* Known = S.Stack(Key);
	if (!Known) return C.Fail(TEXT("missing"));
	const bool bPatch = A.HasField(TEXT("quality")) || A.HasField(TEXT("set")) || A.HasField(TEXT("add")) || A.HasField(TEXT("clear"));
	if (!OptionalFields(A,EJson::Boolean,{TEXT("locked")}) || !OptionalFields(A,EJson::Number,{TEXT("quality")}) || !OptionalFields(A,EJson::Object,{TEXT("set"),TEXT("add")}) ||
		!OptionalIds(A,{TEXT("clear_variant")}) || (!bPatch && !bClearVariant && !A.HasField(TEXT("locked")))) return C.Fail(TEXT("invalid_change"));
	const FString Container = Str(*Known,TEXT("container"));
	if (!S.Access(Container,A)) return false;
	if (!S.Free(*Known) || Int(A,TEXT("revision")) != Int(*Known,TEXT("revision"))) return C.Fail(TEXT("changed_already"));
	if (Known->HasField(TEXT("spawn")) && Int(*Known,TEXT("spawn")) != Int(A,TEXT("spawn"))) return C.Fail(TEXT("stale_spawn"));
	if (bClearVariant && Str(*Known,TEXT("variant")) != Str(A,TEXT("clear_variant"))) return C.Fail(TEXT("variant_mismatch"));
	auto Note = FNote().Id(TEXT("stack"),Key).Id(TEXT("item"),Str(*Known,TEXT("item"))).Id(TEXT("container"),Container).Id(TEXT("owner"),S.Owner(Container)).Id(TEXT("cause"),Str(A,TEXT("cause"))).From(A,{TEXT("locked")});
	if (bPatch && !Patch(S,Key,A,Note)) return false;
	auto& Row = S.Edit(Key);
	if (bClearVariant)
	{
		// This changes the stack key. Existing copies and their lots stay separate
		// until an ordinary merge. Patch has already advanced content if present.
		Row.RemoveField(TEXT("variant"));
		if (!bPatch) Changed(Row);
	}
	if (A.HasField(TEXT("locked")))
	{
		if (Bool(A,TEXT("locked"))) Row.SetBoolField(TEXT("locked"),true);
		else Row.RemoveField(TEXT("locked"));
	}
	Touch(Row);
	C.Output->SetNumberField(TEXT("revision"),Int(Row,TEXT("revision")));
	return S.Finish(TEXT("item_changed"),Note.Row,TEXT("change"));
}

// ---- Use

/** Put the numbers of the item into an authored step, wherever it names the place of one. */
static bool FillNumbers(FESGContext& C, const FJsonObject& D, const FJsonObject& Stack, TSharedPtr<FJsonValue>& V, int32 Depth = 0)
{
	if (Depth > 32) return C.Fail(TEXT("invalid_action"));
	if (V->Type == EJson::Array)
	{
		auto Items = V->AsArray();
		for (auto& Item : Items) if (!FillNumbers(C,D,Stack,Item,Depth + 1)) return false;
		V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		return true;
	}
	if (V->Type != EJson::Object) return true;
	const auto& Row = *V->AsObject();
	static const TSet<FString> Numbers = Words(TEXT("state trait field of times plus"));
	bool bNumber = Row.HasTypedField<EJson::String>(TEXT("state")) || Row.HasTypedField<EJson::String>(TEXT("trait")) || Row.HasTypedField<EJson::String>(TEXT("of"));
	for (const auto& Pair : Row.Values) bNumber &= Numbers.Contains(FString(*Pair.Key));
	if (bNumber)
	{
		double N = 0.;
		if (!Resolve(C,D,Stack,V,N)) return false;
		V = MakeShared<FJsonValueNumber>(N);
		return true;
	}
	auto Copy = MakeShared<FJsonObject>(Row);
	for (auto& Pair : Copy->Values) if (!FillNumbers(C,D,Stack,Pair.Value,Depth + 1)) return false;
	V = Value(Copy);
	return true;
}

static bool Use(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Key = Str(A,TEXT("stack"));
	const auto* Target = S.Stack(Key);
	if (!Target) return C.Fail(TEXT("missing"));
	if (A.HasField(TEXT("revision")) && Int(*Target,TEXT("revision")) != Int(A,TEXT("revision"),-1)) return C.Fail(MovedOn);
	const FRow Before = Clone(*Target);
	const FString Container = Str(*Target,TEXT("container")), Who = S.Owner(Container);
	const FRow D = Clone(S.DefinitionOf(*Target));
	const auto& Steps = Arr(*D,TEXT("use"));
	if (!Steps.Num()) return C.Fail(TEXT("not_usable"));
	if (!CountValid(A)) return C.Fail(TEXT("bad_price"));
	const int64 Times = Int(A,TEXT("count"),1);
	const auto* Charges = Obj(*D,TEXT("charges"));
	auto Note = FNote().Id(TEXT("stack"),Key).Id(TEXT("item"),Str(*D,TEXT("item"))).Id(TEXT("owner"),Who).Id(TEXT("container"),Container).Number(TEXT("count"),Times).Id(TEXT("target"),Str(A,TEXT("target")));
	if (Charges)
	{
		// A tool with charges stays. Its last charge can use it up.
		if (!S.Access(Container,A)) return false;
		if (Str(A,TEXT("from"),Container) != Container && !S.Within(Container,Str(A,TEXT("from")))) return C.Fail(TEXT("missing"));
		if (!S.Free(*Target)) return C.Fail(TEXT("not_free"));
		if (!S.Allows(*Target,TEXT("use"))) return C.Fail(TEXT("not_allowed"));
		const FString Field = Str(*Charges,TEXT("field"));
		const auto& F = *Obj(*FieldsOf(*D),Field);
		const auto* State = Obj(*Target,TEXT("state"));
		const int64 Left = State ? Int(*State,Field) : 0, Floor = FMath::Max<int64>(Int(F,TEXT("min")),0), Price = Times * Int(*Charges,TEXT("cost"),1);
		if (Left - Price < Floor) return C.Fail(TEXT("no_charges"));
		const bool bSpent = Left - Price == Floor && Str(*Charges,TEXT("empty")) == TEXT("consume");
		if (bSpent && Target->HasField(TEXT("inner"))) return C.Fail(TEXT("not_empty"));
		// In a stack every copy has its own charges, unless they add up. One leaves the stack, the others stay full.
		const bool bOne = Int(*Target,TEXT("count")) > 1 && Mixing(*D,Field) != TEXT("sum");
		if (bSpent && bOne) { if (!S.Spend(Key,1)) return false; }
		else if (bSpent) S.Remove(Key);
		else
		{
			FString Used = Key;
			if (bOne)
			{
				const auto Copy = S.Lift(Key,1);
				if (!Copy) return false;
				FJsonObject Apart;
				Apart.SetBoolField(TEXT("separate"),true);
				FPiece P(Copy.ToSharedRef());
				P.Source = Key;
				P.Line = &Apart;
				if (!S.Place(P,Container)) return false;
				Used = P.Made[0];
				Note.Id(TEXT("stack"),Used);
			}
			auto Spend = MakeShared<FJsonObject>();
			Ensure(*Spend,TEXT("add")).SetNumberField(Field,-double(Price));
			if (!Patch(S,Used,*Spend,Note)) return false;
			auto& Row = S.Edit(Used);
			if (Str(*D,TEXT("binds_on")) == TEXT("use") && !Row.HasField(TEXT("bound")) && !S.Player(S.Root(Container)).IsEmpty()) Row.SetStringField(TEXT("bound"),Who);
			Touch(Row);
		}
	}
	else
	{
		auto Price = Clone(A);
		for (const auto* K : {TEXT("target"),TEXT("cause")}) Price->RemoveField(K);
		if (!Price->HasField(TEXT("from"))) Price->SetStringField(TEXT("from"),Container);
		if (!S.Take(*Price)) return false;
	}
	// What was consumed is reported like every payment. The use itself has an event of its own.
	auto Spent = FNote();
	for (const auto& Pair : Note.Row->Values) Spent.Row->SetField(Pair.Key,Pair.Value);
	Spent.Id(TEXT("cause"),Cause(A,TEXT("used"))).Id(TEXT("from"),Container);
	if (!S.Finish(Charges ? nullptr : TEXT("item_taken"),Spent.Row,Cause(A,TEXT("used")))) return false;
	const auto Paid = C.Output;
	C.EmitOwned(TEXT("item_used"),Note.Row);
	// Everything that the player sent is checked and paid. From here on the author of the definition speaks.
	FAuthorRights Author(C);
	// A thing in an open chest belongs to nobody. Then it works for the player who uses it.
	const FString User = S.Player(S.Root(Container)).IsEmpty() ? C.Issuer : Who;
	FJsonObject Names;
	Names.SetStringField(TEXT("owner"),User);
	Names.SetStringField(TEXT("container"),Container);
	Names.SetStringField(TEXT("stack"),Key);
	Names.SetStringField(TEXT("item"),Str(*D,TEXT("item")));
	Names.SetStringField(TEXT("issuer"),C.Issuer);
	Names.SetStringField(TEXT("target"),Str(A,TEXT("target")));
	FList Bound;
	for (const auto& V : Steps)
	{
		TSharedPtr<FJsonValue> Step = Value(Clone(*V->AsObject()));
		// Who has the item and where it lay. A name of somebody else, such as "@member", stays for its own feature.
		auto Known = [&](const FString& Name, TSharedPtr<FJsonValue>& Out)
		{
			const FString Own = Name.StartsWith(TEXT("use."),ESearchCase::CaseSensitive) ? Name.Mid(4) : Name;
			if (!Names.HasField(Own)) return true;
			if (Str(Names,Own).IsEmpty()) return C.Fail(TEXT("unbound_role_") + Own);
			Out = Names.TryGetField(Own);
			return true;
		};
		if (!FillNumbers(C,*D,*Before,Step) || !ESG::FillNames(C,Step,Known)) return false;
		AimAtUser(*Step->AsObject(),User,Key);
		Bound.Add(Step);
	}
	// The steps run once for every copy and carry no rights of this feature. One that names nobody is for the user, also
	// when the host uses the item for a player.
	TGuardValue<FString> Issuer(C.Issuer,User);
	for (int64 I=0; I<Times; ++I) if (!ESG::Actions(C,Bound)) return false;
	C.Output = Paid;
	C.Output->SetNumberField(TEXT("count"),Times);
	return C.Error.IsEmpty();
}

// ---- Reservations

int64 Generation(const FStore& S, const FString& Hold)
{
	const auto& All = S.Rows(TEXT("generations"));
	// Earlier releases kept a bare number.
	const auto* Row = Obj(All,Hold);
	return Row ? Int(*Row,TEXT("generation")) : All.HasField(Hold) ? Int(All,Hold) : S.Header(TEXT("generation_floor"));
}

void EndGeneration(FStore& S, const FString& Hold)
{
	auto Row = MakeShared<FJsonObject>();
	Row->SetNumberField(TEXT("generation"),Generation(S,Hold));
	S.Family(TEXT("generations")).SetObjectField(Hold,Row);
	Close(S,TEXT("generations"),Hold,{TEXT("generation")});
}

bool Reserve(FStore& S, const FHoldRequest& R, const FJsonObject& A, FList& Reserved, int64& OutGeneration)
{
	auto& C = S.C;
	if (!Id(R.Hold) || Obj(S.Rows(TEXT("holds")),R.Hold) || R.Stacks.IsEmpty() || R.Stacks.Num() > MaxReserved) return C.Fail(TEXT("invalid_hold"));
	TSet<FString> Seen;
	for (const auto& V : R.Stacks)
	{
		const auto* Line = V->Type == EJson::Object ? V->AsObject().Get() : nullptr;
		const FString Key = Line ? Str(*Line,TEXT("stack")) : V->Type == EJson::String ? V->AsString() : FString();
		const auto* Known = S.Stack(Key);
		if (!Known) return C.Fail(TEXT("missing"));
		if (!S.Access(Str(*Known,TEXT("container")),A)) return false;
		const FString Action = !R.Purpose.IsEmpty() ? R.Purpose : R.Target == Key ? FString(TEXT("upgrade")) : R.bJob ? FString(TEXT("pay")) : FString(TEXT("hold"));
		if (!S.Free(*Known) || Seen.Contains(Key) || (R.bJob && Known->HasField(TEXT("inner")) && R.Target != Key)) return C.Fail(TEXT("not_free"));
		if (!S.Allows(*Known,Action)) return C.Fail(TEXT("not_allowed"));
		if (Line && (!Selector(C,*Line,true) || !S.Matches(*Line,Key,*Known))) return C.Fail(MovedOn);
		const bool bGround = Known->HasField(TEXT("spawn"));
		if (bGround && (!Line || !Line->HasField(TEXT("spawn")))) return C.Fail(TEXT("stale_spawn"));
		const int64 Total = Int(*Known,TEXT("count")), Units = Line && Line->HasField(TEXT("count")) ? Int(*Line,TEXT("count")) : S.Usable(*Known);
		if (Units < 1 || Units > S.Usable(*Known)) return C.Fail(TEXT("bad_quantity"));
		if (Units < Total && bGround) return C.Fail(TEXT("whole_only"));
		Seen.Add(Key);
		FString Mine = Key;
		if (Units < Total)
		{
			// The reserved part needs a place of its own, or nothing is reserved.
			const auto Part = S.Lift(Key,Units);
			if (!Part) return false;
			Part->RemoveField(TEXT("slot"));
			Part->RemoveField(TEXT("turn"));
			Mine = S.Next();
			S.Add(Mine,Part.ToSharedRef());
		}
		auto& Row = S.Edit(Mine);
		Row.SetStringField(TEXT("hold"),R.Hold);
		Touch(Row);
		Reserved.Add(Value(Mine));
	}
	OutGeneration = Generation(S,R.Hold) + 1;
	auto Counter = MakeShared<FJsonObject>();
	Counter->SetNumberField(TEXT("generation"),OutGeneration);
	S.Family(TEXT("generations")).SetObjectField(R.Hold,Counter);
	auto Record = MakeShared<FJsonObject>();
	Record->SetArrayField(TEXT("stacks"),Reserved);
	Record->SetNumberField(TEXT("generation"),OutGeneration);
	Record->SetStringField(TEXT("issuer"),C.Issuer);
	Record->SetNumberField(TEXT("since"),C.Now);
	if (!R.Purpose.IsEmpty()) Record->SetStringField(TEXT("purpose"),R.Purpose);
	if (R.Until) Record->SetNumberField(TEXT("until"),R.Until);
	if (R.bJob) Record->SetBoolField(TEXT("job_hold"),true);
	S.Family(TEXT("holds")).SetObjectField(R.Hold,Record);
	return true;
}

bool Unreserve(FStore& S, const FString& Hold)
{
	auto& C = S.C;
	const auto Record = Clone(*Obj(S.Rows(TEXT("holds")),Hold));
	for (const auto& V : Arr(*Record,TEXT("stacks")))
	{
		const auto* Known = S.Stack(V->AsString());
		if (!Known || Str(*Known,TEXT("hold")) != Hold) return C.Fail(TEXT("wrong_hold"));
		auto& Row = S.Edit(V->AsString());
		Row.RemoveField(TEXT("hold"));
		Touch(Row);
	}
	S.Family(TEXT("holds")).RemoveField(Hold);
	EndGeneration(S,Hold);
	return true;
}

static FNote HoldNote(const FString& Hold, const FJsonObject& Record)
{
	return FNote().Id(TEXT("hold"),Hold).From(Record,{TEXT("generation"),TEXT("purpose"),TEXT("until")}).Id(TEXT("holder"),Str(Record,TEXT("issuer"))).Number(TEXT("stacks"),Arr(Record,TEXT("stacks")).Num());
}

static bool Hold(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	FHoldRequest R;
	R.Hold = Str(A,TEXT("hold"));
	R.Purpose = Str(A,TEXT("purpose"));
	R.Until = Int(A,TEXT("until"));
	if (!OptionalIds(A,{TEXT("purpose")}) || !Id(R.Hold) || Obj(S.Rows(TEXT("holds")),R.Hold) || A.HasField(TEXT("stacks")) == A.HasField(TEXT("price")) ||
		(A.HasField(TEXT("until")) && R.Until <= C.Now)) return C.Fail(TEXT("invalid_hold"));
	if (A.HasField(TEXT("price")))
	{
		TArray<FPayment> Payments;
		if (!S.Allocate(A,Payments)) return false;
		R.Stacks = S.Selection(Payments);
	}
	else R.Stacks = Arr(A,TEXT("stacks"));
	FList Reserved;
	int64 Generation_ = 0;
	if (!Reserve(S,R,A,Reserved,Generation_)) return false;
	C.Output->SetNumberField(TEXT("generation"),Generation_);
	C.Output->SetArrayField(TEXT("stacks"),Reserved);
	return S.Finish(TEXT("item_reserved"),HoldNote(R.Hold,*Obj(S.Rows(TEXT("holds")),R.Hold)).Row,TEXT("reserve"));
}

static bool Release(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("hold"));
	const auto* Record = Obj(S.Rows(TEXT("holds")),Name);
	const bool Expiring = C.Operation == TEXT("item_hold_expire");
	// A job gives its inputs back itself, when it ends.
	if (!Record || (!Expiring && Str(*Record,TEXT("issuer")) != C.Issuer) || Int(*Record,TEXT("generation")) != Int(A,TEXT("generation"))
		|| (Expiring && Int(*Record,TEXT("until"),Never) > C.Now) || Bool(*Record,TEXT("job_hold"))) return C.Fail(TEXT("wrong_hold"));
	const auto Note = HoldNote(Name,*Record);
	return Unreserve(S,Name) && S.Finish(Expiring ? TEXT("item_hold_expired") : TEXT("item_released"),Note.Row,TEXT("release"));
}

static bool HoldSettle(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto Name = Str(A,TEXT("hold"));
	const auto* Existing = Obj(S.Rows(TEXT("holds")),Name);
	if (!Existing || Bool(*Existing,TEXT("job_hold")) || Str(*Existing,TEXT("issuer")) != C.Issuer ||
		Int(*Existing,TEXT("generation")) != Int(A,TEXT("generation")) || C.Now >= Int(*Existing,TEXT("until"),Never) ||
		(Existing->HasField(TEXT("purpose")) && Str(*Existing,TEXT("purpose")) != Str(A,TEXT("purpose")))) return C.Fail(TEXT("wrong_hold"));
	const auto Record = Clone(*Existing);
	const bool Transfer = A.HasField(TEXT("to"));
	if (Transfer == Bool(A,TEXT("consume")) || !OptionalIds(A,{TEXT("to")}) || !OptionalFields(A,EJson::Boolean,{TEXT("consume")})) return C.Fail(TEXT("invalid_hold"));
	if (!Unreserve(S,Name)) return false;
	FList Moves, Spent;
	for (const auto& V : Arr(*Record,TEXT("stacks")))
	{
		const FString Key = V->AsString();
		const auto& Stack = *S.Stack(Key);
		if (!S.Access(Str(Stack,TEXT("container")),A)) return false;
		// The promise was made while the copies were good. What has spoiled since then is not worth it.
		if (S.Late(Stack)) return C.Fail(TEXT("not_free"));
		// A bag cannot be spent while it has an interior. Its contents would belong to nobody.
		if (!Transfer && Stack.HasField(TEXT("inner"))) return C.Fail(TEXT("not_empty"));
		if (!Transfer)
		{
			auto Row = FNote().Id(TEXT("stack"),Key).From(Stack,{TEXT("item"),TEXT("container"),TEXT("count"),TEXT("birth"),TEXT("custody"),TEXT("revision"),TEXT("spawn")}).Row;
			Spent.Add(Value(Row));
			S.Remove(Key);
			continue;
		}
		auto Step = MakeShared<FJsonObject>();
		Step->SetStringField(TEXT("from"),Str(Stack,TEXT("container")));
		Step->SetStringField(TEXT("stack"),Key);
		if (Stack.HasField(TEXT("spawn"))) Step->SetField(TEXT("spawn"),Stack.TryGetField(TEXT("spawn")));
		Step->SetStringField(TEXT("to"),Str(A,TEXT("to")));
		Moves.Add(Value(Step));
	}
	if (Transfer)
	{
		auto Work = MakeShared<FJsonObject>();
		for (const auto* K : {TEXT("verified"),TEXT("access"),TEXT("observed")}) if (A.HasField(K)) Work->SetField(K,A.TryGetField(K));
		Work->SetArrayField(TEXT("moves"),Moves);
		S.bEverything = true;
		if (!S.Move(*Work)) return false;
	}
	KeepCause(S,A);
	if (!S.Finish(TEXT("item_hold_settled"),HoldNote(Name,*Record).Id(TEXT("to"),Str(A,TEXT("to"))).Flag(TEXT("consumed"),!Transfer).Row,Cause(A,TEXT("spent")))) return false;
	if (Spent.Num()) C.Output->SetArrayField(TEXT("selection"),Spent);
	Answer(S);
	return true;
}

// ---- Spoiling

bool ExpireStack(FESGContext& C, const FString& Key, const FJsonObject& A)
{
	FStore S(C);
	const auto* Known = S.Stack(Key);
	const int64 Units = Known ? S.Late(*Known) : 0;
	if (!Units || !S.Free(*Known,true) || Known->HasField(TEXT("inner"))) return C.Fail(TEXT("blocked"));
	if (Known->HasField(TEXT("spawn")) && A.HasField(TEXT("spawn")) != Known->HasField(TEXT("spawn"))) return C.Fail(TEXT("stale_spawn"));
	for (const auto* Field : {TEXT("birth"),TEXT("custody"),TEXT("expires"),TEXT("spawn")})
		if (A.HasField(Field) && Int(A,Field,-1) != Int(*Known,Field)) return C.Fail(FCString::Strcmp(Field,TEXT("spawn")) ? TEXT("stale_expiry") : TEXT("stale_spawn"));
	const FString Item = Str(*Known,TEXT("item")), Container = Str(*Known,TEXT("container")), Into = Str(S.DefinitionOf(*Known),TEXT("turns_into"));
	// Its events say on which day of the calendar it happened.
	const FString OnClock = Str(S.DefinitionOf(*Known),TEXT("clock"));
	TGuardValue<FString> ClockGuard(C.Clock,OnClock.IsEmpty() ? C.Clock : OnClock);
	TGuardValue<int64> TickGuard(C.Tick,OnClock.IsEmpty() ? C.Tick : Int(*Known,TEXT("expires")));
	const auto Part = S.Lift(Key,Units,true,false);
	if (!Part) return false;
	if (!Into.IsEmpty())
	{
		// The product keeps what the units cost and to whom they belong. Its own time begins at the old deadline.
		const auto* D = S.Definition(Into);
		if (!D) return C.Fail(TEXT("not_known"));
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("item"),Into);
		Row->SetStringField(TEXT("container"),Container);
		Row->SetNumberField(TEXT("custody"),Int(*Part,TEXT("custody")));
		Row->SetNumberField(TEXT("birth"),S.Advance(TEXT("created")));
		Row->SetNumberField(TEXT("count"),Units);
		for (const auto* K : {TEXT("bound"),TEXT("confined"),TEXT("provenance")}) if (Part->HasField(K)) Row->SetField(K,Part->TryGetField(K));
		FList Lots;
		int64 First = Never;
		for (const auto& V : Arr(*Part,TEXT("lots")))
		{
			const auto& Old = *V->AsObject();
			auto Lot = MakeShared<FJsonObject>();
			TMap<FString,int64> Parts;
			const int64 Cost = LotCost(Old,&Parts), Count = LotUnits(Old);
			Lot->SetNumberField(TEXT("birth"),Lots.IsEmpty() ? Int(*Row,TEXT("birth")) : S.Advance(TEXT("created")));
			Lot->SetStringField(TEXT("origin"),C.Request.IsEmpty() ? FString(TEXT("expiry")) : C.Request);
			Lot->SetNumberField(TEXT("units"),Count);
			Lot->SetNumberField(TEXT("end"),Count);
			if (Cost >= 0) Lot->SetNumberField(TEXT("cost"),Cost);
			for (const auto& P : Parts) Ensure(*Lot,TEXT("parts")).SetNumberField(P.Key,P.Value);
			if (D->HasField(TEXT("lasts")))
			{
				const int64 Due = Deadline(*D,Str(*D,TEXT("clock")) == OnClock ? LotDue(*Part,Old) : S.Time(*D));
				Lot->SetNumberField(TEXT("expires"),Due);
				First = FMath::Min(First,Due);
			}
			Lots.Add(Value(Lot));
		}
		if (First != Never) Row->SetNumberField(TEXT("expires"),First);
		Row->SetArrayField(TEXT("lots"),Lots);
		if (!ValidState(C,*D,*Row)) return false;
		Refresh(*D,*Row);
		FPiece P(Row);
		P.Source = Key;
		if (!S.Place(P,Container)) return false;
	}
	const auto Note = FNote().Id(TEXT("stack"),Key).Id(TEXT("item"),Item).Number(TEXT("count"),Units).Id(TEXT("into"),Into).Id(TEXT("container"),Container).Id(TEXT("owner"),S.Owner(Container));
	return S.Finish(TEXT("item_expired"),Note.Row,TEXT("expiry"));
}

TArray<FString> DueStacks(FStore& S, int32 Limit)
{
	TArray<TPair<int64,FString>> Due;
	for (const auto& Row : S.Rows(TEXT("containers")).Values)
		for (const auto& Pair : S.In(FString(*Row.Key)).Stacks)
			if (S.Spoiled(Pair.Value) && !Pair.Value.bHeld && Int(*S.Stack(FString(*Pair.Key)),TEXT("retry_at")) <= S.C.Now) Due.Emplace(Pair.Value.Expires,FString(*Pair.Key));
	Due.Sort();
	TArray<FString> Keys;
	for (const auto& Pair : Due) if (Keys.Num() < Limit) Keys.Add(Pair.Value);
	return Keys;
}

bool ExpireDue(FESGContext& C, const FString& Key)
{
	FJsonObject Known;
	{
		FStore S(C);
		if (const auto* Row = S.Stack(Key); Row && Row->HasField(TEXT("spawn"))) Known.SetField(TEXT("spawn"),Row->TryGetField(TEXT("spawn")));
	}
	return ExpireStack(C,Key,Known);
}

/** What cannot turn into its product yet stays where it is, gives nothing and is tried again later, or as soon
 * as something else in its container changes. */
bool DeferExpiry(FESGContext& C, const FString& Key, const FString& Reason)
{
	FStore S(C);
	if (!S.Stack(Key)) return true;
	auto& Row = S.Edit(Key);
	Defer(Row,Reason,C.Now);
	const auto Note = FNote().Id(TEXT("kind"),TEXT("expiry")).Id(TEXT("stack"),Key).Id(TEXT("owner"),S.Owner(Str(Row,TEXT("container")))).From(Row,{TEXT("item"),TEXT("container"),TEXT("reason"),TEXT("tries"),TEXT("retry_at")});
	// What is overdue gives nothing. An effect that cannot end now holds up neither this entry nor the work after it. If only
	// this plan has no room for it, the pages of the repair end it.
	FString Refusal;
	if (!C.Attempt([&] { FStore Now(C); return Regrant(Now,{Key}); },Refusal) && ESG::IsNotNow(Refusal,false)) RegrantAll(C);
	C.EmitOwned(TEXT("item_deferred"),Note.Row);
	return C.Error.IsEmpty();
}

static bool Expire(FESGContext& C, const FJsonObject& A)
{
	if (A.HasField(TEXT("stack"))) return ExpireStack(C,Str(A,TEXT("stack")),A);
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	const bool bFresh = C.IsFresh();
	int32 Settled = 0, Deferred = 0;
	const int32 Limit = int32(FMath::Min<int64>(Int(A,TEXT("limit"),32),128));
	bool bMore = false;
	TArray<FString> Due;
	for (int32 Next=0; !bMore; ++Next)
	{
		if (Next == Due.Num())
		{
			// A product can be overdue as well when the world was closed for long.
			Next = 0;
			FStore S(C);
			Due = DueStacks(S,Limit);
			if (Due.IsEmpty()) break;
		}
		if (Settled + Deferred >= Limit) { bMore = true; break; }
		// One that finds no room keeps its reason and waits. The later deadlines go on.
		const FString Key = Due[Next];
		FString Refusal;
		if (C.Attempt([&] { return ExpireDue(C,Key); },Refusal)) { ++Settled; continue; }
		if (ESG::IsNotNow(Refusal,bFresh && !(Settled + Deferred))) { bMore = true; break; }
		if (!DeferExpiry(C,Key,Refusal)) return false;
		++Deferred;
	}
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("count"),Settled);
	C.Output->SetNumberField(TEXT("deferred"),Deferred);
	C.Output->SetBoolField(TEXT("more"),bMore);
	return C.Error.IsEmpty();
}
}

void RegisterESGItems()
{
	using namespace ESGItems;
	FESGContext::Register(TEXT("items"), TEXT("item_define"), &ESGItems::Define, TEXT("host item:id title:text? description:text? icon:text? value:number? weight:number? tags:ids? max_stack:count=1 width:count=1 height:count=1 rotate:bool? slotless:bool? also_fills:ids? pins:ids? portable:bool? stays:free|owner|container? bind:bool? binds_on:arrival|equip|use? allows:ids? most_owned:count? owned_by:owner|world? lasts:count? lasts_step:count? clock:id? freshness:lots|separate|earliest|average? turns_into:id? inner:id? fields:object? traits:object? identity:object? gives:array? use:steps? charges:object? data:object? retired:bool?"));
	FESGContext::Register(TEXT("items"), TEXT("item_migrate"), &ESGItems::Migrate, TEXT("host revision:int updates:array explain:bool? > revision:int oversized:int? definitions:int? problems:array? more:bool?"));
	FESGContext::Register(TEXT("items"), TEXT("item_container_define"), &ESGItems::DefineKind, TEXT("host kind:id revision:int? was:id? remove:bool? title:text? slots:count? columns:count? stack_limit:count? max_weight:number? joins:bool? binds:bool? role:id? slot_names:array? accepts:ids? deposits:all|owner|none? travels:bool? explain:bool? > revision:int containers:int problems:array?"));
	FESGContext::Register(TEXT("items"), TEXT("item_container_add"), &ESGItems::AddBag, TEXT("container:id owner:id? parent:id? kind:id? world:bool? shared:bool? slots:count? columns:count? stack_limit:count? max_weight:number? joins:bool? binds:bool? role:id? slot_names:array? accepts:ids? deposits:all|owner|none? travels:bool? cause:id? verified:bool? access:object? observed:object?"));
	FESGContext::Register(TEXT("items"), TEXT("item_container_set"), &ESGItems::Resize, TEXT("container:id owner:id? shared:bool? kind:id? slots:count? columns:count? stack_limit:count? max_weight:number? joins:bool? binds:bool? role:id? slot_names:array? accepts:ids? deposits:all|owner|none? travels:bool? clear:ids? cause:id? verified:bool? access:object? observed:object?"));
	FESGContext::Register(TEXT("items"), TEXT("item_container_remove"), &ESGItems::RemoveBag, TEXT("container:id contents:refuse|destroy|move? to:id? cause:id? verified:bool? access:object? observed:object? > stacks:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_open"), &ESGItems::Session, TEXT("container:id ttl:count verified:bool read_only:bool? > generation:int until:int read_only:bool"));
	FESGContext::Register(TEXT("items"), TEXT("item_close"), &ESGItems::Session, TEXT("container:id generation:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_revoke"), &ESGItems::Revoke, TEXT("host container:id viewer:id generation:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_give"), &ESGItems::Give, TEXT("item:id to:id? or_to:ids? owner:id? roles:ids? count:count=1 stack:id? slot:int? slot_name:id? turn:bool? separate:bool? join_locked:bool? quality:number? state:object? cost:int? cost_parts:object? cost_shape:object? variant:id? provenance:id? bound:id? cause:id? verified:bool? access:object? observed:object? > stack:id container:id count:count spawn:int? transfers:array? transfer_count:int?"));
	FESGContext::Register(TEXT("items"), TEXT("item_move"), &ESGItems::Move, TEXT("moves:array? stack:id? from:id? to:id? count:count? slot:int? slot_name:id? turn:bool? separate:bool? join_locked:bool? revision:int? birth:int? custody:int? spawn:int? ordered:bool? planned_for:id? cause:id? verified:bool? access:object? observed:object? > view_revision:int stack:id? spawn:int? transfers:array? transfer_count:int?"));
	FESGContext::Register(TEXT("items"), TEXT("item_plan_move"), &ESGItems::PlanMove, TEXT("gesture:quick|drag|equip|split|free|swap|pickup|drop|sort stack:id? other:id? from:id? to:id? container:id? slot:int? slot_name:id? turn:bool? other_turn:bool? count:count? revision:int? other_revision:int? spawn:int? custody:int? birth:int? sort:id? join_locked:bool? explain:bool? verified:bool? access:object? observed:object? > value:bool plan:object? transfers:array? weights:object? revision:int? reason:id? line:int?"));
	FESGContext::Register(TEXT("items"), TEXT("item_take"), &ESGItems::Take, TEXT("from:id? roots:array? roles:ids? owner:id? stack:id? item:id? any:ids? tag:id? count:count? bound:id? unbound:bool? variant:id? provenance:id? container:id? within:id? outside:id? state:object? traits:object? quality:any? revision:int? custody:int? birth:int? spawn:int? cost_shape:object? like:id? policy:id? price:array? selection:array? purpose:id? locked:last|never? cause:id? verified:bool? access:object? observed:object? > selection:array"));
	FESGContext::Register(TEXT("items"), TEXT("item_tidy"), &ESGItems::Tidy, TEXT("container:id sort:stack|title|quality|value? verified:bool? access:object? observed:object? > merged:int moved:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_change"), &ESGItems::Change, TEXT("stack:id revision:int spawn:int? locked:bool? clear_variant:id? quality:number? set:object? add:object? clear:ids? cause:id? verified:bool? access:object? observed:object? > revision:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_use"), &ESGItems::Use, TEXT("stack:id from:id? count:count=1 revision:int? birth:int? custody:int? spawn:int? target:id? cause:id? verified:bool? access:object? observed:object? > count:count selection:array?"));
	FESGContext::Register(TEXT("items"), TEXT("item_pin"), &ESGItems::Pin, TEXT("pin:id stack:id? owner:id? mode:hotbar|equipment? revision:int? verified:bool? access:object? observed:object?"));
	FESGContext::Register(TEXT("items"), TEXT("item_preset_save"), &ESGItems::Preset, TEXT("preset:id container:id owner:id? slots:array? title:text? > slots:array"));
	FESGContext::Register(TEXT("items"), TEXT("item_preset_remove"), &ESGItems::Preset, TEXT("preset:id owner:id?"));
	FESGContext::Register(TEXT("items"), TEXT("item_preset_wear"), &ESGItems::Wear, TEXT("preset:id from:id? roots:array? roles:ids? owner:id? partial:bool? verified:bool? access:object? observed:object? > moved:int missing:array"));
	FESGContext::Register(TEXT("items"), TEXT("item_hold"), &ESGItems::Hold, TEXT("hold:id stacks:array? price:array? from:id? roots:array? roles:ids? owner:id? purpose:id? until:int? selection:array? locked:last|never? verified:bool? access:object? observed:object? > generation:int stacks:array"));
	FESGContext::Register(TEXT("items"), TEXT("item_release"), &ESGItems::Release, TEXT("hold:id generation:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_hold_expire"), &ESGItems::Release, TEXT("hold:id generation:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_hold_settle"), &ESGItems::HoldSettle, TEXT("hold:id generation:int purpose:id? to:id? consume:bool? cause:id? verified:bool? access:object? observed:object? > stack:id? spawn:int? transfers:array? transfer_count:int? selection:array?"));
	FESGContext::Register(TEXT("items"), TEXT("item_expire"), &ESGItems::Expire, TEXT("stack:id? birth:int? custody:int? expires:int? spawn:int? limit:count=32 > count:int? deferred:int? more:bool?"));
	FESGContext::Register(TEXT("items"), TEXT("item_reconcile_grants"), &ESGItems::ReconcileGrants, TEXT("host limit:count=64 > count:int more:bool problems:array"));
	FESGContext::Register(TEXT("items"), TEXT("item_gives"), &ESGItems::Grants, TEXT("ask owner:id? stack:id? grant:id? effect:id? > count:int grants:array?"));
	FESGContext::Register(TEXT("items"), TEXT("item_count"), &ESGItems::Count, TEXT("ask from:id? roots:array? roles:ids? owner:id? stack:id? item:id? any:ids? tag:id? count:count? bound:id? unbound:bool? variant:id? provenance:id? container:id? within:id? outside:id? state:object? traits:object? quality:any? revision:int? custody:int? birth:int? spawn:int? cost_shape:object? like:id? policy:id? purpose:id? verified:bool? access:object? observed:object? > count:int available:int reserved:int locked:int weight:number next_expiry:object? next_unheld_expiry:object? value:any?"));
	FESGContext::Register(TEXT("items"), TEXT("item_weight"), &ESGItems::Count, TEXT("ask from:id? roots:array? roles:ids? owner:id? stack:id? item:id? any:ids? tag:id? count:count? bound:id? unbound:bool? variant:id? provenance:id? container:id? within:id? outside:id? state:object? traits:object? quality:any? revision:int? custody:int? birth:int? spawn:int? cost_shape:object? like:id? policy:id? purpose:id? verified:bool? access:object? observed:object? > count:int available:int reserved:int locked:int weight:number next_expiry:object? next_unheld_expiry:object? value:any?"));
	FESGContext::Register(TEXT("items"), TEXT("item_tagged"), &ESGItems::Count, TEXT("ask from:id? roots:array? roles:ids? owner:id? stack:id? item:id? any:ids? tag:id? count:count? bound:id? unbound:bool? variant:id? provenance:id? container:id? within:id? outside:id? state:object? traits:object? quality:any? revision:int? custody:int? birth:int? spawn:int? cost_shape:object? like:id? policy:id? purpose:id? verified:bool? access:object? observed:object? > count:int available:int reserved:int locked:int weight:number next_expiry:object? next_unheld_expiry:object? value:any?"));
	FESGContext::Register(TEXT("items"), TEXT("item_room"), &ESGItems::Room, TEXT("ask to:id? or_to:ids? owner:id? roles:ids? item:id quality:number? state:object? variant:id? provenance:id? bound:id? cost_shape:object? verified:bool? access:object? observed:object? > count:int container:id? upper_bound:bool unknown:bool?"));
	FESGContext::Register(TEXT("items"), TEXT("item_quote"), &ESGItems::Quote, TEXT("ask from:id? roots:array? roles:ids? owner:id? stack:id? item:id? any:ids? tag:id? count:count? bound:id? unbound:bool? variant:id? provenance:id? container:id? within:id? outside:id? state:object? traits:object? quality:any? revision:int? custody:int? birth:int? spawn:int? cost_shape:object? like:id? policy:id? price:array? selection:array? purpose:id? locked:last|never? explain:bool? verified:bool? access:object? observed:object? > value:bool selection:array missing:array?"));
	FESGContext::Register(TEXT("items"), TEXT("item_compare"), &ESGItems::Compare, TEXT("ask left:id right:id policy:id? version:int? verified:bool? access:object? observed:object? > value:bool eligible:bool policy:id version:int difference:id?"));
	FESGContext::Register(TEXT("items"), TEXT("item_inspect"), &ESGItems::Inspect, TEXT("ask stack:id verified:bool? access:object? observed:object? > stack:id item:id owner:id container:id count:count usable:int quality:number? revision:int birth:int cells:array available:bool cost:int? cost_parts:object? state:object? slot:int? bound:id? hold:id? expires:int? clock:id? inner:id?"));
	FESGContext::Register(TEXT("items"), TEXT("item_watch"), &ESGItems::Watch, TEXT("ask container:id offset:int=0 limit:count=32 revision:int? verified:bool? access:object? observed:object? > count:int revision:int view_revision:int root:id container:id offset:int rows:array next:int? generation:int?"));
	FESGContext::Register(TEXT("items"), TEXT("item_pin_read"), &ESGItems::PinRead, TEXT("ask pin:id owner:id? > value:bool stack:id? owner:id? pin:id? mode:id?"));
	FESGContext::Register(TEXT("items"), TEXT("item_catalog"), &ESGItems::KnownCatalog, TEXT("host ask item:id? kind:id? recipe:id? list:item|kind|recipe? after:text? limit:count=64 > revision:int known:bool? definition:object? renamed:id? items:int? kinds:int? recipes:int? rows:array? after:text? more:bool?"));
	FESGContext::Register(TEXT("items"), TEXT("item_due"), &ESGItems::DueWork, TEXT("host ask kind:expiry|hold|job|attempt|payload|parcel? after:text? limit:count=64 > count:int more:bool rows:array next:int? after:text?"));
	FESGContext::Register(TEXT("items"), TEXT("item_bags"), &ESGItems::ViewBags, TEXT("view > bags:object pins:object presets:object"));
	FESGContext::Register(TEXT("items"), TEXT("item_contents"), &ESGItems::ViewContents, TEXT("view container:id after:id? limit:count=512 > container:id root:id revision:int count:int contents:object more:bool? role:id weight:number? slots:int? columns:int? max_weight:number? slot_names:array?"));
	FESGContext::Register(TEXT("items"), TEXT("item_worn"), &ESGItems::ViewWorn, TEXT("view > places:object pins:object"));
	FESGContext::Register(TEXT("items"), TEXT("item_work"), &ESGItems::ViewWork, TEXT("view > jobs:object holds:object attempts:object parcels:object"));
	FESGContext::Register(TEXT("items"), TEXT("item_recipe"), &ESGItems::Recipe, TEXT("host recipe:id revision:int was:id? remove:bool? title:text? route:id? lane:id? output:object? upgrade:object? byproducts:array? price:array? tools:array? catalysts:array? variant:id? duration:int? fee:count? currency:id? learned_fact:id? level_fact:id? min_level:int? only_when:condition? quality:object? costs:authored|inputs|inputs_and_fee? failure:object? data:object? > revision:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_job_quote"), &ESGItems::PrepareRecipe, TEXT("ask recipe:id to:id? target:id? route:id? variant:id? batch:count=1 units:count=1 trace_output:bool? from:id? roots:array? roles:ids? owner:id? fuel_from:id? locked:last|never? explain:bool? verified:bool? access:object? observed:object? > value:bool quote:text? reason:id? missing:array? selection:array? duration:int? fee:int? level:int? revision:int? output:object? upgrade:object? byproducts:array? tools:array? batch:int? units:int?"));
	FESGContext::Register(TEXT("items"), TEXT("item_job_status"), &ESGItems::JobStatus, TEXT("ask job:id > value:id job:id status:id ready:int units:int? done:int? due:int? fee:int? recipe:id? revision:int? reason:id?"));
	FESGContext::Register(TEXT("items"), TEXT("item_job_start"), &ESGItems::StartJob, TEXT("job:id recipe:id? quote:text? to:id? target:id? route:id? variant:id? batch:count=1 units:count=1 trace_output:bool? from:id? roots:array? roles:ids? owner:id? fuel_from:id? locked:last|never? price:array? stacks:array? selection:array? output:object? upgrade:object? duration:int? lane:id? lanes:count=1 line:id? capacity:count? priority:int? clock:id? retry_after:count? retries:int? fee:count? currency:id? auto:bool? needs_room:bool? verified:bool? access:object? observed:object? > generation:int stacks:array due:int?"));
	FESGContext::Register(TEXT("items"), TEXT("item_job_complete"), &ESGItems::CompleteJob, TEXT("job:id > value:id"));
	FESGContext::Register(TEXT("items"), TEXT("item_job_collect"), &ESGItems::CollectJob, TEXT("job:id to:id? partial:bool? verified:bool? access:object? observed:object? > stack:id? spawn:int? count:count left:count?"));
	FESGContext::Register(TEXT("items"), TEXT("item_job_cancel"), &ESGItems::CancelJob, TEXT("job:id > value:id refund:int?"));
	FESGContext::Register(TEXT("items"), TEXT("item_job_hurry"), &ESGItems::HurryJob, TEXT("job:id amount:count? > due:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_job_pause"), &ESGItems::PauseJob, TEXT("job:id paused:bool=true > value:id"));
	FESGContext::Register(TEXT("items"), TEXT("item_attempt_start"), &ESGItems::StartAttempt, TEXT("attempt:id deadline:int fee:object protection:object? chance:number=1 requires:number? failure:none|damage|destroy? seed:int? returns:object? on_success:object? on_damage:object? show_chance:bool? stack:id? item:id? any:ids? tag:id? count:count? bound:id? unbound:bool? variant:id? provenance:id? container:id? within:id? outside:id? state:object? traits:object? quality:any? revision:int? custody:int? birth:int? spawn:int? cost_shape:object? like:id? policy:id? verified:bool? access:object? observed:object? > attempt:id stack:id status:id deadline:int protected:bool value:id"));
	FESGContext::Register(TEXT("items"), TEXT("item_attempt_status"), &ESGItems::AttemptStatus, TEXT("ask attempt:id > attempt:id status:id value:id protected:bool stack:id? deadline:int? reason:id? draw:number? score:number? owed:bool?"));
	FESGContext::Register(TEXT("items"), TEXT("item_attempt_end"), &ESGItems::EndAttempt, TEXT("attempt:id score:number? draw:number? disconnect:bool? refund:bool? to:id? verified:bool? access:object? observed:object? > attempt:id status:id value:id protected:bool stack:id? deadline:int? reason:id? draw:number? score:number? owed:bool?"));
	FESGContext::Register(TEXT("items"), TEXT("item_attachment_put"), &ESGItems::AttachmentPut, TEXT("stack:id slot:id kind:id base:int birth:int revision:int custody:int data:text digest:text viewers:bool? portable:bool? fork:bool? split:share|copy|refuse=refuse retention:int? verified:bool? access:object? observed:object? > key:text base:int revision:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_attachment_info"), &ESGItems::AttachmentInfo, TEXT("ask stack:id slot:id revision:int? birth:int? custody:int? base:int? key:text? verified:bool? access:object? observed:object? > value:bool key:text root:id base:int kind:id digest:text size:int revision:int birth:int custody:int until:int?"));
	FESGContext::Register(TEXT("items"), TEXT("item_attachment_collect"), &ESGItems::AttachmentCollect, TEXT("host key:text base:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_export_check"), &ESGItems::ExportCheck, TEXT("ask from:id? roots:array? roles:ids? owner:id? claims:bool? verified:bool? access:object? observed:object? > value:bool stacks:array attachments:array pins:array grants:array claims:array?"));
	FESGContext::Register(TEXT("items"), TEXT("item_carry_out"), &ESGItems::CarryOut, TEXT("host owner:id keep:bool? trip:id? > count:int"));
	FESGContext::Register(TEXT("items"), TEXT("item_carry_in"), &ESGItems::CarryIn, TEXT("host owner:id home:bool? trip:id? cancelled:bool? bags:object? stacks:object? pins:object? > count:int kept:ids? void:count?"));
	FESGContext::Register(TEXT("items"), TEXT("item_wake"), &ESGItems::Wake, TEXT("host limit:count=16 > count:int deferred:int more:bool"));
	FESGContext::Register(TEXT("items"), TEXT("item_retry"), &ESGItems::Retry, TEXT("host kind:expiry|hold|job|attempt|payload|parcel id:text drop:bool?"));
}
