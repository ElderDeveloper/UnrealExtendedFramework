// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorld.h"
#include "ESGDay.h"
#include "ESGEconomy.h"
#include "ESGTriggers.h"
#include "ESGValidation.h"
#include "ESGWakePage.h"

namespace ESG::Scheduler
{
using namespace ESG::World;
static constexpr int64 LastTick = 9007199254740991LL;
static constexpr int32 MaxJobs = 1024;
// How often triggers have caused each other before they put up a job that is due at once.
static const TCHAR* Chained = TEXT("~chain");

static FRow& Rules(FContext& C) { return C.State(TEXT("rules")); }
static FRow& Jobs(FContext& C) { return Ensure(Rules(C), TEXT("jobs")); }
static FRow& Lines(FContext& C) { return Ensure(Rules(C), TEXT("lines")); }

/** Remove a finished job. Its generation stays known until the host forgets old work. */
static void Finish(FContext& C, const FString& Key)
{
	const FRow* J = Obj(Jobs(C), Key);
	auto Ended = MakeShared<FRow>();
	Ended->SetNumberField(TEXT("generation"), J ? Int(*J, TEXT("generation")) : 0);
	Ended->SetNumberField(TEXT("closed_at"), C.Now);
	Ensure(Rules(C), TEXT("job_generations")).SetObjectField(Key, Ended);
	Jobs(C).RemoveField(Key);
}

static TSharedRef<FRow> JobView(const FRow& Job)
{
	auto View = Clone(Job);
	for (const TCHAR* Field : {TEXT("plan"), TEXT("resolved_intent"), TEXT("planned"), Chained}) View->RemoveField(Field);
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
		else if (Status == TEXT("waiting")) Queue.Add(FString(*Pair.Key));
	}
	Queue.Sort([&Active](const FString& A, const FString& B)
	{
		return Int(*Obj(Active, A), TEXT("sequence")) < Int(*Obj(Active, B), TEXT("sequence"));
	});
	for (const FString& Key : Queue)
	{
		if (Free-- <= 0) break;
		FRow& J = Ensure(Active, Key);
		// A job that was planned for as long as possible may have waited in a queue. The last tick is late enough for it.
		J.SetNumberField(TEXT("due"), FMath::Min(LastTick, FMath::Max(Released, Int(J, TEXT("admitted"))) + Int(J, TEXT("duration"))));
		J.SetStringField(TEXT("status"), TEXT("running"));
	}
	return true;
}

/** Work that comes at an hour of the day keeps the day of its next turn. The clock says when that is. */
static void Follow(FRow& J, int64 Days)
{
	J.SetNumberField(TEXT("day"), Int(J, TEXT("day")) + Days);
}
static void SetHour(const FContext& C, FRow& J)
{
	const Day::FClock Days = Day::Read(*C.Root);
	J.SetNumberField(TEXT("due"), Days.When(Int(J, TEXT("day")), Num(*Obj(J, TEXT("plan")), TEXT("hour"))));
	J.SetNumberField(TEXT("interval"), Days.Length);
}
/** The host has moved the days or changed their length. */
void MoveDays(FContext& C)
{
	const FRow* State = Obj(*C.Root, TEXT("rules"));
	const FRow* Active = State ? Obj(*State, TEXT("jobs")) : nullptr;
	if (!Active) return;
	for (const FString& Key : SortedKeys(*Active))
		if (const FRow& Known = *Obj(Jobs(C), Key); Known.HasField(TEXT("day")) && !Known.HasField(TEXT("planned"))) SetHour(C, Ensure(Jobs(C), Key));
}

