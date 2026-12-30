// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationAgents.h"
#include "ESGSimulationDefinitions.h"
#include "ESGSimulationNeeds.h"
#include "ESGSimulationUpkeep.h"

namespace ESG::Simulation
{
// The numbers that decide a routine. Raise it with any change of the stream or the order of the draws.
static constexpr int32 DrawVersion = 1;
static constexpr int32 MaxSchedules = 2048, MaxCauses = 16, MaxListening = 32;

FDecision::FDecision(FContext& InC, const FRow& InPlan, const FString& InAgent, int64 InTick) :
	C(InC), Plan(InPlan), Agent(InAgent), Tick(InTick), Clock(Day::Read(*InC.Root)), Pace(Num(InPlan, TEXT("pace"))), Questions{InC}
{
	Names.SetStringField(TEXT("agent"), InAgent);
	const FRow* Worker = Pace > 0 ? Find(*C.Root, TEXT("agents"), Agent) : nullptr;
	if (!Worker) return;
	Stand = Str(*Worker, TEXT("at_duty"));
	Left = FMath::Max<int64>(0, Int(*Worker, TEXT("arrives"), Tick) - Tick);
}

int64 FDecision::Way(const FString& From, const FString& To)
{
	if (Pace <= 0 || From.IsEmpty() || To.IsEmpty() || From == To) return 0;
	int64 FromVersion = 0, ToVersion = 0;
	const FRow *Start = Defined(*C.Root, TEXT("activity"), From, FromVersion), *Goal = Defined(*C.Root, TEXT("activity"), To, ToVersion);
	Start = Start ? Obj(*Start, TEXT("at")) : nullptr;
	Goal = Goal ? Obj(*Goal, TEXT("at")) : nullptr;
	if (!Start || !Goal) return 0;
	double Sum = 0;
	for (const TCHAR* Axis : {TEXT("x"), TEXT("y"), TEXT("z")}) Sum += FMath::Square(Num(*Goal, Axis) - Num(*Start, Axis));
	bDaily = true;
	return Sum > 0 ? MinutesOf(Clock, FMath::Sqrt(Sum) * Pace) : 0;
}

bool FDecision::IsOpen(const FString& At, int64 When, FSpan& Hours)
{
	int64 Newest = 0;
	const FRow* Activity = Defined(*C.Root, TEXT("activity"), At, Newest);
	Hours = FSpan();
	if (!Activity || !HasHours(*Activity)) return true;
	bDaily = true;
	Hours = SpanOf(Clock, *Activity, When);
	return Hours.Holds(When);
}

int64 FDecision::StaysUntil(const FString& With, int32 Own)
{
	int64 First = LastTick;
	const auto& Shifts = Arr(Plan, TEXT("shifts"));
	for (int32 I = 0; I < Shifts.Num(); ++I)
	{
		const FRow* One = ShiftOf(*C.Root, Shifts[I]);
		if (!One) continue;
		bDaily |= HasHours(*One);
		FSpan Span = SpanOf(Clock, *One, Tick);
		// One that runs now and was not chosen matters again when it begins the next time.
		if (I != Own && Span.Holds(Tick) && Span.End < LastTick) Span = SpanOf(Clock, *One, Span.End);
		if (Span.End <= Tick || (I != Own && Span.Holds(Tick))) continue;
		const int64 Leave = Span.From - Way(With, Str(*One, TEXT("duty")));
		First = FMath::Min(First, I == Own ? Span.End : Leave > Tick ? Leave : Span.From > Tick ? Span.From : Span.End);
	}
	return First;
}

void FDecision::Reject(const FString& Name, int64 Score, const TCHAR* Reason)
{
	const FString Known = Str(*Why, TEXT("alternative"));
	if (Score < Other || (Score == Other && !Known.IsEmpty() && Name.Compare(Known, ESearchCase::CaseSensitive) >= 0)) return;
	Other = Score;
	Why->SetStringField(TEXT("alternative"), Name);
	Why->SetNumberField(TEXT("alternative_score"), Score);
	Why->SetStringField(TEXT("reason"), Reason);
}

void FDecision::Choose(const TCHAR* From, const FString& Name, int64 Score)
{
	Duty = Name;
	Source = From;
	Why->SetStringField(TEXT("source"), From);
	Why->SetStringField(TEXT("choice"), Name);
	Why->SetNumberField(TEXT("score"), Score);
}

bool IsCurrent(const FRow& Worker, const FRow& A)
{
	for (const TCHAR* Field : {TEXT("generation"), TEXT("token")}) if (A.HasField(Field) && Int(A, Field, -1) != Int(Worker, Field)) return false;
	return true;
}

bool Handle(FContext& C, const FRow& A, FString& Agent)
{
	Agent = Str(A, TEXT("agent"));
	const FRow* Worker = Find(*C.Root, TEXT("agents"), Agent);
	if (!Worker || Bool(*Worker, TEXT("retired"))) return C.Fail(TEXT("unknown_agent"));
	if (IsDamaged(TEXT("agents"), Agent, *Worker)) return C.Fail(TEXT("damaged_row"));
	return IsCurrent(*Worker, A) || C.Fail(TEXT("stale_wake"));
}

bool StartTick(FContext& C, const FRow& Worker, const FRow& A, int64 Earliest, int64& Out)
{
	// Whoever only waits has been free since the waiting began.
	const int64 Due = Int(Worker, TEXT("due")), Since = IsIdle(Str(Worker, TEXT("duty"), TEXT("idle"))) ? FMath::Min(Due, Int(Worker, TEXT("logical_at"), Due)) : Due;
	const int64 Free = FMath::Max(Since, Earliest);
	Out = Int(Worker, TEXT("freed_at"), -1) == C.Now ? FMath::Min(Free, C.Now) : C.Now;
	if (!A.HasField(TEXT("at"))) return true;
	Out = Int(A, TEXT("at"), -1);
	return (Out >= Free && Out <= C.Now) || C.Fail(TEXT("invalid_tick"));
}

static bool Schedule(FContext& C, const FRow& A);

bool RegisterAgent(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("agent")), Profile = Str(A, TEXT("profile"));
	const FRow* Previous = Known(*C.Root, TEXT("agents"), Key);
	const int64 Generation = Positive(A, TEXT("generation"), 1);
	int64 Version = Positive(A, TEXT("version"), 1);
	if (C.bResolvedIntent || !Id(Key) || !Generation ||
		(Previous && (!Bool(*Previous, TEXT("retired")) || Generation <= Int(*Previous, TEXT("generation")))) ||
		!OptionalIds(A, {TEXT("role"), TEXT("home"), TEXT("profile")}) || !OptionalFields(A, EJson::Boolean, {TEXT("hired")}) ||
		!OptionalIntegers(A, {TEXT("skill")}, 0, 1000) || !OptionalIntegers(A, {TEXT("wage")}, 0, MAX_int32) || !OptionalIntegers(A, {TEXT("seed")}) || !Version || !BadOrder(A).IsEmpty())
		return C.Fail(TEXT("invalid_agent"));
	// A described profile completes what the call leaves out. Without a description it stays a label.
	int64 Newest = A.HasField(TEXT("version")) ? Version : 0;
	if (!Newest && IsRetired(*C.Root, TEXT("profile"), Profile)) return C.Fail(TEXT("retired_definition"));
	const FRow* Known_ = Defined(*C.Root, TEXT("profile"), Profile, Newest);
	const auto Spec = Known_ ? Clone(*Known_) : MakeShared<FRow>();
	if (Known_) Version = Newest;
	if (Find(*C.Root, TEXT("agents"), Key)) DropRow(C, TEXT("agents"), Key);
	FRow& Worker = Edit(C, TEXT("agents"), Key);
	BeBorn(C, Worker);
	if (!Profile.IsEmpty()) Worker.SetStringField(TEXT("profile"), Profile);
	for (const TCHAR* Field : {TEXT("home"), TEXT("role"), TEXT("skill"), TEXT("wage"), TEXT("hired"), TEXT("order")})
		if (const FValue V = A.HasField(Field) ? A.TryGetField(Field) : Spec->TryGetField(Field)) Worker.SetField(Field, V);
	Worker.SetNumberField(TEXT("version"), Version);
	Worker.SetStringField(TEXT("agent"), Key);
	Worker.SetNumberField(TEXT("generation"), Generation);
	// Without a seed of the project nobody can foresee the draws of this agent.
	Worker.SetNumberField(TEXT("seed"), A.HasField(TEXT("seed")) ? Int(A, TEXT("seed")) : int64(C.Random(TEXT("agent|") + Key + TEXT("|") + LexToString(Generation)) * 2147483647.));
	Worker.SetNumberField(TEXT("token"), 1);
	Worker.SetNumberField(TEXT("due"), C.Now);
	BeginNeeds(C, Key, Obj(*Spec, TEXT("needs")));
	if (const FRow* Plan = Obj(*Spec, TEXT("schedule")))
	{
		auto Input = Clone(*Plan);
		Input->SetStringField(TEXT("agent"), Key);
		if (!Schedule(C, *Input)) return false;
		// A newer version of the profile may replace the hours that came from this one.
		Edit(C, TEXT("wakes"), Key).SetBoolField(TEXT("from_profile"), true);
	}
	C.Output = WorkerView(*Find(*C.Root, TEXT("agents"), Key));
	return true;
}

