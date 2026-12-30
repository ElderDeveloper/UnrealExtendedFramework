// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGContext.h"

#include "ESGWorld.h"
#include "ESGValidation.h"
#include "ESGDay.h"
#include "ESGQuestPolicies.h"
#include "Misc/ScopeExit.h"

// One run: how it begins, how events, time and conditions move its steps, and how it ends. An event of a run never
// refuses the page that it is read in. What the world commits is evidence, not a request.
namespace ESG::Quests
{
	bool WasInstant(const FRow& S)
	{
		return !Bool(S, TEXT("played")) && S.HasField(TEXT("begun_at")) && Int(S, TEXT("clock")) <= Int(S, TEXT("begun_at"));
	}

	/** Every event of a quest says whose it is, so a listener needs no second look. */
	static void Tell(FESGContext& C, const FRow& S, const FString& Event, const FString& Subject, const FString& Actor, const FString& Reason, int64 Attempt = 0)
	{
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Str(S, TEXT("run")));
		Payload.SetStringField(TEXT("subject"), Subject);
		Payload.SetStringField(TEXT("actor"), Actor);
		Payload.SetStringField(TEXT("owner"), Str(S, TEXT("owner")));
		Payload.SetStringField(TEXT("quest_id"), Str(S, TEXT("quest_id")));
		Payload.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		Payload.SetNumberField(TEXT("decisive_seq"), Int(S, TEXT("cursor")));
		Payload.SetStringField(TEXT("cause"), C.Request);
		if (Attempt) Payload.SetNumberField(TEXT("attempt"), Attempt);
		if (!Reason.IsEmpty()) Payload.SetStringField(TEXT("reason"), Reason);
		// Listeners learn how far a chain of events that only cause each other has come.
		TGuardValue<int64> Round(C.Chain, WasInstant(S) ? FMath::Max3<int64>(1, C.Chain, Int(S, TEXT("chain"))) : C.Chain);
		C.Emit(Event, Payload);
	}

	/** Forget what a finished step no longer needs. Shares stay for the rewards of the whole quest. */
	static void Slim(FRow& P)
	{
		for (const TCHAR* Field : {TEXT("seen"), TEXT("credited"), TEXT("by_subject"), TEXT("hands"), TEXT("baseline"), TEXT("remaining"), TEXT("unknown"), TEXT("fresh")}) P.RemoveField(Field);
	}

	bool SkipStep(FESGContext& C, FRow& S, const FString& Name, const TCHAR* Reason)
	{
		auto& P = Ensure(Ensure(S, TEXT("progress")), Name);
		const FString Prior = Str(P, TEXT("status"));
		if (Prior != TEXT("open") && Prior != TEXT("suspended") && !Prior.IsEmpty()) return false;
		P.SetStringField(TEXT("status"), TEXT("skipped"));
		P.SetStringField(TEXT("reason"), Reason);
		Slim(P);
		Tell(C, S, TEXT("quest_step_skipped"), Name, Str(P, TEXT("actor")), Reason, Int(P, TEXT("attempt")));
		return true;
	}

	static void FailStep(FRow& P, const TCHAR* Reason)
	{
		P.SetStringField(TEXT("status"), TEXT("failed"));
		P.SetStringField(TEXT("reason"), Reason);
		Slim(P);
	}

	/** The step begins again with nothing. */
	static void AskSoon(FRow& S, FRow& P, const FRow& Def);
	static void Restart(FRow& S, const FRow& Def, FRow& P, int64 Attempts, int64 Due)
	{
		const int64 Attempt = Int(P, TEXT("attempt")), Cursor = Int(S, TEXT("cursor"));
		P.Values.Reset();
		P.SetStringField(TEXT("status"), TEXT("open"));
		P.SetNumberField(TEXT("attempt"), Attempt + Attempts);
		P.SetNumberField(TEXT("opened_after"), Cursor);
		if (CountsEarly(Def)) P.SetNumberField(TEXT("from"), Cursor);
		if (Def.HasField(TEXT("duration"))) P.SetNumberField(TEXT("due"), Due);
		AskSoon(S, P, Def);
	}

	/** The condition of an open step says that it has gone wrong. */
	static void Lose(FESGContext& C, FRow& S, const FRow& Def, FRow& P)
	{
		const FString Then = Str(Def, TEXT("if_failed"));
		if (Then == TEXT("skip")) SkipStep(C, S, Str(Def, TEXT("quest_step_id")), TEXT("condition"));
		else if (Then == TEXT("restart")) Restart(S, Def, P, 1, Later(Int(S, TEXT("clock")), Int(Def, TEXT("duration"))));
		else FailStep(P, TEXT("condition"));
	}

	bool Finalize(FESGContext& C, FRow& S, const FString& Result, const FString& Actor, const FString& Reason)
	{
		if (Result == TEXT("failed") && !Arr(S, TEXT("on_fail")).IsEmpty() && Reason != TEXT("owner_gone"))
		{
			S.SetBoolField(TEXT("failure_pending"), true);
			// It is taken by itself, unless the definition wants somebody to come and pay it.
			if (Str(S, TEXT("penalty")) != TEXT("by_hand")) Ensure(S, TEXT("fine")).SetNumberField(TEXT("at"), C.Now);
		}
		if (Result == TEXT("done") || Result == TEXT("ready")) Earn(C, S, S, Actor);
		for (const auto& V : Arr(S, TEXT("steps"))) SkipStep(C, S, Str(*AsRow(V), TEXT("quest_step_id")), TEXT("ended"));
		S.SetStringField(TEXT("status"), Result);
		// The moment of the decision counts for a rest, not the moment when somebody looked.
		S.SetNumberField(TEXT("ended_at"), Int(S, TEXT("clock")));
		if (Reason.IsEmpty()) S.RemoveField(TEXT("reason"));
		else S.SetStringField(TEXT("reason"), Reason);
		for (const TCHAR* Field : {TEXT("paused_at"), TEXT("paused_by"), TEXT("recount"), TEXT("ahead"), TEXT("ask"), TEXT("again"), TEXT("fresh"), TEXT("opened"), TEXT("held"), TEXT("travelling"), TEXT("lost"), TEXT("member_history"), TEXT("binding_history")}) S.RemoveField(Field);
		Tell(C, S, TEXT("quest_") + Result, Str(S, TEXT("quest_id")), Actor, Reason);
		return C.Error.IsEmpty();
	}

	// ---- The graph

	enum class EPath : uint8 { Lost, Possible, Done };

	/** A step that has a replacement is lost only when the replacement is lost too. */
	static EPath PathOf(const FRow& S, const FString& Name, int32 Depth = 0)
	{
		const FRow* P = ProgressOf(S, Name);
		const FString Status = P ? Str(*P, TEXT("status")) : FString();
		if (Status == TEXT("done")) return EPath::Done;
		EPath Best = Status.IsEmpty() || Status == TEXT("open") || Status == TEXT("suspended") ? EPath::Possible : EPath::Lost;
		if (Depth >= MaxSteps) return Best;
		for (const auto& V : Arr(S, TEXT("steps")))
			if (AsRow(V)->HasField(TEXT("replaces")) && Str(*AsRow(V), TEXT("replaces")) == Name)
				Best = FMath::Max(Best, PathOf(S, Str(*AsRow(V), TEXT("quest_step_id")), Depth + 1));
		return Best;
	}

	TArray<FValue> BlockingFor(const FRow& S, bool bHost)
	{
		TArray<FValue> Names = Arr(S, TEXT("blocking"));
		if (!bHost) Names.RemoveAll([&](const FValue& Name)
		{
			const FRow* Step = StepOf(S, Name->AsString());
			const FRow* P = ProgressOf(S, Name->AsString());
			return !Step || Bool(*Step, TEXT("hidden")) || !P || !Int(*P, TEXT("attempt"));
		});
		return Names;
	}

	/** A step that was closed or skipped, or that only such steps lead to. Nobody has failed at it. */
	static bool IsExcused(const FRow& S, const FString& Name, int32 Depth = 0)
	{
		const FRow* P = ProgressOf(S, Name);
		if (!P || Str(*P, TEXT("status")) != TEXT("skipped")) return false;
		const FRow* Def = Str(*P, TEXT("reason")) == TEXT("unreachable") && Depth < MaxSteps ? StepOf(S, Name) : nullptr;
		if (Def) for (const auto& Parent : Arr(*Def, TEXT("needs"))) if (PathOf(S, Parent->AsString()) == EPath::Lost && !IsExcused(S, Parent->AsString(), Depth + 1)) return false;
		return true;
	}

	/** The quest goes on without a step that took too long or went wrong and may be skipped. What waits for it opens. A step
	 * that another one has closed takes everything behind it along. */
	static bool IsPassed(const FRow& S, const FString& Name)
	{
		const FRow* P = Bool(S, TEXT("excuses_skipped")) ? ProgressOf(S, Name) : nullptr;
		const FString Reason = P && Str(*P, TEXT("status")) == TEXT("skipped") ? Str(*P, TEXT("reason")) : FString();
		return Reason == TEXT("missed") || Reason == TEXT("condition");
	}

	bool WaitsForRole(const FRow& S, const FRow& Step)
	{
		const FRow* Lost = Obj(S, TEXT("lost"));
		return Lost && (Lost->HasField(Str(Step, TEXT("actor_role"))) || Lost->HasField(Str(Step, TEXT("subject_role"))));
	}

	/** The required steps that are not done, for everybody who asks why a quest failed. */
	static void NameBlocking(FRow& S, bool bLostOnly)
	{
		TArray<FValue> Names;
		for (const auto& V : Arr(S, TEXT("steps")))
		{
			const auto& Def = *AsRow(V);
			if (Bool(Def, TEXT("optional")) || Def.HasField(TEXT("replaces"))) continue;
			const EPath Path = PathOf(S, Str(Def, TEXT("quest_step_id")));
			if (bLostOnly ? Path == EPath::Lost : Path != EPath::Done) Names.Add(MakeShared<FJsonValueString>(Str(Def, TEXT("quest_step_id"))));
		}
		S.SetArrayField(TEXT("blocking"), Names);
	}

	static bool Complete(FESGContext& C, FRow& S, const FRow& Step, FRow& P, const FString& Actor, const FMoment& When, bool bAsked, const FRow* Event = nullptr)
	{
		const FString Name = Str(Step, TEXT("quest_step_id"));
		// An explicit failure wins against a success of the same moment.
		if (!bAsked && Step.HasField(TEXT("fail_when")))
		{
			FString Reason;
			if (Ask(C, S, Name, Step.TryGetField(TEXT("fail_when")), When, Reason) == EAnswer::Yes)
			{
				Lose(C, S, Step, P);
				return true;
			}
		}
		P.SetStringField(TEXT("status"), TEXT("done"));
		P.SetStringField(TEXT("actor"), Actor);
		P.SetNumberField(TEXT("seq"), Int(S, TEXT("cursor")));
		Slim(P);
		Tell(C, S, TEXT("quest_step_done"), Name, Actor, {}, Int(P, TEXT("attempt")));
		for (const auto& Closed : Arr(Step, TEXT("closes"))) SkipStep(C, S, Closed->AsString(), TEXT("closed"));
		Earn(C, S, Step, Actor, Event);
		return C.Error.IsEmpty();
	}

	bool FinishStep(FESGContext& C, FRow& S, const FRow& Step, FRow& P, const FString& Actor) { return Complete(C, S, Step, P, Actor, {}, true); }

	static bool HasCondition(const FRow& Def) { return Def.HasField(TEXT("done_when")) || Def.HasField(TEXT("fail_when")) || Def.HasField(TEXT("measure")); }

	/** The condition of a step that has just opened may be true already. So it is asked at the place where it opens. */
	static void AskSoon(FRow& S, FRow& P, const FRow& Def)
	{
		if (!HasCondition(Def)) return;
		P.SetBoolField(TEXT("fresh"), true);
		for (const TCHAR* Field : {TEXT("fresh"), TEXT("opened")}) S.SetBoolField(Field, true);
	}

	/** The answer of a condition that counts events can be another one after this event. */
	static void AskAfter(const FRow& Root, FRow& S, const FString& Event, TMap<FString, TArray<FAsked>>& Known)
	{
		for (const auto& V : Arr(S, TEXT("steps")))
		{
			const FRow& Def = *AsRow(V);
			const FString Name = Str(Def, TEXT("quest_step_id"));
			const FRow* P = HasCondition(Def) ? ProgressOf(S, Name) : nullptr;
			if (!P || Str(*P, TEXT("status")) != TEXT("open")) continue;
			TArray<FAsked>* Asked = Known.Find(Name);
			if (!Asked)
			{
				Asked = &Known.Add(Name);
				const FNames Names{&S, RolesAt(S), Name};
				for (const FValue& Condition : {Def.TryGetField(TEXT("done_when")), Def.TryGetField(TEXT("fail_when")), MeterOf(Def)})
					WhatItAsks(Root, Filled(Condition, [&](const FString& Token) { return Names.Find(Token); }), Str(S, TEXT("owner")), *Asked);
			}
			if (Counts(*Asked, Event)) AskSoon(S, Ensure(Ensure(S, TEXT("progress")), Name), Def);
		}
	}

	/** Where a run stands: everything up to this place of the log has happened, and its clock shows this time. */
	static bool IsWatched(const FRow& S) { return Int(S, TEXT("asks_from"), MAX_int64) <= Int(S, TEXT("cursor")); }
	static FMoment PlaceNow(const FRow& S) { return {Int(S, TEXT("cursor")), MAX_int64, Int(S, TEXT("clock")), IsWatched(S)}; }

	/** What the steps before say about a step that is not open: open it, give it up or keep waiting. */
	static FString NextStatus(const FRow& S, const FRow& Def, const TCHAR*& Reason)
	{
		if (const FString Other = Str(Def, TEXT("replaces")); !Other.IsEmpty())
		{
			const FRow* Lost = ProgressOf(S, Other);
			const FString Fate = Lost ? Str(*Lost, TEXT("status")) : FString();
			// A way that the player decided against is not lost. It was not wanted.
			if (Fate == TEXT("failed") || (Fate == TEXT("skipped") && Str(*Lost, TEXT("reason")) != TEXT("closed"))) return TEXT("open");
			Reason = TEXT("not_needed");
			return Fate == TEXT("done") || Fate == TEXT("skipped") ? TEXT("skipped") : TEXT("");
		}
		const auto& Needs = Arr(Def, TEXT("needs"));
		int32 Have = 0, Remaining = 0;
		for (const auto& Parent : Needs)
		{
			const EPath Path = PathOf(S, Parent->AsString());
			Have += Path == EPath::Done || (Path == EPath::Lost && IsPassed(S, Parent->AsString()));
			Remaining += Path == EPath::Possible;
		}
		const int64 Required = Int(Def, TEXT("needs_count"), Needs.Num());
		Reason = TEXT("unreachable");
		return Have >= Required ? TEXT("open") : Have + Remaining < Required ? TEXT("skipped") : TEXT("");
	}

	// Opening and skipping can release descendants, never evidence from this same event.
	bool SettleGraph(FESGContext& C, FRow& S, const FString& Actor)
	{
		FString DecisionActor = Actor;
		auto& Progress = Ensure(S, TEXT("progress"));
		// A count of steps that the author gave stays. Without one the quest can do without those that were closed or skipped.
		const bool bExcuses = Bool(S, TEXT("excuses_skipped")) && Bool(S, TEXT("needs_all"));
		int32 Done = 0, Possible = 0, Excused = 0;
		for (int32 Pass = 0; Pass <= 2 * MaxSteps; ++Pass)
		{
			bool bChanged = false;
			Done = Possible = Excused = 0;
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const auto& Def = *AsRow(V);
				const FString Name = Str(Def, TEXT("quest_step_id"));
				auto& P = Ensure(Progress, Name);
				const FString Status = Str(P, TEXT("status"));
				if (Status.IsEmpty() || Status == TEXT("suspended"))
				{
					const TCHAR* Reason = nullptr;
					const FString Next = NextStatus(S, Def, Reason);
					bChanged |= !Next.IsEmpty();
					if (Next == TEXT("skipped")) SkipStep(C, S, Name, Reason);
					if (Next == TEXT("open"))
					{
						P.SetStringField(TEXT("status"), Next);
						// A success that lies in the past opens the next step, but not for the past.
						P.SetNumberField(TEXT("opened_after"), FMath::Max(Int(S, TEXT("cursor")), Int(S, TEXT("opening"))));
						if (Status.IsEmpty()) P.SetNumberField(TEXT("attempt"), 1);
						if (Def.HasField(TEXT("duration"))) P.SetNumberField(TEXT("due"), Later(Int(S, TEXT("clock")), Int(P, TEXT("remaining"), Int(Def, TEXT("duration")))));
						P.RemoveField(TEXT("remaining"));
						AskSoon(S, P, Def);
					}
				}
				if (Str(P, TEXT("status")) == TEXT("open") && (Bool(P, TEXT("relaxed")) || (CountsEarly(Def) && Int(P, TEXT("count")) >= TargetOf(Def))))
				{
					// A new version may ask for less than what is there already.
					P.SetNumberField(TEXT("count"), FMath::Min(Int(P, TEXT("count")), TargetOf(Def)));
					P.RemoveField(TEXT("relaxed"));
					DecisionActor = Str(P, TEXT("last_actor"));
					if (!Complete(C, S, Def, P, DecisionActor, PlaceNow(S), false)) return false;
					bChanged = true;
				}
				if (Bool(Def, TEXT("optional")) || Def.HasField(TEXT("replaces"))) continue;
				const EPath Path = PathOf(S, Name);
				Done += Path == EPath::Done;
				Possible += Path != EPath::Lost;
				Excused += bExcuses && Path == EPath::Lost && IsExcused(S, Name);
			}
			if (!bChanged) break;
		}
		if (Bool(S, TEXT("ends_on_failure")))
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const FString Name = Str(*AsRow(V), TEXT("quest_step_id"));
				const FRow* P = ProgressOf(S, Name);
				if (!P || Str(*P, TEXT("status")) != TEXT("failed") || PathOf(S, Name) != EPath::Lost) continue;
				const FString Reason = Str(*P, TEXT("reason"));
				S.SetArrayField(TEXT("blocking"), {MakeShared<FJsonValueString>(Name)});
				return Finalize(C, S, TEXT("failed"), Actor, Reason);
			}
		const int64 Required = Int(S, TEXT("needs_steps")) - Excused;
		if (Done >= Required) return Finalize(C, S, Str(S, TEXT("ends")) == TEXT("claimed") ? TEXT("ready") : TEXT("done"), DecisionActor, {});
		if (Possible >= Required) return C.Error.IsEmpty();
		NameBlocking(S, true);
		return Finalize(C, S, TEXT("failed"), Actor, TEXT("impossible"));
	}

	// ---- Conditions and live amounts

	bool SettleLive(FESGContext& C, FRow& S, const FMoment& When, bool bFresh, bool* bMoved)
	{
		auto& Progress = Ensure(S, TEXT("progress"));
		TSet<FString> Asked;
		for (int32 Pass = 0; Pass <= 2 * MaxSteps && IsActive(S); ++Pass)
		{
			bool bChanged = false;
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const auto& Step = *AsRow(V);
				if (!HasCondition(Step)) continue;
				const FString Name = Str(Step, TEXT("quest_step_id"));
				auto& P = Ensure(Progress, Name);
				if (Str(P, TEXT("status")) != TEXT("open") || (bFresh && !P.HasField(TEXT("fresh")))) continue;
				if (Asked.Contains(Name))
				{
					// The world stands still during this look. Only an answer about quests can have changed.
					TArray<FAsked> Things;
					for (const TCHAR* Field : {TEXT("done_when"), TEXT("fail_when"), TEXT("measure")}) WhatItAsks(*C.Root, Step.TryGetField(Field), {}, Things);
					if (!Things.ContainsByPredicate([](const FAsked& A) { return A.Part == TEXT("quests") || A.Part == TEXT("any"); })) continue;
				}
				Asked.Add(Name);
				P.RemoveField(TEXT("fresh"));
				FString Note;
				const ELook Found = LookAt(C, S, Step, When, Note);
				if (When.At == MAX_int64)
				{
					if (Note.IsEmpty()) P.RemoveField(TEXT("unknown"));
					else P.SetStringField(TEXT("unknown"), Note);
				}
				if (Found == ELook::Nothing) continue;
				if (Found == ELook::Failed) Lose(C, S, Step, P);
				else if (!Complete(C, S, Step, P, {}, When, true)) return false;
				bChanged = true;
			}
			if (!bChanged) break;
			if (bMoved) *bMoved = true;
			if (!SettleGraph(C, S, {})) return false;
		}
		S.RemoveField(TEXT("fresh"));
		return C.Error.IsEmpty();
	}

	// ---- Evidence

	static bool Apply(FESGContext& C, FRow& S, const FRow& E, bool bRecount = false)
	{
		auto& Progress = Ensure(S, TEXT("progress"));
		const FString Actor = ActorOf(E);
		if (!bRecount) FollowGroup(S, E, Trimmed(*C.Root));
		bool bCounted = false;
		for (const auto& V : Arr(S, TEXT("steps")))
		{
			const auto& Step = *AsRow(V);
			auto& P = Ensure(Progress, Str(Step, TEXT("quest_step_id")));
			if (!Qualifies(*C.Root, S, Step, P, E)) continue;
			const bool bDone = Credit(C, S, Step, P, E, bRecount);
			if (!C.Error.IsEmpty()) return false;
			bCounted = true;
			// A step can reach its target before it opens. It is completed when it opens.
			if (!bDone || Str(P, TEXT("status")) != TEXT("open")) continue;
			if (bRecount) return C.Fail(TEXT("evidence_conflict"));
			if (!Complete(C, S, Step, P, DoerOf(*C.Root, S, Step, E), PlaceNow(S), false, &E)) return false;
		}
		if (bRecount || !bCounted) return true;
		// Somebody did something. What quests cause by themselves, and what this one tells about itself, was done by nobody.
		if (!ChainOf(E) && !(Str(E, TEXT("run")) == Str(S, TEXT("run")) && FESGContext::EventOwner(Str(E, TEXT("event"))) == TEXT("quests"))) S.SetBoolField(TEXT("played"), true);
		return SettleGraph(C, S, Actor);
	}

	static bool TakenAhead(FRow& S, int64 Seq, bool bForget)
	{
		auto Ahead = Arr(S, TEXT("ahead"));
		const int32 At = Ahead.IndexOfByPredicate([&](const FValue& V) { return int64(V->AsNumber()) == Seq; });
		if (At != INDEX_NONE && bForget)
		{
			Ahead.RemoveAt(At);
			if (Ahead.Num()) S.SetArrayField(TEXT("ahead"), Ahead);
			else S.RemoveField(TEXT("ahead"));
		}
		return At != INDEX_NONE;
	}

	/** An event can be written down behind a later one, for example by a job that became due while the game stood still.
	 * When a limit runs out, everything that happened up to it still counts. */
	static int32 CountOnTime(FESGContext& C, FRow& S, int64 Boundary)
	{
		int32 Count = 0;
		const int64 End = Committed(*C.Root), Place = Int(S, TEXT("cursor"));
		for (int64 Seq = Place + 1; Seq <= End && IsActive(S) && C.Error.IsEmpty(); ++Seq)
		{
			const FRow* E = EventAt(*C.Root, Seq);
			if (!E || Int(*E, TEXT("at")) > Boundary || TakenAhead(S, Seq, false) ||
				!Arr(S, TEXT("steps")).ContainsByPredicate([&](const FValue& V)
				{
					const FRow* P = ProgressOf(S, Str(*AsRow(V), TEXT("quest_step_id")));
					return P && Qualifies(*C.Root, S, *AsRow(V), *P, *E);
				})) continue;
			++Count;
			auto Ahead = Arr(S, TEXT("ahead"));
			Ahead.RemoveAll([&](const FValue& V) { return int64(V->AsNumber()) <= Place; });
			Ahead.Add(MakeShared<FJsonValueNumber>(double(Seq)));
			S.SetArrayField(TEXT("ahead"), Ahead);
			S.SetNumberField(TEXT("clock"), FMath::Max(Int(S, TEXT("clock")), Int(*E, TEXT("at"))));
			S.SetNumberField(TEXT("cursor"), Seq);
			Apply(C, S, *E);
			if (IsActive(S)) S.SetNumberField(TEXT("cursor"), Place);
		}
		return Count;
	}

	// ---- Time

	static void Miss(FESGContext& C, FRow& S, const FRow& Def, FRow& P, int64 Boundary, int64 Next)
	{
		if (Str(Def, TEXT("if_missed")) == TEXT("skip"))
		{
			SkipStep(C, S, Str(Def, TEXT("quest_step_id")), TEXT("missed"));
			return;
		}
		if (Str(Def, TEXT("if_missed")) != TEXT("restart")) return FailStep(P, TEXT("missed"));
		const int64 Duration = FMath::Max<int64>(1, Int(Def, TEXT("duration")));
		// Restart-only gaps have no side effects. Jump over empty attempts.
		const int64 Missed = 1 + (Next - 1 - Boundary) / Duration;
		Restart(S, Def, P, Missed, Later(Boundary, Duration * Missed));
	}

	// Resolve only times strictly before the next record, so a last-second delivery still counts.
	static bool Before(FESGContext& C, FRow& S, int64 Next)
	{
		auto& Progress = Ensure(S, TEXT("progress"));
		for (int32 Pass = 0; Pass < 8 * MaxSteps; ++Pass)
		{
			const int64 Limit = Int(S, TEXT("deadline"));
			int64 Boundary = Limit > 0 ? Limit : Next;
			for (const auto& Pair : Progress.Values)
				if (const auto& P = *AsRow(Pair.Value); Str(P, TEXT("status")) == TEXT("open")) Boundary = FMath::Min(Boundary, Int(P, TEXT("due"), Next));
			if (Boundary >= Next || !IsActive(S)) return C.Error.IsEmpty();
			if (CountOnTime(C, S, Boundary)) continue;
			S.SetNumberField(TEXT("clock"), Boundary);
			// Whatever was true at this instant counts, however late the host looks. A failure comes first.
			const FMoment When{MAX_int64, Boundary, Boundary, IsWatched(S)};
			if (!SettleLive(C, S, When)) return false;
			for (bool bHold : {true, false})
				for (const auto& V : Arr(S, TEXT("steps")))
				{
					const auto& Def = *AsRow(V);
					auto& P = Ensure(Progress, Str(Def, TEXT("quest_step_id")));
					if (!IsActive(S) || Str(P, TEXT("status")) != TEXT("open") || Int(P, TEXT("due"), -1) != Boundary ||
						(Str(Def, TEXT("when_over")) == TEXT("done")) != bHold) continue;
					if (!bHold) Miss(C, S, Def, P, Boundary, Next);
					else if (!Complete(C, S, Def, P, {}, When, true)) return false;
				}
			if (!IsActive(S)) return C.Error.IsEmpty();
			// What opens now belongs to this instant too.
			if (!SettleGraph(C, S, {}) || !SettleLive(C, S, When, true)) return false;
			if (Boundary == Limit && IsActive(S))
			{
				NameBlocking(S, false);
				return Finalize(C, S, TEXT("failed"), {}, TEXT("deadline"));
			}
		}
		return C.Fail(TEXT("deadline_budget"));
	}

	bool EndUntil(FESGContext& C, FRow& S, int64 Next) { return Before(C, S, FMath::Min(Next, Int(S, TEXT("paused_at"), MAX_int64))); }

	/** Ask what has to be asked at this place of the log: steps that have just opened, conditions that a plan at this place
	 * has decided, and those that nobody could ask when their step opened further back. */
	static bool AskHere(FESGContext& C, FRow& S)
	{
		for (const TCHAR* Field : {TEXT("ask"), TEXT("again")})
		{
			const FRow* Mark = Obj(S, Field);
			if (!Mark || Int(*Mark, TEXT("seq")) > Int(S, TEXT("cursor"))) continue;
			const int64 At = FMath::Min(Int(*Mark, TEXT("at")), Int(S, TEXT("paused_at"), MAX_int64));
			S.RemoveField(Field);
			if (!Before(C, S, At) || !IsActive(S)) return C.Error.IsEmpty();
			S.SetNumberField(TEXT("clock"), FMath::Max(Int(S, TEXT("clock")), At));
			if (!SettleLive(C, S, PlaceNow(S)) || !IsActive(S)) return C.Error.IsEmpty();
		}
		return !S.HasField(TEXT("fresh")) || SettleLive(C, S, PlaceNow(S), true);
	}

	bool ReadEvents(FESGContext& C, FRow& S, int64 Through, int64 Limit)
	{
		const int64 End = Committed(*C.Root), Oldest = Trimmed(*C.Root);
		if (IsActive(S) && Int(S, TEXT("cursor")) < Oldest)
		{
			// The log no longer reaches back that far. Go on with the oldest event that is left.
			S.SetNumberField(TEXT("missed"), Int(S, TEXT("missed")) + Oldest - Int(S, TEXT("cursor")));
			S.SetNumberField(TEXT("cursor"), Oldest);
		}
		TMap<FString, TArray<FAsked>> Asked;
		for (int64 Cursor = Int(S, TEXT("cursor")); IsActive(S); --Limit)
		{
			if (!AskHere(C, S)) return false;
			if (Cursor >= Through || Limit <= 0 || !IsActive(S)) break;
			const FRow* E = EventAt(*C.Root, Cursor + 1);
			if (!E)
			{
				// The log has lost this event. Nobody can bring it back, so the run goes on behind it and the host can see it.
				S.SetNumberField(TEXT("cursor"), ++Cursor);
				S.SetNumberField(TEXT("missed"), Int(S, TEXT("missed")) + 1);
				continue;
			}
			const int64 Time = FMath::Min(Int(*E, TEXT("at")), Int(S, TEXT("paused_at"), MAX_int64));
			if (!Before(C, S, Time)) return false;
			if (!IsActive(S)) break;
			S.SetNumberField(TEXT("clock"), FMath::Max(Int(S, TEXT("clock")), Time));
			S.SetNumberField(TEXT("cursor"), ++Cursor);
			if (TakenAhead(S, Cursor, true)) continue;
			const FString Name = Str(*E, TEXT("event"));
			if (const FRow* Day = Name == TEXT("day_started") ? Obj(S, TEXT("last_day")) : nullptr; Day && Str(*Day, TEXT("clock")) == Str(*E, TEXT("clock")) &&
				Int(*E, TEXT("day")) >= Int(*Day, TEXT("first_invalid_day")))
			{
				NameBlocking(S, false);
				return Finalize(C, S, TEXT("failed"), {}, TEXT("deadline"));
			}
			if (!Apply(C, S, *E)) return false;
			if (IsActive(S) && ClosesGroup(S, *E)) return Finalize(C, S, TEXT("failed"), {}, TEXT("owner_gone"));
			// A crew can become too small for its quorum, or large enough again.
			if (Name == TEXT("membership_changed") && Str(*E, TEXT("group")) == Str(S, TEXT("owner")) && !FollowPresence(C, S, Int(*E, TEXT("at")))) return false;
			if (IsActive(S)) AskAfter(*C.Root, S, Name, Asked);
		}
		if (!IsActive(S)) return C.Error.IsEmpty();
		const bool bOpened = S.HasField(TEXT("opened"));
		S.RemoveField(TEXT("opened"));
		if (Int(S, TEXT("cursor")) < End)
		{
			// Between the place where a step has opened and the end of the log its answer can have changed. Nobody has waited for
			// that, so it is asked once more there.
			if (const FRow* Last = bOpened ? EventAt(*C.Root, End) : nullptr)
			{
				auto& Mark = Ensure(S, TEXT("again"));
				Mark.SetNumberField(TEXT("seq"), End);
				Mark.SetNumberField(TEXT("at"), Int(*Last, TEXT("at")));
			}
			return C.Error.IsEmpty();
		}
		// The final instant remains open until the host has moved strictly beyond it.
		const int64 Now = Int(S, TEXT("paused_at"), C.Now);
		if (!Before(C, S, Now) || !IsActive(S)) return C.Error.IsEmpty();
		const int64 Clock = Int(S, TEXT("clock"));
		bool bMoved = false;
		S.SetNumberField(TEXT("clock"), FMath::Max(Clock, Now));
		{
			TGuardValue<bool> Outer(C.bLiveQuestion, false);
			if (!SettleLive(C, S, {}, false, &bMoved)) return false;
			for (const TCHAR* Field : {TEXT("ask"), TEXT("again")}) S.RemoveField(Field);
			// An answer that changes with the clock alone has to be asked again without an event.
			if (C.bLiveQuestion && IsActive(S)) S.SetBoolField(TEXT("live"), true);
			else S.RemoveField(TEXT("live"));
		}
		// A look that finds nothing leaves no trace.
		if (!bMoved) S.SetNumberField(TEXT("clock"), Clock);
		return true;
	}

	// ---- Counting again

	// A second cursor rebuilds only live attempts. Published progress, earned terms
	// and terminal decisions remain untouched until the final page commits.
	bool Recount(FESGContext& C, FRow& S, const FRow& A)
	{
		if (Bool(A, TEXT("cancel")))
		{
			if (!S.HasField(TEXT("recount"))) return C.Fail(TEXT("recount_unavailable"));
			S.RemoveField(TEXT("recount"));
			return true;
		}
		const int64 Limit = Positive(A, TEXT("limit"), 64, 128);
		if (!Limit) return C.Fail(TEXT("invalid_page"));
		if (!S.HasField(TEXT("recount")))
		{
			auto Draft = Clone(Ensure(S, TEXT("progress")));
			int64 First = Int(S, TEXT("cursor"));
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const auto& Def = *AsRow(V);
				auto& Attempt = Ensure(*Draft, Str(Def, TEXT("quest_step_id")));
				const FString Status = Str(Attempt, TEXT("status"));
				const bool bEarly = CountsEarly(Def);
				if (!Def.HasField(TEXT("event")) || (Status != TEXT("open") && !(bEarly && (Status.IsEmpty() || Status == TEXT("suspended"))))) continue;
				int64 From = Int(Attempt, bEarly ? TEXT("from") : TEXT("opened_after"), -1);
				if (Bool(Def, TEXT("since_admission"))) From = FMath::Max(From, Int(S, TEXT("backfill_through")));
				if (From < Trimmed(*C.Root)) return C.Fail(TEXT("history_unavailable"));
				First = FMath::Min(First, From);
				const auto* Base = Obj(Attempt, TEXT("baseline"));
				for (const TCHAR* Field : {TEXT("count"), TEXT("seen"), TEXT("credited"), TEXT("by_subject"), TEXT("hands"), TEXT("contributions"), TEXT("last_actor"),
					TEXT("ignored"), TEXT("ignored_seq"), TEXT("ignored_reason")})
				{
					Attempt.RemoveField(Field);
					if (Base && Base->HasField(Field))
					{
						if (const auto* Data = Obj(*Base, Field)) Attempt.SetObjectField(Field, Clone(*Data));
						else Attempt.SetField(Field, Base->Values[Field]);
					}
				}
			}
			auto& Next = Ensure(S, TEXT("recount"));
			Next.SetObjectField(TEXT("progress"), Draft);
			Next.SetNumberField(TEXT("cursor"), First);
			Next.SetNumberField(TEXT("through"), Int(S, TEXT("cursor")));
		}
		auto& Pending = Ensure(S, TEXT("recount"));
		const int64 Through = Int(Pending, TEXT("through"));
		if (Int(S, TEXT("cursor")) != Through) return C.Fail(TEXT("evidence_conflict"));
		int64 Cursor = Int(Pending, TEXT("cursor"));
		FRow Work(S);
		Work.SetField(TEXT("progress"), Pending.Values[TEXT("progress")]);
		for (int32 I = 0; Cursor < Through && I < Limit; ++I)
		{
			const auto* E = EventAt(*C.Root, ++Cursor);
			if (!E) return C.Fail(TEXT("history_unavailable"));
			if (!Apply(C, Work, *E, true)) return false;
		}
		if (Cursor < Through) Pending.SetNumberField(TEXT("cursor"), Cursor);
		else
		{
			S.SetField(TEXT("progress"), Work.Values[TEXT("progress")]);
			S.RemoveField(TEXT("recount"));
			// The new counts know nothing of events behind this place, so those count when they are read.
			S.RemoveField(TEXT("ahead"));
			S.SetNumberField(TEXT("recounted_through"), Through);
		}
		return true;
	}

	// ---- The beginning

	FString OwnerOfOffer(const FESGContext& C, const FRow& A) { return Str(A, TEXT("owner"), Str(A, TEXT("holder")) == TEXT("world") ? FString(TEXT("world")) : C.Issuer); }

	bool Offer(FESGContext& C, const FRow& Args, TSharedRef<FRow>& Out)
	{
		if (Args.HasField(TEXT("steps"))) return Prepared(C, Args, Out);
		const FRow* Known = Definition(*C.Root, Str(Args, TEXT("quest_id")));
		const FRow* Terms = Known && !Bool(*Known, TEXT("retired")) ? Obj(*Known, TEXT("terms")) : nullptr;
		if (!Terms) return C.Fail(TEXT("missing_definition"));
		// A run that carries the number of another version would be changed wrongly later.
		if (Args.HasField(TEXT("version")) && Int(Args, TEXT("version")) != Int(*Known, TEXT("version"))) return C.Fail(TEXT("version_conflict"));
		auto Whole = MakeShared<FRow>(*Terms);
		// Somebody who accepts by hand does not wait for the event that would begin it.
		if (Whole->HasField(TEXT("begins_for"))) Whole->RemoveField(TEXT("begins"));
		Whole->RemoveField(TEXT("begins_for"));
		// What this start adds or changes belongs to the run. A later version of the quest leaves it alone.
		TArray<FValue> Own;
		static const TSet<FString> ByName{TEXT("do"), TEXT("when"), TEXT("run"), TEXT("quest_id"), TEXT("version"), TEXT("owner"), TEXT("args"), TEXT("roles"), TEXT("after"), TEXT("begins"), TEXT("source")};
		for (const FString& Field : SortedKeys(Args))
			if (!ByName.Contains(Field)) Own.Add(MakeShared<FJsonValueString>(Field));
		if (Own.Num()) Whole->SetArrayField(TEXT("own"), Own);
		for (const auto& Pair : Args.Values)
		{
			const FRow* More = Pair.Key == TEXT("args") || Pair.Key == TEXT("roles") ? AsRow(Pair.Value) : nullptr;
			const FRow* Base = More ? Obj(*Whole, FString(*Pair.Key)) : nullptr;
			if (!Base)
			{
				Whole->SetField(Pair.Key, Pair.Value);
				continue;
			}
			auto Both = MakeShared<FRow>(*Base);
			for (const auto& Entry : More->Values) Both->SetField(Entry.Key, Entry.Value);
			Whole->SetObjectField(Pair.Key, Both);
		}
		return Prepared(C, *Whole, Out);
	}

	int64 DayAt(const FRow& Root, const FString& Clock, int64 Now, int64 Seq)
	{
		if (Clock == TEXT("world")) return Day::Read(Root).DayAt(Now);
		const FRow* Rules = Obj(Root, TEXT("rules"));
		const FRow* All = Rules ? Obj(*Rules, TEXT("calendars")) : nullptr;
		const FRow* Calendar = All ? Obj(*All, Clock) : nullptr;
		if (!Calendar) return -1;
		// Each new day is one event. The first one behind the place tells which day it has ended.
		if (Seq != MAX_int64)
			for (int64 I = Seq + 1, End = Committed(Root); I <= End; ++I)
				if (const FRow* E = EventAt(Root, I); E && Str(*E, TEXT("event")) == TEXT("day_started") && Str(*E, TEXT("clock")) == Clock) return Int(*E, TEXT("day")) - 1;
		return Int(*Calendar, TEXT("day"));
	}

	bool MayAccept(const FESGContext& C, const FRow& A, const FString& Owner)
	{
		if ((!C.bResolvedIntent && !C.VisibleQuestions) || Owner == C.Issuer) return true;
		// Any member may accept for a crew that lets its members act.
		FRow Crew;
		Crew.SetStringField(TEXT("owner"), Owner);
		for (const TCHAR* Field : {TEXT("holder"), TEXT("members_act")})
			if (A.HasField(Field)) Crew.SetField(Field, A.TryGetField(Field));
		return HasGroup(Crew) && MayAct(*C.Root, Crew, C.Issuer);
	}

	/** The last world millisecond of a quest that ends at a fixed time, or 0. */
	static int64 LastMoment(const FRow& A) { return A.HasField(TEXT("day_ms")) ? Int(A, TEXT("day_ms")) * Int(A, TEXT("first_invalid_day")) - 1 : Int(A, TEXT("deadline")); }

	/** True for a start whose steps can count something that happened before. */
	static bool LooksBack(const FRow& A)
	{
		return A.HasField(TEXT("after")) || A.HasField(TEXT("begins")) || Str(A, TEXT("reuse")) == TEXT("lifetime") ||
			Arr(A, TEXT("steps")).ContainsByPredicate([](const FValue& V) { return AsRow(V) && CountsEarly(*AsRow(V)); });
	}

	bool Admit(FESGContext& C, const FRow& A, const FString& Owner, const FMoment& When, int64& NextAt, FRow& Past)
	{
		const FString Quest = Str(A, TEXT("quest_id")), Slot = Str(A, TEXT("exclusion")), Cycle = Str(A, TEXT("cycle"));
		const FRow& Root = *C.Root;
		// A quest that begins by itself begins at its event, however late somebody reads it.
		const int64 Now = FMath::Min(C.Now, When.Clock);
		FRow Me;
		Me.SetStringField(TEXT("owner"), Owner);
		Me.SetStringField(TEXT("quest_id"), Quest);
		if (A.HasField(TEXT("holder"))) Me.SetField(TEXT("holder"), A.TryGetField(TEXT("holder")));
		int64 Generation = Int(A, TEXT("generation"), 1);
		if (HasGroup(Me) && !A.HasField(TEXT("generation")))
			if (const FRow* Rules = Obj(OtherRows(C), TEXT("rules")))
				if (const FRow* Rosters = Obj(*Rules, TEXT("rosters")))
					if (const FRow* Roster = Obj(*Rosters, Owner)) Generation = Int(*Roster, TEXT("generation"), 1);
		Me.SetNumberField(TEXT("generation"), Generation);

		// The reasons have a fixed order, whatever order the runs lie in. A time is only given when nothing else than
		// waiting is needed.
		int32 Rank = MAX_int32;
		FString Reason;
		bool bWaits = true;
		NextAt = -1;
		auto No = [&](int32 Order, const TCHAR* Word, int64 At = -1)
		{
			bWaits &= At >= 0;
			NextAt = FMath::Max(NextAt, At);
			if (Order >= Rank) return;
			Rank = Order;
			Reason = Word;
		};
		int64 Runs = 0, Most = Int(A, TEXT("most_runs")), Cursor = 0;
		auto Cap = [&](const FRow& Row) { if (const int64 Limit = Int(Row, TEXT("most_runs"))) Most = Most ? FMath::Min(Most, Limit) : Limit; };
		auto Rest = [&](int64 Until) { if (Now < Until) No(4, TEXT("quest_cooldown"), Until); };
		auto Day = [&](const FRow& Row, int64 Admitted)
		{
			const FRow* Once = Obj(Row, TEXT("once_per"));
			// An earlier version accepted a quest before its calendar was made.
			if (!Once || Admitted < 0) return;
			const int64 Days = Int(*Once, TEXT("days"), 1), Today = DayAt(OtherRows(C), Str(*Once, TEXT("clock")), Now, When.Seq);
			// Either once in every so many days, or again so many days after the last time.
			if (Today >= 0 && (Bool(*Once, TEXT("rolling")) ? Today < Admitted + Days : Today / Days == Admitted / Days)) No(4, TEXT("quest_cooldown"));
		};
		const bool bWorldSlot = Str(A, TEXT("exclusion_for")) == TEXT("world");
		TArray<FValue> Closing;
		EachRun(Root, [&](const FString& Run, const FRow& Prior)
		{
			const bool bMine = Str(Prior, TEXT("owner")) == Owner && Int(Prior, TEXT("generation"), 1) == Generation;
			const FString Status = Str(Prior, TEXT("status")), Open = Str(Prior, TEXT("open_claims"));
			// A finished run that nobody handed in can make room for the next one. Then it counts as done.
			const bool bReleased = Status == TEXT("ready") && Open == TEXT("release");
			if (IsOpen(Prior) && !bReleased && !Slot.IsEmpty() && Str(Prior, TEXT("exclusion")) == Slot &&
				(bMine || bWorldSlot || Str(Prior, TEXT("exclusion_for")) == TEXT("world"))) No(0, TEXT("slot_occupied"));
			if (!bMine || Str(Prior, TEXT("quest_id")) != Quest) return true;
			Cursor = FMath::Max(Cursor, Reached(Root, Run, Prior));
			if (Prior.HasField(TEXT("trigger_seq"))) Ensure(Past, TEXT("triggers")).SetBoolField(LexToString(Int(Prior, TEXT("trigger_seq"))), true);
			if (Status == TEXT("retired")) return true;
			++Runs;
			Cap(Prior);
			if (Bool(Prior, TEXT("failure_pending"))) No(1, TEXT("unpaid_failure"));
			if (bReleased) Closing.Add(MakeShared<FJsonValueString>(Run));
			else if (IsOpen(Prior)) No(2, TEXT("quest_already_taken"));
			if (Open == TEXT("clear") && Owes(Prior)) No(3, TEXT("unclaimed_reward"));
			if (const int64 Period = Int(Prior, TEXT("period"))) Rest(Later(Int(Prior, TEXT("admitted")) / Period * Period, Period));
			Rest(Later(Int(Prior, TEXT("ended_at")), Status == TEXT("failed") ? Int(Prior, TEXT("failure_rest"), Int(Prior, TEXT("rest"))) : Int(Prior, TEXT("rest"))));
			Day(Prior, Int(Prior, TEXT("admitted_day"), -1));
			if (!Cycle.IsEmpty() && Str(Prior, TEXT("cycle")) == Cycle) No(5, TEXT("cycle_used"));
			const FString Repeats = Str(Prior, TEXT("repeats"));
			if ((bReleased || !IsOpen(Prior)) && Repeats != TEXT("always") && !(Status == TEXT("failed") && Repeats == TEXT("after_failure"))) No(6, TEXT("quest_already_taken"));
			return true;
		});
		if (const FRow* Gone = Remembered(Root, Me))
		{
			Runs += Int(*Gone, TEXT("runs"));
			Cap(*Gone);
			Rest(Int(*Gone, TEXT("rest_until")));
			Day(*Gone, Int(*Gone, TEXT("day"), -1));
			Cursor = FMath::Max(Cursor, Int(*Gone, TEXT("cursor")));
			if (!Cycle.IsEmpty() && Arr(*Gone, TEXT("cycles")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == Cycle; })) No(5, TEXT("cycle_used"));
			if (Bool(*Gone, TEXT("taken"))) No(6, TEXT("quest_already_taken"));
			for (const auto& V : Arr(*Gone, TEXT("triggers"))) Ensure(Past, TEXT("triggers")).SetBoolField(LexToString(int64(V->AsNumber())), true);
		}
		// A calendar that nobody has made has no days. Most of the time its name is misspelled, and the quest could then be
		// taken once for ever or would never end.
		const FRow* Once = Obj(A, TEXT("once_per"));
		for (const FString& Clock : {A.HasField(TEXT("first_invalid_day")) ? Str(A, TEXT("clock")) : FString(), Once ? Str(*Once, TEXT("clock")) : FString()})
			if (Id(Clock) && DayAt(OtherRows(C), Clock, Now) < 0) No(-1, TEXT("missing_calendar"));
		if (Most > 0 && Runs >= Most) No(7, TEXT("run_limit"));
		// Behind its last moment a quest could only cost the penalty, unless it looks at what happened before that.
		const int64 Limit = Int(A, TEXT("first_invalid_day")), End = LastMoment(A);
		if ((When.Seq != MAX_int64 || !LooksBack(A)) && ((End > 0 && End < Now) ||
			(A.HasField(TEXT("clock")) && Limit > 0 && DayAt(OtherRows(C), Str(A, TEXT("clock")), Now, When.Seq) >= Limit))) No(8, TEXT("deadline_passed"));
		if (!bWaits) NextAt = -1;
		Past.SetNumberField(TEXT("runs"), Runs);
		Past.SetNumberField(TEXT("cursor"), Cursor);
		Past.SetArrayField(TEXT("closing"), Closing);
		return Reason.IsEmpty() || C.Fail(Reason);
	}

	/** The event that begins the run: the first one behind the boundary that fits a pattern and has not begun a run before. */
	static int32 FindTrigger(FESGContext& C, const FRow& S, const FRow& A, const FRow& Past, int64& Cursor, int64 High, int64& At)
	{
		const FRow* Used = Obj(Past, TEXT("triggers"));
		const FNames Names{&S, RolesAt(S), {}};
		const int64 End = Committed(*C.Root);
		while (Cursor < High)
		{
			// The plan that starts the run may have emitted the event itself, one step earlier.
			const FRow* E = Cursor < End ? EventAt(*C.Root, Cursor + 1) : C.Events[int32(Cursor - End)]->AsObject().Get();
			++Cursor;
			if (!E) { C.Fail(TEXT("history_unavailable")); return INDEX_NONE; }
			if (Used && Used->HasField(LexToString(Cursor))) continue;
			const int32 Found = Arr(A, TEXT("begins")).IndexOfByPredicate([&](const FValue& V) { return Matches(*AsRow(V), *E, Names); });
			if (Found == INDEX_NONE) continue;
			At = Int(*E, TEXT("at"));
			return Found;
		}
		C.Fail(TEXT("trigger_missing"));
		return INDEX_NONE;
	}

	void CloseReady(FESGContext& C, FRow& S)
	{
		S.SetStringField(TEXT("status"), TEXT("done"));
		S.SetNumberField(TEXT("ended_at"), C.Now);
		Tell(C, S, TEXT("quest_done"), Str(S, TEXT("quest_id")), C.Issuer, {});
	}

	void PinGraph(FRow& S, const FRow& A, const TArray<FValue>& Ordered, int64 Threshold)
	{
		S.SetStringField(TEXT("status"), TEXT("active"));
		S.SetStringField(TEXT("repeats"), Str(A, TEXT("repeats")));
		S.SetStringField(TEXT("ends"), Str(A, TEXT("ends")));
		S.SetBoolField(TEXT("can_give_up"), Bool(A, TEXT("can_give_up")));
		// A definition does not know when it will be accepted. Its limit begins with the opening of the run.
		S.SetNumberField(TEXT("deadline"), A.HasField(TEXT("time_limit")) ? Later(Int(S, TEXT("begun_at")), Int(A, TEXT("time_limit"))) : Int(S, TEXT("calendar_deadline"), Int(A, TEXT("deadline"))));
		S.SetNumberField(TEXT("needs_steps"), Threshold);
		S.SetBoolField(TEXT("needs_all"), !A.HasField(TEXT("needs_steps")));
		S.SetArrayField(TEXT("steps"), Ordered);
		S.SetArrayField(TEXT("rewards"), Arr(A, TEXT("rewards")));
	}

	bool Start(FESGContext& C, const FRow& Args) { return Accept(C, Args, nullptr); }

	bool Accept(FESGContext& C, const FRow& Args, const FRow* Cause)
	{
		TSharedRef<FRow> Whole = MakeShared<FRow>();
		if (!Offer(C, Args, Whole)) return false;
		// Another world can only go on with a quest that it knows word for word.
		static const TSet<FString> ByName{TEXT("do"), TEXT("when"), TEXT("run"), TEXT("quest_id"), TEXT("owner"), TEXT("after"), TEXT("begins"), TEXT("source")};
		if (Bool(*Whole, TEXT("travels")))
			for (const auto& Pair : Args.Values)
				if (!ByName.Contains(FString(*Pair.Key))) return C.Fail(TEXT("fixed_terms"));
		const FRow& A = *Whole;
		const FString RunId = Str(A, TEXT("run")), Quest = Str(A, TEXT("quest_id")), Owner = OwnerOfOffer(C, A);
		if (!OptionalIds(A, {TEXT("owner"), TEXT("reuse"), TEXT("cycle")}) || !IdList(A, TEXT("members")) || !OptionalIntegers(A, {TEXT("after")}, 0) ||
			!OptionalFields(A, EJson::Array, {TEXT("begins"), TEXT("rewards")})) return C.Fail(TEXT("invalid_quest"));
		if (!Id(RunId) || !Id(Quest) || !Id(Owner) || FindRun(*C.Root, RunId) || Arr(A, TEXT("steps")).IsEmpty()) return C.Fail(TEXT("invalid_quest"));
		if (!MayAccept(C, A, Owner)) return C.Fail(TEXT("quest_private"));
		const FString Reuse = Str(A, TEXT("reuse"), TEXT("fresh"));
		const FString Cycle = Str(A, TEXT("cycle"));
		if (Arr(A, TEXT("begins")).Num() > 32) return C.Fail(TEXT("invalid_trigger"));
		for (const auto& Pattern : Arr(A, TEXT("begins")))
			if (!AsRow(Pattern) || !ValidPattern(*AsRow(Pattern), NamesOf(A)) || !CheckFields(C, *AsRow(Pattern), TEXT("event subject filter"), TEXT("invalid_trigger"))) return C.Fail(TEXT("invalid_trigger"));
		if (Reuse != TEXT("fresh") && Reuse != TEXT("lifetime") && (Reuse != TEXT("cycle") || !Id(Cycle)))
			return C.Fail(TEXT("invalid_reuse"));
		if (!CheckCondition(C, A, TEXT("start_when")) || !CheckActions(C, A, TEXT("on_start"), TEXT("invalid_steps"))) return false;
		int64 NextAt = -1;
		FRow Past;
		const FMoment Began = Cause ? FMoment{Int(*Cause, TEXT("seq")), MAX_int64, Int(*Cause, TEXT("at"))} : FMoment();
		if (!Admit(C, A, Owner, Began, NextAt, Past)) return false;
		// Only a quest that comes back can run in a circle. A long story that an old save has already fulfilled comes to its
		// end by itself.
		if (C.Chain > 8 && Int(Past, TEXT("runs")) > 0) return C.Fail(TEXT("chain_limit"));
		TArray<FValue> Ordered;
		int64 Threshold = 0;
		if (!CompileGraph(C, A, Ordered, Threshold)) return false;

		// Evidence that this plan has already produced lies before the acceptance, although it is not committed yet.
		const int64 High = Latest(C), PriorEnd = Int(Past, TEXT("cursor")), Oldest = Trimmed(*C.Root);
		const bool bBegins = A.HasField(TEXT("begins"));
		// Without a boundary the search begins at the oldest event that is left. The trigger itself has to be there, not all before it.
		int64 Cursor = Int(A, TEXT("after"), Reuse == TEXT("lifetime") ? 0 : bBegins ? FMath::Max(PriorEnd, Oldest) : High);
		if (Cursor < 0 || Cursor > High) return C.Fail(TEXT("invalid_boundary"));
		if (Reuse != TEXT("lifetime") && Cursor < PriorEnd) return C.Fail(TEXT("reused_evidence"));
		if (Cursor < Oldest) return C.Fail(TEXT("history_unavailable"));

		BeginWatch(C);
		auto& S = EditRun(C, RunId);
		ON_SCOPE_EXIT
		{
			// A refused plan is thrown away as a whole. A native caller that goes on after a refusal finds no half run either.
			if (C.Error.IsEmpty()) return;
			ForgetWatch(C, RunId);
			Ensure(C.State(TEXT("quests")), TEXT("runs")).RemoveField(RunId);
		};
		S.SetStringField(TEXT("run"), RunId);
		S.SetStringField(TEXT("owner"), Owner);
		S.SetStringField(TEXT("quest_id"), Quest);
		S.SetStringField(TEXT("reuse"), Reuse);
		S.SetNumberField(TEXT("revision"), 0);
		if (!PinTerms(C, S, A)) return false;
		if (Cause) S.SetNumberField(TEXT("admitted"), Began.Clock);
		if (A.HasField(TEXT("own"))) S.SetField(TEXT("own"), A.TryGetField(TEXT("own")));
		int64 StartTime = C.Now;
		if (bBegins)
		{
			const int32 Trigger = FindTrigger(C, S, A, Past, Cursor, High, StartTime);
			if (Trigger == INDEX_NONE) return false;
			if (const int64 End = LastMoment(A); End > 0 && End < StartTime) return C.Fail(TEXT("deadline_passed"));
			S.SetNumberField(TEXT("trigger_seq"), Cursor);
			S.SetNumberField(TEXT("trigger_index"), Trigger);
		}
		if (Reuse == TEXT("cycle")) S.SetStringField(TEXT("cycle"), Cycle);
		S.SetNumberField(TEXT("opening"), Cursor);
		S.SetNumberField(TEXT("cursor"), Cursor);
		S.SetNumberField(TEXT("backfill_through"), High);
		S.SetNumberField(TEXT("clock"), StartTime);
		S.SetNumberField(TEXT("begun_at"), StartTime);
		// What happened before this moment and is written down later, for example by a job that was late, belongs to the time
		// before the quest.
		if (bBegins || Cursor == High) S.SetNumberField(TEXT("counts_from"), StartTime);
		// Somebody has watched for this definition too. Nothing that it asks about has changed since the event, or the quest
		// would have begun before that change.
		const FRow* Watched = Cause ? Definition(*C.Root, Quest) : nullptr;
		const bool bWatched = Watched && Int(*Watched, TEXT("asks_from"), MAX_int64) <= Cursor;
		if (A.HasField(TEXT("start_when")))
		{
			// A quest that begins by an event asks how things were at that event, not how they are when somebody reads it.
			FString Reason;
			FMoment When = bBegins ? FMoment{Cursor, MAX_int64, StartTime} : FMoment();
			When.bWatched = bWatched;
			const EAnswer Answer = Ask(C, S, {}, A.TryGetField(TEXT("start_when")), When, Reason);
			if (Answer == EAnswer::Open) return C.Fail(Reason == TEXT("changed_since") ? TEXT("history_unavailable") : TEXT("unknown"));
			if (Answer == EAnswer::No) return C.Fail(TEXT("quest_locked"));
		}
		if (const FRow* Once = Obj(S, TEXT("once_per"))) S.SetNumberField(TEXT("admitted_day"), DayAt(OtherRows(C), Str(*Once, TEXT("clock")), StartTime, Began.Seq));
		S.SetNumberField(TEXT("begun_day"), DayAt(OtherRows(C), TEXT("world"), StartTime));
		if (C.Chain > 0) S.SetNumberField(TEXT("chain"), C.Chain);
		PinGraph(S, A, Ordered, Threshold);
		int64 First = Cursor;
		for (const auto& V : Ordered)
			if (CountsEarly(*AsRow(V)))
			{
				auto& P = Ensure(Ensure(S, TEXT("progress")), Str(*AsRow(V), TEXT("quest_step_id")));
				if (!Boundary(C, S, *AsRow(V), P, High)) return false;
				First = FMath::Min(First, Int(P, TEXT("from")));
			}
		S.SetNumberField(TEXT("cursor"), First);
		PinCrew(C, S);
		// Whoever has taken it for the others, or whose deed has begun it.
		if (const FString Taker = Cause ? ActorOf(*Cause) : C.Issuer; Id(Taker) && Taker != Owner && (!KnowsCrew(S) || InCrew(*C.Root, S, Taker))) S.SetStringField(TEXT("taker"), Taker);
		FRow Payload;
		Payload.SetStringField(TEXT("run"), RunId);
		Payload.SetStringField(TEXT("subject"), Quest);
		Payload.SetStringField(TEXT("quest_id"), Quest);
		Payload.SetStringField(TEXT("owner"), Owner);
		Payload.SetNumberField(TEXT("opening"), Cursor);
		Payload.SetNumberField(TEXT("revision"), 1);
		Payload.SetStringField(TEXT("cause"), C.Request);
		if (bBegins) Payload.SetNumberField(TEXT("trigger_seq"), Cursor);
		C.Emit(TEXT("quest_started"), Payload);
		S.SetBoolField(TEXT("writing"), true);
		// Somebody can be away already.
		if (!FollowPresence(C, S, StartTime)) return false;
		KeepPlace(C, RunId);
		if (bWatched && S.HasField(TEXT("asks_from"))) S.SetNumberField(TEXT("asks_from"), Cursor);
		if (A.HasField(TEXT("on_start")))
		{
			// The costs belong to the one who gets the quest, not to the one who hands it out. A start that was refused draws
			// the same again, whatever name the next try gives to the run.
			const FNames Names{&S, LastRoles(S), {}};
			const FString Key = FString::Printf(TEXT("start|%s|%s|%lld|%lld"), *Owner, *Quest, Int(Past, TEXT("runs")), Cause ? Cursor : PriorEnd);
			TGuardValue<int64> Round(C.Chain, Cause || C.Chain > 0 ? C.Chain + 1 : 0);
			if (!HostSteps(C, Owner, Arr(A, TEXT("on_start")), [&](const FString& Token) { return Names.Find(Token); }, Key, false)) return false;
		}
		for (const auto& V : Arr(Past, TEXT("closing")))
		{
			auto& Ready = EditRun(C, V->AsString());
			CloseReady(C, Ready);
			Ready.SetNumberField(TEXT("revision"), Int(Ready, TEXT("revision")) + 1);
			Close(C, Ready);
			PlanRewards(C, V->AsString(), !Cause);
		}
		auto& Run = EditRun(C, RunId);
		if (!SettleGraph(C, Run, C.Issuer)) return false;
		if (First >= High && !ReadEvents(C, Run, First, 0)) return false;
		Run.RemoveField(TEXT("writing"));
		Run.SetNumberField(TEXT("revision"), 1);
		Close(C, Run);
		KeepPlace(C, RunId);
		PlanRewards(C, RunId, !Cause);
		const FRow& Final = *FindRun(*C.Root, RunId);
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("run"), RunId);
		C.Output->SetStringField(TEXT("status"), Str(Final, TEXT("status")));
		C.Output->SetNumberField(TEXT("revision"), Int(Final, TEXT("revision")));
		C.Output->SetNumberField(TEXT("opening"), Cursor);
		return C.Error.IsEmpty();
	}

	// ---- What people and the host do with a run

	static bool Exchange(FESGContext& C, const FString& Run, const FRow& A)
	{
		const FString Name = Str(A, TEXT("quest_step_id"));
		auto& S = EditRun(C, Run);
		if (!MayAct(*C.Root, S, C.Issuer) || !IsActive(S) || Int(A, TEXT("revision"), -1) != Int(S, TEXT("revision"))) return C.Fail(TEXT("hand_in_unavailable"));
		const FRow* Step = StepOf(S, Name);
		const FRow* Known = ProgressOf(S, Name);
		if (!Step || !Known || !Step->HasField(TEXT("hand_in"))) return C.Fail(TEXT("hand_in_unavailable"));
		if (Str(*Known, TEXT("status")) != TEXT("open") || Int(*Known, TEXT("attempt")) != Int(A, TEXT("attempt"))) return C.Fail(TEXT("stale_attempt"));
		FString Reason;
		if (Step->HasField(TEXT("fail_when")) && Ask(C, S, Name, Step->TryGetField(TEXT("fail_when")), {}, Reason, {}, C.Issuer) != EAnswer::No) return C.Fail(TEXT("hand_in_unavailable"));
		if (Step->HasField(TEXT("done_when")) && Ask(C, S, Name, Step->TryGetField(TEXT("done_when")), {}, Reason, {}, C.Issuer) != EAnswer::Yes) return C.Fail(TEXT("hand_in_unavailable"));
		const int64 Target = TargetOf(*Step), Have = Int(*Known, TEXT("count"));
		int64 Units = Target - Have;
		if (A.HasField(TEXT("count")))
		{
			if (!Bool(*Step, TEXT("partial")) || !Positive(A, TEXT("count"), 0, MaxUnits)) return C.Fail(TEXT("invalid_exchange"));
			Units = FMath::Min(Units, Int(A, TEXT("count")));
		}
		double Value = 0;
		if (!Meter(C, S, *Step, Value, {}, nullptr, C.Issuer)) return C.Fail(TEXT("unknown"));
		if (Value < double(Units)) return C.Fail(TEXT("insufficient"));
		const FNames Names{&S, LastRoles(S), Name, C.Issuer};
		const FString Key = FString::Printf(TEXT("%s|%lld|%s|%lld|%lld"), *Run, Int(S, TEXT("opening")), *Name, Int(*Known, TEXT("attempt")), Have);
		if (!HostSteps(C, C.Issuer, TArray<FValue>(Arr(*Step, TEXT("hand_in"))), [&](const FString& Token)
		{
			// What one side gains the other one loses. An action cannot turn a number around itself.
			return Token == TEXT("$count") || Token == TEXT("$taken") ? FValue(MakeShared<FJsonValueNumber>(double(Token == TEXT("$count") ? Units : -Units))) : Names.Find(Token);
		}, Key, true)) return false;
		if (!FindRun(*C.Root, Run)) return C.Fail(TEXT("missing_quest"));
		auto& Now = EditRun(C, Run);
		auto& P = Ensure(Ensure(Now, TEXT("progress")), Name);
		P.SetNumberField(TEXT("count"), Have + Units);
		P.SetStringField(TEXT("last_actor"), C.Issuer);
		AddShare(P, C.Issuer, Units);
		Now.SetBoolField(TEXT("played"), true);
		if (Have + Units < Target) return true;
		return Complete(C, Now, *StepOf(Now, Name), P, C.Issuer, {}, true) && SettleGraph(C, Now, C.Issuer) && ReadEvents(C, Now, Int(Now, TEXT("cursor")), 0);
	}

	/** The host decides a step: a scene that cannot take place, a person who is gone, a mistake in the content. */
	static bool SetStep(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Name = Str(A, TEXT("quest_step_id")), Status = Str(A, TEXT("status")), Actor = Str(A, TEXT("actor"));
		const FRow* Step = StepOf(S, Name);
		if (!Step || !IsActive(S) || !OptionalIds(A, {TEXT("actor"), TEXT("reason")})) return C.Fail(TEXT("step_unavailable"));
		auto& P = Ensure(Ensure(S, TEXT("progress")), Name);
		const FString Before = Str(P, TEXT("status"));
		const FString Reason = Str(A, TEXT("reason"), TEXT("host"));
		if (Status == TEXT("done"))
		{
			if (Before != TEXT("open")) return C.Fail(TEXT("step_unavailable"));
			P.SetNumberField(TEXT("count"), TargetOf(*Step));
			if (!Actor.IsEmpty()) P.SetStringField(TEXT("last_actor"), Actor);
			if (!Complete(C, S, *Step, P, Actor, {}, true)) return false;
			P.SetStringField(TEXT("reason"), Reason);
		}
		else if (Status == TEXT("skipped"))
		{
			if (!SkipStep(C, S, Name, *Reason)) return C.Fail(TEXT("step_unavailable"));
		}
		else if (Status == TEXT("failed") && (Before.IsEmpty() || Before == TEXT("open") || Before == TEXT("suspended"))) FailStep(P, *Reason);
		else return C.Fail(TEXT("step_unavailable"));
		return SettleGraph(C, S, Actor) && ReadEvents(C, S, Int(S, TEXT("cursor")), 0);
	}

	void Describe(FESGContext& C, const FString& Run, bool bHost, FRow& Out)
	{
		const FRow& S = *FindRun(*C.Root, Run);
		// A window of a player changes only with the quest. The reading position moves with every event of the world.
		const bool bGuest = C.bResolvedIntent || C.VisibleQuestions;
		if (bHost || AllowedViewer(*C.Root, S, C.Issuer))
		{
			const bool bOwner = Str(S, TEXT("owner")) == C.Issuer;
			Out.SetStringField(TEXT("status"), Str(S, TEXT("status")));
			Out.SetStringField(TEXT("quest_id"), Str(S, TEXT("quest_id")));
			Out.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")));
			if (S.HasField(TEXT("travelling"))) Out.SetBoolField(TEXT("travelling"), true);
			for (const TCHAR* Field : {TEXT("version"), TEXT("deadline"), TEXT("paused_at"), TEXT("paused_ms"), TEXT("reason"), TEXT("args"), TEXT("data")})
				if (S.HasField(Field)) Out.SetField(Field, S.Values[Field]);
			if (const auto Missing = BlockingFor(S, bHost); Missing.Num() || (bHost && S.HasField(TEXT("blocking")))) Out.SetArrayField(TEXT("blocking"), Missing);
			if (const FRow* Lost = bHost ? Obj(S, TEXT("lost")) : nullptr; Lost && Lost->Values.Num())
			{
				TArray<FValue> Roles;
				for (const FString& Role : SortedKeys(*Lost)) Roles.Add(MakeShared<FJsonValueString>(Role));
				Out.SetArrayField(TEXT("lost"), Roles);
			}
			if (bOwner || bHost)
			{
				for (const TCHAR* Field : {TEXT("failure_pending"), TEXT("failure_receipt"), TEXT("opening"), TEXT("trigger_index"), TEXT("recounted_through")})
					if (S.HasField(Field)) Out.SetField(Field, S.Values[Field]);
				if (!bGuest) Out.SetNumberField(TEXT("cursor"), Reached(*C.Root, Run, S));
				if (const auto* Draft = Obj(S, TEXT("recount")))
				{
					Out.SetNumberField(TEXT("recount_cursor"), Int(*Draft, TEXT("cursor")));
					Out.SetNumberField(TEXT("through"), Int(*Draft, TEXT("through")));
				}
			}
			for (const TCHAR* Field : {TEXT("held"), TEXT("missed")})
				if (bHost && S.HasField(Field)) Out.SetField(Field, S.TryGetField(Field));
			Out.SetBoolField(TEXT("backfilling"), IsActive(S) && Reached(*C.Root, Run, S) < Int(S, TEXT("backfill_through")));
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const auto& D = *AsRow(V);
				const FString Name = Str(D, TEXT("quest_step_id"));
				const FRow* P = ProgressOf(S, Name);
				if (Bool(D, TEXT("hidden")) || !P || Str(*P, TEXT("status")).IsEmpty()) continue;
				// A way that never opened would tell the player what could have been.
				if (!bHost && !Int(*P, TEXT("attempt"))) continue;
				auto& Item = Ensure(Ensure(Out, TEXT("steps")), Name);
				Item.SetNumberField(TEXT("count"), Int(*P, TEXT("count")));
				Item.SetNumberField(TEXT("attempt"), Int(*P, TEXT("attempt")));
				Item.SetNumberField(TEXT("target"), TargetOf(D));
				Item.SetStringField(TEXT("status"), Str(*P, TEXT("status")));
				for (const TCHAR* Field : {TEXT("due"), TEXT("reason")})
					if (P->HasField(Field)) Item.SetField(Field, P->TryGetField(Field));
				if (Str(*P, TEXT("status")) == TEXT("open") && WaitsForRole(S, D)) Item.SetStringField(TEXT("reason"), TEXT("role_lost"));
				if ((bHost || bOwner) && !bGuest)
					for (const TCHAR* Field : {TEXT("ignored"), TEXT("ignored_seq"), TEXT("ignored_reason"), TEXT("unknown")})
						if (P->HasField(Field)) Item.SetField(Field, P->TryGetField(Field));
				if (D.HasField(TEXT("data"))) Item.SetField(TEXT("data"), D.TryGetField(TEXT("data")));
				if (Str(*P, TEXT("status")) == TEXT("open") && !Bool(D, TEXT("quiet")) && !D.HasField(TEXT("show_role")) &&
					Id(Str(D, TEXT("poi")))) Item.SetStringField(TEXT("poi"), Str(D, TEXT("poi")));
			}
		}
		VisibleClaims(S, C.Issuer, Out);
	}

	static bool HasClaims(const FRow& S, const FString& Person)
	{
		FRow Own;
		VisibleClaims(S, Person, Own);
		return Own.Values.Num() > 0;
	}

	static bool View(FESGContext& C, const FRow& A)
	{
		const FString Run = Str(A, TEXT("run"));
		const FRow* S = FindRun(*C.Root, Run);
		// A viewer cannot tell a run of somebody else from one that does not exist.
		const bool bGuest = C.bResolvedIntent || C.VisibleQuestions;
		if (!S || (!AllowedViewer(*C.Root, *S, C.Issuer) && !HasClaims(*S, C.Issuer))) return C.Fail(S || bGuest ? TEXT("quest_private") : TEXT("missing_quest"));
		Describe(C, Run, false, *C.Output);
		return true;
	}

	enum class EOp { Advance, Claim, GiveUp, TurnIn, Recount, Change, Recover, Track, Pause, Resume, HandIn,
		Select, Auto, Fail, Penalty, Upgrade, Assign, Forfeit, Step, Retire };

	static constexpr bool ReadsFirst(EOp Op)
	{
		return Op == EOp::Advance || Op == EOp::Pause || Op == EOp::Resume || Op == EOp::HandIn || Op == EOp::Upgrade || Op == EOp::Change || Op == EOp::Recover || Op == EOp::Step;
	}
	static constexpr bool HostsOnly(EOp Op) { return Op == EOp::Assign || Op == EOp::Forfeit || Op == EOp::Step || Op == EOp::Retire; }
	/** What the host does with the run of somebody else answers with the whole state. */
	static constexpr bool TellsHost(EOp Op) { return HostsOnly(Op) || Op == EOp::Advance || Op == EOp::Upgrade || Op == EOp::Fail || Op == EOp::Change; }
	/** Ending a run and paying what it owes never depends on evidence that still has to be read. */
	static constexpr bool NeedsNoReader(EOp Op) { return Op == EOp::Claim || Op == EOp::Auto || Op == EOp::Track || Op == EOp::Fail || Op == EOp::Retire || Op == EOp::Assign || Op == EOp::Forfeit || Op == EOp::Select; }

	static bool End(FESGContext& C, const FString& Run, const FRow& A, EOp Op)
	{
		FString Refusal;
		// What the player did before giving up still counts. If it cannot be read, that must not keep the quest alive.
		if (Op == EOp::GiveUp && !EditRun(C, Run).HasField(TEXT("held")) && C.Attempt([&]
		{
			auto& S = EditRun(C, Run);
			return ReadEvents(C, S, Committed(*C.Root), 256);
		}, Refusal))
		{
			const FRow& Now = *FindRun(*C.Root, Run);
			if (IsActive(Now) && Int(Now, TEXT("cursor")) < Committed(*C.Root)) return C.Fail(TEXT("advance_required"));
		}
		auto& S = EditRun(C, Run);
		if (!IsActive(S) || (Op == EOp::GiveUp && (!MayAct(*C.Root, S, C.Issuer) || !Bool(S, TEXT("can_give_up")))) ||
			(Op == EOp::Fail && C.bResolvedIntent) || !OptionalIds(A, {TEXT("reason")})) return C.Fail(TEXT("cannot_abandon"));
		S.SetNumberField(TEXT("clock"), FMath::Max(Int(S, TEXT("clock")), C.Now));
		if (Op == EOp::Retire) return Finalize(C, S, TEXT("retired"), {}, Str(A, TEXT("reason"), TEXT("retired")));
		return Finalize(C, S, TEXT("failed"), C.Issuer, Op == EOp::GiveUp ? FString(TEXT("abandoned")) : Str(A, TEXT("reason"), TEXT("failed")));
	}

	static bool PayPenalty(FESGContext& C, const FString& Run)
	{
		const FRow& S = *FindRun(*C.Root, Run);
		return MayAct(*C.Root, S, C.Issuer) ? TakePenalty(C, Run) : C.Fail(TEXT("no_obligation"));
	}

	/** A timer of the project that names an attempt or a deadline which is no longer the current one has nothing to do. */
	static bool IsStaleTimer(const FRow& S, const FRow& A)
	{
		if (!A.HasField(TEXT("due"))) return false;
		const FRow* P = ProgressOf(S, Str(A, TEXT("quest_step_id")));
		return !IsActive(S) || !P || Str(*P, TEXT("status")) != TEXT("open") || Int(*P, TEXT("attempt")) != Int(A, TEXT("attempt")) ||
			Int(*P, TEXT("due"), -1) != Int(A, TEXT("due"), -2) || S.HasField(TEXT("paused_at"));
	}

	template<EOp Op>
	static bool Act(FESGContext& C, const FRow& A)
	{
		const FString Run = Str(A, TEXT("run"));
		const FRow* Known = FindRun(*C.Root, Run);
		const bool bGuest = C.bResolvedIntent;
		if (HostsOnly(Op) && bGuest) return C.Fail(TEXT("host_only"));
		if (!Known || (bGuest && !AllowedViewer(*C.Root, *Known, C.Issuer) && !MayAct(*C.Root, *Known, C.Issuer) && !HasClaims(*Known, C.Issuer)))
			return C.Fail(bGuest ? TEXT("quest_private") : TEXT("missing_quest"));
		if (Bool(*Known, TEXT("writing"))) return C.Fail(TEXT("quest_busy"));
		if (Op == EOp::Advance && bGuest && !AllowedViewer(*C.Root, *Known, C.Issuer)) return C.Fail(TEXT("quest_private"));
		if (Op == EOp::Auto && Paid(*Known, C.Issuer, Str(A, TEXT("reward_id")))) return true;
		if (Op == EOp::Advance && IsStaleTimer(*Known, A))
		{
			Describe(C, Run, !bGuest, *C.Output);
			C.Output->SetBoolField(TEXT("stale"), true);
			return true;
		}
		if (Known->HasField(TEXT("recount")) && Op != EOp::Recount && !NeedsNoReader(Op)) return C.Fail(TEXT("recount_pending"));
		if (Known->HasField(TEXT("held")) && Op != EOp::GiveUp && !NeedsNoReader(Op)) return C.Fail(TEXT("quest_held"));
		if (Known->HasField(TEXT("travelling")) && !NeedsNoReader(Op)) return C.Fail(TEXT("quest_travelling"));
		if (A.HasField(TEXT("revision")) && Int(A, TEXT("revision"), -1) != Int(*Known, TEXT("revision"))) return C.Fail(TEXT("stale_quest"));

		FRow* S = &EditRun(C, Run);
		const FString Phase = Str(*S, TEXT("status")), Before = Json(*S);
		S->SetBoolField(TEXT("writing"), true);
		ON_SCOPE_EXIT
		{
			if (!C.Error.IsEmpty()) EditRun(C, Run).RemoveField(TEXT("writing"));
		};
		if (ReadsFirst(Op) && IsActive(*S))
		{
			int64 Fanout = 0;
			for (const auto& V : Arr(*S, TEXT("steps"))) Fanout += 1 + Arr(*AsRow(V), TEXT("also")).Num();
			const int64 Limit = FMath::Min<int64>(Positive(A, TEXT("limit"), Op == EOp::Advance ? 64 : 256, 256), 8192 / FMath::Max<int64>(1, Fanout));
			if (!Limit) return C.Fail(TEXT("invalid_page"));
			const int64 End = Committed(*C.Root);
			if (!ReadEvents(C, *S, End, Limit)) return false;
			if (Op != EOp::Advance && IsActive(*S) && Int(*S, TEXT("cursor")) < End) return C.Fail(TEXT("advance_required"));
			// What somebody does now happens now, also when the last event lies further back.
			if (Op != EOp::Advance && IsActive(*S)) S->SetNumberField(TEXT("clock"), FMath::Max(Int(*S, TEXT("clock")), Int(*S, TEXT("paused_at"), C.Now)));
		}
		switch (Op)
		{
		case EOp::Pause: case EOp::Resume:
			if (!Bool(*S, TEXT("personal")) || S->HasField(TEXT("paused_at")) != (Op == EOp::Resume) || !IsActive(*S) || Str(*S, TEXT("owner")) != C.Issuer ||
				Int(A, TEXT("revision"), -1) != Int(*S, TEXT("revision"))) return C.Fail(TEXT("invalid_pause"));
			if (!SetPause(C, *S, Op == EOp::Pause, TEXT("owner"), C.Now)) return false;
			break;
		case EOp::Recount:
			if (Str(*S, TEXT("owner")) != C.Issuer || !IsActive(*S)) return C.Fail(TEXT("recount_unavailable"));
			if (Int(A, TEXT("revision"), -1) != Int(*S, TEXT("revision"))) return C.Fail(TEXT("stale_quest"));
			if (!Recount(C, *S, A)) return false;
			break;
		case EOp::Upgrade:
			if (bGuest || !IsActive(*S) || Int(A, TEXT("revision"), -1) != Int(*S, TEXT("revision"))) return C.Fail(TEXT("upgrade_unavailable"));
			if (!Upgrade(C, Run, A)) return false;
			break;
		case EOp::TurnIn:
			if (!MayAct(*C.Root, *S, C.Issuer) || Phase != TEXT("ready")) return C.Fail(TEXT("not_ready"));
			CloseReady(C, *S);
			break;
		case EOp::Track: if (!Track(C, *S, A)) return false; break;
		case EOp::Change: if (!Change(C, *S, A)) return false; break;
		case EOp::Recover: if (!Recover(C, Run, A)) return false; break;
		case EOp::HandIn: if (!Exchange(C, Run, A)) return false; break;
		case EOp::Select: if (!ChooseReward(C, *S, A)) return false; break;
		case EOp::Assign: if (!AssignReward(C, *S, A)) return false; break;
		case EOp::Forfeit: if (!ForfeitReward(C, *S, A)) return false; break;
		case EOp::Step: if (!SetStep(C, *S, A)) return false; break;
		case EOp::Penalty: if (!PayPenalty(C, Run)) return false; break;
		case EOp::GiveUp: case EOp::Fail: case EOp::Retire: if (!End(C, Run, A, Op)) return false; break;
		case EOp::Claim: case EOp::Auto: if (!Collect(C, Run, A)) return false; break;
		default: break;
		}
		S = &EditRun(C, Run);
		S->RemoveField(TEXT("writing"));
		Close(C, *S);
		// A look that changes nothing keeps the revision, so an open window of the player stays valid.
		if (!Json(*S).Equals(Before, ESearchCase::CaseSensitive)) S->SetNumberField(TEXT("revision"), Int(*S, TEXT("revision")) + 1);
		KeepPlace(C, Run);
		PlanRewards(C, Run);
		C.Output = MakeShared<FRow>();
		Describe(C, Run, TellsHost(Op) && !bGuest, *C.Output);
		return C.Error.IsEmpty();
	}
}

