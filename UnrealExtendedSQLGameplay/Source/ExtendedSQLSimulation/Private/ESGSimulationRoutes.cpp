// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationAgents.h"
#include "ESGSimulationNeeds.h"
#include "ESGSimulationPlaces.h"
#include "ESGSimulationScenes.h"
#include "ESGSimulationUpkeep.h"

namespace ESG::Simulation
{
bool IsPoint(const FRow* P)
{
	return P && P->Values.Num() == 3 && P->HasField(TEXT("x")) && P->HasField(TEXT("y")) && P->HasField(TEXT("z")) &&
		OptionalIntegers(*P, {TEXT("x"), TEXT("y"), TEXT("z")}, -10000000, 10000000);
}

// Compute each sample from the committed endpoints. Rendering never feeds a
// rounded sample back into simulation except at an explicit change of route.
static TSharedRef<FRow> Sample(const FRow& Route, int64 At)
{
	const FRow *Origin = Obj(Route, TEXT("origin")), *Goal = Obj(Route, TEXT("goal"));
	auto Result = MakeShared<FRow>();
	const int64 Start = Int(Route, TEXT("start")), Duration = Int(Route, TEXT("end")) - Start;
	// A damaged route has no way in between. Its goal, or else its origin, is the only known point.
	const bool bWhole = IsPoint(Origin) && IsPoint(Goal) && Duration > 0;
	const int64 T = bWhole ? FMath::Clamp<int64>(At - Start, 0, Duration) : 0;
	for (const TCHAR* Axis : {TEXT("x"), TEXT("y"), TEXT("z")})
	{
		const int64 From = IsPoint(Origin) ? Int(*Origin, Axis) : 0, To = IsPoint(Goal) ? Int(*Goal, Axis) : From;
		Result->SetNumberField(Axis, bWhole ? From + (To - From) * T / Duration : To);
	}
	return Result;
}

void StopRoute(FContext& C, const FString& Agent, int64 Tick, const FString& Duty)
{
	const auto Worker = Hold(*C.Root, TEXT("agents"), Agent);
	const FRow* Route = Worker ? Obj(*Worker, TEXT("route")) : nullptr;
	if (!Route) return;
	FRow& Stopped = Edit(C, TEXT("agents"), Agent);
	Stopped.SetObjectField(TEXT("position"), Sample(*Route, Tick));
	Stopped.RemoveField(TEXT("route"));
	Recover(Stopped);
	SetFree(C, Agent, Duty, Tick, TEXT("journey"));
}

static bool Travel(FContext& C, const FRow& A)
{
	FString Agent;
	if (C.bResolvedIntent) return C.Fail(TEXT("stale_wake"));
	if (!Handle(C, A, Agent)) return false;
	const FString Key = Str(A, TEXT("ticket")), Scene = Str(A, TEXT("scene"));
	const auto Worker = Hold(*C.Root, TEXT("agents"), Agent);
	const auto Held = Hold(*C.Root, TEXT("tickets"), Key);
	const int64 Fence = Int(A, TEXT("fence"), Held && !A.HasField(TEXT("fence")) ? Int(*Held, TEXT("fence")) : 0), Duration = Positive(A, TEXT("duration"), 0, LastTick - C.Now);
	const FRow* Old = Obj(*Worker, TEXT("route"));
	if (!Held || Str(*Held, TEXT("state")) != TEXT("reserved") || !Allocation::Live(BankOf(*C.Root), Key, Agent, Fence, C.Now)) return C.Fail(TEXT("stale_lease"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("auto"), TEXT("partial"), TEXT("complete"), TEXT("verified")}) || !OptionalFields(A, EJson::Array, {TEXT("actions"), TEXT("fallback")}) ||
		!OptionalIds(A, {TEXT("scene")})) return C.Fail(TEXT("incomplete_route"));
	// The end of an incomplete path is no arrival. The traveller waits there, or its fallback begins.
	const bool bPartial = !Bool(A, TEXT("complete")) && Bool(A, TEXT("partial"));
	int64 Start = C.Now;
	// Nobody sets out for a place before it was granted.
	if (!Old && !StartTick(C, *Worker, A, Int(*Held, TEXT("granted_at"), Int(*Held, TEXT("enqueued"))), Start)) return false;
	if (!Duration || !Positive(A, TEXT("route_revision")) || (!Bool(A, TEXT("complete")) && !bPartial) || !Bool(A, TEXT("verified")) || !IsPoint(Obj(A, TEXT("goal"))) ||
		Start + Duration >= Int(*Held, TEXT("until")) || (!bPartial && Start + Duration < Int(*Held, TEXT("ready_at")))) return C.Fail(TEXT("incomplete_route"));
	const FString In = CommittedTo(*C.Root, Agent), Duty = Str(*Worker, TEXT("duty"), TEXT("idle"));
	// A group that got its places together walks to them for that very ticket.
	const bool bOwnScene = !In.IsEmpty() && In == Scene, bOwnGroup = In == TEXT("ticket|") + Key;
	const bool bPost = !Old && Occupied(*C.Root, Agent, C.Now) == TEXT("on_duty");
	if (Worker->HasField(TEXT("job")) || (!In.IsEmpty() && !bOwnScene && !bOwnGroup) || bPost || (!Old && !bOwnScene && !IsIdle(Duty) && C.Now < Int(*Worker, TEXT("due")))) return C.Fail(TEXT("agent_committed"));
	// The host may have moved a standing agent. An agent on its way is where its route says.
	const FRow* Origin = IsPoint(Obj(A, TEXT("origin"))) ? Obj(A, TEXT("origin")) : Obj(*Worker, TEXT("position"));
	if (!Old && (!IsPoint(Origin) || (A.HasField(TEXT("origin")) && !IsPoint(Obj(A, TEXT("origin")))))) return C.Fail(TEXT("invalid_position"));
	const bool bSame = Old && Key == Str(*Old, TEXT("ticket"));
	if (bSame ? Int(A, TEXT("route_revision")) <= Int(*Old, TEXT("route_revision")) :
		Held->HasField(TEXT("route_revision")) && Int(A, TEXT("route_revision")) != Int(*Held, TEXT("route_revision"))) return C.Fail(TEXT("route_changed"));
	auto Next = MakeShared<FRow>();
	if (Old)
	{
		const FString Prior = Str(*Old, TEXT("ticket"));
		if (Int(A, TEXT("segment"), Int(*Worker, TEXT("segment"))) != Int(*Worker, TEXT("segment")) ||
			!Allocation::Live(BankOf(*C.Root), Prior, Agent, Int(*Old, TEXT("fence")), C.Now)) return C.Fail(TEXT("stale_route"));
		Next->SetObjectField(TEXT("origin"), Sample(*Old, C.Now));
		if (!bSame && !EndTicket(C, Prior, TEXT("redirected"))) return false;
		// Leaving the old goal can have steps of its own. The new one has to be there still.
		if (!Find(*C.Root, TEXT("agents"), Agent) || !Allocation::Live(BankOf(*C.Root), Key, Agent, Fence, C.Now)) return C.Fail(TEXT("stale_lease"));
	}
	else
	{
		Next->SetObjectField(TEXT("origin"), Clone(*Origin));
		// Nobody stands at two places. The one that the last journey led to is free again.
		if (const FString Stop = Str(*Worker, TEXT("stop")); !Stop.IsEmpty() && Stop != Key)
		{
			if (!EndTicket(C, Stop, TEXT("released"))) return false;
			if (!Find(*C.Root, TEXT("agents"), Agent) || !Allocation::Live(BankOf(*C.Root), Key, Agent, Fence, C.Now)) return C.Fail(TEXT("stale_lease"));
		}
	}
	Next->SetObjectField(TEXT("goal"), Clone(*Obj(A, TEXT("goal"))));
	Next->SetNumberField(TEXT("start"), Start);
	Next->SetNumberField(TEXT("end"), Start + Duration);
	Next->SetStringField(TEXT("ticket"), Key);
	Next->SetNumberField(TEXT("fence"), Fence);
	Next->SetNumberField(TEXT("route_revision"), Int(A, TEXT("route_revision")));
	for (const TCHAR* Field : {TEXT("auto"), TEXT("arrive_when"), TEXT("fallback"), TEXT("scene")}) if (const FValue V = A.TryGetField(Field)) Next->SetField(Field, V);
	if (Bool(A, TEXT("auto")) && A.HasField(TEXT("actions"))) Next->SetField(TEXT("actions"), A.TryGetField(TEXT("actions")));
	if (bPartial) Next->SetBoolField(TEXT("partial"), true);
	if (Bool(A, TEXT("auto")) || bPartial) Next->SetStringField(TEXT("issuer"), C.Issuer);
	FRow& Ticket = Edit(C, TEXT("tickets"), Key);
	Ticket.SetNumberField(TEXT("route_revision"), Int(A, TEXT("route_revision")));
	Ticket.SetStringField(TEXT("route_agent"), Agent);
	LeavePost(C, Agent);
	FRow& W = Edit(C, TEXT("agents"), Agent);
	W.SetObjectField(TEXT("route"), Next);
	W.SetNumberField(TEXT("logical_at"), Start);
	W.SetNumberField(TEXT("due"), Start + Duration);
	W.SetNumberField(TEXT("segment"), Int(W, TEXT("segment")) + 1);
	W.SetNumberField(TEXT("token"), Int(W, TEXT("token")) + 1);
	W.SetStringField(TEXT("duty"), TEXT("travelling"));
	W.RemoveField(TEXT("stop"));
	LeaveActivity(W);
	Retune(C, Agent, Start);
	Announce(C, *Find(*C.Root, TEXT("agents"), Agent), TEXT("journey"));
	C.Output = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("origin"), TEXT("goal"), TEXT("start"), TEXT("end"), TEXT("ticket"), TEXT("fence"), TEXT("route_revision")}) C.Output->SetField(Field, Next->TryGetField(Field));
	const FRow& Gone = *Find(*C.Root, TEXT("agents"), Agent);
	C.Output->SetNumberField(TEXT("token"), Int(Gone, TEXT("token")));
	C.Output->SetNumberField(TEXT("segment"), Int(Gone, TEXT("segment")));
	return C.Error.IsEmpty();
}