/** Change what a person is, without touching what the person does. */
static bool ChangeAgent(FContext& C, const FRow& A)
{
	FString Agent;
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Handle(C, A, Agent)) return false;
	if (!OptionalIds(A, {TEXT("role"), TEXT("home")}) || !OptionalFields(A, EJson::Boolean, {TEXT("hired"), TEXT("retire")}) || !OptionalIntegers(A, {TEXT("skill")}, 0, 1000) || !OptionalIntegers(A, {TEXT("wage")}, 0, MAX_int32) ||
		!BadOrder(A).IsEmpty() || (A.HasField(TEXT("position")) && !Obj(A, TEXT("position")))) return C.Fail(TEXT("invalid_agent"));
	const FRow* Before = Find(*C.Root, TEXT("agents"), Agent);
	if (A.HasField(TEXT("position")) && (Before->HasField(TEXT("route")) || !IsPoint(Obj(A, TEXT("position"))))) return C.Fail(TEXT("invalid_position"));
	FRow& Worker = Edit(C, TEXT("agents"), Agent);
	for (const TCHAR* Field : {TEXT("role"), TEXT("home"), TEXT("hired"), TEXT("skill"), TEXT("wage"), TEXT("order"), TEXT("position")})
		if (A.HasField(Field)) Worker.SetField(Field, A.TryGetField(Field));
	// Somebody whom the host gives another place in the town is not about to leave it.
	if (A.HasField(TEXT("role")) || Bool(A, TEXT("hired"))) Worker.RemoveField(TEXT("leaving"));
	if (Bool(A, TEXT("retire"))) Retire(C, Agent);
	C.Output = WorkerView(*CopyOf(*C.Root, TEXT("agents"), Agent));
	return true;
}

/** The weight of an alternative. A provider may replace the authored one. */
static bool WeightOf(FDecision& D, const FRow& Candidate, const FString& Name, int64& Weight)
{
	Weight = Int(Candidate, TEXT("weight"), 1);
	const FString Utility = Str(Candidate, TEXT("utility"));
	if (Utility.IsEmpty()) return true;
	FRow Question;
	Question.SetStringField(TEXT("agent"), D.Agent);
	Question.SetStringField(TEXT("choice"), Name);
	Question.SetNumberField(TEXT("weight"), Weight);
	const auto Answer = D.Questions.Ask(Utility, TEXT("utility"), Question);
	if (!Answer) return false;
	Weight = FMath::Clamp<int64>(*Answer, 0, 1000000);
	D.Why->SetNumberField(TEXT("utility"), Providers::VersionOf(Utility));
	return true;
}

FString PlaceOf(const FRow& Root, const FString& Duty, const FString& Named, const FString& Agent, int64 Tick, int64* FreeAt)
{
	int64 Version = 0;
	const FRow* Activity = Named.IsEmpty() ? Defined(Root, TEXT("activity"), Duty, Version) : nullptr;
	const int64 Room = Activity ? Int(*Activity, TEXT("room")) : 0;
	const FString First = Activity ? Str(*Activity, TEXT("post"), Room > 0 ? Duty : FString()) : Named;
	if (Room <= 0) return First;
	const FRow* Worker = Find(Root, TEXT("agents"), Agent);
	const FString Own = Worker ? Str(*Worker, TEXT("post")) : FString();
	FString Free;
	int64 Next = LastTick;
	for (int64 I = 1; I <= Room; ++I)
	{
		const FString Post = I == 1 ? First : First + TEXT("_") + LexToString(I);
		int64 Until = 0;
		if (PostTaken(Root, Post, Agent, Tick, &Until)) { Next = FMath::Min(Next, Until); continue; }
		if (Post == Own) return Post;
		if (Free.IsEmpty()) Free = Post;
	}
	if (FreeAt && Free.IsEmpty()) *FreeAt = Next;
	return Free.IsEmpty() ? First : Free;
}

