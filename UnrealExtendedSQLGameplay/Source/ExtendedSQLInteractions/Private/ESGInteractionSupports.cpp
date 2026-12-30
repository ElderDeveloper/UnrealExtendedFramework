// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionInternal.h"

// Who may use an object and where it stands: live endpoints of its parts, assignments of helpers,
// viewers with their roles, and the support that carries it.
namespace ESG::Interactions
{
static constexpr int32 MaxViewers = 256;
static constexpr int32 MaxPose = 4096;

bool Current(const FObject& O, const FRow& A)
{
	return O && Int(*O, TEXT("generation")) == Int(A, TEXT("generation")) && Int(*O, TEXT("revision")) == Int(A, TEXT("revision"));
}

const FRow* Binding(const FRow& O, const FString& Part)
{
	const FRow* Bindings = Obj(O, TEXT("bindings"));
	return Bindings ? Obj(*Bindings, Part) : nullptr;
}

const FRow* Assignment(const FRow& O, const FString& Principal)
{
	const FRow* Assignments = Obj(O, TEXT("assignments"));
	return Assignments ? Obj(*Assignments, Principal) : nullptr;
}

bool Evidence(const FObject& O, const FRow& A, const FString& Principal)
{
	if (A.HasField(TEXT("performer")) || A.HasField(TEXT("assignment")))
	{
		const FRow* Row = Assignment(*O, Principal);
		if (!Row || !Id(Str(A, TEXT("assignment"))) || Str(A, TEXT("performer")) != Str(*Row, TEXT("performer")) ||
			Str(A, TEXT("assignment")) != Str(*Row, TEXT("assignment"))) return false;
	}
	if (!O.Shape->HasField(TEXT("parts"))) return true;
	const FRow* Part = Binding(*O, Str(A, TEXT("part")));
	return Part && !Bool(*O, TEXT("unbound")) && Id(Str(*Part, TEXT("provider"))) && Str(*Part, TEXT("provider")) == Str(A, TEXT("provider")) &&
		Int(*Part, TEXT("part_binding")) == Int(A, TEXT("part_binding")) && Bool(A, TEXT("verified")) &&
		Bool(A, TEXT("reachable")) && Bool(A, TEXT("sight")) && Bool(A, TEXT("route"));
}

// Unloading a support temporarily closes every descendant's offers. The links and what they carry stay,
// so the same support can come back without a relocation.
bool Supported(const FRow& Root, const FRow& O)
{
	const FRow* Rows = Family(Root, TEXT("instances"));
	const FRow* Child = &O;
	for (int32 Level = 0; Level <= MaxLevels; ++Level)
	{
		const FString Parent = Str(*Child, TEXT("support"));
		if (Parent.IsEmpty()) return true;
		const FRow* P = Rows ? Obj(*Rows, Parent) : nullptr;
		if (!P || Bool(*P, TEXT("removed")) || Bool(*P, TEXT("unbound")) || Bool(*P, TEXT("retiring")) || Bool(*Child, TEXT("unsupported")) ||
			Int(*Child, TEXT("support_generation")) != Int(*P, TEXT("generation")) || Int(*Child, TEXT("support_footing"), 1) != Int(*P, TEXT("footing"), 1)) return false;
		Child = P;
	}
	return false;
}

/** Changes when a support is replaced, streamed or moved. Using a support does not change it. */
FString SupportStamp(const FRow& Root, const FRow& O)
{
	const FRow* Rows = Family(Root, TEXT("instances"));
	const FRow* Now = &O;
	FString Stamp;
	for (int32 Level = 0; Level < MaxLevels; ++Level)
	{
		const FString Parent = Str(*Now, TEXT("support"));
		if (Parent.IsEmpty()) break;
		Now = Rows ? Obj(*Rows, Parent) : nullptr;
		if (!Now) return TEXT("missing");
		Stamp += FString::Printf(TEXT("%s|%lld|%lld|%lld|"), *Parent, Int(*Now, TEXT("generation")), Int(*Now, TEXT("binding")), Int(*Now, TEXT("placement")));
	}
	return Stamp;
}

bool Visible(const FRow& O, const FString& Issuer)
{
	const FRow* Roles = Obj(O, TEXT("audience"));
	return !Roles || Roles->HasField(Issuer) || Str(O, TEXT("owner")) == Issuer;
}

/** The audience decides. Without an entry there the host names the role, and an owner is an owner. */
FString RoleOf(const FRow& O, const FRow& A, const FString& Issuer)
{
	const FRow* Roles = Obj(O, TEXT("audience"));
	if (Roles && Roles->HasField(Issuer)) return Str(*Roles, Issuer);
	if (!Roles && A.HasField(TEXT("role"))) return Str(A, TEXT("role"));
	return !Issuer.IsEmpty() && Str(O, TEXT("owner")) == Issuer ? TEXT("owner") : FString();
}

int64 Grant(const FRow& O, const FString& Issuer)
{
	const FRow* Grants = Obj(O, TEXT("grants"));
	return Grants ? Int(*Grants, Issuer) : 0;
}

// --- Endpoints

// A provider ID denotes one live endpoint. A reused actor receives a fresh endpoint.
static bool BindPart(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object")), Part = Str(A, TEXT("part")), Provider = Str(A, TEXT("provider"));
	if (!Trusted(C) || !Id(Key) || !Id(Part) || !OptionalIds(A, {TEXT("provider")})) return C.Fail(TEXT("invalid_binding"));
	const FRow* Rows = Family(*C.Root, TEXT("instances"));
	if (!Rows || !Obj(*Rows, Key)) return C.Fail(TEXT("awaiting_object"));
	const FObject O = Find(*C.Root, Key);
	if (!Current(O, A) || Bool(*O, TEXT("retiring")) || !Listed(*O.Shape, TEXT("parts"), Part) || Int(*O, TEXT("binding")) != Int(A, TEXT("binding"))) return C.Fail(TEXT("stale_binding"));
	const FRow* Known = Binding(*O, Part);
	const int64 Version = Known ? Int(*Known, TEXT("part_binding")) : 0;
	const FString Old = Known ? Str(*Known, TEXT("provider")) : FString();
	if (Version != Int(A, TEXT("part_binding"), -1)) return C.Fail(TEXT("stale_binding"));
	const FRow* Owners = Family(*C.Root, TEXT("providers"));
	if (Provider.IsEmpty() ? Old.IsEmpty() : !Old.IsEmpty() || Bool(*O, TEXT("unbound")) || (Owners && Owners->HasField(Provider))) return C.Fail(Provider.IsEmpty() ? TEXT("stale_binding") : TEXT("provider_busy"));
	FRow& Row = Ensure(Ensure(Edit(C, Key), TEXT("bindings")), Part);
	if (Provider.IsEmpty())
	{
		Table(C, TEXT("providers")).RemoveField(Old);
		Row.RemoveField(TEXT("provider"));
	}
	else
	{
		auto Owner = MakeShared<FRow>();
		Owner->SetStringField(TEXT("object"), Key);
		Owner->SetStringField(TEXT("part"), Part);
		Table(C, TEXT("providers")).SetObjectField(Provider, Owner);
		Row.SetStringField(TEXT("provider"), Provider);
	}
	Row.SetNumberField(TEXT("part_binding"), Version + 1);
	// Whoever used the old endpoint cannot finish at the new one.
	Release(C, {Key});
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("part_binding"), Version + 1);
	return C.Error.IsEmpty();
}

