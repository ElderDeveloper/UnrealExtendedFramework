// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorld.h"

namespace ESG::Scheduler
{
using namespace ESG::World;
static constexpr int64 LastTick = 9007199254740991LL;
static constexpr int32 MaxJobs = 1024;

static FRow& Rules(FContext& C) { return C.State(TEXT("rules")); }
static FRow& Jobs(FContext& C) { return Ensure(Rules(C), TEXT("jobs")); }
static FRow& Lines(FContext& C) { return Ensure(Rules(C), TEXT("lines")); }

static TSharedRef<FRow> JobView(const FRow& Job)
{
	auto View = Clone(Job);
	View->RemoveField(TEXT("plan"));
	View->RemoveField(TEXT("resolved_intent"));
	return View;
}

static int64 Time(FContext& C, const FString& Clock)
{
	if (Clock == TEXT("world")) return C.Now;
	const FRow* Calendar = Obj(Ensure(Rules(C), TEXT("calendars")), Clock);
	return Calendar ? Int(*Calendar, TEXT("cursor")) : -1;
}

static bool Matches(const FRow& Job, const FString& Line)
{
	return Str(Job, TEXT("line")) == Line && Str(Job, TEXT("status")) != TEXT("claim");
}

static int64 Count(FContext& C, const FString& Line)
{
	int64 Total = 0;
	for (const auto& Pair : Jobs(C).Values) if (Matches(*AsRow(Pair.Value), Line)) ++Total;
	return Total;
}

// A lane freed during a late wake begins the waiting job at its logical release,
// bounded below by the job's own admission. Paused work stays in its lane.
static bool Fill(FContext& C, const FString& Line, int64 Released)
{
	FRow& Meta = Ensure(Lines(C), Line);
	if (Bool(Meta, TEXT("paused"))) return true;
	int64 Free = Int(Meta, TEXT("lanes"));
	TArray<FString> Queue;
	FRow& Active = Jobs(C);
	for (const auto& Pair : Active.Values)
	{
		const FRow& J = *AsRow(Pair.Value);
		if (!Matches(J, Line)) continue;
		const FString Status = Str(J, TEXT("status"));
		if (Status == TEXT("running")) --Free;
		else if (Status == TEXT("waiting")) Queue.Add(Pair.Key);
	}
	Queue.Sort([&Active](const FString& A, const FString& B)
	{
		return Int(*Obj(Active, A), TEXT("sequence")) < Int(*Obj(Active, B), TEXT("sequence"));
	});
	for (const FString& Key : Queue)
	{
		if (Free-- <= 0) break;
		FRow& J = Ensure(Active, Key);
		const int64 Due = FMath::Max(Released, Int(J, TEXT("admitted"))) + Int(J, TEXT("duration"));
		if (Due > LastTick) return C.Fail(TEXT("time_overflow"));
		J.SetNumberField(TEXT("due"), Due);
		J.SetStringField(TEXT("status"), TEXT("running"));
	}
	return true;
}

static bool Schedule(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("job"));
	const FString Clock = Str(A, TEXT("clock"), TEXT("world"));
	const FString Line = Str(A, TEXT("line"), Clock);
	const int64 Now = Time(C, Clock);
	const int64 Generation = Positive(A, TEXT("generation"), 1);
	const int64 Duration = A.HasField(TEXT("due")) ? Int(A, TEXT("due"), -1) - Now : Int(A, TEXT("duration"), -1);
	const int64 Units = Positive(A, TEXT("units"), 1, 1000000);
	const int64 Interval = Positive(A, TEXT("interval"));
	FRow& Epochs = Ensure(Rules(C), TEXT("job_generations"));
	if (!Id(Key) || !Id(Line) || !Id(Clock) || Now < 0 || !Generation || Generation <= Int(Epochs, Key)
		|| Jobs(C).HasField(Key) || Duration < 0 || Duration > LastTick - Now || !Units || (Units > 1 && !Interval)
		|| (A.HasField(TEXT("duration")) && A.HasField(TEXT("due"))) || Arr(A, TEXT("actions")).IsEmpty() || Jobs(C).Values.Num() >= MaxJobs)
		return C.Fail(TEXT("invalid_job"));
	const FRow* Existing = Obj(Lines(C), Line);
	const int64 Capacity = Positive(A, TEXT("capacity"), Existing ? Int(*Existing, TEXT("capacity")) : MaxJobs, MaxJobs);
	const int64 Lanes = Positive(A, TEXT("lanes"), Existing ? Int(*Existing, TEXT("lanes")) : A.HasField(TEXT("line")) ? 1 : Capacity, Capacity);
	const int64 LineGeneration = Positive(A, TEXT("line_generation"), Existing ? Int(*Existing, TEXT("generation")) : 1);
	if (!Capacity || !Lanes || !LineGeneration || (Existing && (Int(*Existing, TEXT("capacity")) != Capacity ||
		Int(*Existing, TEXT("lanes")) != Lanes || Int(*Existing, TEXT("generation")) != LineGeneration || Str(*Existing, TEXT("clock")) != Clock)))
		return C.Fail(TEXT("line_conflict"));
	if (Count(C, Line) >= Capacity) return C.Fail(TEXT("line_full"));
	FRow& Meta = Ensure(Lines(C), Line);
	Meta.SetNumberField(TEXT("capacity"), Capacity);
	Meta.SetNumberField(TEXT("lanes"), Lanes);
	Meta.SetStringField(TEXT("clock"), Clock);
	Meta.SetNumberField(TEXT("generation"), LineGeneration);
	const int64 Sequence = Int(Rules(C), TEXT("enqueue")) + 1;
	if (Sequence > LastTick) return C.Fail(TEXT("sequence_overflow"));
	Rules(C).SetNumberField(TEXT("enqueue"), Sequence);
	Epochs.SetNumberField(Key, Generation);
	FRow& J = Ensure(Jobs(C), Key);
	J.SetObjectField(TEXT("plan"), Clone(A));
	// Keep authority outside the supplied plan. Older host jobs omit this flag.
	J.SetBoolField(TEXT("resolved_intent"), C.bResolvedIntent);
	J.SetStringField(TEXT("issuer"), C.Issuer);
	J.SetStringField(TEXT("job"), Key);
	J.SetStringField(TEXT("clock"), Clock);
	J.SetStringField(TEXT("line"), Line);
	J.SetStringField(TEXT("status"), TEXT("waiting"));
	J.SetNumberField(TEXT("admitted"), Now);
	J.SetNumberField(TEXT("duration"), Duration);
	J.SetNumberField(TEXT("priority"), Int(A, TEXT("priority")));
	J.SetNumberField(TEXT("sequence"), Sequence);
	J.SetNumberField(TEXT("generation"), Generation);
	J.SetNumberField(TEXT("units"), Units);
	J.SetNumberField(TEXT("interval"), Interval);
	if (!Fill(C, Line, Now) || !Steps(C, A, TEXT("reserve"))) return false;
	C.Output = JobView(J);
	return true;
}

