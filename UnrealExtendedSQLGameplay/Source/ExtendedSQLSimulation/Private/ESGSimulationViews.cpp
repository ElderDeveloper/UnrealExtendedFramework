// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationUpkeep.h"
#include "ESGSimulationAgents.h"
#include "ESGSimulationDefinitions.h"

// What the host can look up, and what a player may see. A view answers for the one who asks and for nobody
// else. It returns IDs, values and absolute world times, never the order of a queue or a reason of the host.
namespace ESG::Simulation
{
static constexpr int32 MaxShown = 64, MaxPast = 8, MaxAgents = 256;

/** The name of a record in a request, and the family of its rows. */
struct FKind
{
	const TCHAR* Name;
	const TCHAR* Family;
};

static bool Read(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent && A.HasField(TEXT("interval")))
	{
		const FRow* Summary = Known(*C.Root, TEXT("intervals"), Str(A, TEXT("interval")));
		if (!Summary || Str(*Summary, TEXT("owner")) != C.Issuer || !Bool(*Summary, TEXT("closed"))) return C.Fail(TEXT("not_visible"));
		for (const TCHAR* Field : {TEXT("interval"), TEXT("version"), TEXT("cursor"), TEXT("closed"), TEXT("gross"), TEXT("income"), TEXT("fees"), TEXT("paid"), TEXT("debt"), TEXT("units"), TEXT("sales"), TEXT("days")})
			if (const FValue V = Summary->TryGetField(Field)) C.Output->SetField(Field, V);
		return true;
	}
	if (C.bResolvedIntent && A.HasField(TEXT("ticket")))
	{
		const FRow* T = Known(*C.Root, TEXT("tickets"), Str(A, TEXT("ticket")));
		if (!T || Str(*T, TEXT("holder")) != C.Issuer) return C.Fail(TEXT("not_visible"));
		for (const TCHAR* Field : {TEXT("ticket"), TEXT("state"), TEXT("until"), TEXT("fence"), TEXT("costs"), TEXT("generations")}) if (const FValue V = T->TryGetField(Field)) C.Output->SetField(Field, V);
		C.Output->SetStringField(TEXT("value"), Str(*T, TEXT("state")));
		return true;
	}
	if (C.bResolvedIntent) return A.HasField(TEXT("agent")) ? ViewWork(C, A) : C.Fail(TEXT("not_visible"));
	static const FKind Kinds[] = {{TEXT("ticket"), TEXT("tickets")}, {TEXT("scene"), TEXT("scenes")}, {TEXT("agent"), TEXT("agents")}, {TEXT("job"), TEXT("jobs")},
		{TEXT("interval"), TEXT("intervals")}, {TEXT("happening"), TEXT("happenings")}};
	const FRow* Row = nullptr;
	for (const auto& Kind : Kinds) if (!Row && A.HasField(Kind.Name)) Row = Known(*C.Root, Kind.Family, Str(A, Kind.Name));
	if (!Row && A.HasField(TEXT("resource"))) Row = Allocation::BucketOf(BankOf(*C.Root), Str(A, TEXT("resource")));
	if (!Row) return C.Fail(TEXT("unknown_handle"));
	C.Output = Clone(*Row);
	// The marks of the clean-up say when a host looked, not when something happened. The others are notes of the line.
	for (const TCHAR* Field : {TEXT("seed"), TEXT("born"), TEXT("timeline"), TEXT("digest"), TEXT("ended"), TEXT("closed_at"), TEXT("changed_at"), TEXT("freed_at"), TEXT("program"), TEXT("from"), TEXT("granted_at"),
		TEXT("served"), TEXT("told"), TEXT("decided_at")}) C.Output->RemoveField(Field);
	return true;
}

