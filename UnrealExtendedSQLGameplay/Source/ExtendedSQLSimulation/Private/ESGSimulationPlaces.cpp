// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationPlaces.h"
#include "ESGSimulationAgents.h"
#include "ESGSimulationDefinitions.h"
#include "ESGSimulationScenes.h"
#include "ESGSimulationUpkeep.h"

// Places with a capacity, the queue in front of them and the leases that the queue hands out.
namespace ESG::Simulation
{
static constexpr int32 MaxBypasses = 3, MaxMembers = 16, MaxGuestTickets = 16, ClosingPage = 48;
static constexpr int64 MostPriority = 100;

static bool IsLive(const FString& State) { return State == TEXT("waiting") || State == TEXT("reserved") || State == TEXT("occupied"); }
static bool HoldsUnits(const FString& State) { return State == TEXT("reserved") || State == TEXT("occupied"); }
static const FRow& CostsOf(const FRow& Ticket)
{
	static const FRow None;
	const FRow* Costs = Obj(Ticket, TEXT("costs"));
	return Costs ? *Costs : None;
}

/** The ticket was made for a place that has been replaced since. */
static bool IsStale(const FRow& Root, const FRow& Ticket)
{
	const FRow& Places = BankOf(Root);
	const FRow* Generations = Obj(Ticket, TEXT("generations"));
	for (const auto& Pair : CostsOf(Ticket).Values)
	{
		const FRow* Place = Allocation::BucketOf(Places, FString(*Pair.Key));
		if (!Place || !Generations || Int(*Generations, FString(*Pair.Key)) != Int(*Place, TEXT("generation"))) return true;
	}
	return false;
}

/** Units that somebody could take now. Nothing while the place is being cleared or nobody knows its state. */
static int64 FreeUnits(const FRow& Place)
{
	if (Bool(Place, TEXT("fenced")) || Str(Place, TEXT("geometry")) == TEXT("unknown")) return 0;
	return FMath::Max<int64>(0, Int(Place, TEXT("capacity")) - Int(Place, TEXT("used")));
}

static void AnnounceTicket(FContext& C, const FString& Key, const FString& Reason = {})
{
	FRow& T = Edit(C, TEXT("tickets"), Key);
	const int64 Told = Int(T, TEXT("told")) + 1;
	T.SetNumberField(TEXT("told"), Told);
	auto Event = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("ticket"), TEXT("holder"), TEXT("state"), TEXT("fence"), TEXT("until"), TEXT("scene"), TEXT("role")}) if (const FValue V = T.TryGetField(Field)) Event->SetField(Field, V);
	const auto Places = SortedKeys(CostsOf(T));
	if (Places.Num()) Event->SetStringField(TEXT("resource"), Places[0]);
	if (!Reason.IsEmpty()) Event->SetStringField(TEXT("reason"), Reason);
	Report(C, TEXT("simulation_ticket_changed"), Event, FString::Printf(TEXT("%s|%lld|%lld"), *Key, Int(T, TEXT("sequence")), Told));
}

/** From this tick on somebody may be served who could not be served before. */
static void Touch(FContext& C, const FRow& Costs)
{
	for (const auto& Pair : Costs.Values)
		if (const FRow* Place = Allocation::BucketOf(BankOf(*C.Root), FString(*Pair.Key)); Place && Int(*Place, TEXT("changed_at")) < C.Now) EditPlace(C, FString(*Pair.Key)).SetNumberField(TEXT("changed_at"), C.Now);
}
/** This one kept room from others for itself. When it leaves the line, they have their turn. */
static bool KeptRoom(const FRow& T) { return Str(T, TEXT("state")) == TEXT("waiting") && Int(T, TEXT("skips")) >= MaxBypasses; }

void LetPass(FContext& C, const FString& Key)
{
	if (const auto T = Hold(*C.Root, TEXT("tickets"), Key); T && KeptRoom(*T)) Touch(C, CostsOf(*T));
}

/** The name of everything that happens to a ticket by chance. */
static FString FateOf(const FString& Key, const FRow& T, const TCHAR* What) { return FString::Printf(TEXT("sim|ticket|%s|%lld|%lld|%s"), *Key, Int(T, TEXT("sequence")), Int(T, TEXT("served")), What); }

/** Count again what is really leased. Only for a place whose numbers disagree with its leases. */
static void Recount(FContext& C, const FString& Resource)
{
	int64 Used = 0;
	Each(Obj(BankOf(*C.Root), TEXT("leases")), [&](const FString&, const FRow& Lease) { Used += FMath::Max<int64>(0, Int(CostsOf(Lease), Resource)); });
	EditPlace(C, Resource).SetNumberField(TEXT("used"), Used);
}

static void GiveBack(FContext& C, const FString& Key, const FRow& T)
{
	FRow& Places = Bank(C);
	if (!Allocation::Release(Places, Key, Str(T, TEXT("holder")), Int(T, TEXT("fence"))))
	{
		// The lease is gone or belongs to somebody else. Trust the leases, not the counter.
		if (Allocation::Matches(Allocation::Lease(Places, Key), Str(T, TEXT("holder")), Int(T, TEXT("fence")))) Ensure(Places, TEXT("leases")).RemoveField(Key);
		for (const auto& Pair : CostsOf(T).Values) if (Allocation::BucketOf(BankOf(*C.Root), FString(*Pair.Key))) Recount(C, FString(*Pair.Key));
	}
	Touch(C, CostsOf(T));
	for (const FValue& Member : Arr(T, TEXT("members"))) Uncommit(C, TextOf(Member), BodyLane, TEXT("ticket|") + Key);
}

/** The steps that keep another owner of the same place informed. */
static TArray<FValue> StepsOfPlaces(const FRow& Root, const FRow& T, const TCHAR* Field)
{
	TArray<FValue> Out;
	for (const FString& Name : SortedKeys(CostsOf(T)))
		if (const FRow* Place = Allocation::BucketOf(BankOf(Root), Name)) Out.Append(Arr(*Place, Field));
	return Out;
}

/** The own notes of the line are nobody's business. */
static void Trim(FRow& Ticket)
{
	for (const TCHAR* Field : {TEXT("grant_when"), TEXT("fallback"), TEXT("issuer"), TEXT("guest"), TEXT("from"), TEXT("granted_at"), TEXT("served"), TEXT("told"), TEXT("ended"), TEXT("closed_at")}) Ticket.RemoveField(Field);
}

static FRow NamesOf(const FString& Key, const FRow& T)
{
	const auto Places = SortedKeys(CostsOf(T));
	FRow Names;
	Names.SetStringField(TEXT("ticket"), Key);
	Names.SetStringField(TEXT("holder"), Str(T, TEXT("holder")));
	Names.SetStringField(TEXT("resource"), Places.Num() ? Places[0] : FString());
	return Names;
}