static bool Schedule(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("job"));
	const FString Clock = Str(A, TEXT("clock"), TEXT("world"));
	const FString Line = Str(A, TEXT("line"), Clock);
	const int64 Now = Time(C, Clock);
	const int64 Generation = Positive(A, TEXT("generation"), 1);
	// "hour" stands for every day at this hour.
	const bool bDaily = A.HasField(TEXT("hour"));
	const Day::FClock Days = Day::Read(*C.Root);
	const int64 First = bDaily ? Day::NextDay(Days, Num(A, TEXT("hour")), C.Now) : 0;
	const int64 Duration = bDaily ? Days.When(First, Num(A, TEXT("hour"))) - Now : A.HasField(TEXT("due")) ? Int(A, TEXT("due"), -1) - Now : Int(A, TEXT("duration"), -1);
	const int64 Units = Positive(A, TEXT("units"), 1, 1000000);
	const int64 Interval = bDaily ? Days.Length : Positive(A, TEXT("interval"), 0, LastTick);
	const FString Missed = Str(A, TEXT("missed"), TEXT("replay")), Anchor = Str(A, TEXT("anchor"), TEXT("cadence"));
	if (!OptionalIds(A, {TEXT("line"), TEXT("clock"), TEXT("missed"), TEXT("anchor")}) || !OptionalFields(A, EJson::Boolean, {TEXT("claim")}) ||
		!OptionalFields(A, EJson::Array, {TEXT("reserve"), TEXT("if_cancelled")}) || !OptionalIntegers(A, {TEXT("priority")}, MIN_int32, MAX_int32) ||
		!OptionalIntegers(A, {TEXT("retry_after")}, 1) || !OptionalIntegers(A, {TEXT("retries")}, 0, 32) ||
		(Missed != TEXT("replay") && Missed != TEXT("latest") && Missed != TEXT("skip")) ||
		(Anchor != TEXT("cadence") && Anchor != TEXT("completion")) || (Anchor == TEXT("completion") && Missed != TEXT("replay")) ||
		!OptionalIntegers(A, {TEXT("catch_up")}, 0, MAX_int32) || (A.HasField(TEXT("catch_up")) && (A.HasField(TEXT("missed")) || Anchor == TEXT("completion"))) ||
		(bDaily && (!A.HasTypedField<EJson::Number>(TEXT("hour")) || Num(A, TEXT("hour"), -1) < 0 || Num(A, TEXT("hour")) >= 24 || Clock != TEXT("world") ||
			A.HasField(TEXT("due")) || A.HasField(TEXT("duration")) || A.HasField(TEXT("interval")) || Anchor == TEXT("completion"))))
		return C.Fail(TEXT("invalid_job"));
	FRow& Epochs = Ensure(Rules(C), TEXT("job_generations"));
	const FRow* Ended = Obj(Epochs, Key);
	if (!Id(Key) || !Id(Line) || !Id(Clock) || Now < 0 || !Generation || Generation <= (Ended ? Int(*Ended, TEXT("generation")) : Int(Epochs, Key))
		|| Jobs(C).HasField(Key) || Duration < 0 || Duration > LastTick - Now || !Units || (Units > 1 && !Interval)
		|| (A.HasField(TEXT("duration")) && A.HasField(TEXT("due"))) || Arr(A, TEXT("actions")).IsEmpty() || Jobs(C).Values.Num() >= MaxJobs)
		return C.Fail(TEXT("invalid_job"));
	// They could never run later.
	if (Arr(A, TEXT("actions")).Num() > 64 || Arr(A, TEXT("if_cancelled")).Num() > 64) return C.Fail(TEXT("step_limit"));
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
	Meta.SetNumberField(TEXT("used_at"), C.Now);
	// Named lanes are a definition. They outlast the jobs, until the host closes the line.
	if (A.HasField(TEXT("lanes")) || A.HasField(TEXT("capacity")) || A.HasField(TEXT("line_generation"))) Meta.SetBoolField(TEXT("declared"), true);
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
	if (bDaily) J.SetNumberField(TEXT("day"), First);
	if (C.Chain > 0 && !Duration) J.SetNumberField(Chained, C.Chain);
	if (!Fill(C, Line, Now) || !Steps(C, A, TEXT("reserve"))) return false;
	C.Output = JobView(*Obj(Jobs(C), Key));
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

// Work that is due but cannot be delivered keeps the reason and either its lane's end or a claim. It never
// holds the clock of another job.
static bool Hold(FContext& C, const FString& Key, const FString& Reason, int64 At)
{
	FRow& J = Ensure(Jobs(C), Key);
	const FRow& Plan = *Obj(J, TEXT("plan"));
	const FString Line = Str(J, TEXT("line"));
	const int64 Attempts = Int(J, TEXT("retries"));
	const int64 Delay = Positive(Plan, TEXT("retry_after"), 0, LastTick);
	J.SetStringField(TEXT("reason"), Id(Reason) ? Reason : FString(TEXT("refused")));
	if (Delay && Delay <= LastTick - At && Attempts < Positive(Plan, TEXT("retries"), 0, 32))
	{
		J.SetNumberField(TEXT("retries"), Attempts + 1);
		// The next occurrence counts from the time that was planned, not from the last try.
		if (!J.HasField(TEXT("planned"))) J.SetNumberField(TEXT("planned"), At);
		J.SetNumberField(TEXT("due"), At + Delay);
		return true;
	}
	J.SetStringField(TEXT("status"), Bool(Plan, TEXT("claim")) ? TEXT("claim") : TEXT("ready"));
	C.Emit(TEXT("job_ready"), *JobView(J));
	return Fill(C, Line, At);
}

/** Through is the tick up to which this wake settles. bAlone says that the plan has done hardly anything yet. Behind other
 * work a lack of calls or events is a matter of the plan, and the job is left as it is. */
