// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationAgents.h"
#include "ESGSimulationDefinitions.h"
#include "ESGSimulationNeeds.h"
#include "ESGSimulationPlaces.h"
#include "ESGSimulationScenes.h"
#include "ESGSimulationUpkeep.h"

namespace ESG::Simulation
{
static constexpr int32 MaxUnits = 64, MaxAskedOffers = 32;

void Withdraw(FContext& C, const FString& Member)
{
	LeaveScenes(C, Member);
	ReleaseHolder(C, Member);
	LeaveGroups(C, Member);
}

void Retire(FContext& C, const FString& Agent)
{
	const auto Worker = Hold(*C.Root, TEXT("agents"), Agent);
	if (!Worker) return;
	// Give back everything before the record ends, so nothing waits for somebody who has gone.
	for (const TCHAR* Field : {TEXT("job"), TEXT("paused")})
		if (const FString Job = Str(*Worker, Field); !Job.IsEmpty()) ReturnJob(C, Job);
	if (Worker->HasField(TEXT("route"))) StopRoute(C, Agent, C.Now, TEXT("waiting"));
	Withdraw(C, Agent);
	LeavePost(C, Agent);
	Unschedule(C, Agent);
	if (Rows(*C.Root, TEXT("audience"))) Table(C, TEXT("audience")).RemoveField(Agent);
	// A place that is given back can have steps of its own. They may have sent this agent away already.
	if (!Find(*C.Root, TEXT("agents"), Agent)) return;
	FRow& Gone = Edit(C, TEXT("agents"), Agent);
	Gone.SetBoolField(TEXT("retired"), true);
	Gone.SetNumberField(TEXT("token"), Int(Gone, TEXT("token")) + 1);
	Close(C, TEXT("agents"), Agent, {TEXT("seed"), TEXT("needs"), TEXT("decision"), TEXT("order"), TEXT("route"), TEXT("paused"), TEXT("job"), TEXT("stalled")});
}

static bool Census(FContext& C, const FRow& A)
{
	const FString Role = Str(A, TEXT("role")), After = Str(A, TEXT("after"));
	const int64 Target = Int(A, TEXT("target"), -1);
	const FRow* Candidates = Obj(A, TEXT("pool"));
	if (C.bResolvedIntent || !Id(Role) || Target < 0 || Target > 512 || !OptionalIds(A, {TEXT("after")}) ||
		(A.HasField(TEXT("pool")) && (!Candidates || Candidates->Values.Num() > 512))) return C.Fail(TEXT("invalid_target"));
	// Look at the queue once, not once for every person.
	const auto Holders = TicketHolders(*C.Root);
	int32 Count = 0, Pinned = 0, Removed = 0, Added = 0;
	TArray<FString> Free, Busy, Going;
	if (const FRow* Agents = Rows(*C.Root, TEXT("agents")))
		for (const FString& Key : SortedKeys(*Agents))
		{
			const FRow* W = Obj(*Agents, Key);
			if (!W || Str(*W, TEXT("role")) != Role || Bool(*W, TEXT("retired"))) continue;
			if (Bool(*W, TEXT("leaving"))) { Going.Add(Key); continue; }
			++Count;
			const ERelease Release = ReleaseOf(*C.Root, *W, Holders, C.Now);
			if (Release == ERelease::Never) ++Pinned;
			else (Release == ERelease::Now ? Free : Busy).Add(Key);
		}
	bool bDeferred = false, bMore = false;
	FString Next;
	while (Count > Target && !Free.IsEmpty())
	{
		const FString Key = Free.Pop(EAllowShrinking::No);
		FString Refusal;
		if (!C.Attempt([&] { Retire(C, Key); return C.Error.IsEmpty(); }, Refusal))
		{
			// The plan is full. The next call goes on.
			if (IsNotNow(Refusal, false) && Removed) { bMore = true; break; }
			return C.Fail(Refusal);
		}
		++Removed;
		--Count;
	}
	// Whoever is in the middle of something finishes it and leaves with the next decision.
	while (Count > Target && !Busy.IsEmpty() && !bMore)
	{
		Going.Add(Busy.Pop(EAllowShrinking::No));
		Edit(C, TEXT("agents"), Going.Last()).SetBoolField(TEXT("leaving"), true);
		--Count;
	}
	// Those who were about to leave are here already. They stay before anybody new comes.
	while (Count < Target && !Going.IsEmpty())
	{
		Edit(C, TEXT("agents"), Going[0]).RemoveField(TEXT("leaving"));
		Going.RemoveAt(0);
		++Count;
	}
	// Nobody decides for somebody whose schedule has ended meanwhile.
	for (int32 I = Going.Num() - 1; I >= 0 && !bMore; --I)
	{
		const FString Key = Going[I];
		if (ReleaseOf(*C.Root, *Find(*C.Root, TEXT("agents"), Key), Holders, C.Now) != ERelease::Now) continue;
		FString Refusal;
		if (!C.Attempt([&] { Retire(C, Key); return C.Error.IsEmpty(); }, Refusal))
		{
			if (!IsNotNow(Refusal, false)) return C.Fail(Refusal);
			bMore = true;
			break;
		}
		Going.RemoveAt(I);
		++Removed;
	}
	auto Rejected = MakeShared<FRow>();
	if (Candidates && Count < Target)
	{
		// A crowd that cannot keep up gets no newcomers. The people who are here come first.
		bDeferred = Overloaded(C);
		auto Reject = [&](const FString& Key, const TCHAR* Reason) { if (Rejected->Values.Num() < 64) Rejected->SetStringField(Key, Reason); };
		TArray<FString> Order = SortedKeys(*Candidates);
		Order.StableSort([&](const FString& L, const FString& R)
		{
			const FRow *Left = Obj(*Candidates, L), *Right = Obj(*Candidates, R);
			return (Left ? Int(*Left, TEXT("preference")) : 0) > (Right ? Int(*Right, TEXT("preference")) : 0);
		});
		int32 First = 0, Looked = 0;
		if (!After.IsEmpty()) First = Order.IndexOfByKey(After) + 1;
		for (int32 I = First; I < Order.Num(); ++I)
		{
			const FString& Key = Order[I];
			if (Count >= Target || bDeferred) break;
			if (Added >= 64) { bMore = true; break; }
			const FRow* Person = Obj(*Candidates, Key);
			if (!Person || !Id(Key) || !OptionalFields(*Person, EJson::Boolean, {TEXT("eligible")}) || !OptionalIntegers(*Person, {TEXT("preference")}, MIN_int32, MAX_int32) ||
				!OnlyFields(*Person, {TEXT("eligible"), TEXT("when"), TEXT("preference"), TEXT("generation"), TEXT("profile"), TEXT("home"), TEXT("role"), TEXT("skill"), TEXT("hired"), TEXT("seed"),
					TEXT("version"), TEXT("order")})) return C.Fail(TEXT("invalid_agent"));
			FString Refusal, Why;
			const bool bDone = C.Attempt([&]
			{
				const FRow* Existing = Known(*C.Root, TEXT("agents"), Key);
				if (Existing && !Bool(*Existing, TEXT("retired"))) return true;
				const int64 Before = Existing ? Int(*Existing, TEXT("generation")) : 0;
				if (!Bool(*Person, TEXT("eligible"), true)) { Why = TEXT("ineligible"); return true; }
				FRow Names;
				Names.SetStringField(TEXT("agent"), Key);
				const EPass Pass = Test(C, *Person, TEXT("when"), Names, TEXT("pool|") + Key);
				if (!C.Error.IsEmpty()) return false;
				if (Pass != EPass::Yes) { Why = Pass == EPass::No ? TEXT("blocked") : TEXT("unknown"); return true; }
				if (Int(*Person, TEXT("generation"), 1) <= Before) { Why = TEXT("old_generation"); return true; }
				auto Input = Clone(*Person);
				for (const TCHAR* Field : {TEXT("eligible"), TEXT("when"), TEXT("preference")}) Input->RemoveField(Field);
				Input->SetStringField(TEXT("role"), Role);
				Input->SetStringField(TEXT("agent"), Key);
				if (!RegisterAgent(C, *Input)) return false;
				++Count;
				++Added;
				return true;
			}, Refusal);
			if (!bDone)
			{
				if (!IsNotNow(Refusal, false) || !Looked) return C.Fail(Refusal);
				bMore = true;
				break;
			}
			if (!Why.IsEmpty()) Reject(Key, *Why);
			++Looked;
			Next = Key;
		}
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("count"), Count);
	C.Output->SetNumberField(TEXT("pinned"), Pinned);
	C.Output->SetNumberField(TEXT("removed"), Removed);
	C.Output->SetNumberField(TEXT("added"), Added);
	C.Output->SetNumberField(TEXT("shortfall"), FMath::Max<int64>(0, Target - Count));
	C.Output->SetNumberField(TEXT("leaving"), Going.Num());
	C.Output->SetBoolField(TEXT("more"), bMore);
	if (bMore && !Next.IsEmpty()) C.Output->SetStringField(TEXT("next"), Next);
	C.Output->SetBoolField(TEXT("deferred"), bDeferred);
	if (Rejected->Values.Num()) C.Output->SetObjectField(TEXT("rejected"), Rejected);
	return true;
}

/** One change of names for everything that an agent still has to do. */
struct FRemap
{
	const FRow& Mapping;
	/** The duties that exist from now on. Nothing means that every name is good. */
	TSet<FString> Available;