bool EndTicket(FContext& C, const FString& Key, const TCHAR* State, const FString& Reason)
{
	const auto T = Hold(*C.Root, TEXT("tickets"), Key);
	if (!T || !IsLive(Str(*T, TEXT("state")))) return true;
	const bool bHeld = HoldsUnits(Str(*T, TEXT("state"))), bReleased = FCString::Strcmp(State, TEXT("released")) == 0 || FCString::Strcmp(State, TEXT("redirected")) == 0;
	const bool bServed = Str(*T, TEXT("state")) == TEXT("occupied");
	if (bHeld) GiveBack(C, Key, *T);
	else if (KeptRoom(*T)) Touch(C, CostsOf(*T));
	FRow& Row = Edit(C, TEXT("tickets"), Key);
	Row.SetStringField(TEXT("state"), State);
	if (Reason.IsEmpty()) Row.RemoveField(TEXT("reason"));
	else Row.SetStringField(TEXT("reason"), Reason);
	if (const FString Agent = Str(*T, TEXT("route_agent")); !Agent.IsEmpty() && FCString::Strcmp(State, TEXT("redirected")) != 0)
	{
		const FRow* Worker = Find(*C.Root, TEXT("agents"), Agent);
		const FRow* Route = Worker ? Obj(*Worker, TEXT("route")) : nullptr;
		if (Route && Str(*Route, TEXT("ticket")) == Key && Int(*Route, TEXT("fence")) == Int(*T, TEXT("fence"))) StopRoute(C, Agent, C.Now, TEXT("waiting"));
	}
	if (const FString Holder = Str(*T, TEXT("holder")); const FRow* Worker = Find(*C.Root, TEXT("agents"), Holder))
		if (Str(*Worker, TEXT("stop")) == Key) Edit(C, TEXT("agents"), Holder).RemoveField(TEXT("stop"));
	AnnounceTicket(C, Key, Reason);
	Close(C, TEXT("tickets"), Key, {TEXT("grant_when"), TEXT("fallback"), TEXT("retry_at"), TEXT("skips")});
	const auto Names = NamesOf(Key, *T);
	{
		const FOccasion End(C, FateOf(Key, *T, State));
		const FString Issuer = Str(*T, TEXT("issuer"));
		if (bHeld)
		{
			const FAuthor Host(C, Issuer);
			RunOrOwe(C, TEXT("place"), Key, StepsOfPlaces(*C.Root, *T, TEXT("unclaim")), Issuer, Names);
		}
		// Whoever wanted the place gets the second best answer, exactly once. Somebody who was there needs none. What a
		// guest has asked for never gets the rights of the host, however much later it runs.
		const FAuthor Author(C, Issuer, Bool(*T, TEXT("guest")));
		if (!bReleased && !bServed) RunOrOwe(C, TEXT("ticket"), Key, Arr(*T, TEXT("fallback")), Issuer, Names);
	}
	if (const FString Scene = Str(*T, TEXT("scene")); !bReleased && !Scene.IsEmpty()) LosePlace(C, Scene, Key, State);
	return C.Error.IsEmpty();
}

void ReleaseHolder(FContext& C, const FString& Holder)
{
	TArray<FString> Own;
	Each(Rows(*C.Root, TEXT("tickets")), [&](const FString& Key, const FRow& T) { if (Str(T, TEXT("holder")) == Holder && IsLive(Str(T, TEXT("state")))) Own.Add(Key); });
	Own.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	for (const FString& Key : Own) EndTicket(C, Key, TEXT("released"));
}

void LeaveGroups(FContext& C, const FString& Member)
{
	TArray<FString> Shared;
	Each(Rows(*C.Root, TEXT("tickets")), [&](const FString& Key, const FRow& T) { if (Arr(T, TEXT("members")).ContainsByPredicate([&](const FValue& V) { return TextOf(V) == Member; })) Shared.Add(Key); });
	for (const FString& Key : Shared)
	{
		FRow& T = Edit(C, TEXT("tickets"), Key);
		const auto Left = Arr(T, TEXT("members")).FilterByPredicate([&](const FValue& V) { return TextOf(V) != Member; });
		if (Left.Num()) T.SetArrayField(TEXT("members"), Left);
		else T.RemoveField(TEXT("members"));
		Uncommit(C, Member, BodyLane, TEXT("ticket|") + Key);
	}
}

/** Move a ticket to another place. It keeps its rank in the queue, and a holder has to be served again. */
static bool Redirect(FContext& C, const FString& Key, const FString& From, const FString& To)
{
	const auto T = Hold(*C.Root, TEXT("tickets"), Key);
	const FRow* Target = Allocation::BucketOf(BankOf(*C.Root), To);
	const int64 Units = Int(CostsOf(*T), From);
	if (From != To && (!Target || CostsOf(*T).HasField(To) || Units > Int(*Target, TEXT("size"), Int(*Target, TEXT("capacity"))))) return false;
	const int64 Generation = Target ? Int(*Target, TEXT("generation")) : 0;
	const bool bHeld = HoldsUnits(Str(*T, TEXT("state")));
	if (bHeld)
	{
		GiveBack(C, Key, *T);
		if (const FString Agent = Str(*T, TEXT("route_agent")); !Agent.IsEmpty())
		{
			const FRow* Worker = Find(*C.Root, TEXT("agents"), Agent);
			const FRow* Route = Worker ? Obj(*Worker, TEXT("route")) : nullptr;
			if (Route && Str(*Route, TEXT("ticket")) == Key) StopRoute(C, Agent, C.Now, TEXT("waiting"));
		}
		const FOccasion End(C, FateOf(Key, *T, TEXT("moved")));
		RunOrOwe(C, TEXT("place"), Key, StepsOfPlaces(*C.Root, *T, TEXT("unclaim")), Str(*T, TEXT("issuer")), NamesOf(Key, *T));
		if (!Find(*C.Root, TEXT("tickets"), Key)) return true;
	}
	else if (KeptRoom(*T)) Touch(C, CostsOf(*T));
	FRow& Row = Edit(C, TEXT("tickets"), Key);
	// The rank in the line counts from the arrival, a new lease only from now.
	Row.SetNumberField(TEXT("from"), C.Now);
	if (From != To)
	{
		FRow& Costs = Ensure(Row, TEXT("costs"));
		Costs.RemoveField(From);
		Costs.SetNumberField(To, Units);
		FRow& Generations = Ensure(Row, TEXT("generations"));
		Generations.RemoveField(From);
		Generations.SetNumberField(To, Generation);
	}
	Row.SetStringField(TEXT("state"), TEXT("waiting"));
	if (bHeld) Row.SetNumberField(TEXT("until"), FMath::Min(LastTick, C.Now + FMath::Max<int64>(1, Int(Row, TEXT("wait"), Int(Row, TEXT("ttl"), 1)))));
	for (const TCHAR* Field : {TEXT("fence"), TEXT("route_agent"), TEXT("route_revision"), TEXT("ready_at"), TEXT("confirmed"), TEXT("retry_at"), TEXT("reason")}) Row.RemoveField(Field);
	AnnounceTicket(C, Key, From != To ? TEXT("redirected") : TEXT("requeued"));
	return true;
}

