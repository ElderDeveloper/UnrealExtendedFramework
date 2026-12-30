// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorState.h"

namespace ESG::Director
{
int64 Pressure(const FRow& S, int64 Now)
{
	const int64 Elapsed = Now-Int(S,TEXT("started"));
	int64 PriorAt = 0, Prior = 1000;
	bool bFirst = true;
	for (const auto& Item : Arr(DefinitionOf(S),TEXT("curve")))
	{
		const auto& Point = *AsRow(Item);
		const int64 At = Int(Point,TEXT("at")), Value = Int(Point,TEXT("value"));
		if (Elapsed < At)
		{
			if (bFirst) return (Int(S,TEXT("intensity"))*Value+500)/1000;
			const int64 Span = At-PriorAt;
			const int64 Interpolated = (Prior*(At-Elapsed)+Value*(Elapsed-PriorAt)+Span/2)/Span;
			return (Int(S,TEXT("intensity"))*Interpolated+500)/1000;
		}
		PriorAt = At;
		Prior = Value;
		bFirst = false;
	}
	return (Int(S,TEXT("intensity"))*Prior+500)/1000;
}

static const FRow& CostsOf(const FRow& E)
{
	static const FRow Free;
	const auto* Costs = Obj(E,TEXT("costs"));
	return Costs ? *Costs : Free;
}
static bool IsActive(const FRow& E) { return !Is(E,TEXT("retired")) && !Is(E,TEXT("away")); }
static TArray<FString> PlacesOf(const FRow& E)
{
	TArray<FString> Slots;
	if (Bool(E,TEXT("released"))) return Slots;
	Slots.Add(Place(E,Str(E,TEXT("destination"))));
	for (const auto& Cell : Arr(E,TEXT("cells"))) Slots.Add(Place(E,Cell->AsString()));
	return Slots;
}

// Verify both directions. A surviving reservation without a charge is as
// unsafe as a surviving charge with no reservation to release it.
bool Audit(FContext& C)
{
	const auto& All = Bank(*C.Root,TEXT("population"));
	const auto& Destinations = Bank(*C.Root,TEXT("destinations"));
	const auto* Leases = Obj(All,TEXT("leases"));
	TMap<FString,int64> Used;
	TSet<FString> Claims;
	int32 Charged = 0;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
	{
		const auto* E = AsRow(Pair.Value);
		if (!E || !Find(*C.Root,TEXT("sources"),Str(*E,TEXT("source"))) || Str(*E,TEXT("entry")) != FString(*Pair.Key)) return C.Fail(TEXT("orphaned_entry"));
		if (!IsActive(*E)) continue;
		if (!Is(*E,TEXT("pending")) && !Is(*E,TEXT("dispatching")) && !Is(*E,TEXT("unresolved")) && !Is(*E,TEXT("live"))) return C.Fail(TEXT("invalid_entry_state"));
		const auto& Costs = CostsOf(*E);
		const auto* Lease = Allocation::Lease(All,FString(*Pair.Key));
		if (Costs.Values.Num())
		{
			++Charged;
			if (!Allocation::Matches(Lease,Str(*E,TEXT("source")),Int(*E,TEXT("fence"))) || !Obj(*Lease,TEXT("costs")) || Json(Costs) != Json(*Obj(*Lease,TEXT("costs")))) return C.Fail(TEXT("orphaned_charge"));
		}
		for (const auto& Charge : Costs.Values)
		{
			const int64 Units = Positive(Costs,FString(*Charge.Key));
			if (!Units || !Allocation::BucketOf(All,FString(*Charge.Key))) return C.Fail(TEXT("orphaned_charge"));
			Used.FindOrAdd(FString(*Charge.Key)) += Units;
		}
		for (const FString& Slot : PlacesOf(*E))
		{
			if (Str(Destinations,Slot) != FString(*Pair.Key)) return C.Fail(TEXT("lost_destination"));
			Claims.Add(Slot);
		}
		if (Is(*E,TEXT("live")) || Bool(*E,TEXT("cleanup_required")))
		{
			const auto* Life = Find(*C.Root,TEXT("bindings"),Str(*E,TEXT("binding")));
			if (!Life || Str(*Life,TEXT("entry")) != FString(*Pair.Key) || Int(*Life,TEXT("generation")) != Int(*E,TEXT("binding_generation"))) return C.Fail(TEXT("orphaned_binding"));
		}
	}
	if (Charged != (Leases ? Leases->Values.Num() : 0) || Claims.Num() != Destinations.Values.Num()) return C.Fail(TEXT("orphaned_charge"));
	if (const auto* Buckets = Obj(All,TEXT("buckets")))
		for (const auto& Pair : Buckets->Values)
			if (Allocation::Load(All,FString(*Pair.Key)) != Used.FindRef(FString(*Pair.Key))) return C.Fail(TEXT("orphaned_charge"));
	return true;
}

/** Make charges and places agree with the entries again. The entries are the truth. Returns what was wrong. */
TArray<FString> Repair(FContext& C)
{
	TArray<FString> Wrong;
	auto Leases = MakeShared<FRow>(), Places = MakeShared<FRow>();
	TMap<FString,int64> Used;
	{
		const auto& All = Bank(*C.Root,TEXT("population"));
		const auto& Destinations = Bank(*C.Root,TEXT("destinations"));
		for (const FString& Key : SortedKeys(Bank(*C.Root,TEXT("entries"))))
		{
			const auto* E = Find(*C.Root,TEXT("entries"),Key);
			if (!E || !IsActive(*E)) continue;
			const auto& Costs = CostsOf(*E);
			const auto* Lease = Allocation::Lease(All,Key);
			if (Costs.Values.Num())
			{
				const bool bGood = Allocation::Matches(Lease,Str(*E,TEXT("source")),Int(*E,TEXT("fence"))) && Obj(*Lease,TEXT("costs")) && Json(Costs) == Json(*Obj(*Lease,TEXT("costs")));
				if (!bGood) Wrong.Add(TEXT("entries/") + Key + TEXT("/charge"));
				auto Row = MakeShared<FRow>();
				Row->SetStringField(TEXT("holder"),Str(*E,TEXT("source")));
				Row->SetNumberField(TEXT("until"),MaxTick);
				Row->SetNumberField(TEXT("fence"),Int(*E,TEXT("fence")));
				Row->SetObjectField(TEXT("costs"),Clone(Costs));
				Leases->SetObjectField(Key,Row);
				for (const auto& Pair : Costs.Values) Used.FindOrAdd(FString(*Pair.Key)) += Int(Costs,FString(*Pair.Key));
			}
			for (const FString& Slot : PlacesOf(*E))
			{
				if (Str(Destinations,Slot) != Key) Wrong.Add(TEXT("entries/") + Key + TEXT("/place"));
				if (!Places->HasField(Slot)) Places->SetStringField(Slot,Key);
			}
		}
		if (const auto* Held = Obj(All,TEXT("leases"))) for (const auto& Pair : Held->Values) if (!Leases->HasField(FString(*Pair.Key))) Wrong.Add(TEXT("population/") + FString(*Pair.Key));
		for (const auto& Pair : Destinations.Values) if (!Places->HasField(FString(*Pair.Key))) Wrong.Add(TEXT("destinations/") + FString(*Pair.Key));
		if (const auto* Buckets = Obj(All,TEXT("buckets"))) for (const auto& Pair : Buckets->Values) if (Allocation::Load(All,FString(*Pair.Key)) != Used.FindRef(FString(*Pair.Key))) Wrong.AddUnique(TEXT("population/") + FString(*Pair.Key));
	}
	if (Wrong.IsEmpty()) return Wrong;
	auto& All = Edit(C,TEXT("population"));
	All.SetObjectField(TEXT("leases"),Leases);
	const auto Names = SortedKeys(Ensure(All,TEXT("buckets")));
	for (const FString& Name : Names) Ensure(Ensure(All,TEXT("buckets")),Name).SetNumberField(TEXT("used"),double(Used.FindRef(Name)));
	C.State(TEXT("director")).SetObjectField(TEXT("destinations"),Places);
	return Wrong;
}

// A dispatch that nobody has confirmed may or may not stand in the world. Only a lookup can tell.
void Uncertain(FContext& C, const FString& Source)
{
	TArray<FString> Open;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
		if (const auto* E = AsRow(Pair.Value); E && Says(*E,TEXTVIEW("source"),Source) && Is(*E,TEXT("dispatching"))) Open.Add(FString(*Pair.Key));
	for (const FString& Key : Open) Edit(C,TEXT("entries"),Key).SetStringField(TEXT("state"),TEXT("unresolved"));
	ReconcileState(C,Source);
}

bool ReconcileState(FContext& C, const FString& Source)
{
	int32 Open = 0;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
		if (const auto* E = AsRow(Pair.Value); E && Says(*E,TEXTVIEW("source"),Source) && Is(*E,TEXT("unresolved"))) ++Open;
	const auto& Known = *Find(*C.Root,TEXT("sources"),Source);
	if (Bool(Known,TEXT("reconciling")) == (Open != 0) && Int(Known,TEXT("outstanding"),-1) == Open) return true;
	auto& S = Edit(C,TEXT("sources"),Source);
	S.SetBoolField(TEXT("reconciling"),Open != 0);
	S.SetNumberField(TEXT("outstanding"),Open);
	return true;
}

bool Recover(FContext& C, const FString& Source)
{
	TArray<FString> Over;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
		if (const auto* E = AsRow(Pair.Value); E && Says(*E,TEXTVIEW("source"),Source) && Is(*E,TEXT("pending")) && Int(*E,TEXT("until"),MAX_int64) <= C.Now) Over.Add(FString(*Pair.Key));
	Over.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	for (const FString& Key : Over)
		if (const auto* E = Find(*C.Root,TEXT("entries"),Key); E && Is(*E,TEXT("pending")) && !ExpireHold(C,Key)) return false;
	return ReconcileState(C,Source);
}

// The cause of a fire names the child that it wanted, and a fire the ones that it has drawn.
static void RenameCause(FRow& Fire, const FRow& Map)
{
	if (const auto* Context = Obj(Fire,TEXT("context")); Context && Map.HasField(Str(*Context,TEXT("child"))))
	{
		const FString Next = Str(Map,Str(*Context,TEXT("child")));
		Ensure(Fire,TEXT("context")).SetStringField(TEXT("child"),Next);
	}
	if (!Fire.HasField(TEXT("children"))) return;
	TArray<FValue> Children;
	for (const auto& V : Arr(Fire,TEXT("children"))) Children.Add(MakeShared<FJsonValueString>(Str(Map,V->AsString(),V->AsString())));
	Fire.SetArrayField(TEXT("children"),Children);
}

// A child of a pool and its weight, ordinal or actions move to the new name together.
static void RenameKeys(FRow& Owner, const TCHAR* Field, const FRow& Map)
{
	const auto* Old = Obj(Owner,Field);
	if (!Old) return;
	auto New = MakeShared<FRow>();
	for (const auto& Pair : Old->Values) New->SetField(Str(Map,FString(*Pair.Key),FString(*Pair.Key)),Pair.Value);
	Owner.SetObjectField(Field,New);
}

/** Steps of the source itself that reserve or plan a subject by name. Used receives the names that were found. */
static bool FollowSubjects(FValue& V, const FRow& Map, TSet<FString>& Used, bool bOurs = false)
{
	bool bFound = false;
	if (V && V->Type == EJson::Array)
	{
		auto Items = V->AsArray();
		for (auto& Item : Items) bFound |= FollowSubjects(Item,Map,Used,bOurs);
		if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Items));
	}
	else if (V && V->Type == EJson::Object)
	{
		auto Row = MakeShared<FRow>(*V->AsObject());
		bOurs |= Str(*Row,TEXT("do")).StartsWith(TEXT("director_"));
		for (auto& Pair : Row->Values)
		{
			const FString Name = bOurs && Pair.Key == TEXT("subject") && Pair.Value->Type == EJson::String ? Pair.Value->AsString() : FString();
			if (!Name.IsEmpty() && Map.HasField(Name))
			{
				Pair.Value = MakeShared<FJsonValueString>(Str(Map,Name));
				Used.Add(Name);
				bFound = true;
			}
			else bFound |= FollowSubjects(Pair.Value,Map,Used,bOurs);
		}
		if (bFound) V = MakeShared<FJsonValueObject>(Row);
	}
	return bFound;
}