/** Occupy the place that this journey leads to. */
static bool Enter(FContext& C, const FString& Agent, const FRow& Route, const FRow* Generations, int64 Revision)
{
	FRow Request;
	Request.SetStringField(TEXT("action"), TEXT("arrive"));
	Request.SetStringField(TEXT("ticket"), Str(Route, TEXT("ticket")));
	Request.SetStringField(TEXT("holder"), Agent);
	Request.SetNumberField(TEXT("fence"), Int(Route, TEXT("fence")));
	Request.SetNumberField(TEXT("route_revision"), Revision);
	Request.SetBoolField(TEXT("verified"), true);
	if (Generations) Request.SetObjectField(TEXT("generations"), Clone(*Generations));
	return C.Run(TEXT("simulation_lease"), Request);
}

/** The journey is over, and the traveller stands at the place that it led to. */
static void Stay(FContext& C, const FString& Agent, const FRow& Route)
{
	StopRoute(C, Agent, Int(Route, TEXT("end")), TEXT("arrived"));
	Edit(C, TEXT("agents"), Agent).SetStringField(TEXT("stop"), Str(Route, TEXT("ticket")));
}

/** The name of everything that happens at the end of a journey by chance. */
static FString FateOfJourney(const FString& Agent, const FRow& Worker) { return FString::Printf(TEXT("sim|journey|%s|%s|%lld"), *Agent, *RunOf(Worker), Int(Worker, TEXT("segment"))); }