	/** Empty when the duty has no successor. */
	FString To(const FString& Duty) const
	{
		if (Duty.IsEmpty() || IsIdle(Duty) || Duty == TEXT("travelling") || Duty == TEXT("scene")) return Duty;
		const FString Next = Str(Mapping, Duty, Duty);
		return Available.IsEmpty() || Available.Contains(Next) ? Next : FString();
	}
	bool Change(FRow& Row) const
	{
		const FString Duty = Str(Row, TEXT("duty")), Next = To(Duty);
		if (Next != Duty) Row.SetStringField(TEXT("duty"), Next);
		return !Next.IsEmpty() || Duty.IsEmpty();
	}
	bool Change(FRow& Plan, bool bRoutine) const
	{
		if (!Change(Plan)) return false;
		for (const FValue& Shift : Arr(Plan, TEXT("shifts")))
			if (!AsRow(Shift) || (!AsRow(Shift)->HasField(TEXT("use")) && !Change(*Shift->AsObject()))) return false;
		if (!bRoutine) return true;
		for (const FValue& Group : Arr(Plan, TEXT("routine")))
		{
			if (!AsRow(Group)) return false;
			FRow Updated;
			for (const auto& Pair : Group->AsObject()->Values)
			{
				const FString Name = To(FString(*Pair.Key));
				if (Name.IsEmpty() || Updated.HasField(Name)) return false;
				Updated.SetField(Name, Pair.Value);
			}
			Group->AsObject()->Values = MoveTemp(Updated.Values);
		}
		return true;
	}
};

static bool IsEqual(const FValue& L, const FValue& R) { return L && R ? Same(*L, *R) : !L && !R; }

/** Bring the fields of a description to a person. What the host has changed for this person alone stays as it is. */
static void Refresh(FRow& Row, const FRow& Was, const FRow& Now, std::initializer_list<const TCHAR*> Fields)
{
	for (const TCHAR* Field : Fields)
	{
		const FValue Old = Was.TryGetField(Field), New = Now.TryGetField(Field);
		if (IsEqual(Old, New) || !IsEqual(Row.TryGetField(Field), Old)) continue;
		if (New) Row.SetField(Field, New);
		else Row.RemoveField(Field);
	}
}

/** Give one agent the newest version of its profile, and its schedule the newest shifts and routine. */
bool AdoptDefinitions(FContext& C, const FString& Agent)
{
	const auto Worker = Hold(*C.Root, TEXT("agents"), Agent);
	const FString Profile = Str(*Worker, TEXT("profile"));
	int64 Newest = 0, Had = Int(*Worker, TEXT("version"), 1);
	const FRow* Spec = Defined(*C.Root, TEXT("profile"), Profile, Newest);
	const FRow* Past = Spec && Had < Newest ? Defined(*C.Root, TEXT("profile"), Profile, Had) : nullptr;
	const auto Was = Past ? Clone(*Past) : MakeShared<FRow>(), Fresh = Spec ? Clone(*Spec) : MakeShared<FRow>();
	const auto Names = Clone(RenamesOf(*C.Root, Profile, Newest));
	const FRemap Remap{*Names};
	auto Pin = [&](const TCHAR* Kind, const FString& Name) { int64 Version = 0; return Defined(*C.Root, Kind, Name, Version) ? Version : int64(0); };
	FRow& Next = Edit(C, TEXT("agents"), Agent);
	if (Spec)
	{
		Next.SetNumberField(TEXT("version"), Newest);
		if (Had < Newest) Refresh(Next, *Was, *Fresh, {TEXT("role"), TEXT("skill"), TEXT("wage"), TEXT("home"), TEXT("hired"), TEXT("order")});
	}
	if (!Remap.Change(Next)) return C.Fail(TEXT("missing_step"));
	// Work that has begun goes on under its new name.
	for (const TCHAR* Field : {TEXT("job"), TEXT("paused")})
		if (const FString Job = Str(*Worker, Field); Names->Values.Num() && Find(*C.Root, TEXT("jobs"), Job) && !Remap.Change(Edit(C, TEXT("jobs"), Job))) return C.Fail(TEXT("missing_step"));
	const auto Plan = Hold(*C.Root, TEXT("wakes"), Agent);
	if (Plan)
	{
		// The next step keeps its identity, wherever the new version has put it.
		FRoutine Before, After;
		const int32 Step = int32(Int(*Worker, TEXT("step")));
		RoutineOf(*C.Root, *Plan, Before);
		const FString Label = Before.Ids->IsValidIndex(Step) ? TextOf((*Before.Ids)[Step]) : FString();
		const FRow *Old = Obj(*Was, TEXT("schedule")), *New = Obj(*Fresh, TEXT("schedule"));
		const bool bHours = Past && Bool(*Plan, TEXT("from_profile")) && !IsEqual(Was->TryGetField(TEXT("schedule")), Fresh->TryGetField(TEXT("schedule")));
		if (bHours && !New) Unschedule(C, Agent);
		else if (bHours)
		{
			// The hours of the profile have changed. Whatever the agent does now ends when it would have ended.
			TGuardValue<FString> Origin(C.Issuer, Str(*Plan, TEXT("owner"), C.Issuer));
			const auto Hours = PlanOf(C, *New);
			if (!Hours || !Install(C, Agent, Hours.ToSharedRef())) return false;
			Edit(C, TEXT("wakes"), Agent).SetBoolField(TEXT("from_profile"), true);
		}
		else
		{
			FRow& Wake = Edit(C, TEXT("wakes"), Agent);
			if (Names->Values.Num() && !Remap.Change(Wake, true)) return C.Fail(TEXT("missing_step"));
			if (Wake.HasTypedField<EJson::String>(TEXT("routine"))) Wake.SetNumberField(TEXT("routine_version"), Pin(TEXT("routine"), Str(Wake, TEXT("routine"))));
			auto Shifts = Arr(Wake, TEXT("shifts"));
			for (FValue& Entry : Shifts)
				if (const FRow* Shift = AsRow(Entry); Shift && Shift->HasField(TEXT("use")))
				{
					auto Link = Clone(*Shift);
					Link->SetNumberField(TEXT("version"), Pin(TEXT("shift"), Str(*Shift, TEXT("use"))));
					Entry = MakeShared<FJsonValueObject>(Link);
				}
			if (Shifts.Num()) Edit(C, TEXT("wakes"), Agent).SetArrayField(TEXT("shifts"), Shifts);
		}
		if (const FRow* Wake = Find(*C.Root, TEXT("wakes"), Agent); Wake && RoutineOf(*C.Root, *Wake, After))
		{
			int32 Place = Label.IsEmpty() ? INDEX_NONE : After.Ids->IndexOfByPredicate([&](const FValue& V) { return TextOf(V) == Label; });
			if (Place == INDEX_NONE) Place = After.Steps->IsValidIndex(Step) && Label.IsEmpty() ? Step : 0;
			Edit(C, TEXT("agents"), Agent).SetNumberField(TEXT("step"), Place);
		}
	}
	FRow& Last = Edit(C, TEXT("agents"), Agent);
	Last.SetNumberField(TEXT("token"), Int(Last, TEXT("token")) + 1);
	if (Spec && Had < Newest) RenewNeeds(C, Agent, Obj(*Was, TEXT("needs")), Obj(*Fresh, TEXT("needs")));
	Retune(C, Agent, C.Now);
	return C.Error.IsEmpty();
}

/** A newer description exists for this agent or for something in its schedule. */
bool IsOutdated(const FRow& Root, const FString& Agent, const FRow& Worker)
{
	int64 Newest = 0;
	if (Defined(Root, TEXT("profile"), Str(Worker, TEXT("profile")), Newest) && Newest > Int(Worker, TEXT("version"), 1)) return true;
	const FRow* Plan = ScheduleOf(Root, Agent);
	if (!Plan) return false;
	Newest = 0;
	if (Plan->HasTypedField<EJson::String>(TEXT("routine")) && Defined(Root, TEXT("routine"), Str(*Plan, TEXT("routine")), Newest) && Newest > Int(*Plan, TEXT("routine_version"))) return true;
	for (const FValue& Entry : Arr(*Plan, TEXT("shifts")))
	{
		const FRow* Shift = AsRow(Entry);
		Newest = 0;
		if (Shift && Shift->HasField(TEXT("use")) && Defined(Root, TEXT("shift"), Str(*Shift, TEXT("use")), Newest) && Newest > Int(*Shift, TEXT("version"))) return true;
	}
	return false;
}

static bool Upgrade(FContext& C, const FRow& A)
{
	const FRow* Mapping = Obj(A, TEXT("rename"));
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	FString Agent;
	if (Bool(A, TEXT("jobs")))
	{
		// Rename the duty of open work. Nobody has to hold it.
		if (!Mapping || A.HasField(TEXT("agent"))) return C.Fail(TEXT("invalid_upgrade"));
		int64 Changed = 0;
		if (const FRow* Jobs = Rows(*C.Root, TEXT("jobs")))
			for (const FString& Key : SortedKeys(*Jobs))
			{
				const FRow* Job = Find(*C.Root, TEXT("jobs"), Key);
				const FString Duty = Job ? Str(*Job, TEXT("duty")) : FString(), To = Str(*Mapping, Duty, Duty);
				if (To == Duty) continue;
				if (!Id(To)) return C.Fail(TEXT("invalid_upgrade"));
				FRow& Row = Edit(C, TEXT("jobs"), Key);
				Row.SetStringField(TEXT("duty"), To);
				Row.SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")) + 1);
				++Changed;
			}
		C.Output->SetNumberField(TEXT("changed"), Changed);
		return true;
	}
	Agent = Str(A, TEXT("agent"));
	const auto Before = Hold(*C.Root, TEXT("agents"), Agent);
	if (!Before || Bool(*Before, TEXT("retired"))) return C.Fail(TEXT("invalid_upgrade"));
	if (!IsCurrent(*Before, A)) return C.Fail(TEXT("stale_profile"));
	if (!Mapping)
	{
		// The definitions of this world say what changed.
		if (A.HasField(TEXT("available")) || !IsOutdated(*C.Root, Agent, *Before)) return C.Fail(TEXT("invalid_upgrade"));
		if (!AdoptDefinitions(C, Agent)) return false;
		C.Output = WorkerView(*Find(*C.Root, TEXT("agents"), Agent));
		return true;
	}
	const int64 Version = Positive(A, TEXT("to_version")), Current = Int(*Before, TEXT("version"), 1);
	if (!IdList(A, TEXT("available")) || Arr(A, TEXT("available")).IsEmpty() || Arr(A, TEXT("available")).Num() > 256 || Mapping->Values.Num() > 256) return C.Fail(TEXT("invalid_upgrade"));
	if (Int(A, TEXT("version"), Current) != Current || Version <= Current) return C.Fail(TEXT("stale_profile"));
	FRemap Remap{*Mapping};
	for (const FValue& Value : Arr(A, TEXT("available"))) Remap.Available.Add(TextOf(Value));
	for (const auto& Pair : Mapping->Values)
		if (!Id(FString(*Pair.Key)) || !Remap.Available.Contains(Str(*Mapping, FString(*Pair.Key)))) return C.Fail(TEXT("invalid_upgrade"));
	FRow& W = Edit(C, TEXT("agents"), Agent);
	if (!Remap.Change(W)) return C.Fail(TEXT("missing_step"));
	// Work that has begun goes on under its new name.
	for (const TCHAR* Field : {TEXT("job"), TEXT("paused")})
		if (const FString Job = Str(*Before, Field); !Job.IsEmpty() && Find(*C.Root, TEXT("jobs"), Job) && !Remap.Change(Edit(C, TEXT("jobs"), Job))) return C.Fail(TEXT("missing_step"));
	if (Find(*C.Root, TEXT("wakes"), Agent))
	{
		FRow& Wake = Edit(C, TEXT("wakes"), Agent);
		if (!Remap.Change(Wake, true)) return C.Fail(TEXT("missing_step"));
	}
	FRow& Next = Edit(C, TEXT("agents"), Agent);
	Next.SetNumberField(TEXT("version"), Version);
	Next.SetNumberField(TEXT("token"), Int(Next, TEXT("token")) + 1);
	C.Output = WorkerView(Next);
	return true;
}

FString BadOffer(const FRow& J, int64 Now)
{
	const bool bValid = Id(Str(J, TEXT("duty"))) && Positive(J, TEXT("duration"), 0, LastTick - Now) && OptionalIntegers(J, {TEXT("priority"), TEXT("skill")}, 0, 1000) &&
		OptionalIntegers(J, {TEXT("deadline"), TEXT("within")}, 1) && OptionalIds(J, {TEXT("role"), TEXT("post"), TEXT("path"), TEXT("skill_by"), TEXT("utility"), TEXT("on_blocked")}) &&
		Positive(J, TEXT("version"), 1) && OptionalFields(J, EJson::Boolean, {TEXT("interruptible"), TEXT("auto")}) && OptionalFields(J, EJson::Array, {TEXT("actions"), TEXT("compensate")}) &&
		IdList(J, TEXT("requires")) && Arr(J, TEXT("requires")).Num() <= 32 && Positive(J, TEXT("units"), 1, MaxUnits) && OptionalIntegers(J, {TEXT("cost")}, 0, 999999) &&
		!(J.HasField(TEXT("deadline")) && J.HasField(TEXT("within")));
	if (!bValid) return TEXT("invalid_offer");
	const FString Blocked = Str(J, TEXT("on_blocked"), TEXT("cancel"));
	return Blocked == TEXT("cancel") || Blocked == TEXT("wait") || Blocked == TEXT("ignore") ? TEXT("") : TEXT("invalid_offer");
}

static void AnnounceJob(FContext& C, const FRow& J, const FString& Reason = {})
{
	auto Event = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("job"), TEXT("state"), TEXT("duty"), TEXT("role"), TEXT("agent"), TEXT("generation"), TEXT("revision"), TEXT("priority"), TEXT("parent"), TEXT("start"), TEXT("post")})
		if (const FValue V = J.TryGetField(Field)) Event->SetField(Field, V);
	if (!Reason.IsEmpty()) Event->SetStringField(TEXT("reason"), Reason);
	Report(C, TEXT("simulation_job_resolved"), Event, FString::Printf(TEXT("%s|%lld|%lld"), *Str(J, TEXT("job")), Int(J, TEXT("offered_at")), Int(J, TEXT("revision"))));
}