static bool TryShifts(FDecision& D)
{
	const auto& Shifts = Arr(D.Plan, TEXT("shifts"));
	for (int32 I = 0; I < Shifts.Num(); ++I)
	{
		const FRow* Shift = ShiftOf(*D.C.Root, Shifts[I]);
		if (!Shift) continue;
		const FString Name = Str(*Shift, TEXT("duty"));
		const FSpan Span = SpanOf(D.Clock, *Shift, D.Tick);
		const int64 Priority = Int(*Shift, TEXT("priority")), Way = D.WayTo(Name);
		// Whoever has to walk sets out before it begins.
		if (Span.End <= D.Tick || Span.From - Way > D.Tick) continue;
		int64 FreeAt = 0;
		const FString Place = PlaceOf(*D.C.Root, Name, Str(*Shift, TEXT("post")), D.Agent, D.Tick, &FreeAt);
		if (Priority < D.Priority || (Priority == D.Priority && Name.Compare(D.Duty, ESearchCase::CaseSensitive) >= 0)) { D.Reject(Name, Priority, TEXT("lower_priority")); continue; }
		if (PostTaken(*D.C.Root, Place, D.Agent, D.Tick)) { D.Reject(Name, Priority, TEXT("post_taken")); D.Later(FreeAt); continue; }
		FSpan Hours;
		if (!D.IsOpen(Name, FMath::Max(D.Tick + Way, Span.From), Hours)) { D.Reject(Name, Priority, TEXT("closed")); D.Later(Hours.From - Way); continue; }
		const EPass Pass = Test(D.C, *Shift, TEXT("when"), D.Names, FString::Printf(TEXT("shift|%d"), I));
		if (!D.C.Error.IsEmpty()) return false;
		if (Pass != EPass::Yes) { D.Reject(Name, Priority, Pass == EPass::No ? TEXT("blocked") : TEXT("unknown")); continue; }
		if (D.Chosen()) D.Reject(D.Duty, D.Priority, TEXT("lower_priority"));
		D.Choose(TEXT("shift"), Name, Priority);
		D.Priority = Priority;
		D.Post = Place;
		D.Shift = I;
		D.Closing = Hours.End;
		D.Duration = LengthOf(D.Clock, *Shift);
		D.bDaily |= Shift->HasField(TEXT("minutes"));
	}
	return true;
}

static bool TryRoutine(FDecision& D, const FRow& Worker, int64 Ordinal)
{
	FRoutine Routine;
	if (!RoutineOf(*D.C.Root, D.Plan, Routine)) return D.C.Fail(TEXT("unknown_definition"));
	if (const FString Why = BadRoutine(*Routine.Steps, *Routine.Ids); !Why.IsEmpty()) return D.C.Fail(Why);
	const FString Stream = D.C.Scope + TEXT("|") + D.Agent + TEXT("|") + LexToString(Int(Worker, TEXT("generation"))) + TEXT("|") + LexToString(Int(Worker, TEXT("seed"))) + TEXT("|") + LexToString(Ordinal);
	const int64 First = FMath::Max<int64>(0, Int(Worker, TEXT("step")));
	auto Place = [&](const FString& Name, const FRow& Candidate) { return PlaceOf(*D.C.Root, Name, Str(Candidate, TEXT("post"), Str(D.Plan, TEXT("post"))), D.Agent, D.Tick); };
	// How long a choice lasts by its own words, by those of its activity or by the schedule.
	auto Length = [&](const FString& Name, const FRow& Candidate)
	{
		int64 Newest = 0, Out = LengthOf(D.Clock, Candidate);
		if (const FRow* Activity = Out ? nullptr : Defined(*D.C.Root, TEXT("activity"), Name, Newest)) Out = LengthOf(D.Clock, *Activity);
		return Out ? Out : LengthOf(D.Clock, D.Plan);
	};
	for (int32 I = 0; I < Routine.Steps->Num() && !D.Chosen(); ++I)
	{
		const int32 Index = static_cast<int32>((First + I) % Routine.Steps->Num());
		const FRow& Group = *AsRow((*Routine.Steps)[Index]);
		const FString Label = Routine.Ids->IsEmpty() ? LexToString(Index) : TextOf((*Routine.Ids)[Index]);
		TMap<FString,int32> Weights;
		for (const FString& Name : SortedKeys(Group))
		{
			const FRow& Candidate = *Obj(Group, Name);
			const int64 Authored = Int(Candidate, TEXT("weight"), 1);
			if (!Bool(Candidate, TEXT("eligible"), true)) { D.Reject(Name, Authored, TEXT("ineligible")); continue; }
			const int64 There = D.Tick + D.WayTo(Name);
			const bool bHours = HasHours(Candidate);
			D.bDaily |= bHours;
			if (!SpanOf(D.Clock, Candidate, bHours ? There : D.Tick).Holds(bHours ? There : D.Tick)) { D.Reject(Name, Authored, TEXT("closed")); continue; }
			if (PostTaken(*D.C.Root, Place(Name, Candidate), D.Agent, D.Tick)) { D.Reject(Name, Authored, TEXT("post_taken")); continue; }
			FSpan Hours;
			if (!D.IsOpen(Name, There, Hours)) { D.Reject(Name, Authored, TEXT("closed")); continue; }
			const bool bOnce = !Bool(Candidate, TEXT("again"), true) && Group.Values.Num() > 1;
			if (bOnce && Str(Worker, TEXT("last_duty")) == Name) { D.Reject(Name, Authored, TEXT("just_done")); continue; }
			// Nobody walks to a place only to leave it again. A quarter of the time has to be left there.
			if (D.Pace > 0 && FMath::Min(D.StaysUntil(Name, INDEX_NONE), Hours.End) - There < (Length(Name, Candidate) + 3) / 4) { D.Reject(Name, Authored, TEXT("no_time")); continue; }
			const EPass Pass = Test(D.C, Candidate, TEXT("when"), D.Names, TEXT("step|") + Label + TEXT("|") + Name);
			if (!D.C.Error.IsEmpty()) return false;
			int64 Weight = 0;
			if (Pass != EPass::Yes || !WeightOf(D, Candidate, Name, Weight)) { D.Reject(Name, Authored, Pass == EPass::No ? TEXT("blocked") : TEXT("unknown")); continue; }
			Weights.Add(Name, static_cast<int32>(Weight));
		}
		const FString Key = Stream + TEXT("|") + Label;
		const FString Winner = Pick(Weights, Key + TEXT("|choice"));
		const FRow* Picked = Obj(Group, Winner);
		int64 Total = 0;
		for (const auto& Pair : Weights) Total += Pair.Value;
		for (const auto& Pair : Weights) if (Pair.Key != Winner) D.Reject(Pair.Key, Pair.Value, Pair.Value ? TEXT("not_drawn") : TEXT("no_weight"));
		if (!Picked) continue;
		if (Draw(Key + TEXT("|chance")) >= Int(*Picked, TEXT("chance"), 1000000)) { D.Reject(Winner, Weights[Winner], TEXT("no_chance")); continue; }
		D.Choose(TEXT("routine"), Winner, Weights[Winner]);
		D.Post = Place(Winner, *Picked);
		D.Duration = LengthOf(D.Clock, *Picked);
		D.bDaily |= Picked->HasField(TEXT("minutes"));
		FSpan Hours;
		D.IsOpen(Winner, D.Tick + D.WayTo(Winner), Hours);
		D.Closing = HasHours(*Picked) ? FMath::Min(Hours.End, SpanOf(D.Clock, *Picked, D.Tick + D.WayTo(Winner)).End) : Hours.End;
		for (const auto& Pair : Group.Values) if (!Bool(*AsRow(Pair.Value), TEXT("again"), true)) D.Last = Winner;
		D.Step = (Index + 1) % Routine.Steps->Num();
		D.Why->SetStringField(TEXT("step"), Label);
		D.Why->SetNumberField(TEXT("total"), Total);
		D.Why->SetNumberField(TEXT("draw"), Draw(Key + TEXT("|choice"), static_cast<uint32>(Total)));
		D.Why->SetNumberField(TEXT("draws"), DrawVersion);
	}
	return true;
}

