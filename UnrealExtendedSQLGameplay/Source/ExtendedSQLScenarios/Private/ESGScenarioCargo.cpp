// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"
#include "ESQLSlot.h"

// What the members carry, lose and bring home, and the copy of a run for a save.
namespace ESG::Scenarios
{
static constexpr int32 MaxHeld = 256;
static constexpr int32 MaxFalls = 64;

static FHeld LotOf(const FContext& C, const FString& Run, const FString& Lot) { return PartOf(*C.Root, Part::Lots, Run, Lot); }
static bool IsHeld(const FRow& L) { return Str(L, TEXT("state")) == TEXT("held"); }

/** Lots that somebody carries now. What was used up or lost takes no place. */
static TArray<FString> HeldLots(const FContext& C, const FString& Run)
{
	return PartsOf(*C.Root, Part::Lots, Run).FilterByPredicate([&](const FString& Key) { return IsHeld(*LotOf(C, Run, Key)); });
}

static FHeld Carrier(const FContext& C, const FString& Run, const FString& Who)
{
	const FHeld P = PartOf(*C.Root, Part::Members, Run, Who);
	return P && Standing(*P) ? P : FHeld();
}

static void Tell(FContext& C, const FRow& L, const TCHAR* Action, int64 Count)
{
	auto Event = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("run"), TEXT("lot"), TEXT("origin"), TEXT("asset"), TEXT("kind"), TEXT("owner"), TEXT("beneficiary")}) if (L.HasField(Field)) Event->SetField(Field, L.TryGetField(Field));
	Event->SetStringField(TEXT("action"), Action);
	Event->SetNumberField(TEXT("count"), Count);
	C.EmitOwned(TEXT("cargo_moved"), Event);
}

static bool Lot(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("lot")), Who = Str(A, TEXT("participant")), Kind = Str(A, TEXT("kind"), TEXT("cargo")), To = Str(A, TEXT("beneficiary"), Who);
	if (!Run || !Run.Is(TEXT("active")) || !Id(Key) || !Positive(A, TEXT("count")) || !Id(Str(A, TEXT("asset"))) || !OptionalIds(A, {TEXT("kind"), TEXT("beneficiary"), TEXT("original"), TEXT("provider")}) ||
		!OptionalFields(A, EJson::Boolean, {TEXT("container")}) || (Bool(A, TEXT("container")) && Int(A, TEXT("count")) != 1) ||
		(Kind != TEXT("cargo") && Kind != TEXT("personal") && Kind != TEXT("permanent") && Kind != TEXT("borrowed") && Kind != TEXT("temporary")) ||
		(Kind == TEXT("borrowed") && !A.HasField(TEXT("original")))) return C.Fail(TEXT("invalid_lot"));
	const FHeld P = Carrier(C, Run.Key, Who), Beneficiary = PartOf(*C.Root, Part::Members, Run.Key, To);
	if (!P || !Beneficiary || Spectates(*Beneficiary) || Bool(*Beneficiary, TEXT("final")) || LotOf(C, Run.Key, Key) || HeldLots(C, Run.Key).Num() >= MaxHeld ||
		(C.bResolvedIntent && C.Issuer != Str(*P, TEXT("player")))) return C.Fail(TEXT("lot_conflict"));
	if (!CheckList(C, A, TEXT("actions"))) return false;
	auto L = MakeShared<FRow>();
	L->SetStringField(TEXT("run"), Run.Key);
	L->SetStringField(TEXT("lot"), Key);
	L->SetStringField(TEXT("origin"), Key);
	L->SetStringField(TEXT("original"), Str(A, TEXT("original"), Str(*P, TEXT("player"))));
	L->SetStringField(TEXT("owner"), Who);
	L->SetStringField(TEXT("beneficiary"), To);
	L->SetStringField(TEXT("asset"), Str(A, TEXT("asset")));
	L->SetStringField(TEXT("kind"), Kind);
	L->SetStringField(TEXT("state"), TEXT("held"));
	L->SetNumberField(TEXT("count"), Int(A, TEXT("count")));
	L->SetBoolField(TEXT("container"), Bool(A, TEXT("container")));
	if (A.HasField(TEXT("provider"))) L->SetStringField(TEXT("provider"), Str(A, TEXT("provider")));
	PutPart(C, Part::Lots, Run.Key, Key, L);
	Bump(C, Run.Key, TEXT("inventory"));
	if (!Perform(C, Run.Key, Arr(A, TEXT("actions")), {{TEXT("lot"), Text(Key)}, {TEXT("participant"), Text(Who)}})) return false;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("inventory"), Int(*FindRun(*C.Root, Run.Key), TEXT("inventory")));
	return true;
}

// Container links stay within one custody tree. Validate all descendants after
// a move so that a deep subtree cannot smuggle a cycle or exceed the depth cap.
static bool Ancestors(const FContext& C, const FString& Run, const FRow& L, const FString& Root, bool& bContains)
{
	const FString Who = Str(L, TEXT("owner"));
	FString Parent = Str(L, TEXT("parent"));
	bContains = Str(L, TEXT("lot")) == Root;
	for (int32 Depth = 0; !Parent.IsEmpty(); ++Depth)
	{
		const FHeld P = LotOf(C, Run, Parent);
		if (Depth >= 16 || !P || !Bool(*P, TEXT("container")) || Str(*P, TEXT("owner")) != Who || !IsHeld(*P)) return false;
		bContains |= Parent == Root;
		Parent = Str(*P, TEXT("parent"));
	}
	return true;
}