static bool Complete(FContext& C, const FString& Key, int64 At, int64 Through, bool Collect, bool bAlone)
{
	// Hold the plan itself. Its actions may schedule more work, which moves the rows around it.
	const auto Held = Obj(Jobs(C), Key)->TryGetField(TEXT("plan"))->AsObject();
	const FRow& Plan = *Held;
	const FRow& Known = *Obj(Jobs(C), Key);
	const FString Line = Str(Known, TEXT("line"));
	const int64 Generation = Int(Known, TEXT("generation")), Done = Int(Known, TEXT("completed")), Planned = Int(Known, TEXT("planned"), At);
	// The steps run for whom the job was planned and with the rights of whoever planned it. Who wakes, pauses or collects it
	// only says when. What the plan of a guest has put up keeps the limits of a guest.
	TGuardValue<FString> Issuer(C.Issuer, Str(Known, TEXT("issuer")));
	TGuardValue<bool> Rights(C.bResolvedIntent, Bool(Known, TEXT("resolved_intent")));
	// Features count in world time. A calendar has ticks of its own, which its events name beside it.
	const FString OnClock = Str(Known, TEXT("clock"));
	const bool bWorld = OnClock == TEXT("world");
	TGuardValue<int64> TimeGuard(C.Now, bWorld ? At : C.Now);
	TGuardValue<FString> ClockGuard(C.Clock, bWorld ? FString() : OnClock);
	TGuardValue<int64> TickGuard(C.Tick, At);
	// The same unit draws the same numbers, whichever wake delivers it and wherever that stands in its plan. A job that comes
	// again under its name has another place in the queue and with it other luck.
	TGuardValue<FString> Occurrence(C.Request, FString::Printf(TEXT("job|%s|%lld|%lld"), *Key, Int(Known, TEXT("sequence")), Done));
	TGuardValue<uint32> Draws(C.Slot, 2166136261u);
	// No time has passed since a trigger has put it up, so it is still the same round.
	TGuardValue<int64> Round(C.Chain, At == Int(Known, TEXT("admitted")) ? Int(Known, Chained) : 0);
	// After a long sleep several occurrences are due at once. Only one of them is late, the others were missed.
	const FString Missed = Str(Plan, TEXT("missed"), TEXT("replay"));
	// So many of them are made up for: all, the latest one, none, or a number.
	const int64 Kept = Plan.HasField(TEXT("catch_up")) ? Int(Plan, TEXT("catch_up")) : Missed == TEXT("replay") ? LastTick : int64(Missed == TEXT("latest"));
	const int64 Interval = Int(Known, TEXT("interval"));
	// The host may have moved the days on. Then all the missed hours fall on one moment, and only the days tell how many.
	const bool bDaily = Known.HasField(TEXT("day"));
	const int64 Late = Interval <= 0 ? 0 : bDaily ? Day::NextDay(Day::Read(*C.Root), Num(Plan, TEXT("hour")), Through) - 1 - Int(Known, TEXT("day")) : (Through - Planned) / Interval;
	if (Kept < LastTick && !Collect && Late > 0)
	{
		const int64 Left = Int(Known, TEXT("units")) - Done, Due = Late + 1;
		if (const int64 Passed = FMath::Min(Left, Due) - Kept; Passed > 0)
		{
			FRow& J = Ensure(Jobs(C), Key);
			FRow Skip;
			Skip.SetStringField(TEXT("job"), Key);
			Skip.SetNumberField(TEXT("generation"), Generation);
			Skip.SetNumberField(TEXT("from"), Planned);
			Skip.SetNumberField(TEXT("to"), FMath::Min(Through, Planned + (Passed - 1) * Interval));
			Skip.SetNumberField(TEXT("count"), Passed);
			C.Emit(TEXT("job_skipped"), Skip);
			J.SetNumberField(TEXT("completed"), Done + Passed);
			J.SetNumberField(TEXT("skipped"), Int(J, TEXT("skipped")) + Passed);
			J.SetNumberField(TEXT("due"), Planned + Passed * Interval);
			if (J.HasField(TEXT("day"))) { Follow(J, Passed); SetHour(C, J); }
			// The tries belonged to an occurrence that is over.
			for (const TCHAR* Field : {TEXT("planned"), TEXT("retries"), TEXT("reason")}) J.RemoveField(Field);
			if (Passed < Left) return C.Error.IsEmpty();
			Finish(C, Key);
			return C.Error.IsEmpty() && Fill(C, Line, At);
		}
	}
	// A condition or a step that is broken holds back its own job, never the clock.
	auto PutAside = [&](const FString& Reason)
	{
		if (Collect || IsNotNow(Reason, bAlone)) return C.Fail(Reason);
		const int64 Tries = Positive(Plan, TEXT("retry_after"), 0, LastTick) ? Positive(Plan, TEXT("retries"), 0, 32) : 0;
		if (Str(Plan, TEXT("if_refused")) != TEXT("skip") || !Interval || Int(Known, TEXT("retries")) < Tries) return Hold(C, Key, Reason, At);
		// This time was not possible. The next one comes as planned.
		FRow& J = Ensure(Jobs(C), Key);
		FRow Skip;
		Skip.SetStringField(TEXT("job"), Key);
		Skip.SetNumberField(TEXT("generation"), Generation);
		Skip.SetNumberField(TEXT("from"), Planned);
		Skip.SetNumberField(TEXT("to"), Planned);
		Skip.SetNumberField(TEXT("count"), 1);
		Skip.SetStringField(TEXT("reason"), Reason);
		C.Emit(TEXT("job_skipped"), Skip);
		J.SetNumberField(TEXT("completed"), Done + 1);
		J.SetNumberField(TEXT("skipped"), Int(J, TEXT("skipped")) + 1);
		J.SetNumberField(TEXT("due"), FMath::Min(LastTick, Planned + Interval));
		if (J.HasField(TEXT("day"))) { Follow(J, 1); SetHour(C, J); }
		for (const TCHAR* Field : {TEXT("planned"), TEXT("retries"), TEXT("reason")}) J.RemoveField(Field);
		if (Done + 1 >= Int(J, TEXT("units"))) Finish(C, Key);
		return C.Error.IsEmpty() && Fill(C, Line, At);
	};
	FString Refusal;
	if (Plan.HasField(TEXT("ready_when")))
	{
		FRow Query;
		Query.SetField(TEXT("when"), Plan.TryGetField(TEXT("ready_when")));
		FString Answer;
		if (!C.Attempt([&]{ if (!C.Run(TEXT("rule_evaluate"), Query)) return false; Answer = Str(*C.Output, TEXT("answer")); return true; }, Refusal)) return PutAside(Refusal);
		if (Answer != TEXT("true")) return PutAside(Collect ? TEXT("not_ready") : Answer == TEXT("unknown") ? TEXT("unknown") : TEXT("blocked"));
	}
	const bool bDone = C.Attempt([&]
	{
		if (!Steps(C, Plan, TEXT("actions"))) return false;
		C.Settled(C.Chain);
		FRow& J = Ensure(Jobs(C), Key);
		const int64 Total = Int(J, TEXT("units"));
		const int64 Completed = Done + 1;
		J.SetNumberField(TEXT("completed"), Completed);
		for (const TCHAR* Field : {TEXT("planned"), TEXT("retries"), TEXT("reason")}) J.RemoveField(Field);
		// The report is part of the work. Steps that leave no room for it are too many themselves.
		FRow Event;
		Event.SetStringField(TEXT("job"), Key);
		Event.SetStringField(TEXT("line"), Line);
		Event.SetNumberField(TEXT("generation"), Generation);
		Event.SetNumberField(TEXT("unit"), Completed);
		Event.SetNumberField(TEXT("due"), Int(J, TEXT("due")));
		C.Emit(TEXT("job_finished"), Event);
		if (Completed < Total && Collect)
		{
			J.SetStringField(TEXT("status"), TEXT("waiting"));
			J.SetNumberField(TEXT("duration"), Int(J, TEXT("interval")));
			J.SetNumberField(TEXT("admitted"), At);
		}
		else if (Completed < Total)
		{
			const int64 Every = Int(J, TEXT("interval"));
			const int64 From = Str(Plan, TEXT("anchor")) == TEXT("completion") ? FMath::Max(At, Through) : Planned;
			J.SetNumberField(TEXT("due"), FMath::Min(LastTick, From + Every));
			if (J.HasField(TEXT("day"))) { Follow(J, 1); SetHour(C, J); }
		}
		if (Completed >= Total) Finish(C, Key);
		return C.Error.IsEmpty() && Fill(C, Line, At);
	}, Refusal);
	return bDone || PutAside(Refusal);
}

