// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionInternal.h"
#include "ESGOpening.h"

// One use of an object from the key press to its result: holds, sessions, handoffs and places in line.
// An attempt lives only while it is open. Its last answer stays with the player for a while.
namespace ESG::Interactions
{
static constexpr int32 KeptOutcomes = 16;
static constexpr int32 NewestOutcomes = 4;
static constexpr int64 FreshFor = 60000;
/** What one plan closes when a change ends the uses of a crowd: claims, steps of their refunds and events. */
static constexpr int32 ReleasePage = 32;
static constexpr int32 ReleaseSteps = 96;
static constexpr int32 ReleaseEvents = 128;

static FString RowKey(const FString& Holder, const FString& Attempt) { return Holder + TEXT("/") + Attempt; }

bool Live(const FRow& T)
{
	const FString Status = Str(T, TEXT("status"));
	return Claims(T) || Status == TEXT("waiting") || Status == TEXT("pressed");
}
int64 Deadline(const FRow& T) { return T.HasField(TEXT("void")) ? 0 : Int(T, TEXT("resume_by"), Int(T, TEXT("expiry"))); }

/** An attempt of the first release. Its pressed key had a row of its own, and it named its support in another way. */
static TSharedRef<FRow> Translated(const FRow& Root, const FString& Attempt, const FRow& T)
{
	auto Row = Clone(T);
	if (const FObject O = Find(Root, Str(T, TEXT("object")))) Row->SetStringField(TEXT("support"), SupportStamp(Root, *O));
	for (const TCHAR* K : {TEXT("earlier"), TEXT("later"), TEXT("ancestors"), TEXT("assignment_version")}) Row->RemoveField(K);
	const FRow* Presses = Family(Root, TEXT("activations"));
	const FRow* Press = Presses ? Obj(*Presses, Attempt) : nullptr;
	if (!Press || Bool(*Press, TEXT("closed"))) return Row;
	Row->SetBoolField(TEXT("key"), true);
	if (const FString Tap = Str(*Press, TEXT("tap")); !Tap.IsEmpty()) Row->SetStringField(TEXT("tap"), Tap);
	return Row;
}

FHeld ClaimAt(const FRow& Root, const FString& Key)
{
	const FHeld T = Hold(Family(Root, TEXT("attempts")), Key);
	return !T || Key.Contains(TEXT("/")) ? T : FHeld(Translated(Root, Key, *T));
}

FHeld AttemptOf(const FRow& Root, const FString& Holder, const FString& Attempt, FString* Key)
{
	// The first release named the row by the attempt alone.
	for (const FString& Name : {RowKey(Holder, Attempt), Attempt})
		if (const FHeld T = ClaimAt(Root, Name); T && Str(*T, TEXT("holder")) == Holder && Live(*T))
		{
			if (Key) *Key = Name;
			return T;
		}
	return {};
}

FHeld OutcomeOf(const FRow& Root, const FString& Holder, const FString& Attempt)
{
	const FRow* Rows = Family(Root, TEXT("outcomes"));
	const FRow* Row = Rows ? Obj(*Rows, Holder) : nullptr;
	if (Row)
		for (const auto& Entry : Arr(*Row, TEXT("last")))
			if (Str(*AsRow(Entry), TEXT("attempt")).Equals(Attempt, ESearchCase::CaseSensitive)) return FHeld(Entry->AsObject());
	// Saves of the first release keep finished uses among the attempts.
	const FHeld Old = Hold(Family(Root, TEXT("attempts")), Attempt);
	return Old && Str(*Old, TEXT("holder")) == Holder && !Live(*Old) ? Old : FHeld();
}

/** The own attempt. For a host that settles the work of others, the one with this name and fence. */
static FHeld Locate(const FContext& C, const FRow& A, FString& Key)
{
	const FString Attempt = Str(A, TEXT("attempt"));
	if (const FHeld Own = AttemptOf(*C.Root, C.Issuer, Attempt, &Key)) return Own;
	FHeld Named;
	if (const FRow* Rows = Family(*C.Root, TEXT("attempts")))
		for (const FString& Name : SortedKeys(*Rows))
			if (const FHeld T = Hold(Rows, Name); Str(*T, TEXT("attempt")) == Attempt && Live(*T))
			{
				const bool bExact = Int(*T, TEXT("fence")) == Int(A, TEXT("fence"));
				if (bExact || !Named) { Named = T; Key = Name; }
				if (bExact) break;
			}
	return Named;
}

/** Why a command found no open attempt of its sender. */
static bool Gone(FContext& C, const FRow& A)
{
	FString Key;
	return C.Fail(OutcomeOf(*C.Root, C.Issuer, Str(A, TEXT("attempt"))) || Locate(C, A, Key) ? TEXT("stale_claim") : TEXT("unknown_attempt"));
}

void Copy(const FRow& T, FRow& Out)
{
	for (const TCHAR* K : {TEXT("attempt"), TEXT("object"), TEXT("verb"), TEXT("generation"), TEXT("revision"), TEXT("binding"), TEXT("cycle"), TEXT("status"), TEXT("result"),
		TEXT("start"), TEXT("ready"), TEXT("expiry"), TEXT("fence"), TEXT("sequence"), TEXT("finished"), TEXT("resume_by"), TEXT("destination"), TEXT("admission"), TEXT("won"), TEXT("refused")})
		if (T.HasField(K)) Out.SetField(K, T.TryGetField(K));
}
static void Show(FContext& C, const FRow& T)
{
	C.Output = MakeShared<FRow>();
	Copy(T, *C.Output);
}
static TSharedRef<FRow> Report(const FObject& O, const FRow& T)
{
	auto Event = MakeShared<FRow>();
	Copy(T, *Event);
	Event->SetStringField(TEXT("holder"), Str(T, TEXT("holder")));
	const FString Helper = Str(T, TEXT("performer"));
	Event->SetStringField(TEXT("performer"), Helper.IsEmpty() ? Str(T, TEXT("holder")) : Helper);
	if (O && O->HasField(TEXT("definition"))) Event->SetStringField(TEXT("definition"), Str(*O, TEXT("definition")));
	for (const TCHAR* K : {TEXT("party"), TEXT("role"), TEXT("part")}) if (!Str(T, K).IsEmpty()) Event->SetStringField(K, Str(T, K));
	return Event;
}

static int64 NextFence(FContext& C)
{
	const FRow* Old = Family(*C.Root, TEXT("bank"));
	FRow& State = C.State(TEXT("interactions"));
	const int64 Fence = FMath::Max(Int(State, TEXT("fence")), Old ? Int(*Old, TEXT("sequence")) : 0) + 1;
	if (Fence > LastTick) { C.Fail(TEXT("fence_limit")); return 0; }
	State.SetNumberField(TEXT("fence"), Fence);
	return Fence;
}

// --- The end of an attempt

static void Remember(FContext& C, const FRow& T)
{
	auto Entry = MakeShared<FRow>();
	for (const TCHAR* K : {TEXT("attempt"), TEXT("object"), TEXT("verb"), TEXT("generation"), TEXT("revision"), TEXT("cycle"), TEXT("status"), TEXT("result"), TEXT("fence"), TEXT("finished"),
		TEXT("destination"), TEXT("admission"), TEXT("won"), TEXT("refused"), TEXT("grant"), TEXT("performer")})
		if (T.HasField(K)) Entry->SetField(K, T.TryGetField(K));
	const FString Holder = Str(T, TEXT("holder")), Attempt = Str(T, TEXT("attempt"));
	const FRow* Rows = Family(*C.Root, TEXT("outcomes"));
	const FRow* Known = Rows ? Obj(*Rows, Holder) : nullptr;
	auto List = Known ? Arr(*Known, TEXT("last")) : TArray<FValue>();
	List.RemoveAll([&](const FValue& V) { return Str(*AsRow(V), TEXT("attempt")).Equals(Attempt, ESearchCase::CaseSensitive); });
	// A crowd of agents finishes thousands of uses. Keep what somebody may still ask about.
	while (List.Num() >= KeptOutcomes || (List.Num() >= NewestOutcomes && Int(*AsRow(List[0]), TEXT("finished")) < C.Now - FreshFor)) List.RemoveAt(0);
	List.Add(MakeShared<FJsonValueObject>(Entry));
	auto Row = MakeShared<FRow>();
	Row->SetArrayField(TEXT("last"), List);
	Row->SetNumberField(TEXT("closed_at"), C.Now);
	Table(C, TEXT("outcomes")).SetObjectField(Holder, Row);
}

static void TellOwed(FContext& C, const FString& Key, const FRow& Row)
{
	auto Event = MakeShared<FRow>();
	for (const TCHAR* K : {TEXT("holder"), TEXT("attempt"), TEXT("object"), TEXT("verb"), TEXT("reason")}) Event->SetStringField(K, Str(Row, K));
	Event->SetStringField(TEXT("owed"), Key);
	C.EmitOwned(TEXT("interaction_refund_owed"), Event);
}

/** Hand back what an attempt reserved. What cannot be handed back now stays owed. Returns the reason then. */
static FString Repay(FContext& C, const FRow& T)
{
	const TArray<FValue> Work = StakeOf(C, T);
	if (Work.IsEmpty()) return {};
	FString Refusal;
	if (C.Attempt([&]
	{
		TGuardValue<FString> Holder(C.Issuer, Str(T, TEXT("holder")));
		return Act(C, Work, FTerms());
	}, Refusal)) return {};
	auto Row = MakeShared<FRow>();
	for (const TCHAR* K : {TEXT("holder"), TEXT("attempt"), TEXT("object"), TEXT("verb")}) Row->SetStringField(K, Str(T, K));
	Row->SetArrayField(TEXT("refund"), Work);
	// A full page, or effects that have to be settled first, say nothing about this refund. The next wake pays it. The use
	// ends all the same, or its place would stay taken for everybody.
	const bool bWaits = IsNotNow(Refusal, false);
	if (IsNotNow(Refusal, true)) Refusal = TEXT("alarm_first");
	if (!bWaits) Row->SetStringField(TEXT("reason"), Refusal);
	Row->SetNumberField(TEXT("tries"), bWaits ? 0 : 1);
	Row->SetNumberField(TEXT("retry_at"), bWaits ? C.Now : Later(C.Now, 1));
	const FString Key = RowKey(Str(T, TEXT("holder")), Str(T, TEXT("attempt"))) + TEXT("/") + LexToString(Int(T, TEXT("fence")));
	Table(C, TEXT("owed")).SetObjectField(Key, Row);
	if (!bWaits) TellOwed(C, Key, *Row);
	return Refusal;
}

/** Remove an attempt and keep its answer. T is a private copy of the row and shows the end afterwards. */
static FString Close(FContext& C, const FString& Key, FRow& T, const FString& Status)
{
	const bool bClaim = Claims(T);
	// Only an unfinished hold still has something to give back.
	const bool bRefund = Str(T, TEXT("status")) == TEXT("open") || (Str(T, TEXT("status")) == TEXT("paused") && Str(T, TEXT("was")) != TEXT("session"));
	Table(C, TEXT("attempts")).RemoveField(Key);
	T.SetStringField(TEXT("status"), Status);
	T.SetNumberField(TEXT("finished"), C.Now);
	if (bClaim) C.EmitOwned(TEXT("claim_released"), Report(Find(*C.Root, Str(T, TEXT("object"))), T));
	Remember(C, T);
	return bRefund && Status != TEXT("committed") && Status != TEXT("failed") ? Repay(C, T) : FString();
}

/** End an attempt for its holder and let the next in line begin. */
static bool End(FContext& C, const FString& Key, const FString& Status, const FString& Refused = {})
{
	const auto T = Clone(*ClaimAt(*C.Root, Key));
	if (!Refused.IsEmpty()) T->SetStringField(TEXT("refused"), Refused);
	const FString Owed = Close(C, Key, *T, Status);
	Show(C, *T);
	if (!Owed.IsEmpty()) C.Output->SetStringField(TEXT("owed"), Owed);
	CallNext(C);
	return C.Error.IsEmpty();
}

/** Settle claims on these places whose time is over, so nobody waits for the next sweep. */
static void SettleOverdue(FContext& C, const FRow& Costs)
{
	const FRow* Rows = Family(*C.Root, TEXT("attempts"));
	TArray<FString> Over;
	if (Rows)
		for (const FString& Key : SortedKeys(*Rows))
			if (const FRow& T = *Obj(*Rows, Key); Over.Num() < 8 && Claims(T) && C.Now >= Deadline(T))
				if (const FRow* Held = Obj(T, TEXT("costs")))
					for (const auto& Cost : Held->Values) if (Costs.HasField(Cost.Key)) { Over.Add(Key); break; }
	for (const FString& Key : Over)
	{
		const auto T = Clone(*ClaimAt(*C.Root, Key));
		Close(C, Key, *T, T->HasField(TEXT("void")) ? TEXT("cancelled") : TEXT("expired"));
	}
}

// --- What must still be true

static bool Authorized(const FContext& C, const FObject& O, const FRow& T)
{
	const FString Holder = Str(T, TEXT("holder"));
	if (T.HasField(TEXT("assignment_mark")))
	{
		const FRow* Row = Assignment(*O, Holder);
		if (!Row || Int(*Row, TEXT("mark")) != Int(T, TEXT("assignment_mark"))) return false;
	}
	if (T.HasField(TEXT("part_binding")))
	{
		const FRow* Part = Binding(*O, Str(T, TEXT("part")));
		if (!Part || Int(*Part, TEXT("part_binding")) != Int(T, TEXT("part_binding"))) return false;
	}
	return Visible(*O, Holder) && Grant(*O, Holder) == Int(T, TEXT("grant")) && (!T.HasField(TEXT("support")) || Str(T, TEXT("support")) == SupportStamp(*C.Root, *O));
}

static bool SameDeal(const FObject& O, const FRow& V, const FRow& T)
{
	const FRow Nothing;
	const FRow* Deal = Obj(T, TEXT("deal"));
	return Json(*DealOf(O, V)) == Json(Deal ? *Deal : Nothing);
}

/** What a running use agreed to is still the same: the state, the filling and the public values that its steps name.
 * A row of the first release knows only the revision. */
static bool SameTerms(const FObject& O, const FRow& V, const FRow& T)
{
	if (Int(*O, TEXT("generation")) != Int(T, TEXT("generation"))) return false;
	if (!T.HasField(TEXT("state"))) return Int(*O, TEXT("revision")) == Int(T, TEXT("revision"));
	return Str(*O, TEXT("state")) == Str(T, TEXT("state")) && Int(*O, TEXT("cycle")) == Int(T, TEXT("cycle")) && SameDeal(O, V, T);
}

/** Note the terms of a use as the object has them now. */
static void PinTerms(FRow& T, const FContext& C, const FObject& O, const FRow& V)
{
	for (const TCHAR* K : {TEXT("generation"), TEXT("revision"), TEXT("binding"), TEXT("cycle")}) T.SetNumberField(K, Int(*O, K));
	T.SetStringField(TEXT("state"), Str(*O, TEXT("state")));
	T.SetObjectField(TEXT("deal"), DealOf(O, V));
	T.SetStringField(TEXT("support"), SupportStamp(*C.Root, *O));
}

/** The host checked the place again, for the same player, helper, part and choice. */
static bool SameUse(const FContext& C, const FObject& O, const FRow& T, const FRow& A)
{
	if (!Authorized(C, O, T) || C.Issuer != Str(T, TEXT("holder")) || !Bool(A, TEXT("verified")) || !Evidence(O, A, C.Issuer) ||
		Str(T, TEXT("performer")) != Str(A, TEXT("performer")) || Str(T, TEXT("assignment")) != Str(A, TEXT("assignment"))) return false;
	const FString Role = RoleOf(*O, A, C.Issuer);
	if ((T.HasField(TEXT("role")) && Str(T, TEXT("role")) != Role) || (A.HasField(TEXT("role")) && Str(A, TEXT("role")) != Role)) return false;
	for (const TCHAR* Name : {TEXT("part"), TEXT("slot")}) if (T.HasField(Name) && Str(T, Name) != Str(A, Name)) return false;
	// The edges of a pressed key belong to one press. Its quote was pinned there.
	if (T.HasField(TEXT("quote")) && (A.HasField(TEXT("quote")) || !Bool(T, TEXT("key"))) && Str(T, TEXT("quote")) != Str(A, TEXT("quote"))) return false;
	for (const TCHAR* Name : {TEXT("object"), TEXT("verb")}) if (A.HasField(Name) && Str(T, Name) != Str(A, Name)) return false;
	for (const TCHAR* Name : {TEXT("generation"), TEXT("binding")}) if (A.HasField(Name) && Int(T, Name) != Int(A, Name)) return false;
	if (!A.HasField(TEXT("revision")) || Int(A, TEXT("revision")) == Int(*O, TEXT("revision"))) return true;
	// A hold agreed to its terms at the begin. In a session every step is a new deal, so the player has to know the present one.
	return Str(T, TEXT("status")) != TEXT("session") && Int(A, TEXT("revision")) == Int(T, TEXT("revision"));
}

/** Empty while an unfinished use may go on, or the reason why not. */
static FString Refuted(FContext& C, const FObject& O, const FRow& V, const FRow& T, const FRow& A)
{
	if (!SameTerms(O, V, T) || Int(*O, TEXT("binding")) != Int(T, TEXT("binding")) || !Supported(*C.Root, *O) || !Allowed(C, O, V, A) ||
		(T.HasField(TEXT("stamp")) && Str(T, TEXT("stamp")) != StampOf(V)) || !SameUse(C, O, T, A)) return TEXT("stale_offer");
	const ETruth Truth = Bool(V, TEXT("disabled")) ? ETruth::No : Still(C, O, V, T);
	return Truth == ETruth::Yes ? FString() : Truth == ETruth::No ? TEXT("verb_unavailable") : TEXT("undecided");
}

/** The player still has a role that the verb asks for. Without an audience only the host knows it, and it confirmed the
 * one of this use at the begin. Nobody stays the owner of what was sold. */
static bool RoleStands(const FRow& O, const FRow& V, const FRow& T)
{
	FRow Given;
	const FString Pinned = Str(T, TEXT("role"));
	// The host answers for a role that it has named. Whoever used the object as its owner has to be that still.
	if (!Obj(O, TEXT("audience")) && !Pinned.IsEmpty() && (Bool(T, TEXT("role_named")) || Pinned != TEXT("owner"))) Given.SetStringField(TEXT("role"), Pinned);
	const FString Role = RoleOf(O, Given, Str(T, TEXT("holder")));
	return (Str(V, TEXT("role")).IsEmpty() || Str(V, TEXT("role")) == Role) && (!V.HasField(TEXT("roles")) || Listed(V, TEXT("roles"), Role));
}

/** A session lasts as long as its state, its place and the rights of its holder. Another use of the same
 * object that leaves the state alone does not end it. */
static bool Seated(const FContext& C, const FObject& O, const FRow& V, const FRow& T)
{
	return Int(*O, TEXT("generation")) == Int(T, TEXT("generation")) && (Bool(T, TEXT("reopened")) || Int(*O, TEXT("binding")) == Int(T, TEXT("binding"))) &&
		Str(*O, TEXT("state")) == Str(T, TEXT("result")) && Int(*O, TEXT("cycle")) == Int(T, TEXT("cycle")) && !Bool(*O, TEXT("retiring")) && !Bool(*O, TEXT("unbound")) &&
		(!T.HasField(TEXT("stamp")) || Str(T, TEXT("stamp")) == SessionStamp(V)) && RoleStands(*O, V, T) && Authorized(C, O, T) && Supported(*C.Root, *O);
}
bool Occupied(const FContext& C, const FRow& T)
{
	if (Str(T, TEXT("status")) != TEXT("session") || C.Now >= Deadline(T)) return false;
	const FObject O = Find(*C.Root, Str(T, TEXT("object")));
	const FHeld V = VerbOf(O, Str(T, TEXT("verb")));
	return V && Seated(C, O, *V, T);
}

bool Disclosed(const FRow& Root, const FRow& T, const FString& Holder)
{
	// The answer belongs to its player. Only a viewer who may no longer see the same object loses it.
	const FObject O = Find(Root, Str(T, TEXT("object")));
	return !O || Int(*O, TEXT("generation")) != Int(T, TEXT("generation")) || (Visible(*O, Holder) && Grant(*O, Holder) == Int(T, TEXT("grant")));
}

/** Whether a claim can still end well after the object under it changed. */
static bool Holds(const FContext& C, const FObject& O, const FRow& T)
{
	const FString Status = Str(T, TEXT("status"));
	// Its use is done. Only the destination still has to answer, whatever becomes of the object.
	if (Status == TEXT("handoff")) return O && Int(*O, TEXT("generation")) == Int(T, TEXT("generation"));
	const FHeld V = VerbOf(O, Str(T, TEXT("verb")));
	if (!V || Int(*O, TEXT("generation")) != Int(T, TEXT("generation"))) return false;
	if (Status == TEXT("session") || Str(T, TEXT("was")) == TEXT("session")) return Seated(C, O, *V, T);
	const FHeld Pressed = T.HasField(TEXT("tap")) ? VerbOf(O, Str(T, TEXT("tap"))) : FHeld();
	if (!RoleStands(*O, *V, T) || !Authorized(C, O, T) || Bool(*O, TEXT("retiring")) || Bool(*O, TEXT("unbound")) || !Supported(*C.Root, *O)) return false;
	if (T.HasField(TEXT("stamp")) && Str(T, TEXT("stamp")) != StampOf(*V)) return false;
	if (Pressed && T.HasField(TEXT("tap_stamp")) && Str(T, TEXT("tap_stamp")) != StampOf(*Pressed)) return false;
	return Status == TEXT("waiting") || (Stocked(O, *V) && (Bool(T, TEXT("reopened")) || Int(*O, TEXT("binding")) == Int(T, TEXT("binding"))) && SameTerms(O, *V, T));
}

/** Operations in a list of steps, with those inside a choice or another list. Nobody knows how often a loop runs. */
static int32 StepsIn(const FValue& V)
{
	int32 Count = 0;
	if (!V) return Count;
	if (V->Type == EJson::Array) { for (const FValue& Step : V->AsArray()) Count += StepsIn(Step); return Count; }
	if (const FRow* Row = AsRow(V))
	{
		if (Row->HasTypedField<EJson::String>(TEXT("do"))) Count += Str(*Row, TEXT("do")) == TEXT("rule_each") ? ReleaseSteps + 1 : 1;
		for (const auto& Pair : Row->Values) Count += StepsIn(Pair.Value);
	}
	return Count;
}

void Release(FContext& C, const TSet<FString>& Objects, bool bAll)
{
	const FRow* Rows = Family(*C.Root, TEXT("attempts"));
	TArray<FString> Names;
	if (Rows)
		for (const auto& Pair : Rows->Values)
			if (const FRow& T = *AsRow(Pair.Value); Objects.Contains(Str(T, TEXT("object"))) && Live(T) && !T.HasField(TEXT("void")) && !Bool(T, TEXT("reserving"))) Names.Add(FString(*Pair.Key));
	if (Names.IsEmpty()) return;
	Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	int32 Page = ReleasePage, Work = ReleaseSteps;
	bool bEnded = false;
	for (const FString& Key : Names)
	{
		const FHeld Row = ClaimAt(*C.Root, Key);
		// The refund of another one may have ended this claim already.
		if (!Row || (!bAll && Holds(C, Find(*C.Root, Str(*Row, TEXT("object"))), *Row))) continue;
		bEnded = true;
		Work -= StepsIn(Row->TryGetField(TEXT("refund")));
		if (Page-- > 0 && Work >= 0 && C.Events.Num() < ReleaseEvents)
		{
			const auto T = Clone(*Row);
			Close(C, Key, *T, TEXT("cancelled"));
		}
		else Ensure(Table(C, TEXT("attempts")), Key).SetBoolField(TEXT("void"), true);
	}
	if (bEnded) CallNext(C);
}

// --- The begin of an attempt

static FString Payee(const FObject& O, const FRow& V, const FRow& A, const TCHAR* Field, const FRow& T)
{
	if (A.HasField(Field)) return Str(A, Field);
	const FString Who = Str(V, Field, TEXT("holder"));
	if (Who == TEXT("owner")) return Str(*O, TEXT("owner"));
	const FString Named = Who == TEXT("holder") ? FString() : Str(T, Who);
	return Named.IsEmpty() ? Str(T, TEXT("holder")) : Named;
}

/** Who pays and who receives. A person whom the command named stays, everybody else is looked up again: a shop can be
 * sold and a counter handed over while somebody uses it. */
static void PinPayees(FRow& T, const FObject& O, const FRow& V)
{
	const FRow Nobody;
	for (const TCHAR* K : {TEXT("payer"), TEXT("recipient")}) if (!Listed(T, TEXT("named"), K)) T.SetStringField(K, Payee(O, V, Nobody, K, T));
}

/** Everything that this use depends on, as the host saw it. */
static TSharedRef<FRow> Pin(const FContext& C, const FObject& O, const FChoice& F, const FRow& A, const FString& Attempt, const FString& Quote)
{
	const FRow& V = *F.Row;
	auto T = MakeShared<FRow>();
	T->SetStringField(TEXT("attempt"), Attempt);
	T->SetStringField(TEXT("holder"), C.Issuer);
	T->SetStringField(TEXT("object"), O.Key);
	T->SetStringField(TEXT("verb"), F.Verb);
	T->SetStringField(TEXT("stamp"), StampOf(V));
	T->SetStringField(TEXT("quote"), Quote);
	T->SetStringField(TEXT("role"), RoleOf(*O, A, C.Issuer));
	if (!Obj(*O, TEXT("audience")) && A.HasField(TEXT("role"))) T->SetBoolField(TEXT("role_named"), true);
	for (const TCHAR* K : {TEXT("slot"), TEXT("part")}) T->SetStringField(K, Str(A, K));
	if (O.Shape->HasField(TEXT("parts"))) T->SetNumberField(TEXT("part_binding"), Int(A, TEXT("part_binding")));
	if (A.HasField(TEXT("assignment")))
	{
		T->SetStringField(TEXT("assignment"), Str(A, TEXT("assignment")));
		T->SetStringField(TEXT("performer"), Str(A, TEXT("performer")));
		T->SetNumberField(TEXT("assignment_mark"), Int(*Assignment(*O, C.Issuer), TEXT("mark")));
	}
	if (A.HasField(TEXT("party"))) T->SetStringField(TEXT("party"), Str(A, TEXT("party")));
	TArray<FValue> Named;
	for (const TCHAR* K : {TEXT("payer"), TEXT("recipient")}) if (A.HasField(K)) { T->SetStringField(K, Str(A, K)); Named.Add(MakeShared<FJsonValueString>(K)); }
	if (Named.Num()) T->SetArrayField(TEXT("named"), Named);
	PinPayees(*T, O, V);
	T->SetNumberField(TEXT("grant"), Grant(*O, C.Issuer));
	PinTerms(*T, C, O, V);
	if (const FString Host = Opening::Host(C); !Host.IsEmpty()) T->SetStringField(TEXT("session"), Host);
	return T;
}

/** The choices of the player for a verb or a follow-up, inside the bounds of the author. */
static bool TakeInputs(FContext& C, const FRow* Specs, const FRow& A, FRow& T, bool bStrict)
{
	const FRow* Args = Obj(A, TEXT("args"));
	if (!Specs) return !A.HasField(TEXT("args")) || !bStrict || C.Fail(TEXT("invalid_input"));
	auto Taken = MakeShared<FRow>();
	for (const auto& Pair : Specs->Values)
	{
		const FRow& S = *AsRow(Pair.Value);
		const FValue V = Args ? Args->TryGetField(Pair.Key) : FValue();
		const FString Type = Str(S, TEXT("type"));
		const int64 Number = Args ? Int(*Args, FString(*Pair.Key), MIN_int64) : MIN_int64;
		if (!V || (Type == TEXT("integer") && (Number < Int(S, TEXT("min")) || Number > Int(S, TEXT("max")))) || (Type == TEXT("boolean") && V->Type != EJson::Boolean) ||
			(Type == TEXT("id") && (V->Type != EJson::String || !Listed(S, TEXT("of"), V->AsString())))) return C.Fail(TEXT("invalid_input"));
		Taken->SetField(Pair.Key, V);
	}
	if (bStrict && Args && Args->Values.Num() != Specs->Values.Num()) return C.Fail(TEXT("invalid_input"));
	T.SetObjectField(TEXT("args"), Taken);
	return true;
}

/** Take the places and start the clock of a prepared attempt, then reserve what the verb asks for. */
static bool Occupy(FContext& C, const FString& Key, const TSharedRef<FRow>& T, const FObject& O, const FRow& V, const FRow& Costs)
{
	const int64 Ttl = Int(V, TEXT("ttl"), 30000), Fence = NextFence(C);
	if (!Fence) return false;
	T->SetStringField(TEXT("status"), TEXT("open"));
	T->SetObjectField(TEXT("costs"), Clone(Costs));
	T->SetNumberField(TEXT("fence"), Fence);
	T->SetNumberField(TEXT("start"), C.Now);
	T->SetNumberField(TEXT("ready"), FMath::Min(LastTick, C.Now + Int(V, TEXT("hold"))));
	T->SetNumberField(TEXT("expiry"), FMath::Min(LastTick, C.Now + Ttl));
	T->SetNumberField(TEXT("limit"), FMath::Min(LastTick, C.Now + Int(V, TEXT("max_ttl"), Ttl)));
	// Drawn once for this attempt and never shown, so a refused finish cannot be repeated for another result.
	if (V.HasField(TEXT("chance"))) T->SetNumberField(TEXT("draw"), C.Random(FString::Printf(TEXT("use|%s|%lld"), *Key, Int(V, TEXT("seed")))));
	if (Bool(V, TEXT("exclusive"))) T->SetBoolField(TEXT("exclusive"), true);
	// The place is taken while the reserve runs. A change of the object by the reserve itself does not end this use.
	const auto Row = Clone(*T);
	Row->SetBoolField(TEXT("reserving"), true);
	Table(C, TEXT("attempts")).SetObjectField(Key, Row);
	FTerms Terms = TermsOf(O, *T);
	if (!Act(C, Arr(V, TEXT("reserve")), Terms, &Terms)) return false;
	const FObject Now = Find(*C.Root, O.Key);
	const FHeld Rule = VerbOf(Now, Str(*T, TEXT("verb")));
	if (!Rule || Int(*Now, TEXT("generation")) != Int(*T, TEXT("generation"))) return C.Fail(TEXT("object_replaced"));
	if (Rule->HasField(TEXT("states")) ? !Listed(*Rule, TEXT("states"), Str(*Now, TEXT("state"))) : Str(*Rule, TEXT("state")) != Str(*Now, TEXT("state"))) return C.Fail(TEXT("verb_unavailable"));
	if (!Stocked(Now, *Rule)) return C.Fail(TEXT("verb_unavailable"));
	PinTerms(*T, C, Now, *Rule);
	if (!Arr(V, TEXT("refund")).IsEmpty())
	{
		// A refund returns what was taken now, whatever the verb says later. It may name the answers of the reserve.
		FValue Refund = V.TryGetField(TEXT("refund"));
		const FRow Nothing;
		// Answers of its own steps are filled in when it runs.
		Terms.Keep(TEXT("last"), Nothing);
		for (const FValue& Step : Refund->AsArray()) if (const FString Name = Str(*AsRow(Step), TEXT("as")); !Name.IsEmpty()) Terms.Keep(Name, Nothing);
		if (!Bind(C, Refund, Terms, true)) return false;
		T->SetField(TEXT("refund"), Refund);
	}
	Table(C, TEXT("attempts")).SetObjectField(Key, Clone(*T));
	Show(C, *T);
	return true;
}

/** In a line the higher rank comes first, then whoever joined earlier. */
static bool Before(const FRow& L, const FRow& R)
{
	const int64 Left = Int(L, TEXT("rank")), Right = Int(R, TEXT("rank"));
	return Left != Right ? Left > Right : Int(L, TEXT("fence")) < Int(R, TEXT("fence"));
}
int64 AheadOf(const FRow& Root, const FRow& T)
{
	const FRow* Rows = Family(Root, TEXT("attempts"));
	const FRow* Costs = Obj(T, TEXT("costs"));
	int64 Ahead = 0;
	if (Rows && Costs)
		for (const auto& Pair : Rows->Values)
		{
			const FRow& W = *AsRow(Pair.Value);
			const FRow* Others = Str(W, TEXT("status")) == TEXT("waiting") && !W.HasField(TEXT("void")) && Before(W, T) ? Obj(W, TEXT("costs")) : nullptr;
			if (!Others) continue;
			for (const auto& Cost : Costs->Values) if (Others->HasField(Cost.Key)) { ++Ahead; break; }
		}
	return Ahead;
}

/** The places that somebody in a line wants, with the numbers of today. False when there will never be room for it. */
static bool WishOf(const FRow& Root, const FObject& O, const FRow& V, FRow& Costs)
{
	if (const FRow* Explicit = Obj(V, TEXT("costs"))) Costs.Values = Explicit->Values;
	else Costs.SetNumberField(O.Key, 1);
	for (const FString& Name : SortedKeys(Costs))
	{
		const FPlace P = PlaceOf(Root, Name);
		if (!P || P.Capacity < (Bool(V, TEXT("exclusive")) ? 1 : Int(Costs, Name))) return false;
		if (Bool(V, TEXT("exclusive"))) Costs.SetNumberField(Name, P.Capacity);
	}
	return true;
}

static bool Queue(FContext& C, const FString& Key, const TSharedRef<FRow>& T, const FRow& V, const FRow& A, const FRow& Costs, const FOccupancy& Now)
{
	const FRow& W = *Obj(V, TEXT("wait"));
	int64 Waiting = 0;
	for (const auto& Cost : Costs.Values) Waiting = FMath::Max(Waiting, Now.Line.FindRef(FString(*Cost.Key)));
	if (Waiting >= Int(W, TEXT("limit"), 1024)) return C.Fail(TEXT("queue_full"));
	if (const FRow* Rows = Family(*C.Root, TEXT("attempts")))
		for (const auto& Pair : Rows->Values)
			if (const FRow& Other = *AsRow(Pair.Value); Str(Other, TEXT("status")) == TEXT("waiting") && Str(Other, TEXT("holder")) == C.Issuer &&
				Str(Other, TEXT("object")) == Str(*T, TEXT("object")) && Str(Other, TEXT("verb")) == Str(*T, TEXT("verb"))) return C.Fail(TEXT("already_waiting"));
	const int64 Ticket = NextFence(C);
	if (!Ticket) return false;
	T->SetStringField(TEXT("status"), TEXT("waiting"));
	T->SetObjectField(TEXT("costs"), Clone(Costs));
	T->SetNumberField(TEXT("fence"), Ticket);
	T->SetNumberField(TEXT("start"), C.Now);
	T->SetNumberField(TEXT("expiry"), FMath::Min(LastTick, C.Now + Int(W, TEXT("timeout"))));
	if (Str(W, TEXT("order")) == TEXT("rank")) T->SetNumberField(TEXT("rank"), Int(A, TEXT("rank")));
	Table(C, TEXT("attempts")).SetObjectField(Key, Clone(*T));
	const int64 Ahead = AheadOf(*C.Root, *T);
	auto Event = Report(FObject(), *T);
	Event->SetNumberField(TEXT("ahead"), Ahead);
	C.EmitOwned(TEXT("interaction_waiting"), Event);
	Show(C, *T);
	C.Output->SetNumberField(TEXT("ahead"), Ahead);
	return C.Error.IsEmpty();
}

/** Claim a verb for C.Issuer. The caller checked the offer. */
static bool Claim(FContext& C, const FObject& O, const FChoice& F, const FRow& A, const FString& Attempt, const FString& Quote, bool bKey)
{
	const FRow& V = *F.Row;
	const auto T = Pin(C, O, F, A, Attempt, Quote);
	if (bKey) T->SetBoolField(TEXT("key"), true);
	int64 ReadyAt = -1;
	if (const FString Why = Exhausted(C, LimitsOf(C, O, F.Verb, V, *T), ReadyAt); !Why.IsEmpty()) return C.Fail(Why);
	if (Str(V, TEXT("quote")) != Quote) return C.Fail(TEXT("quote_changed"));
	if (!TakeInputs(C, Obj(V, TEXT("inputs")), A, *T, !bKey)) return false;
	const FOccupancy Now(C, C.Issuer);
	FRow Costs;
	if (const FString Why = PriceOf(*C.Root, O, V, Now, Costs); !Why.IsEmpty()) return C.Fail(Why);
	// Whoever stands in line for one of these places comes first.
	bool bLine = false;
	for (const auto& Cost : Costs.Values) bLine |= Now.Line.Contains(FString(*Cost.Key));
	const FString Key = RowKey(C.Issuer, Attempt);
	if (bLine || !Now.Fits(*C.Root, Costs))
	{
		FRow Wish;
		return Bool(A, TEXT("wait")) && Obj(V, TEXT("wait")) && WishOf(*C.Root, O, V, Wish) ? Queue(C, Key, T, V, A, Costs, Now) : C.Fail(TEXT("resource_busy"));
	}
	SettleOverdue(C, Costs);
	return Occupy(C, Key, T, O, V, Costs);
}

/** These objects are only used through a current offer. */
static bool NeedsToken(const FObject& O, const FRow& A)
{
	return O->HasField(TEXT("audience")) || O.Shape->HasField(TEXT("parts")) || A.HasField(TEXT("assignment"));
}

static bool Begin(FContext& C, const FRow& A)
{
	const FString Attempt = Str(A, TEXT("attempt")), Verb = Str(A, TEXT("verb"));
	const FObject O = Find(*C.Root, Str(A, TEXT("object")));
	if (!Id(Attempt) || AttemptOf(*C.Root, C.Issuer, Attempt) || OutcomeOf(*C.Root, C.Issuer, Attempt)) return C.Fail(TEXT("duplicate_attempt"));
	if (!O || !Visible(*O, C.Issuer)) return C.Fail(TEXT("unknown_object"));
	if (!OptionalIds(A, {TEXT("role"), TEXT("part"), TEXT("slot"), TEXT("offer"), TEXT("party"), TEXT("payer"), TEXT("recipient")}) || !OptionalFields(A, EJson::String, {TEXT("quote")})) return C.Fail(TEXT("stale_offer"));
	if (!Current(O, A) || Int(*O, TEXT("binding")) != Int(A, TEXT("binding")) || !Bool(A, TEXT("verified"))) return C.Fail(TEXT("stale_offer"));
	FChoices Choices;
	if (!Choose(C, O, A, Choices)) return false;
	const FChoice& F = Choices.Tap.Verb == Verb ? Choices.Tap : Choices.Hold;
	if (F.Verb.IsEmpty() || F.Verb != Verb || F.bClosed) return C.Fail(TEXT("verb_unavailable"));
	if ((NeedsToken(O, A) || A.HasField(TEXT("offer"))) && !TokenFits(C, O, A, F, Str(A, TEXT("offer")))) return C.Fail(TEXT("stale_offer"));
	return Claim(C, O, F, A, Attempt, Str(A, TEXT("quote")), false);
}

// --- The line

/** Somebody could not be called although a place is free. The next wake tries it again. */
static bool HasLine(const FRow& Root)
{
	const FRow* State = Obj(Root, TEXT("interactions"));
	return State && State->HasField(TEXT("turn"));
}

bool Turn(FContext& C, const FString& Key)
{
	const auto T = Clone(*ClaimAt(*C.Root, Key));
	TGuardValue<FString> Holder(C.Issuer, Str(*T, TEXT("holder")));
	const FObject O = Find(*C.Root, Str(*T, TEXT("object")));
	const FHeld V = VerbOf(O, Str(*T, TEXT("verb")));
	if (!V || Int(*O, TEXT("generation")) != Int(*T, TEXT("generation"))) return C.Fail(TEXT("object_replaced"));
	FRow Given;
	for (const TCHAR* K : {TEXT("role"), TEXT("part"), TEXT("slot")}) if (!Str(*T, K).IsEmpty()) Given.SetStringField(K, Str(*T, K));
	if (Str(*T, TEXT("stamp")) != StampOf(*V) || !Authorized(C, O, *T) || !Supported(*C.Root, *O) || !Allowed(C, O, *V, Given)) return C.Fail(TEXT("stale_offer"));
	// Nobody pays a price that rose while standing in line.
	if (T->HasField(TEXT("deal")) && !SameDeal(O, *V, *T)) return C.Fail(TEXT("quote_changed"));
	if (Bool(*V, TEXT("disabled")) || Ask(C, O, *V, *T) != ETruth::Yes) return C.Fail(TEXT("verb_unavailable"));
	int64 ReadyAt = -1;
	if (const FString Why = Exhausted(C, LimitsOf(C, O, Str(*T, TEXT("verb")), *V, *T), ReadyAt); !Why.IsEmpty()) return C.Fail(Why);
	FRow Costs;
	if (const FString Why = PriceOf(*C.Root, O, *V, FOccupancy(C, C.Issuer), Costs); !Why.IsEmpty()) return C.Fail(Why);
	// The object may have been used or sold since. The turn begins with the object as it is now.
	PinTerms(*T, C, O, *V);
	PinPayees(*T, O, *V);
	T->RemoveField(TEXT("rank"));
	if (!Occupy(C, Key, T, O, *V, Costs)) return false;
	C.EmitOwned(TEXT("interaction_turn"), Report(O, *T));
	return C.Error.IsEmpty();
}

void CallNext(FContext& C)
{
	const FRow* Rows = Family(*C.Root, TEXT("attempts"));
	TArray<TPair<FString, FHeld>> Line;
	if (Rows)
		for (const auto& Pair : Rows->Values)
			if (const FRow& T = *AsRow(Pair.Value); Str(T, TEXT("status")) == TEXT("waiting") && C.Now < Deadline(T)) Line.Emplace(Pair.Key, FHeld(Pair.Value->AsObject()));
	if (Line.IsEmpty() || !C.Error.IsEmpty()) return;
	Line.Sort([](const TPair<FString, FHeld>& L, const TPair<FString, FHeld>& R) { return Before(*L.Value, *R.Value); });
	const auto Answer = C.Output;
	// Since when the line waits. The first moment counts, so that a wake which cannot change anything changes no row.
	const auto Postpone = [&C] { if (!HasLine(*C.Root)) C.State(TEXT("interactions")).SetNumberField(TEXT("turn"), C.Now); };
	TSet<FString> Kept;
	int32 Calls = 0, Waiting = 0;
	// Counted once for the whole line, and again only after somebody has begun.
	FOccupancy Now(C, FString());
	for (const auto& Entry : Line)
	{
		const FString& Key = Entry.Key;
		const FHeld T = ClaimAt(*C.Root, Key);
		if (!T || Str(*T, TEXT("status")) != TEXT("waiting")) continue;
		const FObject O = Find(*C.Root, Str(*T, TEXT("object")));
		const FHeld V = VerbOf(O, Str(*T, TEXT("verb")));
		// The places may have changed since. A wish that can never come true ends here and holds up nobody.
		FRow Costs;
		const bool bPossible = V && WishOf(*C.Root, O, *V, Costs);
		if (bPossible)
		{
			bool bFree = Now.Fits(*C.Root, Costs);
			for (const auto& Cost : Costs.Values) bFree &= !Kept.Contains(FString(*Cost.Key));
			if (!bFree)
			{
				// Somebody who needs more places is not overtaken by the smaller wishes behind.
				for (const auto& Cost : Costs.Values) Kept.Add(FString(*Cost.Key));
				continue;
			}
		}
		if (++Calls - Waiting > 8 || Waiting > 32 || C.Events.Num() >= 2 * ReleaseEvents - 16) { Postpone(); break; }
		FString Refusal = TEXT("bad_resource");
		if (bPossible && C.Attempt([&] { return Turn(C, Key); }, Refusal)) { Now = FOccupancy(C, FString()); continue; }
		// A full page says nothing about this turn, unless the turn had the page for itself.
		if (IsNotNow(Refusal, Calls == 1 && C.Events.IsEmpty()))
		{
			Postpone();
			if (PageFull(Refusal)) break;
			// Effects have to be settled first. Nobody behind in the same line goes ahead meanwhile, and other lines go on.
			++Waiting;
			for (const auto& Cost : Costs.Values) Kept.Add(FString(*Cost.Key));
			continue;
		}
		const auto Lost = Clone(*ClaimAt(*C.Root, Key));
		Lost->SetStringField(TEXT("refused"), Refusal);
		Close(C, Key, *Lost, TEXT("cancelled"));
		C.EmitOwned(TEXT("interaction_turn_lost"), Report(FObject(), *Lost));
	}
	C.Output = Answer;
}

// --- The result

static bool Finish(FContext& C, const FString& Key, const FRow& A)
{
	const auto T = Clone(*ClaimAt(*C.Root, Key));
	if (Str(*T, TEXT("status")) != TEXT("open") || Int(A, TEXT("fence")) != Int(*T, TEXT("fence")) || C.Now >= Deadline(*T)) return C.Fail(TEXT("stale_claim"));
	const FString Name = Str(*T, TEXT("object")), Verb = Str(*T, TEXT("verb"));
	const FObject O = Find(*C.Root, Name);
	const FHeld V = VerbOf(O, Verb);
	if (!V || Int(*T, TEXT("generation")) != Int(*O, TEXT("generation"))) return C.Fail(TEXT("object_replaced"));
	if (const FString Why = Refuted(C, O, *V, *T, A); !Why.IsEmpty()) return C.Fail(Why);
	if (C.Now < Int(*T, TEXT("ready"))) return C.Fail(TEXT("hold_incomplete"));
	int64 ReadyAt = -1;
	const auto Limits = LimitsOf(C, O, Verb, *V, *T);
	if (const FString Why = Exhausted(C, Limits, ReadyAt); !Why.IsEmpty()) return C.Fail(Why);
	const bool bSkill = Bool(*V, TEXT("skill")), bParallel = Bool(*V, TEXT("parallel")), bRestock = Bool(*V, TEXT("restock"));
	if (bSkill && !A.HasTypedField<EJson::Boolean>(TEXT("success"))) return C.Fail(TEXT("missing_skill_result"));
	bool bWon = !bSkill || Bool(A, TEXT("success"));
	// A preview rolls dice of its own. Nobody finds out how this use will end and leaves before it.
	if (bWon && V->HasField(TEXT("chance"))) bWon = (T->HasField(TEXT("draw")) && !C.bPreview ? Num(*T, TEXT("draw"), 1) : C.Random(TEXT("use|") + Key)) < Num(*V, TEXT("chance"));
	CountUse(C, Limits);
	const FRow* Stock = bWon ? Obj(*V, TEXT("stock")) : nullptr;
	const int64 Take = Stock ? Int(*Stock, TEXT("take"), 1) : 0, Left = Stock ? int64(ValueOf(O, Str(*Stock, TEXT("value")))->AsNumber()) - Take : 0;
	const FString Before = Str(*O, TEXT("state"));
	// Whoever takes the last one leaves the object in another state than those before.
	const FString Next = !bWon ? Before : Stock && Left < Take && Stock->HasField(TEXT("empty")) ? Str(*Stock, TEXT("empty")) : Str(*V, TEXT("next"), Before);
	bool bChanged = Next != Before || Stock;
	{
		FRow& Row = Edit(C, Name);
		if (bWon && bRestock) Row.SetNumberField(TEXT("cycle"), Int(Row, TEXT("cycle")) + 1);
		if (const FRow* Changes = Obj(*V, TEXT("set")); bWon && Changes)
			for (const auto& Pair : Changes->Values)
			{
				const FValue Old = ValueOf(O, FString(*Pair.Key));
				bChanged |= !Old || !Same(*Old, *Pair.Value);
				Ensure(Row, TEXT("values")).SetField(Pair.Key, Pair.Value);
			}
		if (Stock) Ensure(Row, TEXT("values")).SetNumberField(Str(*Stock, TEXT("value")), Left);
		Row.SetStringField(TEXT("state"), Next);
		if (!bParallel) Row.SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")) + 1);
		T->SetStringField(TEXT("result"), Next);
		T->SetNumberField(TEXT("cycle"), Int(Row, TEXT("cycle")));
		T->SetNumberField(TEXT("finished"), C.Now);
		T->SetBoolField(TEXT("won"), bWon);
		if (bWon && (V->HasField(TEXT("session_ttl")) || V->HasField(TEXT("handoff")))) T->SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")));
	}
	// A use that names its next state enters it anew, also when it is the same one.
	if (bWon && (Next != Before || V->HasField(TEXT("next")) || bRestock)) Arm(C, Name);
	const FRow* Dest = bWon ? Obj(*V, TEXT("handoff")) : nullptr;
	if (Dest || (bWon && V->HasField(TEXT("session_ttl"))))
	{
		const int64 Ttl = Dest ? Int(*Dest, TEXT("ttl")) : Int(*V, TEXT("session_ttl")), Fence = NextFence(C);
		if (!Fence) return false;
		T->SetStringField(TEXT("status"), Dest ? TEXT("handoff") : TEXT("session"));
		if (Dest) T->SetStringField(TEXT("destination"), Str(*Dest, TEXT("destination")));
		else T->SetStringField(TEXT("stamp"), SessionStamp(*V));
		T->SetNumberField(TEXT("fence"), Fence);
		T->SetNumberField(TEXT("expiry"), FMath::Min(LastTick, C.Now + Ttl));
		T->SetNumberField(TEXT("limit"), FMath::Min(LastTick, C.Now + FMath::Max(Ttl, Int(*V, TEXT("session_max")))));
		T->SetNumberField(TEXT("sequence"), 0);
		// The reserved inputs are paid now.
		T->RemoveField(TEXT("refund"));
		Table(C, TEXT("attempts")).SetObjectField(Key, Clone(*T));
	}
	else Close(C, Key, *T, bWon ? TEXT("committed") : TEXT("failed"));
	PinPayees(*T, O, *V);
	if (!Act(C, Arr(*V, bWon ? TEXT("actions") : TEXT("failure")), TermsOf(Find(*C.Root, Name), *T))) return false;
	auto Event = Report(O, *T);
	auto Changed = Clone(*Event);
	C.EmitOwned(TEXT("object_used"), Event);
	if (bChanged)
	{
		Changed->SetStringField(TEXT("before"), Before);
		Changed->SetStringField(TEXT("state"), Next);
		Changed->SetStringField(TEXT("cause"), TEXT("use"));
		C.EmitOwned(TEXT("state_changed"), Changed);
	}
	// The steps may have removed this object or put another one under its name.
	if (const FObject Now = Find(*C.Root, Name); V->HasField(TEXT("cue")) && Now && Int(*Now, TEXT("generation")) == Int(*T, TEXT("generation")))
	{
		FRow& Row = Edit(C, Name);
		Row.SetStringField(TEXT("cue"), Str(*V, TEXT("cue")));
		Row.SetNumberField(TEXT("cue_sequence"), Int(Row, TEXT("cue_sequence")) + 1);
		Row.SetNumberField(TEXT("cue_binding"), Int(Row, TEXT("binding")));
		Row.SetStringField(TEXT("cue_part"), Str(*T, TEXT("part")));
		Row.SetNumberField(TEXT("cue_part_binding"), Int(*T, TEXT("part_binding")));
		Row.SetStringField(TEXT("cue_support"), SupportStamp(*C.Root, Row));
	}
	// What others had begun on this object and cannot finish any more ends now, not when its time is over.
	Release(C, {Name});
	CallNext(C);
	// The steps may have ended the own session too, for example by closing the shop.
	const FHeld Open = ClaimAt(*C.Root, Key), Last = Open ? Open : OutcomeOf(*C.Root, Str(*T, TEXT("holder")), Str(*T, TEXT("attempt")));
	Show(C, Last && Int(*Last, TEXT("fence")) == Int(*T, TEXT("fence")) && Str(*Last, TEXT("status")) != Str(*T, TEXT("status")) ? *Last : *T);
	return C.Error.IsEmpty();
}

static bool Commit(FContext& C, const FRow& A)
{
	FString Key;
	return AttemptOf(*C.Root, C.Issuer, Str(A, TEXT("attempt")), &Key) ? Finish(C, Key, A) : Gone(C, A);
}

static bool Cancel(FContext& C, const FRow& A)
{
	FString Key;
	const FHeld T = AttemptOf(*C.Root, C.Issuer, Str(A, TEXT("attempt")), &Key);
	if (!T) return Gone(C, A);
	if (Int(A, TEXT("fence")) != Int(*T, TEXT("fence")) || C.Now >= Deadline(*T)) return C.Fail(TEXT("stale_claim"));
	return End(C, Key, Str(*T, TEXT("status")) == TEXT("session") ? TEXT("closed") : TEXT("cancelled"));
}

static bool Expire(FContext& C, const FRow& A)
{
	FString Key;
	const FHeld T = Locate(C, A, Key);
	if (!T || Int(A, TEXT("fence")) != Int(*T, TEXT("fence")) || C.Now < Deadline(*T) || (C.bResolvedIntent && C.Issuer != Str(*T, TEXT("holder")))) return C.Fail(TEXT("stale_claim"));
	return End(C, Key, TEXT("expired"));
}

static bool Renew(FContext& C, const FRow& A)
{
	FString Key;
	const FHeld T = AttemptOf(*C.Root, C.Issuer, Str(A, TEXT("attempt")), &Key);
	if (!T) return Gone(C, A);
	const bool bSession = Str(*T, TEXT("status")) == TEXT("session");
	if ((!bSession && Str(*T, TEXT("status")) != TEXT("open")) || Int(A, TEXT("fence")) != Int(*T, TEXT("fence")) || C.Now >= Deadline(*T)) return C.Fail(TEXT("stale_claim"));
	const FObject O = Find(*C.Root, Str(*T, TEXT("object")));
	const FHeld V = VerbOf(O, Str(*T, TEXT("verb")));
	if (!V || Int(*T, TEXT("generation")) != Int(*O, TEXT("generation"))) return C.Fail(TEXT("object_replaced"));
	if (bSession ? !Occupied(C, *T) || !SameUse(C, O, *T, A) : !Refuted(C, O, *V, *T, A).IsEmpty()) return C.Fail(TEXT("stale_offer"));
	const int64 Until = C.Now + Positive(A, TEXT("ttl"));
	if (Until <= Int(*T, TEXT("expiry")) || Until > Int(*T, TEXT("limit")) || Int(A, TEXT("sequence")) != Int(*T, TEXT("sequence")) + 1) return C.Fail(TEXT("stale_renewal"));
	FRow& Row = Ensure(Table(C, TEXT("attempts")), Key);
	Row.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
	Row.SetNumberField(TEXT("expiry"), Until);
	Show(C, Row);
	return true;
}

// --- Keys. The same activation covers tap and hold. The hold claims its places on the press, a short
// release gives them back before the tap runs. One activation performs at most one use.

static FString QuoteFor(const FRow& A, const TCHAR* Gesture)
{
	const FString Own = FString(Gesture) + TEXT("_quote");
	return A.HasField(Own) ? Str(A, Own) : Str(A, TEXT("quote"));
}

/** A tap claims and finishes in one step. */
static bool Tap(FContext& C, const FObject& O, const FChoice& F, const FRow& A, const FString& Activation, const FString& Quote)
{
	if (!Claim(C, O, F, A, Activation, Quote, true)) return false;
	if (Str(*C.Output, TEXT("status")) == TEXT("waiting")) return true;
	auto Args = Clone(A);
	Args->SetNumberField(TEXT("fence"), Int(*C.Output, TEXT("fence")));
	Args->RemoveField(TEXT("quote"));
	return Finish(C, RowKey(C.Issuer, Activation), *Args);
}

static bool Press(FContext& C, const FRow& A, const FString& Activation)
{
	if (AttemptOf(*C.Root, C.Issuer, Activation) || OutcomeOf(*C.Root, C.Issuer, Activation)) return C.Fail(TEXT("closed_input"));
	const FObject O = Find(*C.Root, Str(A, TEXT("object")));
	FChoices Choices;
	if (!Choose(C, O, A, Choices)) return false;
	const FChoice TapNow = Choices.Tap.bClosed ? FChoice() : Choices.Tap, HoldNow = Choices.Hold.bClosed ? FChoice() : Choices.Hold;
	if ((TapNow.Verb.IsEmpty() && HoldNow.Verb.IsEmpty()) || Str(A, TEXT("tap")) != TapNow.Verb || Str(A, TEXT("hold")) != HoldNow.Verb ||
		!Current(O, A) || Int(*O, TEXT("binding")) != Int(A, TEXT("binding")) || !Bool(A, TEXT("verified"))) return C.Fail(TEXT("stale_offer"));
	if (!OptionalFields(A, EJson::String, {TEXT("quote"), TEXT("tap_quote"), TEXT("hold_quote"), TEXT("tap_offer"), TEXT("hold_offer")}) || !OptionalIds(A, {TEXT("party"), TEXT("payer"), TEXT("recipient")})) return C.Fail(TEXT("stale_offer"));
	const bool bNeeded = NeedsToken(O, A), bBoth = !TapNow.Verb.IsEmpty() && !HoldNow.Verb.IsEmpty();
	// Both choices are pinned now. A wrong one is noticed on the press, not after the player let go.
	if (!HoldNow.Verb.IsEmpty() && (bNeeded || A.HasField(TEXT("hold_offer"))) && !TokenFits(C, O, A, HoldNow, Str(A, TEXT("hold_offer")))) return C.Fail(TEXT("stale_offer"));
	if (!TapNow.Verb.IsEmpty() && (A.HasField(TEXT("tap_offer")) || (bNeeded && !bBoth)) && !TokenFits(C, O, A, TapNow, Str(A, TEXT("tap_offer")))) return C.Fail(TEXT("stale_offer"));
	const FString TapQuote = TapNow.Verb.IsEmpty() ? FString() : Str(*TapNow.Row, TEXT("quote"));
	if (HoldNow.Verb.IsEmpty()) return Tap(C, O, TapNow, A, Activation, QuoteFor(A, TEXT("tap")));
	const FString HoldQuote = Str(*HoldNow.Row, TEXT("quote"));
	if (!HoldQuote.IsEmpty() && HoldQuote != QuoteFor(A, TEXT("hold"))) return C.Fail(TEXT("quote_changed"));
	FString Refusal;
	const FString Key = RowKey(C.Issuer, Activation);
	// Nobody holds a key while standing in line.
	auto Args = Clone(A);
	Args->RemoveField(TEXT("wait"));
	if (!C.Attempt([&] { return Claim(C, O, HoldNow, *Args, Activation, HoldQuote, true); }, Refusal))
	{
		// The same press comes again when the effects that are due have been settled.
		if (!bBoth || IsNotNow(Refusal, true)) return C.Fail(Refusal);
		// The hold cannot start now. The key is down all the same, and a short press still means the tap.
		const auto T = Pin(C, O, HoldNow, A, Activation, HoldQuote);
		const int64 Fence = NextFence(C);
		if (!Fence) return false;
		T->SetStringField(TEXT("status"), TEXT("pressed"));
		T->SetStringField(TEXT("refused"), Refusal);
		T->SetBoolField(TEXT("key"), true);
		T->SetNumberField(TEXT("fence"), Fence);
		T->SetNumberField(TEXT("start"), C.Now);
		T->SetNumberField(TEXT("ready"), FMath::Min(LastTick, C.Now + Int(*HoldNow.Row, TEXT("hold"))));
		T->SetNumberField(TEXT("expiry"), FMath::Min(LastTick, C.Now + Int(*HoldNow.Row, TEXT("ttl"), 30000)));
		Table(C, TEXT("attempts")).SetObjectField(Key, T);
	}
	if (bBoth)
	{
		FRow& T = Ensure(Table(C, TEXT("attempts")), Key);
		T.SetStringField(TEXT("tap"), TapNow.Verb);
		T.SetStringField(TEXT("tap_stamp"), StampOf(*TapNow.Row));
		T.SetObjectField(TEXT("tap_deal"), DealOf(O, *TapNow.Row));
		if (const FRow* Given = Obj(A, TEXT("args"))) T.SetObjectField(TEXT("press_args"), Clone(*Given));
		if (bNeeded && !A.HasField(TEXT("tap_offer"))) T.SetStringField(TEXT("tap_refused"), TEXT("stale_offer"));
		else if (!TapQuote.IsEmpty() && TapQuote != QuoteFor(A, TEXT("tap"))) T.SetStringField(TEXT("tap_refused"), TEXT("quote_changed"));
	}
	Show(C, *ClaimAt(*C.Root, Key));
	return true;
}

/** Run the tap of a key that was let go early. T is the press, its hold is over. */
static bool ShortPress(FContext& C, const FRow& T, const FRow& A)
{
	const FObject O = Find(*C.Root, Str(T, TEXT("object")));
	FChoice F;
	F.Verb = Str(T, TEXT("tap"));
	F.Row = VerbOf(O, F.Verb);
	if (!F.Row) return C.Fail(TEXT("object_replaced"));
	auto Pinned = Clone(T);
	Pinned->SetStringField(TEXT("verb"), F.Verb);
	// A press of the first release has pinned neither rule. Its revision answers for both.
	Pinned->RemoveField(TEXT("stamp"));
	if (T.HasField(TEXT("tap_stamp"))) Pinned->SetStringField(TEXT("stamp"), Str(T, TEXT("tap_stamp")));
	if (const FRow* Deal = Obj(T, TEXT("tap_deal"))) Pinned->SetObjectField(TEXT("deal"), Clone(*Deal));
	// The stake of the hold is back already. The condition of the tap is asked as it is.
	for (const TCHAR* K : {TEXT("quote"), TEXT("refund")}) Pinned->RemoveField(K);
	if (const FString Why = Refuted(C, O, *F.Row, *Pinned, A); !Why.IsEmpty()) return C.Fail(Why);
	auto Args = Clone(A);
	if (!Args->HasField(TEXT("args")) && T.HasField(TEXT("press_args"))) Args->SetField(TEXT("args"), T.TryGetField(TEXT("press_args")));
	return Tap(C, O, F, *Args, Str(T, TEXT("attempt")), Str(*F.Row, TEXT("quote")));
}

static bool Input(FContext& C, const FRow& A)
{
	const FString Activation = Str(A, TEXT("activation")), Edge = Str(A, TEXT("edge"));
	if (!Id(Activation)) return C.Fail(TEXT("invalid_input"));
	if (Edge == TEXT("press")) return Press(C, A, Activation);
	FString Key;
	const FHeld Row = AttemptOf(*C.Root, C.Issuer, Activation, &Key);
	const FString Status = Row ? Str(*Row, TEXT("status")) : FString();
	if (!Row || !Bool(*Row, TEXT("key")) || (Status != TEXT("open") && Status != TEXT("pressed")) ||
		(Edge != TEXT("release") && Edge != TEXT("timer") && Edge != TEXT("cancel"))) return C.Fail(TEXT("closed_input"));
	if (C.Now >= Deadline(*Row)) return C.Fail(TEXT("stale_claim"));
	if (Edge == TEXT("cancel")) return End(C, Key, TEXT("cancelled"));
	const auto T = Clone(*Row);
	auto Args = Clone(A);
	Args->SetNumberField(TEXT("fence"), Int(*T, TEXT("fence")));
	if (C.Now >= Int(*T, TEXT("ready")))
	{
		if (Status == TEXT("pressed"))
			return Edge == TEXT("timer") ? C.Fail(Str(*T, TEXT("refused"), TEXT("resource_busy"))) : End(C, Key, TEXT("cancelled"), Str(*T, TEXT("refused")));
		if (Edge == TEXT("timer")) return Finish(C, Key, *Args);
		// No edge follows a release. What cannot be finished now ends here and gives everything back. Only when effects
		// have to be settled first the same release comes again.
		FString Refusal;
		if (C.Attempt([&] { return Finish(C, Key, *Args); }, Refusal)) return true;
		return IsNotNow(Refusal, true) ? C.Fail(Refusal) : End(C, Key, TEXT("cancelled"), Refusal);
	}
	if (Edge == TEXT("timer")) return C.Fail(TEXT("hold_incomplete"));
	FString Refusal = Str(*T, TEXT("tap_refused"));
	const bool bTry = Refusal.IsEmpty();
	T->RemoveField(TEXT("refused"));
	const auto Ended = Clone(*T);
	const FString Owed = Close(C, Key, *Ended, TEXT("cancelled"));
	if (T->HasField(TEXT("tap")))
	{
		if (bTry && C.Attempt([&] { return ShortPress(C, *T, *Args); }, Refusal))
		{
			// The tap may stand in a line now. The places of the hold are free all the same.
			CallNext(C);
			return C.Error.IsEmpty();
		}
		// The tap was not refused for good, or it may need the stake of the hold, which is on its way back.
		if (bTry) for (const FString& Why : {Refusal, Owed}) if (IsNotNow(Why, true)) return C.Fail(Why);
		Ended->SetStringField(TEXT("refused"), Refusal);
		Remember(C, *Ended);
	}
	Show(C, *Ended);
	if (!Owed.IsEmpty()) C.Output->SetStringField(TEXT("owed"), Owed);
	CallNext(C);
	return C.Error.IsEmpty();
}

// --- Sessions and handoffs

static bool Session(FContext& C, const FRow& A)
{
	FString Key;
	const FHeld T = Locate(C, A, Key);
	if (!T) return C.Fail(OutcomeOf(*C.Root, C.Issuer, Str(A, TEXT("attempt"))) ? TEXT("stale_session") : TEXT("unknown_attempt"));
	if (Str(*T, TEXT("status")) != TEXT("session") || Int(A, TEXT("fence")) != Int(*T, TEXT("fence")) || !OptionalFields(A, EJson::Boolean, {TEXT("close"), TEXT("expire")})) return C.Fail(TEXT("stale_session"));
	const bool bOwn = Str(*T, TEXT("holder")) == C.Issuer;
	if (C.Now >= Deadline(*T)) return Bool(A, TEXT("expire")) && (bOwn || !C.bResolvedIntent) ? End(C, Key, TEXT("expired")) : C.Fail(TEXT("expired_session"));
	if (Bool(A, TEXT("expire"))) return C.Fail(TEXT("stale_session"));
	if (!bOwn) return C.Fail(TEXT("wrong_holder"));
	if (Bool(A, TEXT("close"))) return End(C, Key, TEXT("closed"));
	const FObject O = Find(*C.Root, Str(*T, TEXT("object")));
	if (!Occupied(C, *T) || !SameUse(C, O, *T, A)) return C.Fail(TEXT("stale_session"));
	const FHeld V = VerbOf(O, Str(*T, TEXT("verb")));
	const FRow* Commands = Obj(*V, TEXT("session_actions"));
	const FRow* Inputs = Obj(*V, TEXT("session_inputs"));
	const FString Action = Str(A, TEXT("action"));
	if (!Commands || !Id(Action) || !Commands->HasField(Action) || Int(A, TEXT("sequence")) != Int(*T, TEXT("sequence")) + 1) return C.Fail(TEXT("invalid_followup"));
	auto Use = Clone(*T);
	PinPayees(*Use, O, *V);
	if (!TakeInputs(C, Inputs ? Obj(*Inputs, Action) : nullptr, A, *Use, true)) return false;
	Ensure(Table(C, TEXT("attempts")), Key).SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
	if (!Act(C, Arr(*Commands, Action), TermsOf(O, *Use))) return false;
	// The follow-up may have ended the session itself, for example by emptying a chest.
	const FHeld After = ClaimAt(*C.Root, Key);
	const FHeld Last = After ? After : OutcomeOf(*C.Root, C.Issuer, Str(*T, TEXT("attempt")));
	Show(C, Last ? *Last : *Use);
	return true;
}

/** Give a running session to another player, with a fresh fence and that player's own rights. */
static bool Transfer(FContext& C, const FRow& A)
{
	const FString To = Str(A, TEXT("to")), Attempt = Str(A, TEXT("attempt"));
	FString Key;
	const FHeld Row = AttemptOf(*C.Root, C.Issuer, Attempt, &Key);
	if (!Row) return Gone(C, A);
	if (Str(*Row, TEXT("status")) != TEXT("session") || Int(A, TEXT("fence")) != Int(*Row, TEXT("fence")) || !Occupied(C, *Row)) return C.Fail(TEXT("stale_session"));
	const FObject O = Find(*C.Root, Str(*Row, TEXT("object")));
	const FHeld V = VerbOf(O, Str(*Row, TEXT("verb")));
	if (!Bool(*V, TEXT("transferable")) || !Id(To) || To == C.Issuer || !OptionalIds(A, {TEXT("role")})) return C.Fail(TEXT("not_transferable"));
	// Each player chooses names alone. Only something that is still open under the same one is in the way.
	if (AttemptOf(*C.Root, To, Attempt)) return C.Fail(TEXT("duplicate_attempt"));
	const auto T = Clone(*Row);
	FRow Given;
	for (const TCHAR* K : {TEXT("part"), TEXT("slot")}) if (!Str(*T, K).IsEmpty()) Given.SetStringField(K, Str(*T, K));
	if (A.HasField(TEXT("role"))) Given.SetStringField(TEXT("role"), Str(A, TEXT("role")));
	{
		TGuardValue<FString> Next(C.Issuer, To);
		const FString Role = RoleOf(*O, Given, To);
		if (!Visible(*O, To) || (!Str(*V, TEXT("role")).IsEmpty() && Str(*V, TEXT("role")) != Role) || (V->HasField(TEXT("roles")) && !Listed(*V, TEXT("roles"), Role))) return C.Fail(TEXT("access_denied"));
		FRow Costs;
		if (const FString Why = PriceOf(*C.Root, O, *V, FOccupancy(C, To), Costs); !Why.IsEmpty()) return C.Fail(Why);
		T->SetStringField(TEXT("role"), Role);
		T->RemoveField(TEXT("role_named"));
		if (!Obj(*O, TEXT("audience")) && Given.HasField(TEXT("role"))) T->SetBoolField(TEXT("role_named"), true);
		FRow Receiver;
		Receiver.SetStringField(TEXT("holder"), To);
		for (const TCHAR* K : {TEXT("role"), TEXT("part"), TEXT("slot")}) if (!Str(*T, K).IsEmpty()) Receiver.SetStringField(K, Str(*T, K));
		if (Ask(C, O, *V, Receiver) != ETruth::Yes) return C.Fail(TEXT("verb_unavailable"));
	}
	const int64 Fence = NextFence(C);
	if (!Fence) return false;
	Table(C, TEXT("attempts")).RemoveField(Key);
	auto Former = Clone(*T);
	Former->SetStringField(TEXT("status"), TEXT("transferred"));
	Former->SetNumberField(TEXT("finished"), C.Now);
	Remember(C, *Former);
	T->SetStringField(TEXT("holder"), To);
	T->SetNumberField(TEXT("fence"), Fence);
	T->SetNumberField(TEXT("sequence"), 0);
	T->SetNumberField(TEXT("grant"), Grant(*O, To));
	// Whoever paid for the former player has nothing to do with the new one.
	for (const TCHAR* K : {TEXT("performer"), TEXT("assignment"), TEXT("assignment_mark"), TEXT("party"), TEXT("args"), TEXT("named")}) T->RemoveField(K);
	PinPayees(*T, O, *V);
	Table(C, TEXT("attempts")).SetObjectField(RowKey(To, Attempt), T);
	MoveSeats(C, Key, RowKey(To, Attempt));
	auto Event = Report(O, *T);
	Event->SetStringField(TEXT("before"), C.Issuer);
	C.EmitOwned(TEXT("interaction_transferred"), Event);
	Show(C, *T);
	return C.Error.IsEmpty();
}

/** Stop the clock of a hold or session whose verb allows a grace. */
static void Pause(FContext& C, const FString& Key, int64 Grace)
{
	FRow& T = Ensure(Table(C, TEXT("attempts")), Key);
	T.SetStringField(TEXT("was"), Str(T, TEXT("status")));
	T.SetStringField(TEXT("status"), TEXT("paused"));
	T.SetNumberField(TEXT("remaining"), FMath::Max<int64>(0, Int(T, TEXT("ready")) - C.Now));
	T.SetNumberField(TEXT("resume_by"), FMath::Min(Int(T, TEXT("expiry")), C.Now + Grace));
}

/** The grace of an attempt that may wait for its player, or zero. */
static int64 GraceOf(const FContext& C, const FRow& T)
{
	const FString Status = Str(T, TEXT("status"));
	const FObject O = Find(*C.Root, Str(T, TEXT("object")));
	const FHeld V = VerbOf(O, Str(T, TEXT("verb")));
	// Physical keys cannot remain held through a lost connection.
	if (!V || (Status == TEXT("open") && Bool(T, TEXT("key")))) return 0;
	const bool bFits = Status == TEXT("session") ? Occupied(C, T) : Status == TEXT("open") && Current(O, T) && Authorized(C, O, T);
	return bFits ? Int(*V, TEXT("grace")) : 0;
}

static bool Disconnect(FContext& C, const FRow& A)
{
	FString Key;
	const FHeld T = AttemptOf(*C.Root, C.Issuer, Str(A, TEXT("attempt")), &Key);
	if (!T || Int(*T, TEXT("fence")) != Int(A, TEXT("fence")) || C.Now >= Int(*T, TEXT("expiry")) || Str(*T, TEXT("status")) == TEXT("paused")) return C.Fail(TEXT("stale_claim"));
	if (const int64 Grace = GraceOf(C, *T))
	{
		Pause(C, Key, Grace);
		Show(C, *ClaimAt(*C.Root, Key));
		return true;
	}
	return End(C, Key, Str(*T, TEXT("status")) == TEXT("session") ? TEXT("closed") : TEXT("cancelled"));
}

/** A use that waited for a new session continues at the endpoint that the object has now. The new evidence proves it. */
static void Adopt(FRow& T, const FObject& O, const FRow& A)
{
	if (!O || !Bool(T, TEXT("reopened"))) return;
	T.RemoveField(TEXT("reopened"));
	T.SetNumberField(TEXT("binding"), Int(*O, TEXT("binding")));
	if (O.Shape->HasField(TEXT("parts"))) T.SetNumberField(TEXT("part_binding"), Int(A, TEXT("part_binding")));
}

static bool Resume(FContext& C, const FRow& A)
{
	FString Key;
	const FHeld Row = AttemptOf(*C.Root, C.Issuer, Str(A, TEXT("attempt")), &Key);
	if (!Row || Int(*Row, TEXT("fence")) != Int(A, TEXT("fence")) || Str(*Row, TEXT("status")) != TEXT("paused") || C.Now >= Deadline(*Row)) return C.Fail(TEXT("stale_claim"));
	const auto T = Clone(*Row);
	const FObject O = Find(*C.Root, Str(*T, TEXT("object")));
	const FHeld V = VerbOf(O, Str(*T, TEXT("verb")));
	const bool bSession = Str(*T, TEXT("was")) == TEXT("session");
	T->SetStringField(TEXT("status"), bSession ? TEXT("session") : TEXT("open"));
	for (const TCHAR* K : {TEXT("was"), TEXT("remaining"), TEXT("resume_by")}) T->RemoveField(K);
	const int64 Ready = C.Now + Int(*Row, TEXT("remaining"));
	Adopt(*T, O, A);
	if (!V || (bSession ? !Occupied(C, *T) || !SameUse(C, O, *T, A) : !Refuted(C, O, *V, *T, A).IsEmpty() || Ready >= Int(*T, TEXT("expiry")))) return C.Fail(TEXT("stale_offer"));
	const int64 Fence = NextFence(C);
	if (!Fence) return false;
	T->SetNumberField(TEXT("fence"), Fence);
	T->SetNumberField(TEXT("sequence"), 0);
	if (!bSession) T->SetNumberField(TEXT("ready"), Ready);
	if (const FString Now = Opening::Host(C); !Now.IsEmpty()) T->SetStringField(TEXT("session"), Now);
	Table(C, TEXT("attempts")).SetObjectField(Key, T);
	Show(C, *T);
	return true;
}

// The same attempt key owns admission across transport retries. The destination
// runs in this transaction and can fail without losing its pending reservation.
static bool Admit(FContext& C, const FRow& A)
{
	const FString Attempt = Str(A, TEXT("attempt"));
	FString Key;
	const FHeld Row = AttemptOf(*C.Root, C.Issuer, Attempt, &Key);
	const FHeld Known = Row ? Row : OutcomeOf(*C.Root, C.Issuer, Attempt);
	if (!Known || Int(*Known, TEXT("fence")) != Int(A, TEXT("fence")) || !Known->HasField(TEXT("destination")) || Str(*Known, TEXT("destination")) != Str(A, TEXT("destination"))) return C.Fail(TEXT("stale_claim"));
	if (!Disclosed(*C.Root, *Known, C.Issuer)) return C.Fail(TEXT("unknown_attempt"));
	if (!Row)
	{
		// The acknowledgement was lost. Repeat it without another fee.
		if (Str(*Known, TEXT("status")) != TEXT("admitted")) return C.Fail(TEXT("stale_claim"));
		Show(C, *Known);
		return true;
	}
	const auto T = Clone(*Row);
	const FObject O = Find(*C.Root, Str(*T, TEXT("object")));
	const FHeld V = VerbOf(O, Str(*T, TEXT("verb")));
	const FRow* Dest = V ? Obj(*V, TEXT("handoff")) : nullptr;
	Adopt(*T, O, A);
	// The use is done and paid. Whatever happened to the object since, the player still arrives.
	if (!Dest || Str(*T, TEXT("status")) != TEXT("handoff") || Str(*Dest, TEXT("destination")) != Str(*T, TEXT("destination")) || C.Now >= Deadline(*T) ||
		Int(*O, TEXT("generation")) != Int(*T, TEXT("generation")) || Int(*O, TEXT("binding")) != Int(*T, TEXT("binding")) || !SameUse(C, O, *T, A)) return C.Fail(TEXT("stale_claim"));
	PinPayees(*T, O, *V);
	T->SetStringField(TEXT("admission"), Attempt);
	Close(C, Key, *T, TEXT("admitted"));
	if (!Act(C, Arr(*Dest, TEXT("actions")), TermsOf(O, *T))) return false;
	C.EmitOwned(TEXT("interaction_admitted"), Report(O, *T));
	Show(C, *T);
	CallNext(C);
	return C.Error.IsEmpty();
}

/** Death, travel or a lost connection: end or pause everything that one player has open. */
static bool Leave(FContext& C, const FRow& A)
{
	const FString Holder = Str(A, TEXT("holder"), C.Issuer);
	const int64 Limit = Positive(A, TEXT("limit"), 16, 32);
	if (Holder != C.Issuer && !Trusted(C)) return C.Fail(TEXT("private"));
	if (!Limit || !Id(Holder) || !OptionalFields(A, EJson::Boolean, {TEXT("pause")})) return C.Fail(TEXT("invalid_leave"));
	const FRow* Rows = Family(*C.Root, TEXT("attempts"));
	TArray<FString> Names;
	if (Rows) for (const FString& Key : SortedKeys(*Rows)) if (const FRow& T = *Obj(*Rows, Key); Str(T, TEXT("holder")) == Holder && Live(T)) Names.Add(Key);
	int64 Closed = 0, Paused = 0, Left = 0;
	for (const FString& Key : Names)
	{
		const auto T = Clone(*ClaimAt(*C.Root, Key));
		if (Str(*T, TEXT("status")) == TEXT("paused") && Bool(A, TEXT("pause"))) continue;
		if (Closed + Paused >= Limit) { ++Left; continue; }
		if (const int64 Grace = Bool(A, TEXT("pause")) && C.Now < Deadline(*T) ? GraceOf(C, *T) : 0) { Pause(C, Key, Grace); ++Paused; continue; }
		Close(C, Key, *T, C.Now >= Deadline(*T) ? TEXT("expired") : Str(*T, TEXT("status")) == TEXT("session") ? TEXT("closed") : TEXT("cancelled"));
		++Closed;
	}
	CallNext(C);
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("closed"), Closed);
	C.Output->SetNumberField(TEXT("paused"), Paused);
	C.Output->SetNumberField(TEXT("left"), Left);
	return C.Error.IsEmpty();
}

