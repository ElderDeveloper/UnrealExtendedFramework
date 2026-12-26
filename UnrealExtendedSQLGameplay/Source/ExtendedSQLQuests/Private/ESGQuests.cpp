// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGContext.h"

#include "ESGWorld.h"
#include "ESGValidation.h"
#include "ESGQuestPolicies.h"
#include "Misc/ScopeExit.h"

namespace ESG::Quests
{
	using namespace ESG::World;

	static bool ValidPattern(const FRow& Pattern)
	{
		if (!Id(Str(Pattern, TEXT("event"))) || !OptionalIds(Pattern, {TEXT("subject")})) return false;
		const auto* Tests = Obj(Pattern, TEXT("filter"));
		if (!Tests) return !Pattern.HasField(TEXT("filter"));
		if (Tests->Values.Num() > 32) return false;
		for (const auto& Pair : Tests->Values)
		{
			if (!Id(Pair.Key)) return false;
			if (const auto* Range = AsRow(Pair.Value))
			{
				if (Range->Values.IsEmpty()) return false;
				for (const auto& Op : Range->Values)
				{
					if (Op.Key == TEXT("min") || Op.Key == TEXT("max"))
					{
						if (Op.Value->Type != EJson::Number || !FMath::IsFinite(Op.Value->AsNumber())) return false;
					}
					else if (Op.Key == TEXT("prefix"))
					{
						if (Op.Value->Type != EJson::String) return false;
					}
					else if (Op.Key == TEXT("in") || Op.Key == TEXT("exclude"))
					{
						if (Op.Value->Type != EJson::Array || Op.Value->AsArray().Num() > 128) return false;
					}
					else return false;
				}
			}
		}
		return true;
	}

	static bool Filter(const FRow& Pattern, const FRow& Event)
	{
		if (Str(Pattern, TEXT("event")) != Str(Event, TEXT("event")) ||
			(Pattern.HasField(TEXT("subject")) && Str(Pattern, TEXT("subject")) != Str(Event, TEXT("subject")))) return false;
		const auto* Tests = Obj(Pattern, TEXT("filter"));
		if (!Tests) return !Pattern.HasField(TEXT("filter"));
		for (const auto& Pair : Tests->Values)
		{
			const auto* Field = Event.Values.Find(Pair.Key);
			if (!Field) return false;
			if (const auto* Range = AsRow(Pair.Value))
			{
				if (Range->Values.IsEmpty()) return false;
				for (const auto& Op : Range->Values)
				{
					if (Op.Key == TEXT("min") || Op.Key == TEXT("max"))
					{
						if (Op.Value->Type != EJson::Number || (*Field)->Type != EJson::Number) return false;
						if (Op.Key == TEXT("min") ? (*Field)->AsNumber() < Op.Value->AsNumber() : (*Field)->AsNumber() > Op.Value->AsNumber()) return false;
					}
					else if (Op.Key == TEXT("prefix"))
					{
						if (Op.Value->Type != EJson::String || (*Field)->Type != EJson::String ||
							!(*Field)->AsString().StartsWith(Op.Value->AsString(), ESearchCase::CaseSensitive)) return false;
					}
					else if (Op.Key == TEXT("in") || Op.Key == TEXT("exclude"))
					{
						if (Op.Value->Type != EJson::Array) return false;
						const bool bFound = Op.Value->AsArray().ContainsByPredicate([&](const FValue& V){ return *V == **Field; });
						if (bFound != (Op.Key == TEXT("in"))) return false;
					}
					else return false;
				}
			}
			else if (*Pair.Value != **Field) return false;
		}
		return true;
	}