void DropParts(FContext& C, const FString& Key)
{
	const FObject O = Find(*C.Root, Key);
	const FRow* Parts = O ? Obj(*O, TEXT("bindings")) : nullptr;
	if (!Parts) return;
	for (const FString& Part : SortedKeys(*Parts))
	{
		if (Listed(*O.Shape, TEXT("parts"), Part)) continue;
		FRow& All = Ensure(Edit(C, Key), TEXT("bindings"));
		const FString Provider = Str(*Obj(All, Part), TEXT("provider"));
		All.RemoveField(Part);
		if (!Provider.IsEmpty()) Table(C, TEXT("providers")).RemoveField(Provider);
	}
}

void DetachParts(FContext& C, const FString& Key)
{
	const FObject O = Find(*C.Root, Key, true);
	const FRow* Parts = O.Row ? Obj(*O, TEXT("bindings")) : nullptr;
	if (!Parts) return;
	for (const FString& Part : SortedKeys(*Parts))
	{
		FRow& Row = Ensure(Ensure(Edit(C, Key), TEXT("bindings")), Part);
		const FString Provider = Str(Row, TEXT("provider"));
		if (!Provider.IsEmpty()) Table(C, TEXT("providers")).RemoveField(Provider);
		Row.RemoveField(TEXT("provider"));
		Row.SetNumberField(TEXT("part_binding"), Int(Row, TEXT("part_binding")) + 1);
	}
}

