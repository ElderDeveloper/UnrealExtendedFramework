// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationWork.h"

namespace ESG::Simulation
{
using namespace ESG::World;

FRow& Table(FContext& C, const FString& Name)
{
	return Ensure(C.State(TEXT("simulation")), Name);
}

static bool RegisterAgent(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("agent"));
	FRow& Agents = Table(C, TEXT("agents"));
	const auto* Previous = Obj(Agents,Key);
	const int64 Generation = Positive(A,TEXT("generation"),1);
	if (C.bResolvedIntent || !Id(Key) || !Generation ||
		(Previous && (!Bool(*Previous,TEXT("retired")) || Generation<=Int(*Previous,TEXT("generation")))) ||
		!OptionalIds(A,{TEXT("role"),TEXT("home"),TEXT("profile")}) || !OptionalFields(A,EJson::Boolean,{TEXT("hired")}) ||
		!OptionalIntegers(A,{TEXT("skill")},0,1000) || !OptionalIntegers(A,{TEXT("seed")}) || !Positive(A,TEXT("version"),1))
		return C.Fail(TEXT("invalid_agent"));
	if (Previous) Agents.RemoveField(Key);
	FRow& Worker = Ensure(Agents, Key);
	for (auto Field : {TEXT("profile"),TEXT("home"),TEXT("role"),TEXT("skill"),TEXT("hired")})
		if (A.HasField(Field)) Worker.SetField(Field,A.TryGetField(Field));
	Worker.SetNumberField(TEXT("version"),Int(A,TEXT("version"),1));
	Worker.SetStringField(TEXT("agent"), Key);
	Worker.SetNumberField(TEXT("generation"), Int(A, TEXT("generation"), 1));
	Worker.SetNumberField(TEXT("seed"), Int(A, TEXT("seed")));
	Worker.SetNumberField(TEXT("token"), 1);
	Worker.SetNumberField(TEXT("due"), C.Now);
	C.Output = Clone(Worker);
	C.Output->RemoveField(TEXT("seed"));
	return true;
}

static bool Assign(FContext& C, const FRow& A, int64 Tick, bool Scheduled)
{
	const FString Key = Str(A, TEXT("agent"));
	FRow& Agents = Table(C, TEXT("agents"));
	if (!Obj(Agents, Key)) return C.Fail(TEXT("unknown_agent"));
	FRow& Worker = Ensure(Agents, Key);
	if (Bool(Worker,TEXT("retired")) || Worker.HasField(TEXT("job")) || Worker.HasField(TEXT("route"))) return C.Fail(TEXT("agent_committed"));
	if (Int(Worker, TEXT("generation")) != Int(A, TEXT("generation")) || Int(Worker, TEXT("token")) != Int(A, TEXT("token"))) return C.Fail(TEXT("stale_wake"));
	if (Tick < Int(Worker, TEXT("due")) && !Bool(A, TEXT("interrupt"))) return C.Fail(TEXT("not_due"));
	FRow& Posts = Table(C, TEXT("posts"));
	auto FreePost = [&](const FString& Post)
	{
		const FString Holder = Str(Posts, Post);
		if (Post.IsEmpty() || Holder.IsEmpty() || Holder == Key) return true;
		const auto* Other = Obj(Agents, Holder);
		return !Other || Int(*Other, TEXT("due")) <= Tick;
	};
	FString Choice = Str(A, TEXT("duty"));
	FString Post = Str(A, TEXT("post"));
	int64 Next = Tick + Positive(A, TEXT("duration"), 1);
	if (Next <= Tick || Next > 9007199254740991LL) return C.Fail(TEXT("invalid_duration"));
	if (Scheduled && A.HasField(TEXT("until"))) Next = FMath::Min(Next, Int(A, TEXT("until")));
	if (!OptionalFields(A, EJson::Array, {TEXT("routine"), TEXT("shifts")}) ||
		!OptionalIds(A, {TEXT("post"), TEXT("duty")}) || !IdList(A, TEXT("step_ids"))) return C.Fail(TEXT("bad_routine"));
	const auto& Shifts = Arr(A, TEXT("shifts"));
	if (Shifts.Num() > 32) return C.Fail(TEXT("bad_shift"));
	int64 Best = MIN_int64;
	for (const auto& V : Shifts)
	{
		const auto* Shift = AsRow(V);
		if (!Shift || !Id(Str(*Shift, TEXT("duty"))) || !OptionalIds(*Shift, {TEXT("post")}) ||
			!OptionalIntegers(*Shift, {TEXT("priority")}, MIN_int32, MAX_int32) ||
			!OptionalIntegers(*Shift, {TEXT("from"), TEXT("until")}, 0)) return C.Fail(TEXT("bad_shift"));
		const int64 From = Int(*Shift, TEXT("from")), End = Int(*Shift, TEXT("until"), MAX_int64);
		if (From >= End) return C.Fail(TEXT("bad_shift"));
		if (From > Tick) { Next = FMath::Min(Next, From); continue; }
		if (End <= Tick) continue;
		Next = FMath::Min(Next, End);
		const int64 Priority = Int(*Shift, TEXT("priority"));
		const FString Name = Str(*Shift, TEXT("duty")), Place = Str(*Shift, TEXT("post"));
		if (Priority < Best || (Priority == Best && Name.Compare(Choice, ESearchCase::CaseSensitive) >= 0) || !FreePost(Place)) continue;
		bool Pass = false;
		if (!Condition(C, *Shift, Pass)) return false;
		if (!Pass) continue;
		Best = Priority;
		Choice = Name;
		Post = Place;
	}
	Worker.RemoveField(TEXT("selected_priority"));
	if (Best != MIN_int64) Worker.SetNumberField(TEXT("selected_priority"), Best);
	const int64 Ordinal = Int(Worker, TEXT("ordinal")) + 1;
	const FString Stream = C.Scope + TEXT("|") + Key + TEXT("|") + LexToString(Int(Worker, TEXT("generation"))) + TEXT("|") + LexToString(Int(Worker, TEXT("seed"))) + TEXT("|") + LexToString(Ordinal);
	const auto& Routine = Arr(A, TEXT("routine"));
	const auto& StepIds = Arr(A, TEXT("step_ids"));
	if (!StepIds.IsEmpty() && StepIds.Num() != Routine.Num()) return C.Fail(TEXT("bad_routine"));
	if (Routine.Num() > 32 || (!Choice.IsEmpty() && !Id(Choice))) return C.Fail(TEXT("bad_routine"));
	for (int32 I = 0; I < Routine.Num() && Choice.IsEmpty(); ++I)
	{
		const int32 Index = static_cast<int32>((Int(Worker, TEXT("step")) + I) % Routine.Num());
		const FRow* Group = AsRow(Routine[Index]);
		if (!Group || Group->Values.Num() > 32) return C.Fail(TEXT("bad_step"));
		TMap<FString, int32> Weights;
		for (const auto& Pair : Group->Values)
		{
			const FRow* Candidate = AsRow(Pair.Value);
			if (!Id(Pair.Key) || !Candidate || !OptionalFields(*Candidate, EJson::Boolean, {TEXT("eligible")}) ||
				!OptionalIntegers(*Candidate, {TEXT("weight"), TEXT("chance")}, 0, 1000000) ||
				!OptionalIntegers(*Candidate, {TEXT("from"), TEXT("until")}, 0) || !OptionalIds(*Candidate, {TEXT("post")})) return C.Fail(TEXT("bad_duty"));
			if (!Bool(*Candidate, TEXT("eligible"), true) || Tick < Int(*Candidate, TEXT("from")) || Tick >= Int(*Candidate, TEXT("until"), MAX_int64) ||
				!FreePost(Str(*Candidate, TEXT("post")))) continue;
			bool Pass = false;
			if (!Condition(C, *Candidate, Pass)) return false;
			if (Pass) Weights.Add(Pair.Key, static_cast<int32>(Int(*Candidate, TEXT("weight"), 1)));
		}
		const FString StepKey = Stream + TEXT("|") + (StepIds.IsEmpty() ? LexToString(Index) : StepIds[Index]->AsString());
		const FString Winner = Pick(Weights, StepKey + TEXT("|choice"));
		const FRow* Picked = Obj(*Group, Winner);
		if (!Picked || Draw(StepKey + TEXT("|chance")) >= Int(*Picked, TEXT("chance"), 1000000)) continue;
		Choice = Winner;
		Post = Str(*Picked, TEXT("post"), Post);
		Worker.SetNumberField(TEXT("step"), (Index + 1) % Routine.Num());
	}
	if (Scheduled && (Choice.IsEmpty() || !FreePost(Post))) { Choice.Reset(); Post.Reset(); }
	if (!Post.IsEmpty() && (Choice.IsEmpty() || !FreePost(Post))) return C.Fail(TEXT("post_taken"));
	const FString Previous = Str(Worker, TEXT("post"));
	if (!Previous.IsEmpty() && Str(Posts, Previous) == Key) Posts.RemoveField(Previous);
	if (!Post.IsEmpty()) Posts.SetStringField(Post, Key);
	Worker.SetStringField(TEXT("post"), Post);
	Worker.SetStringField(TEXT("duty"), Choice.IsEmpty() ? TEXT("waiting") : Choice);
	Worker.SetNumberField(TEXT("token"), Int(Worker, TEXT("token")) + 1);
	Worker.SetNumberField(TEXT("ordinal"), Ordinal);
	Worker.SetNumberField(TEXT("due"), Next);
	Worker.SetNumberField(TEXT("logical_at"), Tick);
	C.Emit(TEXT("activity_changed"), Worker);
	C.Output = Clone(Worker);
	C.Output->RemoveField(TEXT("seed"));
	return true;
}