int32 ClearPlace(FContext& C, const FString& Resource, int32 Limit)
{
	const auto Place = [&]() -> const FRow* { return Allocation::BucketOf(BankOf(*C.Root), Resource); };
	if (!Place()) return 0;
	const FString To = Str(*Place(), TEXT("redirect")), Policy = Str(*Place(), TEXT("holders"), TEXT("revoke"));
	const int64 Generation = Int(*Place(), TEXT("generation"));
	struct FEntry { FString Key; int32 Rank; int64 Fence; bool bOld; };
	TArray<FEntry> Entries;
	Each(Rows(*C.Root, TEXT("tickets")), [&](const FString& Key, const FRow& T)
	{
		const FString State = Str(T, TEXT("state"));
		if (!CostsOf(T).HasField(Resource) || !IsLive(State)) return;
		const FRow* Generations = Obj(T, TEXT("generations"));
		const bool bOld = !Generations || Int(*Generations, Resource) != Generation, bWaiting = State == TEXT("waiting");
		if (bWaiting && !bOld && To.IsEmpty()) return;
		// Expired claims go first, then the newest reservations, then whoever arrived last.
		const int32 Rank = Int(T, TEXT("until")) <= C.Now ? 0 : bWaiting ? 1 : State == TEXT("reserved") ? 2 : 3;
		Entries.Add({Key, Rank, bWaiting ? -Int(T, TEXT("sequence")) : Int(T, TEXT("fence")), bOld});
	});
	Entries.Sort([](const FEntry& L, const FEntry& R)
	{
		if (L.Rank != R.Rank) return L.Rank < R.Rank;
		return L.Fence == R.Fence ? L.Key.Compare(R.Key, ESearchCase::CaseSensitive) < 0 : L.Fence > R.Fence;
	});
	int32 Done = 0;
	bool bMore = false;
	for (const FEntry& Entry : Entries)
	{
		// The steps of the last one may have ended others, or the place itself.
		if (!Place()) return Done;
		const auto T = Hold(*C.Root, TEXT("tickets"), Entry.Key);
		if (!T) continue;
		const bool bHeld = HoldsUnits(Str(*T, TEXT("state")));
		if (bHeld && !Entry.bOld && Entry.Rank && (Policy == TEXT("drain") || Allocation::Load(BankOf(*C.Root), Resource) <= Int(*Place(), TEXT("capacity")))) continue;
		if (Done >= Limit || !HasRoom(C)) { bMore = true; break; }
		++Done;
		if (Entry.Rank == 0)
		{
			// Its own end came before this change.
			TGuardValue<int64> Stamp(C.Now, FMath::Min(C.Now, Int(*T, TEXT("until"))));
			EndTicket(C, Entry.Key, TEXT("expired"));
		}
		else if (!To.IsEmpty() && Redirect(C, Entry.Key, Resource, To)) {}
		else if (bHeld && !Entry.bOld && Policy == TEXT("requeue")) Redirect(C, Entry.Key, Resource, Resource);
		else EndTicket(C, Entry.Key, bHeld ? TEXT("revoked") : TEXT("cancelled"), TEXT("place_changed"));
		if (!C.Error.IsEmpty()) return Done;
	}
	const FRow* Now = Place();
	if (!Now) return Done;
	if (Bool(*Now, TEXT("fenced")) != bMore || (!bMore && Now->HasField(TEXT("redirect"))))
	{
		FRow& Bucket = EditPlace(C, Resource);
		if (bMore) Bucket.SetBoolField(TEXT("fenced"), true);
		else
		{
			for (const TCHAR* Field : {TEXT("fenced"), TEXT("redirect")}) Bucket.RemoveField(Field);
			Bucket.SetNumberField(TEXT("changed_at"), C.Now);
		}
	}
	// Nobody is left. The record only keeps the generation, so a later place of this name starts behind it.
	if (!bMore && Bool(*Place(), TEXT("removed"))) Close(C, TEXT("buckets"), Resource, {TEXT("claim"), TEXT("unclaim"), TEXT("changed_at")});
	return Done;
}

static bool Resource(FContext& C, const FRow& Input)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const auto Whole = Completed(C, TEXT("slot"), Input);
	if (!Whole) return false;
	const FRow& A = *Whole;
	const FString Key = Str(A, TEXT("resource"));
	const auto Old = Allocation::BucketOf(BankOf(*C.Root), Key) ? Clone(*Allocation::BucketOf(BankOf(*C.Root), Key)).ToSharedPtr() : nullptr;
	const FRow* Past = Old ? nullptr : Find(*C.Root, TEXT("ended"), TEXT("buckets|") + Key);
	const int64 Before = Old ? Int(*Old, TEXT("generation")) : Past ? Int(*Past, TEXT("generation")) : 0;
	const bool bRemove = Bool(A, TEXT("remove"));
	if (bRemove && !Old) return C.Fail(TEXT("unknown_handle"));
	if (bRemove && (Int(A, TEXT("generation"), Before) != Before || A.HasField(TEXT("capacity")) || A.HasField(TEXT("holders")))) return C.Fail(TEXT("old_generation"));
	const int64 Generation = bRemove ? Before + 1 : Positive(A, TEXT("generation"), Old ? Before : Before + 1);
	const int64 Capacity = bRemove ? 0 : Int(A, TEXT("capacity"), A.HasField(TEXT("capacity")) || !Old ? -1 : Int(*Old, TEXT("capacity")));
	const FString Admission = Str(A, TEXT("admission"), TEXT("auto")), Holders = Str(A, TEXT("holders"), TEXT("revoke")), Geometry = Str(A, TEXT("geometry"), TEXT("known"));
	const FString To = Str(A, TEXT("redirect")), Visible = Str(A, TEXT("visible"), TEXT("all"));
	if (Capacity < 0 || Capacity > MAX_int32 || !Generation || !Id(Key)) return C.Fail(TEXT("invalid_capacity"));
	if (!OptionalIds(A, {TEXT("admission"), TEXT("holders"), TEXT("geometry"), TEXT("redirect"), TEXT("capacity_by"), TEXT("visible")}) || !IdList(A, TEXT("roles")) ||
		(Admission != TEXT("auto") && Admission != TEXT("host")) || (Holders != TEXT("revoke") && Holders != TEXT("drain") && Holders != TEXT("requeue")) ||
		(Geometry != TEXT("known") && Geometry != TEXT("unknown")) || (Visible != TEXT("all") && Visible != TEXT("host")) || To == Key ||
		!OptionalIntegers(A, {TEXT("wait"), TEXT("ttl")}, 1, LastTick) || !OptionalIntegers(A, {TEXT("priority")}, 0, 100) ||
		!OptionalFields(A, EJson::Array, {TEXT("claim"), TEXT("unclaim")}) || !OptionalFields(A, EJson::Boolean, {TEXT("confirm"), TEXT("remove")})) return C.Fail(TEXT("invalid_place"));
	if (const FString By = Str(A, TEXT("capacity_by")); !By.IsEmpty() && !Providers::VersionOf(By)) return C.Fail(TEXT("missing_provider"));
	if (Old ? Generation < Before || Bool(*Old, TEXT("removed")) : Generation <= Before) return C.Fail(TEXT("old_generation"));
	const int64 Revision = Old ? Int(*Old, TEXT("revision")) : 0;
	if (A.HasField(TEXT("revision")) && Int(A, TEXT("revision"), -1) != Revision) return C.Fail(TEXT("capacity_changed"));
	if (const FRow* Target = To.IsEmpty() ? nullptr : Allocation::BucketOf(BankOf(*C.Root), To); !To.IsEmpty() && (!Target || Bool(*Target, TEXT("removed")))) return C.Fail(TEXT("unknown_handle"));
	// The new generation and capacity count from now on. That is the fence: no old handle works any more,
	// however long it takes to tell all the people who held one.
	const bool bReplaced = Old && Generation != Int(*Old, TEXT("generation"));
	FRow& Bucket = EditPlace(C, Key);
	if (!Old) BeBorn(C, Bucket);
	Bucket.SetNumberField(TEXT("capacity"), Capacity);
	Bucket.SetNumberField(TEXT("generation"), Generation);
	Bucket.SetNumberField(TEXT("revision"), Revision + 1);
	Bucket.SetNumberField(TEXT("size"), FMath::Max(Capacity, Old && !bReplaced ? Int(*Old, TEXT("size"), Int(*Old, TEXT("capacity"))) : int64(0)));
	// Whoever could not be served in the old place is served from now on, not from the day on which the place was opened.
	auto Differs = [&](const TCHAR* Field, const TCHAR* Default) { return A.HasField(Field) && Str(A, Field) != Str(*Old, Field, Default); };
	if (!Old || bReplaced || Capacity != Int(*Old, TEXT("capacity")) || Differs(TEXT("geometry"), TEXT("known")) || Differs(TEXT("admission"), TEXT("auto")) || Differs(TEXT("capacity_by"), TEXT("")))
	{
		Bucket.SetNumberField(TEXT("changed_at"), C.Now);
		// Whoever waits for this place and others may have kept room in all of them. That can be over now.
		TArray<FString> Keepers;
		Each(Rows(*C.Root, TEXT("tickets")), [&](const FString& Ticket, const FRow& T) { if (KeptRoom(T) && CostsOf(T).Values.Num() > 1 && CostsOf(T).HasField(Key)) Keepers.Add(Ticket); });
		for (const FString& Ticket : Keepers) LetPass(C, Ticket);
	}
	for (const TCHAR* Field : {TEXT("admission"), TEXT("holders"), TEXT("geometry"), TEXT("roles"), TEXT("wait"), TEXT("ttl"), TEXT("priority"), TEXT("claim"), TEXT("unclaim"), TEXT("confirm"),
		TEXT("capacity_by"), TEXT("visible"), TEXT("redirect")})
		if (const FValue V = A.TryGetField(Field)) Bucket.SetField(Field, V);
	if (bRemove) Bucket.SetBoolField(TEXT("removed"), true);
	if (Old && (bReplaced || Capacity < Int(*Old, TEXT("capacity")) || !To.IsEmpty() || Bool(*Old, TEXT("fenced")))) ClearPlace(C, Key, ClosingPage);
	else if (Bucket.HasField(TEXT("redirect"))) Bucket.RemoveField(TEXT("redirect"));
	if (!C.Error.IsEmpty()) return false;
	const auto After = CopyOf(*C.Root, TEXT("buckets"), Key);
	if (After->Values.IsEmpty()) return C.Fail(TEXT("unknown_handle"));
	if (Old)
	{
		auto Event = MakeShared<FRow>();
		Event->SetStringField(TEXT("resource"), Key);
		for (const TCHAR* Field : {TEXT("generation"), TEXT("capacity"), TEXT("revision"), TEXT("geometry"), TEXT("removed")}) if (const FValue V = After->TryGetField(Field)) Event->SetField(Field, V);
		Report(C, TEXT("simulation_place_changed"), Event, FString::Printf(TEXT("%s|%s|%lld"), *Key, *RunOf(*After), Revision + 1));
	}
	C.Output = After;
	const bool bMore = Bool(*After, TEXT("fenced"));
	for (const TCHAR* Field : {TEXT("claim"), TEXT("unclaim"), TEXT("changed_at"), TEXT("ended"), TEXT("closed_at"), TEXT("fenced"), TEXT("born")}) C.Output->RemoveField(Field);
	C.Output->SetBoolField(TEXT("more"), bMore);
	return true;
}