static bool Offer(FContext& C, const FRow& Input)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	const auto Whole = Completed(C, TEXT("job"), Input);
	if (!Whole) return false;
	const FRow& A = *Whole;
	const FString Key = Str(A, TEXT("job"));
	const int64 Units = Positive(A, TEXT("units"), 1, MaxUnits);
	if (!Id(Key) || Known(*C.Root, TEXT("jobs"), Key) || !BadOffer(A, C.Now).IsEmpty() || Int(A, TEXT("deadline"), LastTick) <= C.Now ||
		Int(A, TEXT("within")) > LastTick - C.Now || (Units > 1 && Key.Len() > 56)) return C.Fail(TEXT("invalid_offer"));
	if (const FString Why = BadAuthored(C, A, TEXT("offer")); !Why.IsEmpty()) return C.Fail(Why);
	for (const FValue& Needs : Arr(A, TEXT("requires")))
	{
		const FRow* Other = Known(*C.Root, TEXT("jobs"), TextOf(Needs));
		if (!Other) return C.Fail(TEXT("unknown_dependency"));
		const FString State = Str(*Other, TEXT("state"));
		if ((State == TEXT("cancelled") || State == TEXT("expired")) && Str(A, TEXT("on_blocked"), TEXT("cancel")) == TEXT("cancel")) return C.Fail(TEXT("failed_dependency"));
	}
	auto Job = Clone(A);
	for (const TCHAR* Field : {TEXT("do"), TEXT("when"), TEXT("within"), TEXT("agent")}) Job->RemoveField(Field);
	if (A.HasField(TEXT("within"))) Job->SetNumberField(TEXT("deadline"), C.Now + Int(A, TEXT("within")));
	Job->SetStringField(TEXT("issuer"), C.Issuer);
	Job->SetStringField(TEXT("state"), TEXT("offered"));
	Job->SetNumberField(TEXT("revision"), 1);
	Job->SetNumberField(TEXT("remaining"), Int(A, TEXT("duration")));
	Job->SetNumberField(TEXT("version"), Int(A, TEXT("version"), 1));
	Job->SetNumberField(TEXT("offered_at"), C.Now);
	PutRow(C, TEXT("jobs"), Key, Job);
	auto Event = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("job"), TEXT("duty"), TEXT("role"), TEXT("priority"), TEXT("deadline"), TEXT("units")}) if (const FValue V = Job->TryGetField(Field)) Event->SetField(Field, V);
	Report(C, TEXT("simulation_job_offered"), Event, FString::Printf(TEXT("%s|%lld|1"), *Key, C.Now));
	C.Output->SetStringField(TEXT("job"), Key);
	C.Output->SetNumberField(TEXT("revision"), 1);
	return true;
}