static bool Duty(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Assign(C, A, C.Now, false)) return false;
	Table(C, TEXT("wakes")).RemoveField(Str(A, TEXT("agent")));
	return true;
}

static bool Schedule(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const FString Key = Str(A, TEXT("agent"));
	auto& Agents = Table(C, TEXT("agents"));
	if (!Obj(Agents, Key)) return C.Fail(TEXT("unknown_agent"));
	auto& Worker = Ensure(Agents, Key);
	if (Bool(Worker,TEXT("retired")) || Worker.HasField(TEXT("job")) || Worker.HasField(TEXT("route"))) return C.Fail(TEXT("agent_committed"));
	if (Int(A, TEXT("token")) != Int(Worker, TEXT("token")) || Int(A, TEXT("generation")) != Int(Worker, TEXT("generation")))
		return C.Fail(TEXT("stale_wake"));
	const int64 Due = Int(A, TEXT("due"), -1);
	if (Due < C.Now || !Positive(A, TEXT("duration")) || !OptionalIntegers(A, {TEXT("priority")}, MIN_int32, MAX_int32) ||
		!OptionalIds(A, {TEXT("line")}) || !OptionalIntegers(A, {TEXT("until")}, Due + 1) ||
		!OptionalFields(A, EJson::Array, {TEXT("shifts"), TEXT("routine")})) return C.Fail(TEXT("bad_schedule"));
	auto& Wakes = Table(C, TEXT("wakes"));
	if (!Wakes.HasField(Key) && Wakes.Values.Num() >= 512) return C.Fail(TEXT("wake_limit"));
	if (!Str(Worker, TEXT("post")).IsEmpty() && Due < Int(Worker, TEXT("due")) && !Bool(A, TEXT("interrupt")))
		return C.Fail(TEXT("not_due"));
	auto& State = C.State(TEXT("simulation"));
	const int64 Sequence = Int(State, TEXT("wake_sequence")) + 1;
	auto Wake = Clone(A);
	Wake->SetStringField(TEXT("owner"), C.Issuer);
	Wake->SetStringField(TEXT("line"), Str(A, TEXT("line"), Key));
	Wake->SetNumberField(TEXT("sequence"), Sequence);
	Wake->SetNumberField(TEXT("token"), Int(Worker, TEXT("token")) + 1);
	Wakes.SetObjectField(Key, Wake);
	State.SetNumberField(TEXT("wake_sequence"), Sequence);
	Worker.SetNumberField(TEXT("token"), Int(*Wake, TEXT("token")));
	Worker.SetNumberField(TEXT("due"), Due);
	C.Output = Clone(Worker);
	C.Output->RemoveField(TEXT("seed"));
	return true;
}

static const FRow* FirstWake(const FRow& Wakes)
{
	auto Earlier = [](const FRow& L, const FRow& R)
	{
		if (Int(L, TEXT("due")) != Int(R, TEXT("due"))) return Int(L, TEXT("due")) < Int(R, TEXT("due"));
		if (Int(L, TEXT("priority")) != Int(R, TEXT("priority"))) return Int(L, TEXT("priority")) > Int(R, TEXT("priority"));
		const int32 Order = Str(L, TEXT("line")).Compare(Str(R, TEXT("line")), ESearchCase::CaseSensitive);
		return Order ? Order < 0 : Int(L, TEXT("sequence")) < Int(R, TEXT("sequence"));
	};
	const FRow* First = nullptr;
	for (const auto& Pair : Wakes.Values)
	{
		const auto* Wake = AsRow(Pair.Value);
		if (!First || Earlier(*Wake, *First)) First = Wake;
	}
	return First;
}