static bool Earlier(const FRow& A, const FRow& B)
{
	for (const TCHAR* Field : {TEXT("due"), TEXT("priority")})
		if (Int(A, Field) != Int(B, Field)) return Int(A, Field) < Int(B, Field);
	const int32 Compared = Str(A, TEXT("line")).Compare(Str(B, TEXT("line")), ESearchCase::CaseSensitive);
	return Compared < 0 || (Compared == 0 && Int(A, TEXT("sequence")) < Int(B, TEXT("sequence")));
}

static const FRow* Next(FContext& C, const FString& Clock, int64 Through)
{
	const FRow* First = nullptr;
	for (const auto& Pair : Jobs(C).Values)
	{
		const FRow& J = *AsRow(Pair.Value);
		if (Str(J, TEXT("clock")) == Clock && Str(J, TEXT("status")) == TEXT("running") && Int(J, TEXT("due")) <= Through && (!First || Earlier(J, *First)))
			First = &J;
	}
	return First;
}

static bool Complete(FContext& C, const FString& Key, int64 At, bool Collect)
{
	FRow& J = Ensure(Jobs(C), Key);
	const FString Line = Str(J, TEXT("line"));
	const FRow& Plan = Ensure(J, TEXT("plan"));
	TGuardValue<FString> Issuer(C.Issuer, Str(J, TEXT("issuer")));
	TGuardValue<bool> Restriction(C.bResolvedIntent, C.bResolvedIntent || Bool(J, TEXT("resolved_intent")));
	TGuardValue<int64> TimeGuard(C.Now, At);
	if (Plan.HasField(TEXT("ready_when")))
	{
		FRow Query;
		Query.SetField(TEXT("when"), Plan.TryGetField(TEXT("ready_when")));
		if (!C.Run(TEXT("rule_evaluate"), Query)) return false;
		const FString Answer = Str(*C.Output, TEXT("answer"));
		if (Answer != TEXT("true"))
		{
			if (Collect) return C.Fail(TEXT("not_ready"));
			const int64 Attempts = Int(J, TEXT("retries"));
			const int64 Delay = Positive(Plan, TEXT("retry_after"));
			if (Delay && Attempts < Positive(Plan, TEXT("retries"), 0, 32))
			{
				if (Delay > LastTick - At) return C.Fail(TEXT("time_overflow"));
				J.SetNumberField(TEXT("retries"), Attempts + 1);
				J.SetNumberField(TEXT("due"), At + Delay);
				J.SetStringField(TEXT("reason"), Answer == TEXT("unknown") ? TEXT("unknown") : TEXT("blocked"));
				return true;
			}
			J.SetStringField(TEXT("status"), Bool(Plan, TEXT("claim")) ? TEXT("claim") : TEXT("ready"));
			J.SetStringField(TEXT("reason"), Answer == TEXT("unknown") ? TEXT("unknown") : TEXT("blocked"));
			C.Emit(TEXT("job_ready"), *JobView(J));
			return Fill(C, Line, At);
		}
	}
	if (!Steps(C, Plan, TEXT("actions"))) return false;
	const int64 Completed = Int(J, TEXT("completed")) + 1;
	J.SetNumberField(TEXT("completed"), Completed);
	J.RemoveField(TEXT("reason"));
	J.RemoveField(TEXT("retries"));
	FRow Event;
	Event.SetStringField(TEXT("job"), Key);
	Event.SetStringField(TEXT("line"), Line);
	Event.SetNumberField(TEXT("generation"), Int(J, TEXT("generation")));
	Event.SetNumberField(TEXT("unit"), Completed);
	Event.SetNumberField(TEXT("due"), Int(J, TEXT("due")));
	C.Emit(TEXT("job_finished"), Event);
	if (Completed == Int(J, TEXT("units"))) Jobs(C).RemoveField(Key);
	else
	{
		const int64 Interval = Int(J, TEXT("interval"));
		if (Collect)
		{
			J.SetStringField(TEXT("status"), TEXT("waiting"));
			J.SetNumberField(TEXT("duration"), Interval);
			J.SetNumberField(TEXT("admitted"), At);
		}
		else
		{
			if (Interval > LastTick - At) return C.Fail(TEXT("time_overflow"));
			J.SetNumberField(TEXT("due"), At + Interval);
		}
	}
	return Fill(C, Line, At);
}