/** Why this agent cannot take this job from this tick on, before anybody asks a condition. */
static FString Unfit(FContext& C, Providers::FQuestions& Questions, const FString& Agent, const FRow& W, const FRow& J, int64 Tick)
{
	if (J.HasField(TEXT("role")) && Str(J, TEXT("role")) != Str(W, TEXT("role"))) return TEXT("wrong_role");
	int64 Skill = Int(W, TEXT("skill"));
	if (const FString By = Str(J, TEXT("skill_by")); !By.IsEmpty())
	{
		FRow Question;
		Question.SetStringField(TEXT("agent"), Agent);
		Question.SetStringField(TEXT("job"), Str(J, TEXT("job")));
		Question.SetNumberField(TEXT("skill"), Skill);
		const auto Answer = Questions.Ask(By, TEXT("skill"), Question);
		if (!Answer) return TEXT("unknown");
		Skill = *Answer;
	}
	if (Skill < Int(J, TEXT("skill"))) return TEXT("unqualified");
	const int64 Remaining = Int(J, TEXT("remaining"));
	if (Tick > LastTick - Remaining || Tick + Remaining > Int(J, TEXT("deadline"), MAX_int64)) return TEXT("too_late");
	for (const FValue& Needs : Arr(J, TEXT("requires")))
	{
		const FRow* Other = Known(*C.Root, TEXT("jobs"), TextOf(Needs));
		const bool bDone = Other && Str(*Other, TEXT("state")) == TEXT("completed");
		const bool bFailed = !Other || Str(*Other, TEXT("state")) == TEXT("cancelled") || Str(*Other, TEXT("state")) == TEXT("expired");
		if (!bDone && !(bFailed && Str(J, TEXT("on_blocked")) == TEXT("ignore"))) return TEXT("dependency");
	}
	if (PostTaken(*C.Root, PlaceOf(*C.Root, Str(J, TEXT("duty")), Str(J, TEXT("post")), Agent, Tick), Agent, Tick)) return TEXT("post_taken");
	return {};
}