static bool Rebind(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object"));
	const FObject O = Find(*C.Root, Key);
	if (!Trusted(C) || !OptionalFields(A, EJson::Boolean, {TEXT("unbound")}) || !Current(O, A)) return C.Fail(TEXT("stale_object"));
	if (Int(A, TEXT("binding")) != Int(*O, TEXT("binding"))) return C.Fail(TEXT("stale_binding"));
	DetachParts(C, Key);
	FRow& Row = Edit(C, Key);
	const int64 Version = Int(Row, TEXT("binding")) + 1;
	Row.SetBoolField(TEXT("unbound"), Bool(A, TEXT("unbound")));
	Row.SetNumberField(TEXT("binding"), Version);
	// Nobody goes on using an object that streams out or got another body, nor what stands on it.
	Release(C, WithDependents(*C.Root, Key));
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("binding"), Version);
	return C.Error.IsEmpty();
}

// --- Helpers and viewers

static bool Delegate(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object")), Principal = Str(A, TEXT("principal"));
	const FObject O = Find(*C.Root, Key);
	if (!Trusted(C) || !Id(Principal) || !Current(O, A) || !OptionalIds(A, {TEXT("performer"), TEXT("assignment")}) ||
		A.HasField(TEXT("performer")) != A.HasField(TEXT("assignment")) || Str(A, TEXT("performer")) == Principal) return C.Fail(TEXT("invalid_assignment"));
	const FRow* Known = Assignment(*O, Principal);
	const int64 Version = Known ? Int(*Known, TEXT("version")) : 0;
	if (Version != Int(A, TEXT("version"), -1)) return C.Fail(TEXT("stale_assignment"));
	FRow& Row = Edit(C, Key);
	FRow& All = Ensure(Row, TEXT("assignments"));
	if (!Known && All.Values.Num() >= MaxViewers)
	{
		// Forget the oldest revoked assignment. A live one never leaves by itself.
		FString Oldest;
		int64 Mark = LastTick;
		for (const FString& Name : SortedKeys(All))
			if (const FRow& Entry = *Obj(All, Name); Str(Entry, TEXT("assignment")).IsEmpty() && Int(Entry, TEXT("mark")) < Mark) { Oldest = Name; Mark = Int(Entry, TEXT("mark")); }
		if (Oldest.IsEmpty()) return C.Fail(TEXT("assignment_limit"));
		All.RemoveField(Oldest);
	}
	// The mark is never used twice on this object, also after a forgotten row returned with version one.
	const int64 Mark = Int(Row, TEXT("assignment_marks")) + 1;
	Row.SetNumberField(TEXT("assignment_marks"), Mark);
	FRow& Entry = Ensure(All, Principal);
	Entry.SetNumberField(TEXT("version"), Version + 1);
	Entry.SetNumberField(TEXT("mark"), Mark);
	Entry.SetStringField(TEXT("performer"), Str(A, TEXT("performer")));
	Entry.SetStringField(TEXT("assignment"), Str(A, TEXT("assignment")));
	Release(C, {Key});
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("version"), Version + 1);
	return C.Error.IsEmpty();
}

static bool Access(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object")), Viewer = Str(A, TEXT("viewer"));
	const FObject O = Find(*C.Root, Key);
	if (!Trusted(C) || !Id(Viewer) || !OptionalIds(A, {TEXT("role")}) || !Current(O, A)) return C.Fail(TEXT("access_denied"));
	if (!O->HasField(TEXT("audience")) || Int(A, TEXT("access_revision")) != Int(*O, TEXT("access_revision"))) return C.Fail(TEXT("stale_access"));
	FRow& Row = Edit(C, Key);
	FRow& Roles = Ensure(Row, TEXT("audience"));
	FRow& Grants = Ensure(Row, TEXT("grants"));
	const int64 Revision = Int(Row, TEXT("access_revision")) + 1;
	if (A.HasField(TEXT("role")))
	{
		if (!Roles.HasField(Viewer) && Roles.Values.Num() >= MaxViewers) return C.Fail(TEXT("audience_limit"));
		Roles.SetStringField(Viewer, Str(A, TEXT("role")));
		Grants.SetNumberField(Viewer, Revision);
	}
	else
	{
		// A viewer who comes back gets a higher number, so nothing from before can pass again.
		Roles.RemoveField(Viewer);
		Grants.RemoveField(Viewer);
	}
	Row.SetNumberField(TEXT("access_revision"), Revision);
	auto Answer = MakeShared<FRow>();
	Answer->SetNumberField(TEXT("access_revision"), Revision);
	Answer->SetStringField(TEXT("object"), Key);
	auto Event = Clone(*Answer);
	Event->SetStringField(TEXT("viewer"), Viewer);
	Event->SetStringField(TEXT("role"), Str(A, TEXT("role")));
	C.EmitOwned(TEXT("interaction_access_changed"), Event);
	Release(C, {Key});
	C.Output = Answer;
	return C.Error.IsEmpty();
}