/** Two lots are the same goods when nothing but their count tells them apart. */
static bool Alike(const FRow& L, const FRow& R)
{
	for (const TCHAR* Field : {TEXT("origin"), TEXT("original"), TEXT("owner"), TEXT("beneficiary"), TEXT("asset"), TEXT("kind"), TEXT("provider"), TEXT("parent")}) if (Str(L, Field) != Str(R, Field)) return false;
	const FRow* From = Obj(L, TEXT("origins"));
	const FRow* To = Obj(R, TEXT("origins"));
	return !From && !To && !Bool(L, TEXT("container")) && !Bool(R, TEXT("container")) && !L.HasField(TEXT("slot")) && !R.HasField(TEXT("slot"));
}

static bool MoveLot(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("lot")), Op = Str(A, TEXT("action")), Who = Str(A, TEXT("participant"));
	if (!Run || !Run.Is(TEXT("active")) || Int(A, TEXT("inventory")) != Int(*Run, TEXT("inventory"))) return C.Fail(TEXT("stale_inventory"));
	const FHeld From = PartOf(*C.Root, Part::Members, Run.Key, Who), L = LotOf(C, Run.Key, Key);
	if (!From || !L || !IsHeld(*L) || Str(*L, TEXT("owner")) != Who || Bool(*From, TEXT("final")) || (Op == TEXT("recover") ? C.bResolvedIntent || Str(*From, TEXT("state")) != TEXT("fallen") :
		!Standing(*From) || (C.bResolvedIntent && C.Issuer != Str(*From, TEXT("player"))))) return C.Fail(TEXT("lot_conflict"));
	if (!CheckList(C, A, TEXT("actions"))) return false;
	const int64 Count = Int(*L, TEXT("count"));
	const bool bWorn = L->HasField(TEXT("slot"));
	// What somebody wears stays on the body until it is taken off, or until a rescuer takes it.
	if (bWorn && Op != TEXT("unequip") && Op != TEXT("recover")) return C.Fail(TEXT("lot_equipped"));
	if (Op == TEXT("split"))
	{
		const FString New = Str(A, TEXT("new_lot"));
		const int64 N = Positive(A, TEXT("count"));
		if (!Id(New) || LotOf(C, Run.Key, New) || HeldLots(C, Run.Key).Num() >= MaxHeld || !N || N >= Count || Bool(*L, TEXT("container")) || L->HasField(TEXT("origins"))) return C.Fail(TEXT("invalid_split"));
		auto Portion = Clone(*L);
		Portion->SetNumberField(TEXT("count"), N);
		Portion->SetStringField(TEXT("lot"), New);
		PutPart(C, Part::Lots, Run.Key, New, Portion);
		EditPart(C, Part::Lots, Run.Key, Key).SetNumberField(TEXT("count"), Count - N);
	}
	else if (Op == TEXT("merge"))
	{
		// Goods of different origin or for different people never flow together here.
		const FString Into = Str(A, TEXT("into"));
		const FHeld Other = LotOf(C, Run.Key, Into);
		if (!Other || Into == Key || !IsHeld(*Other) || !Alike(*L, *Other) || Count > MAX_int32 - Int(*Other, TEXT("count"))) return C.Fail(TEXT("invalid_merge"));
		EditPart(C, Part::Lots, Run.Key, Into).SetNumberField(TEXT("count"), Count + Int(*Other, TEXT("count")));
		DropPart(C, Part::Lots, Run.Key, Key);
	}
	else if (Op == TEXT("pack") || Op == TEXT("unpack"))
	{
		const FString Parent = Str(A, TEXT("parent"));
		if (Op == TEXT("pack") && !Id(Parent)) return C.Fail(TEXT("invalid_container"));
		FRow& Row = EditPart(C, Part::Lots, Run.Key, Key);
		if (Op == TEXT("unpack")) Row.RemoveField(TEXT("parent"));
		else Row.SetStringField(TEXT("parent"), Parent);
		for (const FString& Other : HeldLots(C, Run.Key))
		{
			bool bContains = false;
			if (!Ancestors(C, Run.Key, *LotOf(C, Run.Key, Other), Key, bContains)) return C.Fail(TEXT("invalid_container"));
		}
	}
	else if (Op == TEXT("equip") || Op == TEXT("unequip"))
	{
		const FString Slot = Str(A, TEXT("slot"));
		if (Op == TEXT("equip"))
		{
			if (!Id(Slot) || Count != 1 || L->HasField(TEXT("parent")) || HeldLots(C, Run.Key).ContainsByPredicate([&](const FString& Other)
				{ const FHeld O = LotOf(C, Run.Key, Other); return Str(*O, TEXT("owner")) == Who && Str(*O, TEXT("slot")) == Slot; })) return C.Fail(TEXT("invalid_equipment"));
			EditPart(C, Part::Lots, Run.Key, Key).SetStringField(TEXT("slot"), Slot);
		}
		else if (!bWorn) return C.Fail(TEXT("invalid_equipment"));
		else EditPart(C, Part::Lots, Run.Key, Key).RemoveField(TEXT("slot"));
	}
	else if (Op == TEXT("recover") || Op == TEXT("transfer"))
	{
		const FString To = Str(A, TEXT("to")), Policy = Str(A, TEXT("gains"), TEXT("beneficiary"));
		if (To == Who || !Carrier(C, Run.Key, To) || (Policy != TEXT("beneficiary") && (Policy != TEXT("receiver") || C.bResolvedIntent))) return C.Fail(TEXT("invalid_holder"));
		TArray<FString> Moved;
		for (const FString& Other : HeldLots(C, Run.Key))
		{
			const FHeld Child = LotOf(C, Run.Key, Other);
			bool bContains = Other == Key;
			if (Child->HasField(TEXT("lot")) && !Ancestors(C, Run.Key, *Child, Key, bContains)) return C.Fail(TEXT("invalid_container"));
			if (bContains) Moved.Add(Other);
		}
		for (const FString& Other : Moved)
		{
			FRow& Item = EditPart(C, Part::Lots, Run.Key, Other);
			// Older stored lots only recorded owner. Freeze beneficiary before changing custody.
			if (!Item.HasField(TEXT("beneficiary"))) Item.SetStringField(TEXT("beneficiary"), Who);
			// A trade that both sides agreed to gives the goods away, and so does loot where the host allows it.
			// Otherwise they are only carried.
			if (Policy == TEXT("receiver") && Str(Item, TEXT("kind"), TEXT("cargo")) != TEXT("borrowed")) Item.SetStringField(TEXT("beneficiary"), To);
			Item.SetStringField(TEXT("owner"), To);
			Item.RemoveField(TEXT("slot"));
			if (Op == TEXT("recover")) Item.SetNumberField(TEXT("recovered_life"), Int(*From, TEXT("life")));
		}
		EditPart(C, Part::Lots, Run.Key, Key).RemoveField(TEXT("parent"));
	}
	else if (Op == TEXT("consume") && Str(*L, TEXT("kind"), TEXT("cargo")) == TEXT("cargo") && !Bool(*L, TEXT("container")))
	{
		const int64 N = Positive(A, TEXT("count"), Count);
		if (!N || N > Count || (N < Count && L->HasField(TEXT("origins")))) return C.Fail(TEXT("invalid_cargo_action"));
		// What is used up is gone. The event is its record.
		if (N == Count) DropPart(C, Part::Lots, Run.Key, Key);
		else EditPart(C, Part::Lots, Run.Key, Key).SetNumberField(TEXT("count"), Count - N);
		Tell(C, *L, TEXT("consume"), N);
	}
	else return C.Fail(TEXT("invalid_cargo_action"));
	if (Op == TEXT("recover") || Op == TEXT("transfer")) Tell(C, *LotOf(C, Run.Key, Key), *Op, Count);
	Bump(C, Run.Key, TEXT("inventory"));
	if (!C.Error.IsEmpty() || !Perform(C, Run.Key, Arr(A, TEXT("actions")), {{TEXT("lot"), Text(Key)}, {TEXT("participant"), Text(Who)}})) return false;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("inventory"), Int(*FindRun(*C.Root, Run.Key), TEXT("inventory")));
	return true;
}