	static void StepEvent(FESGContext& C, const FRow& S, const FString& Name, const FRow& P, const FString& Event)
	{
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Str(S, TEXT("run")));
		Payload.SetStringField(TEXT("subject"), Name);
		Payload.SetStringField(TEXT("actor"), Str(P, TEXT("actor")));
		Payload.SetNumberField(TEXT("attempt"), Int(P, TEXT("attempt")));
		Payload.SetNumberField(TEXT("decisive_seq"), Int(S, TEXT("cursor")));
		C.Emit(Event, Payload);
	}

	static void Skip(FESGContext& C, FRow& S, const FString& Name, FRow& P)
	{
		const FString Prior = Str(P, TEXT("status"));
		if (Prior != TEXT("open") && Prior != TEXT("suspended") && !Prior.IsEmpty()) return;
		P.SetStringField(TEXT("status"), TEXT("skipped"));
		StepEvent(C, S, Name, P, TEXT("quest_step_skipped"));
	}

	static bool Finalize(FESGContext& C, FRow& S, const FString& Result, const FString& Actor)
	{
		if (Result == TEXT("failed") && !Arr(S, TEXT("on_fail")).IsEmpty()) S.SetBoolField(TEXT("failure_pending"), true);
		if (Result != TEXT("failed") && !Earn(C, S, S, Actor)) return false;
		for (const auto& V : Arr(S, TEXT("steps")))
		{
			const FString Name = Str(*AsRow(V), TEXT("quest_step_id"));
			Skip(C, S, Name, Ensure(Ensure(S, TEXT("progress")), Name));
		}
		S.SetStringField(TEXT("status"), Result);
		S.SetNumberField(TEXT("ended_at"), C.Now);
		FRow Payload;
		Payload.SetStringField(TEXT("subject"), Str(S, TEXT("quest_id")));
		Payload.SetStringField(TEXT("run"), Str(S, TEXT("run")));
		Payload.SetStringField(TEXT("actor"), Actor);
		Payload.SetNumberField(TEXT("decisive_seq"), Int(S, TEXT("cursor")));
		C.Emit(TEXT("quest_") + Result, Payload);
		return true;
	}

	static bool Complete(FESGContext& C, FRow& S, const FRow& Step, FRow& P, const FString& Actor, const FRow* Event = nullptr);

	// Opening and skipping can release descendants, never evidence from this same event.
	static bool Settle(FESGContext& C, FRow& S, const FString& Actor)
	{
		FString DecisionActor = Actor;
		auto& Progress = Ensure(S, TEXT("progress"));
		const auto& StepsInRun = Arr(S, TEXT("steps"));
		int32 Done = 0, Possible = 0;
		for (int32 Pass = 0; Pass <= StepsInRun.Num(); ++Pass)
		{
			bool bChanged = false;
			Done = Possible = 0;
			for (const auto& V : StepsInRun)
			{
				const auto& Def = *AsRow(V);
				auto& P = Ensure(Progress, Str(Def, TEXT("quest_step_id")));
				FString Status = Str(P, TEXT("status"));
				if (Status.IsEmpty() || Status == TEXT("suspended"))
				{
					const bool bResuming = Status == TEXT("suspended");
					const auto& Needs = Arr(Def, TEXT("needs"));
					int32 Have = 0, Remaining = 0;
					for (const auto& Parent : Needs)
					{
						const FString Prev = Str(Ensure(Progress, Parent->AsString()), TEXT("status"));
						Have += Prev == TEXT("done");
						Remaining += Prev == TEXT("open") || Prev == TEXT("suspended") || Prev.IsEmpty();
					}
					const int64 Required = Int(Def, TEXT("needs_count"), Needs.Num());
					if (Have >= Required) Status = TEXT("open");
					else if (Have + Remaining < Required) Status = TEXT("skipped");
					if (Status == TEXT("open") || Status == TEXT("skipped"))
					{
						if (bResuming) P.RemoveField(TEXT("status"));
						if (Status == TEXT("skipped")) Skip(C, S, Str(Def, TEXT("quest_step_id")), P);
						if (Status == TEXT("open"))
						{
							P.SetStringField(TEXT("status"), Status);
							P.SetNumberField(TEXT("opened_after"), Int(S, TEXT("cursor")));
							if (!bResuming) P.SetNumberField(TEXT("attempt"), 1);
							if (Def.HasField(TEXT("duration"))) P.SetNumberField(TEXT("due"), Int(S, TEXT("clock")) +
								Int(P, TEXT("remaining"), Int(Def, TEXT("duration"))));
							P.RemoveField(TEXT("remaining"));
						}
						bChanged = true;
					}
				}
				if (Status == TEXT("open") && Bool(P, TEXT("relaxed")))
				{
					P.RemoveField(TEXT("relaxed"));
					DecisionActor = Str(P, TEXT("last_actor"));
					if (!Complete(C, S, Def, P, DecisionActor)) return false;
					Status = TEXT("done");
					bChanged = true;
				}
				if (!Bool(Def, TEXT("optional")))
				{
					Done += Status == TEXT("done");
					Possible += Status != TEXT("skipped") && Status != TEXT("failed");
				}
			}
			if (!bChanged) break;
		}
		const int64 Required = Int(S, TEXT("needs_steps"));
		if (Done >= Required) return Finalize(C, S, Str(S, TEXT("ends")) == TEXT("claimed") ? TEXT("ready") : TEXT("done"), DecisionActor);
		if (Possible < Required) return Finalize(C, S, TEXT("failed"), Actor);
		return true;
	}

	static bool Complete(FESGContext& C, FRow& S, const FRow& Step, FRow& P, const FString& Actor, const FRow* Event)
	{
		P.SetStringField(TEXT("status"), TEXT("done"));
		P.SetStringField(TEXT("actor"), Actor);
		P.SetNumberField(TEXT("seq"), Int(S, TEXT("cursor")));
		StepEvent(C, S, Str(Step, TEXT("quest_step_id")), P, TEXT("quest_step_done"));
		for (const auto& Closed : Arr(Step, TEXT("closes")))
		{
			auto& Other = Ensure(Ensure(S, TEXT("progress")), Closed->AsString());
			Skip(C, S, Closed->AsString(), Other);
		}
		return Earn(C, S, Step, Actor, Event);
	}

	// Resolve only times strictly before the next record, so a last-second delivery still counts.
	static bool Before(FESGContext& C, FRow& S, int64 Next)
	{
		auto& Progress = Ensure(S, TEXT("progress"));
		for (int32 Pass = 0; Pass < 128; ++Pass)
		{
			int64 Boundary = Int(S, TEXT("deadline")) > 0 ? Int(S, TEXT("deadline")) : Next;
			for (const auto& Pair : Progress.Values)
			{
				const auto& P = *AsRow(Pair.Value);
				if (Str(P, TEXT("status")) == TEXT("open")) Boundary = FMath::Min(Boundary, Int(P, TEXT("due"), Next));
			}
			if (Boundary >= Next || Str(S, TEXT("status")) != TEXT("active")) return true;
			S.SetNumberField(TEXT("clock"), Boundary);
			for (bool bHold : {true, false})
			{
				for (const auto& V : Arr(S, TEXT("steps")))
				{
					const auto& Def = *AsRow(V);
					auto& P = Ensure(Progress, Str(Def, TEXT("quest_step_id")));
					if (Str(P, TEXT("status")) != TEXT("open") || Int(P, TEXT("due"), -1) != Boundary ||
						(Str(Def, TEXT("when_over")) == TEXT("done")) != bHold) continue;
					if (bHold)
					{
						if (!Complete(C, S, Def, P, {})) return false;
					}
					else if (Str(Def, TEXT("if_missed")) == TEXT("restart"))
					{
						const int64 Attempt = Int(P, TEXT("attempt"));
						const int64 Duration = Int(Def, TEXT("duration"));
						// Restart-only gaps have no side effects. Jump over empty attempts.
						const int64 Missed = 1 + (Next - 1 - Boundary) / Duration;
						P.Values.Reset();
						P.SetStringField(TEXT("status"), TEXT("open"));
						P.SetNumberField(TEXT("attempt"), Attempt + Missed);
						P.SetNumberField(TEXT("opened_after"), Int(S, TEXT("cursor")));
						P.SetNumberField(TEXT("due"), Boundary + Duration * Missed);
					}
					else if (Str(Def, TEXT("if_missed")) == TEXT("skip")) Skip(C, S, Str(Def, TEXT("quest_step_id")), P);
					else P.SetStringField(TEXT("status"), TEXT("failed"));
				}
			}
			if (!Settle(C, S, {})) return false;
			if (Boundary == Int(S, TEXT("deadline"), -1) && Str(S, TEXT("status")) == TEXT("active"))
				return Finalize(C, S, TEXT("failed"), {});
		}
		return C.Fail(TEXT("deadline_budget"));
	}

	// Never test present-day balances while rebuilding earlier evidence.
	static bool Live(FESGContext& C, FRow& S)
	{
		auto& Progress = Ensure(S, TEXT("progress"));
		TGuardValue<FString> Owner(C.Issuer, Str(S, TEXT("owner")));
		S.SetNumberField(TEXT("clock"), Int(S, TEXT("paused_at"), C.Now));
		for (int32 Pass = 0; Pass < 64 && Str(S, TEXT("status")) == TEXT("active"); ++Pass)
		{
			bool bChanged = false;
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const auto& Step = *AsRow(V);
				auto& P = Ensure(Progress, Str(Step, TEXT("quest_step_id")));
				if (Str(P, TEXT("status")) != TEXT("open")) continue;
				for (const TCHAR* Field : { TEXT("fail_when"), TEXT("done_when") })
				{
					if (FCString::Strcmp(Field, TEXT("done_when")) == 0 && Step.HasField(TEXT("measure")))
					{
						int64 Value = 0;
						if (Step.HasField(TEXT("hand_in")) || !Meter(C, S, Step, Value) || Value < Int(Step, TEXT("target"), 1)) break;
						if (!Step.HasField(Field))
						{
							if (!Complete(C, S, Step, P, {})) return false;
							bChanged = true;
							break;
						}
					}
					if (!Step.HasField(Field)) continue;
					FRow Question;
					Question.SetField(TEXT("when"), Step.Values[Field]);
					if (!C.Run(TEXT("rule_evaluate"), Question)) return false;
					const FString Answer = Str(*C.Output, TEXT("answer"));
					if (Answer == TEXT("unknown")) break;
					if (Answer != TEXT("true")) continue;
					if (FCString::Strcmp(Field, TEXT("fail_when")) == 0) P.SetStringField(TEXT("status"), TEXT("failed"));
					else if (!Complete(C, S, Step, P, {})) return false;
					bChanged = true;
					break;
				}
			}
			if (!bChanged) break;
			if (!Settle(C, S, {})) return false;
		}
		return true;
	}

	static bool HasAudience(const FRow& Step, const FRow& Event)
	{
		const FString Group = Str(Step, TEXT("participants_key"));
		const auto& People = Arr(Event, Group);
		if (People.IsEmpty() || People.Num() > 64 || !IdList(Event, Group)) return false;
		if (!Step.HasField(TEXT("eligible_key"))) return true;
		const FString Offers = Str(Step, TEXT("eligible_key"));
		if (!Event.HasTypedField<EJson::Array>(Offers) || Arr(Event, Offers).Num() > People.Num() ||
			!IdList(Event, Offers)) return false;
		TSet<FString> Members;
		for (const auto& Person : People) Members.Add(Person->AsString());
		for (const auto& Candidate : Arr(Event, Offers))
			if (!Members.Contains(Candidate->AsString())) return false;
		return true;
	}

	static bool Apply(FESGContext& C, FRow& S, const FRow& E, bool bRecount = false)
	{
		auto& Progress = Ensure(S, TEXT("progress"));
		const FString Actor = Bool(E, TEXT("actorless")) ? FString() : Str(E, TEXT("actor"));
		for (const auto& V : Arr(S, TEXT("steps")))
		{
			const auto& Step = *AsRow(V);
			auto& P = Ensure(Progress, Str(Step, TEXT("quest_step_id")));
			if (Str(P, TEXT("status")) != TEXT("open")) continue;
			if (!Step.HasField(TEXT("event"))) continue;
			// A run may combine retroactive goals with ones that earn credit
			// only after the original acceptance, even on a later recount.
			if (Bool(Step,TEXT("since_admission")) && Int(E,TEXT("seq")) <= Int(S,TEXT("backfill_through"))) continue;
			if (Int(E, TEXT("seq")) <= Int(P, TEXT("opened_after")) || !MatchesRoles(S, Step, E)) continue;
			if (Step.HasField(TEXT("attempt_key")) &&
				Int(E, Str(Step, TEXT("attempt_key")), -1) != Int(P, TEXT("attempt"))) continue;
			if (Step.HasField(TEXT("run_key")) && Str(E, Str(Step, TEXT("run_key"))) != Str(S, TEXT("run"))) continue;
			if (Str(Step, TEXT("contributors")) == TEXT("members_at_event") && !Bool(E, TEXT("member"))) continue;
			if (!Filter(Step, E) && !Arr(Step, TEXT("also")).ContainsByPredicate(
				[&](const FValue& Alt){ return AsRow(Alt) && Filter(*AsRow(Alt), E); })) continue;
			if (Step.HasField(TEXT("participants_key")) && !HasAudience(Step, E)) continue;
			const FString Mode = Str(Step, TEXT("counts"), TEXT("events"));
			const FString Key = Str(Step, TEXT("count_key"), TEXT("subject"));
			const auto& Pattern = Arr(Step, TEXT("sequence"));
			const int64 Target = Mode == TEXT("in_order") ? Pattern.Num() : Int(Step, TEXT("target"), 1);
			int64 Count = Int(P, TEXT("count"));
			const int64 Previous = Count;
			const int64 Limit = Int(Step, TEXT("per_actor"));
			if (Limit && !Id(Actor)) continue;
			if (Mode == TEXT("different"))
			{
				const FString Token = Str(E, Key);
				auto& Seen = Ensure(P, TEXT("seen"));
				if (!Id(Token) || Seen.HasField(Token)) continue;
				Seen.SetBoolField(Token, true);
				++Count;
			}
			else if (Mode == TEXT("in_order"))
			{
				const FString Token = Str(E, Key);
				if (!Id(Token)) continue;
				if (Pattern[Count]->AsString() == Token) ++Count;
				else
				{
					const FString Policy = Str(Step, TEXT("if_wrong"), TEXT("restart"));
					if (Policy == TEXT("ignore")) continue;
					if (Policy == TEXT("fail"))
					{
						if (bRecount) return C.Fail(TEXT("evidence_conflict"));
						P.SetStringField(TEXT("status"), TEXT("failed"));
						continue;
					}
					// Compare the prefix to the longest suffix of matched-prefix + new token.
					const int32 Before = static_cast<int32>(Count);
					Count = 0;
					for (int32 Len = Policy == TEXT("overlap") ? Before : 1; Len >= 1; --Len)
					{
						if (Pattern[Len - 1]->AsString() != Token) continue;
						bool bMatch = true;
						for (int32 I = 0; I < Len - 1; ++I)
							bMatch &= Pattern[I]->AsString() == Pattern[Before + 1 - Len + I]->AsString();
						if (bMatch) { Count = Len; break; }
					}
				}
			}
			else
			{
				const int64 Delta = Mode == TEXT("events") ? 1 : Int(E, Mode == TEXT("amounts") ? FString(TEXT("amount")) : Key);
				if (Delta == 0 || (Mode == TEXT("amounts") && Delta < 0)) continue;
				if (Delta < MIN_int32 || Delta > MAX_int32 || Count + Delta < MIN_int32) return C.Fail(TEXT("count_overflow"));
				if (Limit)
				{
					auto& ByActor = Ensure(P, TEXT("credited"));
					const int64 Used = Int(ByActor, Actor);
					const int64 Credit = FMath::Min(FMath::Min(Limit - Used, Delta), Target - Count);
					if (Credit <= 0) continue;
					ByActor.SetNumberField(Actor, Used + Credit);
					Count += Credit;
				}
				else Count += Delta;
			}
			if (Id(Actor) && Count > Previous)
			{
				auto& Contributions = Ensure(P, TEXT("contributions"));
				const int64 Units = FMath::Min(Count, Target) - Previous;
				if (Units > 9007199254740991LL - Int(Contributions, Actor)) return C.Fail(TEXT("contribution_overflow"));
				Contributions.SetNumberField(Actor, Int(Contributions, Actor) + Units);
			}
			P.SetNumberField(TEXT("count"), FMath::Min(Count, Target));
			if (Count > Previous) P.SetStringField(TEXT("last_actor"), Actor);
			if (Count < Target) continue;
			if (bRecount) return C.Fail(TEXT("evidence_conflict"));
			if (!Complete(C, S, Step, P, Actor, &E)) return false;
		}
		return bRecount || Settle(C, S, Actor);
	}

	// A second cursor rebuilds only live attempts. Published progress, earned terms
	// and terminal decisions remain untouched until the final page commits.
	static bool Recount(FESGContext& C, FRow& S, const FRow& A)
	{
		if (Str(S, TEXT("owner")) != C.Issuer || Str(S, TEXT("status")) != TEXT("active"))
			return C.Fail(TEXT("recount_unavailable"));
		if (Int(A, TEXT("revision"), -1) != Int(S, TEXT("revision"))) return C.Fail(TEXT("stale_quest"));
		if (Bool(A, TEXT("cancel")))
		{
			if (!S.HasField(TEXT("recount"))) return C.Fail(TEXT("recount_unavailable"));
			S.RemoveField(TEXT("recount"));
			return true;
		}
		const auto& Rules = C.State(TEXT("rules"));
		const int64 Limit = Positive(A, TEXT("limit"), 64, 128);
		if (!Limit) return C.Fail(TEXT("invalid_page"));
		if (!S.HasField(TEXT("recount")))
		{
			auto Draft = Clone(Ensure(S, TEXT("progress")));
			int64 Start = Int(S, TEXT("cursor"));
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const auto& Def = *AsRow(V);
				auto& Attempt = Ensure(*Draft, Str(Def, TEXT("quest_step_id")));
				if (!Def.HasField(TEXT("event")) || Str(Attempt, TEXT("status")) != TEXT("open")) continue;
				int64 Boundary = Int(Attempt, TEXT("opened_after"), -1);
				if (Bool(Def, TEXT("since_admission")))
					Boundary = FMath::Max(Boundary, Int(S, TEXT("backfill_through")));
				if (Boundary < Int(Rules, TEXT("trimmed"))) return C.Fail(TEXT("history_unavailable"));
				Start = FMath::Min(Start, Boundary);
				const auto* Base = Obj(Attempt, TEXT("baseline"));
				for (const TCHAR* Field : {TEXT("count"), TEXT("seen"), TEXT("credited"), TEXT("contributions"), TEXT("last_actor")})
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
			Next.SetNumberField(TEXT("cursor"), Start);
			Next.SetNumberField(TEXT("through"), Int(S, TEXT("cursor")));
		}
		auto& Pending = Ensure(S, TEXT("recount"));
		const int64 Through = Int(Pending, TEXT("through"));
		if (Int(S, TEXT("cursor")) != Through) return C.Fail(TEXT("evidence_conflict"));
		int64 Cursor = Int(Pending, TEXT("cursor"));
		FRow Work;
		for (const TCHAR* Field : {TEXT("steps"), TEXT("roles"), TEXT("binding_history"), TEXT("run"), TEXT("backfill_through")})
			if (S.HasField(Field)) Work.SetField(Field, S.Values[Field]);
		Work.SetField(TEXT("progress"), Pending.Values[TEXT("progress")]);
		const auto* History = Obj(Rules, TEXT("history"));
		for (int32 I = 0; Cursor < Through && I < Limit; ++I)
		{
			const auto* E = History ? Obj(*History, LexToString(Cursor + 1)) : nullptr;
			++Cursor;
			if (!E || Int(*E, TEXT("seq")) != Cursor) return C.Fail(TEXT("history_unavailable"));
			if (!Apply(C, Work, *E, true)) return false;
		}
		if (Cursor < Through) Pending.SetNumberField(TEXT("cursor"), Cursor);
		else
		{
			S.SetField(TEXT("progress"), Work.Values[TEXT("progress")]);
			S.RemoveField(TEXT("recount"));
			S.SetNumberField(TEXT("recounted_through"), Through);
		}
		return true;
	}

	static void KeepEvidence(FESGContext& C, const FString& RunId, const FRow& Run)
	{
		auto& Readers = Ensure(C.State(TEXT("rules")), TEXT("readers"));
		const FString Key = TEXT("quest_") + RunId;
		if (const auto* Pending = Obj(Run, TEXT("recount")))
			Readers.SetNumberField(Key, Int(*Pending, TEXT("cursor")));
		else if (Str(Run, TEXT("status")) == TEXT("active"))
			Readers.SetNumberField(Key, Int(Run, TEXT("cursor")));
		else Readers.RemoveField(Key);
	}

	static bool CompileGraph(FESGContext& C, const FRow& A, TArray<FValue>& Ordered, int64& Threshold)
	{
		const auto& Defs = Arr(A, TEXT("steps"));
		if (Defs.IsEmpty() || Defs.Num() > 64 || !OptionalIntegers(A, {TEXT("needs_steps")}, 1, 64) ||
			!OptionalFields(A, EJson::Array, {TEXT("rewards")})) return C.Fail(TEXT("invalid_quest"));
		TSet<FString> RewardIds;
		if (!CheckTerms(C, A, RewardIds)) return false;
		int32 Required = 0;
		TMap<FString, int64> Priority;
		TMap<FString, TSet<FString>> Incoming;
		for (const auto& V : Defs)
		{
			const auto* D = AsRow(V);
			if (!D) return C.Fail(TEXT("invalid_step"));
			if (!CheckTerms(C, *D, RewardIds, true)) return false;
			const FString Name = Str(*D, TEXT("quest_step_id"));
			Priority.Add(Name, Int(*D, TEXT("priority"), Priority.Num() + 1));
			const FString Mode = Str(*D, TEXT("counts"), TEXT("events"));
			const auto& Pattern = Arr(*D, TEXT("sequence"));
			if ((D->HasField(TEXT("event")) && !ValidPattern(*D)) || Arr(*D, TEXT("also")).Num() > 32 ||
				!OptionalIds(*D, {TEXT("run_key"), TEXT("attempt_key")})) return C.Fail(TEXT("invalid_filter"));
			for (const auto& Alt : Arr(*D, TEXT("also")))
				if (!AsRow(Alt) || !ValidPattern(*AsRow(Alt))) return C.Fail(TEXT("invalid_filter"));
			const FString Wrong = Str(*D, TEXT("if_wrong"), TEXT("restart"));
			if (Wrong != TEXT("ignore") && Wrong != TEXT("restart") && Wrong != TEXT("fail") && Wrong != TEXT("overlap"))
				return C.Fail(TEXT("invalid_sequence"));
			if (!IdList(*D, TEXT("needs")) || !IdList(*D, TEXT("closes")) ||
				!OptionalFields(*D, EJson::Array, {TEXT("also"), TEXT("rewards")}) ||
				!OptionalFields(*D, EJson::Boolean, {TEXT("optional"), TEXT("hidden"), TEXT("since_admission")}) ||
				(D->HasField(TEXT("since_admission")) && !D->HasField(TEXT("event"))) ||
				!OptionalIntegers(*D, {TEXT("needs_count")}, 0, 64) ||
				!OptionalIds(*D, {TEXT("event"), TEXT("subject"), TEXT("contributors"), TEXT("counts"), TEXT("count_key")}))
				return C.Fail(TEXT("invalid_step"));
			if (D->HasField(TEXT("per_actor")) && (!Positive(*D, TEXT("per_actor")) ||
				(Mode != TEXT("events") && Mode != TEXT("amounts")))) return C.Fail(TEXT("invalid_cap"));
			if (!Id(Name) || Incoming.Contains(Name) || !Positive(*D, TEXT("target"), 1) ||
				(D->HasField(TEXT("duration")) && !Positive(*D, TEXT("duration"))) ||
				(!Id(Str(*D, TEXT("event"))) && !D->HasField(TEXT("done_when")) && !D->HasField(TEXT("measure")) &&
					!(D->HasField(TEXT("duration")) && Str(*D, TEXT("when_over")) == TEXT("done"))) ||
				(Mode != TEXT("events") && Mode != TEXT("sum") && Mode != TEXT("amounts") && Mode != TEXT("different") && Mode != TEXT("in_order")) ||
				(Mode == TEXT("different") && Int(*D, TEXT("target")) > 4096) ||
				(Mode == TEXT("in_order") && (Pattern.IsEmpty() || Pattern.Num() > 64)))
				return C.Fail(TEXT("invalid_step"));
			for (const auto& Token : Pattern)
				if (Token->Type != EJson::String || !Id(Token->AsString())) return C.Fail(TEXT("invalid_sequence"));
			auto& Parents = Incoming.Add(Name);
			for (const auto& Key : Arr(*D, TEXT("needs")))
			{
				if (Key->Type != EJson::String || Parents.Contains(Key->AsString())) return C.Fail(TEXT("invalid_parent"));
				Parents.Add(Key->AsString());
			}
			const int64 Needed = Int(*D, TEXT("needs_count"), Parents.Num());
			if (Needed > Parents.Num() || Needed < (Parents.IsEmpty() ? 0 : 1)) return C.Fail(TEXT("invalid_threshold"));
			Required += !Bool(*D, TEXT("optional"));
		}
		for (const auto& V : Defs)
			for (const auto& Key : Arr(*AsRow(V), TEXT("closes")))
				if (Key->Type != EJson::String || !Incoming.Contains(Key->AsString()) ||
					Key->AsString() == Str(*AsRow(V), TEXT("quest_step_id"))) return C.Fail(TEXT("invalid_branch"));
		while (!Incoming.IsEmpty())
		{
			FString Ready;
			for (const auto& Pair : Incoming)
				if (Pair.Value.IsEmpty()) { Ready = Pair.Key; break; }
			if (Ready.IsEmpty()) return C.Fail(TEXT("invalid_dependency"));
			Incoming.Remove(Ready);
			for (auto& Pair : Incoming) Pair.Value.Remove(Ready);
		}
		Threshold = Int(A, TEXT("needs_steps"), Required);
		if (Threshold < 1 || Threshold > Required) return C.Fail(TEXT("invalid_boundary"));
		Ordered = Defs;
		Ordered.Sort([&](const FValue& L, const FValue& R)
		{
			const FString Left = Str(*AsRow(L), TEXT("quest_step_id")), Right = Str(*AsRow(R), TEXT("quest_step_id"));
			if (Priority[Left] != Priority[Right]) return Priority[Left] < Priority[Right];
			return Left.Compare(Right, ESearchCase::CaseSensitive) < 0;
		});
		return true;
	}

	static bool Start(FESGContext& C, const FRow& A)
	{
		auto& State = RunTable(C.State(TEXT("quests")), true);
		const FString RunId = Str(A, TEXT("run"));
		const FString Quest = Str(A, TEXT("quest_id"));
		const FString Owner = Str(A, TEXT("owner"), C.Issuer);
		const auto& Defs = Arr(A, TEXT("steps"));
		if (C.bResolvedIntent && Owner != C.Issuer) return C.Fail(TEXT("quest_private"));
		if (!OptionalIds(A, {TEXT("owner"), TEXT("reuse"), TEXT("cycle")}) || !IdList(A, TEXT("members")) ||
			!OptionalIntegers(A, {TEXT("needs_steps")}, 1, 64) ||
			!OptionalIntegers(A, {TEXT("deadline"), TEXT("after")}, 0) ||
			!OptionalFields(A, EJson::Array, {TEXT("begins"), TEXT("rewards")})) return C.Fail(TEXT("invalid_quest"));
		if (!Id(RunId) || !Id(Quest) || !Id(Owner) || State.HasField(RunId) || Defs.IsEmpty() || Defs.Num() > 64)
			return C.Fail(TEXT("invalid_quest"));
		const FString Reuse = Str(A, TEXT("reuse"), TEXT("fresh"));
		const FString Cycle = Str(A, TEXT("cycle"));
		if (Arr(A, TEXT("begins")).Num() > 32) return C.Fail(TEXT("invalid_trigger"));
		for (const auto& Pattern : Arr(A, TEXT("begins")))
			if (!AsRow(Pattern) || !ValidPattern(*AsRow(Pattern))) return C.Fail(TEXT("invalid_trigger"));
		if (Reuse != TEXT("fresh") && Reuse != TEXT("lifetime") && (Reuse != TEXT("cycle") || !Id(Cycle)))
			return C.Fail(TEXT("invalid_reuse"));
		int64 PriorEnd = 0;
		int32 PriorRuns = 0;
		int64 MostRuns = Int(A, TEXT("most_runs"));
		TSet<int64> Triggers;
		for (const auto& Pair : State.Values)
		{
			const auto& Prior = *AsRow(Pair.Value);
			if (Str(Prior, TEXT("owner")) != Owner) continue;
			const FString Status = Str(Prior, TEXT("status"));
			if ((Status == TEXT("active") || Status == TEXT("ready")) && A.HasField(TEXT("exclusion")) &&
				Str(Prior, TEXT("exclusion")) == Str(A, TEXT("exclusion"))) return C.Fail(TEXT("slot_occupied"));
			if (Str(Prior, TEXT("quest_id")) != Quest) continue;
			if (Bool(Prior, TEXT("failure_pending"))) return C.Fail(TEXT("unpaid_failure"));
			++PriorRuns;
			const int64 Period = Int(Prior, TEXT("period"));
			const int64 Rest = Status == TEXT("failed") ? Int(Prior,TEXT("failure_rest"),Int(Prior,TEXT("rest"))) : Int(Prior,TEXT("rest"));
			if ((Period && C.Now / Period == Int(Prior, TEXT("admitted")) / Period) ||
				C.Now < Int(Prior, TEXT("ended_at")) + Rest) return C.Fail(TEXT("quest_cooldown"));
			if (const int64 Cap = Int(Prior, TEXT("most_runs"))) MostRuns = MostRuns ? FMath::Min(MostRuns, Cap) : Cap;
			if (Prior.HasField(TEXT("trigger_seq"))) Triggers.Add(Int(Prior, TEXT("trigger_seq")));
			const FString Repeats = Str(Prior, TEXT("repeats"));
			if (Reuse == TEXT("cycle") && Str(Prior, TEXT("cycle")) == Cycle) return C.Fail(TEXT("cycle_used"));
			PriorEnd = FMath::Max(PriorEnd, Int(Prior, TEXT("cursor")));
			if (Status == TEXT("active") || Status == TEXT("ready") ||
				(Repeats != TEXT("always") && !(Status == TEXT("failed") && Repeats == TEXT("after_failure"))))
				return C.Fail(TEXT("quest_already_taken"));
		}
		if (MostRuns > 0 && PriorRuns >= MostRuns) return C.Fail(TEXT("run_limit"));
		bool bEligible = false;
		if (!Eligible(C, A, TEXT("start_when"), bEligible)) return false;
		if (!bEligible) return C.Fail(TEXT("quest_locked"));
		TArray<FValue> Ordered;
		int64 Threshold = 0;
		if (!CompileGraph(C, A, Ordered, Threshold)) return false;
		const int64 High = Int(C.State(TEXT("rules")), TEXT("seq"));
		const int64 DefaultCursor = Reuse == TEXT("lifetime") ? 0 : A.HasField(TEXT("begins")) ? PriorEnd : High;
		int64 Cursor = Int(A, TEXT("after"), DefaultCursor);
		if (Cursor < 0 || Cursor > High) return C.Fail(TEXT("invalid_boundary"));
		if (Reuse != TEXT("lifetime") && Cursor < PriorEnd) return C.Fail(TEXT("reused_evidence"));
		if (Cursor < Int(C.State(TEXT("rules")), TEXT("trimmed"))) return C.Fail(TEXT("history_unavailable"));
		int64 StartTime = C.Now;
		int32 Trigger = INDEX_NONE;
		if (A.HasField(TEXT("begins")))
		{
			const auto* History = Obj(C.State(TEXT("rules")), TEXT("history"));
			bool bFound = false;
			while (Cursor >= 0 && Cursor < High)
			{
				const auto* E = History ? Obj(*History, LexToString(++Cursor)) : nullptr;
				if (!E || Int(*E, TEXT("seq")) != Cursor) return C.Fail(TEXT("history_unavailable"));
				if (Triggers.Contains(Cursor)) continue;
				Trigger = Arr(A, TEXT("begins")).IndexOfByPredicate([&](const FValue& V){ return AsRow(V) && Filter(*AsRow(V), *E); });
				if (Trigger == INDEX_NONE) continue;
				bFound = true;
				StartTime = Int(*E, TEXT("at"));
				break;
			}
			if (!bFound) return C.Fail(TEXT("trigger_missing"));
		}
		if (Cursor < 0 || Cursor > High) return C.Fail(TEXT("invalid_boundary"));
		auto& S = Ensure(State, RunId);
		ON_SCOPE_EXIT { KeepEvidence(C, RunId, S); };
		S.SetStringField(TEXT("run"), RunId);
		S.SetStringField(TEXT("owner"), Owner);
		S.SetStringField(TEXT("quest_id"), Quest);
		S.SetStringField(TEXT("reuse"), Reuse);
		S.SetNumberField(TEXT("revision"), 1);
		if (Trigger != INDEX_NONE)
		{
			S.SetNumberField(TEXT("trigger_seq"), Cursor);
			S.SetNumberField(TEXT("trigger_index"), Trigger);
		}
		if (Reuse == TEXT("cycle")) S.SetStringField(TEXT("cycle"), Cycle);
		S.SetNumberField(TEXT("opening"), Cursor);
		S.SetNumberField(TEXT("backfill_through"), High);
		if (!PinTerms(C, S, A)) return false;
		S.SetStringField(TEXT("status"), TEXT("active"));
		S.SetStringField(TEXT("repeats"), Str(A, TEXT("repeats")));
		S.SetStringField(TEXT("ends"), Str(A, TEXT("ends")));
		S.SetBoolField(TEXT("can_give_up"), Bool(A, TEXT("can_give_up")));
		S.SetNumberField(TEXT("cursor"), Cursor);
		S.SetNumberField(TEXT("clock"), StartTime);
		S.SetNumberField(TEXT("deadline"), Int(S, TEXT("calendar_deadline"), Int(A, TEXT("deadline"))));
		S.SetNumberField(TEXT("needs_steps"), Threshold);
		S.SetArrayField(TEXT("steps"), Ordered);
		S.SetArrayField(TEXT("rewards"), Arr(A, TEXT("rewards")));
		FRow Payload;
		Payload.SetStringField(TEXT("run"), RunId);
		Payload.SetStringField(TEXT("subject"), Quest);
		Payload.SetNumberField(TEXT("opening"), Cursor);
		C.Emit(TEXT("quest_started"), Payload);
		S.SetBoolField(TEXT("writing"), true);
		ON_SCOPE_EXIT { S.RemoveField(TEXT("writing")); };
		if (!Steps(C, A, TEXT("on_start"))) return false;
		if (!Settle(C, S, C.Issuer)) return false;
		if (Cursor == High && (!Before(C, S, C.Now) || !Live(C, S))) return false;
		if (!QueueRewards(C, S)) return false;
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("run"), RunId);
		C.Output->SetStringField(TEXT("status"), Str(S, TEXT("status")));
		C.Output->SetNumberField(TEXT("revision"), Int(S, TEXT("revision")));
		return true;
	}

	static bool Exchange(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Name = Str(A, TEXT("quest_step_id"));
		if (Str(S, TEXT("owner")) != C.Issuer || Str(S, TEXT("status")) != TEXT("active") ||
			Int(A, TEXT("revision"), -1) != Int(S, TEXT("revision"))) return C.Fail(TEXT("hand_in_unavailable"));
		auto& Progress = Ensure(S, TEXT("progress"));
		const auto* Item = Arr(S, TEXT("steps")).FindByPredicate([&](const FValue& V){ return Str(*AsRow(V), TEXT("quest_step_id")) == Name; });
		if (!Item || !Obj(Progress, Name) || !AsRow(*Item)->HasField(TEXT("hand_in"))) return C.Fail(TEXT("hand_in_unavailable"));
		auto& P = Ensure(Progress, Name);
		const auto& Step = *AsRow(*Item);
		if (Str(P, TEXT("status")) != TEXT("open") || Int(P, TEXT("attempt")) != Int(A, TEXT("attempt"))) return C.Fail(TEXT("stale_attempt"));
		bool bAllowed = false;
		if (Step.HasField(TEXT("fail_when")) && (!Eligible(C, Step, TEXT("fail_when"), bAllowed) || bAllowed))
			return C.Fail(TEXT("hand_in_unavailable"));
		if (!Eligible(C, Step, TEXT("done_when"), bAllowed) || !bAllowed) return C.Fail(TEXT("hand_in_unavailable"));
		int64 Value = 0;
		if (!Meter(C, S, Step, Value)) return C.Fail(TEXT("unknown"));
		if (Value < Int(Step, TEXT("target"), 1)) return C.Fail(TEXT("insufficient"));
		if (!Steps(C, Step, TEXT("hand_in"))) return false;
		P.SetNumberField(TEXT("count"), Int(Step, TEXT("target"), 1));
		return Complete(C, S, Step, P, C.Issuer) && Settle(C, S, C.Issuer) && Live(C, S);
	}

	static bool Pause(FESGContext& C, FRow& S, const FRow& A, bool bResume)
	{
		if (!Bool(S, TEXT("personal")) || S.HasField(TEXT("paused_at")) != bResume ||
			Str(S, TEXT("status")) != TEXT("active") || Str(S, TEXT("owner")) != C.Issuer ||
			Int(A, TEXT("revision"), -1) != Int(S, TEXT("revision"))) return C.Fail(TEXT("invalid_pause"));
		if (!bResume)
		{
			S.SetNumberField(TEXT("paused_at"), C.Now);
			return true;
		}
		const int64 Delta = C.Now - Int(S, TEXT("paused_at"));
		if (Delta < 0) return C.Fail(TEXT("clock_reversed"));
		auto Shift = [&](FRow& Object, const FString& Field)
		{
			const int64 Old = Int(Object, Field);
			if (Old > 9007199254740991LL - Delta) return false;
			if (Old) Object.SetNumberField(Field, Old + Delta);
			return true;
		};
		if (!Shift(S, TEXT("deadline"))) return C.Fail(TEXT("time_overflow"));
		for (auto& Pair : Ensure(S, TEXT("progress")).Values)
			if (Str(*AsRow(Pair.Value), TEXT("status")) == TEXT("open") && !Shift(*Pair.Value->AsObject(), TEXT("due")))
				return C.Fail(TEXT("time_overflow"));
		S.RemoveField(TEXT("paused_at"));
		S.SetNumberField(TEXT("clock"), C.Now);
		S.SetNumberField(TEXT("paused_ms"), Int(S, TEXT("paused_ms")) + Delta);
		return true;
	}

	enum class EOp { Advance, Claim, GiveUp, TurnIn, View, Recount, Change, Recover, Track, Pause, Resume, HandIn,
		Select, Auto, Fail, Penalty, Upgrade };
	template<EOp Op>
	static bool Act(FESGContext& C, const FRow& A)
	{
		auto& State = RunTable(C.State(TEXT("quests")));
		const FString RunId = Str(A, TEXT("run"));
		if (!Id(RunId) || !Obj(State, RunId)) return C.Fail(TEXT("missing_quest"));
		auto& S = Ensure(State, RunId);
		const bool bOwner = Str(S, TEXT("owner")) == C.Issuer;
		if (Op == EOp::Advance && C.bResolvedIntent && !AllowedViewer(S,C.Issuer)) return C.Fail(TEXT("quest_private"));
		const FString Phase = Str(S, TEXT("status"));
		if (Op == EOp::Auto && Paid(S, C.Issuer, Str(A, TEXT("reward_id")))) return true;
		if (Op != EOp::View)
		{
			if (Bool(S, TEXT("writing"))) return C.Fail(TEXT("quest_busy"));
			if (S.HasField(TEXT("recount")) && Op != EOp::Recount && Op != EOp::Claim && Op != EOp::Auto && Op != EOp::Track)
				return C.Fail(TEXT("recount_pending"));
			if (A.HasField(TEXT("revision")) && Int(A, TEXT("revision"), -1) != Int(S, TEXT("revision")))
				return C.Fail(TEXT("stale_quest"));
			S.SetBoolField(TEXT("writing"), true);
		}
		ON_SCOPE_EXIT
		{
			if (Op != EOp::View)
			{
				S.RemoveField(TEXT("writing"));
				KeepEvidence(C, RunId, S);
			}
		};
		if (Op == EOp::Recount && !Recount(C, S, A)) return false;
		if (Op == EOp::Track && !Track(C, S, A)) return false;
		if (Op == EOp::Recover && !Recover(C, S, A)) return false;
		if (Op == EOp::Change && !Change(C, S, A)) return false;
		if ((Op == EOp::Advance || Op == EOp::Pause || Op == EOp::Resume || Op == EOp::HandIn ||
			Op == EOp::GiveUp || Op == EOp::Fail || Op == EOp::Upgrade) && Phase == TEXT("active"))
		{
			if (A.HasField(TEXT("due")) && Op == EOp::Advance)
			{
				const auto* P = Obj(Ensure(S, TEXT("progress")), Str(A, TEXT("quest_step_id")));
				if (!P || Str(*P, TEXT("status")) != TEXT("open") || Int(*P, TEXT("attempt")) != Int(A, TEXT("attempt")) ||
					Int(*P, TEXT("due"), -1) != Int(A, TEXT("due"), -2) || S.HasField(TEXT("paused_at")))
					return C.Fail(TEXT("stale_attempt"));
			}
			const auto& Rules = C.State(TEXT("rules"));
			const auto* History = Obj(Rules, TEXT("history"));
			const int64 High = Int(Rules, TEXT("seq"));
			int64 Fanout = 0;
			for (const auto& V : Arr(S, TEXT("steps"))) Fanout += 1 + Arr(*AsRow(V), TEXT("also")).Num();
			const int64 Limit = FMath::Min<int64>(Positive(A, TEXT("limit"), 64, 256), 8192 / FMath::Max<int64>(1, Fanout));
			if (!Limit) return C.Fail(TEXT("invalid_page"));
			int64 Cursor = Int(S, TEXT("cursor"));
			for (int32 Count = 0; Cursor < High && Count < Limit; ++Count)
			{
				const auto* E = History ? Obj(*History, LexToString(Cursor + 1)) : nullptr;
				if (!E || Int(*E, TEXT("seq")) != Cursor + 1) return C.Fail(TEXT("history_unavailable"));
				const int64 Time = FMath::Min(Int(*E, TEXT("at")), Int(S, TEXT("paused_at"), MAX_int64));
				if (!Before(C, S, Time)) return false;
				if (Str(S, TEXT("status")) != TEXT("active")) break;
				S.SetNumberField(TEXT("clock"), FMath::Max(Int(S, TEXT("clock")), Time));
				S.SetNumberField(TEXT("cursor"), ++Cursor);
				if (!Apply(C, S, *E)) return false;
				if (Str(S, TEXT("status")) != TEXT("active")) break;
			}
			// The final instant remains open until the host has moved strictly beyond it.
			if (Cursor == High && (!Before(C, S, Int(S, TEXT("paused_at"), C.Now)) || !Live(C, S))) return false;
			if (Op != EOp::Advance && Cursor < High && Str(S, TEXT("status")) == TEXT("active")) return C.Fail(TEXT("advance_required"));
		}
		if (Op == EOp::Pause || Op == EOp::Resume)
			if (!Pause(C, S, A, Op == EOp::Resume)) return false;
		if (Op == EOp::HandIn && !Exchange(C, S, A)) return false;
		if (Op == EOp::Upgrade)
		{
			if (!bOwner || C.bResolvedIntent || Str(S, TEXT("status")) != TEXT("active") ||
				Int(A, TEXT("revision"), -1) != Int(S, TEXT("revision"))) return C.Fail(TEXT("upgrade_unavailable"));
			auto Definition = Clone(A);
			if (!Definition->HasField(TEXT("rewards"))) Definition->SetArrayField(TEXT("rewards"), Arr(S, TEXT("rewards")));
			TArray<FValue> Ordered;
			int64 Threshold = 0;
			if (!CompileGraph(C, *Definition, Ordered, Threshold) || !RebindGraph(C, S, *Definition, Ordered, Threshold) ||
				!Settle(C, S, {}) || !Live(C, S)) return false;
		}
		if (Op == EOp::Select && !ChooseReward(C, S, A)) return false;
		if (Op == EOp::Penalty)
		{
			if (!bOwner || Phase != TEXT("failed") || !Bool(S, TEXT("failure_pending"))) return C.Fail(TEXT("no_obligation"));
			if (!Steps(C, S, TEXT("on_fail"))) return false;
			S.SetBoolField(TEXT("failure_pending"), false);
			S.SetStringField(TEXT("failure_receipt"), C.Request);
		}
		if (Op == EOp::GiveUp || Op == EOp::Fail)
		{
			if (Str(S, TEXT("status")) != TEXT("active") || (Op == EOp::GiveUp && (!bOwner || !Bool(S, TEXT("can_give_up")))) ||
				(Op == EOp::Fail && C.bResolvedIntent)) return C.Fail(TEXT("cannot_abandon"));
			S.SetStringField(TEXT("reason"), Op == EOp::GiveUp ? TEXT("abandoned") : TEXT("failed"));
			if (!Finalize(C, S, TEXT("failed"), C.Issuer)) return false;
		}
		if (Op == EOp::TurnIn)
		{
			if (!bOwner || Phase != TEXT("ready")) return C.Fail(TEXT("not_ready"));
			S.SetStringField(TEXT("status"), TEXT("done"));
			S.SetNumberField(TEXT("ended_at"), C.Now);
			FRow Payload;
			Payload.SetStringField(TEXT("run"), RunId);
			Payload.SetStringField(TEXT("subject"), Str(S, TEXT("quest_id")));
			C.Emit(TEXT("quest_done"), Payload);
		}
		if ((Op == EOp::Claim || Op == EOp::Auto) && !Collect(C, S, A)) return false;
		if ((Op == EOp::Advance || Op == EOp::TurnIn || Op == EOp::HandIn || Op == EOp::Select || Op == EOp::Upgrade ||
			Op == EOp::Pause || Op == EOp::Resume || Op == EOp::GiveUp || Op == EOp::Fail) && !QueueRewards(C, S)) return false;
		if (Op != EOp::View) S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		C.Output = MakeShared<FRow>();
		if (AllowedViewer(S, C.Issuer) || Op == EOp::Advance)
		{
			C.Output->SetStringField(TEXT("status"), Str(S, TEXT("status")));
			C.Output->SetNumberField(TEXT("revision"), Int(S, TEXT("revision")));
			for (const TCHAR* Field : { TEXT("version"), TEXT("deadline"), TEXT("paused_at"), TEXT("paused_ms"), TEXT("reason") })
				if (S.HasField(Field)) C.Output->SetField(Field, S.Values[Field]);
			if (bOwner)
				for (const TCHAR* Field : {TEXT("failure_pending"), TEXT("failure_receipt")})
					if (S.HasField(Field)) C.Output->SetField(Field, S.Values[Field]);
			if (bOwner || (Op == EOp::Advance && !C.bResolvedIntent))
			{
				C.Output->SetNumberField(TEXT("cursor"), Int(S, TEXT("cursor")));
				if (S.HasField(TEXT("opening"))) C.Output->SetNumberField(TEXT("opening"), Int(S, TEXT("opening")));
				if (S.HasField(TEXT("trigger_index"))) C.Output->SetNumberField(TEXT("trigger_index"), Int(S, TEXT("trigger_index")));
				if (const auto* Draft = Obj(S, TEXT("recount")))
				{
					C.Output->SetNumberField(TEXT("recount_cursor"), Int(*Draft, TEXT("cursor")));
					C.Output->SetNumberField(TEXT("through"), Int(*Draft, TEXT("through")));
				}
				if (S.HasField(TEXT("recounted_through")))
					C.Output->SetNumberField(TEXT("recounted_through"), Int(S, TEXT("recounted_through")));
			}
			C.Output->SetBoolField(TEXT("backfilling"), Int(S, TEXT("cursor")) < Int(S, TEXT("backfill_through")) &&
				Str(S, TEXT("status")) == TEXT("active"));
			for (const auto& V : Arr(S, TEXT("steps")))
			{
				const auto& D = *AsRow(V);
				if (Bool(D, TEXT("hidden"))) continue;
				const FString Name = Str(D, TEXT("quest_step_id"));
				auto& P = Ensure(Ensure(S, TEXT("progress")), Name);
				if (Str(P, TEXT("status")).IsEmpty()) continue;
				auto& Item = Ensure(Ensure(*C.Output, TEXT("steps")), Name);
				Item.SetNumberField(TEXT("count"), Int(P, TEXT("count")));
				Item.SetNumberField(TEXT("attempt"), Int(P, TEXT("attempt")));
				if (P.HasField(TEXT("due"))) Item.SetNumberField(TEXT("due"), Int(P, TEXT("due")));
				Item.SetStringField(TEXT("status"), Str(P, TEXT("status")));
				if (Str(P, TEXT("status")) == TEXT("open") && !Bool(D, TEXT("quiet")) && !D.HasField(TEXT("show_role")) &&
					Id(Str(D, TEXT("poi")))) Item.SetStringField(TEXT("poi"), Str(D, TEXT("poi")));
			}
		}
		VisibleClaims(S, C.Issuer, *C.Output);
		return true;
	}
}

