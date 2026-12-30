// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionInternal.h"

// Everything that only reads. A view shows one player what that player may see. The host has questions of its
// own for places, limits, reasons and what it needs after a restart.
namespace ESG::Interactions
{
static bool Seen(FContext& C, const FObject& O) { return (O && Visible(*O, C.Issuer)) || C.Fail(TEXT("unknown_object")); }

/** Public state of an object: its values that the author opened, and the last cue while it still belongs to this place. */
static void PublicState(const FContext& C, const FObject& O, FRow& Out)
{
	Out.SetStringField(TEXT("object"), O.Key);
	Out.SetStringField(TEXT("kind"), Str(*O.Shape, TEXT("kind"), TEXT("logical")));
	for (const TCHAR* Field : {TEXT("state"), TEXT("cycle"), TEXT("revision"), TEXT("binding"), TEXT("generation"), TEXT("unbound"), TEXT("retiring")})
		if (O->HasField(Field)) Out.SetField(Field, O->TryGetField(Field));
	// The name of a definition may tell what the player should find out, such as mimic_chest.
	if (Trusted(C) && O->HasField(TEXT("definition"))) Out.SetField(TEXT("definition"), O->TryGetField(TEXT("definition")));
	// The host measures it, and a screen can hide a prompt that is too far away.
	if (O.Shape->HasField(TEXT("reach"))) Out.SetField(TEXT("reach"), O.Shape->TryGetField(TEXT("reach")));
	for (const auto& Field : Arr(*O.Shape, TEXT("public")))
		if (const FValue V = ValueOf(O, Field->AsString())) Ensure(Out, TEXT("values")).SetField(Field->AsString(), V);
	const FRow* Part = Binding(*O, Str(*O, TEXT("cue_part")));
	if (Bool(*O, TEXT("unbound")) || Bool(*O, TEXT("retiring")) || !Supported(*C.Root, *O) || Int(*O, TEXT("cue_binding")) != Int(*O, TEXT("binding")) ||
		(O.Shape->HasField(TEXT("parts")) && (!Part || Int(*Part, TEXT("part_binding")) != Int(*O, TEXT("cue_part_binding")))) || Str(*O, TEXT("cue_support")) != SupportStamp(*C.Root, *O)) return;
	for (const TCHAR* Field : {TEXT("cue"), TEXT("cue_sequence")}) if (O->HasField(Field)) Out.SetField(Field, O->TryGetField(Field));
}

static bool Read(FContext& C, const FRow& A)
{
	const FObject O = Find(*C.Root, Str(A, TEXT("object")));
	if (!Seen(C, O)) return false;
	PublicState(C, O, *C.Output);
	return true;
}

static bool Outcome(FContext& C, const FRow& A)
{
	const FString Attempt = Str(A, TEXT("attempt"));
	const FHeld Open = AttemptOf(*C.Root, C.Issuer, Attempt), T = Open ? Open : OutcomeOf(*C.Root, C.Issuer, Attempt);
	if (!T || !Disclosed(*C.Root, *T, C.Issuer)) return C.Fail(TEXT("unknown_attempt"));
	Copy(*T, *C.Output);
	return true;
}

static bool Offers(FContext& C, const FRow& A)
{
	const FObject O = Find(*C.Root, Str(A, TEXT("object")));
	FChoices Choices;
	if (!Choose(C, O, A, Choices)) return false;
	Present(C, O, A, Choices, *C.Output);
	return true;
}

/** Offers for many viewers in one question, each with the evidence that the host has about this viewer. */
static bool Focus(FContext& C, const FRow& A)
{
	const auto& Viewers = Arr(A, TEXT("viewers"));
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (Viewers.IsEmpty() || Viewers.Num() > 256) return C.Fail(TEXT("invalid_focus"));
	TArray<FValue> Out;
	for (const auto& Entry : Viewers)
	{
		const FRow* V = AsRow(Entry);
		if (!V || !Id(Str(*V, TEXT("viewer")))) return C.Fail(TEXT("invalid_focus"));
		TGuardValue<FString> Viewer(C.Issuer, Str(*V, TEXT("viewer")));
		FString Refusal;
		TSharedPtr<FRow> Answer;
		C.Attempt([&]
		{
			C.Output = MakeShared<FRow>();
			if (!Offers(C, *V)) return false;
			Answer = C.Output;
			return true;
		}, Refusal);
		if (Answer) Out.Add(MakeShared<FJsonValueObject>(Answer));
		else Out.Add(MakeShared<FJsonValueNull>());
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetArrayField(TEXT("offers"), Out);
	return true;
}

/** What a player's client may draw for one object. Nothing here can be pressed without the host. */
static bool View(FContext& C, const FRow& A)
{
	const FObject O = Find(*C.Root, Str(A, TEXT("object")));
	if (!Seen(C, O)) return false;
	PublicState(C, O, *C.Output);
	FRow Look;
	for (const TCHAR* Field : {TEXT("part"), TEXT("slot")}) if (A.HasField(Field)) Look.SetField(Field, A.TryGetField(Field));
	const auto Answer = C.Output;
	FString Refusal;
	FChoices Choices;
	if (C.Attempt([&] { return Choose(C, O, Look, Choices, true); }, Refusal)) Present(C, O, Look, Choices, *Answer, true);
	else Answer->SetBoolField(TEXT("closed"), true);
	C.Output = Answer;
	return true;
}

static TSharedRef<FRow> Shown(const FRow& T)
{
	auto Row = MakeShared<FRow>();
	Copy(T, *Row);
	Row->RemoveField(TEXT("attempt"));
	return Row;
}

/** Everything that a player has open, the last answers and refunds that still wait, by attempt. */
static bool Mine(FContext& C, const FRow& A)
{
	const FString Me = C.Issuer;
	auto Uses = MakeShared<FRow>(), Last = MakeShared<FRow>(), Owed = MakeShared<FRow>();
	if (const FRow* Rows = Family(*C.Root, TEXT("attempts")))
		for (const auto& Pair : Rows->Values)
		{
			const FRow& T = *AsRow(Pair.Value);
			if (Str(T, TEXT("holder")) != Me || !Live(T) || !Disclosed(*C.Root, T, Me)) continue;
			const auto Row = Shown(T);
			if (Str(T, TEXT("status")) == TEXT("waiting")) Row->SetNumberField(TEXT("ahead"), AheadOf(*C.Root, T));
			Uses->SetObjectField(Str(T, TEXT("attempt")), Row);
		}
	if (const FRow* Rows = Family(*C.Root, TEXT("outcomes")))
		if (const FRow* Mine_ = Obj(*Rows, Me))
			for (const auto& Entry : Arr(*Mine_, TEXT("last")))
				if (const FRow& T = *AsRow(Entry); Disclosed(*C.Root, T, Me)) Last->SetObjectField(Str(T, TEXT("attempt")), Shown(T));
	if (const FRow* Rows = Family(*C.Root, TEXT("owed")))
		for (const auto& Pair : Rows->Values)
			if (const FRow& T = *AsRow(Pair.Value); Str(T, TEXT("holder")) == Me)
			{
				auto Row = MakeShared<FRow>();
				for (const TCHAR* Field : {TEXT("attempt"), TEXT("object"), TEXT("verb"), TEXT("reason")}) Row->SetStringField(Field, Str(T, Field));
				Owed->SetObjectField(Pair.Key, Row);
			}
	C.Output->SetObjectField(TEXT("uses"), Uses);
	C.Output->SetObjectField(TEXT("last"), Last);
	C.Output->SetObjectField(TEXT("owed"), Owed);
	return true;
}

/** Free and occupied places of an object or a shared resource. */
static bool Occupancy(FContext& C, const FRow& A)
{
	const FString Name = Str(A, TEXT("object"));
	const FObject O = Find(*C.Root, Name);
	if (O && !Trusted(C) && !Visible(*O, C.Issuer)) return C.Fail(TEXT("unknown_object"));
	const FPlace P = PlaceOf(*C.Root, Name);
	if (!P) return C.Fail(TEXT("unknown_object"));
	const FOccupancy Now(C, C.Issuer);
	const int64 Used = Now.Used.FindRef(Name);
	C.Output->SetNumberField(TEXT("value"), FMath::Max<int64>(0, P.Capacity - Used));
	C.Output->SetNumberField(TEXT("capacity"), P.Capacity);
	C.Output->SetNumberField(TEXT("used"), Used);
	C.Output->SetNumberField(TEXT("own"), Now.Own.FindRef(Name));
	C.Output->SetNumberField(TEXT("waiting"), Now.Line.FindRef(Name));
	return true;
}

/** How often a player may still use a verb, and when a wait ends. */
static bool Usage(FContext& C, const FRow& A)
{
	const FString Holder = Str(A, TEXT("holder"), C.Issuer);
	const FObject O = Find(*C.Root, Str(A, TEXT("object")));
	if (!OptionalIds(A, {TEXT("holder"), TEXT("party"), TEXT("performer")})) return C.Fail(TEXT("invalid_usage"));
	// Nobody knows here who belongs to a party, so only the host may ask about one.
	if (!Trusted(C) && (Holder != C.Issuer || A.HasField(TEXT("party")) || A.HasField(TEXT("performer")))) return C.Fail(TEXT("private"));
	if (!O || (!Trusted(C) && !Visible(*O, C.Issuer))) return C.Fail(TEXT("unknown_object"));
	const FString Verb = Str(A, TEXT("verb"));
	const FHeld V = VerbOf(O, Verb);
	if (!V) return C.Fail(TEXT("unknown_verb"));
	FRow Use;
	Use.SetStringField(TEXT("holder"), Holder);
	for (const TCHAR* Field : {TEXT("party"), TEXT("performer")}) if (A.HasField(Field)) Use.SetStringField(Field, Str(A, Field));
	const auto Limits = LimitsOf(C, O, Verb, *V, Use);
	int64 ReadyAt = -1, Left = MAX_int64;
	const FString Reason = Exhausted(C, Limits, ReadyAt);
	auto Rows = MakeShared<FRow>();
	for (const FLimit& L : Limits)
	{
		auto Row = MakeShared<FRow>();
		Row->SetNumberField(TEXT("used"), L.Used);
		if (L.Count != MAX_int64) { Row->SetNumberField(TEXT("count"), L.Count); Left = FMath::Min(Left, FMath::Max<int64>(0, L.Count - L.Used)); }
		if (L.Until < LastTick) Row->SetNumberField(TEXT("until"), L.Until);
		if (!L.Calendar.IsEmpty()) Row->SetStringField(TEXT("calendar"), L.Calendar);
		if (L.Next > C.Now) Row->SetNumberField(TEXT("next"), L.Next);
		// Two limits may share a name when they count for different subjects.
		Rows->SetObjectField(Rows->HasField(L.Name) ? L.Key : L.Name, Row);
	}
	if (Left != MAX_int64) C.Output->SetNumberField(TEXT("value"), Left);
	C.Output->SetBoolField(TEXT("ready"), Reason.IsEmpty());
	if (!Reason.IsEmpty()) C.Output->SetStringField(TEXT("reason"), Reason);
	if (ReadyAt > C.Now) C.Output->SetNumberField(TEXT("ready_at"), ReadyAt);
	C.Output->SetObjectField(TEXT("limits"), Rows);
	return true;
}

/** Why a verb can or cannot be used now. A guest learns the public reason, the host every single check. */
static bool Explain(FContext& C, const FRow& A)
{
	const FObject O = Find(*C.Root, Str(A, TEXT("object")));
	const FString Name = Str(A, TEXT("verb"));
	const bool bHost = Trusted(C);
	if (!O || (!bHost && !Visible(*O, C.Issuer))) return C.Fail(TEXT("unknown_object"));
	const FHeld V = VerbOf(O, Name);
	if (!V || (!bHost && !Allowed(C, O, *V, A))) return C.Fail(TEXT("unknown_verb"));
	const FString Role = RoleOf(*O, A, C.Issuer), State = Str(*O, TEXT("state"));
	const FOccupancy Now(C, C.Issuer);
	const FString* Own = Now.Mine.Find(O.Key + TEXT("/") + Name);
	const FHeld Open = Own ? ClaimAt(*C.Root, *Own) : FHeld();
	const ETruth Truth = Open ? Still(C, O, *V, *Open) : Ask(C, O, *V, A);
	FRow Costs;
	int64 ReadyAt = -1, Ahead = 0;
	const FString Limit = Exhausted(C, LimitsOf(C, O, Name, *V, A), ReadyAt);
	FString Room = PriceOf(*C.Root, O, *V, Now, Costs);
	for (const auto& Cost : Costs.Values) Ahead = FMath::Max(Ahead, Now.Line.FindRef(FString(*Cost.Key)));
	if (Room.IsEmpty() && (Ahead || !Now.Fits(*C.Root, Costs))) Room = TEXT("resource_busy");
	auto Checks = MakeShared<FRow>();
	auto Note = [&Checks](const TCHAR* Check, bool bPass, const FString& Why = {}) { Checks->SetStringField(Check, bPass ? TEXT("yes") : Why.IsEmpty() ? TEXT("no") : *Why); return bPass; };
	bool bAll = Note(TEXT("visible"), Visible(*O, C.Issuer));
	bAll &= Note(TEXT("bound"), !Bool(*O, TEXT("unbound")) && !Bool(*O, TEXT("retiring")) && (!O.Shape->HasField(TEXT("parts")) || !A.HasField(TEXT("provider")) || Evidence(O, A, C.Issuer)));
	bAll &= Note(TEXT("support"), Supported(*C.Root, *O));
	bAll &= Note(TEXT("state"), V->HasField(TEXT("states")) ? Listed(*V, TEXT("states"), State) : Str(*V, TEXT("state")) == State, State);
	bAll &= Note(TEXT("stock"), Stocked(O, *V));
	bAll &= Note(TEXT("role"), (Str(*V, TEXT("role")).IsEmpty() || Str(*V, TEXT("role")) == Role) && (!V->HasField(TEXT("roles")) || Listed(*V, TEXT("roles"), Role)), Role.IsEmpty() ? TEXT("none") : Role);
	bAll &= Note(TEXT("place"), Allowed(C, O, *V, A) || !bAll);
	bAll &= Note(TEXT("enabled"), !Bool(*V, TEXT("disabled")) && !Bool(*V, TEXT("hidden")));
	bAll &= Note(TEXT("condition"), Truth == ETruth::Yes, Truth == ETruth::Unknown ? TEXT("unknown") : TEXT("no"));
	bAll &= Note(TEXT("limits"), Limit.IsEmpty(), Limit);
	bAll &= Note(TEXT("places"), Room.IsEmpty(), Room);
	// One key has one tap and one hold. Another verb may stand in front of this one.
	FString Front, Refusal;
	FChoices Choices;
	if (bAll && C.Attempt([&] { return Choose(C, O, A, Choices, true); }, Refusal)) Front = Int(*V, TEXT("hold")) ? Choices.Hold.Verb : Choices.Tap.Verb;
	bAll &= Note(TEXT("offered"), Front.IsEmpty() || Front == Name, Front);
	C.Output = MakeShared<FRow>();
	const bool bClosed = Bool(*V, TEXT("disabled")) || Truth != ETruth::Yes;
	C.Output->SetStringField(TEXT("verb"), Name);
	C.Output->SetStringField(TEXT("answer"), bAll ? TEXT("yes") : Truth == ETruth::Unknown ? TEXT("unknown") : TEXT("no"));
	if (!bAll) C.Output->SetStringField(TEXT("reason"), bClosed ? Str(*V, TEXT("reason"), TEXT("unavailable")) : !Limit.IsEmpty() ? Limit : !Room.IsEmpty() ? Room : Front.IsEmpty() || Front == Name ? TEXT("unavailable") : TEXT("another_first"));
	if (ReadyAt > C.Now) C.Output->SetNumberField(TEXT("ready_at"), ReadyAt);
	if (bHost) C.Output->SetObjectField(TEXT("checks"), Checks);
	return true;
}

/** Everything about an object, also about one that is gone, or about what a player has open. For the host. */
static bool Inspect(FContext& C, const FRow& A)
{
	if (!Trusted(C)) return C.Fail(TEXT("private"));
	const FString Holder = Str(A, TEXT("holder")), Name = Str(A, TEXT("object"));
	if (!OptionalIds(A, {TEXT("holder"), TEXT("object")}) || (Holder.IsEmpty() && Name.IsEmpty())) return C.Fail(TEXT("invalid_inspection"));
	if (!Name.IsEmpty())
	{
		const FObject O = Find(*C.Root, Name, true);
		if (!O.Row) return C.Fail(TEXT("unknown_object"));
		for (const TCHAR* Field : {TEXT("object"), TEXT("definition"), TEXT("definition_revision"), TEXT("owner"), TEXT("state"), TEXT("generation"), TEXT("binding"), TEXT("revision"), TEXT("cycle"), TEXT("access_revision"),
			TEXT("support"), TEXT("support_generation"), TEXT("support_revision"), TEXT("surface"), TEXT("point"), TEXT("pose"), TEXT("footing"), TEXT("unsupported"), TEXT("stranded"), TEXT("unbound"), TEXT("retiring"), TEXT("removed"), TEXT("closed_at"),
			TEXT("children"), TEXT("bindings"), TEXT("assignments"), TEXT("audience")})
			if (O->HasField(Field)) C.Output->SetField(Field, O->TryGetField(Field));
		if (!Bool(*O, TEXT("removed")))
		{
			const FPlace P = PlaceOf(*C.Root, Name);
			const FOccupancy Now(C, C.Issuer);
			C.Output->SetNumberField(TEXT("capacity"), P.Capacity);
			C.Output->SetNumberField(TEXT("used"), Now.Used.FindRef(Name));
			C.Output->SetBoolField(TEXT("supported"), O && Supported(*C.Root, *O));
			C.Output->SetBoolField(TEXT("known"), O && Known(O));
			if (O)
				if (const FRow* Types = Obj(*O.Shape, TEXT("types")))
					for (const auto& Pair : Types->Values) if (const FValue V = ValueOf(O, FString(*Pair.Key))) Ensure(*C.Output, TEXT("values")).SetField(FString(*Pair.Key), V);
		}
		if (const FRow* Timers = Family(*C.Root, TEXT("timers")))
			if (const FRow* T = Obj(*Timers, Name)) C.Output->SetObjectField(TEXT("timer"), Clone(*T));
	}
	auto Uses = MakeShared<FRow>();
	if (const FRow* Rows = Family(*C.Root, TEXT("attempts")))
		for (const auto& Pair : Rows->Values)
		{
			const FRow& T = *AsRow(Pair.Value);
			if (!Live(T) || (!Holder.IsEmpty() && Str(T, TEXT("holder")) != Holder) || (!Name.IsEmpty() && Str(T, TEXT("object")) != Name)) continue;
			auto Row = MakeShared<FRow>();
			Copy(T, *Row);
			for (const TCHAR* Field : {TEXT("holder"), TEXT("performer"), TEXT("party"), TEXT("costs"), TEXT("rank")}) if (T.HasField(Field)) Row->SetField(Field, T.TryGetField(Field));
			Uses->SetObjectField(Pair.Key, Row);
		}
	C.Output->SetObjectField(TEXT("uses"), Uses);
	auto Owed = MakeShared<FRow>();
	if (const FRow* Rows = Family(*C.Root, TEXT("owed")))
		for (const auto& Pair : Rows->Values)
			if (const FRow& T = *AsRow(Pair.Value); (Holder.IsEmpty() || Str(T, TEXT("holder")) == Holder) && (Name.IsEmpty() || Str(T, TEXT("object")) == Name)) Owed->SetObjectField(Pair.Key, Clone(T));
	C.Output->SetObjectField(TEXT("owed"), Owed);
	return true;
}

void RegisterViews()
{
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_read"), &Read, TEXT("ask object:id > object:id kind:id state:id cycle:int revision:int binding:int generation:int definition:id? unbound:bool? retiring:bool? reach:number? values:object? cue:id? cue_sequence:int?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_outcome"), &Outcome, TEXT("ask attempt:id > attempt:id object:id verb:id status:id result:id? fence:int? expiry:int? finished:int? won:bool?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_offers"), &Offers, TEXT("live object:id generation:int? binding:int? revision:int? role:id? part:id? slot:id? provider:id? part_binding:int? performer:id? assignment:id? party:id? verified:bool? reachable:bool? sight:bool? route:bool? > tap:object? hold:object? generation:int binding:int revision:int cycle:int ask_at:int partial:bool?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_focus"), &Focus, TEXT("host viewers:array > offers:array"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_view"), &View, TEXT("view live object:id part:id? slot:id? > object:id kind:id state:id cycle:int revision:int binding:int generation:int definition:id? unbound:bool? retiring:bool? reach:number? values:object? cue:id? cue_sequence:int? tap:object? hold:object? closed:bool? partial:bool?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_uses_view"), &Mine, TEXT("view > uses:object last:object owed:object"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_occupancy"), &Occupancy, TEXT("live object:id > value:int capacity:int used:int own:int waiting:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_usage"), &Usage, TEXT("live object:id verb:id holder:id? party:id? performer:id? > value:int? ready:bool reason:id? ready_at:int? limits:object"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_explain"), &Explain, TEXT("live object:id verb:id role:id? part:id? slot:id? provider:id? part_binding:int? performer:id? assignment:id? party:id? verified:bool? reachable:bool? sight:bool? route:bool? > verb:id answer:yes|no|unknown reason:id? ready_at:int? checks:object?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_inspect"), &Inspect, TEXT("host live object:id? holder:id? > uses:object owed:object"));
}
}