/** Make one new lot out of parts of others. The new one knows how much of which origin is in it. */
static bool Craft(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString New = Str(A, TEXT("new_lot")), Who = Str(A, TEXT("participant"));
	const FRow* Inputs = Obj(A, TEXT("inputs"));
	if (!Run || !Run.Is(TEXT("active")) || Int(A, TEXT("inventory")) != Int(*Run, TEXT("inventory"))) return C.Fail(TEXT("stale_inventory"));
	const FHeld P = Carrier(C, Run.Key, Who);
	if (!P || (C.bResolvedIntent && C.Issuer != Str(*P, TEXT("player"))) || !Id(New) || LotOf(C, Run.Key, New)) return C.Fail(TEXT("lot_conflict"));
	if (!Inputs || Inputs->Values.IsEmpty() || Inputs->Values.Num() > 32 || !Id(Str(A, TEXT("asset"))) || !Positive(A, TEXT("count")) || !OptionalIds(A, {TEXT("beneficiary"), TEXT("provider")})) return C.Fail(TEXT("invalid_craft"));
	if (!CheckList(C, A, TEXT("actions"))) return false;
	FString Gains = Str(A, TEXT("beneficiary")), Kind;
	auto Origins = MakeShared<FRow>();
	for (const FString& Key : SortedKeys(*Inputs))
	{
		const FHeld L = LotOf(C, Run.Key, Key);
		const int64 N = Positive(*Inputs, Key);
		if (!L || !IsHeld(*L) || Str(*L, TEXT("owner")) != Who || !N || N > Int(*L, TEXT("count")) || Bool(*L, TEXT("container")) || L->HasField(TEXT("slot")) || (N < Int(*L, TEXT("count")) && L->HasField(TEXT("origins")))) return C.Fail(TEXT("lot_conflict"));
		const FString Own = Str(*L, TEXT("kind"), TEXT("cargo")), For = Str(*L, TEXT("beneficiary"), Who);
		// Borrowed and temporary things keep their obligation. They cannot disappear in something else.
		if (Own == TEXT("borrowed") || Own == TEXT("temporary") || (!Kind.IsEmpty() && Own != Kind)) return C.Fail(TEXT("mixed_kind"));
		Kind = Own;
		if (!A.HasField(TEXT("beneficiary")) && !Gains.IsEmpty() && Gains != For) return C.Fail(TEXT("mixed_beneficiary"));
		if (Gains.IsEmpty()) Gains = For;
		const FRow* Known = Obj(*L, TEXT("origins"));
		if (Known) for (const auto& Pair : Known->Values) Origins->SetNumberField(FString(*Pair.Key), Int(*Origins, FString(*Pair.Key)) + Int(*Known, FString(*Pair.Key)));
		else Origins->SetNumberField(Str(*L, TEXT("origin"), Key), Int(*Origins, Str(*L, TEXT("origin"), Key)) + N);
	}
	const FHeld Beneficiary = PartOf(*C.Root, Part::Members, Run.Key, Gains);
	if (!Beneficiary || Bool(*Beneficiary, TEXT("final")) || Spectates(*Beneficiary) || (A.HasField(TEXT("beneficiary")) && C.bResolvedIntent)) return C.Fail(TEXT("invalid_holder"));
	for (const FString& Key : SortedKeys(*Inputs))
	{
		const int64 Left = Int(*LotOf(C, Run.Key, Key), TEXT("count")) - Int(*Inputs, Key);
		if (Left) EditPart(C, Part::Lots, Run.Key, Key).SetNumberField(TEXT("count"), Left);
		else DropPart(C, Part::Lots, Run.Key, Key);
	}
	auto L = MakeShared<FRow>();
	L->SetStringField(TEXT("run"), Run.Key);
	L->SetStringField(TEXT("lot"), New);
	L->SetStringField(TEXT("origin"), New);
	L->SetObjectField(TEXT("origins"), Origins);
	L->SetStringField(TEXT("original"), Str(*Beneficiary, TEXT("player")));
	L->SetStringField(TEXT("owner"), Who);
	L->SetStringField(TEXT("beneficiary"), Gains);
	L->SetStringField(TEXT("asset"), Str(A, TEXT("asset")));
	L->SetStringField(TEXT("kind"), Kind);
	L->SetStringField(TEXT("state"), TEXT("held"));
	L->SetNumberField(TEXT("count"), Int(A, TEXT("count")));
	L->SetBoolField(TEXT("container"), false);
	if (A.HasField(TEXT("provider"))) L->SetStringField(TEXT("provider"), Str(A, TEXT("provider")));
	PutPart(C, Part::Lots, Run.Key, New, L);
	Bump(C, Run.Key, TEXT("inventory"));
	auto Event = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("run"), TEXT("lot"), TEXT("asset"), TEXT("count"), TEXT("owner"), TEXT("beneficiary")}) Event->SetField(Field, L->TryGetField(Field));
	Event->SetNumberField(TEXT("inputs"), Inputs->Values.Num());
	C.EmitOwned(TEXT("cargo_crafted"), Event);
	if (!Perform(C, Run.Key, Arr(A, TEXT("actions")), {{TEXT("lot"), Text(New)}, {TEXT("participant"), Text(Who)}})) return false;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("inventory"), Int(*FindRun(*C.Root, Run.Key), TEXT("inventory")));
	C.Output->SetObjectField(TEXT("origins"), Clone(*Origins));
	return C.Error.IsEmpty();
}