static FRow& CalendarOf(FContext& C, const FString& Clock) { return Ensure(Ensure(Rules(C), TEXT("calendars")), Clock); }

/** Settle what is due on one clock, for a calendar the days too. The one that has to wait stays as it is. */
static bool Drain(FWakePage& Page, const FString& Clock, int64 Through, bool bCalendar = false)
{
	FContext& C = Page.C;
	const int64 Period = bCalendar ? Int(CalendarOf(C, Clock), TEXT("period")) : 0;
	while (Page.Left())
	{
		const FRow* Job = Next(C, Clock, Through);
		const int64 Due = Job ? Int(*Job, TEXT("due")) : LastTick, EndDay = Period ? (Int(CalendarOf(C, Clock), TEXT("day")) + 1) * Period : LastTick;
		const bool bDay = Period && EndDay <= Through && (!Job || Due > EndDay);
		const FString Key = Job ? Str(*Job, TEXT("job")) : FString();
		if (!Job && !bDay) break;
		Page.Do([&]
		{
			if (bCalendar) CalendarOf(C, Clock).SetNumberField(TEXT("cursor"), bDay ? EndDay : Due);
			if (!bDay) return Complete(C, Key, Due, Through, false, Page.bAlone);
			FRow& Calendar = CalendarOf(C, Clock);
			TGuardValue<FString> ClockGuard(C.Clock, Clock);
			TGuardValue<int64> TickGuard(C.Tick, EndDay);
			Calendar.SetNumberField(TEXT("day"), Int(Calendar, TEXT("day")) + 1);
			C.Emit(TEXT("day_started"), Calendar);
			return C.Error.IsEmpty();
		});
	}
	return C.Error.IsEmpty();
}