// --- Supports

TSet<FString> WithDependents(const FRow& Root, const FString& Key)
{
	TSet<FString> All = {Key};
	TArray<FString> Open = {Key};
	const FRow* Rows = Family(Root, TEXT("instances"));
	while (Rows && Open.Num())
	{
		const FRow* O = Obj(*Rows, Open.Pop());
		const FRow* Children = O ? Obj(*O, TEXT("children")) : nullptr;
		if (Children) for (const auto& Pair : Children->Values) if (!All.Contains(FString(*Pair.Key))) { All.Add(FString(*Pair.Key)); Open.Add(FString(*Pair.Key)); }
	}
	return All;
}

/** Levels of objects that stand on this one. */
static int32 Height(const FRow& Root, const FString& Key, int32 Left)
{
	const FRow* Rows = Family(Root, TEXT("instances"));
	const FRow* O = Rows ? Obj(*Rows, Key) : nullptr;
	const FRow* Children = O ? Obj(*O, TEXT("children")) : nullptr;
	int32 Most = 0;
	if (Children && Left > 0) for (const auto& Pair : Children->Values) Most = FMath::Max(Most, 1 + Height(Root, FString(*Pair.Key), Left - 1));
	return Children && Children->Values.Num() && Left <= 0 ? MaxLevels + 1 : Most;
}

static void Unlink(FContext& C, const FString& Key)
{
	const FObject O = Find(*C.Root, Key, true);
	const FString Parent = O.Row ? Str(*O, TEXT("support")) : FString();
	const FRow* Rows = Family(*C.Root, TEXT("instances"));
	if (!Parent.IsEmpty() && Obj(*Rows, Parent) && Obj(*Obj(*Rows, Parent), TEXT("children"))) Ensure(Edit(C, Parent), TEXT("children")).RemoveField(Key);
}