/** Hand over goods that were brought home, or take back what was borrowed. Each lot ends this way once. */
static bool ClaimLot(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("lot"));
	const bool bReturn = C.Operation == TEXT("scenario_return_lot");
	const FHeld L = Run ? LotOf(C, Run.Key, Key) : FHeld();
	const FHeld P = L ? PartOf(*C.Root, Part::Members, Run.Key, Str(*L, bReturn ? TEXT("owner") : TEXT("beneficiary"), Str(*L, TEXT("owner")))) : FHeld();
	if (!L || !P || Str(*L, TEXT("state")) != (bReturn ? TEXT("return_due") : TEXT("claimable")) || (Str(*P, TEXT("player")) != C.Issuer && (!bReturn || C.bResolvedIntent)) ||
		(A.HasField(TEXT("asset")) && Str(A, TEXT("asset")) != Str(*L, TEXT("asset"))) || (A.HasField(TEXT("count")) && Int(A, TEXT("count")) != Int(*L, TEXT("count")))) return C.Fail(TEXT("claim_unavailable"));
	if (!CheckList(C, A, TEXT("actions"))) return false;
	// The definition may say how goods reach a bag.
	const TArray<FValue> Work = Arr(A.HasField(TEXT("actions")) || bReturn ? A : *Run.Plan, A.HasField(TEXT("actions")) || bReturn ? TEXT("actions") : TEXT("hand_over"));
	FRow& Row = EditPart(C, Part::Lots, Run.Key, Key);
	Row.SetStringField(TEXT("state"), bReturn ? TEXT("returned") : TEXT("delivered"));
	Row.SetNumberField(TEXT("closed_at"), C.Now);
	auto Event = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("run"), TEXT("lot"), TEXT("asset"), TEXT("count"), TEXT("origin"), TEXT("original"), TEXT("state")}) Event->SetField(Field, Row.TryGetField(Field));
	Event->SetStringField(TEXT("player"), Str(*P, TEXT("player")));
	if (!Perform(C, Run.Key, Work, {{TEXT("lot"), Text(Key)}, {TEXT("asset"), L->TryGetField(TEXT("asset"))}, {TEXT("count"), L->TryGetField(TEXT("count"))}, {TEXT("player"), P->TryGetField(TEXT("player"))}})) return false;
	C.Output = Clone(*Event);
	C.EmitOwned(TEXT("cargo_claimed"), Event);
	return C.Error.IsEmpty();
}