static bool Migrate(FContext& C, const FRow& A)
{
	const FString Owner = Str(A,TEXT("source"));
	const auto* Map = Obj(A,TEXT("rename"));
	const FRow Nothing;
	if (!HostOnly(C)) return false;
	const auto* Known = Find(*C.Root,TEXT("sources"),Owner);
	if (!Map && !A.HasField(TEXT("rename"))) Map = &Nothing;
	if (!Known || !Map || Map->Values.Num() > 128 || !IdList(A,TEXT("available")) || Arr(A,TEXT("available")).IsEmpty() || Arr(A,TEXT("available")).Num() > 256) return C.Fail(TEXT("invalid_migration"));
	const auto D = Clone(DefinitionOf(*Known));
	const int64 Catalog = Positive(A,TEXT("to_catalog"));
	if (Str(*Known,TEXT("session")) != Str(A,TEXT("session")) || Int(*Known,TEXT("revision")) != Int(A,TEXT("revision")) || Bool(*Known,TEXT("resting")) ||
		Int(*D,TEXT("catalog"),1) != Int(A,TEXT("catalog")) || Catalog <= Int(*D,TEXT("catalog"),1) || Is(*Known,TEXT("closed"))) return C.Fail(TEXT("stale_source"));
	if (D->HasField(TEXT("provider")) && (Str(A,TEXT("provider")) != Str(*D,TEXT("provider")) ||
		Int(A,TEXT("version")) != Int(*D,TEXT("version")) || Positive(A,TEXT("to_version")) < Int(*D,TEXT("version")))) return C.Fail(TEXT("provider_missing"));
	if (!Audit(C)) return false;
	TSet<FString> Available;
	for (const auto& Key : Arr(A,TEXT("available"))) Available.Add(Key->AsString());
	for (const auto& Pair : Map->Values)
		if (!Id(FString(*Pair.Key)) || !Available.Contains(Str(*Map,FString(*Pair.Key)))) return C.Fail(TEXT("invalid_migration"));
	const int64 Revision = Int(*Known,TEXT("revision"))+1;
	TSet<FString> Subjects, Children;
	for (const TCHAR* Field : {TEXT("pool"),TEXT("actions")})
		if (const auto* Named = Obj(*D,Field)) for (const auto& Pair : Named->Values) if (Map->HasField(FString(*Pair.Key))) Children.Add(FString(*Pair.Key));
	for (const FString& Key : SortedKeys(Bank(*C.Root,TEXT("entries"))))
	{
		const auto* Row = Find(*C.Root,TEXT("entries"),Key);
		if (!Row || Str(*Row,TEXT("source")) != Owner || Is(*Row,TEXT("retired"))) continue;
		const FString Name = Str(*Row,TEXT("subject")), To = Str(*Map,Name,Name);
		if (!Available.Contains(To)) return C.Fail(TEXT("missing_subject"));
		if (To != Name && (Is(*Row,TEXT("dispatching")) || Is(*Row,TEXT("unresolved")))) return C.Fail(TEXT("unresolved"));
		auto& E = Edit(C,TEXT("entries"),Key);
		E.SetStringField(TEXT("subject"),To);
		if (To != Name) Subjects.Add(Name);
		if (To != Name && Is(E,TEXT("pending"))) E.SetNumberField(TEXT("delivery"),Int(E,TEXT("delivery"))+1);
		E.SetNumberField(TEXT("revision"),Revision);
	}
	{
		auto& S = Edit(C,TEXT("sources"),Owner);
		auto& New = Ensure(S,TEXT("definition"));
		New.SetNumberField(TEXT("catalog"),Catalog);
		if (New.HasField(TEXT("provider"))) New.SetNumberField(TEXT("version"),Int(A,TEXT("to_version")));
		for (const TCHAR* Field : {TEXT("pool"),TEXT("actions")}) RenameKeys(New,Field,*Map);
		for (const TCHAR* Field : {TEXT("actions"),TEXT("rewards")})
			if (FValue Steps = New.TryGetField(Field); Steps && FollowSubjects(Steps,*Map,Subjects)) New.SetField(Field,Steps);
		for (const TCHAR* Field : {TEXT("armed"),TEXT("bag")}) RenameKeys(S,Field,*Map);
		if (Obj(S,TEXT("warnings"))) for (const FString& Fire : SortedKeys(*Obj(S,TEXT("warnings")))) RenameCause(Ensure(Ensure(S,TEXT("warnings")),Fire),*Map);
		if (Arr(S,TEXT("saved")).Num())
		{
			TArray<FValue> Saved;
			for (const auto& V : Arr(S,TEXT("saved")))
			{
				auto Row = Clone(*AsRow(V));
				RenameCause(*Row,*Map);
				Saved.Add(MakeShared<FJsonValueObject>(Row));
			}
			S.SetArrayField(TEXT("saved"),Saved);
		}
		if (const FString Child = Str(New,TEXT("timer_child")); Map->HasField(Child)) New.SetStringField(TEXT("timer_child"),Str(*Map,Child));
		S.SetNumberField(TEXT("revision"),Revision);
		S.SetBoolField(TEXT("suspended"),false);
	}
	if (!Recover(C,Owner)) return false;
	// Quests, triggers and plans for later may have written the old names down too.
	for (const FString& Name : SortedKeys(*Map))
		for (const TCHAR* Kind : {TEXT("spawn"),TEXT("child")})
		{
			if (!(Kind[0] == TEXT('s') ? Subjects : Children).Contains(Name) || Str(*Map,Name) == Name) continue;
			FRow Others;
			Others.SetStringField(TEXT("kind"),Kind);
			Others.SetStringField(TEXT("from"),Name);
			Others.SetStringField(TEXT("to"),Str(*Map,Name));
			if (!C.Run(TEXT("rule_rename"),Others)) return false;
		}
	const auto* Now = Find(*C.Root,TEXT("sources"),Owner);
	if (!Now) return C.Fail(TEXT("stale_source"));
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("revision"),Int(*Now,TEXT("revision")));
	C.Output->SetNumberField(TEXT("catalog"),Catalog);
	return true;
}