/** The conditions of the offer, asked for the one who offered it and about the one who does the work. */
static FString Refused(FContext& C, const FRow& J, const FString& Agent)
{
	TGuardValue<FString> Origin(C.Issuer, Str(J, TEXT("issuer"), C.Issuer));
	FRow Names;
	Names.SetStringField(TEXT("agent"), Agent);
	Names.SetStringField(TEXT("job"), Str(J, TEXT("job")));
	// An offer of an earlier release holds its condition under the old name.
	for (const TCHAR* Field : {TEXT("ready_when"), TEXT("when")})
	{
		const EPass Pass = Test(C, J, Field, Names, TEXT("offer|") + Str(J, TEXT("job")) + TEXT("|") + Field);
		if (Pass != EPass::Yes) return Pass == EPass::No ? TEXT("blocked") : TEXT("unknown");
	}
	return {};
}

static bool ScoreOf(Providers::FQuestions& Questions, const FString& Agent, const FRow& J, int64 Cost, int64& Score)
{
	FRow Question;
	Question.SetStringField(TEXT("agent"), Agent);
	Question.SetStringField(TEXT("job"), Str(J, TEXT("job")));
	Question.SetStringField(TEXT("duty"), Str(J, TEXT("duty")));
	if (const FString Path = Str(J, TEXT("path")); Cost < 0 && !Path.IsEmpty())
	{
		const auto Answer = Questions.Ask(Path, TEXT("path"), Question);
		if (!Answer) return false;
		Cost = *Answer;
	}
	Cost = FMath::Clamp<int64>(Cost < 0 ? Int(J, TEXT("cost")) : Cost, 0, 999999);
	Score = Int(J, TEXT("priority")) * 1000000 - Cost;
	if (const FString Utility = Str(J, TEXT("utility")); !Utility.IsEmpty())
	{
		Question.SetNumberField(TEXT("score"), Score);
		const auto Answer = Questions.Ask(Utility, TEXT("utility"), Question);
		if (!Answer) return false;
		Score = *Answer;
	}
	return true;
}

bool PickJob(FDecision& D)
{
	FContext& C = D.C;
	const auto Worker = Hold(*C.Root, TEXT("agents"), D.Agent);
	const FRow* Jobs = Rows(*C.Root, TEXT("jobs"));
	if (!Jobs) return true;
	TArray<TPair<int64,FString>> Fit;
	for (const FString& Key : SortedKeys(*Jobs))
	{
		const FRow* J = Obj(*Jobs, Key);
		if (!J || Str(*J, TEXT("state")) != TEXT("offered") || Int(*J, TEXT("offered_at")) > D.Tick || IsHeld(*J)) continue;
		int64 Score = Int(*J, TEXT("priority")) * 1000000;
		if (const FString Why = Unfit(C, D.Questions, D.Agent, *Worker, *J, D.Tick); !Why.IsEmpty()) { D.Reject(Key, Score, *Why); continue; }
		if (!ScoreOf(D.Questions, D.Agent, *J, -1, Score)) { D.Reject(Key, Score, TEXT("unknown")); continue; }
		Fit.Emplace(Score, Key);
	}
	// Ask conditions only until the best possible offer is found. A board full of offers that still wait for something
	// must not hide the one that anybody could take.
	Fit.Sort([](const auto& L, const auto& R) { return L.Key == R.Key ? L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0 : L.Key > R.Key; });
	for (int32 I = 0, Asked = 0; I < Fit.Num(); ++I)
	{
		const auto J = Hold(*C.Root, TEXT("jobs"), Fit[I].Value);
		if (D.Chosen()) { D.Reject(Fit[I].Value, Fit[I].Key, TEXT("lower_score")); break; }
		if ((J->HasField(TEXT("ready_when")) || J->HasField(TEXT("when"))) && ++Asked > MaxAskedOffers) { D.Reject(Fit[I].Value, Fit[I].Key, TEXT("not_asked")); continue; }
		const FString Why = Refused(C, *J, D.Agent);
		if (!C.Error.IsEmpty()) return false;
		if (!Why.IsEmpty()) { D.Reject(Fit[I].Value, Fit[I].Key, *Why); continue; }
		D.Choose(TEXT("jobs"), Str(*J, TEXT("duty")), Fit[I].Key);
		D.Job = Fit[I].Value;
	}
	return true;
}

/** One opening of an offer with several becomes a job of its own. */
static FString OpenUnit(FContext& C, const FString& Key)
{
	const auto Offered = Hold(*C.Root, TEXT("jobs"), Key);
	const int64 Units = Int(*Offered, TEXT("units"), 1);
	if (!Offered->HasField(TEXT("units")) || (Units == 1 && !Offered->HasField(TEXT("opened")))) return Key;
	const int64 Opened = Int(*Offered, TEXT("opened")) + 1;
	const FString Name = NextName(*C.Root, TEXT("jobs"), Key, Opened);
	auto Part = Clone(*Offered);
	for (const TCHAR* Field : {TEXT("units"), TEXT("opened"), TEXT("done"), TEXT("failed")}) Part->RemoveField(Field);
	Part->SetStringField(TEXT("job"), Name);
	Part->SetStringField(TEXT("parent"), Key);
	Part->SetNumberField(TEXT("revision"), 1);
	PutRow(C, TEXT("jobs"), Name, Part);
	FRow& Left = Edit(C, TEXT("jobs"), Key);
	Left.SetNumberField(TEXT("opened"), Opened);
	Left.SetNumberField(TEXT("units"), Units - 1);
	Left.SetNumberField(TEXT("revision"), Int(Left, TEXT("revision")) + 1);
	if (Units == 1) Left.SetStringField(TEXT("state"), TEXT("taken"));
	return Name;
}

FString BeginJob(FContext& C, const FString& Agent, const FString& Offered, int64 Tick)
{
	const FString Key = OpenUnit(C, Offered);
	FRow& J = Edit(C, TEXT("jobs"), Key);
	const int64 End = Tick + Int(J, TEXT("remaining"));
	J.SetStringField(TEXT("state"), TEXT("running"));
	J.SetStringField(TEXT("agent"), Agent);
	J.SetNumberField(TEXT("start"), Tick);
	J.SetNumberField(TEXT("due"), End);
	J.SetNumberField(TEXT("revision"), Int(J, TEXT("revision")) + 1);
	const FString Duty = Str(J, TEXT("duty")), Post = PlaceOf(*C.Root, Duty, Str(J, TEXT("post")), Agent, Tick);
	J.SetNumberField(TEXT("generation"), Int(*Find(*C.Root, TEXT("agents"), Agent), TEXT("generation")));
	TakePost(C, Agent, Post, End);
	FRow& W = Edit(C, TEXT("agents"), Agent);
	W.SetStringField(TEXT("job"), Key);
	W.SetStringField(TEXT("duty"), Duty);
	W.SetNumberField(TEXT("logical_at"), Tick);
	W.SetNumberField(TEXT("due"), End);
	W.SetNumberField(TEXT("token"), Int(W, TEXT("token")) + 1);
	LeaveActivity(W);
	Retune(C, Agent, Tick);
	Announce(C, *Find(*C.Root, TEXT("agents"), Agent), TEXT("jobs"));
	return Key;
}

/** The worker is free again. The job itself changes in the caller. */
static void LeaveJob(FContext& C, const FString& Agent, int64 Tick)
{
	Edit(C, TEXT("agents"), Agent).RemoveField(TEXT("job"));
	SetFree(C, Agent, TEXT("idle"), Tick, TEXT("jobs"));
}