// --- Work that becomes due by itself

/** Try a refund again, or drop it. */
static bool Refund(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("owed"));
	const FHeld Row = Hold(Family(*C.Root, TEXT("owed")), Key);
	const bool bForfeit = Bool(A, TEXT("forfeit"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("forfeit")})) return C.Fail(TEXT("invalid_refund"));
	if (!Row || (!Trusted(C) && Str(*Row, TEXT("holder")) != C.Issuer)) return C.Fail(TEXT("unknown_refund"));
	if (bForfeit && !Trusted(C)) return C.Fail(TEXT("host_only"));
	Table(C, TEXT("owed")).RemoveField(Key);
	if (bForfeit) return true;
	{
		TGuardValue<FString> Holder(C.Issuer, Str(*Row, TEXT("holder")));
		if (!Act(C, Arr(*Row, TEXT("refund")), FTerms())) return false;
	}
	auto Event = MakeShared<FRow>();
	for (const TCHAR* K : {TEXT("holder"), TEXT("attempt"), TEXT("object"), TEXT("verb")}) Event->SetStringField(K, Str(*Row, K));
	Event->SetStringField(TEXT("owed"), Key);
	C.EmitOwned(TEXT("interaction_refund_paid"), Event);
	return C.Error.IsEmpty();
}