int64 NextWake(const FJsonObject& Root, int64 Now);
static bool Wake(FContext& C, const FRow& A)
{
	const FString Clock = Str(A, TEXT("clock"), TEXT("world"));
	const int64 Through = Time(C, Clock);
	const int64 Limit = Positive(A, TEXT("limit"), 1, 32);
	if (Through < 0 || !Limit || !OptionalIds(A, {TEXT("clock")})) return C.Fail(TEXT("invalid_wake"));
	// No plan of this wake may wake again. Jobs protect themselves from their own actions, offers and triggers may
	// pause, cancel and hurry them.
	if (Rules(C).HasField(TEXT("waking"))) return C.Fail(TEXT("recursive_schedule"));
	FWakePage Page(C, Limit);
	Rules(C).SetBoolField(TEXT("waking"), true);
	Rules(C).SetBoolField(TEXT("scheduling"), true);
	if (!Drain(Page, Clock, Through)) return false;
	Rules(C).RemoveField(TEXT("scheduling"));
	// Offers expire on the world clock. Give their reservations back after the jobs of this page.
	const bool bOffers = Clock == TEXT("world") && !C.bResolvedIntent;
	if (bOffers && Page.Left() && !Economy::ExpireDue(Page, Through)) return false;
	if (bOffers && Page.Left() && !Triggers::React(Page)) return false;
	Rules(C).RemoveField(TEXT("waking"));
	const int64 Done = Limit - Page.Budget;
	// Another page would find the same, so whoever repeats has to wake the effects.
	const bool bStuck = !Done && Page.EffectsFirst();
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("count"), Done);
	C.Output->SetBoolField(TEXT("more"), !bStuck && (Next(C, Clock, Through) != nullptr ||
		(bOffers && NextWake(*C.Root, Through) >= 0 && NextWake(*C.Root, Through) <= Through)));
	if (!Page.Over.IsEmpty()) C.Output->SetStringField(TEXT("reason"), Page.EffectsFirst() ? FString(TEXT("alarm_first")) : Page.Over);
	return true;
}

// The earliest running deadline of a clock, or -1.
static int64 Earliest(const FRow& Root, const FString& Clock)
{
	const FRow* State = Obj(Root, TEXT("rules"));
	const FRow* Active = State ? Obj(*State, TEXT("jobs")) : nullptr;
	int64 First = -1;
	if (Active)
		for (const auto& Pair : Active->Values)
		{
			const FRow& J = *AsRow(Pair.Value);
			if (Str(J, TEXT("status")) != TEXT("running") || Str(J, TEXT("clock")) != Clock) continue;
			const int64 Due = Int(J, TEXT("due"));
			if (First < 0 || Due < First) First = Due;
		}
	return First;
}

int64 NextWake(const FJsonObject& Root, int64 Now)
{
	int64 First = -1;
	for (const int64 Due : {Earliest(Root, TEXT("world")), Economy::NextExpiry(Root), Triggers::NextDue(Root, Now)})
		if (Due >= 0 && (First < 0 || Due < First)) First = Due;
	return First;
}