/** A job ends when its own time is over, whatever else its worker does meanwhile. Earlier releases asked the worker. */
static int64 EndOf(const FRow& Job, const FRow& Worker) { return Int(Job, TEXT("due"), Int(Worker, TEXT("due"))); }

static bool PauseJob(FContext& C, const FString& Agent, const FString& Key, const FRow& A, int64 Tick)
{
	const FRow& W = *Find(*C.Root, TEXT("agents"), Agent);
	const FRow& J = *Find(*C.Root, TEXT("jobs"), Key);
	const int64 End = EndOf(J, W);
	if (W.HasField(TEXT("paused")) || !Bool(J, TEXT("interruptible")) || !Bool(A, TEXT("safe")) || Tick >= End) return C.Fail(TEXT("unsafe_interrupt"));
	FRow& Job = Edit(C, TEXT("jobs"), Key);
	Job.SetNumberField(TEXT("remaining"), End - Tick);
	Job.SetStringField(TEXT("state"), TEXT("paused"));
	Job.SetNumberField(TEXT("revision"), Int(Job, TEXT("revision")) + 1);
	Edit(C, TEXT("agents"), Agent).SetStringField(TEXT("paused"), Key);
	LeaveJob(C, Agent, Tick);
	return true;
}

/** Nothing has to end before this agent begins something new. */
static bool CanBegin(const FRow& Worker, int64 Now) { return IsIdle(Str(Worker, TEXT("duty"), TEXT("idle"))) || Int(Worker, TEXT("due")) <= Now; }

static bool AcceptJob(FContext& C, const FRow& A)
{
	const FRow* Candidates = Obj(A, TEXT("offers"));
	FString Agent;
	if (C.bResolvedIntent || !Candidates || Candidates->Values.IsEmpty() || Candidates->Values.Num() > 128 || !OptionalFields(A, EJson::Boolean, {TEXT("safe")})) return C.Fail(TEXT("invalid_assignment"));
	if (!Handle(C, A, Agent)) return false;
	const auto W = Hold(*C.Root, TEXT("agents"), Agent);
	const FString CurrentKey = Str(*W, TEXT("job"));
	const auto Working = Hold(*C.Root, TEXT("jobs"), CurrentKey);
	const FString Busy = Occupied(*C.Root, Agent, C.Now);
	// Somebody who only waits can begin at once. The end of the waiting is no work that would have to be done first.
	if ((!Busy.IsEmpty() && Busy != TEXT("working")) || (!Working && !CanBegin(*W, C.Now))) return C.Fail(TEXT("agent_committed"));
	int64 Tick = C.Now;
	if (!Working && !StartTick(C, *W, A, 0, Tick)) return false;
	const FOccasion Choice(C, FString::Printf(TEXT("sim|assign|%s|%s|%lld"), *Agent, *RunOf(*W), Int(*W, TEXT("token"))));
	FDecision D(C, A, Agent, Tick);
	int64 Best = MIN_int64;
	FString Selected;
	for (const FString& Key : SortedKeys(*Candidates))
	{
		const FRow* Input = Obj(*Candidates, Key);
		const auto Job = Hold(*C.Root, TEXT("jobs"), Key);
		if (!Input || !Id(Key) || !OptionalIntegers(*Input, {TEXT("cost")}, 0, 999999) || !OptionalIntegers(*Input, {TEXT("revision")}, 1) ||
			!Input->HasTypedField<EJson::Boolean>(TEXT("reachable"))) return C.Fail(TEXT("invalid_assignment"));
		// The world may have moved on since the host collected its candidates. That concerns this offer only.
		if (!Job) { D.Reject(Key, MIN_int64 + 1, TEXT("stale_offer")); continue; }
		int64 Score = Int(*Job, TEXT("priority")) * 1000000 - Int(*Input, TEXT("cost"));
		FString Why;
		if (Int(*Job, TEXT("revision")) != Int(*Input, TEXT("revision"), Int(*Job, TEXT("revision"))) || Str(*Job, TEXT("state")) != TEXT("offered")) Why = TEXT("stale_offer");
		else if (!Bool(*Input, TEXT("reachable"))) Why = TEXT("unreachable");
		else if (Working && Int(*Working, TEXT("priority")) >= Int(*Job, TEXT("priority"))) Why = TEXT("lower_priority");
		else Why = Unfit(C, D.Questions, Agent, *W, *Job, FMath::Max(Tick, Int(*Job, TEXT("offered_at"))));
		if (Why.IsEmpty() && !ScoreOf(D.Questions, Agent, *Job, Input->HasField(TEXT("cost")) ? Int(*Input, TEXT("cost")) : -1, Score)) Why = TEXT("unknown");
		if (Why.IsEmpty()) Why = Refused(C, *Job, Agent);
		if (!C.Error.IsEmpty()) return false;
		if (!Why.IsEmpty()) { D.Reject(Key, Score, *Why); continue; }
		if (Score <= Best) { D.Reject(Key, Score, TEXT("lower_score")); continue; }
		if (!Selected.IsEmpty()) D.Reject(Selected, Best, TEXT("lower_score"));
		Selected = Key;
		Best = Score;
	}
	if (Selected.IsEmpty()) return C.Fail(Str(*D.Why, TEXT("reason")));
	Tick = FMath::Max(Tick, Int(*Find(*C.Root, TEXT("jobs"), Selected), TEXT("offered_at")));
	if (Working && !PauseJob(C, Agent, CurrentKey, A, Tick)) return false;
	const FString Key = BeginJob(C, Agent, Selected, Tick);
	D.Choose(TEXT("jobs"), Str(*Find(*C.Root, TEXT("jobs"), Key), TEXT("duty")), Best);
	D.Why->SetStringField(TEXT("job"), Key);
	Edit(C, TEXT("agents"), Agent).SetObjectField(TEXT("decision"), D.Why);
	C.Output = Clone(*D.Why);
	C.Output->SetNumberField(TEXT("revision"), Int(*Find(*C.Root, TEXT("jobs"), Key), TEXT("revision")));
	C.Output->SetNumberField(TEXT("token"), Int(*Find(*C.Root, TEXT("agents"), Agent), TEXT("token")));
	C.Output->SetNumberField(TEXT("due"), Int(*Find(*C.Root, TEXT("agents"), Agent), TEXT("due")));
	return true;
}