static bool NextDuty(FContext& C, const FRow& A)
{
	const auto& Wakes = Table(C, TEXT("wakes"));
	if (C.bResolvedIntent)
	{
		// Global queue order, line IDs and other agents' deadlines are private.
		const auto Agent = Str(A,TEXT("agent"));
		const auto* Audience = Obj(Table(C,TEXT("audience")),Agent);
		const auto* Roles = Audience ? Obj(*Audience,TEXT("viewers")) : nullptr;
		if (!Roles || Str(*Roles,C.Issuer)!=TEXT("member")) return C.Fail(TEXT("not_visible"));
		if (!ViewWork(C,A)) return false;
		const auto* Selected = Obj(Wakes,Agent);
		const int64 Due = Selected ? Int(*Selected,TEXT("due")) : -1;
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("value"),Due);
		C.Output->SetBoolField(TEXT("more"),Due>=0 && Due<=C.Now);
		return true;
	}
	const auto* Wake = A.HasField(TEXT("agent")) ? Obj(Wakes, Str(A, TEXT("agent"))) : FirstWake(Wakes);
	C.Output = MakeShared<FRow>();
	if (Wake)
		for (const TCHAR* Field : {TEXT("agent"), TEXT("generation"), TEXT("token"), TEXT("due"), TEXT("line"), TEXT("priority")})
			if (Wake->HasField(Field)) C.Output->SetField(Field, Wake->Values[Field]);
	C.Output->SetNumberField(TEXT("value"), Wake ? Int(*Wake, TEXT("due")) : -1);
	C.Output->SetNumberField(TEXT("count"), Wakes.Values.Num());
	C.Output->SetBoolField(TEXT("more"), Wake && Int(*Wake, TEXT("due")) <= C.Now);
	C.Output->SetNumberField(TEXT("overdue"), Wake ? FMath::Max<int64>(0,C.Now-Int(*Wake,TEXT("due"))) : 0);
	return true;
}

static bool Dispatch(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	auto& Wakes = Table(C, TEXT("wakes"));
	const int64 Limit = Positive(A, TEXT("limit"), 16, 64);
	if (!Limit) return C.Fail(TEXT("invalid_limit"));
	TArray<FValue> Decisions;
	for (int32 I = 0; I < Limit; ++I)
	{
		const auto* Head = FirstWake(Wakes);
		if (!Head || Int(*Head, TEXT("due")) > C.Now) break;
		const FString Key = Str(*Head, TEXT("agent"));
		TGuardValue<FString> Origin(C.Issuer, Str(*Head, TEXT("owner"), C.Issuer));
		const int64 Tick = Int(*Head, TEXT("due"));
		auto& Worker = Ensure(Table(C, TEXT("agents")), Key);
		if (Int(Worker, TEXT("token")) != Int(*Head, TEXT("token")) ||
			Int(Worker, TEXT("generation")) != Int(*Head, TEXT("generation")))
		{
			Wakes.RemoveField(Key);
			continue;
		}
		if (Tick >= Int(*Head, TEXT("until"), MAX_int64))
		{
			auto& Posts = Table(C, TEXT("posts"));
			const FString Post = Str(Worker, TEXT("post"));
			if (!Post.IsEmpty() && Str(Posts, Post) == Key) Posts.RemoveField(Post);
			Worker.RemoveField(TEXT("post"));
			Worker.RemoveField(TEXT("selected_priority"));
			Worker.SetStringField(TEXT("duty"), TEXT("idle"));
			Worker.SetNumberField(TEXT("logical_at"), Tick);
			Worker.SetNumberField(TEXT("token"), Int(Worker, TEXT("token")) + 1);
			Wakes.RemoveField(Key);
			C.Emit(TEXT("activity_changed"), Worker);
			C.Output = Clone(Worker);
			C.Output->RemoveField(TEXT("seed"));
		}
		else
		{
			if (!Assign(C, *Head, Tick, true)) return false;
			auto& Wake = Ensure(Wakes, Key);
			Wake.SetNumberField(TEXT("token"), Int(Worker, TEXT("token")));
			Wake.SetNumberField(TEXT("due"), Int(Worker, TEXT("due")));
		}
		Decisions.Add(MakeShared<FJsonValueObject>(C.Output));
	}
	FRow Query;
	NextDuty(C, Query);
	C.Output->SetArrayField(TEXT("decisions"), Decisions);
	return true;
}

static bool Resource(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const FString ResourceId = Str(A, TEXT("resource"));
	const int64 Generation = Positive(A, TEXT("generation"));
	const int64 Limit = Int(A, TEXT("capacity"), -1);
	FRow& Bank = Table(C, TEXT("bank"));
	if (Limit < 0 || Limit > MAX_int32 || !Generation || !Id(ResourceId)) return C.Fail(TEXT("invalid_capacity"));
	const FRow* Old = Allocation::BucketOf(Bank, ResourceId);
	if (Old && Generation < Int(*Old, TEXT("generation"))) return C.Fail(TEXT("old_generation"));
	const int64 Revision = Old ? Int(*Old, TEXT("revision")) : 0;
	if (A.HasField(TEXT("revision")) && Int(A, TEXT("revision"), -1) != Revision) return C.Fail(TEXT("capacity_changed"));
	const bool Replaced = Old && Generation != Int(*Old, TEXT("generation"));
	if (Old && (Replaced || Limit < Int(*Old, TEXT("capacity"))))
	{
		FRow& Tickets = Table(C, TEXT("tickets"));
		TArray<FString> Held;
		for (const auto& Pair : Tickets.Values)
		{
			auto& T = *Pair.Value->AsObject();
			const auto* Costs = Obj(T, TEXT("costs"));
			if (!Costs || !Costs->HasField(ResourceId)) continue;
			const FString State = Str(T, TEXT("state"));
			if (State == TEXT("waiting") && (Replaced || Int(*Costs, ResourceId) > Limit)) T.SetStringField(TEXT("state"), TEXT("cancelled"));
			else if (State == TEXT("reserved") || State == TEXT("occupied")) Held.Add(Pair.Key);
		}
		// Release expired holds, then newest reservations before displacing occupants.
		auto Rank = [&](const FRow& T)
		{
			return Int(T, TEXT("until")) <= C.Now ? 0 : (Str(T, TEXT("state")) == TEXT("reserved") ? 1 : 2);
		};
		Held.Sort([&](const FString& X, const FString& Y)
		{
			const auto& L = *Obj(Tickets, X);
			const auto& R = *Obj(Tickets, Y);
			return Rank(L) == Rank(R) ? Int(L, TEXT("fence")) > Int(R, TEXT("fence")) : Rank(L) < Rank(R);
		});
		for (const FString& Key : Held)
		{
			auto& T = Ensure(Tickets, Key);
			const bool Expired = Int(T, TEXT("until")) <= C.Now;
			if (!Replaced && !Expired && Allocation::Load(Bank, ResourceId) <= Limit) break;
			if (!Allocation::Release(Bank, Key, Str(T, TEXT("holder")), Int(T, TEXT("fence")))) return C.Fail(TEXT("orphaned_ticket"));
			InterruptRoute(C,T,Expired ? Int(T,TEXT("until")) : C.Now);
			T.SetStringField(TEXT("state"), Expired ? TEXT("expired") : TEXT("revoked"));
		}
	}
	if (!Allocation::Configure(Bank, ResourceId, Generation, Limit)) return C.Fail(TEXT("invalid_capacity"));
	auto& Bucket = Ensure(Ensure(Bank, TEXT("buckets")), ResourceId);
	Bucket.SetNumberField(TEXT("revision"), Revision + 1);
	C.Output = Clone(Bucket);
	return true;
}