static bool Publish(FContext& C, const FRow& A)
{
	const FString Source = Str(A,TEXT("source"));
	const auto* Audience = Obj(A,TEXT("viewers"));
	const auto* Known = Find(*C.Root,TEXT("sources"),Source);
	if (!HostOnly(C)) return false;
	if (!Audience || !Known || Audience->Values.Num() > 128) return C.Fail(TEXT("invalid_view"));
	if (!Current(C,*Known,A)) return false;
	if (Int(*Known,TEXT("visibility")) != Int(A,TEXT("visibility"),-1)) return C.Fail(TEXT("stale_view"));
	for (const auto& Pair : Audience->Values)
		if (!Id(FString(*Pair.Key)) || (Str(*Audience,FString(*Pair.Key)) != TEXT("spectator") && Str(*Audience,FString(*Pair.Key)) != TEXT("participant"))) return C.Fail(TEXT("invalid_view"));
	auto& S = Edit(C,TEXT("sources"),Source);
	S.SetObjectField(TEXT("audience"),Clone(*Audience));
	S.SetNumberField(TEXT("visibility"),Int(S,TEXT("visibility"))+1);
	C.Output->SetNumberField(TEXT("visibility"),Int(S,TEXT("visibility")));
	return true;
}

static FString RoleOf(const FContext& C, const FRow& S)
{
	const auto* Audience = Obj(S,TEXT("audience"));
	return Audience && !Bool(S,TEXT("suspended")) ? Str(*Audience,C.Issuer) : FString();
}

