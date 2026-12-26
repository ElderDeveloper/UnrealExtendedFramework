// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationWork.h"

namespace ESG::Simulation
{
static bool Point(const FRow* P)
{
	return P && P->Values.Num()==3 && P->HasField(TEXT("x")) && P->HasField(TEXT("y")) && P->HasField(TEXT("z")) &&
		OptionalIntegers(*P,{TEXT("x"),TEXT("y"),TEXT("z")},-10000000,10000000);
}

// Compute each sample from the committed endpoints. Rendering never feeds a
// rounded sample back into simulation except at an explicit change of route.
static TSharedRef<FRow> Sample(const FRow& Route,int64 At)
{
	auto Result = MakeShared<FRow>();
	const auto Start = Int(Route,TEXT("start"));
	const auto Duration = Int(Route,TEXT("end"))-Start;
	const auto T = FMath::Clamp<int64>(At-Start,0,Duration);
	const auto& Origin = *Obj(Route,TEXT("origin"));
	const auto& Destination = *Obj(Route,TEXT("goal"));
	for (auto Axis : {TEXT("x"),TEXT("y"),TEXT("z")})
	{
		const auto From = Int(Origin,Axis);
		Result->SetNumberField(Axis,From+(Int(Destination,Axis)-From)*T/Duration);
	}
	return Result;
}

static void StopRoute(FContext& C,FRow& Worker,int64 Tick,const FString& Duty)
{
	const auto& Route = *Obj(Worker,TEXT("route"));
	Worker.SetObjectField(TEXT("position"),Sample(Route,Tick));
	Worker.RemoveField(TEXT("route"));
	Worker.SetNumberField(TEXT("logical_at"),Tick);
	Worker.SetNumberField(TEXT("due"),Tick);
	Worker.SetNumberField(TEXT("token"),Int(Worker,TEXT("token"))+1);
	Worker.SetStringField(TEXT("duty"),Duty);
	C.Emit(TEXT("activity_changed"),Worker);
}

void InterruptRoute(FContext& C,const FRow& Ticket,int64 At)
{
	const auto Agent = Str(Ticket,TEXT("route_agent"));
	if (Agent.IsEmpty()) return;
	auto& Agents = Table(C,TEXT("agents"));
	const auto* Worker = Obj(Agents,Agent);
	const auto* Route = Worker ? Obj(*Worker,TEXT("route")) : nullptr;
	if (Route && Str(*Route,TEXT("ticket"))==Str(Ticket,TEXT("ticket")) &&
		Int(*Route,TEXT("fence"))==Int(Ticket,TEXT("fence")))
		StopRoute(C,Ensure(Agents,Agent),At,TEXT("waiting"));
}

static FRow* GetWorker(FContext& C,const FRow& A)
{
	auto& Agents = Table(C,TEXT("agents"));
	const auto Agent = Str(A,TEXT("agent"));
	const auto* Worker = Obj(Agents,Agent);
	if (C.bResolvedIntent || !Worker || Bool(*Worker,TEXT("retired")) ||
		Int(*Worker,TEXT("generation"))!=Int(A,TEXT("generation")) || Int(*Worker,TEXT("token"))!=Int(A,TEXT("token"))) return nullptr;
	return &Ensure(Agents,Agent);
}

static bool Travel(FContext& C,const FRow& A)
{
	auto* Worker = GetWorker(C,A);
	if (!Worker) return C.Fail(TEXT("stale_wake"));
	const auto Agent = Str(A,TEXT("agent")), Key = Str(A,TEXT("ticket"));
	auto& Tickets = Table(C,TEXT("tickets"));
	auto& Bank = Table(C,TEXT("bank"));
	const auto* Held = Obj(Tickets,Key);
	const auto Fence = Int(A,TEXT("fence")), Duration = Positive(A,TEXT("duration"),0,100000000);
	if (!Held || Str(*Held,TEXT("state"))!=TEXT("reserved") || !Allocation::Live(Bank,Key,Agent,Fence,C.Now))
		return C.Fail(TEXT("stale_lease"));
	if (!Duration || !Positive(A,TEXT("route_revision")) || !Bool(A,TEXT("complete")) || !Bool(A,TEXT("verified")) ||
		!Point(Obj(A,TEXT("goal"))) || C.Now+Duration>=Int(*Held,TEXT("until")) ||
		C.Now+Duration<Int(*Held,TEXT("ready_at"))) return C.Fail(TEXT("incomplete_route"));
	const auto* Old = Obj(*Worker,TEXT("route"));
	if (Worker->HasField(TEXT("job")) || Table(C,TEXT("wakes")).HasField(Agent) ||
		(!Old && (C.Now<Int(*Worker,TEXT("due")) || !Str(*Worker,TEXT("post")).IsEmpty())))
		return C.Fail(TEXT("agent_committed"));
	const auto* Origin = Obj(*Worker,TEXT("position"));
	if (!Origin) Origin = Obj(A,TEXT("origin"));
	if (!Old && !Point(Origin)) return C.Fail(TEXT("invalid_position"));
	const bool Same = Old && Key==Str(*Old,TEXT("ticket"));
	if (Same ? Int(A,TEXT("route_revision"))<=Int(*Old,TEXT("route_revision")) :
		Held->HasField(TEXT("route_revision")) && Int(A,TEXT("route_revision"))!=Int(*Held,TEXT("route_revision")))
		return C.Fail(TEXT("route_changed"));
	auto Next = MakeShared<FRow>();
	if (Old)
	{
		const auto Prior = Str(*Old,TEXT("ticket"));
		if (Int(A,TEXT("segment"))!=Int(*Worker,TEXT("segment")) ||
			!Allocation::Live(Bank,Prior,Agent,Int(*Old,TEXT("fence")),C.Now)) return C.Fail(TEXT("stale_route"));
		if (!Same)
		{
			if (!Allocation::Release(Bank,Prior,Agent,Int(*Old,TEXT("fence")))) return C.Fail(TEXT("stale_lease"));
			Ensure(Tickets,Prior).SetStringField(TEXT("state"),TEXT("redirected"));
		}
		Next->SetObjectField(TEXT("origin"),Sample(*Old,C.Now));
	}
	else Next->SetObjectField(TEXT("origin"),Clone(*Origin));
	Next->SetObjectField(TEXT("goal"),Clone(*Obj(A,TEXT("goal"))));
	Next->SetNumberField(TEXT("start"),C.Now);
	Next->SetNumberField(TEXT("end"),C.Now+Duration);
	Next->SetStringField(TEXT("ticket"),Key);
	Next->SetNumberField(TEXT("fence"),Fence);
	Next->SetNumberField(TEXT("route_revision"),Int(A,TEXT("route_revision")));
	auto& Ticket = Ensure(Tickets,Key);
	Ticket.SetNumberField(TEXT("route_revision"),Int(A,TEXT("route_revision")));
	Ticket.SetStringField(TEXT("route_agent"),Agent);
	Worker->SetObjectField(TEXT("route"),Next);
	Worker->SetNumberField(TEXT("logical_at"),C.Now);
	Worker->SetNumberField(TEXT("due"),C.Now+Duration);
	Worker->SetNumberField(TEXT("segment"),Int(*Worker,TEXT("segment"))+1);
	Worker->SetNumberField(TEXT("token"),Int(*Worker,TEXT("token"))+1);
	Worker->SetStringField(TEXT("duty"),TEXT("travelling"));
	C.Emit(TEXT("activity_changed"),*Worker);
	C.Output = Clone(*Next);
	C.Output->SetNumberField(TEXT("token"),Int(*Worker,TEXT("token")));
	C.Output->SetNumberField(TEXT("segment"),Int(*Worker,TEXT("segment")));
	return true;
}

static bool ArriveAtSite(FContext& C,const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	auto* Worker = GetWorker(C,A);
	const auto* Route = Worker ? Obj(*Worker,TEXT("route")) : nullptr;
	if (!Route || Int(*Worker,TEXT("segment"))!=Int(A,TEXT("segment")) || Str(*Route,TEXT("ticket"))!=Str(A,TEXT("ticket")) ||
		Int(*Route,TEXT("fence"))!=Int(A,TEXT("fence"))) return C.Fail(TEXT("stale_route"));
	if (C.Now<Int(*Route,TEXT("end"))) return C.Fail(TEXT("too_early"));
	if (!Bool(A,TEXT("verified")) || !Bool(A,TEXT("complete")) || !Obj(A,TEXT("generations"))) return C.Fail(TEXT("incomplete_route"));
	auto Request = Clone(A);
	Request->SetStringField(TEXT("action"),TEXT("arrive"));
	Request->SetStringField(TEXT("holder"),Str(A,TEXT("agent")));
	if (!C.Run(TEXT("simulation_lease"),*Request)) return false;
	StopRoute(C,*Worker,C.Now,TEXT("arrived"));
	if (!Steps(C,A,TEXT("actions"))) return false;
	C.Output = Clone(*Worker);
	C.Output->RemoveField(TEXT("seed"));
	return true;
}

static bool Publish(FContext& C,const FRow& A)
{
	const auto Agent = Str(A,TEXT("agent"));
	const auto* Worker = Obj(Table(C,TEXT("agents")),Agent);
	const auto* Viewers = Obj(A,TEXT("viewers"));
	if (C.bResolvedIntent || !Worker || Bool(*Worker,TEXT("retired")) || Int(A,TEXT("generation"))!=Int(*Worker,TEXT("generation")) ||
		!Viewers || Viewers->Values.Num()>128) return C.Fail(TEXT("invalid_view"));
	for (const auto& Pair : Viewers->Values)
	{
		const auto Role = Str(*Viewers,Pair.Key);
		if (!Id(Pair.Key) || (Role!=TEXT("spectator") && Role!=TEXT("member"))) return C.Fail(TEXT("invalid_view"));
	}
	auto& V = Ensure(Table(C,TEXT("audience")),Agent);
	if (Int(A,TEXT("revision"),-1)!=Int(V,TEXT("revision"))) return C.Fail(TEXT("stale_view"));
	V.SetNumberField(TEXT("generation"),Int(A,TEXT("generation")));
	V.SetNumberField(TEXT("revision"),Int(V,TEXT("revision"))+1);
	V.SetObjectField(TEXT("viewers"),Clone(*Viewers));
	C.Output->SetNumberField(TEXT("revision"),Int(V,TEXT("revision")));
	return true;
}

bool ViewWork(FContext& C,const FRow& A)
{
	C.bLiveQuestion = true;
	const auto Agent = Str(A,TEXT("agent"));
	const auto* Worker = Obj(Table(C,TEXT("agents")),Agent);
	const auto* V = Obj(Table(C,TEXT("audience")),Agent);
	const auto* Viewers = V ? Obj(*V,TEXT("viewers")) : nullptr;
	const auto Role = Viewers ? Str(*Viewers,C.Issuer) : FString();
	if (!Worker || Bool(*Worker,TEXT("retired")) || Role.IsEmpty() || Int(*V,TEXT("generation"))!=Int(*Worker,TEXT("generation")))
		return C.Fail(TEXT("not_visible"));
	if ((A.HasField(TEXT("generation")) && Int(A,TEXT("generation"))!=Int(*Worker,TEXT("generation"))) ||
		(A.HasField(TEXT("revision")) && Int(*V,TEXT("revision"))!=Int(A,TEXT("revision"))) ||
		(A.HasField(TEXT("token")) && Int(A,TEXT("token"))!=Int(*Worker,TEXT("token")))) return C.Fail(TEXT("stale_view"));
	if (A.HasField(TEXT("view_ticket")))
	{
		const auto Ticket=Str(A,TEXT("view_ticket"));
		if (!Id(Ticket)) return C.Fail(TEXT("invalid_view"));
		C.Output->SetStringField(TEXT("view_ticket"),Ticket);
		C.Output->SetNumberField(TEXT("sample_ms"),C.Now);
	}
	C.Output->SetStringField(TEXT("agent"),Agent);
	C.Output->SetNumberField(TEXT("generation"),Int(*Worker,TEXT("generation")));
	C.Output->SetNumberField(TEXT("revision"),Int(*V,TEXT("revision")));
	C.Output->SetNumberField(TEXT("token"),Int(*Worker,TEXT("token")));
	C.Output->SetStringField(TEXT("value"),Str(*Worker,TEXT("duty"),TEXT("idle")));
	C.Output->SetNumberField(TEXT("start"),Int(*Worker,TEXT("logical_at")));
	C.Output->SetNumberField(TEXT("end"),Int(*Worker,TEXT("due")));
	if (const auto* Route = Obj(*Worker,TEXT("route")))
	{
		C.Output->SetNumberField(TEXT("segment"),Int(*Worker,TEXT("segment")));
		C.Output->SetObjectField(TEXT("position"),Sample(*Route,C.Now));
		if (Role==TEXT("member"))
			C.Output->SetObjectField(TEXT("goal"),Clone(*Obj(*Route,TEXT("goal"))));
	}
	else if (const auto* Position = Obj(*Worker,TEXT("position"))) C.Output->SetObjectField(TEXT("position"),Clone(*Position));
	return true;
}

void RegisterRoutes()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_publish"), &ESG::Simulation::Publish);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_work_state"), &ESG::Simulation::ViewWork);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_travel"), &ESG::Simulation::Travel);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_arrive"), &ESG::Simulation::ArriveAtSite);
}
}