/** Defaults of a ticket come from the first of its places that has them. */
static int64 FromPlaces(const FRow& Root, const FRow& Costs, const TCHAR* Field, int64 Fallback)
{
	for (const FString& Name : SortedKeys(Costs))
		if (const FRow* Place = Allocation::BucketOf(BankOf(Root), Name); Place && Place->HasField(Field)) return Int(*Place, Field, Fallback);
	return Fallback;
}

int64 LastTicket(const FRow& Root)
{
	const FRow* State = Obj(Root, TEXT("simulation"));
	if (State && State->HasField(TEXT("ticket_sequence"))) return Int(*State, TEXT("ticket_sequence"));
	// Earlier releases numbered the queue by its length.
	int64 Last = 0;
	Each(Rows(Root, TEXT("tickets")), [&](const FString&, const FRow& T) { Last = FMath::Max(Last, Int(T, TEXT("sequence"))); });
	return Last;
}

static bool Ticket(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("ticket")), Holder = Str(A, TEXT("holder"), C.Issuer);
	if (C.bResolvedIntent && Holder != C.Issuer) return C.Fail(TEXT("wrong_holder"));
	const FRow* Costs = Obj(A, TEXT("costs"));
	const FRow* Generations = Obj(A, TEXT("generations"));
	if (!Id(Key) || !Id(Holder) || Known(*C.Root, TEXT("tickets"), Key) || !Costs || Costs->Values.IsEmpty() || Costs->Values.Num() > 64 ||
		(A.HasField(TEXT("generations")) && !Generations) || !OptionalIds(A, {TEXT("holder"), TEXT("role")}) || !IdList(A, TEXT("members")) || Arr(A, TEXT("members")).Num() > MaxMembers ||
		!OptionalFields(A, EJson::Array, {TEXT("fallback")})) return C.Fail(TEXT("invalid_ticket"));
	// A mistake is found now and not when the time is up. A guest cannot leave behind what only the host may do.
	if (const FString Why = BadAuthored(C, A, TEXT("ticket")); !Why.IsEmpty()) return C.Fail(Why);
	const int64 Longest = LastTick - C.Now;
	const int64 Wait = A.HasField(TEXT("wait")) ? Positive(A, TEXT("wait"), 0, Longest) : FromPlaces(*C.Root, *Costs, TEXT("wait"), 0);
	const int64 Ttl = A.HasField(TEXT("ttl")) ? Positive(A, TEXT("ttl"), 0, Longest) : FromPlaces(*C.Root, *Costs, TEXT("ttl"), 0);
	if (!Wait || !Ttl || Wait > Longest || Ttl > Longest || !OptionalIntegers(A, {TEXT("priority")}, 0, 100) || !OptionalIntegers(A, {TEXT("route_revision")}, 1, MAX_int32) ||
		!OptionalIntegers(A, {TEXT("ready_at")}, C.Now)) return C.Fail(TEXT("invalid_ticket"));
	const FRow* Worker = Find(*C.Root, TEXT("agents"), Holder);
	const FString Role = Str(A, TEXT("role"), Worker ? Str(*Worker, TEXT("role")) : FString());
	auto Current = MakeShared<FRow>();
	for (const FString& Name : SortedKeys(*Costs))
	{
		const FRow* Place = Allocation::BucketOf(BankOf(*C.Root), Name);
		if (!Place || Bool(*Place, TEXT("removed")) || (Generations && Int(*Generations, Name) != Int(*Place, TEXT("generation")))) return C.Fail(TEXT("stale_destination"));
		// A place that is closed for a while still has its size. One can wait for it to open again.
		if (!Positive(*Costs, Name, 0, FMath::Max(Int(*Place, TEXT("capacity")), Int(*Place, TEXT("size"))))) return C.Fail(TEXT("impossible_ticket"));
		const auto& Roles = Arr(*Place, TEXT("roles"));
		if (Roles.Num() && !Roles.ContainsByPredicate([&](const FValue& V) { return TextOf(V) == Role; })) return C.Fail(TEXT("wrong_role"));
		Current->SetField(Name, Place->TryGetField(TEXT("generation")));
	}
	if (C.bResolvedIntent)
	{
		int32 Own = 0;
		Each(Rows(*C.Root, TEXT("tickets")), [&](const FString&, const FRow& T) { Own += Str(T, TEXT("holder")) == Holder && IsLive(Str(T, TEXT("state"))); });
		if (Own >= MaxGuestTickets) return C.Fail(TEXT("too_many_tickets"));
	}
	const int64 Sequence = LastTicket(*C.Root) + 1;
	Header(C).SetNumberField(TEXT("ticket_sequence"), Sequence);
	auto T = MakeShared<FRow>();
	T->SetStringField(TEXT("ticket"), Key);
	T->SetStringField(TEXT("holder"), Holder);
	T->SetStringField(TEXT("issuer"), C.Issuer);
	T->SetStringField(TEXT("state"), TEXT("waiting"));
	T->SetNumberField(TEXT("priority"), A.HasField(TEXT("priority")) ? Int(A, TEXT("priority")) : FromPlaces(*C.Root, *Costs, TEXT("priority"), 0));
	T->SetNumberField(TEXT("enqueued"), C.Now);
	T->SetNumberField(TEXT("sequence"), Sequence);
	T->SetNumberField(TEXT("until"), C.Now + Wait);
	T->SetNumberField(TEXT("wait"), Wait);
	T->SetNumberField(TEXT("ttl"), Ttl);
	T->SetObjectField(TEXT("costs"), Clone(*Costs));
	T->SetObjectField(TEXT("generations"), Current);
	if (!Role.IsEmpty()) T->SetStringField(TEXT("role"), Role);
	if (C.bResolvedIntent) T->SetBoolField(TEXT("guest"), true);
	for (const TCHAR* Field : {TEXT("route_revision"), TEXT("ready_at"), TEXT("members"), TEXT("grant_when"), TEXT("fallback")}) if (const FValue V = A.TryGetField(Field)) T->SetField(Field, V);
	PutRow(C, TEXT("tickets"), Key, T);
	C.Output = Clone(*T);
	Trim(*C.Output);
	return true;
}