/** Look at everything in the declared order. The first source with a possible choice decides. */
static bool Decide(FDecision& D, int64 Ordinal)
{
	const auto Worker = Hold(*D.C.Root, TEXT("agents"), D.Agent);
	const auto& Shifts = Arr(D.Plan, TEXT("shifts"));
	if (Shifts.Num() > 32) return D.C.Fail(TEXT("bad_shift"));
	for (const FValue& Entry : Shifts)
	{
		const FRow* Shift = ShiftOf(*D.C.Root, Entry);
		if (!Shift) return D.C.Fail(AsRow(Entry) && AsRow(Entry)->HasField(TEXT("use")) ? TEXT("unknown_definition") : TEXT("bad_shift"));
		if (const FString Why = BadShift(*Shift); !Why.IsEmpty()) return D.C.Fail(Why);
	}
	TArray<FString> Order;
	for (const FValue& V : Arr(D.Plan, TEXT("order"))) Order.Add(TextOf(V));
	if (Order.IsEmpty() && !D.bDirect) for (const FValue& V : Arr(*Worker, TEXT("order"))) Order.Add(TextOf(V));
	if (Order.IsEmpty()) Order = {TEXT("shift"), TEXT("duty"), TEXT("routine")};
	for (const FString& Source : Order)
	{
		if (D.Chosen()) break;
		if (Source == TEXT("shift") && !TryShifts(D)) return false;
		if (Source == TEXT("duty"))
		{
			int64 FreeAt = 0;
			const FString Name = Str(D.Plan, TEXT("duty")), Place = PlaceOf(*D.C.Root, Name, Str(D.Plan, TEXT("post")), D.Agent, D.Tick, &FreeAt);
			if (Name.IsEmpty()) continue;
			if (PostTaken(*D.C.Root, Place, D.Agent, D.Tick)) { D.Reject(Name, 0, TEXT("post_taken")); D.Later(FreeAt); continue; }
			FSpan Hours;
			// An order of the host counts at any hour.
			if (const int64 Way = D.WayTo(Name); !D.bDirect && !D.IsOpen(Name, D.Tick + Way, Hours)) { D.Reject(Name, 0, TEXT("closed")); D.Later(Hours.From - Way); continue; }
			D.Choose(TEXT("duty"), Name, 0);
			D.Post = Place;
			D.Closing = Hours.End;
		}
		if (Source == TEXT("jobs") && !PickJob(D)) return false;
		if (Source == TEXT("routine") && !TryRoutine(D, *Worker, Ordinal)) return false;
	}
	D.Limit = FMath::Min3(D.Limit, D.Closing, D.StaysUntil(D.Chosen() ? D.Duty : D.Stand, D.Shift));
	return true;
}

/** Commit an activity: post, duty, next due tick and the reasons. */
static bool Take(FDecision& D, int64 Ordinal)
{
	FContext& C = D.C;
	int64 Version = 0;
	const FRow* Activity = Defined(*C.Root, TEXT("activity"), D.Duty, Version);
	int64 Duration = D.Duration;
	for (const FRow* Row : {Activity, &D.Plan})
	{
		if (Duration > 0 || !Row) continue;
		Duration = LengthOf(D.Clock, *Row);
		D.bDaily |= Row->HasField(TEXT("minutes"));
	}
	if (Duration <= 0 && !D.Plan.HasField(TEXT("duration"))) Duration = 1;
	// The time counts from the arrival.
	const int64 Way = D.Chosen() ? D.WayTo(D.Duty) : D.Left;
	if (Duration <= 0 || Duration > LastTick - D.Tick - Way) return C.Fail(TEXT("invalid_duration"));
	const int64 Next = FMath::Min(D.Tick + (D.Chosen() ? Way : 0) + Duration, FMath::Max(D.Limit, D.Tick + 1));
	TakePost(C, D.Agent, D.Post, Next);
	FRow& Worker = Edit(C, TEXT("agents"), D.Agent);
	// Whoever goes on waiting does nothing new. Telling everybody could wake others who wait, and they would wake this one.
	const bool bStill = !D.Chosen() && Str(Worker, TEXT("duty")) == TEXT("waiting");
	LeaveActivity(Worker);
	Worker.SetStringField(TEXT("post"), D.Post);
	Worker.SetStringField(TEXT("duty"), D.Chosen() ? D.Duty : TEXT("waiting"));
	Worker.SetNumberField(TEXT("token"), Int(Worker, TEXT("token")) + 1);
	Worker.SetNumberField(TEXT("ordinal"), Ordinal);
	Worker.SetNumberField(TEXT("due"), Next);
	Worker.SetNumberField(TEXT("logical_at"), D.Tick);
	Worker.SetNumberField(TEXT("decided_at"), D.Tick);
	if (D.Step != INDEX_NONE) Worker.SetNumberField(TEXT("step"), D.Step);
	if (D.Priority != MIN_int64) Worker.SetNumberField(TEXT("selected_priority"), D.Priority);
	if (Way > 0) Worker.SetNumberField(TEXT("arrives"), D.Tick + Way);
	if (D.bDaily) Worker.SetBoolField(TEXT("by_day"), true);
	if (D.Chosen() && D.Pace > 0 && Activity && Activity->HasField(TEXT("at"))) Worker.SetStringField(TEXT("at_duty"), D.Duty);
	if (!D.Last.IsEmpty()) Worker.SetStringField(TEXT("last_duty"), D.Last);
	Worker.SetObjectField(TEXT("decision"), D.Why);
	Recover(Worker);
	Retune(C, D.Agent, D.Tick);
	if (!bStill) Announce(C, *Find(*C.Root, TEXT("agents"), D.Agent), D.Chosen() ? D.Source : FString(TEXT("none")));
	return C.Error.IsEmpty();
}