static const TCHAR* const DueKinds[] = {TEXT("attempts"), TEXT("timers"), TEXT("owed")};

/** Since when a row needs the alarm, or -1. */
static int64 DueAt(const TCHAR* Kind, const FRow& T)
{
	const int64 Retry = Int(T, TEXT("retry_at"), -1);
	if (Bool(T, TEXT("held")) || (Kind[0] == TEXT('a') && !Live(T))) return -1;
	return Kind[0] == TEXT('a') ? FMath::Max(Deadline(T), Retry) : Kind[0] == TEXT('t') ? Int(T, TEXT("at"), -1) : Retry;
}

int64 NextDue(const FRow& Root, int64)
{
	// Rows of the first release have waited since ever, and a line since a place became free.
	int64 First = Outdated(Root) ? 0 : HasLine(Root) ? Int(*Obj(Root, TEXT("interactions")), TEXT("turn")) : -1;
	for (const TCHAR* Kind : DueKinds)
		if (const FRow* Rows = Family(Root, Kind))
			for (const auto& Pair : Rows->Values)
				if (const FRow* T = AsRow(Pair.Value)) if (const int64 At = DueAt(Kind, *T); At >= 0 && (First < 0 || At < First)) First = At;
	return First;
}

/** Try a failed timer or refund later and later, then leave it to the host. */
static void SetAside(FContext& C, const TCHAR* Table_, const FString& Key, const TCHAR* When, const FString& Reason)
{
	const FRow* Rows = Family(*C.Root, Table_);
	if (!Rows || !Obj(*Rows, Key)) return;
	FRow& Row = Ensure(Table(C, Table_), Key);
	const int64 Tries = Int(Row, TEXT("tries")) + 1;
	Row.SetStringField(TEXT("reason"), Reason);
	Row.SetNumberField(TEXT("tries"), Tries);
	Row.SetNumberField(When, Later(C.Now, Tries));
	if (Tries < MaxTries) return;
	Row.SetBoolField(TEXT("held"), true);
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("kind"), Table_);
	Event->SetStringField(TEXT("record"), Key);
	Event->SetStringField(TEXT("object"), Str(Row, TEXT("object"), Key));
	if (Row.HasField(TEXT("holder"))) Event->SetStringField(TEXT("holder"), Str(Row, TEXT("holder")));
	Event->SetStringField(TEXT("reason"), Reason);
	C.EmitOwned(TEXT("interaction_stalled"), Event);
}