/** What the line needs to know about a place, read once for everybody. */
struct FPlaceNow
{
	int64 Capacity = 0, Free = 0, Changed = 0;
	bool bOpen = false;
};

/** Somebody in the line. The name points into the family, which nobody changes while the line is looked at. */
struct FWaiting
{
	const FString* Key = nullptr;
	/** Places by their index, and units. */
	TArray<TPair<int32,int64>,TInlineAllocator<4>> Costs;
	/** Earliest tick for a claim, for a grant, and the end of the wait. Whoever has room waits for the last change of the
	 * place. Without room nothing has to change first. */
	int64 From = 0, At = 0, Until = 0;
	int64 Enqueued = 0, Sequence = 0, Skips = 0;
	/** Priority in milliseconds of waiting, less the tick of the arrival. It orders the line at every tick, because
	 * everybody ages at the same speed, until somebody reaches the ceiling. */
	int64 Rank = 0;
	/** Room for this one alone, and room at all while the place has its present size. */
	bool bFits = false, bPossible = false;

	/** From this tick on the priority is at its ceiling. There the oldest number counts. */
	int64 Ceiling() const { return MostPriority * 1000 - Rank; }
	bool IsBefore(const FWaiting& R, int64 Tick) const
	{
		const bool bTop = Tick >= Ceiling(), bOtherTop = Tick >= R.Ceiling();
		if (bTop != bOtherTop) return bTop;
		return bTop || Rank == R.Rank ? Sequence < R.Sequence : Rank > R.Rank;
	}
};

struct FLine
{
	TMap<FString,int32> Names;
	TArray<FPlaceNow> Places;
	TArray<FWaiting> Waiting;

	int32 IndexOf(const FRow& All, const FString& Name, bool bAutomatic)
	{
		if (const int32* Known = Names.Find(Name)) return *Known;
		FPlaceNow& Now = Places.AddDefaulted_GetRef();
		if (const FRow* Place = Obj(All, Name))
		{
			// Without an answer of the host nobody goes to a place that it admits to itself.
			Now.bOpen = !bAutomatic || Str(*Place, TEXT("admission")) != TEXT("host");
			Now.Capacity = Int(*Place, TEXT("capacity"));
			Now.Free = FreeUnits(*Place);
			Now.Changed = Int(*Place, TEXT("changed_at"));
		}
		return Names.Add(Name, Places.Num() - 1);
	}
};

static FLine LineOf(const FRow& Root, bool bAutomatic)
{
	static const FString State(TEXT("state")), Costs(TEXT("costs")), Sequence(TEXT("sequence")), Skips(TEXT("skips")), Priority(TEXT("priority")), Enqueued(TEXT("enqueued")), Until(TEXT("until")),
		Held(TEXT("held")), Retry(TEXT("retry_at")), From(TEXT("from"));
	FLine Line;
	const FRow* All = Rows(Root, TEXT("tickets"));
	const FRow* Places = Obj(BankOf(Root), TEXT("buckets"));
	if (!All || !Places) return Line;
	auto Fits = [&](const FRow& T)
	{
		const FValue* Needs = T.Values.Find(*Costs);
		const FRow* Units = Needs ? AsRow(*Needs) : nullptr;
		if (!Units || Units->Values.IsEmpty()) return false;
		for (const auto& Pair : Units->Values)
		{
			const FPlaceNow& Place = Line.Places[Line.IndexOf(*Places, FString(*Pair.Key), bAutomatic)];
			if (!Place.bOpen || Quick(&Pair.Value, MAX_int64) > Place.Free) return false;
		}
		return true;
	};
	// Most of the time nobody fits, and one look at the costs of each ticket is enough to know that.
	bool bAny = false;
	for (const auto& Pair : All->Values)
		if (const FRow* T = AsRow(Pair.Value); T && Fits(*T) && QuickIs(*T, State, TEXT("waiting")) && !T->Values.Contains(*Held)) { bAny = true; break; }
	if (!bAny) return Line;
	Line.Waiting.Reserve(All->Values.Num());
	Each(All, [&](const FString& Key, const FRow& T)
	{
		if (!QuickIs(T, State, TEXT("waiting")) || T.Values.Contains(*Held)) return;
		FWaiting W;
		W.bFits = Fits(T);
		W.bPossible = true;
		int64 Changed = 0;
		for (const auto& Pair : CostsOf(T).Values)
		{
			const int32 Index = Line.IndexOf(*Places, FString(*Pair.Key), bAutomatic);
			const FPlaceNow& Place = Line.Places[Index];
			if (!Place.bOpen) return;
			W.Costs.Emplace(Index, Quick(&Pair.Value, MAX_int64));
			W.bPossible &= W.Costs.Last().Value <= Place.Capacity;
			Changed = FMath::Max(Changed, Place.Changed);
		}
		W.Key = &Key;
		W.Sequence = Quick(T, Sequence);
		W.Skips = Quick(T, Skips);
		W.Enqueued = Quick(T, Enqueued);
		W.Rank = FMath::Clamp<int64>(Quick(T, Priority), 0, MostPriority) * 1000 - W.Enqueued;
		W.Until = Quick(T, Until);
		// The rank counts from the arrival in the line. A move to another place keeps it, but nobody was served there before.
		W.From = FMath::Max3(W.Enqueued, Quick(T, From), Quick(T, Retry));
		W.At = W.bFits ? FMath::Max(W.From, Changed) : W.From;
		Line.Waiting.Add(MoveTemp(W));
	});
	return Line;
}

/** A request that was overtaken too often and could be served in a place of this size keeps the room that becomes free
 * until there is enough of it. It does so in all of its places, also while somebody in front of it waits for one of them. */