/** Carry out what was decided: an open job, or an activity. */
static bool CarryOut(FDecision& D, int64 Ordinal)
{
	if (D.Job.IsEmpty()) return Take(D, Ordinal);
	FContext& C = D.C;
	Edit(C, TEXT("agents"), D.Agent).SetNumberField(TEXT("ordinal"), Ordinal);
	D.Why->SetStringField(TEXT("job"), BeginJob(C, D.Agent, D.Job, D.Tick));
	FRow& Busy = Edit(C, TEXT("agents"), D.Agent);
	Busy.SetNumberField(TEXT("decided_at"), D.Tick);
	Busy.SetObjectField(TEXT("decision"), D.Why);
	Recover(Busy);
	return C.Error.IsEmpty();
}

bool Asleep(const FRow& Root, const FString& Agent, const FRow& Worker)
{
	return Worker.HasField(TEXT("job")) || Worker.HasField(TEXT("route")) || !CommittedTo(Root, Agent).IsEmpty();
}

TSharedPtr<FRow> PlanOf(FContext& C, const FRow& A)
{
	auto Refuse = [&](const FString& Why) -> TSharedPtr<FRow> { C.Fail(Why); return nullptr; };
	if (!OptionalFields(A, EJson::Array, {TEXT("shifts")}) || !OptionalIds(A, {TEXT("post"), TEXT("duty")}) || !IdList(A, TEXT("step_ids")) || !IsPace(A)) return Refuse(TEXT("bad_routine"));
	if (const FString Why = BadOrder(A); !Why.IsEmpty()) return Refuse(Why);
	auto Plan = Clone(A);
	TArray<FValue> Shifts;
	for (const FValue& Entry : Arr(A, TEXT("shifts")))
	{
		FValue Kept = Entry;
		if (Entry->Type == EJson::String)
		{
			auto Link = MakeShared<FRow>();
			int64 Version = 0;
			if (IsRetired(*C.Root, TEXT("shift"), TextOf(Entry))) return Refuse(TEXT("retired_definition"));
			if (!Defined(*C.Root, TEXT("shift"), TextOf(Entry), Version)) return Refuse(TEXT("unknown_definition"));
			Link->SetStringField(TEXT("use"), TextOf(Entry));
			Link->SetNumberField(TEXT("version"), Version);
			Kept = MakeShared<FJsonValueObject>(Link);
		}
		const FRow* Shift = ShiftOf(*C.Root, Kept);
		if (!Shift || Shifts.Num() >= 32) return Refuse(TEXT("bad_shift"));
		if (const FString Why = BadShift(*Shift); !Why.IsEmpty()) return Refuse(Why);
		Shifts.Add(Kept);
	}
	if (A.HasField(TEXT("shifts"))) Plan->SetArrayField(TEXT("shifts"), Shifts);
	const FValue Steps = A.TryGetField(TEXT("routine"));
	if (Steps && Steps->Type == EJson::String)
	{
		int64 Version = 0;
		if (IsRetired(*C.Root, TEXT("routine"), TextOf(Steps))) return Refuse(TEXT("retired_definition"));
		if (!Defined(*C.Root, TEXT("routine"), TextOf(Steps), Version)) return Refuse(TEXT("unknown_definition"));
		Plan->SetNumberField(TEXT("routine_version"), Version);
	}
	if ((Steps && Steps->Type != EJson::String && Steps->Type != EJson::Array) || (A.HasField(TEXT("step_ids")) && (!Steps || Steps->Type != EJson::Array))) return Refuse(TEXT("bad_routine"));
	FRoutine Routine;
	if (!RoutineOf(*C.Root, *Plan, Routine)) return Refuse(TEXT("unknown_definition"));
	if (const FString Why = BadRoutine(*Routine.Steps, *Routine.Ids); !Why.IsEmpty()) return Refuse(Why);
	if (const FString Why = BadAuthored(C, A, TEXT("schedule")); !Why.IsEmpty()) return Refuse(Why);
	// One decision has to ask all of them within one plan.
	if (CountConditions(MakeShared<FJsonValueArray>(*Routine.Steps)) + CountConditions(MakeShared<FJsonValueArray>(Shifts)) > 96) return Refuse(TEXT("too_many_conditions"));
	return Plan;
}

static FString TriggerName(const FString& Agent, int32 Index) { return TEXT("sim_wake_") + Digest(Agent + TEXT("|") + LexToString(Index)); }

void StopListening(FContext& C, const FString& Agent)
{
	const auto Plan = Hold(*C.Root, TEXT("wakes"), Agent);
	if (!Plan) return;
	for (int32 I = 0; I < Arr(*Plan, TEXT("wake_on")).Num(); ++I)
	{
		FRow Stop;
		Stop.SetStringField(TEXT("trigger"), TriggerName(Agent, I));
		Stop.SetBoolField(TEXT("forfeit"), true);
		const FRow* Triggers = Obj(*C.Root, TEXT("rules")) ? Obj(*Obj(*C.Root, TEXT("rules")), TEXT("triggers")) : nullptr;
		if (Triggers && Triggers->HasField(TriggerName(Agent, I)) && !C.Run(TEXT("rule_trigger_stop"), Stop)) return;
	}
}

void Unschedule(FContext& C, const FString& Agent)
{
	if (!Find(*C.Root, TEXT("wakes"), Agent)) return;
	StopListening(C, Agent);
	if (C.Error.IsEmpty()) DropRow(C, TEXT("wakes"), Agent);
}

static bool Duty(FContext& C, const FRow& A)
{
	FString Agent;
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Handle(C, A, Agent)) return false;
	const FRow& Before = *Find(*C.Root, TEXT("agents"), Agent);
	if (Asleep(*C.Root, Agent, Before)) return C.Fail(TEXT("agent_committed"));
	int64 Tick = C.Now;
	const bool bInterrupt = Bool(A, TEXT("interrupt"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("interrupt"), TEXT("keep_schedule")})) return C.Fail(TEXT("bad_routine"));
	if (C.Now < Int(Before, TEXT("due")) && !bInterrupt) return C.Fail(TEXT("not_due"));
	if (!bInterrupt && !StartTick(C, Before, A, 0, Tick)) return false;
	if (A.HasField(TEXT("duration")) && !Positive(A, TEXT("duration"), 0, LastTick)) return C.Fail(TEXT("invalid_duration"));
	const auto Plan = PlanOf(C, A);
	if (!Plan) return false;
	const int64 Ordinal = Int(Before, TEXT("ordinal")) + 1;
	const FOccasion Order(C, FString::Printf(TEXT("sim|order|%s|%s|%lld"), *Agent, *RunOf(Before), Int(Before, TEXT("token"))));
	FDecision D(C, *Plan, Agent, Tick);
	D.bDirect = true;
	if (!Decide(D, Ordinal)) return false;
	// A direct order that cannot be carried out is an answer for the host, not a day of waiting.
	if (const FString Name = Str(A, TEXT("duty")); !D.Chosen() && !Name.IsEmpty() && PostTaken(*C.Root, PlaceOf(*C.Root, Name, Str(A, TEXT("post")), Agent, Tick), Agent, Tick)) return C.Fail(TEXT("post_taken"));
	if (!CarryOut(D, Ordinal)) return false;
	if (!Bool(A, TEXT("keep_schedule"))) Unschedule(C, Agent);
	// Without a schedule nobody would decide again, so the end of the order is due work of its own.
	if (const FRow* After = Find(*C.Root, TEXT("agents"), Agent); After && D.Job.IsEmpty() && D.Chosen() && !ScheduleOf(*C.Root, Agent))
		Edit(C, TEXT("agents"), Agent).SetNumberField(TEXT("ends_at"), Int(*After, TEXT("due")));
	C.Output = WorkerView(*Find(*C.Root, TEXT("agents"), Agent));
	return C.Error.IsEmpty();
}