static bool Recover(FContext& C, const FRow& A)
{
	const int64 Limit = Positive(A, TEXT("limit"), 8, 32);
	if (!Trusted(C) || !Limit) return C.Fail(TEXT("invalid_recovery"));
	struct FDue { int64 At; const TCHAR* Kind; FString Key; };
	TArray<FDue> Work;
	int64 Room = Limit;
	if (Outdated(*C.Root)) Modernize(C, Room);
	for (const TCHAR* Kind : DueKinds)
		if (const FRow* Rows = Family(*C.Root, Kind))
			for (const auto& Pair : Rows->Values) if (const FRow* T = AsRow(Pair.Value)) if (const int64 At = DueAt(Kind, *T); At >= 0) Work.Add({At, Kind, FString(*Pair.Key)});
	Work.Sort([](const FDue& L, const FDue& R)
	{
		if (L.At != R.At) return L.At < R.At;
		const int32 Order = FCString::Strcmp(L.Kind, R.Kind);
		return Order ? Order < 0 : L.Key.Compare(R.Key, ESearchCase::CaseSensitive) < 0;
	});
	int64 Visited = 0, Expired = 0, Tried = 0, Blocked = 0, Waiting = 0;
	for (const FDue& Due : Work)
	{
		if (Visited >= Limit || Waiting >= 32) break;
		++Visited;
		if (Due.At > C.Now) continue;
		// Earlier work of this page may have ended the claim, or started this timer anew.
		if (const FHeld Entry = Hold(Family(*C.Root, Due.Kind), Due.Key); !Entry || DueAt(Due.Kind, *Entry) != Due.At) continue;
		FString Refusal;
		const TCHAR First = Due.Kind[0];
		const bool bAlone = !Tried++ && C.Events.IsEmpty();
		const bool bDone = C.Attempt([&]
		{
			if (First == TEXT('t')) return Ring(C, Due.Key);
			if (First == TEXT('o')) { FRow Again; Again.SetStringField(TEXT("owed"), Due.Key); return Refund(C, Again); }
			const auto T = Clone(*ClaimAt(*C.Root, Due.Key));
			const FString Owed = Close(C, Due.Key, *T, T->HasField(TEXT("void")) ? TEXT("cancelled") : TEXT("expired"));
			Blocked += !Owed.IsEmpty() && !IsNotNow(Owed, false);
			return C.Error.IsEmpty();
		}, Refusal);
		if (!bDone && IsNotNow(Refusal, bAlone))
		{
			--Visited;
			if (PageFull(Refusal)) break;
			// Effects have to be settled first. This entry stays as it is, and the ones behind it do not wait.
			++Waiting;
			continue;
		}
		if (bDone) { Expired += First == TEXT('a'); continue; }
		++Blocked;
		// One refusal is a matter of its row alone. Everybody else gets what is due.
		SetAside(C, Due.Kind, Due.Key, First == TEXT('t') ? TEXT("at") : TEXT("retry_at"), Refusal);
		// A refund that only had to wait before is really refused now.
		if (First == TEXT('o')) if (const FHeld Row = Hold(Family(*C.Root, TEXT("owed")), Due.Key); Row && Int(*Row, TEXT("tries")) == 1) TellOwed(C, Due.Key, *Row);
	}
	const int64 Since = HasLine(*C.Root) ? Int(*Obj(*C.Root, TEXT("interactions")), TEXT("turn")) : -1;
	if (Since >= 0) C.State(TEXT("interactions")).RemoveField(TEXT("turn"));
	CallNext(C);
	if (Since >= 0 && HasLine(*C.Root)) C.State(TEXT("interactions")).SetNumberField(TEXT("turn"), Since);
	const int64 Next = NextDue(*C.Root, C.Now);
	int64 Pending = 0;
	if (const FRow* Rows = Family(*C.Root, TEXT("attempts"))) for (const auto& Pair : Rows->Values) Pending += Live(*AsRow(Pair.Value));
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("visited"), Visited);
	C.Output->SetNumberField(TEXT("expired"), Expired);
	C.Output->SetNumberField(TEXT("pending"), Pending);
	C.Output->SetNumberField(TEXT("blocked"), Blocked);
	C.Output->SetBoolField(TEXT("more"), Next >= 0 && Next <= C.Now);
	return C.Error.IsEmpty();
}