// What a player of this role may know about one encounter: that it runs, how many are there, and an announced warning.
static void Announce(const FContext& C, const FString& Source, const FRow& S, const FString& Role, int32 Live, FRow& Out)
{
	Out.SetNumberField(TEXT("live"),Live);
	const auto* Warnings = Obj(S,TEXT("warnings"));
	const FString Marker = Str(DefinitionOf(S),TEXT("marker"));
	if (Role != TEXT("participant") || !OpenAt(S,C.Now) || !Warnings || Marker.IsEmpty()) return;
	int64 Due = MAX_int64;
	for (const auto& Pair : Warnings->Values) Due = FMath::Min(Due,Int(*AsRow(Pair.Value),TEXT("due")));
	if (Due == MAX_int64) return;
	Out.SetStringField(TEXT("marker"),Marker);
	Out.SetNumberField(TEXT("due"),Due);
}

bool View(FContext& C, const FRow& A)
{
	C.bLiveQuestion = true;
	const FString Source = Str(A,TEXT("source"));
	const auto* S = Find(*C.Root,TEXT("sources"),Source);
	const FString Role = S ? RoleOf(C,*S) : FString();
	if (Role.IsEmpty()) return C.Fail(TEXT("not_visible"));
	if (A.HasField(TEXT("visibility")) && Int(*S,TEXT("visibility")) != Int(A,TEXT("visibility"))) return C.Fail(TEXT("stale_view"));
	C.Output->SetStringField(TEXT("source"),Source);
	C.Output->SetStringField(TEXT("value"),Str(*S,TEXT("state")));
	C.Output->SetNumberField(TEXT("revision"),Int(*S,TEXT("revision")));
	C.Output->SetNumberField(TEXT("visibility"),Int(*S,TEXT("visibility")));
	int32 Live = 0;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
		if (const auto* E = AsRow(Pair.Value); E && Says(*E,TEXTVIEW("source"),Source) && Is(*E,TEXT("live"))) ++Live;
	Announce(C,Source,*S,Role,Live,*C.Output);
	return true;
}