/** Let a schedule hear about changes. The triggers of Rules do the watching. */
static bool Listen(FContext& C, const FString& Agent, int64 Generation, const TArray<FValue>& Causes)
{
	for (int32 I = 0; I < Causes.Num(); ++I)
	{
		const FRow* Cause = AsRow(Causes[I]);
		if (!Cause || !Id(Str(*Cause, TEXT("event"))) || !OptionalFields(*Cause, EJson::Object, {TEXT("filter")}) || !OptionalFields(*Cause, EJson::Boolean, {TEXT("interrupt")}) ||
			!OnlyFields(*Cause, {TEXT("event"), TEXT("filter"), TEXT("interrupt")})) return C.Fail(TEXT("bad_schedule"));
		const FString Name = TriggerName(Agent, I);
		const FRow* Rules = Obj(*C.Root, TEXT("rules"));
		const FRow* Triggers = Rules ? Obj(*Rules, TEXT("triggers")) : nullptr;
		const FRow* Old = Triggers ? Obj(*Triggers, Name) : nullptr;
		auto Wake = MakeShared<FRow>();
		Wake->SetStringField(TEXT("do"), TEXT("simulation_wake"));
		Wake->SetStringField(TEXT("agent"), Agent);
		Wake->SetNumberField(TEXT("generation"), Generation);
		Wake->SetStringField(TEXT("cause"), Str(*Cause, TEXT("event")));
		Wake->SetStringField(TEXT("sequence"), TEXT("@event.seq"));
		Wake->SetBoolField(TEXT("interrupt"), Bool(*Cause, TEXT("interrupt")));
		FRow Trigger;
		Trigger.SetStringField(TEXT("trigger"), Name);
		Trigger.SetStringField(TEXT("event"), Str(*Cause, TEXT("event")));
		Trigger.SetNumberField(TEXT("revision"), Old ? Int(*Old, TEXT("revision")) : 0);
		if (const FRow* Filter = Obj(*Cause, TEXT("filter"))) Trigger.SetObjectField(TEXT("filter"), Clone(*Filter));
		Trigger.SetStringField(TEXT("holder"), TEXT("scope"));
		Trigger.SetStringField(TEXT("repeat"), TEXT("always"));
		Trigger.SetArrayField(TEXT("actions"), {MakeShared<FJsonValueObject>(Wake)});
		if (!C.Run(TEXT("rule_trigger"), Trigger)) return false;
	}
	return true;
}

bool ListenAgain(FContext& C, const FString& Agent)
{
	const auto Plan = Hold(*C.Root, TEXT("wakes"), Agent);
	if (!Plan) return true;
	TGuardValue<FString> Origin(C.Issuer, Str(*Plan, TEXT("owner"), C.Issuer));
	return Listen(C, Agent, Int(*Plan, TEXT("generation"), 1), Arr(*Plan, TEXT("wake_on")));
}

bool Install(FContext& C, const FString& Agent, const TSharedRef<FRow>& Plan)
{
	const int64 Generation = Int(*Find(*C.Root, TEXT("agents"), Agent), TEXT("generation"));
	for (const TCHAR* Field : {TEXT("do"), TEXT("due"), TEXT("token"), TEXT("interrupt")}) Plan->RemoveField(Field);
	Unschedule(C, Agent);
	if (!Listen(C, Agent, Generation, Arr(*Plan, TEXT("wake_on")))) return false;
	FRow& State = Header(C);
	const int64 Sequence = Int(State, TEXT("wake_sequence")) + 1;
	State.SetNumberField(TEXT("wake_sequence"), Sequence);
	Plan->SetStringField(TEXT("agent"), Agent);
	Plan->SetNumberField(TEXT("generation"), Generation);
	Plan->SetStringField(TEXT("owner"), C.Issuer);
	Plan->SetStringField(TEXT("line"), Str(*Plan, TEXT("line"), Agent));
	Plan->SetNumberField(TEXT("sequence"), Sequence);
	PutRow(C, TEXT("wakes"), Agent, Plan);
	return C.Error.IsEmpty();
}

static bool Schedule(FContext& C, const FRow& A)
{
	FString Agent;
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Handle(C, A, Agent)) return false;
	const FRow& Before = *Find(*C.Root, TEXT("agents"), Agent);
	if (Asleep(*C.Root, Agent, Before)) return C.Fail(TEXT("agent_committed"));
	const int64 Due = Int(A, TEXT("due"), A.HasField(TEXT("due")) ? -1 : C.Now);
	const FString Missed = Str(A, TEXT("missed"), TEXT("replay"));
	const int64 Length = LengthOf(Day::Read(*C.Root), A);
	if (Due < C.Now || !AreMinutes(A) || Length <= 0 || Length > LastTick - Due || !OptionalIntegers(A, {TEXT("priority")}, MIN_int32, MAX_int32) ||
		!OptionalIds(A, {TEXT("line"), TEXT("duty"), TEXT("post"), TEXT("missed")}) || !OptionalIntegers(A, {TEXT("until")}, Due + 1) ||
		(Missed != TEXT("replay") && Missed != TEXT("latest")) || !OptionalFields(A, EJson::Boolean, {TEXT("interrupt")}) ||
		!OptionalFields(A, EJson::Array, {TEXT("wake_on")})) return C.Fail(TEXT("bad_schedule"));
	// Starting to listen and stopping again has to fit into one plan with everything else.
	if (Arr(A, TEXT("wake_on")).Num() > MaxListening) return C.Fail(TEXT("bad_schedule"));
	const auto Wake = PlanOf(C, A);
	if (!Wake) return false;
	const FRow* Wakes = Rows(*C.Root, TEXT("wakes"));
	const bool bNew = !Wakes || !Wakes->HasField(Agent);
	if (bNew && Wakes && Wakes->Values.Num() >= MaxSchedules) return C.Fail(TEXT("wake_limit"));
	if (bNew && Overloaded(C)) return C.Fail(TEXT("overloaded"));
	if (!Str(Before, TEXT("post")).IsEmpty() && Due < Int(Before, TEXT("due")) && !Bool(A, TEXT("interrupt"))) return C.Fail(TEXT("not_due"));
	if (!Install(C, Agent, Wake.ToSharedRef())) return false;
	FRow& Worker = Edit(C, TEXT("agents"), Agent);
	Worker.RemoveField(TEXT("ends_at"));
	Worker.SetNumberField(TEXT("token"), Int(Worker, TEXT("token")) + 1);
	Worker.SetNumberField(TEXT("due"), Due);
	Recover(Worker);
	C.Output = WorkerView(Worker);
	return C.Error.IsEmpty();
}