static bool Blocks(const FWaiting& W) { return W.Skips >= MaxBypasses && W.bPossible; }
static bool HasRoomFor(const FLine& Line, const FWaiting& W)
{
	for (const auto& Cost : W.Costs) if (Cost.Value > Line.Places[Cost.Key].Free) return false;
	return true;
}
static bool Meets(const FWaiting& L, const FWaiting& R)
{
	for (const auto& Cost : L.Costs) if (R.Costs.ContainsByPredicate([&](const auto& Need) { return Need.Key == Cost.Key; })) return true;
	return false;
}

/** The first tick at which nobody keeps the room from this one, or -1. Somebody who has room by now kept what there was
 * until then. When a wait ends, the place changes, and the line is looked at again. So apart from that only the ceiling
 * of the priority can change the order by itself. */
static int64 OpenFrom(const FLine& Line, const TArray<int32>& Blockers, const FWaiting& W)
{
	const int64 Top = W.Ceiling();
	for (int64 Tick = W.At; ;)
	{
		int64 End = -1;
		for (const int32 I : Blockers)
		{
			const FWaiting& B = Line.Waiting[I];
			const int64 Through = B.bFits ? FMath::Min(B.At, B.Until) : B.Until;
			if (B.From > Tick || Tick >= Through || W.IsBefore(B, Tick) || !Meets(W, B)) continue;
			End = B.bFits ? Through : MAX_int64;
			break;
		}
		if (End < 0) return Tick < W.Until ? Tick : -1;
		if (Tick < Top) End = FMath::Min(End, Top);
		if (End >= W.Until) return -1;
		Tick = End;
	}
}

/** One pass over the line as it stood at a tick. Passed names the tickets that each grant overtakes. Another look after
 * each grant would serve the same people, so the size of a page changes nothing. */
static void Serve(FLine& Line, int64 Tick, int32 Limit, const FRow* Named, FQueue& Out)
{
	Line.Waiting.Sort([Tick](const FWaiting& L, const FWaiting& R) { return L.IsBefore(R, Tick); });
	TBitArray<> Kept(false, Line.Places.Num());
	auto Keep = [&](const FWaiting& W) { if (Blocks(W) && !HasRoomFor(Line, W)) for (const auto& Cost : W.Costs) Kept[Cost.Key] = true; };
	TArray<FWaiting*> Deferred, Early;
	auto Defer = [&](FWaiting& W)
	{
		// Whoever could not even enter an empty place is not overtaken by those who can.
		if (!W.bPossible) return;
		Deferred.Add(&W);
		Keep(W);
	};
	for (FWaiting& W : Line.Waiting)
	{
		if (Out.Grants.Num() >= Limit) break;
		// Whoever still waited at that tick has a claim, also if the wait is over by now.
		if (W.From > Tick || W.Until <= Tick) continue;
		// The host may look at single tickets before they are served. The others are none of its business.
		if (Named && Named->HasField(*W.Key) && !Bool(*Named, *W.Key)) continue;
		const bool bRoom = HasRoomFor(Line, W);
		if (bRoom && W.At > Tick)
		{
			// The place has changed later than this tick. Its turn comes then, unless somebody takes the room now. Whoever
			// was overtaken too often has kept it until then.
			Early.Add(&W);
			if (Blocks(W)) for (const auto& Cost : W.Costs) Kept[Cost.Key] = true;
			continue;
		}
		if (!bRoom || W.Costs.ContainsByPredicate([&](const auto& Cost) { return bool(Kept[Cost.Key]); })) { Defer(W); continue; }
		for (const auto& Cost : W.Costs) Line.Places[Cost.Key].Free -= Cost.Value;
		// Only a grant that takes units from somebody who waits counts as overtaking. Looking at the queue does not.
		TArray<FString> Overtaken;
		for (FWaiting* Earlier : Deferred)
		{
			if (!Meets(*Earlier, W)) continue;
			Overtaken.Add(*Earlier->Key);
			++Earlier->Skips;
			Keep(*Earlier);
		}
		Out.Grants.Add(*W.Key);
		Out.Passed.Add(MoveTemp(Overtaken));
		for (int32 I = Early.Num() - 1; I >= 0; --I)
			if (!HasRoomFor(Line, *Early[I]))
			{
				Defer(*Early[I]);
				Early.RemoveAt(I);
			}
	}
}

FQueue LookAtQueue(const FRow& Root, int32 Limit, int64 Through)
{
	FQueue Out;
	FLine Line = LineOf(Root, true);
	TArray<int32> Blockers;
	for (int32 I = 0; I < Line.Waiting.Num(); ++I) if (Blocks(Line.Waiting[I])) Blockers.Add(I);
	// Serve the line as it stood when room became free, not as it stands when somebody finds out.
	for (const FWaiting& W : Line.Waiting)
		if (W.bFits && (Out.At < 0 || W.At < Out.At))
			if (const int64 Tick = OpenFrom(Line, Blockers, W); Tick >= 0 && (Out.At < 0 || Tick < Out.At)) Out.At = Tick;
	if (Out.At < 0 || Out.At > Through) return Out;
	Serve(Line, Out.At, Limit, nullptr, Out);
	// A tick at which nobody is served is never due. Otherwise the world would ask for it again and again.
	if (Out.Grants.IsEmpty()) Out.At = -1;
	return Out;
}

static int64 RetryDelay(int64 Tries) { return FMath::Min<int64>(8000, 250 * (int64(1) << FMath::Clamp<int64>(Tries, 0, 5))); }