// --- Older saves, a new session and old records

bool Outdated(const FRow& Root)
{
	for (const TCHAR* Name : {TEXT("bank"), TEXT("activations"), TEXT("contributions"), TEXT("pending")})
		if (const FRow* Rows = Family(Root, Name); Rows && Rows->Values.Num()) return true;
	return false;
}

bool Modernize(FContext& C, int64& Budget)
{
	const FRow* Rows = Family(*C.Root, TEXT("attempts"));
	TArray<FString> Attempts = Rows ? SortedKeys(*Rows) : TArray<FString>();
	// The latest answers of a player are the ones to keep.
	if (Rows) Attempts.StableSort([Rows](const FString& L, const FString& R) { return Int(*Obj(*Rows, L), TEXT("finished")) < Int(*Obj(*Rows, R), TEXT("finished")); });
	for (const FString& Key : Attempts)
	{
		if (Key.Contains(TEXT("/"))) continue;
		if (Budget-- <= 0) return true;
		const FHeld T = Hold(Family(*C.Root, TEXT("attempts")), Key);
		if (T && !Live(*T)) Remember(C, *T);
		if (T && Live(*T))
		{
			auto Row = Translated(*C.Root, Key, *T);
			const FRow* Bank = Family(*C.Root, TEXT("bank"));
			const FRow* Leases = Bank ? Obj(*Bank, TEXT("leases")) : nullptr;
			const FRow* Lease = Leases ? Obj(*Leases, Key) : nullptr;
			if (Lease && Obj(*Lease, TEXT("costs"))) Row->SetObjectField(TEXT("costs"), Clone(*Obj(*Lease, TEXT("costs"))));
			if (const TArray<FValue> Stake = StakeOf(C, *T); Stake.Num()) Row->SetArrayField(TEXT("refund"), Stake);
			Table(C, TEXT("attempts")).SetObjectField(RowKey(Str(*T, TEXT("holder")), Str(*T, TEXT("attempt"), Key)), Row);
		}
		Table(C, TEXT("attempts")).RemoveField(Key);
	}
	const FRow* Bank = Family(*C.Root, TEXT("bank"));
	const FRow* Buckets = Bank ? Obj(*Bank, TEXT("buckets")) : nullptr;
	const FRow* Objects = Family(*C.Root, TEXT("instances"));
	const TArray<FString> Places = Buckets ? SortedKeys(*Buckets) : TArray<FString>();
	const TArray<FString> Names = Objects ? SortedKeys(*Objects) : TArray<FString>();
	const TSet<FString> Living(Names);
	for (const FString& Key : Names)
	{
		const FRow* O = Obj(*Family(*C.Root, TEXT("instances")), Key);
		if (!O || O->HasField(TEXT("capacity")) || O->HasField(TEXT("definition")) || (Bool(*O, TEXT("removed")) && O->HasField(TEXT("closed_at")))) continue;
		if (Budget-- <= 0) return true;
		if (!Bool(*O, TEXT("removed"))) { Edit(C, Key); continue; }
		auto Mark = MakeShared<FRow>();
		for (const TCHAR* Field : {TEXT("object"), TEXT("generation"), TEXT("binding"), TEXT("revision"), TEXT("removed")}) if (O->HasField(Field)) Mark->SetField(Field, O->TryGetField(Field));
		Mark->SetNumberField(TEXT("closed_at"), C.Now);
		MoveUsage(C, Key, *O);
		Table(C, TEXT("instances")).SetObjectField(Key, Mark);
	}
	for (const FString& Name : Places)
	{
		const FRow* Shared = Family(*C.Root, TEXT("resources"));
		if (Living.Contains(Name) || (Shared && Shared->HasField(Name))) continue;
		if (Budget-- <= 0) return true;
		auto Row = Clone(*Obj(*Obj(*Family(*C.Root, TEXT("bank")), TEXT("buckets")), Name));
		Row->RemoveField(TEXT("used"));
		Table(C, TEXT("resources")).SetObjectField(Name, Row);
	}
	// The counter goes on where the first release stopped. Nothing else of the old rows is needed.
	FRow& State = C.State(TEXT("interactions"));
	if (const FRow* Last = Obj(State, TEXT("bank"))) State.SetNumberField(TEXT("fence"), FMath::Max(Int(State, TEXT("fence")), Int(*Last, TEXT("sequence"))));
	for (const TCHAR* Name : {TEXT("bank"), TEXT("activations"), TEXT("contributions"), TEXT("pending")}) State.RemoveField(Name);
	return false;
}