void SetFree(FContext& C, const FString& Agent, const FString& Duty, int64 Tick, const FString& Source)
{
	LeavePost(C, Agent);
	FRow& Worker = Edit(C, TEXT("agents"), Agent);
	Worker.SetStringField(TEXT("duty"), Duty);
	Worker.SetNumberField(TEXT("logical_at"), Tick);
	Worker.SetNumberField(TEXT("due"), Tick);
	// The clock of the host, not the logical tick: whatever begins in the same update may follow without a gap.
	Worker.SetNumberField(TEXT("freed_at"), Present(C));
	Worker.SetNumberField(TEXT("token"), Int(Worker, TEXT("token")) + 1);
	LeaveActivity(Worker);
	Retune(C, Agent, Tick);
	Announce(C, *Find(*C.Root, TEXT("agents"), Agent), Source);
}

bool SettleWake(FContext& C, const FString& Agent)
{
	const int64 Through = Present(C);
	auto Plan = Hold(*C.Root, TEXT("wakes"), Agent);
	const auto Worker = Hold(*C.Root, TEXT("agents"), Agent);
	if (!Plan) return true;
	if (!Worker || Bool(*Worker, TEXT("retired")) || Int(*Worker, TEXT("generation")) != Int(*Plan, TEXT("generation"), 1))
	{
		Unschedule(C, Agent);
		return C.Error.IsEmpty();
	}
	if (Bool(*Worker, TEXT("leaving")))
	{
		// The census has no place for this agent any more, and nothing is left to do.
		Retire(C, Agent);
		C.Output = MakeShared<FRow>();
		return C.Error.IsEmpty();
	}
	const auto Causes = Arr(*Plan, TEXT("causes"));
	TGuardValue<FString> Origin(C.Issuer, Str(*Plan, TEXT("owner"), C.Issuer));
	const int64 Tick = C.Now, Until = Int(*Plan, TEXT("until"), MAX_int64), Duration = FMath::Max<int64>(1, LengthOf(Day::Read(*C.Root), *Plan));
	if (Str(*Plan, TEXT("missed")) == TEXT("latest") && Duration && FMath::Min(Through, Until - 1) - Tick >= Duration)
	{
		// Nobody watched these hours. Go on with the last decision that would be due by now, but in its turn: the
		// others have to live through the time before it first.
		const int64 Skipped = (FMath::Min(Through, Until - 1) - Tick) / Duration;
		Edit(C, TEXT("agents"), Agent).SetNumberField(TEXT("due"), Tick + Skipped * Duration);
		Edit(C, TEXT("wakes"), Agent).SetNumberField(TEXT("skipped"), Int(*Plan, TEXT("skipped")) + Skipped);
		C.Output = MakeShared<FRow>();
		return C.Error.IsEmpty();
	}
	if (Tick >= Until)
	{
		SetFree(C, Agent, TEXT("idle"), Tick, TEXT("until"));
		Unschedule(C, Agent);
		C.Output = WorkerView(*Find(*C.Root, TEXT("agents"), Agent), false);
		return C.Error.IsEmpty();
	}
	const int64 Ordinal = Int(*Worker, TEXT("ordinal")) + 1;
	const FOccasion Decision(C, FString::Printf(TEXT("sim|wake|%s|%s|%lld"), *Agent, *RunOf(*Worker), Ordinal));
	FDecision D(C, *Plan, Agent, Tick);
	D.Limit = Until;
	if (Plan->HasField(TEXT("skipped"))) D.Why->SetNumberField(TEXT("skipped"), Int(*Plan, TEXT("skipped")));
	if (Causes.Num()) D.Why->SetArrayField(TEXT("causes"), Causes);
	// Up to here nothing has changed. A decision that cannot be made leaves no trace.
	if (!Decide(D, Ordinal) || !CarryOut(D, Ordinal)) return false;
	for (const TCHAR* Field : {TEXT("causes"), TEXT("skipped")}) if (Plan->HasField(Field)) Edit(C, TEXT("wakes"), Agent).RemoveField(Field);
	C.Output = WorkerView(*Find(*C.Root, TEXT("agents"), Agent), false);
	return C.Error.IsEmpty();
}

void WakeAgent(FContext& C, const FString& Agent, const FString& Cause, bool bInterrupt)
{
	const auto Worker = Hold(*C.Root, TEXT("agents"), Agent);
	const auto Plan = ScheduleOf(*C.Root, Agent) ? Hold(*C.Root, TEXT("wakes"), Agent) : nullptr;
	if (!Worker || !Plan) return;
	auto Causes = Arr(*Plan, TEXT("causes"));
	const FValue Name = MakeShared<FJsonValueString>(Cause);
	if (!Cause.IsEmpty() && Causes.Num() < MaxCauses && !Causes.ContainsByPredicate([&](const FValue& V) { return Same(*V, *Name); }))
	{
		Causes.Add(Name);
		Edit(C, TEXT("wakes"), Agent).SetArrayField(TEXT("causes"), Causes);
	}
	const FString Duty = Str(*Worker, TEXT("duty"), TEXT("idle"));
	const bool bIdle = Duty == TEXT("waiting") || Duty == TEXT("idle") || Duty == TEXT("arrived");
	if (Asleep(*C.Root, Agent, *Worker) || (!bIdle && !bInterrupt) || (Int(*Worker, TEXT("due")) <= C.Now && !Worker->HasField(TEXT("stalled")))) return;
	FRow& Next = Edit(C, TEXT("agents"), Agent);
	// One decision for each tick. Two who watch each other would never let the clock go on.
	const int64 First = Int(Next, TEXT("decided_at"), -1) >= C.Now ? Int(Next, TEXT("decided_at")) + 1 : C.Now;
	Next.SetNumberField(TEXT("due"), FMath::Min(Int(Next, TEXT("due")), First));
	Recover(Next);
}