static bool Attach(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object")), Support = Str(A, TEXT("support"));
	const FObject O = Find(*C.Root, Key);
	if (!Current(O, A) || !OptionalIds(A, {TEXT("support"), TEXT("surface"), TEXT("point")}) || !OptionalFields(A, EJson::Object, {TEXT("pose")}) || !Bool(A, TEXT("verified"))) return C.Fail(TEXT("unverified_placement"));
	if (Bool(*O, TEXT("retiring"))) return C.Fail(TEXT("retiring"));
	const FRow* Pose = Obj(A, TEXT("pose"));
	if (Pose && Json(*Pose).Len() > MaxPose) return C.Fail(TEXT("pose_too_large"));
	int32 Level = 0;
	int64 Footing = 1;
	for (FString Parent = Support; !Parent.IsEmpty(); ++Level)
	{
		const FObject P = Find(*C.Root, Parent);
		if (!P || Bool(*P, TEXT("retiring")) || Bool(*P, TEXT("unbound"))) return C.Fail(TEXT("invalid_support"));
		if (Level == 0)
		{
			if (Int(A, TEXT("support_generation")) != Int(*P, TEXT("generation")) || Int(A, TEXT("support_revision")) != Int(*P, TEXT("revision"))) return C.Fail(TEXT("stale_support"));
			Footing = Int(*P, TEXT("footing"), 1);
		}
		if (Level >= MaxLevels || Parent == Key) return C.Fail(TEXT("support_cycle_or_depth"));
		Parent = Str(*P, TEXT("support"));
	}
	if (Level && Level + Height(*C.Root, Key, MaxLevels) > MaxLevels) return C.Fail(TEXT("support_cycle_or_depth"));
	// A vehicle that saves where it is now stands on nothing else than before. What stands on it goes on.
	const bool bMoved = Str(*O, TEXT("support")) != Support || (!Support.IsEmpty() && Int(*O, TEXT("support_generation")) != Int(A, TEXT("support_generation")));
	Unlink(C, Key);
	if (!Support.IsEmpty()) Ensure(Edit(C, Support), TEXT("children")).SetNumberField(Key, Int(*O, TEXT("generation")));
	FRow& Row = Edit(C, Key);
	Row.SetStringField(TEXT("support"), Support);
	Row.SetNumberField(TEXT("support_generation"), Int(A, TEXT("support_generation")));
	Row.SetNumberField(TEXT("support_revision"), Int(A, TEXT("support_revision")));
	Row.SetNumberField(TEXT("support_footing"), Footing);
	for (const TCHAR* Field : {TEXT("unsupported"), TEXT("stranded"), TEXT("surface"), TEXT("point")}) Row.RemoveField(Field);
	for (const TCHAR* Field : {TEXT("surface"), TEXT("point")}) if (A.HasField(Field)) Row.SetStringField(Field, Str(A, Field));
	const int64 Revision = Int(Row, TEXT("revision")) + 1;
	Row.SetNumberField(TEXT("revision"), Revision);
	if (bMoved) Row.SetNumberField(TEXT("placement"), Int(Row, TEXT("placement")) + 1);
	if (Pose) Row.SetObjectField(TEXT("pose"), Clone(*Pose));
	if (bMoved) Release(C, WithDependents(*C.Root, Key));
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("revision"), Revision);
	return C.Error.IsEmpty();
}

/** The surface of a support changed. What stands on it waits until the host has looked at each place again. */
static bool Shift(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object"));
	const FObject O = Find(*C.Root, Key);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!O || Int(A, TEXT("generation")) != Int(*O, TEXT("generation"))) return C.Fail(TEXT("stale_object"));
	FRow& Row = Edit(C, Key);
	const int64 Footing = Int(Row, TEXT("footing"), 1) + 1;
	Row.SetNumberField(TEXT("footing"), Footing);
	const FRow* Children = Obj(Row, TEXT("children"));
	C.Output->SetNumberField(TEXT("footing"), Footing);
	C.Output->SetObjectField(TEXT("children"), Children ? Clone(*Children) : MakeShared<FRow>());
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("object"), Key);
	Event->SetNumberField(TEXT("footing"), Footing);
	Event->SetNumberField(TEXT("children"), Children ? Children->Values.Num() : 0);
	C.EmitOwned(TEXT("support_changed"), Event);
	return C.Error.IsEmpty();
}

static bool Revalidate(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object")), Verdict = Str(A, TEXT("verdict"));
	const FObject O = Find(*C.Root, Key);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!O || Int(A, TEXT("generation")) != Int(*O, TEXT("generation"))) return C.Fail(TEXT("stale_object"));
	const FString Support = Str(*O, TEXT("support"));
	const FObject P = Find(*C.Root, Support);
	if (!P || Int(A, TEXT("footing")) != Int(*P, TEXT("footing"), 1) || Int(*O, TEXT("support_generation")) != Int(*P, TEXT("generation"))) return C.Fail(TEXT("stale_support"));
	const bool bValid = Verdict == TEXT("valid"), bWas = !Bool(*O, TEXT("unsupported"));
	// Unknown keeps the link and the objects on it closed until somebody can look.
	if (Verdict != TEXT("unknown"))
	{
		FRow& Row = Edit(C, Key);
		if (bValid) { Row.SetNumberField(TEXT("support_footing"), Int(A, TEXT("footing"))); Row.RemoveField(TEXT("unsupported")); }
		else Row.SetBoolField(TEXT("unsupported"), true);
		if (bValid != bWas)
		{
			auto Event = MakeShared<FRow>();
			Event->SetStringField(TEXT("object"), Key);
			Event->SetStringField(TEXT("support"), Support);
			if (!bValid) Event->SetStringField(TEXT("reason"), TEXT("surface"));
			if (bValid) C.EmitOwned(TEXT("support_recovered"), Event);
			else C.EmitOwned(TEXT("support_lost"), Event);
			if (!bValid) Release(C, WithDependents(*C.Root, Key));
		}
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetBoolField(TEXT("supported"), Supported(*C.Root, *Find(*C.Root, Key)));
	return C.Error.IsEmpty();
}