/** Work that is open, for a host that came back or wonders why something stands still. */
static bool Pending(FContext& C, const FRow& A)
{
	const FString Kind = Str(A, TEXT("kind")), After = Str(A, TEXT("after"));
	const int64 Limit = Positive(A, TEXT("limit"), 32, 128);
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	if (!Limit) return C.Fail(TEXT("invalid_limit"));
	static const FKind Kinds[] = {{TEXT("agent"), TEXT("agents")}, {TEXT("wake"), TEXT("wakes")}, {TEXT("ticket"), TEXT("tickets")}, {TEXT("place"), TEXT("buckets")}, {TEXT("job"), TEXT("jobs")}, {TEXT("scene"), TEXT("scenes")},
		{TEXT("interval"), TEXT("intervals")}, {TEXT("production"), TEXT("production")}, {TEXT("happening"), TEXT("happenings")}, {TEXT("steps"), TEXT("owed")}, {TEXT("ended"), TEXT("ended")}};
	auto Counts = MakeShared<FRow>(), Held = MakeShared<FRow>(), Items = MakeShared<FRow>();
	TArray<TPair<FString,FString>> Aside;
	bool bMore = false, bKnown = Kind.IsEmpty();
	int64 Total = 0;
	for (const auto& One : Kinds)
	{
		const FRow* All = Rows(*C.Root, One.Family);
		const int32 Count = All ? All->Values.Num() : 0;
		Counts->SetNumberField(One.Name, Count);
		if (FCString::Strcmp(One.Name, TEXT("ended")) != 0) Total += Count;
		Each(All, [&](const FString& Key, const FRow& Row) { if (Row.HasField(TEXT("stalled"))) Aside.Emplace(FString(One.Name) + TEXT("|") + Key, Str(Row, TEXT("stalled"))); });
		if (Kind != One.Name) continue;
		bKnown = true;
		if (!All) continue;
		for (const FString& Key : SortedKeys(*All))
		{
			const FRow* Row = Obj(*All, Key);
			if (!Row || (!After.IsEmpty() && Key.Compare(After, ESearchCase::CaseSensitive) <= 0)) continue;
			if (Items->Values.Num() >= Limit) { bMore = true; break; }
			auto Item = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("state"), TEXT("duty"), TEXT("due"), TEXT("until"), TEXT("deadline"), TEXT("holder"), TEXT("agent"), TEXT("generation"), TEXT("token"), TEXT("revision"), TEXT("cursor"),
				TEXT("balance"), TEXT("capacity"), TEXT("used"), TEXT("geometry"), TEXT("next"), TEXT("since"), TEXT("kind"), TEXT("id"), TEXT("stalled"), TEXT("held"), TEXT("tries"), TEXT("retry_at")})
				if (const FValue V = Row->TryGetField(Field); V && V->Type != EJson::Object && V->Type != EJson::Array) Item->SetField(Field, V);
			Items->SetObjectField(Key, Item);
		}
	}
	if (!bKnown) return C.Fail(TEXT("invalid_kind"));
	Aside.Sort([](const auto& L, const auto& R) { return L.Key.Compare(R.Key, ESearchCase::CaseSensitive) < 0; });
	for (int32 I = 0; I < Aside.Num() && I < 128; ++I) Held->SetStringField(Aside[I].Key, Aside[I].Value);
	const int64 Next = NextDue(*C.Root, C.Now);
	C.Output->SetNumberField(TEXT("value"), Total);
	C.Output->SetObjectField(TEXT("counts"), Counts);
	C.Output->SetObjectField(TEXT("stalled"), Held);
	C.Output->SetNumberField(TEXT("next"), Next);
	C.Output->SetNumberField(TEXT("overdue"), Next >= 0 ? FMath::Max<int64>(0, C.Now - Next) : 0);
	if (!Kind.IsEmpty()) C.Output->SetObjectField(TEXT("items"), Items);
	C.Output->SetBoolField(TEXT("more"), bMore);
	return true;
}

/** The newest rows first, so an old one cannot hide what matters now. */
static TArray<FString> Newest(const FRow* All, TFunctionRef<bool(const FString&,const FRow&)> Own, const TCHAR* Field, int32 Most, bool& bMore)
{
	TArray<TPair<int64,FString>> Found;
	Each(All, [&](const FString& Key, const FRow& Row) { if (Own(Key, Row)) Found.Emplace(Int(Row, Field), Key); });
	Found.Sort([](const auto& L, const auto& R) { return L.Key == R.Key ? L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0 : L.Key > R.Key; });
	bMore |= Found.Num() > Most;
	TArray<FString> Out;
	for (int32 I = 0; I < Found.Num() && I < Most; ++I) Out.Add(Found[I].Value);
	return Out;
}