// --- Falls

bool RecordLoss(FContext& C, const FRun& Run, const FRow& P, const FRow& A)
{
	const FString Who = Str(P, TEXT("participant")), Life = LexToString(Int(P, TEXT("life"))), Key = Who + TEXT("/") + Life;
	if (PartOf(*C.Root, Part::Falls, Run.Key, Key) || !IdList(A, TEXT("losses")) || !OptionalIds(A, {TEXT("award")})) return C.Fail(TEXT("invalid_fall"));
	auto Record = MakeShared<FRow>();
	Record->SetNumberField(TEXT("life"), Int(P, TEXT("life")));
	Record->SetNumberField(TEXT("at"), C.Now);
	Record->SetNumberField(TEXT("draw"), int64(C.RandomOf(StreamOf(Run, TEXT("fall|") + Key)) * 1000000));
	if (A.HasField(TEXT("award"))) Record->SetStringField(TEXT("award"), Str(A, TEXT("award")));
	FRow& Eligible = Ensure(*Record, TEXT("eligible"));
	for (const FString& Lot : HeldLots(C, Run.Key))
		if (const FHeld L = LotOf(C, Run.Key, Lot); Str(*L, TEXT("owner")) == Who && Str(*L, TEXT("kind"), TEXT("cargo")) == TEXT("cargo") && !Bool(*L, TEXT("container"))) Eligible.SetNumberField(Lot, Int(*L, TEXT("count")));
	const auto& Losses = Arr(A, TEXT("losses"));
	for (const auto& Item : Losses)
	{
		if (!Eligible.HasField(Item->AsString())) return C.Fail(TEXT("invalid_loss"));
		FRow& L = EditPart(C, Part::Lots, Run.Key, Item->AsString());
		L.SetStringField(TEXT("state"), TEXT("lost"));
		for (const TCHAR* Field : {TEXT("parent"), TEXT("slot")}) L.RemoveField(Field);
		L.SetNumberField(TEXT("life"), Int(P, TEXT("life")));
		L.SetNumberField(TEXT("closed_at"), C.Now);
	}
	Record->SetArrayField(TEXT("losses"), Losses);
	PutPart(C, Part::Falls, Run.Key, Key, Record);
	// An endless match forgets its oldest falls together with what was lost in them.
	TArray<FString> Own = PartsOf(*C.Root, Part::Falls, Run.Key).FilterByPredicate([&](const FString& Fall) { return Fall.StartsWith(Who + TEXT("/"), ESearchCase::CaseSensitive); });
	Own.Sort([&](const FString& L, const FString& R) { return Int(*PartOf(*C.Root, Part::Falls, Run.Key, L), TEXT("life")) < Int(*PartOf(*C.Root, Part::Falls, Run.Key, R), TEXT("life")); });
	for (int32 I = 0; I + MaxFalls < Own.Num(); ++I)
	{
		const TArray<FValue> Old = Arr(*PartOf(*C.Root, Part::Falls, Run.Key, Own[I]), TEXT("losses"));
		for (const auto& Item : Old) if (const FHeld L = LotOf(C, Run.Key, Item->AsString()); L && Str(*L, TEXT("state")) == TEXT("lost")) DropPart(C, Part::Lots, Run.Key, Item->AsString());
		DropPart(C, Part::Falls, Run.Key, Own[I]);
	}
	if (!Losses.IsEmpty()) Bump(C, Run.Key, TEXT("inventory"));
	return true;
}

static bool Reveal(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	if (!Run) return C.Fail(TEXT("unknown_run"));
	const FString Who = Str(A, TEXT("participant")), Key = Who + TEXT("/") + LexToString(Int(A, TEXT("life")));
	const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Who), Record = PartOf(*C.Root, Part::Falls, Run.Key, Key);
	// After the run nobody can connect to it any more. The result still belongs to its player.
	if (!P || Str(*P, TEXT("player")) != C.Issuer || (!Bool(*P, TEXT("connected")) && !Run.Is(TEXT("closed")))) return C.Fail(TEXT("not_member"));
	if (!Record) return C.Fail(TEXT("unknown_fall"));
	C.Output = Clone(*Record);
	if (!Bool(*Record, TEXT("seen"))) EditPart(C, Part::Falls, Run.Key, Key).SetBoolField(TEXT("seen"), true);
	return true;
}

static bool InspectLot(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A, true);
	const FHeld L = Run ? LotOf(C, Run.Key, Str(A, TEXT("lot"))) : FHeld();
	if (!L) return C.Fail(TEXT("lot_unavailable"));
	// The comrade who carried it out may be gone from the records. The claim is still there.
	const FHeld Owner = PartOf(*C.Root, Part::Members, Run.Key, Str(*L, TEXT("owner"))), Gains = PartOf(*C.Root, Part::Members, Run.Key, Str(*L, TEXT("beneficiary"), Str(*L, TEXT("owner"))));
	const bool bHeld = IsHeld(*L);
	if (!(Owner && Str(*Owner, TEXT("player")) == C.Issuer && Bool(*Owner, TEXT("connected")) && bHeld) &&
		!(Gains && Str(*Gains, TEXT("player")) == C.Issuer && (!bHeld || (Bool(*Gains, TEXT("connected")) && !Bool(*Gains, TEXT("final")))))) return C.Fail(TEXT("lot_unavailable"));
	for (const TCHAR* Field : {TEXT("lot"), TEXT("origin"), TEXT("asset"), TEXT("kind"), TEXT("count"), TEXT("state"), TEXT("life"), TEXT("recovered_life"), TEXT("receipt"), TEXT("slot"), TEXT("origins")})
		if (L->HasField(Field)) C.Output->SetField(Field, L->TryGetField(Field));
	return true;
}