static bool ArriveAtSite(FContext& C, const FRow& A)
{
	const FString Agent = Str(A, TEXT("agent"));
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const auto Worker = Hold(*C.Root, TEXT("agents"), Agent);
	if (!Worker || !IsCurrent(*Worker, A)) return C.Fail(TEXT("stale_route"));
	const auto Kept = Obj(*Worker, TEXT("route")) ? Clone(*Obj(*Worker, TEXT("route"))).ToSharedPtr() : nullptr;
	const int64 Segment = Int(*Worker, TEXT("segment"));
	if (!Kept || Int(A, TEXT("segment"), Segment) != Segment || Str(A, TEXT("ticket"), Str(*Kept, TEXT("ticket"))) != Str(*Kept, TEXT("ticket")) ||
		Int(A, TEXT("fence"), Int(*Kept, TEXT("fence"))) != Int(*Kept, TEXT("fence"))) return C.Fail(TEXT("stale_route"));
	if (C.Now < Int(*Kept, TEXT("end"))) return C.Fail(TEXT("too_early"));
	if (!Bool(A, TEXT("verified")) || !Bool(A, TEXT("complete")) || !Obj(A, TEXT("generations")) || Bool(*Kept, TEXT("partial"))) return C.Fail(TEXT("incomplete_route"));
	if (!Enter(C, Agent, *Kept, Obj(A, TEXT("generations")), Int(A, TEXT("route_revision")))) return false;
	// The journey ended when it was due. The report about it may come later.
	Stay(C, Agent, *Kept);
	const FOccasion Arrival(C, FateOfJourney(Agent, *Worker));
	if (!Authored(C, Arr(A, TEXT("actions")), C.Issuer)) return false;
	if (const FString Scene = Str(*Kept, TEXT("scene")); !Scene.IsEmpty()) MoveOn(C, Scene);
	const FRow* After = Find(*C.Root, TEXT("agents"), Agent);
	C.Output = After ? WorkerView(*After) : MakeShared<FRow>();
	return true;
}