static bool Ticket(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("ticket"));
	const FString Holder = Str(A, TEXT("holder"), C.Issuer);
	if (C.bResolvedIntent && Holder!=C.Issuer) return C.Fail(TEXT("wrong_holder"));
	FRow& Tickets = Table(C, TEXT("tickets"));
	const FRow* Costs = Obj(A, TEXT("costs"));
	const int64 Wait = Positive(A, TEXT("wait"));
	const int64 Ttl = Positive(A, TEXT("ttl"));
	if (C.Now + Wait > 9007199254740991LL || C.Now + Ttl > 9007199254740991LL) return C.Fail(TEXT("invalid_ticket"));
	if (!OptionalIntegers(A, {TEXT("priority")}, 0, 100) || !OptionalIntegers(A, {TEXT("route_revision")}, 1, MAX_int32) ||
		!OptionalIntegers(A, {TEXT("ready_at")}, C.Now)) return C.Fail(TEXT("invalid_ticket"));
	if (!Id(Key) || !Id(Holder) || Tickets.HasField(Key) || !Wait || !Ttl || !Costs || Costs->Values.IsEmpty() || Costs->Values.Num() > 64)
		return C.Fail(TEXT("invalid_ticket"));
	FRow& Bank = Table(C, TEXT("bank"));
	const FRow* Generations = Obj(A, TEXT("generations"));
	for (const auto& Pair : Costs->Values)
	{
		const FRow* B = Allocation::BucketOf(Bank, Pair.Key);
		if (!B || !Generations || Int(*Generations, Pair.Key) != Int(*B, TEXT("generation"))) return C.Fail(TEXT("stale_destination"));
		if (!Positive(*Costs, Pair.Key, 0, Int(*B, TEXT("capacity")))) return C.Fail(TEXT("impossible_ticket"));
	}
	FRow& T = Ensure(Tickets, Key);
	T.SetStringField(TEXT("ticket"), Key);
	T.SetStringField(TEXT("holder"), Holder);
	T.SetStringField(TEXT("state"), TEXT("waiting"));
	T.SetNumberField(TEXT("priority"), FMath::Clamp<int64>(Int(A, TEXT("priority")), 0, 100));
	T.SetNumberField(TEXT("enqueued"), C.Now);
	T.SetNumberField(TEXT("sequence"), Tickets.Values.Num());
	T.SetNumberField(TEXT("until"), C.Now + Wait);
	T.SetNumberField(TEXT("ttl"), Ttl);
	T.SetObjectField(TEXT("costs"), Clone(*Costs));
	T.SetObjectField(TEXT("generations"), Clone(*Generations));
	if (A.HasField(TEXT("route_revision"))) T.SetNumberField(TEXT("route_revision"), Int(A, TEXT("route_revision")));
	if (A.HasField(TEXT("ready_at"))) T.SetNumberField(TEXT("ready_at"), Int(A, TEXT("ready_at")));
	C.Output = Clone(T);
	return true;
}

static bool Advance(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	FRow& Tickets = Table(C, TEXT("tickets"));
	FRow& Bank = Table(C, TEXT("bank"));
	const int64 Limit = Positive(A, TEXT("limit"), 16, 128);
	if (!Limit || !OptionalFields(A, EJson::Object, {TEXT("eligible")})) return C.Fail(TEXT("invalid_limit"));
	TArray<FString> Waiting;
	for (const FString& Key : SortedKeys(Tickets))
	{
		FRow& T = Ensure(Tickets, Key);
		const FString State = Str(T, TEXT("state"));
		if (State != TEXT("waiting") && State != TEXT("reserved") && State != TEXT("occupied")) continue;
		if (Int(T, TEXT("until")) <= C.Now)
		{
			if (State != TEXT("waiting") && !Allocation::Release(Bank, Key, Str(T, TEXT("holder")), Int(T, TEXT("fence")))) return C.Fail(TEXT("lost_lease"));
			if (State!=TEXT("waiting")) InterruptRoute(C,T,Int(T,TEXT("until")));
			T.SetStringField(TEXT("state"), TEXT("expired"));
		}
		else if (State == TEXT("waiting")) Waiting.Add(Key);
	}
	const auto Score = [&C](const FRow& T){ return FMath::Min<int64>(100, Int(T, TEXT("priority")) + (C.Now - Int(T, TEXT("enqueued"))) / 1000); };
	Waiting.Sort([&Tickets, &Score](const FString& X, const FString& Y)
	{
		const FRow& Left = *Obj(Tickets, X);
		const FRow& Right = *Obj(Tickets, Y);
		return Score(Left) == Score(Right) ? Int(Left, TEXT("sequence")) < Int(Right, TEXT("sequence")) : Score(Left) > Score(Right);
	});
	TSet<FString> Blocked;
	TArray<FString> Deferred;
	TArray<FValue> Grants;
	for (const FString& Key : Waiting)
	{
		if (Grants.Num() >= Limit) break;
		FRow& T = Ensure(Tickets, Key);
		const FRow& Costs = Ensure(T, TEXT("costs"));
		bool Held = false;
		for (const auto& Pair : Costs.Values) Held |= Blocked.Contains(Pair.Key);
		if (Held) continue;
		const FRow* Eligibility = Obj(A, TEXT("eligible"));
		if (Eligibility && !Bool(*Eligibility, Key)) { T.SetStringField(TEXT("state"), TEXT("ineligible")); continue; }
		const int64 Until = C.Now + Int(T, TEXT("ttl"));
		if (Until > 9007199254740991LL) return C.Fail(TEXT("overflow"));
		const int64 Fence = Allocation::Reserve(Bank, Key, Str(T, TEXT("holder")), Until, Costs);
		if (!Fence)
		{
			Deferred.Add(Key);
			if (Int(T, TEXT("skips")) >= 3) for (const auto& Pair : Costs.Values) Blocked.Add(Pair.Key);
			continue;
		}
		// Only an actual conflicting grant counts as a bypass. Polling cannot consume the allowance.
		for (const FString& Earlier : Deferred)
		{
			auto& Waiter = Ensure(Tickets, Earlier);
			const auto& Needs = *Obj(Waiter, TEXT("costs"));
			bool Conflict = false;
			for (const auto& Pair : Costs.Values) Conflict |= Needs.HasField(Pair.Key);
			if (!Conflict) continue;
			const int64 Skips = Int(Waiter, TEXT("skips")) + 1;
			Waiter.SetNumberField(TEXT("skips"), Skips);
			if (Skips >= 3) for (const auto& Pair : Needs.Values) Blocked.Add(Pair.Key);
		}
		T.SetStringField(TEXT("state"), TEXT("reserved"));
		T.SetNumberField(TEXT("until"), Until);
		T.SetNumberField(TEXT("fence"), Fence);
		Grants.Add(MakeShared<FJsonValueObject>(Clone(T)));
	}
	C.Output->SetArrayField(TEXT("grants"), Grants);
	return true;
}