// Removal is split at the durable retirement fence. A failed evacuation leaves
// the parent closed with the original child links available for another try.
static bool Retire(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object"));
	const FObject O = Find(*C.Root, Key);
	if (!Current(O, A)) return C.Fail(TEXT("stale_object"));
	const int64 Revision = Int(*O, TEXT("revision")) + 1;
	const FRow* Children = Obj(*O, TEXT("children"));
	auto Answer = MakeShared<FRow>();
	Answer->SetNumberField(TEXT("revision"), Revision);
	Answer->SetObjectField(TEXT("children"), Children ? Clone(*Children) : MakeShared<FRow>());
	// What becomes of the things on it is written down with the object. The host moves them.
	const FString Leaves = Str(*O.Shape, TEXT("on_remove"));
	if (!Leaves.IsEmpty()) Answer->SetStringField(TEXT("on_remove"), Leaves);
	if (!Bool(*O, TEXT("retiring")))
	{
		if (Leaves == TEXT("refuse") && Children && Children->Values.Num()) return C.Fail(TEXT("dependents_remain"));
		DetachParts(C, Key);
		FRow& Row = Edit(C, Key);
		Row.SetBoolField(TEXT("retiring"), true);
		Row.SetNumberField(TEXT("revision"), Revision);
		if (const FRow* Timers = Family(*C.Root, TEXT("timers")); Timers && Timers->HasField(Key)) Table(C, TEXT("timers")).RemoveField(Key);
		// Nobody can finish a use of an object that leaves, nor of what stands on it. Everyone gets back what the use had reserved.
		Release(C, {Key}, true);
		Release(C, WithDependents(*C.Root, Key));
		C.Output = Answer;
		return C.Error.IsEmpty();
	}
	if (Children && Children->Values.Num()) return C.Fail(TEXT("dependents_remain"));
	if (const FRow* Attempts = Family(*C.Root, TEXT("attempts")))
		for (const auto& Pair : Attempts->Values)
			if (const FRow& T = *AsRow(Pair.Value); Str(T, TEXT("object")) == Key && Live(T) && C.Now < Deadline(T)) return C.Fail(TEXT("attempts_remain"));
	if (!Bool(A, TEXT("custody_resolved"))) return C.Fail(TEXT("recovery_pending"));
	Unlink(C, Key);
	// The mark keeps the last generation, so nothing that was made for the old object fits a new one.
	auto Mark = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("object"), TEXT("generation"), TEXT("binding")}) Mark->SetField(Field, O->TryGetField(Field));
	Mark->SetNumberField(TEXT("revision"), Revision);
	Mark->SetBoolField(TEXT("removed"), true);
	Mark->SetNumberField(TEXT("closed_at"), C.Now);
	Table(C, TEXT("instances")).SetObjectField(Key, Mark);
	// A checked recovery may register a successor under this same label.
	if (!Steps(C, A, TEXT("recovery"))) return false;
	C.Output = Answer;
	return true;
}

/** Bring what stands on a retiring support to safety, a few objects at a time. Each one moves with its own
 * steps or stays where it is with the reason, so a full store never blocks the others. */