// Every encounter that this player belongs to or watches, keyed by its source.
static bool Encounters(FContext& C, const FRow& A)
{
	TMap<FString,int32> Live;
	auto Out = MakeShared<FRow>();
	const auto& Sources = Bank(*C.Root,TEXT("sources"));
	for (const auto& Pair : Sources.Values)
		if (const auto* S = AsRow(Pair.Value); S && !Is(*S,TEXT("closed")) && !RoleOf(C,*S).IsEmpty()) Live.Add(FString(*Pair.Key),0);
	if (Live.Num())
		for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
			if (const auto* E = AsRow(Pair.Value); E && Is(*E,TEXT("live"))) if (int32* Count = Live.Find(Str(*E,TEXT("source")))) ++*Count;
	for (const auto& Pair : Live)
	{
		const auto& S = *Obj(Sources,Pair.Key);
		const FString Role = RoleOf(C,S);
		auto Row = MakeShared<FRow>();
		Row->SetStringField(TEXT("state"),Str(S,TEXT("state")));
		Row->SetStringField(TEXT("role"),Role);
		Row->SetNumberField(TEXT("revision"),Int(S,TEXT("revision")));
		Announce(C,Pair.Key,S,Role,Pair.Value,*Row);
		Out->SetObjectField(Pair.Key,Row);
	}
	C.Output->SetObjectField(TEXT("encounters"),Out);
	return true;
}