void Open(FContext& C, int64& Budget, bool& bMore)
{
	if (Outdated(*C.Root) && Modernize(C, Budget)) { bMore = true; return; }
	const FString Now = Opening::Host(C);
	// The host of an earlier session is gone and with it every pressed key and every live endpoint. New definitions
	// during play open the world again as well, but then everybody is still here.
	const bool bNewHost = Opening::IsNewHost(C);
	const FRow* Rows = bNewHost ? Family(*C.Root, TEXT("attempts")) : nullptr;
	const TArray<FString> Names = Rows ? SortedKeys(*Rows) : TArray<FString>();
	for (const FString& Key : Names)
	{
		const FHeld Row = Hold(Family(*C.Root, TEXT("attempts")), Key);
		if (!Row || Str(*Row, TEXT("session")) == Now) continue;
		if (Budget-- <= 0) { bMore = true; return; }
		const FString Status = Str(*Row, TEXT("status"));
		FString Refusal, Owed;
		const bool bDone = C.Attempt([&]
		{
			// A destination still has to acknowledge a handoff, and a paused use waits for its player.
			const int64 Grace = Status == TEXT("open") || Status == TEXT("session") ? GraceOf(C, *Row) : 0;
			if (Grace) Pause(C, Key, Grace);
			if (Grace || Status == TEXT("handoff") || Status == TEXT("paused"))
			{
				FRow& T = Ensure(Table(C, TEXT("attempts")), Key);
				T.SetStringField(TEXT("session"), Now);
				// Its endpoint is gone with the old host. The player comes back through a new one.
				T.SetBoolField(TEXT("reopened"), true);
				T.RemoveField(TEXT("part_binding"));
				return true;
			}
			const auto T = Clone(*Row);
			Owed = Close(C, Key, *T, Status == TEXT("session") ? TEXT("closed") : TEXT("cancelled"));
			return C.Error.IsEmpty();
		}, Refusal);
		// The first wake pays what had no room here. The opening itself never waits for effects: they are settled after it.
		if (PageFull(bDone ? Owed : Refusal)) { bMore = true; return; }
		if (bDone) continue;
		Opening::Report(C, TEXT("attempts/") + Key, Refusal);
	}
	const FRow* Providers = bNewHost ? Family(*C.Root, TEXT("providers")) : nullptr;
	const TArray<FString> Ends = Providers ? SortedKeys(*Providers) : TArray<FString>();
	for (const FString& Provider : Ends)
	{
		const FRow* All = Family(*C.Root, TEXT("providers"));
		const FValue Owner = All ? All->TryGetField(Provider) : FValue();
		if (!Owner) continue;
		if (Budget-- <= 0) { bMore = true; return; }
		const FString Object = Owner->Type == EJson::String ? Owner->AsString() : Str(*Owner->AsObject(), TEXT("object"));
		if (Find(*C.Root, Object)) DetachParts(C, Object);
		if (const FRow* Left = Family(*C.Root, TEXT("providers")); Left && Left->HasField(Provider)) Table(C, TEXT("providers")).RemoveField(Provider);
	}
	const FRow* Groups = bNewHost ? Family(*C.Root, TEXT("groups")) : nullptr;
	const TArray<FString> Circles = Groups ? SortedKeys(*Groups) : TArray<FString>();
	for (const FString& Key : Circles)
	{
		const FRow& G = *Obj(*Family(*C.Root, TEXT("groups")), Key);
		if (Str(G, TEXT("on_open")) != TEXT("reset") || (!G.HasField(TEXT("members")) && !G.HasField(TEXT("tail")))) continue;
		if (Budget-- <= 0) { bMore = true; return; }
		FRow& Next = Ensure(Table(C, TEXT("groups")), Key);
		for (const TCHAR* Field : {TEXT("members"), TEXT("tail")}) Next.RemoveField(Field);
	}
	// What waits for the host is part of the report. Nothing is lost and nothing keeps the world closed.
	for (const TCHAR* Kind : {TEXT("owed"), TEXT("timers")})
		if (const FRow* Held = Family(*C.Root, Kind))
			for (const FString& Key : SortedKeys(*Held)) if (const FRow& T = *Obj(*Held, Key); Bool(T, TEXT("held"))) Opening::Report(C, FString(Kind) + TEXT("/") + Key, Str(T, TEXT("reason")));
	if (const FRow* Objects = Family(*C.Root, TEXT("instances")))
		for (const FString& Key : SortedKeys(*Objects))
			if (const FObject O = Find(*C.Root, Key); O.Row && !Bool(*O, TEXT("removed")) && (!O || !Known(O))) Opening::Report(C, TEXT("instances/") + Key, O ? TEXT("unmapped_state") : TEXT("missing_definition"));
}