/** End a job for good: outcome, its steps, the offer that it was a part of and everything that waited for it. */
static bool EndJob(FContext& C, const FString& Key, const TCHAR* State, const TArray<FValue>* Instead, int32 Depth = 0)
{
	const auto J = Hold(*C.Root, TEXT("jobs"), Key);
	const bool bDone = FCString::Strcmp(State, TEXT("completed")) == 0;
	FRow& Row = Edit(C, TEXT("jobs"), Key);
	Row.SetStringField(TEXT("state"), State);
	Row.SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")) + 1);
	if (bDone) Row.SetNumberField(TEXT("remaining"), 0);
	FRow Names;
	Names.SetStringField(TEXT("job"), Key);
	const auto& Steps = Instead ? *Instead : Arr(*J, bDone ? TEXT("actions") : TEXT("compensate"));
	const bool bTaken = J->HasField(TEXT("agent"));
	if (bTaken) Names.SetField(TEXT("agent"), J->TryGetField(TEXT("agent")));
	{
		// If nobody ever took the offer, there is no worker to compensate.
		const FOccasion End(C, FString::Printf(TEXT("sim|job|%s|%lld|%s"), *Key, Int(*J, TEXT("offered_at")), State));
		if (!Authored(C, bTaken ? Steps : Without(Steps, TEXT("agent")), Str(*J, TEXT("issuer")), Names)) return false;
	}
	const FRow* After = Find(*C.Root, TEXT("jobs"), Key);
	if (!After) return C.Error.IsEmpty();
	AnnounceJob(C, *After);
	const FString Parent = Str(*J, TEXT("parent"));
	Close(C, TEXT("jobs"), Key, {TEXT("actions"), TEXT("compensate"), TEXT("ready_when"), TEXT("when"), TEXT("requires"), TEXT("due"), TEXT("stalled")});
	if (const FRow* Offered = Parent.IsEmpty() ? nullptr : Find(*C.Root, TEXT("jobs"), Parent))
	{
		FRow& Whole = Edit(C, TEXT("jobs"), Parent);
		const TCHAR* Part = bDone ? TEXT("done") : TEXT("failed");
		Whole.SetNumberField(Part, Int(Whole, Part) + 1);
		if (FCString::Strcmp(State, TEXT("expired")) == 0) Whole.SetBoolField(TEXT("late"), true);
		const bool bLast = Int(Whole, TEXT("units")) == 0 && Int(Whole, TEXT("done")) + Int(Whole, TEXT("failed")) == Int(Whole, TEXT("opened"));
		// The whole is done when every part is. Each part has already run its own steps, but nobody has answered yet for
		// openings that were never taken.
		const bool bOpen = Int(Whole, TEXT("unfilled")) > 0, bAll = !bOpen && !Int(Whole, TEXT("failed"));
		static const TArray<FValue> Nothing;
		if (bLast && !EndJob(C, Parent, bAll ? TEXT("completed") : Bool(Whole, TEXT("late")) ? TEXT("expired") : TEXT("cancelled"), bOpen ? nullptr : &Nothing, Depth)) return false;
	}
	if (bDone) return C.Error.IsEmpty();
	// What needed this job can never begin. End it now while there is room, the rest follows with the next page.
	TArray<FString> Waiting;
	Each(Rows(*C.Root, TEXT("jobs")), [&](const FString& Name, const FRow& Other)
	{
		if (Str(Other, TEXT("state")) == TEXT("offered") && Str(Other, TEXT("on_blocked"), TEXT("cancel")) == TEXT("cancel") &&
			Arr(Other, TEXT("requires")).ContainsByPredicate([&](const FValue& V) { return TextOf(V) == Key; })) Waiting.Add(Name);
	});
	Waiting.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	for (const FString& Name : Waiting)
	{
		if (!Find(*C.Root, TEXT("jobs"), Name)) continue;
		FString Refusal = TEXT("later");
		if (Depth < 3 && C.Attempt([&] { return EndJob(C, Name, TEXT("cancelled"), nullptr, Depth + 1); }, Refusal)) continue;
		FRow& Later = Edit(C, TEXT("jobs"), Name);
		Later.SetNumberField(TEXT("ends_at"), C.Now);
		if (Refusal != TEXT("later") && !IsNotNow(Refusal, false)) Stall(C, TEXT("job"), Name, Later, Refusal);
	}
	return C.Error.IsEmpty();
}

bool ExpireOffer(FContext& C, const FString& Key)
{
	const FRow* J = Find(*C.Root, TEXT("jobs"), Key);
	if (!J || Str(*J, TEXT("state")) != TEXT("offered")) return true;
	// Some openings of this offer may still be at work. Their outcome decides about the whole.
	if (Int(*J, TEXT("opened")) > Int(*J, TEXT("done")) + Int(*J, TEXT("failed")))
	{
		FRow& Closed = Edit(C, TEXT("jobs"), Key);
		Closed.SetNumberField(TEXT("unfilled"), Int(Closed, TEXT("units"), 1));
		Closed.SetBoolField(TEXT("late"), !Closed.HasField(TEXT("ends_at")));
		Closed.SetNumberField(TEXT("units"), 0);
		Closed.SetStringField(TEXT("state"), TEXT("taken"));
		return true;
	}
	return EndJob(C, Key, J->HasField(TEXT("ends_at")) ? TEXT("cancelled") : TEXT("expired"), nullptr);
}

bool DropJob(FContext& C, const FString& Key)
{
	const auto J = Hold(*C.Root, TEXT("jobs"), Key);
	if (!J) return C.Fail(TEXT("unknown_job"));
	const FString Agent = Str(*J, TEXT("agent"));
	const auto W = Hold(*C.Root, TEXT("agents"), Agent);
	if (W && Str(*W, TEXT("paused")) == Key) Edit(C, TEXT("agents"), Agent).RemoveField(TEXT("paused"));
	if (W && Str(*W, TEXT("job")) == Key) LeaveJob(C, Agent, C.Now);
	static const TArray<FValue> Nothing;
	return EndJob(C, Key, TEXT("cancelled"), &Nothing);
}

bool FinishJob(FContext& C, const FString& Key)
{
	const auto J = Hold(*C.Root, TEXT("jobs"), Key);
	if (!J || Str(*J, TEXT("state")) != TEXT("running")) return true;
	const FString Agent = Str(*J, TEXT("agent"));
	const FRow* W = Find(*C.Root, TEXT("agents"), Agent);
	if (!W || Str(*W, TEXT("job")) != Key)
	{
		// Nobody works on it any more. Somebody else may take it.
		ReturnJob(C, Key);
		return C.Error.IsEmpty();
	}
	LeaveJob(C, Agent, C.Now);
	return EndJob(C, Key, TEXT("completed"), nullptr);
}

/** Put a job back on the board with the work that is left. */
void ReturnJob(FContext& C, const FString& Key)
{
	const auto J = Hold(*C.Root, TEXT("jobs"), Key);
	if (!J) return;
	const FString Agent = Str(*J, TEXT("agent"));
	const auto W = Hold(*C.Root, TEXT("agents"), Agent);
	const bool bRunning = Str(*J, TEXT("state")) == TEXT("running");
	FRow& Row = Edit(C, TEXT("jobs"), Key);
	if (bRunning && W) Row.SetNumberField(TEXT("remaining"), FMath::Clamp<int64>(EndOf(*J, *W) - C.Now, 1, FMath::Max<int64>(1, Int(*J, TEXT("remaining"), 1))));
	Row.SetStringField(TEXT("state"), TEXT("offered"));
	Row.SetNumberField(TEXT("offered_at"), C.Now);
	Row.SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")) + 1);
	for (const TCHAR* Field : {TEXT("agent"), TEXT("generation"), TEXT("start"), TEXT("due")}) Row.RemoveField(Field);
	Recover(Row);
	if (!W) return;
	if (Str(*W, TEXT("paused")) == Key) Edit(C, TEXT("agents"), Agent).RemoveField(TEXT("paused"));
	if (Str(*W, TEXT("job")) == Key) LeaveJob(C, Agent, C.Now);
}