static bool Read(FContext& C, const FRow& A)
{
	if (IsGuest(C)) return View(C,A);
	const auto* Row = A.HasField(TEXT("entry")) ? Find(*C.Root,TEXT("entries"),Str(A,TEXT("entry"))) : Find(*C.Root,TEXT("sources"),Str(A,TEXT("source")));
	if (!Row) return C.Fail(TEXT("unknown_handle"));
	C.Output = Clone(*Row);
	for (const TCHAR* K : {TEXT("definition"),TEXT("decisions"),TEXT("past_sessions"),TEXT("audience"),TEXT("stream"),TEXT("saved"),TEXT("bag"),TEXT("run")}) C.Output->RemoveField(K);
	if (!A.HasField(TEXT("entry"))) for (const TCHAR* K : {TEXT("attempts"),TEXT("fires"),TEXT("progress")}) C.Output->SetNumberField(K,Int(*Row,K));
	return true;
}

// Everything that is not over yet, by entry. A host that lost its memory rebuilds it from here.
static bool Pending(FContext& C, const FRow& A)
{
	const FString Source = Str(A,TEXT("source")), State = Str(A,TEXT("state")), Player = Str(A,TEXT("participant")), Group = Str(A,TEXT("group")), From = Str(A,TEXT("after"));
	const int64 Limit = Positive(A,TEXT("limit"),64,256);
	if (!HostOnly(C)) return false;
	if (!Limit || !OptionalIds(A,{TEXT("source"),TEXT("state"),TEXT("participant"),TEXT("group"),TEXT("after")})) return C.Fail(TEXT("invalid_limit"));
	TArray<FString> Mine;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
	{
		const auto* E = AsRow(Pair.Value);
		if (!E || FString(*Pair.Key).Compare(From,ESearchCase::CaseSensitive) <= 0 || (!Source.IsEmpty() && !Says(*E,TEXTVIEW("source"),Source)) ||
			(!Player.IsEmpty() && !Says(*E,TEXTVIEW("participant"),Player)) || (!Group.IsEmpty() && !Says(*E,TEXTVIEW("group"),Group))) continue;
		const bool bOwed = E->HasField(TEXT("owed"));
		if (State.IsEmpty() ? !Is(*E,TEXT("retired")) || bOwed : State == TEXT("owed") ? bOwed : Is(*E,State)) Mine.Add(FString(*Pair.Key));
	}
	Mine.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	auto Out = MakeShared<FRow>();
	for (int32 I=0; I<Mine.Num() && I<Limit; ++I)
	{
		const auto& E = *Find(*C.Root,TEXT("entries"),Mine[I]);
		auto Row = MakeShared<FRow>();
		for (const TCHAR* K : {TEXT("source"),TEXT("life"),TEXT("subject"),TEXT("participant"),TEXT("group"),TEXT("state"),TEXT("quantity"),TEXT("generation"),TEXT("delivery"),TEXT("destination"),TEXT("space"),TEXT("kind"),
			TEXT("until"),TEXT("binding"),TEXT("binding_generation"),TEXT("fire"),TEXT("cleanup_required"),TEXT("outcome")})
			if (const auto V = E.TryGetField(K); V && !(V->Type == EJson::String && V->AsString().IsEmpty())) Row->SetField(K,V);
		if (const auto* Warning = Obj(E,TEXT("warning"))) if (const auto* Context = Obj(*Warning,TEXT("context"))) if (Context->HasField(TEXT("payload"))) Row->SetField(TEXT("payload"),Context->TryGetField(TEXT("payload")));
		if (const auto* Owed = Obj(E,TEXT("owed"))) Row->SetStringField(TEXT("owed"),Str(*Owed,TEXT("reason")));
		if (const auto* S = Find(*C.Root,TEXT("sources"),Str(E,TEXT("source"))))
		{
			if (S->HasField(TEXT("session"))) Row->SetField(TEXT("session"),S->TryGetField(TEXT("session")));
			if (const FString Provider = Str(DefinitionOf(*S),TEXT("provider")); !Provider.IsEmpty()) Row->SetStringField(TEXT("provider"),Provider);
			if (Bool(*S,TEXT("resting")) || Bool(*S,TEXT("suspended"))) Row->SetBoolField(TEXT("resting"),true);
		}
		Out->SetObjectField(Mine[I],Row);
	}
	C.Output->SetObjectField(TEXT("entries"),Out);
	C.Output->SetNumberField(TEXT("count"),Out->Values.Num());
	if (Mine.Num() > Limit) C.Output->SetStringField(TEXT("next"),Mine[int32(Limit)-1]);
	C.Output->SetNumberField(TEXT("due"),NextWake(*C.Root,C.Now));
	return true;
}