static bool Lease(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("ticket"));
	const FString Holder = Str(A, TEXT("holder"), C.Issuer);
	if (C.bResolvedIntent && Holder!=C.Issuer) return C.Fail(TEXT("wrong_holder"));
	const int64 Fence = Int(A, TEXT("fence"));
	FRow& Bank = Table(C, TEXT("bank"));
	if (!Allocation::Live(Bank, Key, Holder, Fence, C.Now)) return C.Fail(TEXT("stale_lease"));
	FRow& T = Ensure(Table(C, TEXT("tickets")), Key);
	const FString Op = Str(A, TEXT("action"));
	if (A.HasField(TEXT("generations")) && (!Obj(A, TEXT("generations")) || !Obj(T, TEXT("generations")) ||
		Json(*Obj(A, TEXT("generations"))) != Json(*Obj(T, TEXT("generations"))))) return C.Fail(TEXT("stale_destination"));
	if (Op == TEXT("renew") && C.Now + Int(T, TEXT("ttl")) > 9007199254740991LL) return C.Fail(TEXT("overflow"));
	if (Op != TEXT("release") && T.HasField(TEXT("route_revision")) &&
		Int(A, TEXT("route_revision")) != Int(T, TEXT("route_revision"))) return C.Fail(TEXT("route_changed"));
	if (Op == TEXT("arrive") && C.Now < Int(T, TEXT("ready_at"))) return C.Fail(TEXT("too_early"));
	if (Op==TEXT("arrive") && T.HasField(TEXT("route_agent")) && C.Caller!=TEXT("simulation")) return C.Fail(TEXT("route_required"));
	if (Op == TEXT("arrive") && Str(T, TEXT("state")) == TEXT("reserved") && Bool(A, TEXT("verified"))) T.SetStringField(TEXT("state"), TEXT("occupied"));
	else if (Op == TEXT("release") && Allocation::Release(Bank, Key, Holder, Fence))
	{
		InterruptRoute(C,T,C.Now);
		T.SetStringField(TEXT("state"), TEXT("released"));
	}
	else if (Op == TEXT("renew") && C.Now + Int(T, TEXT("ttl")) > Int(T, TEXT("until")) && Bool(A, TEXT("verified")))
	{
		T.SetNumberField(TEXT("until"), C.Now + Int(T, TEXT("ttl")));
		Ensure(Ensure(Bank, TEXT("leases")), Key).SetNumberField(TEXT("until"), Int(T, TEXT("until")));
	}
	else return C.Fail(TEXT("invalid_lease_transition"));
	C.Output = Clone(T);
	return true;
}


static bool CastRoles(const FRow& Roles, const TArray<FString>& Names, int32 Index, int32& Budget, TSet<FString>& Busy, FRow& Cast)
{
	if (Index == Names.Num()) return true;
	const FString& Role = Names[Index];
	const FRow* Eligible = Obj(Roles, Role);
	if (!Eligible || Eligible->Values.Num() > 64 || !Id(Role)) return false;
	for (const FString& Member : SortedKeys(*Eligible))
	{
		if (--Budget < 0) return false;
		if (!Id(Member) || !Bool(*Eligible, Member) || Busy.Contains(Member)) continue;
		Busy.Add(Member);
		if (CastRoles(Roles, Names, Index + 1, Budget, Busy, Cast))
		{
			Cast.SetStringField(Role, Member);
			return true;
		}
		Busy.Remove(Member);
	}
	return false;
}

static bool Scene(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const FString Key = Str(A, TEXT("scene"));
	const FRow* Roles = Obj(A, TEXT("roles"));
	FRow& Scenes = Table(C, TEXT("scenes"));
	if (!Id(Key) || Scenes.HasField(Key) || !Roles || Roles->Values.Num() > 16 || Int(A, TEXT("deadline")) <= C.Now
		|| !Positive(A, TEXT("quorum"), Roles->Values.Num(), Roles->Values.Num())) return C.Fail(TEXT("invalid_scene"));
	FRow& Committed = Table(C, TEXT("committed"));
	TSet<FString> Busy;
	for (const auto& Pair : Committed.Values) Busy.Add(Pair.Key);
	int32 Budget = 4096;
	FRow Cast;
	if (!CastRoles(*Roles, SortedKeys(*Roles), 0, Budget, Busy, Cast)) return C.Fail(Budget < 0 ? TEXT("cast_budget") : TEXT("no_cast"));
	for (const auto& Pair : Cast.Values) Committed.SetStringField(Str(Cast, Pair.Key), Key);
	FRow& S = Ensure(Scenes, Key);
	S.SetStringField(TEXT("scene"), Key);
	S.SetStringField(TEXT("state"), TEXT("open"));
	S.SetObjectField(TEXT("cast"), Clone(Cast));
	S.SetNumberField(TEXT("generation"), 1);
	S.SetNumberField(TEXT("deadline"), Int(A, TEXT("deadline")));
	S.SetNumberField(TEXT("quorum"), Int(A, TEXT("quorum"), Roles->Values.Num()));
	if (!Steps(C, A, TEXT("reserve"))) return false;
	C.Output = Clone(S);
	return true;
}