static bool Drain(FContext& C, const FString& Clock, int64 Through, int64& Budget, FRow* Calendar = nullptr)
{
	const int64 Period = Calendar ? Int(*Calendar, TEXT("period")) : 0;
	while (Budget > 0)
	{
		const FRow* Job = Next(C, Clock, Through);
		const int64 EndDay = Period ? (Int(*Calendar, TEXT("day")) + 1) * Period : LastTick;
		if (Period && EndDay <= Through && (!Job || Int(*Job, TEXT("due")) > EndDay))
		{
			TGuardValue<int64> Stamp(C.Now, EndDay);
			Calendar->SetNumberField(TEXT("cursor"), EndDay);
			Calendar->SetNumberField(TEXT("day"), Int(*Calendar, TEXT("day")) + 1);
			C.Emit(TEXT("day_started"), *Calendar);
		}
		else if (Job)
		{
			const int64 Due = Int(*Job, TEXT("due"));
			const FString Key = Str(*Job, TEXT("job"));
			if (Calendar) Calendar->SetNumberField(TEXT("cursor"), Due);
			if (!Complete(C, Key, Due, false)) return false;
		}
		else break;
		--Budget;
	}
	return true;
}

static bool Wake(FContext& C, const FRow& A)
{
	const FString Clock = Str(A, TEXT("clock"), TEXT("world"));
	const int64 Through = Time(C, Clock);
	const int64 Limit = Positive(A, TEXT("limit"), 1, 32);
	if (Through < 0 || !Limit) return C.Fail(TEXT("invalid_wake"));
	int64 Budget = Limit;
	if (!Drain(C, Clock, Through, Budget)) return false;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("count"), Limit - Budget);
	C.Output->SetBoolField(TEXT("more"), Next(C, Clock, Through) != nullptr);
	return true;
}