bool FinishRoute(FContext& C, const FString& Agent)
{
	const auto Worker = Hold(*C.Root, TEXT("agents"), Agent);
	const FRow* Route = Worker ? Obj(*Worker, TEXT("route")) : nullptr;
	if (!Route) return true;
	const auto Kept = Clone(*Route);
	const FString Issuer = Str(*Kept, TEXT("issuer"), C.Issuer), Ticket = Str(*Kept, TEXT("ticket")), Scene = Str(*Kept, TEXT("scene"));
	FRow Names;
	Names.SetStringField(TEXT("agent"), Agent);
	Names.SetStringField(TEXT("ticket"), Ticket);
	const FOccasion Arrival(C, FateOfJourney(Agent, *Worker));
	bool bArrived = false;
	if (!Bool(*Kept, TEXT("partial")))
	{
		EPass Pass;
		{
			TGuardValue<FString> Origin(C.Issuer, Issuer);
			Pass = Test(C, *Kept, TEXT("arrive_when"), Names, TEXT("when"));
		}
		if (!C.Error.IsEmpty()) return false;
		// Nobody knows yet whether the gate is open. Ask again, the traveller stands in front of it.
		if (Pass == EPass::Unknown) return C.Fail(TEXT("unknown"));
		FString Refusal;
		bArrived = Pass == EPass::Yes && C.Attempt([&]
		{
			if (!Enter(C, Agent, *Kept, nullptr, Int(*Kept, TEXT("route_revision")))) return false;
			Stay(C, Agent, *Kept);
			return C.Error.IsEmpty();
		}, Refusal);
		if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
	}
	if (!bArrived) StopRoute(C, Agent, C.Now, TEXT("waiting"));
	if (!Authored(C, Arr(*Kept, bArrived ? TEXT("actions") : TEXT("fallback")), Issuer, Names, bArrived ? TEXT("arrived") : TEXT("fallback"))) return false;
	if (!Scene.IsEmpty()) MoveOn(C, Scene);
	return C.Error.IsEmpty();
}

static bool Publish(FContext& C, const FRow& A)
{
	const FString Agent = Str(A, TEXT("agent")), Everyone = Str(A, TEXT("everyone"));
	const FRow* Worker = Find(*C.Root, TEXT("agents"), Agent);
	const FRow* Viewers = Obj(A, TEXT("viewers"));
	const auto IsRole = [](const FString& Role) { return Role == TEXT("spectator") || Role == TEXT("member"); };
	if (C.bResolvedIntent || !Worker || Bool(*Worker, TEXT("retired")) || Int(A, TEXT("generation"), Int(*Worker, TEXT("generation"))) != Int(*Worker, TEXT("generation")) ||
		(!Viewers && !A.HasField(TEXT("everyone"))) || (Viewers && Viewers->Values.Num() > 128) || (!Everyone.IsEmpty() && !IsRole(Everyone)) ||
		!OptionalFields(A, EJson::Boolean, {TEXT("schedule")})) return C.Fail(TEXT("invalid_view"));
	if (Viewers) for (const auto& Pair : Viewers->Values) if (!Id(FString(*Pair.Key)) || !IsRole(Str(*Viewers, FString(*Pair.Key)))) return C.Fail(TEXT("invalid_view"));
	const FRow* Known_ = Find(*C.Root, TEXT("audience"), Agent);
	const int64 Revision = Known_ ? Int(*Known_, TEXT("revision")) : 0;
	if (Int(A, TEXT("revision"), -1) != Revision) return C.Fail(TEXT("stale_view"));
	auto V = MakeShared<FRow>();
	V->SetNumberField(TEXT("generation"), Int(*Worker, TEXT("generation")));
	V->SetNumberField(TEXT("revision"), Revision + 1);
	V->SetObjectField(TEXT("viewers"), Viewers ? Clone(*Viewers) : MakeShared<FRow>());
	if (!Everyone.IsEmpty()) V->SetStringField(TEXT("everyone"), Everyone);
	if (Bool(A, TEXT("schedule"))) V->SetBoolField(TEXT("schedule"), true);
	Table(C, TEXT("audience")).SetObjectField(Agent, V);
	C.Output->SetNumberField(TEXT("revision"), Revision + 1);
	return true;
}

FString AudienceRole(const FRow& Root, const FString& Agent, const FString& Viewer)
{
	const FRow* Worker = Find(Root, TEXT("agents"), Agent);
	const FRow* V = Find(Root, TEXT("audience"), Agent);
	if (!Worker || !V || Bool(*Worker, TEXT("retired")) || Int(*V, TEXT("generation")) != Int(*Worker, TEXT("generation"))) return {};
	const FRow* Viewers = Obj(*V, TEXT("viewers"));
	const FString Own = Viewers ? Str(*Viewers, Viewer) : FString();
	return Own.IsEmpty() ? Str(*V, TEXT("everyone")) : Own;
}