// --- The end of a member and of the run

void Resolve(FContext& C, const FString& Run, const FString& Who, const FString& Outcome)
{
	{
		FRow& P = EditPart(C, Part::Members, Run, Who);
		P.SetStringField(TEXT("state"), Outcome);
		P.SetBoolField(TEXT("final"), true);
		P.SetNumberField(TEXT("closed_at"), C.Now);
		for (const TCHAR* Field : {TEXT("retry"), TEXT("hold_until")}) P.RemoveField(Field);
	}
	Bump(C, Run, TEXT("roster"));
	Bump(C, Run, TEXT("inventory"));
	if (Str(*FindRun(*C.Root, Run), TEXT("leader")) == Who) Elect(C, Run);
	for (const FString& Key : HeldLots(C, Run))
	{
		if (Str(*LotOf(C, Run, Key), TEXT("owner")) != Who) continue;
		FRow& L = EditPart(C, Part::Lots, Run, Key);
		const FString Kind = Str(L, TEXT("kind"), TEXT("cargo"));
		// Personal gear in the hands of a comrade goes back to its owner, whatever happens to the comrade.
		const bool bOwn = Str(L, TEXT("beneficiary"), Who) == Who;
		L.SetStringField(TEXT("state"), Kind == TEXT("borrowed") ? TEXT("return_due") : Kind == TEXT("temporary") ? TEXT("revoked") :
			Kind == TEXT("personal") || Kind == TEXT("permanent") ? (bOwn ? TEXT("retained") : TEXT("claimable")) : Outcome == TEXT("extracted") ? TEXT("claimable") : TEXT("forfeited"));
		L.SetStringField(TEXT("receipt"), Key);
		for (const TCHAR* Field : {TEXT("parent"), TEXT("slot")}) L.RemoveField(Field);
		if (const FString State = Str(L, TEXT("state")); State != TEXT("claimable") && State != TEXT("return_due")) L.SetNumberField(TEXT("closed_at"), C.Now);
	}
	C.EmitOwned(TEXT("participant_resolved"), Shown(*PartOf(*C.Root, Part::Members, Run, Who)));
}

void CloseMembers(FContext& C, const FString& Run, bool bSuccess)
{
	// A run that ends during a pause ends at the time at which it stood still.
	if (const FRun R = FindRun(*C.Root, Run); R->HasField(TEXT("paused_at"))) ShiftClock(C, Run, C.Now - Int(*R, TEXT("paused_at")));
	{
		FRow& Head = Edit(C, Run);
		Head.SetStringField(TEXT("state"), TEXT("closed"));
		Head.SetBoolField(TEXT("success"), bSuccess);
		Head.SetNumberField(TEXT("end"), C.Now);
		Head.SetNumberField(TEXT("closed_at"), C.Now);
		for (const TCHAR* Field : {TEXT("ending"), TEXT("waiting"), TEXT("empty_at"), TEXT("retry"), TEXT("paused_at"), TEXT("paused_offline")}) Head.RemoveField(Field);
	}
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run, Key);
		if (Bool(*P, TEXT("final"))) continue;
		const TArray<FString> Carried = bSuccess ? TArray<FString>() : LotsOf(C, Run, Key);
		// Whoever is down but not out is carried home by the others, when the author wants it so.
		const bool bHome = bSuccess && (Str(*P, TEXT("state")) == TEXT("standing") || Str(*FindRun(*C.Root, Run).Plan, TEXT("fallen")) == TEXT("home"));
		Resolve(C, Run, Key, Spectates(*P) ? TEXT("spectated") : bHome ? TEXT("extracted") : TEXT("forfeited"));
		Spare(C, Run, Carried);
	}
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run))
		if (Str(*PartOf(*C.Root, Part::Forks, Run, Key), TEXT("state")) == TEXT("open")) EditPart(C, Part::Forks, Run, Key).SetStringField(TEXT("state"), TEXT("cancelled"));
}

void QueueReturns(FContext& C, const FString& Run, const FString& Destination)
{
	if (Destination.IsEmpty()) return;
	Edit(C, Run).SetStringField(TEXT("destination"), Destination);
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run, Key);
		// Whoever left the lobby has never been away.
		if (Spectates(*P) || GaveUp(*P)) continue;
		const FString Player = Str(*P, TEXT("player"));
		if (const FHeld Known = PartOf(*C.Root, Part::Returns, Run, Player); Known && Int(*Known, TEXT("admission")) >= Int(*P, TEXT("admission"))) continue;
		auto Entry = MakeShared<FRow>();
		Entry->SetStringField(TEXT("participant"), Key);
		Entry->SetNumberField(TEXT("admission"), Int(*P, TEXT("admission")));
		Entry->SetStringField(TEXT("destination"), Destination);
		Entry->SetBoolField(TEXT("recovery"), !Bool(*P, TEXT("connected")));
		Entry->SetBoolField(TEXT("pending"), true);
		PutPart(C, Part::Returns, Run, Player, Entry);
	}
}