static bool Evacuate(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object"));
	const FObject P = Find(*C.Root, Key);
	const int64 Limit = Positive(A, TEXT("limit"), 8, 32);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!P || Int(A, TEXT("generation")) != Int(*P, TEXT("generation"))) return C.Fail(TEXT("stale_object"));
	if (!Bool(*P, TEXT("retiring"))) return C.Fail(TEXT("not_retiring"));
	if (!Limit) return C.Fail(TEXT("invalid_evacuation"));
	if (!CheckWork(C, A, TEXT("actions"))) return false;
	const FRow* Children = Obj(*P, TEXT("children"));
	const TArray<FString> Names = Children ? SortedKeys(*Children) : TArray<FString>();
	const TArray<FValue> Work = Arr(A, TEXT("actions"));
	TArray<FValue> Moved;
	auto Stranded = MakeShared<FRow>();
	int64 Left = 0, Tried = 0;
	for (const FString& Name : Names)
	{
		const FObject O = Find(*C.Root, Name);
		if (!O) { Ensure(Edit(C, Key), TEXT("children")).RemoveField(Name); continue; }
		const FRow* Failed = Obj(*O, TEXT("stranded"));
		if (Failed) Stranded->SetStringField(Name, Str(*Failed, TEXT("reason")));
		if (Tried >= Limit || (Failed && Int(*Failed, TEXT("retry_at")) > C.Now)) { ++Left; continue; }
		const int64 Tries = Failed ? Int(*Failed, TEXT("tries")) + 1 : 1;
		const bool bAlone = !Tried++ && C.Events.IsEmpty();
		FString Refusal;
		const bool bMoved = C.Attempt([&]
		{
			if (!Act(C, Work, TermsOf(O, FRow()))) return false;
			// The steps may have attached or removed the object themselves.
			const FObject Now = Find(*C.Root, Name);
			if (Now && Str(*Now, TEXT("support")) == Key)
			{
				Unlink(C, Name);
				FRow& Row = Edit(C, Name);
				for (const TCHAR* Field : {TEXT("support"), TEXT("support_generation"), TEXT("support_revision"), TEXT("support_footing"), TEXT("surface"), TEXT("point"), TEXT("unsupported")}) Row.RemoveField(Field);
				Row.SetNumberField(TEXT("placement"), Int(Row, TEXT("placement")) + 1);
				Row.SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")) + 1);
			}
			if (Now) Edit(C, Name).RemoveField(TEXT("stranded"));
			Release(C, WithDependents(*C.Root, Name));
			auto Event = MakeShared<FRow>();
			Event->SetStringField(TEXT("object"), Name);
			Event->SetStringField(TEXT("support"), Now ? Str(*Find(*C.Root, Name), TEXT("support")) : FString());
			Event->SetStringField(TEXT("before"), Key);
			C.EmitOwned(TEXT("support_recovered"), Event);
			return C.Error.IsEmpty();
		}, Refusal);
		// Nothing is wrong with this one. The next call moves it.
		if (!bMoved && IsNotNow(Refusal, bAlone)) { ++Left; continue; }
		if (bMoved)
		{
			Moved.Add(MakeShared<FJsonValueString>(Name));
			Stranded->RemoveField(Name);
			continue;
		}
		++Left;
		Stranded->SetStringField(Name, Refusal);
		FRow& Row = Ensure(Edit(C, Name), TEXT("stranded"));
		Row.SetStringField(TEXT("reason"), Refusal);
		Row.SetNumberField(TEXT("tries"), Tries);
		Row.SetNumberField(TEXT("retry_at"), Later(C.Now, Tries));
		if (Tries > 1) continue;
		auto Event = MakeShared<FRow>();
		Event->SetStringField(TEXT("object"), Name);
		Event->SetStringField(TEXT("support"), Key);
		Event->SetStringField(TEXT("reason"), Refusal);
		C.EmitOwned(TEXT("support_lost"), Event);
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetArrayField(TEXT("moved"), Moved);
	C.Output->SetNumberField(TEXT("left"), Left);
	C.Output->SetObjectField(TEXT("stranded"), Stranded);
	return C.Error.IsEmpty();
}

void RegisterSupports()
{
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_bind"), &BindPart, TEXT("host object:id generation:int revision:int binding:int part:id part_binding:int provider:id? > part_binding:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_rebind"), &Rebind, TEXT("host object:id generation:int revision:int binding:int unbound:bool? > binding:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_delegate"), &Delegate, TEXT("host object:id generation:int revision:int principal:id performer:id? assignment:id? version:int > version:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_access"), &Access, TEXT("host object:id generation:int revision:int access_revision:int viewer:id role:id? > object:id access_revision:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_attach"), &Attach, TEXT("object:id generation:int revision:int support:id? support_generation:int? support_revision:int? surface:id? point:id? pose:object? verified:bool > revision:int"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_shift"), &Shift, TEXT("host object:id generation:int > footing:int children:object"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_revalidate"), &Revalidate, TEXT("host object:id generation:int footing:int verdict:valid|invalid|unknown > supported:bool"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_retire"), &Retire, TEXT("object:id generation:int revision:int custody_resolved:bool? recovery:steps? > revision:int children:object on_remove:id?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_evacuate"), &Evacuate, TEXT("host object:id generation:int actions:steps limit:count? > moved:ids left:int stranded:object"));
}
}