/** What a viewer may see of an agent. A member also sees where the journey ends. */
void ShowWork(const FRow& Root, const FString& Agent, const FString& Role, int64 Now, FRow& Out)
{
	const FRow& Worker = *Find(Root, TEXT("agents"), Agent);
	Out.SetNumberField(TEXT("generation"), Int(Worker, TEXT("generation")));
	Out.SetNumberField(TEXT("token"), Int(Worker, TEXT("token")));
	Out.SetStringField(TEXT("value"), Str(Worker, TEXT("duty"), TEXT("idle")));
	Out.SetNumberField(TEXT("start"), Int(Worker, TEXT("logical_at")));
	Out.SetNumberField(TEXT("end"), FMath::Max(Int(Worker, TEXT("due")), Int(Worker, TEXT("logical_at"))));
	// Until then the agent is on its way to the place of its duty.
	if (Worker.HasField(TEXT("arrives"))) Out.SetNumberField(TEXT("arrives"), Int(Worker, TEXT("arrives")));
	if (const FRow* Route = Obj(Worker, TEXT("route")))
	{
		Out.SetNumberField(TEXT("segment"), Int(Worker, TEXT("segment")));
		Out.SetObjectField(TEXT("position"), Sample(*Route, Now));
		if (Role == TEXT("member") && IsPoint(Obj(*Route, TEXT("goal")))) Out.SetObjectField(TEXT("goal"), Clone(*Obj(*Route, TEXT("goal"))));
	}
	else if (const FRow* Position = Obj(Worker, TEXT("position"))) Out.SetObjectField(TEXT("position"), Clone(*Position));
}

bool ViewWork(FContext& C, const FRow& A)
{
	C.bLiveQuestion = true;
	const FString Agent = Str(A, TEXT("agent")), Role = AudienceRole(*C.Root, Agent, C.Issuer);
	if (Role.IsEmpty()) return C.Fail(TEXT("not_visible"));
	const FRow& Worker = *Find(*C.Root, TEXT("agents"), Agent);
	const int64 Revision = Int(*Find(*C.Root, TEXT("audience"), Agent), TEXT("revision"));
	if ((A.HasField(TEXT("generation")) && Int(A, TEXT("generation")) != Int(Worker, TEXT("generation"))) ||
		(A.HasField(TEXT("revision")) && Int(A, TEXT("revision")) != Revision) ||
		(A.HasField(TEXT("token")) && Int(A, TEXT("token")) != Int(Worker, TEXT("token")))) return C.Fail(TEXT("stale_view"));
	if (A.HasField(TEXT("view_ticket")))
	{
		const FString Ticket = Str(A, TEXT("view_ticket"));
		if (!Id(Ticket)) return C.Fail(TEXT("invalid_view"));
		C.Output->SetStringField(TEXT("view_ticket"), Ticket);
		C.Output->SetNumberField(TEXT("sample_ms"), C.Now);
	}
	C.Output->SetStringField(TEXT("agent"), Agent);
	C.Output->SetNumberField(TEXT("revision"), Revision);
	ShowWork(*C.Root, Agent, Role, C.Now, *C.Output);
	return true;
}

void RegisterRoutes()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_publish"), &ESG::Simulation::Publish, TEXT("host agent:id revision:int viewers:object? generation:count? everyone:member|spectator? schedule:bool? > revision:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_work_state"), &ESG::Simulation::ViewWork, TEXT("live view agent:id generation:count? revision:int? token:count? view_ticket:id? > agent:id generation:int revision:int token:int value:id start:int end:int arrives:int? position:object? goal:object? segment:int? view_ticket:id? sample_ms:int?"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_travel"), &ESG::Simulation::Travel, TEXT("host agent:id ticket:id duration:count route_revision:count goal:object generation:count? token:count? fence:count? origin:object? segment:count? complete:bool? partial:bool? verified:bool? auto:bool? arrive_when:condition? actions:steps? fallback:steps? scene:id? at:int? > origin:object goal:object start:int end:int ticket:id fence:int route_revision:int token:int segment:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_arrive"), &ESG::Simulation::ArriveAtSite, TEXT("host agent:id generations:object generation:count? token:count? segment:count? ticket:id? fence:count? route_revision:count? verified:bool? complete:bool? actions:steps? > agent:id? token:int? due:int? duty:id?"));
}
}