static bool Alarm(FContext& C, const FRow& A)
{
	const FString Clock = Str(A, TEXT("clock"), TEXT("world"));
	if (!Id(Clock) || !OptionalIds(A, {TEXT("clock")})) return C.Fail(TEXT("invalid_clock"));
	const int64 Due = Clock == TEXT("world") ? NextWake(*C.Root, C.Now) : Earliest(*C.Root, Clock);
	// Nothing planned is an unknown time, never zero.
	if (Due >= 0) C.Output->SetNumberField(TEXT("value"), Due);
	int64 Held = 0;
	const FRow* State = Obj(*C.Root, TEXT("rules"));
	if (const FRow* Active = State ? Obj(*State, TEXT("jobs")) : nullptr)
		for (const auto& Pair : Active->Values)
			if (const FString Status = Str(*AsRow(Pair.Value), TEXT("status")); Str(*AsRow(Pair.Value), TEXT("clock")) == Clock &&
				(Status == TEXT("ready") || Status == TEXT("claim"))) ++Held;
	C.Output->SetNumberField(TEXT("held"), Held);
	return true;
}

static bool CalendarAdvance(FContext& C, const FRow& A)
{
	const FString Clock = Str(A, TEXT("clock"));
	if (!Id(Clock) || Clock == TEXT("world")) return C.Fail(TEXT("invalid_clock"));
	FRow& Calendar = CalendarOf(C, Clock);
	const int64 Cursor = Int(Calendar, TEXT("cursor"));
	const int64 Revision = Int(Calendar, TEXT("revision"));
	if (Int(A, TEXT("revision")) != Revision || Int(A, TEXT("from"), Cursor) != Cursor) return C.Fail(TEXT("stale_calendar"));
	const int64 Period = Int(A, TEXT("period"), Int(Calendar, TEXT("period")));
	if (Period < 0 || Period > LastTick || (Revision && Period != Int(Calendar, TEXT("period")))) return C.Fail(TEXT("invalid_period"));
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
		const int64 Cap = Positive(A, TEXT("cap"), Int(Calendar, TEXT("cap"), LastTick), LastTick);
		if (!Cap || (Revision && Cap != Int(Calendar, TEXT("cap")))) return C.Fail(TEXT("invalid_cap"));
		Calendar.SetNumberField(TEXT("cap"), Cap);
		Calendar.SetNumberField(TEXT("sample"), FMath::Max(Sample, End));
		Calendar.SetNumberField(TEXT("waived"), FMath::Max<int64>(0, Delta - Cap));
		Target = Cursor + FMath::Min(Cap, Delta);
	}
	const int64 Limit = Positive(A, TEXT("limit"), 16, 32);
	if (!Limit || Target < Cursor || Target > LastTick) return C.Fail(TEXT("invalid_advance"));
	FWakePage Page(C, Limit);
	if (!Drain(Page, Clock, Target, true)) return false;
	// Effects of this scope are due before the first job. Nothing has changed, so the same advance may come again.
	if (Page.Budget == Limit && Page.EffectsFirst()) return C.Fail(TEXT("alarm_first"));
	FRow& After = CalendarOf(C, Clock);
	const bool More = Next(C, Clock, Target) != nullptr || (Period && (Int(After, TEXT("day")) + 1) * Period <= Target);
	if (More)
	{
		After.SetNumberField(TEXT("target"), Target);
		After.SetNumberField(TEXT("requested"), End);
	}
	else
	{
		After.SetNumberField(TEXT("cursor"), Target);
		After.RemoveField(TEXT("target"));
		After.RemoveField(TEXT("requested"));
	}
	After.SetNumberField(TEXT("revision"), Revision + 1);
	C.Output = Clone(After);
	C.Output->SetBoolField(TEXT("more"), More);
	C.Output->SetNumberField(TEXT("count"), Limit - Page.Budget);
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
	const FString Clock = Str(*Obj(Lines(C), Line), TEXT("clock"));
	const int64 Now = Time(C, Clock), LineGeneration = Int(*Obj(Lines(C), Line), TEXT("generation"));
	if (Int(A, TEXT("line_generation"), LineGeneration) != LineGeneration) return C.Fail(TEXT("stale_line"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("forfeit")}) || (Bool(A, TEXT("forfeit")) && (Op != TEXT("rule_cancel") || C.bResolvedIntent)))
		return C.Fail(TEXT("invalid_control"));
	if (Op != TEXT("rule_collect"))
	{
		FWakePage Page(C, 32);
		if (!Drain(Page, Clock, Now)) return false;
		if (Next(C, Clock, Now)) return C.Fail(Page.EffectsFirst() ? TEXT("alarm_first") : TEXT("drain_first"));
	}
	FRow& Meta = Ensure(Lines(C), Line);
	if (ByLine)
	{
		const bool Pause = Op == TEXT("rule_pause");
		if (Bool(Meta, TEXT("paused")) == Pause) return C.Fail(TEXT("unchanged_line"));
		Meta.SetBoolField(TEXT("paused"), Pause);
		FRow& Active = Jobs(C);
		for (const auto& Pair : Active.Values)
		{
			const FRow& Known = *AsRow(Pair.Value);
			if (!Matches(Known, Line) || Str(Known, TEXT("status")) != (Pause ? TEXT("running") : TEXT("paused"))) continue;
			FRow& J = Ensure(Active, FString(*Pair.Key));
			if (Pause)
			{
				J.SetNumberField(TEXT("remaining"), Int(J, TEXT("due")) - Now);
				J.SetStringField(TEXT("status"), TEXT("paused"));
			}
			else
			{
				const int64 Before = Int(J, TEXT("due")), Due = FMath::Min(LastTick, Now + Int(J, TEXT("remaining")));
				J.SetNumberField(TEXT("due"), Due);
				// The whole plan of the job stood still, not only its present try.
				if (J.HasField(TEXT("planned"))) J.SetNumberField(TEXT("planned"), Int(J, TEXT("planned")) + Due - Before);
				J.SetStringField(TEXT("status"), TEXT("running"));
				J.RemoveField(TEXT("remaining"));
				if (J.HasField(TEXT("day")))
				{
					// The hour has not waited. The next one counts.
					J.SetNumberField(TEXT("day"), Day::NextDay(Day::Read(*C.Root), Num(*Obj(J, TEXT("plan")), TEXT("hour")), C.Now));
					SetHour(C, J);
				}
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
	if (Op == TEXT("rule_collect"))
	{
		if ((Status != TEXT("ready") && Status != TEXT("claim")) || Str(J, TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("not_collectible"));
		return Complete(C, Key, Now, Now, true, true);
	}
	if (Op == TEXT("rule_hurry"))
	{
		const int64 Amount = Positive(A, TEXT("amount"), 0, LastTick);
		if (Status != TEXT("running") || !Amount || Amount > Int(J, TEXT("due")) - Now) return C.Fail(TEXT("invalid_hurry"));
		if (!Steps(C, A, TEXT("price"))) return false;
		FRow& Faster = Ensure(Jobs(C), Key);
		Faster.SetNumberField(TEXT("due"), Int(Faster, TEXT("due")) - Amount);
		C.Output = JobView(Faster);
		return true;
	}
	if (Status == TEXT("ready") || Status == TEXT("claim"))
	{
		// Earned work is owed. Only the host may write it off, for example when its item no longer exists.
		if (!Bool(A, TEXT("forfeit"))) return C.Fail(TEXT("already_earned"));
		C.Emit(TEXT("job_forfeited"), *JobView(J));
		Finish(C, Key);
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("status"), TEXT("forfeited"));
		return Fill(C, Line, Now);
	}
	if (Bool(A, TEXT("forfeit"))) return C.Fail(TEXT("not_earned"));
	TGuardValue<FString> Issuer(C.Issuer, Str(J, TEXT("issuer")));
	TGuardValue<bool> Rights(C.bResolvedIntent, Bool(J, TEXT("resolved_intent")));
	TGuardValue<FString> ClockGuard(C.Clock, Clock == TEXT("world") ? FString() : Clock);
	TGuardValue<int64> TickGuard(C.Tick, Now);
	const auto Held = J.TryGetField(TEXT("plan"))->AsObject();
	if (!Steps(C, *Held, TEXT("if_cancelled"))) return false;
	C.Emit(TEXT("job_cancelled"), *JobView(*Obj(Jobs(C), Key)));
	Finish(C, Key);
	return Fill(C, Line, Now);
}

/** The furnace is gone. An empty line can come back with other lanes. */
static bool CloseLine(FContext& C, const FRow& A)
{
	const FString Line = Str(A, TEXT("line"));
	const FRow* Meta = Obj(Lines(C), Line);
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Meta) return C.Fail(TEXT("missing_line"));
	if (Int(A, TEXT("line_generation"), Int(*Meta, TEXT("generation"))) != Int(*Meta, TEXT("generation"))) return C.Fail(TEXT("stale_line"));
	if (Count(C, Line)) return C.Fail(TEXT("line_busy"));
	Lines(C).RemoveField(Line);
	return true;
}

static bool Inspect(FContext& C, const FRow& A)
{
	const FRow* Row = nullptr;
	if (A.HasField(TEXT("job"))) Row = Obj(Jobs(C), Str(A, TEXT("job")));
	else if (A.HasField(TEXT("clock"))) Row = Obj(Ensure(Rules(C), TEXT("calendars")), Str(A, TEXT("clock")));
	else Row = Obj(Lines(C), Str(A, TEXT("line")));
	if (!Row) return C.Fail(TEXT("unknown_schedule"));
	// Somebody else's plans for later are private. A line only tells how busy it is.
	if ((C.bResolvedIntent || C.VisibleQuestions) && A.HasField(TEXT("job")) && Str(*Row, TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("private"));
	C.Output = A.HasField(TEXT("job")) ? JobView(*Row) : Clone(*Row);
	C.Output->RemoveField(TEXT("used_at"));
	if (A.HasField(TEXT("line"))) C.Output->SetNumberField(TEXT("count"), Count(C, Str(A, TEXT("line"))));
	return true;
}

static bool Handle(FContext& C, const FRow& A)
{
	if (C.Operation == TEXT("rule_line")) return Inspect(C, A);
	if (C.Operation == TEXT("rule_alarm")) return Alarm(C, A);
	// Prevent a provider from cancelling the job that is currently settling. Its actions may plan new work.
	const bool bAdmission = C.Operation == TEXT("rule_schedule") || C.Operation == TEXT("rule_later");
	if (Rules(C).HasField(TEXT("scheduling"))) return bAdmission ? Schedule(C, A) : C.Fail(TEXT("recursive_schedule"));
	if (C.Operation == TEXT("rule_wake")) return Wake(C, A);
	Rules(C).SetBoolField(TEXT("scheduling"), true);
	bool Accepted = false;
	if (bAdmission) Accepted = Schedule(C, A);
	else if (C.Operation == TEXT("rule_calendar")) Accepted = CalendarAdvance(C, A);
	else Accepted = Control(C, A);
	Rules(C).RemoveField(TEXT("scheduling"));
	return Accepted;
}
}
void RegisterESGScheduler()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_schedule"), &ESG::Scheduler::Handle, TEXT("job:id actions:steps duration:int? due:int? clock:id? line:id? lanes:count? capacity:count? line_generation:count? generation:count? units:count? interval:count? priority:int? claim:bool? ready_when:condition? retry_after:count? retries:int? reserve:steps? if_cancelled:steps? missed:replay|latest|skip? if_refused:hold|skip? catch_up:int? hour:number? anchor:cadence|completion? > job:id line:id clock:id status:id generation:int units:int interval:int admitted:int duration:int priority:int sequence:int issuer:id due:int? completed:int? remaining:int? reason:id? retries:int? skipped:int? day:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_later"), &ESG::Scheduler::Handle, TEXT("job:id actions:steps duration:int? due:int? clock:id? line:id? lanes:count? capacity:count? line_generation:count? generation:count? units:count? interval:count? priority:int? claim:bool? ready_when:condition? retry_after:count? retries:int? reserve:steps? if_cancelled:steps? missed:replay|latest|skip? if_refused:hold|skip? catch_up:int? hour:number? anchor:cadence|completion? > job:id line:id clock:id status:id generation:int units:int interval:int admitted:int duration:int priority:int sequence:int issuer:id due:int? completed:int? remaining:int? reason:id? retries:int? skipped:int? day:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_wake"), &ESG::Scheduler::Handle, TEXT("clock:id? limit:count? > count:int more:bool reason:id?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_cancel"), &ESG::Scheduler::Handle, TEXT("job:id generation:count? completed:int? line_generation:count? forfeit:bool? > status:id?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_pause"), &ESG::Scheduler::Handle, TEXT("line:id line_generation:count? > clock:id lanes:int capacity:int generation:int paused:bool? used_at:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_resume"), &ESG::Scheduler::Handle, TEXT("line:id line_generation:count? > clock:id lanes:int capacity:int generation:int paused:bool? used_at:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_hurry"), &ESG::Scheduler::Handle, TEXT("job:id amount:count price:steps? generation:count? completed:int? line_generation:count? > job:id line:id clock:id status:id generation:int units:int interval:int admitted:int duration:int priority:int sequence:int issuer:id due:int? completed:int? remaining:int? reason:id? retries:int? skipped:int? day:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_collect"), &ESG::Scheduler::Handle, TEXT("job:id generation:count? completed:int? line_generation:count? > status:id?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_calendar"), &ESG::Scheduler::Handle, TEXT("clock:id to:int? sample:int? from:int? revision:int? period:int? cap:count? limit:count? > clock:id cursor:int revision:int more:bool count:int day:int? period:int? trusted:bool? sample:int? cap:int? waived:int? target:int? requested:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_line_close"), &ESG::Scheduler::CloseLine, TEXT("host line:id line_generation:count?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_line"), &ESG::Scheduler::Handle, TEXT("live job:id? line:id? clock:id? > status:id? count:int? due:int? job:id? line:id? clock:id? lanes:int? capacity:int? generation:int? paused:bool? units:int? completed:int? interval:int? remaining:int? reason:id? issuer:id? admitted:int? duration:int? priority:int? sequence:int? cursor:int? day:int? period:int? revision:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_alarm"), &ESG::Scheduler::Handle, TEXT("live clock:id? > value:int? held:int"));
}