void Prune(FContext& C, int64 Before, Retention::FBudget& Budget)
{
	const FString Feature = TEXT("interactions");
	const FRow* Objects = Family(*C.Root, TEXT("instances"));
	TSet<FString> Dropped;
	if (Objects) for (const auto& Pair : Objects->Values) if (Bool(*AsRow(Pair.Value), TEXT("removed")) && Retention::Ended(*AsRow(Pair.Value), Before)) Dropped.Add(FString(*Pair.Key));
	Retention::Drop(C, Feature, TEXT("outcomes"), Budget, [&](const FString&, const FRow& Row) { return Retention::Ended(Row, Before); });
	Retention::Drop(C, Feature, TEXT("usage"), Budget, [&](const FString& Key, const FRow& Row)
	{
		// A lifetime limit stays as long as its object can come back under the same name.
		TArray<FString> Parts;
		Key.ParseIntoArray(Parts, TEXT("/"));
		if (Parts.Num() > 1 && Parts[0] == TEXT("forever")) return Dropped.Contains(Parts[1]);
		if (Parts.Num() == 5 && Parts[2] == TEXT("object") && Dropped.Contains(Parts[3])) return true;
		if (Int(Row, TEXT("next")) >= Before) return false;
		if (!Row.HasField(TEXT("count"))) return true;
		if (Row.HasField(TEXT("calendar")))
		{
			const FRow* Rules = Obj(*C.Root, TEXT("rules"));
			const FRow* All = Rules ? Obj(*Rules, TEXT("calendars")) : nullptr;
			const FRow* Calendar = All ? Obj(*All, Str(Row, TEXT("calendar"))) : nullptr;
			return Calendar && Row.HasField(TEXT("until")) && Int(Row, TEXT("until")) <= Int(*Calendar, TEXT("cursor"));
		}
		return Row.HasField(TEXT("until")) && Int(Row, TEXT("until")) < Before;
	});
	Retention::Drop(C, Feature, TEXT("groups"), Budget, [&](const FString&, const FRow& Row) { return Retention::Ended(Row, Before, TEXT("used_at")) && !Counts(C, Row); });
	Retention::Drop(C, Feature, TEXT("instances"), Budget, [&](const FString& Key, const FRow&) { return Dropped.Contains(Key); });
}