static bool Signal(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent && (Str(A,TEXT("member"))!=C.Issuer || A.HasField(TEXT("replacement")) ||
		Bool(A,TEXT("cancel")) || Bool(A,TEXT("timeout")) || Bool(A,TEXT("interrupt")) || Bool(A,TEXT("resume"))))
		return C.Fail(TEXT("not_cast"));
	const FString Key = Str(A, TEXT("scene"));
	FRow& Scenes = Table(C, TEXT("scenes"));
	if (!Obj(Scenes, Key)) return C.Fail(TEXT("unknown_scene"));
	FRow& S = Ensure(Scenes, Key);
	if (Str(S, TEXT("state")) != TEXT("open") || Int(S, TEXT("generation")) != Int(A, TEXT("generation"))) return C.Fail(TEXT("stale_wait"));
	FRow& Cast = Ensure(S, TEXT("cast"));
	FRow& Accepted = Ensure(S, TEXT("accepted"));
	FRow& Interrupted = Ensure(S, TEXT("interrupted"));
	FRow& Lives = Ensure(S, TEXT("role_generations"));
	FRow& Commitments = Table(C, TEXT("committed"));
	if (C.Now >= Int(S, TEXT("deadline")))
	{
		if (!Bool(A, TEXT("timeout"))) return C.Fail(TEXT("stale_wait"));
		S.SetStringField(TEXT("state"), TEXT("timeout"));
	}
	else if (Bool(A, TEXT("cancel"))) S.SetStringField(TEXT("state"), TEXT("cancelled"));
	else
	{
		const FString Role = Str(A, TEXT("role"));
		const FString Member = Str(A, TEXT("member"));
		if (Bool(A, TEXT("timeout")) || !Id(Member) || Str(Cast, Role) != Member) return C.Fail(TEXT("not_cast"));
		const int64 Life = Int(Lives, Role, 1);
		if (Int(A, TEXT("role_generation"), Life) != Life) return C.Fail(TEXT("stale_wait"));
		if (Bool(A, TEXT("interrupt")))
		{
			if (A.HasField(TEXT("replacement")) || Interrupted.HasField(Role)) return C.Fail(TEXT("stale_wait"));
			// Keep the role reserved until substitution, resumption, or timeout. Other
			// parallel arrivals still count, and may satisfy a smaller quorum.
			Accepted.RemoveField(Role);
			Interrupted.SetStringField(Role, Member);
			Lives.SetNumberField(Role, Life + 1);
			S.SetNumberField(TEXT("generation"), Int(S, TEXT("generation")) + 1);
			if (!Steps(C, A, TEXT("interrupt_actions"))) return false;
			C.Output = Clone(S);
			return true;
		}
		else if (A.HasField(TEXT("replacement")))
		{
			const FString Replacement = Str(A, TEXT("replacement"));
			if (!Id(Replacement) || Commitments.HasField(Replacement) || !Bool(A, TEXT("eligible"))) return C.Fail(TEXT("bad_replacement"));
			Commitments.RemoveField(Member);
			Commitments.SetStringField(Replacement, Key);
			Cast.SetStringField(Role, Replacement);
			Accepted.RemoveField(Role);
			Interrupted.RemoveField(Role);
			Lives.SetNumberField(Role, Life + 1);
			S.SetNumberField(TEXT("generation"), Int(S, TEXT("generation")) + 1);
		}
		else
		{
			if (Interrupted.HasField(Role))
			{
				if (!Bool(A, TEXT("resume")) || !Bool(A, TEXT("eligible"))) return C.Fail(TEXT("interrupted"));
				Interrupted.RemoveField(Role);
			}
			if (Accepted.HasField(Role)) return C.Fail(TEXT("already_signalled"));
			Accepted.SetStringField(Role, Member);
			if (Accepted.Values.Num() >= Int(S, TEXT("quorum"))) S.SetStringField(TEXT("state"), TEXT("answered"));
		}
	}
	if (Str(S, TEXT("state")) != TEXT("open"))
	{
		for (const auto& Pair : Cast.Values) Commitments.RemoveField(Str(Cast, Pair.Key));
		if (!Steps(C, A, TEXT("actions"))) return false;
		C.Emit(TEXT("scene_resolved"), S);
	}
	if (C.bResolvedIntent)
	{
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("scene"),Key);
		C.Output->SetStringField(TEXT("state"),Str(S,TEXT("state")));
		C.Output->SetNumberField(TEXT("generation"),Int(S,TEXT("generation")));
		return true;
	}
	C.Output = Clone(S);
	return true;
}

static bool Settle(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const FString Key = Str(A, TEXT("interval"));
	if (!Id(Key)) return C.Fail(TEXT("invalid_interval"));
	FRow& Stream = Ensure(Table(C, TEXT("intervals")), Key);
	if (A.HasField(TEXT("timeline")) || Stream.HasField(TEXT("timeline"))) return Replay(C, A, Stream);
	const int64 From = Int(A, TEXT("from"), -1);
	const int64 To = Int(A, TEXT("to"), -1);
	const int64 Denominator = Positive(A, TEXT("denominator"), 1, 1000000);
	const int64 Rate = Positive(A, TEXT("rate"), 1, 1000000);
	const int64 Gross = Int(A, TEXT("gross"));
	const int64 Due = Int(A, TEXT("due"));
	if (!Id(Key) || From < 0 || To <= From || To > C.Now || To - From > MAX_int32 || !Denominator || !Rate
		|| Gross < 0 || Due < 0 || Gross > MAX_int32 || Due > MAX_int32) return C.Fail(TEXT("invalid_interval"));
	if (!OptionalIntegers(A, {TEXT("gross"), TEXT("due"), TEXT("overdue")}, 0, MAX_int32)) return C.Fail(TEXT("invalid_interval"));
	if (Int(Stream, TEXT("cursor"), 0) != From) return C.Fail(TEXT("cursor_changed"));
	if (Int(Stream, TEXT("carry")) && Int(Stream, TEXT("denominator")) != Denominator) return C.Fail(TEXT("carry_conversion_required"));
	const int64 Work = Int(Stream, TEXT("carry")) + (To - From) * Rate;
	const int64 Units = Int(Stream, TEXT("units")) + Work / Denominator;
	const int64 TotalDue = Int(Stream, TEXT("debt"), Int(A, TEXT("overdue"))) + Due;
	const int64 Paid = FMath::Min(Gross, TotalDue);
	const int64 Income = Int(Stream, TEXT("income")) + Gross - Paid;
	if (Units > 9007199254740991LL || TotalDue < 0 || TotalDue > 9007199254740991LL || Income > 9007199254740991LL) return C.Fail(TEXT("overflow"));
	Stream.SetNumberField(TEXT("cursor"), To);
	Stream.SetNumberField(TEXT("units"), Units);
	Stream.SetNumberField(TEXT("denominator"), Denominator);
	Stream.SetNumberField(TEXT("carry"), Work % Denominator);
	Stream.SetNumberField(TEXT("paid"), Paid);
	Stream.SetNumberField(TEXT("debt"), TotalDue - Paid);
	Stream.SetNumberField(TEXT("income"), Income);
	Stream.SetStringField(TEXT("interval"), Key);
	if (!Steps(C, A, TEXT("actions"))) return false;
	C.Emit(TEXT("interval_settled"), Stream);
	C.Output = Clone(Stream);
	return true;
}