static bool TicketView(FContext& C, const FRow&)
{
	auto Tickets = MakeShared<FRow>();
	bool bMore = false, bOlder = false;
	for (const TCHAR* Family : {TEXT("tickets"), TEXT("ended")})
	{
		const FRow* All = Rows(*C.Root, Family);
		const bool bEnded = Family[0] == TEXT('e');
		// The player also learns how the last ones ended. The clock has no say in it, or the view would change by itself.
		const auto Own = Newest(All, [&](const FString& Key, const FRow& T) { return Str(T, TEXT("holder")) == C.Issuer && (!bEnded || Key.StartsWith(TEXT("tickets|"))); },
			bEnded ? TEXT("ended") : TEXT("sequence"), bEnded ? MaxPast : MaxShown, bEnded ? bOlder : bMore);
		for (const FString& Key : Own)
		{
			const FRow& T = *Obj(*All, Key);
			auto One = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("state"), TEXT("until"), TEXT("fence"), TEXT("costs"), TEXT("generations"), TEXT("ready_at"), TEXT("closed_at")}) if (const FValue V = T.TryGetField(Field)) One->SetField(Field, V);
			One->SetNumberField(TEXT("since"), Int(T, TEXT("enqueued")));
			Tickets->SetObjectField(Str(T, TEXT("ticket"), Key), One);
		}
	}
	C.Output->SetObjectField(TEXT("tickets"), Tickets);
	C.Output->SetBoolField(TEXT("more"), bMore);
	return true;
}

static bool SceneViewOf(FContext& C, const FRow&)
{
	auto Scenes = MakeShared<FRow>();
	bool bMore = false, bOlder = false;
	for (const TCHAR* Family : {TEXT("scenes"), TEXT("ended")})
	{
		const FRow* All = Rows(*C.Root, Family);
		const bool bEnded = Family[0] == TEXT('e');
		auto RoleOf = [&](const FRow& S) -> FString
		{
			if (const FRow* Cast = Obj(S, TEXT("cast"))) for (const FString& Role : SortedKeys(*Cast)) if (Str(*Cast, Role) == C.Issuer) return Role;
			return {};
		};
		const auto Own = Newest(All, [&](const FString& Key, const FRow& S) { return (!bEnded || Key.StartsWith(TEXT("scenes|"))) && !RoleOf(S).IsEmpty(); },
			bEnded ? TEXT("ended") : TEXT("started_at"), bEnded ? MaxPast : MaxShown, bEnded ? bOlder : bMore);
		for (const FString& Key : Own)
		{
			// The own role, the own answer and the time that is left. Nobody else's name and no later step.
			const FRow& S = *Obj(*All, Key);
			const FString Role = RoleOf(S);
			auto One = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("state"), TEXT("generation"), TEXT("deadline"), TEXT("closed_at")}) if (const FValue V = S.TryGetField(Field)) One->SetField(Field, V);
			One->SetStringField(TEXT("role"), Role);
			One->SetNumberField(TEXT("role_generation"), Obj(S, TEXT("role_generations")) ? Int(*Obj(S, TEXT("role_generations")), Role, 1) : 1);
			One->SetBoolField(TEXT("interrupted"), Obj(S, TEXT("interrupted")) && Obj(S, TEXT("interrupted"))->HasField(Role));
			auto Waits = MakeShared<FRow>();
			if (!S.HasField(TEXT("threads")) && !bEnded)
			{
				auto Wait = MakeShared<FRow>();
				Wait->SetNumberField(TEXT("until"), Int(S, TEXT("deadline")));
				Wait->SetBoolField(TEXT("answered"), Obj(S, TEXT("accepted")) && Obj(S, TEXT("accepted"))->HasField(Role));
				Waits->SetObjectField(TEXT("scene"), Wait);
			}
			Each(Obj(S, TEXT("waits")), [&](const FString& Name, const FRow& Open)
			{
				if (!Arr(Open, TEXT("roles")).ContainsByPredicate([&](const FValue& V) { return TextOf(V) == Role; })) return;
				auto Wait = MakeShared<FRow>();
				Wait->SetNumberField(TEXT("until"), Int(Open, TEXT("until"), Int(S, TEXT("deadline"))));
				Wait->SetBoolField(TEXT("answered"), Obj(Open, TEXT("accepted")) && Obj(Open, TEXT("accepted"))->HasField(Role));
				Waits->SetObjectField(Name, Wait);
			});
			One->SetObjectField(TEXT("waits"), Waits);
			Scenes->SetObjectField(Str(S, TEXT("scene"), Key), One);
		}
	}
	C.Output->SetObjectField(TEXT("scenes"), Scenes);
	C.Output->SetBoolField(TEXT("more"), bMore);
	return true;
}