static bool Summary(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A, true);
	if (!Run || !Run.Is(TEXT("closed"))) return C.Fail(TEXT("not_closed"));
	const FString Key = Str(A, TEXT("participant"));
	const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Key);
	if (!P || Str(*P, TEXT("player")) != C.Issuer) return C.Fail(TEXT("not_member"));
	C.Output->SetBoolField(TEXT("success"), Bool(*Run, TEXT("success")));
	C.Output->SetStringField(TEXT("state"), Str(*P, TEXT("state")));
	C.Output->SetNumberField(TEXT("elapsed"), Int(*Run, TEXT("end")) - Int(*Run, TEXT("start")));
	const FHeld Pending = PartOf(*C.Root, Part::Returns, Run.Key, C.Issuer);
	if (Pending && Str(*Pending, TEXT("participant")) == Key) C.Output->SetObjectField(TEXT("travel"), Clone(*Pending));
	return true;
}

static bool ReturnHome(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	if (!Run || !Run.Is(TEXT("closed"))) return C.Fail(TEXT("not_closed"));
	const FHeld Entry = PartOf(*C.Root, Part::Returns, Run.Key, C.Issuer);
	if (!Entry || !Bool(*Entry, TEXT("pending")) || Str(*Entry, TEXT("participant")) != Str(A, TEXT("participant")) || Str(*Entry, TEXT("destination")) != Str(A, TEXT("destination"))) return C.Fail(TEXT("stale_arrival"));
	if (!CheckList(C, A, TEXT("actions"))) return false;
	{
		FRow& Row = EditPart(C, Part::Returns, Run.Key, C.Issuer);
		Row.SetBoolField(TEXT("pending"), false);
		Row.SetNumberField(TEXT("closed_at"), C.Now);
	}
	if (!Perform(C, Run.Key, Arr(A, TEXT("actions")), {{TEXT("player"), Text(C.Issuer)}, {TEXT("participant"), Text(Str(A, TEXT("participant")))}})) return false;
	C.Output = Clone(*PartOf(*C.Root, Part::Returns, Run.Key, C.Issuer));
	C.Output->SetStringField(TEXT("run"), Run.Key);
	C.Emit(TEXT("scenario_returned"), *C.Output);
	return C.Error.IsEmpty();
}

// --- A copy for a save

/** End a run in a copy of the world: as its phases have already decided, otherwise as if the host had given it up. The
 * live run goes on. The copy runs no step of an author. Seats, cleanup, income and the steps of the providers stay due
 * and run when the copy is played. */
static bool PrepareSave(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	if (C.bResolvedIntent || !Run || Run.Is(TEXT("closed")) || Run.Is(TEXT("cancelled")) || !OptionalIds(A, {TEXT("destination")})) return C.Fail(TEXT("inactive_run"));
	FContext Copy;
	Copy.Now = C.Now;
	Copy.Scope = C.Scope;
	Copy.Issuer = C.Issuer;
	Copy.Root = Share(*C.Root);
	if (Run.Is(TEXT("active")) || Run.Is(TEXT("resolving")))
	{
		const FRow* Ending = Obj(*Run, TEXT("ending"));
		VoidRounds(Copy, Run.Key);
		OweEverything(Copy, Run.Key, Ending && Bool(*Ending, TEXT("success")));
		QueueReturns(Copy, Run.Key, Str(A, TEXT("destination")));
	}
	// Nobody has arrived yet. The seats and the compensation are settled by the next wake of the copy.
	else Close(Copy, Run.Key);
	Edit(Copy, Run.Key).SetBoolField(TEXT("abandoned"), true);
	if (!Copy.Error.IsEmpty()) return C.Fail(Copy.Error);
	const FRow Nothing;
	const FRow* Before = Obj(*C.Root, TEXT("scenarios"));
	const FRow* After = Obj(*Copy.Root, TEXT("scenarios"));
	TArray<FValue> Rows;
	for (const FString& Name : SortedKeys(*After))
	{
		const FRow* New = Obj(*After, Name);
		const FRow* Old = Obj(*Before, Name);
		if (!New || New == Old) continue;
		for (const FString& Key : SortedKeys(*New))
		{
			const FRow* Next = Obj(*New, Key);
			const FRow* Last = Old ? Obj(*Old, Key) : nullptr;
			if (!Next || Next == Last || (Last && Json(*Next) == Json(*Last))) continue;
			auto Row = MakeShared<FRow>();
			Row->SetStringField(TEXT("family"), Name);
			Row->SetStringField(TEXT("entity"), Key);
			if (Last) Row->SetObjectField(TEXT("before"), Clone(*Last));
			Row->SetObjectField(TEXT("after"), Clone(*Next));
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetStringField(TEXT("scope"), C.Scope);
	C.Output->SetStringField(TEXT("run"), Run.Key);
	C.Output->SetArrayField(TEXT("rows"), Rows);
	return true;
}

void RegisterCargo()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_lot"), &Lot, TEXT("run:id lot:id participant:id asset:id count:count epoch:int? authority:text? kind:cargo|personal|permanent|borrowed|temporary? beneficiary:id? original:id? provider:id? container:bool? actions:steps? > inventory:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_move_lot"), &MoveLot, TEXT("run:id lot:id participant:id inventory:int action:split|merge|pack|unpack|equip|unequip|recover|transfer|consume epoch:int? authority:text? new_lot:id? count:count? into:id? parent:id? slot:id? to:id? gains:beneficiary|receiver? actions:steps? > inventory:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_craft"), &Craft, TEXT("run:id participant:id inventory:int inputs:object new_lot:id asset:id count:count epoch:int? authority:text? beneficiary:id? provider:id? actions:steps? > inventory:int origins:object"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_claim_lot"), &ClaimLot, TEXT("run:id lot:id epoch:int? authority:text? asset:id? count:count? actions:steps? > run:id lot:id asset:id count:int state:id"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_return_lot"), &ClaimLot, TEXT("run:id lot:id epoch:int? authority:text? asset:id? count:count? actions:steps? > run:id lot:id asset:id count:int state:id"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_lot_status"), &InspectLot, TEXT("ask run:id lot:id epoch:int? authority:text? > lot:id origin:id asset:id kind:id count:int state:id life:int? recovered_life:int? receipt:id? slot:id? origins:object?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_reveal"), &Reveal, TEXT("run:id participant:id life:int epoch:int? authority:text? > life:int at:int draw:int eligible:object losses:ids award:id? seen:bool?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_summary"), &Summary, TEXT("ask run:id participant:id epoch:int? authority:text? > success:bool state:id elapsed:int travel:object?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_return"), &ReturnHome, TEXT("run:id participant:id destination:id epoch:int? authority:text? actions:steps? > run:id participant:id destination:id recovery:bool pending:bool"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_prepare_save"), &PrepareSave, TEXT("host run:id epoch:int? authority:text? destination:id? > scope:id run:id rows:array"));
}
}