static bool Work(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("job")), Op = Str(A, TEXT("action"));
	const auto J = Hold(*C.Root, TEXT("jobs"), Key);
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!J) return C.Fail(Known(*C.Root, TEXT("jobs"), Key) ? TEXT("stale_offer") : TEXT("unknown_job"));
	if (IsDamaged(TEXT("jobs"), Key, *J)) return C.Fail(TEXT("damaged_row"));
	const FString State = Str(*J, TEXT("state"));
	if (Int(A, TEXT("revision"), Int(*J, TEXT("revision"))) != Int(*J, TEXT("revision")) || State == TEXT("completed") || State == TEXT("cancelled")) return C.Fail(TEXT("stale_offer"));
	if (Op != TEXT("complete") && Op != TEXT("pause") && Op != TEXT("resume") && Op != TEXT("cancel") && Op != TEXT("abandon")) return C.Fail(TEXT("unknown_action"));
	const bool bCancel = Op == TEXT("cancel"), bPaused = State == TEXT("paused");
	if (State == TEXT("offered") || State == TEXT("taken"))
	{
		if (!bCancel || State == TEXT("taken")) return C.Fail(TEXT("unassigned"));
		if (!EndJob(C, Key, TEXT("cancelled"), nullptr)) return false;
		C.Output = CopyOf(*C.Root, TEXT("jobs"), Key);
		return true;
	}
	const FString Agent = Str(A, TEXT("agent"), Str(*J, TEXT("agent")));
	const auto W = Hold(*C.Root, TEXT("agents"), Agent);
	if (Str(*J, TEXT("agent")) != Agent || !W || Int(A, TEXT("generation"), Int(*J, TEXT("generation"))) != Int(*J, TEXT("generation")) ||
		Int(*W, TEXT("generation")) != Int(*J, TEXT("generation")) || Int(A, TEXT("token"), Int(*W, TEXT("token"))) != Int(*W, TEXT("token")) ||
		Str(*W, bPaused ? TEXT("paused") : TEXT("job")) != Key) return C.Fail(TEXT("stale_assignment"));
	// The work was done when it was due, however late somebody looks at it.
	const int64 End = EndOf(*J, *W);
	int64 Tick = Op == TEXT("complete") ? FMath::Min(C.Now, End) : C.Now;
	if (A.HasField(TEXT("at"))) Tick = Int(A, TEXT("at"), -1);
	if (Tick < Int(*J, TEXT("start")) || Tick > C.Now) return C.Fail(TEXT("invalid_tick"));
	const FAtTick Then(C, Tick);
	if (Op == TEXT("abandon")) ReturnJob(C, Key);
	else if (bPaused && bCancel)
	{
		Edit(C, TEXT("agents"), Agent).RemoveField(TEXT("paused"));
		if (!EndJob(C, Key, TEXT("cancelled"), nullptr)) return false;
	}
	else if (bPaused)
	{
		Providers::FQuestions Questions{C};
		if (Op != TEXT("resume") || !Occupied(*C.Root, Agent, C.Now).IsEmpty() || !CanBegin(*W, C.Now) || !Bool(A, TEXT("verified")) ||
			!Unfit(C, Questions, Agent, *W, *J, C.Now).IsEmpty() || !Refused(C, *J, Agent).IsEmpty()) return C.Fail(TEXT("cannot_resume"));
		Edit(C, TEXT("agents"), Agent).RemoveField(TEXT("paused"));
		BeginJob(C, Agent, Key, C.Now);
	}
	else if (Op == TEXT("pause"))
	{
		if (!PauseJob(C, Agent, Key, A, C.Now)) return false;
	}
	else
	{
		if (!bCancel && (Op != TEXT("complete") || C.Now < End || !Bool(A, TEXT("verified")))) return C.Fail(TEXT("unfinished"));
		LeaveJob(C, Agent, C.Now);
		if (!EndJob(C, Key, bCancel ? TEXT("cancelled") : TEXT("completed"), nullptr)) return false;
	}
	C.Output = CopyOf(*C.Root, TEXT("jobs"), Key);
	// The record of a job that has ended keeps no steps, but the answer names them as before.
	for (const TCHAR* Field : {TEXT("actions"), TEXT("compensate"), TEXT("requires")}) if (const FValue V = J->TryGetField(Field); V && !C.Output->HasField(Field)) C.Output->SetField(Field, V);
	if (const FRow* Now = Find(*C.Root, TEXT("agents"), Agent)) C.Output->SetNumberField(TEXT("token"), Int(*Now, TEXT("token")));
	return true;
}

/** A player has left the world, or anybody else who will not come back soon. Nobody waits for them any more. */
static bool Depart(FContext& C, const FRow& A)
{
	const FString Member = Str(A, TEXT("member"));
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Id(Member)) return C.Fail(TEXT("invalid_member"));
	int32 Tickets = 0, Scenes = 0;
	Each(Rows(*C.Root, TEXT("tickets")), [&](const FString&, const FRow& T)
	{
		Tickets += Str(T, TEXT("holder")) == Member || Arr(T, TEXT("members")).ContainsByPredicate([&](const FValue& V) { return TextOf(V) == Member; });
	});
	Each(Rows(*C.Root, TEXT("scenes")), [&](const FString&, const FRow& S)
	{
		if (const FRow* Cast = Obj(S, TEXT("cast"))) for (const auto& Pair : Cast->Values) if (Str(*Cast, FString(*Pair.Key)) == Member) { ++Scenes; break; }
	});
	Withdraw(C, Member);
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("tickets"), Tickets);
	C.Output->SetNumberField(TEXT("scenes"), Scenes);
	return C.Error.IsEmpty();
}

bool RegisterWork()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_leave"), &ESG::Simulation::Depart, TEXT("host member:id > tickets:int scenes:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_census"), &ESG::Simulation::Census, TEXT("host role:id target:int pool:object? after:id? > count:int pinned:int removed:int added:int leaving:int shortfall:int more:bool next:id? deferred:bool rejected:object?"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_upgrade"), &ESG::Simulation::Upgrade, TEXT("host agent:id? generation:count? token:count? version:count? to_version:count? rename:object? available:ids? jobs:bool? > changed:int? token:int? version:int?"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_offer"), &ESG::Simulation::Offer, TEXT("host job:id duty:id? duration:count? use:id? use_version:count? priority:int? skill:int? role:id? deadline:int? within:count? version:count? interruptible:bool? auto:bool? units:count? cost:int? post:id? path:id? skill_by:id? utility:id? on_blocked:cancel|wait|ignore? requires:ids? ready_when:condition? actions:steps? compensate:steps? > job:id revision:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_assign_job"), &ESG::Simulation::AcceptJob, TEXT("host agent:id offers:object generation:count? token:count? safe:bool? at:int? > job:id score:int revision:int token:int due:int alternative:id? alternative_score:int? reason:id?"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_work"), &ESG::Simulation::Work, TEXT("host job:id action:complete|pause|resume|cancel|abandon agent:id? generation:count? token:count? revision:count? verified:bool? safe:bool? at:int? > job:id state:id revision:int remaining:int token:int?"));
	return true;
}
}