static bool CalendarAdvance(FContext& C, const FRow& A)
{
	const FString Clock = Str(A, TEXT("clock"));
	if (!Id(Clock) || Clock == TEXT("world")) return C.Fail(TEXT("invalid_clock"));
	FRow& Calendar = Ensure(Ensure(Rules(C), TEXT("calendars")), Clock);
	const int64 Cursor = Int(Calendar, TEXT("cursor"));
	const int64 Revision = Int(Calendar, TEXT("revision"));
	if (Int(A, TEXT("revision")) != Revision || Int(A, TEXT("from"), Cursor) != Cursor) return C.Fail(TEXT("stale_calendar"));
	const int64 Period = Int(A, TEXT("period"), Int(Calendar, TEXT("period")));
	if (Period < 0 || Period > MAX_int32 || (Revision && Period != Int(Calendar, TEXT("period")))) return C.Fail(TEXT("invalid_period"));
	Calendar.SetStringField(TEXT("clock"), Clock);
	Calendar.SetNumberField(TEXT("period"), Period);
	const bool Trusted = A.HasField(TEXT("sample"));
	if (Trusted == A.HasField(TEXT("to")) || (Revision && Bool(Calendar, TEXT("trusted")) != Trusted)) return C.Fail(TEXT("invalid_advance"));
	Calendar.SetBoolField(TEXT("trusted"), Trusted);
	const int64 End = Int(A, Trusted ? TEXT("sample") : TEXT("to"), -1);
	if (End < 0) return C.Fail(TEXT("invalid_boundary"));
	int64 Target = End;
	if (Calendar.HasField(TEXT("target")))
	{
		if (Int(Calendar, TEXT("requested")) != End) return C.Fail(TEXT("advance_in_progress"));
		Target = Int(Calendar, TEXT("target"));
	}
	else if (Trusted)
	{
		const int64 Sample = Int(Calendar, TEXT("sample"), End);
		const int64 Delta = FMath::Max<int64>(0, End - Sample);
		const int64 Cap = Positive(A, TEXT("cap"), Int(Calendar, TEXT("cap"), MAX_int32));
		if (!Cap || (Revision && Cap != Int(Calendar, TEXT("cap")))) return C.Fail(TEXT("invalid_cap"));
		Calendar.SetNumberField(TEXT("cap"), Cap);
		Calendar.SetNumberField(TEXT("sample"), FMath::Max(Sample, End));
		Calendar.SetNumberField(TEXT("waived"), FMath::Max<int64>(0, Delta - Cap));
		Target = Cursor + FMath::Min(Cap, Delta);
	}
	const int64 Limit = Positive(A, TEXT("limit"), 16, 32);
	if (!Limit || Target < Cursor || Target > LastTick) return C.Fail(TEXT("invalid_advance"));
	int64 Budget = Limit;
	if (!Drain(C, Clock, Target, Budget, &Calendar)) return false;
	const bool More = Next(C, Clock, Target) != nullptr || (Period && (Int(Calendar, TEXT("day")) + 1) * Period <= Target);
	if (More)
	{
		Calendar.SetNumberField(TEXT("target"), Target);
		Calendar.SetNumberField(TEXT("requested"), End);
	}
	else
	{
		Calendar.SetNumberField(TEXT("cursor"), Target);
		Calendar.RemoveField(TEXT("target"));
		Calendar.RemoveField(TEXT("requested"));
	}
	Calendar.SetNumberField(TEXT("revision"), Revision + 1);
	C.Output = Clone(Calendar);
	C.Output->SetBoolField(TEXT("more"), More);
	C.Output->SetNumberField(TEXT("count"), Limit - Budget);
	return true;
}

