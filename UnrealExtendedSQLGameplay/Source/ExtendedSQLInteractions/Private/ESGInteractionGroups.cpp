// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionInternal.h"

// Objects that must be used together: a number of endpoints or players inside a time window, an order, or
// roles that are occupied at the same time.
namespace ESG::Interactions
{
/** The roles or the order that a group waits for. Everything else of its rule is a number or a flag. */
static FString PatternOf(const FRow& A)
{
	FRow Shape;
	if (const FRow* Roles = Obj(A, TEXT("roles"))) Shape.SetObjectField(TEXT("roles"), Clone(*Roles));
	if (!Arr(A, TEXT("order")).IsEmpty()) Shape.SetArrayField(TEXT("order"), Arr(A, TEXT("order")));
	return Json(Shape);
}
static bool SameRule(const FRow& G, const FRow& A, int64 Required)
{
	return G.HasField(TEXT("window")) && Str(G, TEXT("pattern"), TEXT("{}")).Equals(PatternOf(A), ESearchCase::CaseSensitive) && Int(G, TEXT("required")) == Required &&
		Int(G, TEXT("window")) == Int(A, TEXT("window")) && Bool(G, TEXT("performers")) == Bool(A, TEXT("performers")) && Bool(G, TEXT("parts")) == A.HasField(TEXT("part"));
}
static bool ByRole(const FRow& G) { return Str(G, TEXT("pattern")).StartsWith(TEXT("{\"roles\"")); }

/** Whether the session in a role still counts at this moment. */
static bool InRole(const FContext& C, const FRow& G, const FString& Key)
{
	const FHeld T = ClaimAt(*C.Root, Key);
	return T && Occupied(C, *T) && C.Now - Int(*T, TEXT("finished")) <= Int(G, TEXT("window"));
}

/** Contributions that still count at this moment, by the rule of the group. */
static TArray<FString> Counting(const FContext& C, const FRow& G)
{
	TArray<FString> Out;
	const int64 Window = Int(G, TEXT("window"));
	if (const FRow* Members = Obj(G, TEXT("members")))
		for (const FString& Name : SortedKeys(*Members))
			if (ByRole(G) ? InRole(C, G, Str(*Members, Name)) : C.Now - Int(*Members, Name) <= Window) Out.Add(Name);
	for (const auto& Entry : Arr(G, TEXT("tail"))) if (C.Now - Int(*AsRow(Entry), TEXT("at")) <= Window) Out.Add(Str(*AsRow(Entry), TEXT("id")));
	return Out;
}

bool Counts(const FContext& C, const FRow& Group) { return !Counting(C, Group).IsEmpty(); }

void MoveSeats(FContext& C, const FString& From, const FString& To)
{
	const FRow* Rows = Family(*C.Root, TEXT("groups"));
	for (const FString& Group : Rows ? SortedKeys(*Rows) : TArray<FString>())
	{
		const FHeld G = Hold(Family(*C.Root, TEXT("groups")), Group);
		const FRow* Members = ByRole(*G) ? Obj(*G, TEXT("members")) : nullptr;
		if (Members) for (const FString& Role : SortedKeys(*Members)) if (Str(*Members, Role) == From) Ensure(Ensure(Table(C, TEXT("groups")), Group), TEXT("members")).SetStringField(Role, To);
	}
}

/** Note on a use that it counted for a group. False when there is no such use. */
static bool Spend(FContext& C, const FString& Attempt, bool bSession, const FString& Group)
{
	auto Mark = [&Group](FRow& Use)
	{
		auto Groups = Arr(Use, TEXT("groups"));
		Groups.Add(MakeShared<FJsonValueString>(Group));
		Use.SetArrayField(TEXT("groups"), Groups);
	};
	if (bSession)
	{
		FString Key;
		if (!AttemptOf(*C.Root, C.Issuer, Attempt, &Key)) return false;
		Mark(Ensure(Table(C, TEXT("attempts")), Key));
		return true;
	}
	FRow& Row = Ensure(Table(C, TEXT("outcomes")), C.Issuer);
	auto List = Arr(Row, TEXT("last"));
	for (auto& Entry : List)
	{
		if (!Str(*AsRow(Entry), TEXT("attempt")).Equals(Attempt, ESearchCase::CaseSensitive)) continue;
		const auto Use = Clone(*AsRow(Entry));
		Mark(*Use);
		Entry = MakeShared<FJsonValueObject>(Use);
		Row.SetArrayField(TEXT("last"), List);
		return true;
	}
	return false;
}

static bool ValidGroup(const FRow& A)
{
	const FRow* Roles = Obj(A, TEXT("roles"));
	const auto& Order = Arr(A, TEXT("order"));
	const FString Restore = Str(A, TEXT("on_open"), TEXT("keep"));
	if ((A.HasField(TEXT("roles")) && (!Roles || Roles->Values.IsEmpty())) || (A.HasField(TEXT("order")) && Order.IsEmpty()) ||
		(Roles && !Order.IsEmpty()) || ((Roles || !Order.IsEmpty()) && (Bool(A, TEXT("performers")) || A.HasField(TEXT("part")))) || (Bool(A, TEXT("performers")) && A.HasField(TEXT("part"))) || (Restore != TEXT("keep") && Restore != TEXT("reset")) ||
		!OptionalFields(A, EJson::Boolean, {TEXT("performers")}) || !OptionalFields(A, EJson::Array, {TEXT("actions")}) || !OptionalIds(A, {TEXT("role"), TEXT("part")})) return false;
	for (const auto& Step : Order) if (!Step || Step->Type != EJson::String || !Id(Step->AsString())) return false;
	if (Roles) for (const auto& Pair : Roles->Values) if (!Id(FString(*Pair.Key)) || !Id(Str(*Roles, FString(*Pair.Key)))) return false;
	return true;
}

static bool Contribute(FContext& C, const FRow& A)
{
	const FString Group = Str(A, TEXT("group")), Endpoint = Str(A, TEXT("endpoint")), Attempt = Str(A, TEXT("attempt")), Role = Str(A, TEXT("role"));
	if (!ValidGroup(A)) return C.Fail(TEXT("invalid_group"));
	const FRow* Roles = Obj(A, TEXT("roles"));
	const auto& Order = Arr(A, TEXT("order"));
	const int32 Slots = Roles ? Roles->Values.Num() : Order.Num();
	const int64 Required = Positive(A, TEXT("required"), Slots ? Slots : 2, 64), Window = Positive(A, TEXT("window"));
	FString Key;
	const FHeld T = Roles ? AttemptOf(*C.Root, C.Issuer, Attempt, &Key) : OutcomeOf(*C.Root, C.Issuer, Attempt);
	if (!Id(Group) || !Required || (Slots && Required != Slots) || !Window || !T || (Roles ? !Occupied(C, *T) : Str(*T, TEXT("status")) != TEXT("committed")) ||
		Int(*T, TEXT("finished"), -1) != C.Now || Str(*T, TEXT("object")) != Endpoint || Listed(*T, TEXT("groups"), Group)) return C.Fail(TEXT("invalid_contribution"));
	if (Roles && (!Id(Role) || Str(*Roles, Role) != Endpoint)) return C.Fail(TEXT("wrong_endpoint"));
	// Two winches of one machine are two parts of the same object.
	const FString Part = Str(A, TEXT("part"));
	// A mistake in the reward is found with the first contribution and not with the one that completes the group.
	if (!CheckWork(C, A, TEXT("actions"))) return false;
	const FString Helper = Str(*T, TEXT("performer")), Worker = Helper.IsEmpty() ? C.Issuer : Helper;
	const FHeld Known = Hold(Family(*C.Root, TEXT("groups")), Group);
	const int64 Cycle = Known ? Int(*Known, TEXT("cycle"), 1) : 1;
	// A new rule may follow as soon as nothing waits under the old one.
	const bool bNew = !Known || !SameRule(*Known, A, Required);
	if (Cycle != Int(A, TEXT("cycle"), Cycle) || (bNew && Known && !Counting(C, *Known).IsEmpty())) return C.Fail(TEXT("stale_cycle"));
	if (!Spend(C, Attempt, Roles != nullptr, Group)) return C.Fail(TEXT("invalid_contribution"));
	FRow& G = Ensure(Table(C, TEXT("groups")), Group);
	if (bNew) for (const TCHAR* Field : {TEXT("members"), TEXT("tail")}) G.RemoveField(Field);
	G.SetStringField(TEXT("pattern"), PatternOf(A));
	G.SetNumberField(TEXT("cycle"), Cycle);
	G.SetNumberField(TEXT("required"), Required);
	G.SetNumberField(TEXT("window"), Window);
	G.SetBoolField(TEXT("performers"), Bool(A, TEXT("performers")));
	if (!Part.IsEmpty()) G.SetBoolField(TEXT("parts"), true);
	else G.RemoveField(TEXT("parts"));
	G.SetStringField(TEXT("on_open"), Str(A, TEXT("on_open"), TEXT("keep")));
	G.SetNumberField(TEXT("used_at"), C.Now);
	bool bComplete = false;
	if (Roles)
	{
		FRow& Held = Ensure(G, TEXT("members"));
		for (const FString& Name : SortedKeys(*Roles))
		{
			const FString Other = Str(Held, Name);
			if (!InRole(C, G, Other)) Held.RemoveField(Name);
			else if (Name != Role && Str(*ClaimAt(*C.Root, Other), TEXT("holder")) == C.Issuer) return C.Fail(TEXT("duplicate_holder"));
		}
		Held.SetStringField(Role, Key);
		bComplete = Held.Values.Num() == Slots;
	}
	else if (!Order.IsEmpty())
	{
		// The longest tail that may still become the whole order.
		TArray<FValue> Tail;
		for (const auto& Entry : Arr(G, TEXT("tail"))) if (C.Now - Int(*AsRow(Entry), TEXT("at")) <= Window) Tail.Add(Entry);
		if (Tail.Num() >= Slots) Tail.RemoveAt(0);
		auto Latest = MakeShared<FRow>();
		Latest->SetStringField(TEXT("id"), Endpoint);
		Latest->SetNumberField(TEXT("at"), C.Now);
		Tail.Add(MakeShared<FJsonValueObject>(Latest));
		G.SetArrayField(TEXT("tail"), Tail);
		bComplete = Tail.Num() == Slots;
		for (int32 I = 0; bComplete && I < Slots; ++I) bComplete = Str(*AsRow(Tail[I]), TEXT("id")) == Order[I]->AsString();
	}
	else
	{
		FRow& Members = Ensure(G, TEXT("members"));
		for (const FString& Name : SortedKeys(Members)) if (C.Now - Int(Members, Name) > Window) Members.RemoveField(Name);
		Members.SetNumberField(Bool(A, TEXT("performers")) ? Worker : Part.IsEmpty() ? Endpoint : Part, C.Now);
		bComplete = Members.Values.Num() >= Required;
	}
	const TArray<FString> Winners = Counting(C, G);
	if (bComplete)
	{
		G.SetNumberField(TEXT("cycle"), Cycle + 1);
		for (const TCHAR* Field : {TEXT("members"), TEXT("tail")}) G.RemoveField(Field);
		if (!Steps(C, A, TEXT("actions"))) return false;
		auto Event = MakeShared<FRow>();
		for (const TCHAR* Field : {TEXT("group"), TEXT("endpoint"), TEXT("attempt")}) Event->SetStringField(Field, Str(A, Field));
		if (Roles) Event->SetStringField(TEXT("role"), Role);
		Event->SetNumberField(TEXT("cycle"), Cycle);
		Event->SetNumberField(TEXT("count"), Winners.Num());
		TArray<FValue> Names;
		for (const FString& Name : Winners) Names.Add(MakeShared<FJsonValueString>(Name));
		Event->SetArrayField(TEXT("members"), Names);
		C.EmitOwned(TEXT("interaction_group_completed"), Event);
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetBoolField(TEXT("complete"), bComplete);
	C.Output->SetNumberField(TEXT("cycle"), Cycle + int64(bComplete));
	C.Output->SetNumberField(TEXT("count"), Winners.Num());
	C.Output->SetNumberField(TEXT("required"), Required);
	return C.Error.IsEmpty();
}

/** Progress of a group. The names behind the number belong to the host. */
static bool GroupState(FContext& C, const FRow& A)
{
	const FHeld G = Hold(Family(*C.Root, TEXT("groups")), Str(A, TEXT("group")));
	const TArray<FString> Names = G ? Counting(C, *G) : TArray<FString>();
	C.Output->SetNumberField(TEXT("count"), Names.Num());
	C.Output->SetNumberField(TEXT("cycle"), G ? Int(*G, TEXT("cycle"), 1) : 1);
	if (G) for (const TCHAR* Field : {TEXT("required"), TEXT("window")}) C.Output->SetField(Field, G->TryGetField(Field));
	if (!Trusted(C)) return true;
	TArray<FValue> Members;
	for (const FString& Name : Names) Members.Add(MakeShared<FJsonValueString>(Name));
	C.Output->SetArrayField(TEXT("members"), Members);
	return true;
}

/** Forget unfinished contributions. The cycle advances, so a contribution on its way cannot join the next one. */
static bool ResetGroup(FContext& C, const FRow& A)
{
	const FString Group = Str(A, TEXT("group"));
	const FHeld Known = Hold(Family(*C.Root, TEXT("groups")), Group);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Known) return C.Fail(TEXT("missing_group"));
	const int64 Cycle = Int(*Known, TEXT("cycle"), 1);
	if (!OptionalFields(A, EJson::Boolean, {TEXT("close")}) || (A.HasField(TEXT("cycle")) && Int(A, TEXT("cycle")) != Cycle)) return C.Fail(TEXT("stale_cycle"));
	if (Bool(A, TEXT("close"))) Table(C, TEXT("groups")).RemoveField(Group);
	else
	{
		FRow& G = Ensure(Table(C, TEXT("groups")), Group);
		for (const TCHAR* Field : {TEXT("members"), TEXT("tail")}) G.RemoveField(Field);
		G.SetNumberField(TEXT("cycle"), Cycle + 1);
		G.SetNumberField(TEXT("used_at"), C.Now);
	}
	C.Output->SetNumberField(TEXT("cycle"), Bool(A, TEXT("close")) ? 1 : Cycle + 1);
	return true;
}

void RegisterGroups()
{
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_contribute"), &Contribute, TEXT("group:id cycle:int? window:count attempt:id endpoint:id required:count? performers:bool? part:id? order:array? roles:object? role:id? on_open:keep|reset? actions:steps? > complete:bool cycle:int count:int required:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_group"), &GroupState, TEXT("live group:id > count:int cycle:int required:int? window:int? members:array?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_group_reset"), &ResetGroup, TEXT("host group:id cycle:int? close:bool? > cycle:int"));
}
}