void RegisterUses()
{
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_begin"), &Begin, TEXT("attempt:id verb:id object:id generation:int binding:int revision:int offer:id? quote:text? role:id? part:id? slot:id? provider:id? part_binding:int? performer:id? assignment:id? party:id? payer:id? recipient:id? args:object? wait:bool? rank:int? verified:bool? reachable:bool? sight:bool? route:bool? > attempt:id object:id verb:id status:id fence:int start:int ready:int? expiry:int ahead:int?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_commit"), &Commit, TEXT("attempt:id fence:int success:bool? object:id? verb:id? generation:int? binding:int? revision:int? offer:id? quote:text? role:id? part:id? slot:id? provider:id? part_binding:int? performer:id? assignment:id? party:id? payer:id? recipient:id? args:object? verified:bool? reachable:bool? sight:bool? route:bool? > attempt:id object:id verb:id status:id result:id cycle:int won:bool fence:int finished:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_cancel"), &Cancel, TEXT("attempt:id fence:int > attempt:id object:id verb:id status:id owed:text?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_expire"), &Expire, TEXT("attempt:id fence:int > attempt:id object:id verb:id status:id owed:text?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_renew"), &Renew, TEXT("attempt:id fence:int sequence:int ttl:count object:id? verb:id? generation:int? binding:int? revision:int? quote:text? role:id? part:id? slot:id? provider:id? part_binding:int? performer:id? assignment:id? verified:bool? reachable:bool? sight:bool? route:bool? > attempt:id status:id expiry:int sequence:int fence:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_input"), &Input, TEXT("activation:id edge:press|release|timer|cancel tap:id? hold:id? tap_offer:text? hold_offer:text? tap_quote:text? hold_quote:text? object:id? generation:int? binding:int? revision:int? quote:text? role:id? part:id? slot:id? provider:id? part_binding:int? performer:id? assignment:id? party:id? payer:id? recipient:id? args:object? success:bool? wait:bool? rank:int? verified:bool? reachable:bool? sight:bool? route:bool? > attempt:id object:id verb:id status:id fence:int refused:text? owed:text? ahead:int?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_session"), &Session, TEXT("attempt:id fence:int sequence:int? action:id? args:object? close:bool? expire:bool? object:id? verb:id? generation:int? binding:int? revision:int? quote:text? role:id? part:id? slot:id? provider:id? part_binding:int? performer:id? assignment:id? verified:bool? reachable:bool? sight:bool? route:bool? > attempt:id object:id verb:id status:id fence:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_transfer"), &Transfer, TEXT("attempt:id fence:int to:id role:id? > attempt:id object:id verb:id status:id fence:int expiry:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_disconnect"), &Disconnect, TEXT("attempt:id fence:int > attempt:id object:id verb:id status:id resume_by:int? owed:text?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_resume"), &Resume, TEXT("attempt:id fence:int object:id? verb:id? generation:int? binding:int? revision:int? quote:text? role:id? part:id? slot:id? provider:id? part_binding:int? performer:id? assignment:id? verified:bool? reachable:bool? sight:bool? route:bool? > attempt:id object:id verb:id status:id fence:int expiry:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_admit"), &Admit, TEXT("attempt:id fence:int destination:id object:id? verb:id? generation:int? binding:int? revision:int? quote:text? role:id? part:id? slot:id? provider:id? part_binding:int? performer:id? assignment:id? verified:bool? reachable:bool? sight:bool? route:bool? > attempt:id object:id verb:id status:id destination:id admission:id"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_leave"), &Leave, TEXT("holder:id? pause:bool? limit:count? > closed:int paused:int left:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_refund"), &Refund, TEXT("owed:text forfeit:bool?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_recover"), &Recover, TEXT("host limit:count? > visited:int expired:int pending:int blocked:int more:bool"));
}
}