void RegisterESGQuests()
{
	using namespace ESG::Quests;
	FESGContext::Register(TEXT("quests"), TEXT("quest_start"), &Start);
	FESGContext::Register(TEXT("quests"), TEXT("quest_advance"), &Act<EOp::Advance>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_claim"), &Act<EOp::Claim>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_auto_claim"), &Act<EOp::Auto>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_choose_reward"), &Act<EOp::Select>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_hand_in"), &Act<EOp::HandIn>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_pause"), &Act<EOp::Pause>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_resume"), &Act<EOp::Resume>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_fail"), &Act<EOp::Fail>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_settle_failure"), &Act<EOp::Penalty>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_upgrade"), &Act<EOp::Upgrade>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_give_up"), &Act<EOp::GiveUp>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_turn_in"), &Act<EOp::TurnIn>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_view"), &Act<EOp::View>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_recount"), &Act<EOp::Recount>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_change"), &Act<EOp::Change>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_recover"), &Act<EOp::Recover>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_track"), &Act<EOp::Track>);
	FESGContext::Register(TEXT("quests"), TEXT("quest_journal"), &Journal);
	FESGContext::Register(TEXT("quests"), TEXT("quest_status"), &Inspect);
	FESGContext::Register(TEXT("quests"), TEXT("quest_step_count"), &Inspect);
	FESGContext::Register(TEXT("quests"), TEXT("quest_wait"), &Inspect);
	FESGContext::Register(TEXT("quests"), TEXT("quest_rewards"), &Inspect);
	FESGContext::Register(TEXT("quests"), TEXT("quest_publish"), &Publish);
	FESGContext::Register(TEXT("quests"), TEXT("quest_tracker"), &Tracker);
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
		"quest_id":"ordered","run":"code","steps":[{"quest_step_id":"match","event":"press","counts":"in_order",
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