static bool Wake(FContext& C, const FRow& A)
{
	const FString Agent = Str(A, TEXT("agent"));
	const FRow* Worker = Find(*C.Root, TEXT("agents"), Agent);
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!OptionalIds(A, {TEXT("cause")}) || !OptionalFields(A, EJson::Boolean, {TEXT("interrupt")})) return C.Fail(TEXT("bad_schedule"));
	// A trigger may still name an agent that has gone. There is nothing to wake, and nothing went wrong.
	const bool bCurrent = Worker && !Bool(*Worker, TEXT("retired")) && Int(A, TEXT("generation"), Int(*Worker, TEXT("generation"))) == Int(*Worker, TEXT("generation"));
	if (bCurrent)
	{
		const FString Cause = Str(A, TEXT("cause")) + (A.HasField(TEXT("sequence")) ? TEXT("|") + LexToString(Int(A, TEXT("sequence"))) : FString());
		WakeAgent(C, Agent, Cause, Bool(A, TEXT("interrupt")));
	}
	const FRow* After = bCurrent ? Find(*C.Root, TEXT("agents"), Agent) : nullptr;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("value"), After ? Int(*After, TEXT("due")) : -1);
	return C.Error.IsEmpty();
}

/** Why an agent does what it does. */
static bool Explain(FContext& C, const FRow& A)
{
	const FString Agent = Str(A, TEXT("agent"));
	const FRow* Worker = Known(*C.Root, TEXT("agents"), Agent);
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	if (!Worker) return C.Fail(TEXT("unknown_agent"));
	if (const FRow* Why = Obj(*Worker, TEXT("decision"))) C.Output = Clone(*Why);
	C.Output->SetStringField(TEXT("agent"), Agent);
	C.Output->SetStringField(TEXT("value"), Str(*Worker, TEXT("duty"), TEXT("idle")));
	for (const TCHAR* Field : {TEXT("ordinal"), TEXT("logical_at"), TEXT("arrives"), TEXT("due"), TEXT("stalled"), TEXT("held"), TEXT("retry_at")})
		if (const FValue V = Worker->TryGetField(Field)) C.Output->SetField(Field, V);
	return true;
}

static int64 DecisionDue(const FRow& Root, const FString& Name)
{
	const FRow* Worker = ScheduleOf(Root, Name) ? Find(Root, TEXT("agents"), Name) : nullptr;
	return !Worker || IsHeld(*Worker) || Asleep(Root, Name, *Worker) ? -1 : NotBefore(*Worker, Int(*Worker, TEXT("due")));
}

static bool NextDuty(FContext& C, const FRow& A)
{
	const FString Agent = Str(A, TEXT("agent"));
	if (C.bResolvedIntent)
	{
		// The order of the queue, its lines and the deadlines of other agents are private.
		if (AudienceRole(*C.Root, Agent, C.Issuer) != TEXT("member")) return C.Fail(TEXT("not_visible"));
		if (!ViewWork(C, A)) return false;
		const int64 Due = DecisionDue(*C.Root, Agent);
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("value"), Due);
		C.Output->SetBoolField(TEXT("more"), Due >= 0 && Due <= C.Now);
		return true;
	}
	if (!OptionalIds(A, {TEXT("agent")})) return C.Fail(TEXT("unknown_agent"));
	TellNextDuty(C, Agent);
	return true;
}

void TellNextDuty(FContext& C, const FString& Agent)
{
	const FRow* Wakes = Rows(*C.Root, TEXT("wakes"));
	const FString Name = Agent.IsEmpty() ? FirstWake(*C.Root) : Agent;
	const int64 Due = Name.IsEmpty() ? -1 : DecisionDue(*C.Root, Name);
	C.Output = MakeShared<FRow>();
	if (Due >= 0)
	{
		const FRow& Wake = *Find(*C.Root, TEXT("wakes"), Name);
		const FRow& Worker = *Find(*C.Root, TEXT("agents"), Name);
		C.Output->SetStringField(TEXT("agent"), Name);
		C.Output->SetStringField(TEXT("line"), Str(Wake, TEXT("line"), Name));
		for (const TCHAR* Field : {TEXT("generation"), TEXT("token"), TEXT("due")}) C.Output->SetNumberField(Field, Int(Worker, Field));
		if (Wake.HasField(TEXT("priority"))) C.Output->SetNumberField(TEXT("priority"), Int(Wake, TEXT("priority")));
	}
	C.Output->SetNumberField(TEXT("value"), Due);
	// Schedules that are over may still lie in an old world.
	int32 Count = Wakes ? Wakes->Values.Num() : 0;
	if (Wakes && IsOldWorld(*C.Root)) for (const auto& Pair : Wakes->Values) Count -= !ScheduleOf(*C.Root, FString(*Pair.Key));
	C.Output->SetNumberField(TEXT("count"), Count);
	C.Output->SetBoolField(TEXT("more"), Due >= 0 && Due <= C.Now);
	C.Output->SetNumberField(TEXT("overdue"), Due >= 0 ? FMath::Max<int64>(0, C.Now - Due) : 0);
}

bool RegisterAgents()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_register"), &ESG::Simulation::RegisterAgent, TEXT("host agent:id generation:count? profile:id? home:id? role:id? skill:int? wage:int? hired:bool? seed:int? version:count? order:ids? > agent:id generation:int token:int due:int version:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_agent"), &ESG::Simulation::ChangeAgent, TEXT("host agent:id generation:count? token:count? role:id? home:id? skill:int? wage:int? hired:bool? order:ids? position:object? retire:bool? > agent:id generation:int token:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_assign_duty"), &ESG::Simulation::Duty, TEXT("host agent:id generation:count? token:count? duty:id? post:id? duration:count? routine:any? shifts:array? step_ids:ids? order:ids? interrupt:bool? keep_schedule:bool? at:int? > agent:id generation:int token:int due:int duty:id post:text? logical_at:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_schedule"), &ESG::Simulation::Schedule, TEXT("host agent:id duration:count? minutes:number? pace:number? generation:count? token:count? due:int? until:int? priority:int? line:id? duty:id? post:id? routine:any? shifts:array? step_ids:ids? order:ids? wake_on:array? missed:replay|latest? interrupt:bool? > agent:id generation:int token:int due:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_next_duty"), &ESG::Simulation::NextDuty, TEXT("live agent:id? generation:count? revision:int? token:count? > value:int more:bool count:int? overdue:int? agent:id? generation:int? token:int? due:int? line:id? priority:int?"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_wake"), &ESG::Simulation::Wake, TEXT("host agent:id generation:count? cause:id? sequence:int? interrupt:bool? > value:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_explain"), &ESG::Simulation::Explain, TEXT("host ask agent:id > agent:id value:id source:id? choice:id? score:int? step:text? total:int? draw:int? alternative:id? alternative_score:int? reason:id? job:id? ordinal:int? logical_at:int? arrives:int? due:int?"));
	return true;
}
}
