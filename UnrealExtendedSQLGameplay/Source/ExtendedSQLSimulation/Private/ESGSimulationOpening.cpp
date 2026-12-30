// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationUpkeep.h"
#include "ESGOpening.h"
#include "ESGRetention.h"
#include "ESGSimulationAgents.h"
#include "ESGSimulationDefinitions.h"
#include "ESGSimulationPlaces.h"
#include "ESGSimulationProduction.h"
#include "ESGSimulationScenes.h"
#include "ESGSimulationTimeline.h"

// What a saved world needs before anybody plays in it. Every stage looks at one family from the first key to
// the last one. The place of the work lies in the header, so a crash in the middle goes on from there.
namespace ESG::Simulation
{
struct FInspection
{
	FESGContext& C;
	const TCHAR* Family;
	/** The row was changed. It counts against the page. */
	bool bChanged = false;
	void Report(const FString& Key, const TCHAR* Reason) const { Opening::Report(C, FString(TEXT("simulation/")) + Family + TEXT("/") + Key, Reason); }
};

static bool HasLiveTicket(const FRow& Root, const FString& Ticket, int64 Fence)
{
	const FRow* T = Find(Root, TEXT("tickets"), Ticket);
	const FString State = T ? Str(*T, TEXT("state")) : FString();
	return (State == TEXT("reserved") || State == TEXT("occupied")) && Int(*T, TEXT("fence")) == Fence;
}

static void InspectAgent(FInspection& I, const FString& Key, const FRow& W)
{
	FContext& C = I.C;
	I.bChanged = true;
	if (Bool(W, TEXT("retired"))) return Close(C, TEXT("agents"), Key, {TEXT("seed"), TEXT("needs"), TEXT("decision")});
	const FString Job = Str(W, TEXT("job"));
	const FRow* J = Job.IsEmpty() ? nullptr : Find(*C.Root, TEXT("jobs"), Job);
	if (W.HasField(TEXT("job")) && (!J || Str(*J, TEXT("state")) != TEXT("running") || Str(*J, TEXT("agent")) != Key))
	{
		Edit(C, TEXT("agents"), Key).RemoveField(TEXT("job"));
		SetFree(C, Key, TEXT("idle"), C.Now, TEXT("opening"));
		return I.Report(Key, TEXT("lost_job"));
	}
	if (const FRow* Route = Obj(W, TEXT("route")); W.HasField(TEXT("route")) && (!Route || !HasLiveTicket(*C.Root, Str(*Route, TEXT("ticket")), Int(*Route, TEXT("fence")))))
	{
		if (Route) StopRoute(C, Key, C.Now, TEXT("waiting"));
		else
		{
			Edit(C, TEXT("agents"), Key).RemoveField(TEXT("route"));
			SetFree(C, Key, TEXT("waiting"), C.Now, TEXT("opening"));
		}
		return I.Report(Key, TEXT("lost_route"));
	}
	if (W.HasField(TEXT("scene")) && CommittedTo(*C.Root, Key) != Str(W, TEXT("scene")))
	{
		Edit(C, TEXT("agents"), Key).RemoveField(TEXT("scene"));
		SetFree(C, Key, TEXT("idle"), C.Now, TEXT("opening"));
		return I.Report(Key, TEXT("lost_scene"));
	}
	if (IsOutdated(*C.Root, Key, W)) { AdoptDefinitions(C, Key); return; }
	I.bChanged = false;
}

static void InspectWake(FInspection& I, const FString& Key, const FRow& Plan)
{
	FContext& C = I.C;
	const FRow* W = Find(*C.Root, TEXT("agents"), Key);
	if (!W || Int(*W, TEXT("generation")) != Int(Plan, TEXT("generation"), 1))
	{
		I.bChanged = true;
		return Unschedule(C, Key);
	}
	FRoutine Routine;
	const bool bRoutine = RoutineOf(*C.Root, Plan, Routine);
	FString Why = bRoutine ? BadRoutine(*Routine.Steps, *Routine.Ids) : TEXT("unknown_definition");
	for (const FValue& Entry : Arr(Plan, TEXT("shifts")))
	{
		const FRow* Shift = ShiftOf(*C.Root, Entry);
		if (Why.IsEmpty()) Why = Shift ? BadShift(*Shift) : TEXT("unknown_definition");
	}
	// The schedule stays. Its agent waits with this reason until the host gives it a new one.
	if (!Why.IsEmpty()) I.Report(Key, *Why);
}

static void InspectTicket(FInspection& I, const FString& Key, const FRow& T)
{
	FContext& C = I.C;
	const FString State = Str(T, TEXT("state"));
	const bool bHeld = State == TEXT("reserved") || State == TEXT("occupied");
	if (IsOver(State)) { I.bChanged = true; return Close(C, TEXT("tickets"), Key); }
	if (!bHeld && State != TEXT("waiting")) return I.Report(Key, TEXT("damaged_row"));
	const FRow* Costs = Obj(T, TEXT("costs"));
	const bool bLease = !bHeld || Allocation::Matches(Allocation::Lease(BankOf(*C.Root), Key), Str(T, TEXT("holder")), Int(T, TEXT("fence")));
	if (Costs && Costs->Values.Num() && bLease) return;
	I.bChanged = true;
	I.Report(Key, Costs && Costs->Values.Num() ? TEXT("lost_lease") : TEXT("damaged_ticket"));
	EndTicket(C, Key, bHeld ? TEXT("revoked") : TEXT("cancelled"), TEXT("opening"));
}

static void InspectLease(FInspection& I, const FString& Key, const FRow& Lease)
{
	const FRow* T = Find(*I.C.Root, TEXT("tickets"), Key);
	if (T && Int(*T, TEXT("fence")) == Int(Lease, TEXT("fence"))) return;
	I.bChanged = true;
	Ensure(Bank(I.C), TEXT("leases")).RemoveField(Key);
	I.Report(Key, TEXT("lease_without_ticket"));
}

static void InspectPlace(FInspection& I, const FString& Key, const FRow& Place)
{
	int64 Used = 0;
	Each(Obj(BankOf(*I.C.Root), TEXT("leases")), [&](const FString&, const FRow& Lease) { if (const FRow* Costs = Obj(Lease, TEXT("costs"))) Used += FMath::Max<int64>(0, Int(*Costs, Key)); });
	if (Used == Int(Place, TEXT("used"))) return;
	I.bChanged = true;
	EditPlace(I.C, Key).SetNumberField(TEXT("used"), Used);
	I.Report(Key, TEXT("lease_total"));
}

static void InspectJob(FInspection& I, const FString& Key, const FRow& J)
{
	FContext& C = I.C;
	const FString State = Str(J, TEXT("state"));
	if (IsOver(State)) { I.bChanged = true; return Close(C, TEXT("jobs"), Key, {TEXT("actions"), TEXT("compensate"), TEXT("ready_when"), TEXT("when"), TEXT("requires")}); }
	if (!Id(Str(J, TEXT("duty")))) return I.Report(Key, TEXT("damaged_row"));
	const FRow* W = Find(*C.Root, TEXT("agents"), Str(J, TEXT("agent")));
	const bool bOwned = W && Str(*W, State == TEXT("paused") ? TEXT("paused") : TEXT("job")) == Key;
	if ((State != TEXT("running") && State != TEXT("paused")) || bOwned) return;
	I.bChanged = true;
	ReturnJob(C, Key);
	I.Report(Key, TEXT("lost_worker"));
}

static void InspectScene(FInspection& I, const FString& Key, const FRow& S)
{
	FContext& C = I.C;
	const FString State = Str(S, TEXT("state"));
	if (IsOver(State)) { I.bChanged = true; return Close(C, TEXT("scenes"), Key); }
	const FRow* Cast = Obj(S, TEXT("cast"));
	if (State != TEXT("open") || !Cast) return I.Report(Key, TEXT("damaged_row"));
	const FString Lane = Str(S, TEXT("lane"), BodyLane);
	for (const FString& Role : SortedKeys(*Cast))
		if (CommittedTo(*C.Root, Str(*Cast, Role), Lane) != Key)
		{
			I.bChanged = true;
			Commit(C, Str(*Cast, Role), Lane, Key);
			I.Report(Key, TEXT("lost_commitment"));
		}
	if (S.HasField(TEXT("moving"))) { I.bChanged = true; Edit(C, TEXT("scenes"), Key).RemoveField(TEXT("moving")); }
	if (S.HasField(TEXT("use")) && S.HasField(TEXT("threads")) && ProgramOf(*C.Root, S).IsEmpty()) I.Report(Key, TEXT("unknown_definition"));
}

static void InspectStream(FInspection& I, const FString& Key, const FRow& Stream)
{
	FContext& C = I.C;
	int64 Pending = 0;
	if (const FRow* Journal = Obj(Stream, TEXT("journal"))) for (const auto& Pair : Journal->Values) Pending += Int(*Journal, FString(*Pair.Key));
	if (Pending != Int(Stream, TEXT("pending")) || Int(Stream, TEXT("balance"), -1) < 0) I.Report(Key, TEXT("production_total"));
	if (Stream.HasField(TEXT("receipts"))) { I.bChanged = true; SplitAnswers(C, Key); }
	if (Bool(Stream, TEXT("retired"))) { I.bChanged = true; return Close(C, TEXT("production"), Key, {TEXT("journal"), TEXT("holds"), TEXT("producers")}); }
	int64 Newest = 0;
	if (!Stream.HasField(TEXT("use"))) return;
	if (!Defined(*C.Root, TEXT("line"), Str(Stream, TEXT("use")), Newest)) return I.Report(Key, TEXT("unknown_definition"));
	if (Newest <= Int(Stream, TEXT("use_version"))) return;
	I.bChanged = true;
	if (!AdoptLine(C, Key)) I.Report(Key, TEXT("other_unit"));
}

static void InspectInterval(FInspection& I, const FString& Key, const FRow& S)
{
	FContext& C = I.C;
	const bool bClosed = Bool(S, TEXT("closed"));
	if (!bClosed && !S.HasField(TEXT("busy"))) return;
	// A crash cannot leave this mark, a copied row can. It would lock the interval for ever.
	I.bChanged = true;
	if (S.HasField(TEXT("busy"))) Edit(C, TEXT("intervals"), Key).RemoveField(TEXT("busy"));
	if (!bClosed) return;
	// The first release kept whole timelines of days that were long over. The digest answers a repeated call as well.
	CloseInterval(C, Key);
}

static void InspectHappening(FInspection& I, const FString& Key, const FRow& H)
{
	FContext& C = I.C;
	int64 Newest = 0;
	if (!Defined(*C.Root, TEXT("happening"), Str(H, TEXT("use")), Newest)) return I.Report(Key, TEXT("unknown_definition"));
	const FRow* Running = Obj(H, TEXT("running"));
	if (Running)
		for (const FString& Scene : SortedKeys(*Running))
			if (!Find(*C.Root, TEXT("scenes"), Scene)) { I.bChanged = true; Ensure(Edit(C, TEXT("happenings"), Key), TEXT("running")).RemoveField(Scene); }
	if (Newest > Int(H, TEXT("use_version"))) { I.bChanged = true; AdoptHappening(C, Key); }
}

using FInspect = void (*)(FInspection&, const FString&, const FRow&);
struct FStage
{
	const TCHAR* Family;
	FInspect Inspect;
};
// Tickets before the people who travel with them, people before the work that they do.
static const FStage OpeningStages[] = {{TEXT("tickets"), &InspectTicket}, {TEXT("leases"), &InspectLease}, {TEXT("buckets"), &InspectPlace}, {TEXT("scenes"), &InspectScene}, {TEXT("agents"), &InspectAgent},
	{TEXT("wakes"), &InspectWake}, {TEXT("jobs"), &InspectJob}, {TEXT("production"), &InspectStream}, {TEXT("intervals"), &InspectInterval}, {TEXT("happenings"), &InspectHappening}};

/** Marks that name something which has ended. Nobody would ever remove them. */
static void SweepMarks(FESGContext& C)
{
	const FRow* Committed = Rows(*C.Root, TEXT("committed"));
	TArray<FString> Old;
	if (Committed)
		for (const auto& Pair : Committed->Values)
		{
			const FString To = Str(*Committed, FString(*Pair.Key));
			const bool bTicket = To.StartsWith(TEXT("ticket|"));
			if (!Find(*C.Root, bTicket ? TEXT("tickets") : TEXT("scenes"), bTicket ? To.Mid(7) : To)) Old.Add(FString(*Pair.Key));
		}
	for (const FString& Member : Old) Table(C, TEXT("committed")).RemoveField(Member);
	Old.Reset();
	Each(Rows(*C.Root, TEXT("audience")), [&](const FString& Agent, const FRow&) { if (!Find(*C.Root, TEXT("agents"), Agent)) Old.Add(Agent); });
	for (const FString& Agent : Old) Table(C, TEXT("audience")).RemoveField(Agent);
	if (const FRow* Posts = Rows(*C.Root, TEXT("posts")))
	{
		Old.Reset();
		for (const auto& Pair : Posts->Values)
		{
			const FString Agent = AsRow(Pair.Value) ? Str(*AsRow(Pair.Value), TEXT("agent")) : Pair.Value->Type == EJson::String ? Pair.Value->AsString() : FString();
			const FRow* W = Find(*C.Root, TEXT("agents"), Agent);
			if (!W || Str(*W, TEXT("post")) != FString(*Pair.Key)) Old.Add(FString(*Pair.Key));
		}
		for (const FString& Post : Old) Table(C, TEXT("posts")).RemoveField(Post);
	}
}

static void OpenPage(FESGContext& C, int64& Budget, bool& bMore)
{
	if (!Obj(*C.Root, TEXT("simulation"))) return;
	// Rows of the first release have to be in their places before anybody looks at them.
	if (IsOldWorld(*C.Root) && Modernize(C, Budget, true))
	{
		bMore = true;
		return;
	}
	const FRow* State = Obj(*C.Root, TEXT("simulation"));
	const FString Session = Opening::Session(C);
	const FRow* Known_ = Obj(*State, TEXT("opening"));
	const FRow* Place = Known_ ? Obj(*Known_, TEXT("current")) : nullptr;
	const bool bAgain = Place && Str(*Place, TEXT("session")) == Session;
	int32 Stage = bAgain ? int32(FMath::Clamp<int64>(Int(*Place, TEXT("stage")), 0, UE_ARRAY_COUNT(OpeningStages))) : 0;
	FString After = bAgain ? Str(*Place, TEXT("after")) : FString();
	if (!bAgain) SweepMarks(C);
	for (; Stage < int32(UE_ARRAY_COUNT(OpeningStages)); ++Stage, After.Reset())
	{
		const FRow* All = Rows(*C.Root, OpeningStages[Stage].Family);
		if (!All) continue;
		for (const FString& Key : SortedKeys(*All))
		{
			if (!After.IsEmpty() && Key.Compare(After, ESearchCase::CaseSensitive) <= 0) continue;
			if (Budget <= 0)
			{
				bMore = true;
				break;
			}
			FInspection I{C, OpeningStages[Stage].Family};
			const auto Row = Hold(*C.Root, OpeningStages[Stage].Family, Key);
			FString Refusal;
			const FRow* Now = Rows(*C.Root, OpeningStages[Stage].Family);
			// It stays as it is, so the host can look at it and then drop it.
			if (!Row || IsDamaged(OpeningStages[Stage].Family, Key, *Row)) { if (Now && Now->HasField(Key)) I.Report(Key, TEXT("damaged_row")); }
			else if (!C.Attempt([&] { OpeningStages[Stage].Inspect(I, Key, *Row); return C.Error.IsEmpty(); }, Refusal))
			{
				// Effects that are due cannot be settled before the world is open. Only a full page is a reason to wait here.
				if (IsNotNow(Refusal, false) && !IsNotNow(Refusal, true)) { bMore = true; Budget = 0; break; }
				I.bChanged = true;
				I.Report(Key, *Refusal);
			}
			if (I.bChanged) --Budget;
			After = Key;
		}
		if (bMore) break;
	}
	FRow& Mark = Ensure(Table(C, TEXT("opening")), TEXT("current"));
	Mark.SetStringField(TEXT("session"), Session);
	Mark.SetNumberField(TEXT("stage"), Stage);
	Mark.SetStringField(TEXT("after"), bMore ? After : FString());
}

static void Prune(FESGContext& C, int64 Before, Retention::FBudget& Budget)
{
	static const FString Feature(TEXT("simulation"));
	TSet<FString> Keep;
	Needed(*C.Root, Keep);
	// What ended in the first release still lies among the living. It is filed away now and leaves with a later cleaning.
	if (int64 Some = FMath::Min<int64>(48, Budget.Left); Some > 0 && IsOldWorld(*C.Root) && Modernize(C, Some, false)) Budget.bMore = true;
	const auto Past = [&] { const FRow* All = Rows(*C.Root, TEXT("ended")); return All ? All->Values.Num() : 0; };
	const int32 Whole = Past();
	Retention::Drop(C, Feature, TEXT("ended"), Budget, [&](const FString& Key, const FRow& Row) { return Retention::Ended(Row, Before) && !Keep.Contains(Key); });
	if (const int32 Gone = Whole - Past()) FreeNames(C, Gone);
	// The stored answers of a stream go with its record.
	TSet<FString> Streams;
	for (const TCHAR* Family : {TEXT("production"), TEXT("ended")})
		if (const FRow* All = Rows(*C.Root, Family)) for (const auto& Pair : All->Values) if (Family[0] == TEXT('p') || FString(*Pair.Key).StartsWith(TEXT("production|"))) Streams.Add(FString(*Pair.Key).Replace(TEXT("production|"), TEXT("")));
	Retention::Drop(C, Feature, TEXT("receipts"), Budget, [&](const FString& Key, const FRow&)
	{
		FString Stream, Rest;
		return Key.Split(TEXT("|"), &Stream, &Rest) && !Streams.Contains(Stream);
	});
}

bool RegisterOpening()
{
	return Opening::Register(TEXT("simulation"), &OpenPage) && Retention::Register(TEXT("simulation"), &Prune);
}

void UnregisterOpening()
{
	Opening::Unregister(TEXT("simulation"));
	Retention::Unregister(TEXT("simulation"));
}
}