static bool Control(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("job"));
	const FString Op = C.Operation;
	const FRow* Prior = Obj(Jobs(C), Key);
	const bool ByLine = Op == TEXT("rule_pause") || Op == TEXT("rule_resume");
	if (!ByLine && !Prior) return C.Fail(TEXT("missing_job"));
	const FString Line = ByLine ? Str(A, TEXT("line")) : Str(*Prior, TEXT("line"));
	if (!Obj(Lines(C), Line)) return C.Fail(TEXT("missing_line"));
	FRow& Meta = Ensure(Lines(C), Line);
	const FString Clock = Str(Meta, TEXT("clock"));
	const int64 Now = Time(C, Clock);
	if (Int(A, TEXT("line_generation"), Int(Meta, TEXT("generation"))) != Int(Meta, TEXT("generation"))) return C.Fail(TEXT("stale_line"));
	if (Op != TEXT("rule_collect"))
	{
		int64 Budget = 32;
		if (!Drain(C, Clock, Now, Budget)) return false;
		if (Next(C, Clock, Now)) return C.Fail(TEXT("drain_first"));
	}
	if (ByLine)
	{
		const bool Pause = Op == TEXT("rule_pause");
		if (Bool(Meta, TEXT("paused")) == Pause) return C.Fail(TEXT("unchanged_line"));
		Meta.SetBoolField(TEXT("paused"), Pause);
		for (const auto& Pair : Jobs(C).Values)
		{
			FRow& J = *Pair.Value->AsObject();
			if (!Matches(J, Line) || Str(J, TEXT("status")) != (Pause ? TEXT("running") : TEXT("paused"))) continue;
			if (Pause)
			{
				J.SetNumberField(TEXT("remaining"), Int(J, TEXT("due")) - Now);
				J.SetStringField(TEXT("status"), TEXT("paused"));
			}
			else
			{
				if (Int(J, TEXT("remaining")) > LastTick - Now) return C.Fail(TEXT("time_overflow"));
				J.SetNumberField(TEXT("due"), Now + Int(J, TEXT("remaining")));
				J.SetStringField(TEXT("status"), TEXT("running"));
				J.RemoveField(TEXT("remaining"));
			}
		}
		if (!Fill(C, Line, Now)) return false;
		C.Output = Clone(Meta);
		return true;
	}
	if (!Obj(Jobs(C), Key))
	{
		// A completion at the control boundary wins. Preserve its transaction.
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("status"), TEXT("finished"));
		return true;
	}
	FRow& J = Ensure(Jobs(C), Key);
	const FString Status = Str(J, TEXT("status"));
	if (Int(A, TEXT("generation"), 1) != Int(J, TEXT("generation")) || Int(A, TEXT("completed"), Int(J, TEXT("completed"))) != Int(J, TEXT("completed")))
		return C.Fail(TEXT("stale_job"));
	TGuardValue<bool> Restriction(C.bResolvedIntent, C.bResolvedIntent || Bool(J, TEXT("resolved_intent")));
	if (Op == TEXT("rule_collect"))
	{
		if ((Status != TEXT("ready") && Status != TEXT("claim")) || Str(J, TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("not_collectible"));
		return Complete(C, Key, Now, true);
	}
	if (Op == TEXT("rule_hurry"))
	{
		const int64 Amount = Positive(A, TEXT("amount"));
		if (Status != TEXT("running") || !Amount || Amount > Int(J, TEXT("due")) - Now) return C.Fail(TEXT("invalid_hurry"));
		if (!Steps(C, A, TEXT("price"))) return false;
		J.SetNumberField(TEXT("due"), Int(J, TEXT("due")) - Amount);
		C.Output = JobView(J);
		return true;
	}
	if (Status == TEXT("ready") || Status == TEXT("claim")) return C.Fail(TEXT("already_earned"));
	TGuardValue<FString> Issuer(C.Issuer, Str(J, TEXT("issuer")));
	TGuardValue<int64> Boundary(C.Now, Now);
	if (!Steps(C, Ensure(J, TEXT("plan")), TEXT("if_cancelled"))) return false;
	C.Emit(TEXT("job_cancelled"), *JobView(J));
	Jobs(C).RemoveField(Key);
	return Fill(C, Line, Now);
}