void RegisterESGQuests()
{
	using namespace ESG::Quests;
	FESGContext::Register(TEXT("quests"), TEXT("quest_start"), &Start, TEXT("run:id quest_id:id version:count? after:int? steps:array? rewards:array? needs_steps:count? owner:id? holder:player|character|account|group|party|world|scenario? generation:count? members:ids? share:bool? allow_roster_change:bool? members_act:bool? act_role:id? roles:object? replaceable:ids? on_loss:object? candidates:object? args:object? begins:array? start_when:condition? on_start:steps? on_fail:steps? penalty:by_itself|by_hand? travels:bool? reuse:fresh|lifetime|cycle? cycle:id? cycle_since:object? repeats:never|after_failure|always? most_runs:int? rest:int? failure_rest:int? period:int? once_per:object? exclusion:id? exclusion_for:owner|world? open_claims:carry|clear|release? deadline:int? time_limit:count? day_ms:count? clock:id? first_invalid_day:count? personal:bool? quorum:count? can_give_up:bool? ends_on_failure:bool? excuses_skipped:bool? ends:by_itself|claimed? turn_in_poi:id? turn_in_role:id? source:id? data:object? > run:id status:id revision:count opening:int"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_advance"), &Act<EOp::Advance>, TEXT("run:id limit:count? revision:count? quest_step_id:id? attempt:count? due:int? > stale:bool? status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_claim"), &Act<EOp::Claim>, TEXT("run:id reward_id:id revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_step_claim"), &Act<EOp::Claim>, TEXT("run:id quest_step_id:id reward_id:id revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_auto_claim"), &Act<EOp::Auto>, TEXT("run:id reward_id:id job:id? revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_choose_reward"), &Act<EOp::Select>, TEXT("run:id reward_id:id choice:id revision:count > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_assign_reward"), &Act<EOp::Assign>, TEXT("host run:id reward_id:id recipient:id revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_forfeit_reward"), &Act<EOp::Forfeit>, TEXT("host run:id reward_id:id recipient:id? revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_hand_in"), &Act<EOp::HandIn>, TEXT("run:id quest_step_id:id revision:count attempt:count count:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_pause"), &Act<EOp::Pause>, TEXT("run:id revision:count > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_resume"), &Act<EOp::Resume>, TEXT("run:id revision:count > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_presence"), &Presence, TEXT("host player:id present:bool > count:int problems:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_fail"), &Act<EOp::Fail>, TEXT("host run:id reason:id? revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_retire"), &Act<EOp::Retire>, TEXT("host run:id reason:id? revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_set_step"), &Act<EOp::Step>, TEXT("host run:id quest_step_id:id status:done|failed|skipped actor:id? reason:id? revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_settle_failure"), &Act<EOp::Penalty>, TEXT("run:id revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_define"), &Define, TEXT("host quest_id:id version:count? retired:bool? upgrades:object? begins_for:actor|person|roster|group|owner|event_owner|world? needs_roles:ids? steps:array? rewards:array? needs_steps:count? owner:id? holder:player|character|account|group|party|world|scenario? generation:count? members:ids? share:bool? allow_roster_change:bool? members_act:bool? act_role:id? roles:object? replaceable:ids? on_loss:object? candidates:object? args:object? begins:array? start_when:condition? on_start:steps? on_fail:steps? penalty:by_itself|by_hand? travels:bool? reuse:fresh|lifetime|cycle? cycle:id? cycle_since:object? repeats:never|after_failure|always? most_runs:int? rest:int? failure_rest:int? period:int? once_per:object? exclusion:id? exclusion_for:owner|world? open_claims:carry|clear|release? deadline:int? time_limit:count? day_ms:count? clock:id? first_invalid_day:count? personal:bool? quorum:count? can_give_up:bool? ends_on_failure:bool? excuses_skipped:bool? ends:by_itself|claimed? turn_in_poi:id? turn_in_role:id? source:id? data:object? > version:count changed:bool circle:ids?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_upgrade"), &Act<EOp::Upgrade>, TEXT("host run:id revision:count version:count? steps:array? rewards:array? needs_steps:count? step_map:object? reward_map:object? merge:object? remove:ids? restart:ids? roles:object? args:object? repeats:never|after_failure|always? most_runs:int? rest:int? failure_rest:int? period:int? once_per:object? on_fail:steps? penalty:by_itself|by_hand? travels:bool? open_claims:carry|clear|release? deadline:int? time_limit:count? can_give_up:bool? ends_on_failure:bool? excuses_skipped:bool? ends:by_itself|claimed? share:bool? members_act:bool? act_role:id? replaceable:ids? on_loss:object? candidates:object? turn_in_poi:id? turn_in_role:id? data:object? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_rename"), &Rename, TEXT("host quest_id:id to:id limit:count? > count:int more:bool"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_forget"), &Forget, TEXT("host owner:id? quest_id:id? limit:count? > count:int kept:int more:bool"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_give_up"), &Act<EOp::GiveUp>, TEXT("run:id revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_turn_in"), &Act<EOp::TurnIn>, TEXT("run:id revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_view"), &View, TEXT("ask view run:id > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_recount"), &Act<EOp::Recount>, TEXT("run:id revision:count? limit:count? cancel:bool? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_change"), &Act<EOp::Change>, TEXT("run:id revision:count? roles:object? members:ids? lost:ids? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_recover"), &Act<EOp::Recover>, TEXT("run:id quest_step_id:id attempt:count revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_track"), &Act<EOp::Track>, TEXT("run:id focus:id? order:int? follow:bool? shared:bool? inherit:bool? revision:count? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_journal"), &Journal, TEXT("ask view travel:int? locations:object? overrides:object? unavailable:ids? limit:count? open_only:bool? > travel:int journal:object markers:object tracker:ids more:bool?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_claims"), &Claims, TEXT("ask view limit:count? > claims:object more:bool?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_days"), &Days, TEXT("live run:id > value:int"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_status"), &Inspect, TEXT("ask run:id? quest_id:id? owner:id? scope:id? > value:id revision:count? version:count? through:int? run:id? runs:int? done:int? failed:int?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_step_count"), &Inspect, TEXT("ask run:id quest_step_id:id scope:id? > count:int target:count attempt:int status:id revision:count decisive_seq:int?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_wait"), &Inspect, TEXT("ask run:id quest_step_id:id scope:id? > known:bool value:number? target:count ready:bool? attempt:int status:id? revision:int"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_rewards"), &Inspect, TEXT("ask run:id scope:id? > count:int claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_can_start"), &CanStart, TEXT("live quest_id:id version:count? steps:array? rewards:array? needs_steps:count? owner:id? holder:player|character|account|group|party|world|scenario? generation:count? members:ids? share:bool? allow_roster_change:bool? members_act:bool? act_role:id? roles:object? replaceable:ids? on_loss:object? candidates:object? args:object? begins:array? start_when:condition? on_start:steps? on_fail:steps? penalty:by_itself|by_hand? travels:bool? reuse:fresh|lifetime|cycle? cycle:id? cycle_since:object? repeats:never|after_failure|always? most_runs:int? rest:int? failure_rest:int? period:int? once_per:object? exclusion:id? exclusion_for:owner|world? open_claims:carry|clear|release? deadline:int? time_limit:count? day_ms:count? clock:id? first_invalid_day:count? personal:bool? quorum:count? can_give_up:bool? ends_on_failure:bool? excuses_skipped:bool? ends:by_itself|claimed? turn_in_poi:id? turn_in_role:id? source:id? data:object? > value:bool reason:id? next_at:int?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_explain"), &Explain, TEXT("ask run:id quest_step_id:id? seq:count? > status:id reason:id? blocking:ids? paused_at:int? held:object? steps:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_publish"), &Publish, TEXT("host travel:int revision:int locations:object? overrides:object? unavailable:ids? after:int? scope:id? > travel:int journal:object markers:object tracker:ids scope:id revision:int through:int feedback:object? more:bool?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_tracker"), &Tracker, TEXT("ask view travel:int? after:int? scope:id? > travel:int journal:object markers:object tracker:ids scope:id revision:int through:int feedback:object? more:bool?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_settle"), &SettleAll, TEXT("host limit:count? > count:int more:bool through:int"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_repair"), &Repair, TEXT("host run:id skip:count? to_now:bool? forgive:bool? reward_id:id? recipient:id? > status:id? quest_id:id? revision:count? travelling:bool? version:count? cursor:int? opening:int? trigger_index:int? deadline:int? paused_at:int? paused_ms:int? reason:id? blocking:ids? lost:ids? args:object? data:object? held:object? missed:int? backfilling:bool? recount_cursor:int? through:int? recounted_through:int? failure_pending:bool? failure_receipt:text? steps:object? claims:object? choices:object? selected:object? blocked:object? blocked_by:object? receipts:object? shares:object? reward_data:object?"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_carry"), &Carry, TEXT("host owner:id stage:leave|arrive|clear|back data:object? > count:int"));
	FESGContext::Register(TEXT("quests"), TEXT("quest_backlog"), &Backlog, TEXT("host live limit:count? > latest:int oldest:int through:int next_at:int active:int owed:int held:object? behind:object? penalties:object? unanswered:object? unassigned:object? blocked:object? not_started:object? lost:object? more:bool?"));
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGQuestsTest, "UnrealExtendedSQLGameplay.Quests.Basics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGQuestsTest::RunTest(const FString&)
{
	using namespace ESG;
	FESGContext C;
	C.Issuer = TEXT("ada");
	C.Scope = TEXT("crew");
	C.Request = TEXT("test");
	auto Run = [&](const TCHAR* Name, const TCHAR* Args) { C.Error.Reset(); return C.Run(Name, *Parse(Args)); };
	auto& Rules = C.State(TEXT("rules"));
	auto& History = Ensure(Rules, TEXT("history"));
	Rules.SetNumberField(TEXT("seq"), 45);
	for (int32 I = 41; I <= 45; ++I)
	{
		auto& E = Ensure(History, LexToString(I));
		E.SetNumberField(TEXT("seq"), I);
		E.SetNumberField(TEXT("at"), I);
		E.SetStringField(TEXT("event"), I == 41 ? TEXT("rail") : TEXT("delivered"));
		E.SetStringField(TEXT("actor"), I == 45 ? TEXT("ada") : TEXT("bo"));
		E.SetNumberField(TEXT("amount"), I == 41 ? 2 : 1);
		E.SetBoolField(TEXT("member"), I != 44);
		if (I != 42) E.SetBoolField(TEXT("intact"), I != 43);
	}
	if (!TestTrue(TEXT("Open at the recorded boundary"), Run(TEXT("quest_start"), TEXT(R"({
		"run":"order","quest_id":"depot","after":40,"deadline":45,"steps":[{"quest_step_id":"crates","event":"delivered",
		"filter":{"intact":true},"also":[{"event":"rail"}],"contributors":"members_at_event","counts":"amounts","target":3,
		"rewards":[{"reward_id":"badge","allocation":"credited","actions":[{"do":"rule_change","key":"badges","owner":"$recipient","amount":1}]}]}]
	})")))) return false;
	C.Now = 100;
	for (int32 I = 41; I <= 45; ++I)
	{
		TestTrue(TEXT("Drain one event"), Run(TEXT("quest_advance"), TEXT(R"({"run":"order","limit":1})")));
		TestEqual(TEXT("No skipped sequence"), Int(*C.Output, TEXT("cursor")), static_cast<int64>(I));
	}
	TestEqual(TEXT("Final allowed delivery wins"), Str(*C.Output, TEXT("status")), FString(TEXT("done")));
	C.Issuer = TEXT("bo");
	TestFalse(TEXT("Credit remains with Ada"), Run(TEXT("quest_claim"), TEXT(R"({"run":"order","reward_id":"badge"})")));
	C.Issuer = TEXT("ada");
	TestTrue(TEXT("Award"), Run(TEXT("quest_claim"), TEXT(R"({"run":"order","reward_id":"badge"})")));
	TestFalse(TEXT("No duplicate"), Run(TEXT("quest_claim"), TEXT(R"({"run":"order","reward_id":"badge"})")));
	TestTrue(TEXT("Read paid balance"), Run(TEXT("rule_read"), TEXT(R"({"owner":"ada","key":"badges"})")));
	TestEqual(TEXT("One badge"), Int(*C.Output, TEXT("value")), int64(1));
	TestTrue(TEXT("Guarded child and final hold"), Run(TEXT("quest_start"), TEXT(R"({
		"quest_id":"defend","run":"gate","deadline":110,
		"steps":[{"quest_step_id":"have_badge","done_when":{"ask":"rule_fact","key":"badges","at_least":1}},
			{"quest_step_id":"hold","duration":10,"when_over":"done","needs":["have_badge"]} ]
	})")));
	C.Now = 111;
	TestTrue(TEXT("Wake late"), Run(TEXT("quest_advance"), TEXT(R"({"run":"gate"})")));
	TestEqual(TEXT("Hold precedes timeout"), Str(*C.Output, TEXT("status")), FString(TEXT("done")));
	TestTrue(TEXT("Start sequence"), Run(TEXT("quest_start"), TEXT(R"({
		"quest_id":"ordered","run":"code","after":45,"steps":[{"quest_step_id":"match","event":"press","counts":"in_order",
		"sequence":["a","a","b"],"if_wrong":"overlap"}]
	})")));
	Rules.SetNumberField(TEXT("seq"), 49);
	for (int32 I = 46; I <= 49; ++I)
	{
		auto& E = Ensure(History, LexToString(I));
		E.SetNumberField(TEXT("seq"), I);
		E.SetNumberField(TEXT("at"), I + 100);
		E.SetStringField(TEXT("event"), TEXT("press"));
		E.SetStringField(TEXT("subject"), I == 49 ? TEXT("b") : TEXT("a"));
	}
	C.Now = 150;
	TestTrue(TEXT("Replay overlapping evidence"), Run(TEXT("quest_advance"), TEXT(R"({"run":"code"})")));
	TestEqual(TEXT("A A A B contains A A B"), Str(*C.Output, TEXT("status")), FString(TEXT("done")));
	TestFalse(TEXT("Reject cycle before admission"), Run(TEXT("quest_start"), TEXT(R"({
		"quest_id":"loop","run":"loop","steps":[{"quest_step_id":"x","event":"e","needs":["y"]},{"quest_step_id":"y","event":"e","needs":["x"]}]
	})")));
	return true;
}
#endif