bool GrantTicket(FContext& C, const FString& Key)
{
	const auto T = Hold(*C.Root, TEXT("tickets"), Key);
	// Steps of the one before may have ended this ticket.
	if (!T || Str(*T, TEXT("state")) != TEXT("waiting")) return false;
	const FRow& Costs = CostsOf(*T);
	const FString Holder = Str(*T, TEXT("holder"));
	const bool bKept = KeptRoom(*T);
	const auto Names = NamesOf(Key, *T);
	const FOccasion Fate(C, FateOf(Key, *T, TEXT("grant")));
	bool bPlain = !T->HasField(TEXT("grant_when")) && !T->HasField(TEXT("members"));
	for (const auto& Pair : Costs.Values)
		if (const FRow* Place = Allocation::BucketOf(BankOf(*C.Root), FString(*Pair.Key))) bPlain &= !Place->HasField(TEXT("claim")) && !Place->HasField(TEXT("capacity_by"));
	auto Grant = [&]
	{
		{
			const FAuthor Author(C, Str(*T, TEXT("issuer")), Bool(*T, TEXT("guest")));
			const EPass Pass = Test(C, *T, TEXT("grant_when"), Names, TEXT("when"));
			if (Pass != EPass::Yes) return C.Fail(Pass == EPass::No ? TEXT("ineligible") : TEXT("unknown"));
		}
		Providers::FQuestions Questions{C};
		bool bConfirm = false;
		for (const FString& Name : SortedKeys(Costs))
		{
			const FRow* Place = Allocation::BucketOf(BankOf(*C.Root), Name);
			if (!Place) return C.Fail(TEXT("no_room"));
			bConfirm |= Bool(*Place, TEXT("confirm"));
			const FString By = Str(*Place, TEXT("capacity_by"));
			if (By.IsEmpty()) continue;
			// Another system owns this place. It says how many units it has left.
			FRow Question;
			Question.SetStringField(TEXT("resource"), Name);
			Question.SetStringField(TEXT("holder"), Holder);
			const auto Free = Questions.Ask(By, TEXT("capacity"), Question);
			if (!Free) return C.Fail(TEXT("unknown"));
			if (*Free < Int(Costs, Name)) return C.Fail(TEXT("no_room"));
		}
		for (const FValue& Member : Arr(*T, TEXT("members")))
		{
			if (!Occupied(*C.Root, TextOf(Member), C.Now).IsEmpty()) return C.Fail(TEXT("member_busy"));
			Commit(C, TextOf(Member), BodyLane, TEXT("ticket|") + Key);
		}
		const int64 Ttl = Int(*T, TEXT("ttl"));
		if (Ttl <= 0 || Ttl > LastTick - C.Now) return C.Fail(TEXT("overflow"));
		const int64 Fence = Allocation::Reserve(Bank(C), Key, Holder, C.Now + Ttl, Costs);
		if (!Fence) return C.Fail(TEXT("no_room"));
		FRow& Row = Edit(C, TEXT("tickets"), Key);
		Row.SetStringField(TEXT("state"), TEXT("reserved"));
		Row.SetNumberField(TEXT("until"), C.Now + Ttl);
		Row.SetNumberField(TEXT("fence"), Fence);
		Row.SetNumberField(TEXT("granted_at"), C.Now);
		Row.SetNumberField(TEXT("served"), Int(Row, TEXT("served")) + 1);
		Row.RemoveField(TEXT("reason"));
		if (bConfirm) Row.SetBoolField(TEXT("confirmed"), false);
		Recover(Row);
		// The other owner of the place takes part in the same commit, or nobody gets it.
		if (!Authored(C, StepsOfPlaces(*C.Root, *T, TEXT("claim")), Str(*T, TEXT("issuer")), Names, TEXT("claim"))) return false;
		const FRow* Granted = Find(*C.Root, TEXT("tickets"), Key);
		if (!Granted) return C.Fail(TEXT("refused"));
		AnnounceTicket(C, Key);
		return true;
	};
	// Without conditions and claims nothing can fail after the first change. That spares a copy of the queue.
	FString Why;
	if (bPlain ? Grant() : C.Attempt(Grant, Why))
	{
		if (bKept) Touch(C, Costs);
		if (const FString Scene = Str(*T, TEXT("scene")); !Scene.IsEmpty()) MoveOn(C, Scene);
		return C.Error.IsEmpty();
	}
	if (bPlain) Swap(Why, C.Error);
	if (IsNotNow(Why, false)) return C.Fail(Why);
	// Keep the place in the queue and let others pass until it can be tried again.
	if (bKept) Touch(C, Costs);
	FRow& Row = Edit(C, TEXT("tickets"), Key);
	const int64 Tries = FMath::Clamp<int64>(Int(Row, TEXT("tries")), 0, 1000) + 1;
	Row.SetNumberField(TEXT("tries"), Tries);
	Row.SetStringField(TEXT("reason"), ESG::Id(Why) ? Why : FString(TEXT("refused")));
	int64 Again = FMath::Min(LastTick, Present(C) + RetryDelay(Tries));
	if (Why == TEXT("member_busy"))
	{
		// It is known when everybody will be free. There is no reason to ask later than that.
		int64 Free = 0;
		for (const FValue& Member : Arr(*T, TEXT("members")))
			if (const FRow* W = Find(*C.Root, TEXT("agents"), TextOf(Member)); W && !Occupied(*C.Root, TextOf(Member), C.Now).IsEmpty()) Free = FMath::Max(Free, Int(*W, TEXT("due")));
		if (Free > C.Now) Again = FMath::Min(Again, Free);
	}
	Row.SetNumberField(TEXT("retry_at"), Again);
	return false;
}

