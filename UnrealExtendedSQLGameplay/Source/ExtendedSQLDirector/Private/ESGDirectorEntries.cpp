// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorState.h"

namespace ESG::Director
{
// All spatial answers are captured by the host. An unloaded ground candidate
// can only hold spacing temporarily. Activation always needs current evidence.
static bool Safe(const FRow& Site, const FString& Kind, bool bHold = false)
{
	if (!Bool(Site,TEXT("safe")) || !OptionalFields(Site,EJson::Boolean,{TEXT("occupied"),TEXT("forbidden"),TEXT("in_range"),
		TEXT("protected"),TEXT("loaded"),TEXT("terrain"),TEXT("reachable"),TEXT("clear")}) ||
		Bool(Site,TEXT("occupied")) || Bool(Site,TEXT("forbidden")) || Bool(Site,TEXT("protected")) ||
		!Bool(Site,TEXT("in_range"),true)) return false;
	if (Kind == TEXT("logical")) return true;
	if (!Bool(Site,TEXT("loaded"))) return bHold && Kind == TEXT("ground") && Site.HasField(TEXT("loaded"));
	return (Kind == TEXT("air") || Bool(Site,TEXT("terrain"))) && Bool(Site,TEXT("reachable")) && Bool(Site,TEXT("clear"));
}

static bool Available(const FRow& Claims, const FRow& Space, const FString& Site, const FRow& Facts, const FString& Entry)
{
	auto Free = [&](const FString& Slot){ const FString Key = Place(Space,Slot); return !Claims.HasField(Key) || Str(Claims,Key) == Entry; };
	if (!Free(Site)) return false;
	for (const auto& Cell : Arr(Facts,TEXT("cells"))) if (!Free(Cell->AsString())) return false;
	return true;
}

static void Claim(FContext& C, const FRow& E, bool bRelease)
{
	if (bRelease && Bool(E,TEXT("released"))) return;
	const FString Key = Str(E,TEXT("entry"));
	TArray<FString> Slots = {Str(E,TEXT("destination"))};
	for (const auto& Cell : Arr(E,TEXT("cells"))) Slots.Add(Cell->AsString());
	auto& Claims = Edit(C,TEXT("destinations"));
	for (const FString& Slot : Slots)
	{
		const FString Name = Place(E,Slot);
		if (!bRelease) Claims.SetStringField(Name,Key);
		else if (Str(Claims,Name) == Key) Claims.RemoveField(Name);
	}
}

static bool HoldsPlace(const FRow& Root, const FRow& E)
{
	if (Bool(E,TEXT("released"))) return true;
	const auto& Claims = Bank(Root,TEXT("destinations"));
	const FString Key = Str(E,TEXT("entry"));
	if (Str(Claims,Place(E,Str(E,TEXT("destination")))) != Key) return false;
	for (const auto& Cell : Arr(E,TEXT("cells"))) if (Str(Claims,Place(E,Cell->AsString())) != Key) return false;
	return true;
}

// A harvested place stays empty, for good or until it grows back.
static bool IsSpent(const FRow* Spent, const FString& Site, int64 Now)
{
	const auto V = Spent ? Spent->TryGetField(Site) : nullptr;
	return V && (V->Type != EJson::Object || Now < Int(*V->AsObject(),TEXT("until"),MAX_int64));
}

bool Candidate(FContext& C, const FRow& A, const FString& Entry, FRow& Answer)
{
	const FString Kind = Str(A,TEXT("kind"),TEXT("logical"));
	const auto* Sites = Obj(A,TEXT("sites"));
	const int64 Budget = Positive(A,TEXT("checks"),128,128);
	if (!Sites || !OptionalIds(A,{TEXT("kind")}) || !Budget ||
		(Kind != TEXT("logical") && Kind != TEXT("ground") && Kind != TEXT("air")) ||
		!OptionalFields(A,EJson::Array,{TEXT("fallback")}) || Arr(A,TEXT("fallback")).Num() > 7 ||
		!OptionalIntegers(A,{TEXT("hold_ms")},1,60000)) return C.Fail(TEXT("invalid_query"));
	TArray<const FRow*> Stages{Sites};
	for (const auto& V : Arr(A,TEXT("fallback")))
	{
		if (!AsRow(V)) return C.Fail(TEXT("invalid_query"));
		Stages.Add(AsRow(V));
	}
	TSet<FString> Seen;
	for (const auto* Stage : Stages)
	{
		for (const auto& Pair : Stage->Values)
		{
			if (Seen.Contains(FString(*Pair.Key))) return C.Fail(TEXT("fallback_cycle"));
			Seen.Add(FString(*Pair.Key));
			const auto* Facts = AsRow(Pair.Value);
			if (Seen.Num() > 128 || !Id(FString(*Pair.Key)) || !Facts || !OptionalIntegers(*Facts,{TEXT("score")}) ||
				!IdList(*Facts,TEXT("cells")) || Arr(*Facts,TEXT("cells")).Num() > 32 || !OptionalIds(*Facts,{TEXT("kind")}))
				return C.Fail(TEXT("invalid_query"));
		}
	}
	const auto& Claims = Bank(*C.Root,TEXT("destinations"));
	const auto* Source = Find(*C.Root,TEXT("sources"),Str(A,TEXT("source")));
	const auto* Spent = Source ? Obj(*Source,TEXT("spent")) : nullptr;
	FRow Space;
	if (Source && DefinitionOf(*Source).HasField(TEXT("space"))) Space.SetStringField(TEXT("space"),Str(DefinitionOf(*Source),TEXT("space")));
	Answer.SetStringField(TEXT("kind"),Kind);
	int32 Checked = 0;
	for (const auto* Stage : Stages)
	{
		auto Keys = SortedKeys(*Stage);
		Keys.Sort([&](const FString& L, const FString& R)
		{
			const int64 Left = Int(*Obj(*Stage,L),TEXT("score")), Right = Int(*Obj(*Stage,R),TEXT("score"));
			return Left == Right ? L.Compare(R,ESearchCase::CaseSensitive) < 0 : Left > Right;
		});
		for (const auto& Site : Keys)
		{
			if (Checked >= Budget) { Answer.SetBoolField(TEXT("exhausted"),true); return true; }
			const auto& Facts = *Obj(*Stage,Site);
			Answer.SetNumberField(TEXT("checked"),++Checked);
			const bool bHold = Kind == TEXT("ground") && A.HasField(TEXT("hold_ms")) && !Bool(Facts,TEXT("loaded"));
			if (IsSpent(Spent,Site,C.Now) || Str(Facts,TEXT("kind"),Kind) != Kind || !Available(Claims,Space,Site,Facts,Entry) || !Safe(Facts,Kind,bHold)) continue;
			if (bHold)
			{
				if (C.Now > MaxTick-Int(A,TEXT("hold_ms"))) return C.Fail(TEXT("invalid_deadline"));
				Answer.SetNumberField(TEXT("until"),C.Now+Int(A,TEXT("hold_ms")));
			}
			Answer.SetStringField(TEXT("destination"),Site);
			Answer.SetArrayField(TEXT("cells"),Arr(Facts,TEXT("cells")));
			Answer.SetBoolField(TEXT("value"),true);
			return true;
		}
	}
	return true;
}

static bool Query(FContext& C, const FRow& A)
{
	const auto* S = Find(*C.Root,TEXT("sources"),Str(A,TEXT("source")));
	if (S && IsGuest(C) && Str(DefinitionOf(*S),TEXT("visible")) == TEXT("host")) return C.Fail(TEXT("private"));
	C.Output->SetBoolField(TEXT("value"),false);
	return Candidate(C,A,FString(),*C.Output);
}

TSharedRef<FRow> Report(const FContext& C, const FRow& E, const TCHAR* Reason)
{
	auto Out = MakeShared<FRow>();
	for (const TCHAR* K : {TEXT("entry"),TEXT("life"),TEXT("source"),TEXT("subject"),TEXT("participant"),TEXT("group"),TEXT("state"),TEXT("quantity"),TEXT("generation"),TEXT("delivery"),TEXT("revision"),
		TEXT("destination"),TEXT("space"),TEXT("binding"),TEXT("binding_generation"),TEXT("outcome"),TEXT("by"),TEXT("rewarded"),TEXT("fire"),TEXT("cause"),TEXT("member"),TEXT("ready")})
		if (const auto V = E.TryGetField(K); V && !(V->Type == EJson::String && V->AsString().IsEmpty())) Out->SetField(K,V);
	Out->SetStringField(TEXT("scope"),C.Scope);
	Out->SetStringField(TEXT("request"),C.Request);
	if (Reason) Out->SetStringField(TEXT("reason"),Reason);
	return Out;
}

// An entry without costs belongs to a dimension without a limit. It has no charge.
static int64 Charge(FContext& C, const FString& Entry, const FString& Holder, const FRow& Costs)
{
	return Costs.Values.IsEmpty() ? 1 : Allocation::Reserve(Edit(C,TEXT("population")),Entry,Holder,MaxTick,Costs);
}
static bool Discharge(FContext& C, const FRow& E)
{
	const auto* Costs = Obj(E,TEXT("costs"));
	return !Costs || Costs->Values.IsEmpty() ||
		Allocation::Release(Edit(C,TEXT("population")),Str(E,TEXT("entry")),Str(E,TEXT("source")),Int(E,TEXT("fence"))) || C.Fail(TEXT("stale_charge"));
}
// Hand a charge to another source at another price. Only what it costs more has to fit under the limits.
static int64 Exchange(FContext& C, const FRow& E, const FString& Receiver, const FRow& Costs)
{
	const FString Key = Str(E,TEXT("entry"));
	const auto Old = Clone(*Obj(E,TEXT("costs")));
	if (Costs.Values.Num() > 64) return 0;
	{
		const auto& Seen = Bank(*C.Root,TEXT("population"));
		if (Old->Values.Num() && !Allocation::Matches(Allocation::Lease(Seen,Key),Str(E,TEXT("source")),Int(E,TEXT("fence")))) return 0;
		for (const auto& Pair : Costs.Values)
		{
			const auto* B = Allocation::BucketOf(Seen,FString(*Pair.Key));
			const int64 Units = Positive(Costs,FString(*Pair.Key)), More = Units-Int(*Old,FString(*Pair.Key));
			if (!B || !Units || (More > 0 && More > Int(*B,TEXT("capacity"))-Int(*B,TEXT("used")))) { C.Where = Pair.Key; return 0; }
		}
	}
	auto& All = Edit(C,TEXT("population"));
	const int64 Fence = Int(All,TEXT("sequence"))+1;
	if (Fence > MaxTick) return 0;
	auto Move = [&](const FRow& Part, int64 Sign)
	{
		for (const auto& Pair : Part.Values)
		{
			auto& B = Ensure(Ensure(All,TEXT("buckets")),FString(*Pair.Key));
			B.SetNumberField(TEXT("used"),Int(B,TEXT("used")) + Sign*Int(Part,FString(*Pair.Key)));
		}
	};
	Move(*Old,-1);
	Move(Costs,1);
	All.SetNumberField(TEXT("sequence"),Fence);
	auto& Leases = Ensure(All,TEXT("leases"));
	if (Costs.Values.IsEmpty()) { Leases.RemoveField(Key); return Fence; }
	auto& Lease = Ensure(Leases,Key);
	Lease.SetStringField(TEXT("holder"),Receiver);
	Lease.SetNumberField(TEXT("until"),MaxTick);
	Lease.SetNumberField(TEXT("fence"),Fence);
	Lease.SetObjectField(TEXT("costs"),Clone(Costs));
	return Fence;
}

bool ReserveOne(FContext& C, const FRow& A, const FString& Group)
{
	const FString Key = Str(A,TEXT("entry")), Owner = Str(A,TEXT("source")), Fire = Str(A,TEXT("fire"));
	const auto* S = Find(*C.Root,TEXT("sources"),Owner);
	if (!Id(Key) || Find(*C.Root,TEXT("entries"),Key) || !S) return C.Fail(TEXT("entry_conflict"));
	if (!Current(C,*S,A)) return false;
	if (!OpenAt(*S,C.Now) || Int(A,TEXT("revision")) != Int(*S,TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	if (Bool(*S,TEXT("reconciling"))) return C.Fail(TEXT("unresolved"));
	if (!SameRoster(C,*S)) return false;
	if (!Positive(A,TEXT("quantity"),1)) return C.Fail(TEXT("invalid_quantity"));
	const FString Subject = Str(A,TEXT("subject"));
	const FRow Free;
	const auto* Costs = A.HasField(TEXT("costs")) ? Obj(A,TEXT("costs")) : &Free;
	if (!Costs || !Id(Subject) || !OptionalIds(A,{TEXT("participant"),TEXT("fire"),TEXT("member")}) || !OptionalIntegers(A,{TEXT("ahead"),TEXT("stays")},1,MAX_int32) ||
		!OptionalFields(A,EJson::Number,{TEXT("load")}) || Num(A,TEXT("load")) < 0) return C.Fail(TEXT("bad_plan"));
	auto E = MakeShared<FRow>();
	if (!Fire.IsEmpty())
	{
		const auto* Warnings = Obj(*S,TEXT("warnings"));
		const auto* W = Warnings ? Obj(*Warnings,Fire) : nullptr;
		if (!W || C.Now < Int(*W,TEXT("due"))) return C.Fail(TEXT("not_due"));
		E->SetObjectField(TEXT("warning"),Clone(*W));
		E->SetStringField(TEXT("fire"),Fire);
		if (const auto* Context = Obj(*W,TEXT("context"))) E->SetStringField(TEXT("cause"),Str(*Context,TEXT("occurrence")));
	}
	if (!Candidate(C,A,Key,*E)) return false;
	if (!E->HasField(TEXT("destination"))) return C.Fail(TEXT("no_safe_destination"));
	const FString Space = Str(DefinitionOf(*S),TEXT("space"));
	const int64 Revision = Int(*S,TEXT("revision"));
	const int64 Fence = Charge(C,Key,Owner,*Costs);
	if (!Fence) return Refuse(C,TEXT("capacity_exceeded"),TightLimit(Bank(*C.Root,TEXT("population")),*Costs));
	if (!Fire.IsEmpty()) Ensure(Edit(C,TEXT("sources"),Owner),TEXT("warnings")).RemoveField(Fire);
	E->SetStringField(TEXT("entry"),Key);
	// The name of an enemy comes back, this one never does.
	E->SetStringField(TEXT("life"),TEXT("life_") + LexToString(NextNumber(C)));
	E->SetStringField(TEXT("source"),Owner);
	E->SetStringField(TEXT("subject"),Subject);
	E->SetNumberField(TEXT("quantity"),Int(A,TEXT("quantity"),1));
	E->SetStringField(TEXT("participant"),Str(A,TEXT("participant")));
	E->SetStringField(TEXT("state"),TEXT("pending"));
	E->SetNumberField(TEXT("generation"),1);
	E->SetNumberField(TEXT("delivery"),1);
	E->SetNumberField(TEXT("revision"),Revision);
	E->SetNumberField(TEXT("fence"),Fence);
	E->SetNumberField(TEXT("at"),C.Now);
	E->SetObjectField(TEXT("costs"),Clone(*Costs));
	if (!Space.IsEmpty()) E->SetStringField(TEXT("space"),Space);
	// It is announced now and may appear then. "stays" counts from the moment in which it stands.
	if (A.HasField(TEXT("ahead"))) E->SetNumberField(TEXT("ready"),C.Now+Int(A,TEXT("ahead")));
	for (const TCHAR* K : {TEXT("member"),TEXT("load"),TEXT("stays")}) if (const auto V = A.TryGetField(K)) E->SetField(K,V);
	for (const TCHAR* K : {TEXT("value"),TEXT("checked")}) E->RemoveField(K);
	if (!Group.IsEmpty()) E->SetStringField(TEXT("group"),Group);
	Claim(C,*E,false);
	Edit(C,TEXT("entries")).SetObjectField(Key,E);
	C.EmitOwned(TEXT("encounter_planned"),Report(C,*E));
	C.Output = Clone(*E);
	return C.Error.IsEmpty();
}

static bool Reserve(FContext& C, const FRow& A) { return HostOnly(C) && ReserveOne(C,A,{}); }

const FRow* MembersOf(const FRow& Group)
{
	// An earlier release saved the members as the row itself.
	const auto* Members = Obj(Group,TEXT("members"));
	return Members ? Members : &Group;
}
static void ShowGroup(FContext& C, const FString& Group)
{
	const auto& Row = *Find(*C.Root,TEXT("groups"),Group);
	C.Output = Clone(*MembersOf(Row));
	C.Output->SetObjectField(TEXT("members"),Clone(*MembersOf(Row)));
	if (Row.HasField(TEXT("left_out"))) C.Output->SetField(TEXT("left_out"),Row.TryGetField(TEXT("left_out")));
}

// The required members come together or not at all. The others join in their authored order while there is room.
static bool ReserveGroup(FContext& C, const FRow& A)
{
	const FString Group = Str(A,TEXT("group"));
	const auto Members = Arr(A,TEXT("members"));
	const int64 Minimum = Positive(A,TEXT("minimum"),1,32);
	if (!HostOnly(C)) return false;
	if (!Id(Group) || !Id(Str(A,TEXT("source"))) || !Positive(A,TEXT("revision")) || Find(*C.Root,TEXT("groups"),Group) || Members.IsEmpty() || Members.Num() > 32 || !Minimum) return C.Fail(TEXT("invalid_group"));
	auto Joined = MakeShared<FRow>(), Left = MakeShared<FRow>();
	bool bFire = A.HasField(TEXT("fire"));
	for (const bool bOptional : {false,true})
		for (const auto& V : Members)
		{
			const auto* Row = AsRow(V);
			if (!Row || Row->HasField(TEXT("fire")) || !OptionalFields(*Row,EJson::Boolean,{TEXT("optional")})) return C.Fail(TEXT("invalid_member"));
			if (Bool(*Row,TEXT("optional")) != bOptional) continue;
			auto Member = Clone(*Row);
			for (const TCHAR* Field : {TEXT("source"),TEXT("revision"),TEXT("session"),TEXT("participant")})
				if (A.HasField(Field)) Member->SetField(Field,A.TryGetField(Field));
			if (bFire) Member->SetField(TEXT("fire"),A.TryGetField(TEXT("fire")));
			const FString Key = Str(*Member,TEXT("entry"));
			if (!bOptional) { if (!ReserveOne(C,*Member,Group)) return false; }
			else
			{
				FString Refusal;
				if (!C.Attempt([&]{ return ReserveOne(C,*Member,Group); },Refusal))
				{
					// Only a missing place is a reason to go without a member. A wrong plan stays wrong.
					if (Refusal != TEXT("no_safe_destination") && Refusal != TEXT("capacity_exceeded")) return C.Fail(Refusal);
					Left->SetStringField(Key,Refusal);
					continue;
				}
			}
			bFire = false;
			Joined->SetStringField(Key,Str(*C.Output,TEXT("destination")));
		}
	if (Joined->Values.Num() < Minimum) return C.Fail(TEXT("group_too_small"));
	auto& Row = Edit(C,TEXT("groups"),Group);
	Row.SetObjectField(TEXT("members"),Joined);
	Row.SetStringField(TEXT("source"),Str(A,TEXT("source")));
	Row.SetNumberField(TEXT("at"),C.Now);
	if (Left->Values.Num()) Row.SetObjectField(TEXT("left_out"),Left);
	ShowGroup(C,Group);
	return true;
}

void SettleSource(FContext& C, const FString& Source)
{
	const auto* Known = Find(*C.Root,TEXT("sources"),Source);
	if (!Known || !Is(*Known,TEXT("draining"))) return;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
		if (const auto* E = AsRow(Pair.Value); E && Says(*E,TEXTVIEW("source"),Source) && !Is(*E,TEXT("retired"))) return;
	auto& S = Edit(C,TEXT("sources"),Source);
	S.SetStringField(TEXT("state"),TEXT("closed"));
	S.SetNumberField(TEXT("closed_at"),C.Now);
	for (const TCHAR* K : {TEXT("reconciling"),TEXT("resting"),TEXT("rotation"),TEXT("ending")}) S.RemoveField(K);
	FRow Result;
	Result.SetStringField(TEXT("source"),Source);
	Result.SetStringField(TEXT("scope"),C.Scope);
	Result.SetNumberField(TEXT("revision"),Int(S,TEXT("revision")));
	Result.SetNumberField(TEXT("fires"),Int(S,TEXT("fires")));
	if (S.HasField(TEXT("dropped"))) Result.SetNumberField(TEXT("dropped"),Int(S,TEXT("dropped")));
	Result.SetStringField(TEXT("reason"),Bool(S,TEXT("expired")) ? TEXT("expired") : TEXT("stopped"));
	C.Emit(TEXT("encounter_settled"),Result);
}

// The last member closes its group, a reused actor keeps only its generation.
static void Leave(FContext& C, const FString& Entry, const FString& Group, const FString& Binding, bool bForget)
{
	if (bForget) Edit(C,TEXT("entries")).RemoveField(Entry);
	if (!Binding.IsEmpty())
		if (const auto* Life = Find(*C.Root,TEXT("bindings"),Binding); Life && Str(*Life,TEXT("entry")) == Entry) Edit(C,TEXT("bindings"),Binding).SetNumberField(TEXT("closed_at"),C.Now);
	const auto* Row = Group.IsEmpty() ? nullptr : Find(*C.Root,TEXT("groups"),Group);
	if (!Row) return;
	for (const auto& Pair : MembersOf(*Row)->Values)
		if (const auto* E = Find(*C.Root,TEXT("entries"),FString(*Pair.Key)); E && !Is(*E,TEXT("retired"))) return;
	if (bForget)
	{
		Edit(C,TEXT("groups")).RemoveField(Group);
		if (Find(*C.Root,TEXT("rosters"),Group)) Edit(C,TEXT("rosters")).RemoveField(Group);
		return;
	}
	auto& Closed = Edit(C,TEXT("groups"),Group);
	if (!Closed.HasField(TEXT("members")))
	{
		const auto Old = Clone(Closed);
		Closed.Values.Reset();
		Closed.SetObjectField(TEXT("members"),Old);
	}
	Closed.SetNumberField(TEXT("closed_at"),C.Now);
	if (Find(*C.Root,TEXT("rosters"),Group)) Edit(C,TEXT("rosters"),Group).SetNumberField(TEXT("closed_at"),C.Now);
}

static bool Forgets(const FRow& Root, const FString& Source)
{
	const auto* S = Find(Root,TEXT("sources"),Source);
	return !S || Str(DefinitionOf(*S),TEXT("keep")) == TEXT("none");
}

/** Pay what an entry has earned. A refusal keeps the debt and its reason, the entry itself is over in any case. Ending
 * says that the entry is over in this moment, so a reward that only has to wait is left to the next tick. */
static bool Owe(FContext& C, const FString& Entry, bool bAlone, bool bEnding = false)
{
	const auto E = Clone(*Find(*C.Root,TEXT("entries"),Entry));
	const auto* Owed = Obj(*E,TEXT("owed"));
	if (!Owed) return C.Fail(TEXT("nothing_owed"));
	const FString Occurrence = TEXT("director|") + Entry + TEXT("|") + (E->HasField(TEXT("life")) ? Str(*E,TEXT("life")) + TEXT("|") : FString()) + Str(*E,TEXT("outcome"));
	FString Refusal;
	if (C.Attempt([&]
	{
		// A roll or a note under a name that was used before gives nothing. That is no payment.
		TGuardValue<bool> Mark(C.bRepeated,false);
		return RunSteps(C,Arr(*Owed,TEXT("actions")),*Obj(*Owed,TEXT("names")),Occurrence,Str(*Owed,TEXT("issuer"))) && (!C.bRepeated || C.Fail(TEXT("duplicate_grant")));
	},Refusal))
	{
		// The reward may have run anything, also what removes this record.
		if (!Find(*C.Root,TEXT("entries"),Entry)) return true;
		auto& Row = Edit(C,TEXT("entries"),Entry);
		Row.RemoveField(TEXT("owed"));
		Row.SetBoolField(TEXT("rewarded"),true);
		return true;
	}
	const bool bWaits = IsNotNow(Refusal,bAlone);
	if (bWaits && !bEnding) return C.Fail(Refusal);
	auto& Debt = Ensure(Edit(C,TEXT("entries"),Entry),TEXT("owed"));
	if (bWaits)
	{
		// A preview has another word for effects that come first.
		Debt.SetStringField(TEXT("reason"),Refusal == TEXT("pending_ticks") ? FString(TEXT("alarm_first")) : Refusal);
		Debt.SetNumberField(TEXT("retry_at"),C.Now);
		return true;
	}
	const int64 Tries = Int(Debt,TEXT("tries"))+1;
	Debt.SetNumberField(TEXT("tries"),Tries);
	Debt.SetStringField(TEXT("reason"),Refusal);
	if (Tries < MaxTries) Debt.SetNumberField(TEXT("retry_at"),Later(C.Now,Tries));
	else { Debt.RemoveField(TEXT("retry_at")); Debt.SetBoolField(TEXT("held"),true); }
	if (Tries > 1 && Tries < MaxTries) return true;
	auto Event = Report(C,*E,*Refusal);
	Event->SetNumberField(TEXT("tries"),Tries);
	C.EmitOwned(TEXT("encounter_stuck"),Event);
	return C.Error.IsEmpty();
}

bool Finish(FContext& C, const FString& Entry, const FString& Outcome, const TCHAR* Reason, const FString& By)
{
	if (!Id(Outcome) || (!By.IsEmpty() && !Id(By))) return C.Fail(TEXT("invalid_outcome"));
	const auto E = Clone(*Find(*C.Root,TEXT("entries"),Entry));
	const FString Owner = Str(*E,TEXT("source")), Home = Str(*E,TEXT("home"),Owner);
	const auto* S = Find(*C.Root,TEXT("sources"),Owner);
	if (!S) return C.Fail(TEXT("orphaned_entry"));
	const bool bLive = Is(*E,TEXT("live"));
	const auto* Rewards = Obj(DefinitionOf(*S),TEXT("rewards"));
	const bool bPays = bLive && Rewards && Rewards->HasField(Outcome) && Outcome != TEXT("cancelled") && Outcome != TEXT("expired");
	const TArray<FValue> Steps = bPays ? Arr(*Rewards,Outcome) : TArray<FValue>();
	if (!Is(*E,TEXT("away")))
	{
		if (!Discharge(C,*E)) return false;
		Claim(C,*E,true);
	}
	// A place belongs to the source that it was taken from, even if another one has taken over the subject. It grows back
	// after its time. Without one only a habitat remembers what is gone.
	if (const auto* H = Find(*C.Root,TEXT("sources"),Home); bLive && H && Outcome == TEXT("harvested"))
		if (const int64 Respawn = Int(DefinitionOf(*H),TEXT("respawn")); Respawn || Str(*H,TEXT("lifetime")) == TEXT("rebuildable"))
		{
			auto& Mark = Ensure(Ensure(Edit(C,TEXT("sources"),Home),TEXT("spent")),Str(*E,TEXT("destination")));
			Mark.SetStringField(TEXT("entry"),Entry);
			if (Respawn) Mark.SetNumberField(TEXT("until"),C.Now+Respawn);
		}
	// An entry of an earlier release has no life of its own yet, and its reward may ask for it.
	const FString Life = bPays && !E->HasField(TEXT("life")) ? TEXT("life_") + LexToString(NextNumber(C)) : FString();
	{
		auto& Row = Edit(C,TEXT("entries"),Entry);
		if (!Life.IsEmpty()) Row.SetStringField(TEXT("life"),Life);
		Row.SetStringField(TEXT("state"),TEXT("retired"));
		Row.SetStringField(TEXT("outcome"),Outcome);
		Row.SetNumberField(TEXT("ended"),C.Now);
		if (!By.IsEmpty()) Row.SetStringField(TEXT("by"),By);
		if (bPays)
		{
			auto Names = Report(C,Row,Reason);
			if (By.IsEmpty()) Names->SetStringField(TEXT("by"),C.Issuer);
			const auto* Warning = Obj(Row,TEXT("warning"));
			const auto* Context = Warning ? Obj(*Warning,TEXT("context")) : nullptr;
			if (const auto* Payload = Context ? Obj(*Context,TEXT("payload")) : nullptr)
				for (const auto& Pair : Payload->Values) if (!Names->HasField(Pair.Key)) Names->SetField(Pair.Key,Pair.Value);
			auto& Owed = Ensure(Row,TEXT("owed"));
			Owed.SetArrayField(TEXT("actions"),Steps);
			Owed.SetObjectField(TEXT("names"),Clone(*Names));
			Owed.SetStringField(TEXT("issuer"),By.IsEmpty() ? C.Issuer : By);
		}
		for (const TCHAR* K : {TEXT("warning"),TEXT("cells"),TEXT("costs"),TEXT("fence"),TEXT("until"),TEXT("exhausted"),TEXT("released"),TEXT("cleanup_required")}) Row.RemoveField(K);
	}
	// Whatever is wrong with the reward, the entry is over. What does not fit into this plan is paid later.
	if (bPays && !Owe(C,Entry,false,true)) return false;
	const auto* After = Find(*C.Root,TEXT("entries"),Entry);
	if (!After) return C.Fail(TEXT("stale_entry"));
	const auto& Done = *After;
	auto Event = Report(C,Done,Reason);
	const bool bOwed = Done.HasField(TEXT("owed"));
	if (bOwed) Event->SetBoolField(TEXT("owed"),true);
	const auto Shown = Clone(Done);
	if (const auto* Owed = Obj(*Shown,TEXT("owed")))
	{
		const FString Why = Str(*Owed,TEXT("reason"));
		Shown->SetStringField(TEXT("owed"),Why);
	}
	C.EmitOwned(TEXT("entry_retired"),Event);
	Leave(C,Entry,Str(*E,TEXT("group")),Str(*E,TEXT("binding")),!bOwed && Forgets(*C.Root,Owner));
	SettleSource(C,Owner);
	C.Output = Shown;
	return C.Error.IsEmpty();
}

bool PayEntry(FContext& C, const FString& Entry, bool bForfeit, bool bAlone)
{
	const auto E = Clone(*Find(*C.Root,TEXT("entries"),Entry));
	if (bForfeit)
	{
		auto& Row = Edit(C,TEXT("entries"),Entry);
		Row.RemoveField(TEXT("owed"));
		Row.SetBoolField(TEXT("forfeited"),true);
	}
	else if (!Owe(C,Entry,bAlone)) return false;
	const auto* Row = Find(*C.Root,TEXT("entries"),Entry);
	if (!Row || Row->HasField(TEXT("owed"))) return true;
	C.EmitOwned(TEXT("entry_rewarded"),Report(C,*Row,bForfeit ? TEXT("forfeited") : nullptr));
	if (Forgets(*C.Root,Str(*E,TEXT("source")))) Leave(C,Entry,Str(*E,TEXT("group")),Str(*E,TEXT("binding")),true);
	return C.Error.IsEmpty();
}

// The host pays an owed reward now, for example after making room, or writes it off.
static bool Pay(FContext& C, const FRow& A)
{
	const FString Entry = Str(A,TEXT("entry"));
	if (!HostOnly(C)) return false;
	const auto* E = Find(*C.Root,TEXT("entries"),Entry);
	if (!E || !Obj(*E,TEXT("owed"))) return C.Fail(TEXT("nothing_owed"));
	if (!PayEntry(C,Entry,Bool(A,TEXT("forfeit")),true)) return false;
	const auto* Row = Find(*C.Root,TEXT("entries"),Entry);
	const auto* Owed = Row ? Obj(*Row,TEXT("owed")) : nullptr;
	C.Output = MakeShared<FRow>();
	C.Output->SetBoolField(TEXT("value"),!Owed);
	if (Owed) C.Output->SetStringField(TEXT("reason"),Str(*Owed,TEXT("reason")));
	return true;
}

bool ExpireHold(FContext& C, const FString& Entry)
{
	const FString Group = Str(*Find(*C.Root,TEXT("entries"),Entry),TEXT("group"));
	const auto* Row = Group.IsEmpty() ? nullptr : Find(*C.Root,TEXT("groups"),Group);
	const auto Keys = Row ? SortedKeys(*MembersOf(*Row)) : TArray<FString>{Entry};
	TSharedPtr<FRow> Shown;
	for (const FString& Member : Keys)
	{
		const auto* E = Find(*C.Root,TEXT("entries"),Member);
		if (!E || !Is(*E,TEXT("pending"))) continue;
		if (!Finish(C,Member,TEXT("expired"),TEXT("hold_expired"))) return false;
		if (Member == Entry) Shown = C.Output;
	}
	if (Shown) C.Output = Shown.ToSharedRef();
	return true;
}

static bool Expire(FContext& C, const FRow& A)
{
	const FString Key = Str(A,TEXT("entry"));
	if (!HostOnly(C)) return false;
	const auto* E = Find(*C.Root,TEXT("entries"),Key);
	if (!E || !Is(*E,TEXT("pending")) || Str(*E,TEXT("source")) != Str(A,TEXT("source")) || Int(A,TEXT("generation")) != Int(*E,TEXT("generation")) ||
		Int(A,TEXT("delivery")) != Int(*E,TEXT("delivery")) || Int(*E,TEXT("until"),MAX_int64) > C.Now) return C.Fail(TEXT("not_due"));
	return SameSession(C,*Find(*C.Root,TEXT("sources"),Str(*E,TEXT("source"))),A) && ExpireHold(C,Key);
}

enum class EBind { Realize, Replace, Cleanup };

static bool Bind(FContext& C, const FString& Entry, const FRow& A, EBind Mode)
{
	const FString Binding = Str(A,TEXT("binding"));
	const int64 Generation = Int(A,TEXT("binding_generation"),A.HasField(TEXT("binding_generation")) ? -1 : 1);
	if (!Id(Binding) || Generation < 1) return C.Fail(TEXT("unsafe_binding"));
	const auto* Life = Find(*C.Root,TEXT("bindings"),Binding);
	const FString Holder = Life ? Str(*Life,TEXT("entry")) : FString();
	const auto* Previous = Holder.IsEmpty() ? nullptr : Find(*C.Root,TEXT("entries"),Holder);
	if ((Previous && !(Mode == EBind::Replace && Holder == Entry) && (Is(*Previous,TEXT("live")) || Bool(*Previous,TEXT("cleanup_required"))) && Str(*Previous,TEXT("binding")) == Binding) ||
		(Life && Generation <= Int(*Life,TEXT("generation")))) return C.Fail(TEXT("stale_binding"));
	{
		auto& Row = Edit(C,TEXT("bindings"),Binding);
		Row.SetNumberField(TEXT("generation"),Generation);
		Row.SetStringField(TEXT("entry"),Entry);
		Row.RemoveField(TEXT("closed_at"));
	}
	auto& E = Edit(C,TEXT("entries"),Entry);
	E.SetStringField(TEXT("binding"),Binding);
	E.SetNumberField(TEXT("binding_generation"),Generation);
	E.RemoveField(TEXT("until"));
	if (Mode == EBind::Cleanup)
	{
		// The old session's staging object exists. Keep both fences until
		// the provider verifies its removal, without realizing a new wave.
		E.SetBoolField(TEXT("cleanup_required"),true);
		return true;
	}
	E.SetStringField(TEXT("state"),TEXT("live"));
	if (Mode == EBind::Realize)
	{
		E.SetNumberField(TEXT("since"),C.Now);
		// The subject walks away from its marker, so the marker may be used again.
		if (Str(DefinitionOf(*Find(*C.Root,TEXT("sources"),Str(E,TEXT("source")))),TEXT("place")) == TEXT("release"))
		{
			Claim(C,E,true);
			E.SetBoolField(TEXT("released"),true);
		}
	}
	C.EmitOwned(Mode == EBind::Replace ? TEXT("entry_rebound") : TEXT("entry_realized"),Report(C,E));
	return C.Error.IsEmpty();
}

enum class EChange { Redirect, Confirm, Transfer, Retire, Dispatch, Reconcile, Park, Wake, Rebind };

static bool Change(FContext& C, const FRow& A, EChange Kind, const FString& Group = {})
{
	const FString Key = Str(A,TEXT("entry")), Owner = Str(A,TEXT("source"));
	if (!HostOnly(C)) return false;
	const auto* Known = Find(*C.Root,TEXT("entries"),Key);
	if (!Known) return C.Fail(TEXT("unknown_entry"));
	// The values before the change. Every branch looks the row up again when it writes.
	const auto E = Clone(*Known);
	const int64 Generation = Int(*E,TEXT("generation"));
	const FString State = Str(*E,TEXT("state"));
	if (Owner != Str(*E,TEXT("source")) || Int(A,TEXT("generation")) != Generation || State == TEXT("retired") ||
		Int(A,TEXT("delivery")) != Int(*E,TEXT("delivery"))) return C.Fail(TEXT("stale_entry"));
	const auto S = Clone(*Find(*C.Root,TEXT("sources"),Owner));
	if (!Current(C,*S,A)) return false;
	if (State != TEXT("away") && !HoldsPlace(*C.Root,*E)) return C.Fail(TEXT("lost_destination"));
	const FString Site = Str(*E,TEXT("destination")), Terrain = Str(*E,TEXT("kind"),TEXT("logical"));
	const bool bOpen = OpenAt(*S,C.Now), bFlight = State == TEXT("dispatching") || State == TEXT("unresolved");
	if (State == TEXT("live") && Kind != EChange::Rebind && ((A.HasField(TEXT("binding")) && Str(A,TEXT("binding")) != Str(*E,TEXT("binding"))) ||
		(A.HasField(TEXT("binding_generation")) && Int(A,TEXT("binding_generation")) != Int(*E,TEXT("binding_generation"))))) return C.Fail(TEXT("stale_binding"));
	if (bFlight && Kind != EChange::Reconcile && !(Kind == EChange::Confirm && State == TEXT("dispatching"))) return C.Fail(TEXT("unresolved"));
	if ((State == TEXT("pending") || State == TEXT("dispatching")) && E->HasField(TEXT("group")) && Kind != EChange::Redirect && Kind != EChange::Reconcile && !Says(*E,TEXTVIEW("group"),Group))
		return C.Fail(TEXT("group_required"));
	auto Row = [&]() -> FRow& { return Edit(C,TEXT("entries"),Key); };
	auto Tell = [&](const TCHAR* Event) { C.EmitOwned(Event,Report(C,*Find(*C.Root,TEXT("entries"),Key))); };
	auto FreeActor = [&](const FString& Binding) { if (Find(*C.Root,TEXT("bindings"),Binding)) Edit(C,TEXT("bindings"),Binding).SetNumberField(TEXT("closed_at"),C.Now); };
	if (Kind == EChange::Rebind)
	{
		if (State != TEXT("live") || !Id(Str(A,TEXT("evidence"))) || !Positive(A,TEXT("binding_generation")) ||
			Str(A,TEXT("previous")) != Str(*E,TEXT("binding")) || Int(A,TEXT("previous_generation")) != Int(*E,TEXT("binding_generation")) ||
			Str(A,TEXT("destination")) != Site || !Safe(A,Terrain)) return C.Fail(TEXT("stale_binding"));
		Row().SetStringField(TEXT("evidence"),Str(A,TEXT("evidence")));
		if (!Bind(C,Key,A,EBind::Replace)) return false;
		if (const FString Old = Str(*E,TEXT("binding")); Old != Str(A,TEXT("binding"))) FreeActor(Old);
	}
	else if (Kind == EChange::Retire) return Finish(C,Key,Str(A,TEXT("outcome")),nullptr,Str(A,TEXT("by")));
	else if (Kind == EChange::Transfer)
	{
		const FString Receiver = Str(A,TEXT("receiver"));
		const auto* Target = Find(*C.Root,TEXT("sources"),Receiver);
		const auto* Costs = Obj(A,TEXT("costs"));
		if (State != TEXT("live") || Receiver == Owner || !Target || !OpenAt(*Target,C.Now) || !Costs || !Bool(A,TEXT("accepted")) || Resting(*Target) ||
			(Target->HasField(TEXT("session")) && Str(*Target,TEXT("session")) != Str(A,TEXT("receiver_session"))) ||
			(A.HasField(TEXT("receiver_revision")) && Int(A,TEXT("receiver_revision")) != Int(*Target,TEXT("revision")))) return C.Fail(TEXT("transfer_denied"));
		const int64 Fence = Exchange(C,*E,Receiver,*Costs);
		if (!Fence) return C.Fail(TEXT("capacity_exceeded"));
		auto& Now = Row();
		if (!Now.HasField(TEXT("home"))) Now.SetStringField(TEXT("home"),Owner);
		Now.SetStringField(TEXT("source"),Receiver);
		Now.SetNumberField(TEXT("generation"),Generation+1);
		Now.SetNumberField(TEXT("fence"),Fence);
		Now.SetObjectField(TEXT("costs"),Clone(*Costs));
		auto Event = Report(C,Now);
		Event->SetStringField(TEXT("from"),Owner);
		C.EmitOwned(TEXT("entry_transferred"),Event);
		SettleSource(C,Owner);
	}
	else if (Kind == EChange::Park)
	{
		if (!bOpen || State != TEXT("live") || Str(*S,TEXT("lifetime")) != TEXT("rebuildable")) return C.Fail(TEXT("cannot_park"));
		if (!Discharge(C,*E)) return false;
		Claim(C,*E,true);
		FreeActor(Str(*E,TEXT("binding")));
		auto& Now = Row();
		Now.SetStringField(TEXT("state"),TEXT("away"));
		Now.SetNumberField(TEXT("generation"),Generation+1);
		for (const TCHAR* K : {TEXT("binding"),TEXT("binding_generation"),TEXT("group"),TEXT("released")}) Now.RemoveField(K);
		Tell(TEXT("entry_parked"));
	}
	else if (Kind == EChange::Redirect || Kind == EChange::Wake)
	{
		const bool bWake = Kind == EChange::Wake;
		if (!bOpen || State != (bWake ? TEXT("away") : TEXT("pending"))) return C.Fail(TEXT("not_pending"));
		if (bWake && Bool(*S,TEXT("reconciling"))) return C.Fail(TEXT("unresolved"));
		// The deadline owns its tick. What is over cannot be saved by another place.
		if (!bWake && C.Now >= Int(*E,TEXT("until"),MAX_int64)) return C.Fail(TEXT("hold_expired"));
		auto Search = Clone(A);
		Search->SetStringField(TEXT("kind"),Terrain);
		FRow Answer;
		if (!Candidate(C,*Search,Key,Answer)) return false;
		if (!Answer.HasField(TEXT("destination"))) return C.Fail(TEXT("no_safe_destination"));
		int64 Fence = Int(*E,TEXT("fence"));
		if (!bWake) Claim(C,*E,true);
		else if (Fence = Charge(C,Key,Owner,*Obj(*E,TEXT("costs"))); !Fence) return Refuse(C,TEXT("capacity_exceeded"),TightLimit(Bank(*C.Root,TEXT("population")),*Obj(*E,TEXT("costs"))));
		auto& Now = Row();
		Now.SetNumberField(TEXT("fence"),Fence);
		Now.SetStringField(TEXT("state"),TEXT("pending"));
		Now.SetStringField(TEXT("destination"),Str(Answer,TEXT("destination")));
		Now.SetArrayField(TEXT("cells"),Arr(Answer,TEXT("cells")));
		Now.RemoveField(TEXT("until"));
		if (Answer.HasField(TEXT("until"))) Now.SetNumberField(TEXT("until"),Int(Answer,TEXT("until")));
		Now.SetNumberField(TEXT("delivery"),Int(*E,TEXT("delivery"))+1);
		Claim(C,Now,false);
		if (const FString Joined = Str(*E,TEXT("group")); !Joined.IsEmpty() && Find(*C.Root,TEXT("groups"),Joined))
		{
			auto& G = Edit(C,TEXT("groups"),Joined);
			(G.HasField(TEXT("members")) ? Ensure(G,TEXT("members")) : G).SetStringField(Key,Str(Answer,TEXT("destination")));
		}
		Tell(TEXT("encounter_planned"));
	}
	else
	{
		const bool bLookup = Kind == EChange::Reconcile;
		if (bLookup && (!bFlight || !Id(Str(A,TEXT("evidence"))))) return C.Fail(TEXT("invalid_lookup"));
		if (!bLookup && ((!bOpen && !bFlight) || (State != TEXT("pending") && State != TEXT("dispatching")))) return C.Fail(TEXT("not_pending"));
		if (!bLookup && C.Now < Int(*E,TEXT("ready"))) return C.Fail(TEXT("not_due"));
		const FString Found = bLookup ? Str(A,TEXT("result")) : FString(TEXT("found"));
		if (bLookup) Row().SetStringField(TEXT("evidence"),Str(A,TEXT("evidence")));
		const bool bCleanup = bLookup && Bool(*S,TEXT("expired")), bStaged = Bool(*E,TEXT("cleanup_required"));
		if (bStaged && Found != TEXT("unknown") && (Str(A,TEXT("binding")) != Str(*E,TEXT("binding")) ||
			Int(A,TEXT("binding_generation")) != Int(*E,TEXT("binding_generation")))) return C.Fail(TEXT("stale_binding"));
		TSharedPtr<FRow> Ended;
		if (Found == TEXT("unknown")) Row().SetStringField(TEXT("state"),TEXT("unresolved"));
		else if (Found == TEXT("missing"))
		{
			if (bCleanup || !bOpen)
			{
				if (!Finish(C,Key,bCleanup ? TEXT("expired") : TEXT("cancelled"),TEXT("not_found"))) return false;
				Ended = C.Output;
			}
			else
			{
				auto& Now = Row();
				Now.SetStringField(TEXT("state"),TEXT("pending"));
				Now.SetNumberField(TEXT("delivery"),Int(*E,TEXT("delivery"))+1);
			}
		}
		else if (Found == TEXT("found") && bCleanup)
		{
			if (Str(A,TEXT("destination")) != Site) return C.Fail(TEXT("unsafe_binding"));
			if (!bStaged && !Bind(C,Key,A,EBind::Cleanup)) return false;
		}
		else if (Found == TEXT("found"))
		{
			if (Str(A,TEXT("destination")) != Site || !Safe(A,Terrain) || C.Now >= Int(*E,TEXT("until"),MAX_int64)) return C.Fail(TEXT("unsafe_binding"));
			if (Kind == EChange::Dispatch)
			{
				if (State != TEXT("pending")) return C.Fail(TEXT("not_pending"));
				if (!SameRoster(C,*S)) return false;
				auto& Now = Row();
				Now.SetStringField(TEXT("state"),TEXT("dispatching"));
				Now.RemoveField(TEXT("until"));
				Tell(TEXT("entry_dispatch_ready"));
			}
			else if (!Bind(C,Key,A,EBind::Realize)) return false;
		}
		else return C.Fail(TEXT("invalid_lookup"));
		if (bLookup && Find(*C.Root,TEXT("sources"),Owner) && !ReconcileState(C,Owner)) return false;
		if (Ended) { C.Output = Ended.ToSharedRef(); return C.Error.IsEmpty(); }
	}
	if (const auto* Now = Find(*C.Root,TEXT("entries"),Key); Now && State != TEXT("live") && Is(*Now,TEXT("live")) && Now->HasField(TEXT("stays")))
		Row().SetNumberField(TEXT("leaves"),C.Now+Int(*Now,TEXT("stays")));
	C.Output = Clone(*Find(*C.Root,TEXT("entries"),Key));
	return C.Error.IsEmpty();
}

// Every member that is not in the world yet takes the same step in one plan.
static bool ChangeGroup(FContext& C, const FRow& A, EChange Kind)
{
	const FString Group = Str(A,TEXT("group"));
	const auto* Row = Find(*C.Root,TEXT("groups"),Group);
	const auto* Given = Obj(A,TEXT("members"));
	if (!HostOnly(C)) return false;
	if (!Row || !Given) return C.Fail(TEXT("invalid_group"));
	TArray<FString> Waiting;
	for (const FString& Key : SortedKeys(*MembersOf(*Row)))
		if (const auto* E = Find(*C.Root,TEXT("entries"),Key); E && (Is(*E,TEXT("pending")) || Is(*E,TEXT("dispatching")))) Waiting.Add(Key);
	if (Waiting.IsEmpty() || Waiting.Num() != Given->Values.Num()) return C.Fail(TEXT("invalid_group"));
	for (const FString& Key : Waiting)
	{
		const auto* Step = Obj(*Given,Key);
		if (!Step) return C.Fail(TEXT("invalid_group"));
		auto Input = Clone(*Step);
		Input->SetStringField(TEXT("entry"),Key);
		Input->SetStringField(TEXT("source"),Str(A,TEXT("source")));
		Input->SetStringField(TEXT("session"),Str(A,TEXT("session")));
		if (!Change(C,*Input,Kind,Group)) return false;
	}
	ShowGroup(C,Group);
	return true;
}
static bool ConfirmGroup(FContext& C, const FRow& A) { return ChangeGroup(C,A,EChange::Confirm); }
static bool DispatchGroup(FContext& C, const FRow& A) { return ChangeGroup(C,A,EChange::Dispatch); }

// Give back everything that has not been sent. A member on its way needs a lookup first.
static bool CancelGroup(FContext& C, const FRow& A)
{
	const FString Group = Str(A,TEXT("group")), Source = Str(A,TEXT("source")), Reason = Str(A,TEXT("reason"),TEXT("cancelled"));
	const auto* Row = Find(*C.Root,TEXT("groups"),Group);
	const auto* S = Find(*C.Root,TEXT("sources"),Source);
	if (!HostOnly(C)) return false;
	if (!Row || !S || !Id(Reason)) return C.Fail(TEXT("invalid_group"));
	if (!SameSession(C,*S,A)) return false;
	int32 Ended = 0;
	TArray<FValue> Left;
	for (const FString& Key : SortedKeys(*MembersOf(*Row)))
	{
		const auto* E = Find(*C.Root,TEXT("entries"),Key);
		if (!E || Is(*E,TEXT("retired"))) continue;
		// Another source has taken this one over. It does not belong to the group any more.
		if (!Says(*E,TEXTVIEW("source"),Source)) continue;
		if (!Is(*E,TEXT("pending"))) { Left.Add(MakeShared<FJsonValueString>(Key)); continue; }
		if (!Finish(C,Key,TEXT("cancelled"),*Reason)) return false;
		++Ended;
	}
	if (!Ended) return C.Fail(TEXT("not_pending"));
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("count"),Ended);
	C.Output->SetArrayField(TEXT("left"),Left);
	return true;
}

static bool Retire(FContext& C, const FRow& A)
{
	const FString Receipt = Str(A,TEXT("outcome_id"));
	if (!A.HasField(TEXT("outcome_id"))) return Change(C,A,EChange::Retire);
	if (!HostOnly(C)) return false;
	if (!Id(Receipt)) return C.Fail(TEXT("invalid_outcome"));
	if (const auto* Prior = Find(*C.Root,TEXT("outcomes"),Receipt))
	{
		if (Str(*Prior,TEXT("issuer")) != C.Issuer || !SameIntent(Str(*Prior,TEXT("intent")),A)) return C.Fail(TEXT("outcome_conflict"));
		const auto* S = Find(*C.Root,TEXT("sources"),Str(A,TEXT("source")));
		if (!S || !SameSession(C,*S,A)) return C.Fail(TEXT("stale_session"));
		C.Output = Clone(*Obj(*Prior,TEXT("answer")));
		return true;
	}
	if (!Change(C,A,EChange::Retire)) return false;
	auto& Row = Edit(C,TEXT("outcomes"),Receipt);
	Row.SetStringField(TEXT("issuer"),C.Issuer);
	Row.SetStringField(TEXT("intent"),NoteIntent(A));
	Row.SetObjectField(TEXT("answer"),Clone(*C.Output));
	Row.SetNumberField(TEXT("closed_at"),C.Now);
	return true;
}
static bool Confirm(FContext& C, const FRow& A) { return Change(C,A,EChange::Confirm); }
static bool Transfer(FContext& C, const FRow& A) { return Change(C,A,EChange::Transfer); }
static bool Redirect(FContext& C, const FRow& A) { return Change(C,A,EChange::Redirect); }
static bool Dispatch(FContext& C, const FRow& A) { return Change(C,A,EChange::Dispatch); }
static bool Reconcile(FContext& C, const FRow& A) { return Change(C,A,EChange::Reconcile); }
static bool Park(FContext& C, const FRow& A) { return Change(C,A,EChange::Park); }
static bool Wake(FContext& C, const FRow& A) { return Change(C,A,EChange::Wake); }
static bool Rebind(FContext& C, const FRow& A) { return Change(C,A,EChange::Rebind); }

void RegisterEntries()
{
	FESGContext::Register(TEXT("director"), TEXT("director_query"), &ESG::Director::Query, TEXT("live sites:object source:id? kind:logical|ground|air? fallback:array? checks:count? hold_ms:count? > value:bool kind:id checked:int? destination:id? cells:array? until:int? exhausted:bool?"));
	FESGContext::Register(TEXT("director"), TEXT("director_reserve"), &ESG::Director::Reserve, TEXT("host source:id revision:int entry:id subject:id sites:object costs:object? session:id? participant:id? fire:id? quantity:count? kind:logical|ground|air? fallback:array? checks:count? hold_ms:count? ahead:count? stays:count? load:number? member:id? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_redirect"), &ESG::Director::Redirect, TEXT("host source:id entry:id generation:int delivery:int session:id? sites:object fallback:array? checks:count? hold_ms:count? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_dispatch"), &ESG::Director::Dispatch, TEXT("host source:id entry:id generation:int delivery:int session:id? destination:id safe:bool loaded:bool? terrain:bool? reachable:bool? clear:bool? occupied:bool? forbidden:bool? protected:bool? in_range:bool? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_confirm"), &ESG::Director::Confirm, TEXT("host source:id entry:id generation:int delivery:int session:id? destination:id safe:bool binding:id binding_generation:count? loaded:bool? terrain:bool? reachable:bool? clear:bool? occupied:bool? forbidden:bool? protected:bool? in_range:bool? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_reconcile"), &ESG::Director::Reconcile, TEXT("host source:id entry:id generation:int delivery:int session:id? evidence:id result:found|missing|unknown destination:id? binding:id? binding_generation:count? safe:bool? loaded:bool? terrain:bool? reachable:bool? clear:bool? occupied:bool? forbidden:bool? protected:bool? in_range:bool? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_rebind"), &ESG::Director::Rebind, TEXT("host source:id entry:id generation:int delivery:int session:id? previous:id previous_generation:count evidence:id binding:id binding_generation:count destination:id safe:bool loaded:bool? terrain:bool? reachable:bool? clear:bool? occupied:bool? forbidden:bool? protected:bool? in_range:bool? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_park"), &ESG::Director::Park, TEXT("host source:id entry:id generation:int delivery:int session:id? binding:id? binding_generation:count? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_wake"), &ESG::Director::Wake, TEXT("host source:id entry:id generation:int delivery:int session:id? sites:object fallback:array? checks:count? hold_ms:count? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_transfer"), &ESG::Director::Transfer, TEXT("host source:id entry:id generation:int delivery:int session:id? receiver:id accepted:bool costs:object receiver_session:id? receiver_revision:int? binding:id? binding_generation:count? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_retire"), &ESG::Director::Retire, TEXT("host source:id entry:id generation:int delivery:int session:id? outcome:id by:id? outcome_id:id? binding:id? binding_generation:count? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_expire"), &ESG::Director::Expire, TEXT("host source:id entry:id generation:int delivery:int session:id? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_pay"), &ESG::Director::Pay, TEXT("host entry:id forfeit:bool? > value:bool reason:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_reserve_group"), &ESG::Director::ReserveGroup, TEXT("host group:id source:id revision:int members:array session:id? participant:id? fire:id? minimum:count? > members:object left_out:object?"));
	FESGContext::Register(TEXT("director"), TEXT("director_dispatch_group"), &ESG::Director::DispatchGroup, TEXT("host group:id source:id members:object session:id? > members:object left_out:object?"));
	FESGContext::Register(TEXT("director"), TEXT("director_confirm_group"), &ESG::Director::ConfirmGroup, TEXT("host group:id source:id members:object session:id? > members:object left_out:object?"));
	FESGContext::Register(TEXT("director"), TEXT("director_cancel_group"), &ESG::Director::CancelGroup, TEXT("host group:id source:id session:id? reason:id? > count:int left:array"));
}
}