bool ESG::ScenarioSaveCopy(FESQLSlot& Slot, const FESGResult& Prepared)
{
	if (!Prepared.bTerminal || !Prepared.bAccepted || Prepared.Revision < 1 || Slot.Transform.Ledger || Slot.Transform.bPreview) return false;
	const auto Data = Parse(Prepared.Output);
	const FString Scope = Str(*Data, TEXT("scope")), Run = Str(*Data, TEXT("run"));
	const auto& Rows = Arr(*Data, TEXT("rows"));
	if (!Id(Scope) || !Id(Run) || Rows.IsEmpty()) return false;
	auto Encoded = [](const FJsonObject& Record)
	{
		FJsonObject Row;
		Row.SetObjectField(TEXT("v"), Clone(Record));
		return Json(Row);
	};
	TArray<TSharedPtr<FJsonValue>> All;
	FJsonObject Families;
	bool bHead = false;
	for (const auto& Entry : Rows)
	{
		const auto* Row = ESG::World::AsRow(Entry);
		const auto* After = Row ? Obj(*Row, TEXT("after")) : nullptr;
		const auto* Before = Row ? Obj(*Row, TEXT("before")) : nullptr;
		if (!After || !Id(Str(*Row, TEXT("family")))) return false;
		bHead |= Before && Str(*Row, TEXT("family")) == TEXT("runs") && Str(*Row, TEXT("entity")) == Run && Bool(*After, TEXT("abandoned"));
		All.Add(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{Row->TryGetField(TEXT("family")), Row->TryGetField(TEXT("entity")), MakeShared<FJsonValueString>(Encoded(*After))}));
		if (!Before) Families.SetObjectField(Str(*Row, TEXT("family")), MakeShared<FJsonObject>());
	}
	if (!bHead) return false;
	Slot.bSQLOnly = true;
	// The revision proves that nothing in the scope has changed since the copy was prepared.
	const TCHAR* Fence = TEXT("EXISTS(SELECT 1 FROM rule_scope WHERE scope=:scope AND revision=:revision)");
	auto Add = [&](const FString& Sql, int64 Count, TMap<FString, FESQLValue> Values)
	{
		auto& Change = Slot.Transform.Statements.AddDefaulted_GetRef();
		Change.Sql = Sql;
		Change.Parameters = MoveTemp(Values);
		Change.Parameters.Add(TEXT("scope"), FESQLValue::Text(Scope));
		Change.Parameters.Add(TEXT("revision"), FESQLValue::Integer(Prepared.Revision));
		Change.ExpectedChanges = Count;
		Change.RefusalReason = TEXT("stale_abandonment");
	};
	FJsonObject List;
	List.SetArrayField(TEXT("r"), All);
	const FString Packed = Json(List);
	// The list finds its rows by their key. The other records of the world cost nothing, however many they are.
	Add(FString(TEXT("INSERT INTO rule_record(scope,module,family,entity,body) SELECT :scope,'scenarios',json_extract(value,'$[0]'),json_extract(value,'$[1]'),json_extract(value,'$[2]') FROM json_each(:rows) WHERE ")) + Fence +
		TEXT(" ON CONFLICT(scope,module,family,entity) DO UPDATE SET body=excluded.body"), All.Num(), {{TEXT("rows"), FESQLValue::Text(Packed.Mid(5, Packed.Len() - 6))}});
	// The header names every family that has rows.
	if (Families.Values.Num())
		Add(FString(TEXT("UPDATE rule_state SET body=json_patch(body,:families) WHERE scope=:scope AND module='scenarios' AND ")) + Fence, 1, {{TEXT("families"), FESQLValue::Text(Json(Families))}});
	return true;
}