static bool Advance(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const int64 Limit = Positive(A, TEXT("limit"), 16, 128);
	const FRow* Named = Obj(A, TEXT("eligible"));
	if (!Limit || !OptionalFields(A, EJson::Object, {TEXT("eligible")})) return C.Fail(TEXT("invalid_limit"));
	if (Named) for (const auto& Pair : Named->Values) if (Pair.Value->Type != EJson::Boolean) return C.Fail(TEXT("invalid_limit"));
	if (int64 Some = 48; IsOldWorld(*C.Root)) Modernize(C, Some, false);
	// Give back what is over, the oldest first and never more than one page.
	TArray<TPair<int64,FString>> Over;
	Each(Rows(*C.Root, TEXT("tickets")), [&](const FString& Key, const FRow& T) { if (IsLive(Str(T, TEXT("state"))) && Int(T, TEXT("until")) <= C.Now) Over.Emplace(Int(T, TEXT("until")), Key); });
	Over.Sort([](const auto& L, const auto& R) { return L.Key == R.Key ? L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0 : L.Key < R.Key; });
	int32 Ended = 0;
	for (; Ended < Over.Num() && Ended < ClosingPage && HasRoom(C); ++Ended)
	{
		TGuardValue<int64> Stamp(C.Now, Over[Ended].Key);
		if (!EndTicket(C, Over[Ended].Value, TEXT("expired"))) return false;
	}
	TArray<FValue> Grants;
	bool bAgain = true, bFull = false;
	for (int32 Round = 0; bAgain && !bFull && Round < 32 && Grants.Num() < Limit && HasRoom(C); ++Round)
	{
		bAgain = false;
		FQueue Queue;
		FLine Line = LineOf(*C.Root, false);
		Serve(Line, C.Now, int32(Limit) - Grants.Num(), Named, Queue);
		for (int32 I = 0; I < Queue.Grants.Num() && !bAgain && HasRoom(C); ++I)
		{
			if (!GrantTicket(C, Queue.Grants[I]))
			{
				if (IsNotNow(C.Error, !Ended && Grants.IsEmpty() && C.ActiveStep <= 1))
				{
					// What has been served and given back before stays. This one can only wait.
					FString Reason;
					Swap(Reason, C.Error);
					LetPass(C, Queue.Grants[I]);
					if (IsNotNow(Reason, true) && StepAside(C, Edit(C, TEXT("tickets"), Queue.Grants[I]), TEXT("reason"), Reason)) { bAgain = true; continue; }
					bFull = true;
					break;
				}
				if (!C.Error.IsEmpty()) return false;
				// Somebody else may fit into the room that this one could not take.
				bAgain = true;
				continue;
			}
			Overtake(C, Queue.Passed[I]);
			auto Grant = CopyOf(*C.Root, TEXT("tickets"), Queue.Grants[I]);
			Trim(*Grant);
			Grants.Add(MakeShared<FJsonValueObject>(Grant));
		}
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetArrayField(TEXT("grants"), Grants);
	C.Output->SetNumberField(TEXT("expired"), Ended);
	C.Output->SetBoolField(TEXT("more"), bAgain || bFull || Over.Num() > Ended || Grants.Num() >= Limit || !HasRoom(C));
	return true;
}

void Overtake(FContext& C, const TArray<FString>& Passed)
{
	for (const FString& Earlier : Passed)
	{
		if (!Find(*C.Root, TEXT("tickets"), Earlier)) continue;
		FRow& Waiter = Edit(C, TEXT("tickets"), Earlier);
		Waiter.SetNumberField(TEXT("skips"), Int(Waiter, TEXT("skips")) + 1);
	}
}

static bool Lease(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("ticket")), Holder = Str(A, TEXT("holder"), C.Issuer), Op = Str(A, TEXT("action"));
	if (C.bResolvedIntent && (Holder != C.Issuer || Op == TEXT("confirm"))) return C.Fail(TEXT("wrong_holder"));
	const int64 Fence = Int(A, TEXT("fence"));
	const auto T = Hold(*C.Root, TEXT("tickets"), Key);
	if (const FRow* Past = T || Op != TEXT("release") ? nullptr : Known(*C.Root, TEXT("tickets"), Key))
		if (Str(*Past, TEXT("state")) == TEXT("released") && Str(*Past, TEXT("holder")) == Holder && Int(*Past, TEXT("fence")) == Fence)
		{
			// Whoever has set out for another place has left this one already. Saying so again changes nothing.
			C.Output = CopyOf(*C.Root, TEXT("tickets"), Key);
			Trim(*C.Output);
			return true;
		}
	if (!T || !HoldsUnits(Str(*T, TEXT("state"))) || !Allocation::Live(BankOf(*C.Root), Key, Holder, Fence, C.Now)) return C.Fail(TEXT("stale_lease"));
	if (IsDamaged(TEXT("tickets"), Key, *T) || Int(*T, TEXT("fence")) != Fence) return C.Fail(TEXT("damaged_row"));
	if (A.HasField(TEXT("generations")) && (!Obj(A, TEXT("generations")) || !Obj(*T, TEXT("generations")) || Json(*Obj(A, TEXT("generations"))) != Json(*Obj(*T, TEXT("generations"))))) return C.Fail(TEXT("stale_destination"));
	if (Op == TEXT("release"))
	{
		if (!EndTicket(C, Key, TEXT("released"))) return false;
		C.Output = CopyOf(*C.Root, TEXT("tickets"), Key);
		Trim(*C.Output);
		return true;
	}
	if (IsStale(*C.Root, *T)) return C.Fail(TEXT("stale_destination"));
	bool bDraining = false;
	for (const auto& Pair : CostsOf(*T).Values)
	{
		const FRow& Place = *Allocation::BucketOf(BankOf(*C.Root), FString(*Pair.Key));
		if (Bool(Place, TEXT("fenced"))) return C.Fail(TEXT("place_closing"));
		if (Op == TEXT("arrive") && Str(Place, TEXT("geometry")) == TEXT("unknown")) return C.Fail(TEXT("geometry_unknown"));
		bDraining |= Int(Place, TEXT("used")) > Int(Place, TEXT("capacity"));
	}
	const int64 Ttl = Int(*T, TEXT("ttl"));
	if (Op == TEXT("renew") && Ttl > LastTick - C.Now) return C.Fail(TEXT("overflow"));
	if (Op != TEXT("confirm") && T->HasField(TEXT("route_revision")) && Int(A, TEXT("route_revision")) != Int(*T, TEXT("route_revision"))) return C.Fail(TEXT("route_changed"));
	if (Op == TEXT("arrive") && C.Now < Int(*T, TEXT("ready_at"))) return C.Fail(TEXT("too_early"));
	if (Op == TEXT("arrive") && T->HasField(TEXT("route_agent")) && C.Caller != TEXT("simulation")) return C.Fail(TEXT("route_required"));
	if (Op == TEXT("arrive") && T->HasField(TEXT("confirmed")) && !Bool(*T, TEXT("confirmed"))) return C.Fail(TEXT("unconfirmed"));
	FRow& Row = Edit(C, TEXT("tickets"), Key);
	if (Op == TEXT("arrive") && Str(Row, TEXT("state")) == TEXT("reserved") && Bool(A, TEXT("verified"))) Row.SetStringField(TEXT("state"), TEXT("occupied"));
	else if (Op == TEXT("confirm") && T->HasField(TEXT("confirmed")))
	{
		Row.SetBoolField(TEXT("confirmed"), true);
		if (A.HasField(TEXT("claim"))) Row.SetField(TEXT("claim"), A.TryGetField(TEXT("claim")));
	}
	else if (Op == TEXT("renew") && bDraining) return C.Fail(TEXT("place_closing"));
	else if (Op == TEXT("renew") && C.Now + Ttl > Int(Row, TEXT("until")) && Bool(A, TEXT("verified")))
	{
		Row.SetNumberField(TEXT("until"), C.Now + Ttl);
		Ensure(Ensure(Bank(C), TEXT("leases")), Key).SetNumberField(TEXT("until"), C.Now + Ttl);
	}
	else return C.Fail(TEXT("invalid_lease_transition"));
	if (Op == TEXT("arrive")) AnnounceTicket(C, Key);
	C.Output = Clone(Row);
	Trim(*C.Output);
	return true;
}

static bool Capacity(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("resource"));
	const FRow* Place = Allocation::BucketOf(BankOf(*C.Root), Key);
	if (!Place) return C.Fail(TEXT("unknown_handle"));
	if ((C.bResolvedIntent || C.VisibleQuestions) && Str(*Place, TEXT("visible")) == TEXT("host")) return C.Fail(TEXT("private"));
	int64 Reserved = 0, Occupied_ = 0, Expired = 0, Waiting = 0;
	Each(Rows(*C.Root, TEXT("tickets")), [&](const FString&, const FRow& T)
	{
		const int64 Units = Int(CostsOf(T), Key);
		const FString State = Str(T, TEXT("state"));
		const bool bOver = Int(T, TEXT("until")) <= C.Now;
		if (State == TEXT("waiting") && !bOver) Waiting += Units;
		if (!HoldsUnits(State)) return;
		(bOver ? Expired : State == TEXT("occupied") ? Occupied_ : Reserved) += Units;
	});
	for (const TCHAR* Field : {TEXT("capacity"), TEXT("generation"), TEXT("used"), TEXT("revision")}) C.Output->SetNumberField(Field, Int(*Place, Field));
	C.Output->SetNumberField(TEXT("waiting"), Waiting);
	C.Output->SetNumberField(TEXT("reserved"), Reserved);
	C.Output->SetNumberField(TEXT("occupied"), Occupied_);
	C.Output->SetNumberField(TEXT("expired"), Expired);
	// More than its capacity can be inside while a smaller place empties. That leaves no room, not less than none.
	C.Output->SetNumberField(TEXT("value"), FMath::Max<int64>(0, Int(*Place, TEXT("capacity")) - Int(*Place, TEXT("used"))));
	C.Output->SetBoolField(TEXT("closing"), Bool(*Place, TEXT("fenced")));
	C.Output->SetStringField(TEXT("geometry"), Str(*Place, TEXT("geometry"), TEXT("known")));
	return true;
}

bool RegisterPlaces()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_resource"), &ESG::Simulation::Resource, TEXT("host resource:id generation:count? capacity:int? revision:int? use:id? use_version:count? admission:auto|host? holders:revoke|drain|requeue? redirect:id? geometry:known|unknown? roles:ids? wait:count? ttl:count? priority:int? claim:steps? unclaim:steps? confirm:bool? capacity_by:id? visible:all|host? remove:bool? > capacity:int generation:int revision:int used:int? more:bool"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_capacity"), &ESG::Simulation::Capacity, TEXT("ask resource:id > value:int capacity:int generation:int used:int revision:int waiting:int reserved:int occupied:int expired:int closing:bool geometry:id"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_ticket"), &ESG::Simulation::Ticket, TEXT("ticket:id costs:object holder:id? generations:object? wait:count? ttl:count? priority:int? role:id? members:ids? route_revision:count? ready_at:int? grant_when:condition? fallback:steps? > ticket:id holder:id state:id sequence:int until:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_advance"), &ESG::Simulation::Advance, TEXT("host limit:count? eligible:object? > grants:array expired:int more:bool"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_lease"), &ESG::Simulation::Lease, TEXT("ticket:id action:arrive|renew|release|confirm fence:count holder:id? generations:object? route_revision:count? verified:bool? claim:id? > ticket:id state:id until:int fence:int"));
	return true;
}
}