static bool Inspect(FContext& C, const FRow& A)
{
	const FRow* Row = nullptr;
	if (A.HasField(TEXT("job"))) Row = Obj(Jobs(C), Str(A, TEXT("job")));
	else if (A.HasField(TEXT("clock"))) Row = Obj(Ensure(Rules(C), TEXT("calendars")), Str(A, TEXT("clock")));
	else Row = Obj(Lines(C), Str(A, TEXT("line")));
	if (!Row) return C.Fail(TEXT("unknown_schedule"));
	C.Output = A.HasField(TEXT("job")) ? JobView(*Row) : Clone(*Row);
	if (A.HasField(TEXT("line"))) C.Output->SetNumberField(TEXT("count"), Count(C, Str(A, TEXT("line"))));
	return true;
}

static bool Handle(FContext& C, const FRow& A)
{
	if (C.Operation == TEXT("rule_line")) return Inspect(C, A);
	// Prevent a provider from cancelling the job that is currently settling.
	FRow& State = Rules(C);
	if (State.HasField(TEXT("scheduling"))) return C.Fail(TEXT("recursive_schedule"));
	State.SetBoolField(TEXT("scheduling"), true);
	bool Accepted = false;
	if (C.Operation == TEXT("rule_schedule") || C.Operation == TEXT("rule_later")) Accepted = Schedule(C, A);
	else if (C.Operation == TEXT("rule_wake")) Accepted = Wake(C, A);
	else if (C.Operation == TEXT("rule_calendar")) Accepted = CalendarAdvance(C, A);
	else Accepted = Control(C, A);
	State.RemoveField(TEXT("scheduling"));
	return Accepted;
}
}
void RegisterESGScheduler()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_schedule"), &ESG::Scheduler::Handle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_later"), &ESG::Scheduler::Handle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_wake"), &ESG::Scheduler::Handle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_cancel"), &ESG::Scheduler::Handle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_pause"), &ESG::Scheduler::Handle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_resume"), &ESG::Scheduler::Handle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_hurry"), &ESG::Scheduler::Handle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_collect"), &ESG::Scheduler::Handle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_calendar"), &ESG::Scheduler::Handle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_line"), &ESG::Scheduler::Handle);
}