/** The published hours of an agent, for example when a shop opens. Only what the shifts say, not the decisions. */
static void ShowSchedule(const FContext& C, const FString& Agent, FRow& Out)
{
	const FRow* Plan = ScheduleOf(*C.Root, Agent);
	if (!Plan) return;
	TArray<TPair<int64,FValue>> Hours;
	for (const FValue& Entry : Arr(*Plan, TEXT("shifts")))
	{
		const FRow* Shift = ShiftOf(*C.Root, Entry);
		if (!Shift) continue;
		const int64 Every = Int(*Shift, TEXT("every"));
		int64 From = Int(*Shift, TEXT("from")), Until = Int(*Shift, TEXT("until"), LastTick);
		if (Every && C.Now >= Until) { const int64 Rounds = (C.Now - Until) / Every + 1; From += Rounds * Every; Until += Rounds * Every; }
		if (Until <= C.Now) continue;
		auto One = MakeShared<FRow>();
		One->SetStringField(TEXT("duty"), Str(*Shift, TEXT("duty")));
		if (!Str(*Shift, TEXT("post")).IsEmpty()) One->SetStringField(TEXT("post"), Str(*Shift, TEXT("post")));
		One->SetNumberField(TEXT("from"), From);
		if (Until < LastTick) One->SetNumberField(TEXT("until"), Until);
		Hours.Emplace(From, MakeShared<FJsonValueObject>(One));
	}
	Hours.StableSort([](const auto& L, const auto& R) { return L.Key < R.Key; });
	TArray<FValue> List;
	for (int32 I = 0; I < Hours.Num() && I < 8; ++I) List.Add(Hours[I].Value);
	Out.SetArrayField(TEXT("hours"), List);
}

static bool AgentView(FContext& C, const FRow& A)
{
	auto Agents = MakeShared<FRow>();
	bool bMore = false;
	const FRow* All = Rows(*C.Root, TEXT("audience"));
	const FString Only = Str(A, TEXT("agent")), Kind = Str(A, TEXT("role")), After = Str(A, TEXT("after"));
	if (All)
		for (const FString& Agent : SortedKeys(*All))
		{
			if ((!Only.IsEmpty() && Agent != Only) || (!After.IsEmpty() && Agent.Compare(After, ESearchCase::CaseSensitive) <= 0)) continue;
			const FString Role = AudienceRole(*C.Root, Agent, C.Issuer);
			const FRow* Worker = Role.IsEmpty() ? nullptr : Find(*C.Root, TEXT("agents"), Agent);
			if (!Worker || (!Kind.IsEmpty() && Str(*Worker, TEXT("role")) != Kind)) continue;
			if (Agents->Values.Num() >= MaxAgents) { bMore = true; break; }
			auto One = MakeShared<FRow>();
			const FRow* Route = Obj(*Worker, TEXT("route"));
			// A view that is always different would travel to everybody all the time. A member knows both ends of the
			// way and needs no samples. Everybody else gets a point for each full second.
			const int64 Second = Route ? FMath::Max(Int(*Route, TEXT("start")), C.Now / 1000 * 1000) : C.Now;
			ShowWork(*C.Root, Agent, Role, Second, *One);
			if (Route && One->HasField(TEXT("goal")) && IsPoint(Obj(*Route, TEXT("origin"))))
			{
				One->RemoveField(TEXT("position"));
				One->SetObjectField(TEXT("origin"), Clone(*Obj(*Route, TEXT("origin"))));
			}
			else if (Route) One->SetNumberField(TEXT("sampled_at"), Second);
			if (Bool(*Obj(*All, Agent), TEXT("schedule"))) ShowSchedule(C, Agent, *One);
			Agents->SetObjectField(Agent, One);
		}
	C.Output->SetObjectField(TEXT("agents"), Agents);
	C.Output->SetBoolField(TEXT("more"), bMore);
	return true;
}