// The sources of this scope, for a host that starts or takes over.
static bool Sources(FContext& C, const FRow& A)
{
	const FString State = Str(A,TEXT("state")), From = Str(A,TEXT("after"));
	const int64 Limit = Positive(A,TEXT("limit"),32,128);
	if (!HostOnly(C)) return false;
	if (!Limit || !OptionalIds(A,{TEXT("state"),TEXT("after")})) return C.Fail(TEXT("invalid_limit"));
	auto Out = MakeShared<FRow>();
	FString Last;
	for (const FString& Key : SortedKeys(Bank(*C.Root,TEXT("sources"))))
	{
		const auto* S = Find(*C.Root,TEXT("sources"),Key);
		if (!S || Key.Compare(From,ESearchCase::CaseSensitive) <= 0 || (!State.IsEmpty() && !Is(*S,State))) continue;
		if (Out->Values.Num() >= Limit) { C.Output->SetStringField(TEXT("next"),Last); break; }
		auto Row = Brief(*S);
		for (const TCHAR* K : {TEXT("provider"),TEXT("version"),TEXT("catalog"),TEXT("roster_of"),TEXT("event")}) if (DefinitionOf(*S).HasField(K)) Row->SetField(K,DefinitionOf(*S).TryGetField(K));
		for (const TCHAR* K : {TEXT("base"),TEXT("skipped"),TEXT("missed")}) if (S->HasField(K)) Row->SetField(K,S->TryGetField(K));
		// An earlier release kept it in the definition alone.
		if (!Row->HasField(TEXT("roster")) && DefinitionOf(*S).HasField(TEXT("roster"))) Row->SetField(TEXT("roster"),DefinitionOf(*S).TryGetField(TEXT("roster")));
		if (const auto* Waits = Obj(*S,TEXT("waits"))) for (const FString& Kind : SortedKeys(*Waits)) Row->SetStringField(TEXT("stuck"),Str(*Obj(*Waits,Kind),TEXT("stuck")));
		if (const auto* Waiting = Obj(*S,TEXT("warnings"))) Row->SetNumberField(TEXT("warnings"),Waiting->Values.Num());
		Out->SetObjectField(Key,Row);
		Last = Key;
	}
	C.Output->SetObjectField(TEXT("sources"),Out);
	C.Output->SetNumberField(TEXT("count"),Out->Values.Num());
	return true;
}