static bool Production(FContext& C, const FRow& A)
{
	const FString ResourceId = Str(A, TEXT("resource"));
	const int64 Generation = Positive(A, TEXT("generation"));
	const FString Op = Str(A, TEXT("action"));
	FRow& Balances = Table(C, TEXT("production"));
	if (!Id(ResourceId) || !Generation) return C.Fail(TEXT("invalid_resource"));
	if (Op == TEXT("open"))
	{
		const FRow* Old = Obj(Balances, ResourceId);
		if (C.bResolvedIntent || !OptionalIds(A,{TEXT("owner")}) ||
			(Old && Old->HasField(TEXT("owner")) && Str(*Old,TEXT("owner"))!=C.Issuer)) return C.Fail(TEXT("wrong_owner"));
		if ((Old && (!Bool(*Old, TEXT("retired")) || Generation <= Int(*Old, TEXT("generation")))) || !Id(Str(A, TEXT("unit")))
			|| Int(A, TEXT("balance")) < 0 || Int(A, TEXT("balance")) > MAX_int32) return C.Fail(TEXT("generation_busy"));
		Balances.SetObjectField(ResourceId, MakeShared<FRow>());
		FRow& New = Ensure(Balances, ResourceId);
		New.SetNumberField(TEXT("generation"), Generation);
		New.SetNumberField(TEXT("balance"), Int(A, TEXT("balance")));
		New.SetStringField(TEXT("unit"), Str(A, TEXT("unit")));
		if (A.HasField(TEXT("owner"))) New.SetStringField(TEXT("owner"),Str(A,TEXT("owner")));
	}
	const FRow* Stored = Obj(Balances, ResourceId);
	if (C.bResolvedIntent && (!Stored || Str(*Stored,TEXT("owner"))!=C.Issuer)) return C.Fail(TEXT("not_visible"));
	if (C.bResolvedIntent && Op==TEXT("append")) return C.Fail(TEXT("host_only"));
	if (!Stored || Int(*Stored, TEXT("generation")) != Generation) return C.Fail(TEXT("stale_generation"));
	FRow& Stream = Ensure(Balances, ResourceId);
	FRow& Receipts = Ensure(Stream, TEXT("receipts"));
	const FString Key = Str(A, TEXT("operation"));
	const bool Mutation = Op != TEXT("open") && Op != TEXT("inspect");
	if (Mutation)
	{
		if (Op!=TEXT("append") && Stream.HasField(TEXT("owner")) && Str(Stream,TEXT("owner"))!=C.Issuer) return C.Fail(TEXT("wrong_owner"));
		if (!Id(Key)) return C.Fail(TEXT("missing_operation"));
		if (const FRow* Receipt = Obj(Receipts, Key))
		{
			if (!Str(*Receipt,TEXT("intent")).Equals(Json(A),ESearchCase::CaseSensitive) ||
				Str(*Receipt,TEXT("issuer"),C.Issuer)!=C.Issuer) return C.Fail(TEXT("operation_conflict"));
			C.Output = Clone(*Receipt);
			C.Output->RemoveField(TEXT("intent"));
			C.Output->RemoveField(TEXT("issuer"));
			return true;
		}
		if (Bool(Stream, TEXT("retired"))) return C.Fail(TEXT("retired"));
		if (A.HasField(TEXT("revision")) && Int(A,TEXT("revision"),-1)!=Int(Stream,TEXT("revision"),1)) return C.Fail(TEXT("stale_production"));
	}
	int64 Applied = Int(Stream, TEXT("applied"));
	int64 Admitted = Int(Stream, TEXT("admitted"));
	int64 Balance = Int(Stream, TEXT("balance"));
	int64 Pending = Int(Stream, TEXT("pending"));
	int64 Delivered = 0;
	FRow& Journal = Ensure(Stream, TEXT("journal"));
	auto& Holds = Ensure(Stream,TEXT("holds"));
	int64 Held = 0;
	for (const auto& Hold : SortedKeys(Holds))
	{
		const auto& Claim = *Obj(Holds,Hold);
		if (C.Now>=Int(Claim,TEXT("until"))) { if (Mutation) Holds.RemoveField(Hold); }
		else Held+=Int(Claim,TEXT("amount"));
	}
	if (Op == TEXT("append"))
	{
		const int64 Delta = Positive(A, TEXT("amount"));
		if (!Delta || Bool(Stream, TEXT("closed")) || Balance + Pending + Delta > MAX_int32 || Admitted - Applied >= 256)
			return C.Fail(TEXT("production_blocked"));
		Journal.SetNumberField(LexToString(++Admitted), Delta);
		Pending += Delta;
	}
	else if (Op==TEXT("hold"))
	{
		const auto Amount = Positive(A,TEXT("amount")), Ttl = Positive(A,TEXT("ttl"));
		if (!Amount || !Ttl || !Id(Str(A,TEXT("recipient"))) || Amount>Balance-Held || Bool(Stream,TEXT("closed")) ||
			C.Now>9007199254740991LL-Ttl || Holds.Values.Num()>=128) return C.Fail(TEXT("hold_unavailable"));
		auto& Claim = Ensure(Holds,Key);
		Claim.SetNumberField(TEXT("until"),C.Now+Ttl);
		Claim.SetNumberField(TEXT("amount"),Amount);
		Claim.SetStringField(TEXT("recipient"),Str(A,TEXT("recipient")));
		Held+=Amount;
	}
	else if (Op==TEXT("release"))
	{
		const auto Hold = Str(A,TEXT("hold"));
		const auto* Claim = Obj(Holds,Hold);
		if (!Claim) return C.Fail(TEXT("stale_hold"));
		Held-=Int(*Claim,TEXT("amount"));
		Holds.RemoveField(Hold);
	}
	else if (Op == TEXT("flush") || Op == TEXT("withdraw") || Op == TEXT("close") || Op == TEXT("pickup"))
	{
		const bool Pickup = Op == TEXT("pickup");
		if (Bool(Stream, TEXT("closed")) != Pickup) return C.Fail(TEXT("wrong_custody"));
		const int64 Through = Op == TEXT("close") || Pickup ? Admitted : Int(A, TEXT("through"), -1);
		if (Through < Applied || Through > Admitted || Int(A, TEXT("applied"), -1) != Applied) return C.Fail(TEXT("stale_prefix"));
		while (Applied < Through)
		{
			const FString Sequence = LexToString(++Applied);
			const int64 Delta = Positive(Journal, Sequence);
			if (!Delta) return C.Fail(TEXT("missing_delta"));
			Balance += Delta;
			Pending -= Delta;
			Journal.RemoveField(Sequence);
		}
		if (Op==TEXT("close") && Held) return C.Fail(TEXT("outstanding_hold"));
		if (Op == TEXT("close")) Stream.SetBoolField(TEXT("closed"), true);
		if (Op == TEXT("withdraw") || Pickup)
		{
			Delivered = Pickup ? Balance : Positive(A, TEXT("amount"));
			const FString Recipient = Str(A, TEXT("recipient"));
			if (A.HasField(TEXT("hold")))
			{
				const auto Hold = Str(A,TEXT("hold"));
				const auto* Claim = Obj(Holds,Hold);
				if (!Claim || Str(*Claim,TEXT("recipient"))!=Recipient || Delivered!=Int(*Claim,TEXT("amount"))) return C.Fail(TEXT("stale_hold"));
				Held-=Delivered;
				Holds.RemoveField(Hold);
			}
			if (!Id(Recipient) || (!Pickup && !Delivered) || Delivered > Balance-Held || !Bool(A, TEXT("space"))) return C.Fail(TEXT("transfer_blocked"));
			FRow& Credits = Ensure(Table(C, TEXT("credits")), Recipient);
			const FString Unit = Str(Stream, TEXT("unit"));
			const int64 Total = Int(Credits, Unit) + Delivered;
			if (Total > 9007199254740991LL) return C.Fail(TEXT("overflow"));
			Credits.SetNumberField(Unit, Total);
			Balance -= Delivered;
			if (Pickup) Stream.SetBoolField(TEXT("retired"), true);
		}
	}
	else if (Mutation) return C.Fail(TEXT("unknown_operation"));
	Stream.SetNumberField(TEXT("applied"), Applied);
	Stream.SetNumberField(TEXT("admitted"), Admitted);
	Stream.SetNumberField(TEXT("balance"), Balance);
	Stream.SetNumberField(TEXT("pending"), Pending);
	Stream.SetNumberField(TEXT("revision"),Int(Stream,TEXT("revision"),1)+int64(Mutation));
	C.Output->SetNumberField(TEXT("revision"),Int(Stream,TEXT("revision")));
	C.Output->SetNumberField(TEXT("held"),Held);
	C.Output->SetNumberField(TEXT("available"),Balance-Held);
	C.Output->SetNumberField(TEXT("display"),Balance+Pending);
	C.Output->SetNumberField(TEXT("applied"), Applied);
	C.Output->SetNumberField(TEXT("admitted"), Admitted);
	C.Output->SetNumberField(TEXT("balance"), Balance);
	C.Output->SetNumberField(TEXT("pending"), Pending);
	C.Output->SetNumberField(TEXT("delivered"), Delivered);
	C.Output->SetBoolField(TEXT("closed"), Bool(Stream, TEXT("closed")));
	C.Output->SetBoolField(TEXT("retired"), Bool(Stream, TEXT("retired")));
	if (Op == TEXT("inspect"))
	{
		const FRow* Credits = Obj(Table(C, TEXT("credits")), C.Issuer);
		C.Output->SetNumberField(TEXT("credited"), Credits ? Int(*Credits, Str(Stream, TEXT("unit"))) : 0);
	}
	if (Mutation)
	{
		auto Receipt = Clone(*C.Output);
		Receipt->SetStringField(TEXT("intent"), Json(A));
		Receipt->SetStringField(TEXT("issuer"),C.Issuer);
		Receipts.SetObjectField(Key, Receipt);
		C.Emit(TEXT("production_changed"), *C.Output);
	}
	return true;
}