static bool CreditView(FContext& C, const FRow&)
{
	const FRow* Own = Find(*C.Root, TEXT("credits"), C.Issuer);
	C.Output->SetObjectField(TEXT("credits"), Own ? Clone(*Own) : MakeShared<FRow>());
	auto Streams = MakeShared<FRow>();
	bool bMore = false, bOlder = false;
	const FRow* Trays = Rows(*C.Root, TEXT("production"));
	for (const FString& Key : Trays ? SortedKeys(*Trays) : TArray<FString>())
	{
		const FRow* Tray = Obj(*Trays, Key);
		if (!Tray || Str(*Tray, TEXT("owner")) != C.Issuer) continue;
		if (Streams->Values.Num() >= MaxShown) { bMore = true; break; }
		const FRow& Stream = *Tray;
		auto One = MakeShared<FRow>();
		for (const TCHAR* Field : {TEXT("unit"), TEXT("generation"), TEXT("balance"), TEXT("pending"), TEXT("applied"), TEXT("admitted"), TEXT("revision"), TEXT("closed"), TEXT("room")}) if (const FValue V = Stream.TryGetField(Field)) One->SetField(Field, V);
		Streams->SetObjectField(Key, One);
	}
	C.Output->SetObjectField(TEXT("production"), Streams);
	auto Intervals = MakeShared<FRow>();
	const FRow* Past = Rows(*C.Root, TEXT("ended"));
	for (const FString& Key : Newest(Past, [&](const FString& Name, const FRow& S) { return Name.StartsWith(TEXT("intervals|")) && Str(S, TEXT("owner")) == C.Issuer; }, TEXT("ended"), MaxPast, bOlder))
	{
		const FRow& S = *Obj(*Past, Key);
		auto One = MakeShared<FRow>();
		for (const TCHAR* Field : {TEXT("cursor"), TEXT("gross"), TEXT("income"), TEXT("fees"), TEXT("paid"), TEXT("debt"), TEXT("units"), TEXT("sales")}) if (const FValue V = S.TryGetField(Field)) One->SetField(Field, V);
		Intervals->SetObjectField(Str(S, TEXT("interval"), Key), One);
	}
	C.Output->SetObjectField(TEXT("intervals"), Intervals);
	C.Output->SetBoolField(TEXT("more"), bMore);
	return true;
}

bool RegisterViews()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_read"), &ESG::Simulation::Read, TEXT("ask ticket:id? scene:id? agent:id? job:id? interval:id? resource:id? happening:id? generation:count? revision:int? token:count? view_ticket:id?"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_pending"), &ESG::Simulation::Pending, TEXT("host live kind:agent|wake|ticket|place|job|scene|interval|production|happening|steps|ended? after:text? limit:count? > value:int counts:object stalled:object next:int overdue:int items:object? more:bool"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_ticket_view"), &ESG::Simulation::TicketView, TEXT("view > tickets:object more:bool"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_scene_view"), &ESG::Simulation::SceneViewOf, TEXT("view > scenes:object more:bool"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_agent_view"), &ESG::Simulation::AgentView, TEXT("live view agent:id? role:id? after:id? > agents:object more:bool"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_credit_view"), &ESG::Simulation::CreditView, TEXT("view > credits:object production:object intervals:object more:bool"));
	return true;
}
}