// Fires that wait for the host, by source and fire. The oldest fire of a source comes first, and a page can go on behind
// one that has been settled meanwhile.
static bool Warnings(FContext& C, const FRow& A)
{
	const FString Source = Str(A,TEXT("source")), From = Str(A,TEXT("after"));
	const int64 Limit = Positive(A,TEXT("limit"),64,256);
	if (!HostOnly(C)) return false;
	if (!Limit || !OptionalIds(A,{TEXT("source")}) || !OptionalFields(A,EJson::Boolean,{TEXT("due")}) || !OptionalFields(A,EJson::String,{TEXT("after")})) return C.Fail(TEXT("invalid_limit"));
	struct FFire { FString Key; const FRow* Row; const FRow* Source; };
	auto Before = [](const FString& L, const FString& R)
	{
		FString Left, LeftFire, Right, RightFire;
		L.Split(TEXT("/"),&Left,&LeftFire);
		R.Split(TEXT("/"),&Right,&RightFire);
		if (const int32 Order = Left.Compare(Right,ESearchCase::CaseSensitive)) return Order < 0;
		// fire_9 is older than fire_10.
		return LeftFire.Len() != RightFire.Len() ? LeftFire.Len() < RightFire.Len() : LeftFire.Compare(RightFire,ESearchCase::CaseSensitive) < 0;
	};
	TArray<FFire> All;
	for (const auto& Pair : Bank(*C.Root,TEXT("sources")).Values)
	{
		const auto* S = AsRow(Pair.Value);
		const auto* Fires = S && (Source.IsEmpty() || FString(*Pair.Key) == Source) ? Obj(*S,TEXT("warnings")) : nullptr;
		if (!Fires) continue;
		for (const auto& Fire : Fires->Values)
			if (const auto* W = AsRow(Fire.Value); W && (!Bool(A,TEXT("due")) || Int(*W,TEXT("due")) <= C.Now))
				if (const FString Key = FString(*Pair.Key) + TEXT("/") + FString(*Fire.Key); From.IsEmpty() || Before(From,Key)) All.Add({Key,W,S});
	}
	All.Sort([&](const FFire& L, const FFire& R){ return Before(L.Key,R.Key); });
	auto Out = MakeShared<FRow>();
	for (int32 I=0; I<All.Num() && I<Limit; ++I)
	{
		auto Row = Clone(*All[I].Row);
		Row->SetBoolField(TEXT("runs"),RunsItself(*All[I].Source,*All[I].Row));
		Out->SetObjectField(All[I].Key,Row);
	}
	C.Output->SetObjectField(TEXT("warnings"),Out);
	C.Output->SetNumberField(TEXT("count"),Out->Values.Num());
	C.Output->SetBoolField(TEXT("more"),All.Num() > Limit);
	if (All.Num() > Limit) C.Output->SetStringField(TEXT("next"),All[int32(Limit)-1].Key);
	return true;
}

void RegisterState()
{
	FESGContext::Register(TEXT("director"), TEXT("director_migrate"), &ESG::Director::Migrate, TEXT("host source:id revision:int catalog:int to_catalog:count available:ids rename:object? session:id? provider:id? version:int? to_version:count? > revision:int catalog:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_publish"), &ESG::Director::Publish, TEXT("host source:id visibility:int viewers:object session:id? > visibility:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_view"), &ESG::Director::View, TEXT("live view source:id visibility:int? entry:id? > source:id value:id revision:int visibility:int live:int marker:id? due:int?"));
	FESGContext::Register(TEXT("director"), TEXT("director_encounters"), &ESG::Director::Encounters, TEXT("live view > encounters:object"));
	FESGContext::Register(TEXT("director"), TEXT("director_read"), &ESG::Director::Read, TEXT("live source:id? entry:id? visibility:int?"));
	FESGContext::Register(TEXT("director"), TEXT("director_pending"), &ESG::Director::Pending, TEXT("host source:id? state:id? participant:id? group:id? after:id? limit:count? > entries:object count:int next:id? due:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_warnings"), &ESG::Director::Warnings, TEXT("host source:id? due:bool? after:text? limit:count? > warnings:object count:int more:bool next:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_sources"), &ESG::Director::Sources, TEXT("host state:id? after:id? limit:count? > sources:object count:int next:id?"));
}
}