static bool Capacity(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("resource"));
	const auto* Bucket = Allocation::BucketOf(Table(C, TEXT("bank")), Key);
	if (!Bucket) return C.Fail(TEXT("unknown_handle"));
	int64 Reserved = 0, Occupied = 0, Expired = 0, Waiting = 0;
	for (const auto& Pair : Table(C, TEXT("tickets")).Values)
	{
		const auto& T = *AsRow(Pair.Value);
		const int64 Units = Int(*Obj(T, TEXT("costs")), Key);
		if (!Units) continue;
		const FString State = Str(T, TEXT("state"));
		if (State == TEXT("waiting") && Int(T, TEXT("until")) > C.Now) Waiting += Units;
		if (State != TEXT("occupied") && State != TEXT("reserved")) continue;
		if (Int(T, TEXT("until")) <= C.Now) Expired += Units;
		else if (State == TEXT("occupied")) Occupied += Units;
		else Reserved += Units;
	}
	C.Output = Clone(*Bucket);
	C.Output->SetNumberField(TEXT("waiting"), Waiting);
	C.Output->SetNumberField(TEXT("reserved"), Reserved);
	C.Output->SetNumberField(TEXT("occupied"), Occupied);
	C.Output->SetNumberField(TEXT("expired"), Expired);
	C.Output->SetNumberField(TEXT("value"), Int(*Bucket, TEXT("capacity")) - Int(*Bucket, TEXT("used")));
	return true;
}

static bool Read(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent && A.HasField(TEXT("interval")))
	{
		const auto* Summary = Obj(Table(C,TEXT("intervals")),Str(A,TEXT("interval")));
		if (!Summary || Str(*Summary,TEXT("owner"))!=C.Issuer || !Bool(*Summary,TEXT("closed"))) return C.Fail(TEXT("not_visible"));
		for (const auto* Field : {TEXT("interval"),TEXT("version"),TEXT("cursor"),TEXT("closed"),TEXT("gross"),
			TEXT("income"),TEXT("fees"),TEXT("paid"),TEXT("debt"),TEXT("units"),TEXT("sales"),TEXT("days")})
			if (Summary->HasField(Field)) C.Output->SetField(Field,Summary->TryGetField(Field));
		return true;
	}
	if (C.bResolvedIntent) return A.HasField(TEXT("agent")) ? ViewWork(C,A) : C.Fail(TEXT("not_visible"));
	const FRow* Row = nullptr;
	if (A.HasField(TEXT("ticket"))) Row = Obj(Table(C, TEXT("tickets")), Str(A, TEXT("ticket")));
	else if (A.HasField(TEXT("scene"))) Row = Obj(Table(C, TEXT("scenes")), Str(A, TEXT("scene")));
	else if (A.HasField(TEXT("agent"))) Row = Obj(Table(C, TEXT("agents")), Str(A, TEXT("agent")));
	else if (A.HasField(TEXT("job"))) Row = Obj(Table(C, TEXT("jobs")), Str(A, TEXT("job")));
	else if (A.HasField(TEXT("interval"))) Row = Obj(Table(C, TEXT("intervals")), Str(A, TEXT("interval")));
	else if (A.HasField(TEXT("resource"))) Row = Allocation::BucketOf(Table(C, TEXT("bank")), Str(A, TEXT("resource")));
	if (!Row) return C.Fail(TEXT("unknown_handle"));
	C.Output = Clone(*Row);
	C.Output->RemoveField(TEXT("seed"));
	C.Output->RemoveField(TEXT("timeline"));
	return true;
}
}
void RegisterESGSimulation()
{
	ESG::Simulation::RegisterWork();
	ESG::Simulation::RegisterRoutes();
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_read"), &ESG::Simulation::Read);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_register"), &ESG::Simulation::RegisterAgent);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_assign_duty"), &ESG::Simulation::Duty);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_schedule"), &ESG::Simulation::Schedule);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_dispatch"), &ESG::Simulation::Dispatch);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_next_duty"), &ESG::Simulation::NextDuty);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_resource"), &ESG::Simulation::Resource);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_capacity"), &ESG::Simulation::Capacity);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_ticket"), &ESG::Simulation::Ticket);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_advance"), &ESG::Simulation::Advance);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_lease"), &ESG::Simulation::Lease);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_scene"), &ESG::Simulation::Scene);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_signal"), &ESG::Simulation::Signal);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_interval"), &ESG::Simulation::Settle);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_production"), &ESG::Simulation::Production);
}
