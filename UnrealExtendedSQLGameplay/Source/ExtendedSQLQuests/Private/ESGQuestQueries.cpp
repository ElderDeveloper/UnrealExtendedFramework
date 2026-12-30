// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"

namespace ESG::Quests
{
	static bool IsGuest(const FESGContext& C) { return C.bResolvedIntent || C.VisibleQuestions; }

	/** Days of the world since a run began. Its first day is day 0. */
	bool Days(FESGContext& C, const FRow& A)
	{
		const auto* S = FindRun(*C.Root, Str(A, TEXT("run")));
		if (!S) return C.Fail(IsGuest(C) ? TEXT("quest_private") : TEXT("missing_quest"));
		if (!AllowedViewer(*C.Root, *S, C.Issuer)) return C.Fail(TEXT("quest_private"));
		const int64 Today = DayAt(*C.Root, TEXT("world"), C.Now);
		// A run of an earlier build only knows the time of its beginning. Nobody could move the days then.
		const int64 First = Int(*S, TEXT("begun_day"), S->HasField(TEXT("begun_at")) ? DayAt(*C.Root, TEXT("world"), Int(*S, TEXT("begun_at"))) : Today);
		C.Output->SetNumberField(TEXT("value"), FMath::Max<int64>(0, Today - First));
		return true;
	}

	/** What became of a quest, whichever run it was. The answer is about one owner, never a sum over several. */
	static bool InspectQuest(FESGContext& C, const FRow& A)
	{
		const FString Quest = Str(A, TEXT("quest_id")), Asked = Str(A, TEXT("owner"));
		if (!Id(Quest) || !OptionalIds(A, {TEXT("owner")})) return C.Fail(TEXT("invalid_run"));
		TMap<FString, TArray<const FRow*>> ByOwner;
		auto Mine = [&](const FString& Owner, const FRow& S)
		{
			if (!Asked.IsEmpty() ? Owner != Asked : !AllowedViewer(*C.Root, S, C.Issuer)) return;
			ByOwner.FindOrAdd(Owner).Add(&S);
		};
		EachRun(*C.Root, [&](const FString&, const FRow& S)
		{
			if (Str(S, TEXT("quest_id")) == Quest) Mine(Str(S, TEXT("owner")), S);
			return true;
		});
		TMap<FString, const FRow*> Past;
		if (const FRow* All = Rows(*C.Root, TEXT("$ledger")))
			for (const auto& Pair : All->Values)
			{
				const FRow& Row = *AsRow(Pair.Value);
				const FString Owner = Str(Row, TEXT("owner"));
				if (Str(Row, TEXT("quest_id")) != Quest || (Asked.IsEmpty() ? !AllowedViewer(*C.Root, Row, C.Issuer) : Owner != Asked)) continue;
				ByOwner.FindOrAdd(Owner);
				Past.Add(Owner, &Row);
			}
		if (!Asked.IsEmpty() && Asked != C.Issuer && IsGuest(C))
		{
			// A guest learns nothing about somebody else, not even that there is nothing.
			const auto* Found = ByOwner.Find(Asked);
			if (!Found || Found->IsEmpty() || !AllowedViewer(*C.Root, *(*Found)[0], C.Issuer)) return C.Fail(TEXT("quest_private"));
		}
		if (ByOwner.Num() > 1) return C.Fail(TEXT("ambiguous"));
		C.Output->SetStringField(TEXT("value"), TEXT("none"));
		for (const TCHAR* Field : {TEXT("runs"), TEXT("done"), TEXT("failed")}) C.Output->SetNumberField(Field, 0);
		if (ByOwner.IsEmpty()) return true;
		const auto& Runs = ByOwner.CreateConstIterator().Value();
		const FRow* Gone = Past.FindRef(ByOwner.CreateConstIterator().Key());
		const FRow* Last = Gone;
		int64 Count = Gone ? Int(*Gone, TEXT("runs")) : 0, Done = Gone ? Int(*Gone, TEXT("done")) : 0, Failed = Gone ? Int(*Gone, TEXT("failed")) : 0;
		for (const FRow* S : Runs)
		{
			const FString Status = Str(*S, TEXT("status"));
			Count += Status != TEXT("retired");
			Done += Status == TEXT("done");
			Failed += Status == TEXT("failed");
			// Two runs can end in the same moment. The one that began later is the later one.
			auto Order = [](const FRow& Row) { return MakeTuple(IsOpen(Row), Int(Row, TEXT("ended_at")), Int(Row, TEXT("opening")), Str(Row, TEXT("run"))); };
			if (!Last || Order(*Last) < Order(*S)) Last = S;
		}
		C.Output->SetStringField(TEXT("value"), Str(*Last, TEXT("status")));
		// A traveller has told of it, and its run is in another world.
		if (Last->HasField(TEXT("run"))) C.Output->SetField(TEXT("run"), Last->TryGetField(TEXT("run")));
		C.Output->SetNumberField(TEXT("runs"), Count);
		C.Output->SetNumberField(TEXT("done"), Done);
		C.Output->SetNumberField(TEXT("failed"), Failed);
		if (Last->HasField(TEXT("revision"))) C.Output->SetNumberField(TEXT("revision"), Int(*Last, TEXT("revision")));
		return true;
	}

	FString HandsIn(const FRow& Root, const FRow& S, const FString& Person) { return InCrew(Root, S, Person) ? Person : Str(S, TEXT("owner")); }

	bool Inspect(FESGContext& C, const FRow& A)
	{
		if (A.HasField(TEXT("scope")) && Str(A, TEXT("scope")) != C.Scope) return C.Fail(TEXT("invalid_run"));
		if (C.Operation == TEXT("quest_status") && !A.HasField(TEXT("run"))) return InspectQuest(C, A);
		const FString Key = Str(A, TEXT("run"));
		if (!Id(Key)) return C.Fail(TEXT("invalid_run"));
		const auto* S = FindRun(*C.Root, Key);
		if (!S)
		{
			if (C.Operation != TEXT("quest_status")) return C.Fail(IsGuest(C) ? TEXT("quest_private") : TEXT("missing_quest"));
			// A run that has left the save is remembered by its name for a while.
			FString Status = TEXT("none");
			if (const FRow* Past = RememberedRun(*C.Root, Key, Status); Past && !AllowedViewer(*C.Root, *Past, C.Issuer)) return C.Fail(TEXT("quest_private"));
			C.Output->SetStringField(TEXT("value"), Status);
			return true;
		}
		if (C.Operation == TEXT("quest_rewards"))
		{
			VisibleClaims(*S, C.Issuer, *C.Output);
			const auto* Claims = Obj(*C.Output, TEXT("claims"));
			if (!Claims && !AllowedViewer(*C.Root, *S, C.Issuer)) return C.Fail(TEXT("quest_private"));
			int32 Pending = 0;
			if (Claims)
				for (const auto& Pair : Claims->Values) Pending += !Pair.Value->AsBool();
			C.Output->SetNumberField(TEXT("count"), Pending);
			return true;
		}
		if (!AllowedViewer(*C.Root, *S, C.Issuer)) return C.Fail(TEXT("quest_private"));
		C.Output->SetNumberField(TEXT("revision"), Int(*S, TEXT("revision")));
		if (C.Operation == TEXT("quest_status"))
		{
			C.Output->SetStringField(TEXT("value"), Str(*S, TEXT("status")));
			C.Output->SetNumberField(TEXT("version"), Int(*S, TEXT("version")));
			// Whoever waits for the verdict on an event can see whether the quest has looked at it.
			if (!IsGuest(C)) C.Output->SetNumberField(TEXT("through"), Reached(*C.Root, Key, *S));
			return true;
		}
		const FString Name = Str(A, TEXT("quest_step_id"));
		const auto* P = ProgressOf(*S, Name);
		const auto* Def = StepOf(*S, Name);
		// A player learns only what the journal has shown. The host and the conditions of the host know every step.
		if (!P || !Def || (IsGuest(C) && (Bool(*Def, TEXT("hidden")) || Str(*P, TEXT("status")).IsEmpty()))) return C.Fail(TEXT("step_private"));
		C.Output->SetNumberField(TEXT("attempt"), Int(*P, TEXT("attempt")));
		C.Output->SetStringField(TEXT("status"), Str(*P, TEXT("status")).IsEmpty() ? FString(TEXT("locked")) : Str(*P, TEXT("status")));
		const int64 Target = TargetOf(*Def);
		C.Output->SetNumberField(TEXT("target"), Target);
		if (C.Operation == TEXT("quest_step_count"))
		{
			C.Output->SetNumberField(TEXT("count"), Int(*P, TEXT("count")));
			if (!IsGuest(C) && P->HasField(TEXT("seq"))) C.Output->SetNumberField(TEXT("decisive_seq"), Int(*P, TEXT("seq")));
			return true;
		}
		double Value = 0;
		const bool Known = Meter(C, *S, *Def, Value, {}, nullptr, HandsIn(*C.Root, *S, C.Issuer));
		C.Output->SetBoolField(TEXT("known"), Known);
		if (Known)
		{
			C.Output->SetNumberField(TEXT("value"), Value);
			C.Output->SetBoolField(TEXT("ready"), Value >= double(Target - Int(*P, TEXT("count"))) && Str(*P, TEXT("status")) == TEXT("open"));
		}
		else C.Output->RemoveField(TEXT("status")); // No scalar fallback for unknown measurements.
		return true;
	}

	/** Everything that this person can still collect, also from quests of a crew that they have left. */
	bool Claims(FESGContext& C, const FRow& A)
	{
		auto& All = Ensure(*C.Output, TEXT("claims"));
		int32 Left = int32(Positive(A, TEXT("limit"), 256, 1024));
		if (!Left) return C.Fail(TEXT("invalid_page"));
		for (const FString& Run : RunNames(*C.Root, [&](const FRow& S) { return Owes(S, C.Issuer); }))
		{
			if (--Left < 0)
			{
				C.Output->SetBoolField(TEXT("more"), true);
				break;
			}
			const FRow& S = *FindRun(*C.Root, Run);
			FRow Own;
			VisibleClaims(S, C.Issuer, Own);
			const FRow* Marks = Obj(Own, TEXT("claims"));
			auto& Entry = Ensure(All, Run);
			Entry.SetStringField(TEXT("quest_id"), Str(S, TEXT("quest_id")));
			Entry.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")));
			for (const auto& Pair : Marks->Values)
			{
				if (Pair.Value->AsBool()) continue;
				auto& Reward = Ensure(Ensure(Entry, TEXT("rewards")), FString(*Pair.Key));
				const FRow& Claim = *Obj(*Obj(S, TEXT("claims")), FString(*Pair.Key));
				if (!Str(Claim, TEXT("step")).IsEmpty()) Reward.SetStringField(TEXT("step"), Str(Claim, TEXT("step")));
				// The rewards of a quest that has to be handed in come with that.
				Reward.SetBoolField(TEXT("open"), !(Bool(Claim, TEXT("quest_reward")) && Str(S, TEXT("status")) == TEXT("ready")));
				for (const TCHAR* Part : {TEXT("choices"), TEXT("selected"), TEXT("blocked_by"), TEXT("shares"), TEXT("reward_data")})
					if (const FRow* Values = Obj(Own, Part); Values && Values->HasField(Pair.Key)) Reward.SetField(Part, Values->TryGetField(Pair.Key));
			}
		}
		return true;
	}

	/** False for a quest that nobody has defined or played, when the question does not say anything about it either. */
	static bool IsHeardOf(const FRow& Root, const FRow& A, const FString& Quest)
	{
		static const TSet<FString> Terms{TEXT("steps"), TEXT("needs_steps"), TEXT("holder"), TEXT("members"), TEXT("roles"), TEXT("args"), TEXT("start_when"), TEXT("on_start"), TEXT("reuse"), TEXT("cycle"),
			TEXT("repeats"), TEXT("most_runs"), TEXT("rest"), TEXT("failure_rest"), TEXT("period"), TEXT("once_per"), TEXT("exclusion"), TEXT("exclusion_for"), TEXT("open_claims"),
			TEXT("deadline"), TEXT("time_limit"), TEXT("day_ms"), TEXT("clock"), TEXT("first_invalid_day")};
		if (Definition(Root, Quest)) return true;
		for (const auto& Pair : A.Values)
			if (Terms.Contains(FString(*Pair.Key))) return true;
		bool bFound = false;
		EachRun(Root, [&](const FString&, const FRow& S) { return !(bFound |= Str(S, TEXT("quest_id")) == Quest); });
		if (const FRow* All = bFound ? nullptr : Rows(Root, TEXT("$ledger")))
			for (const auto& Pair : All->Values) bFound |= Str(*AsRow(Pair.Value), TEXT("quest_id")) == Quest;
		return bFound;
	}

	bool CanStart(FESGContext& C, const FRow& A)
	{
		const FString Quest = Str(A, TEXT("quest_id"));
		if (!Id(Quest) || !OptionalIds(A, {TEXT("owner"), TEXT("exclusion"), TEXT("cycle")})) return C.Fail(TEXT("invalid_quest"));
		// The definition may be known to the world, or the host names only the terms that matter here.
		TSharedRef<FRow> Whole = MakeShared<FRow>(A);
		if (Definition(*C.Root, Quest) && !Offer(C, A, Whole)) return false;
		if (!IsHeardOf(*C.Root, A, Quest))
		{
			C.Output->SetBoolField(TEXT("value"), false);
			C.Output->SetStringField(TEXT("reason"), TEXT("missing_definition"));
			return true;
		}
		const FString Owner = OwnerOfOffer(C, *Whole);
		FRow Me;
		Me.SetStringField(TEXT("owner"), Owner);
		Me.SetStringField(TEXT("quest_id"), Quest);
		for (const TCHAR* Field : {TEXT("holder"), TEXT("roles"), TEXT("args")})
			if (Whole->HasField(Field)) Me.SetField(Field, Whole->TryGetField(Field));
		// The answer must not promise what quest_start would refuse to this person.
		if (!MayAccept(C, *Whole, Owner)) return C.Fail(TEXT("quest_private"));
		FString Reason;
		int64 NextAt = -1;
		FRow Past;
		if (C.Attempt([&] { return Admit(C, *Whole, Owner, {}, NextAt, Past); }, Reason) && Whole->HasField(TEXT("start_when")))
		{
			FString Problem;
			const EAnswer Answer = Ask(C, Me, {}, Whole->TryGetField(TEXT("start_when")), {}, Problem);
			if (Answer == EAnswer::Open) return C.Fail(TEXT("unknown"));
			if (Answer == EAnswer::No) Reason = TEXT("quest_locked");
		}
		C.Output->SetBoolField(TEXT("value"), Reason.IsEmpty());
		if (!Reason.IsEmpty()) C.Output->SetStringField(TEXT("reason"), Reason);
		if (NextAt >= 0) C.Output->SetNumberField(TEXT("next_at"), NextAt);
		return true;
	}

	/** Why a step does not move. The host sees every test, a player only what the journal shows anyway. */
	bool Explain(FESGContext& C, const FRow& A)
	{
		const FString Run = Str(A, TEXT("run")), Only = Str(A, TEXT("quest_step_id"));
		const auto* S = FindRun(*C.Root, Run);
		const bool bHost = !IsGuest(C);
		if (!S || (!bHost && !AllowedViewer(*C.Root, *S, C.Issuer))) return C.Fail(bHost ? TEXT("missing_quest") : TEXT("quest_private"));
		if (!OptionalIds(A, {TEXT("quest_step_id")}) || !OptionalIntegers(A, {TEXT("seq")}, 1) || (A.HasField(TEXT("seq")) && !bHost)) return C.Fail(TEXT("invalid_run"));
		C.Output->SetStringField(TEXT("status"), Str(*S, TEXT("status")));
		for (const TCHAR* Field : {TEXT("reason"), TEXT("paused_at")})
			if (S->HasField(Field)) C.Output->SetField(Field, S->TryGetField(Field));
		if (const auto Missing = BlockingFor(*S, bHost); Missing.Num()) C.Output->SetArrayField(TEXT("blocking"), Missing);
		if (bHost && S->HasField(TEXT("held"))) C.Output->SetField(TEXT("held"), S->TryGetField(TEXT("held")));
		const FRow* Event = A.HasField(TEXT("seq")) ? EventAt(*C.Root, Int(A, TEXT("seq"))) : nullptr;
		if (A.HasField(TEXT("seq")) && !Event) return C.Fail(TEXT("history_unavailable"));
		for (const auto& V : Arr(*S, TEXT("steps")))
		{
			const auto& Step = *AsRow(V);
			const FString Name = Str(Step, TEXT("quest_step_id"));
			const FRow* P = ProgressOf(*S, Name);
			const FString Status = P ? Str(*P, TEXT("status")) : FString();
			if ((!Only.IsEmpty() && Name != Only) || (!bHost && (Bool(Step, TEXT("hidden")) || !P || !Int(*P, TEXT("attempt"))))) continue;
			auto& Item = Ensure(Ensure(*C.Output, TEXT("steps")), Name);
			Item.SetStringField(TEXT("status"), Status.IsEmpty() ? FString(TEXT("locked")) : Status);
			Item.SetNumberField(TEXT("count"), P ? Int(*P, TEXT("count")) : 0);
			Item.SetNumberField(TEXT("target"), TargetOf(Step));
			if (P && P->HasField(TEXT("reason"))) Item.SetField(TEXT("reason"), P->TryGetField(TEXT("reason")));
			else if (Status == TEXT("open") && WaitsForRole(*S, Step)) Item.SetStringField(TEXT("reason"), TEXT("role_lost"));
			if (P && P->HasField(TEXT("due"))) Item.SetField(TEXT("due"), P->TryGetField(TEXT("due")));
			if (!bHost) continue;
			if (Status.IsEmpty())
			{
				TArray<FValue> Waits;
				for (const auto& Parent : Arr(Step, TEXT("needs")))
					if (const FRow* Before = ProgressOf(*S, Parent->AsString()); !Before || Str(*Before, TEXT("status")) != TEXT("done")) Waits.Add(Parent);
				Item.SetArrayField(TEXT("waits_for"), Waits);
			}
			if (P)
				for (const TCHAR* Field : {TEXT("ignored"), TEXT("ignored_seq"), TEXT("ignored_reason"), TEXT("unknown")})
					if (P->HasField(Field)) Item.SetField(Field, P->TryGetField(Field));
			FString Why;
			if (Event)
			{
				const bool bCounts = P && Qualifies(*C.Root, *S, Step, *P, *Event, &Why);
				Item.SetBoolField(TEXT("counts"), bCounts);
				if (!bCounts) Item.SetStringField(TEXT("because"), P ? Why : FString(TEXT("not_open")));
			}
			for (const TCHAR* Field : {TEXT("done_when"), TEXT("fail_when")})
				if (Step.HasField(Field))
				{
					FString Problem;
					const EAnswer Answer = Ask(C, *S, Name, Step.TryGetField(Field), {}, Problem, {}, Step.HasField(TEXT("hand_in")) ? HandsIn(*C.Root, *S, C.Issuer) : FString());
					Item.SetStringField(Field, Answer == EAnswer::Yes ? TEXT("true") : Answer == EAnswer::No ? TEXT("false") : Problem.IsEmpty() ? TEXT("unknown") : *Problem);
				}
			if (double Value = 0; Step.HasField(TEXT("measure")) && Meter(C, *S, Step, Value, {}, nullptr, HandsIn(*C.Root, *S, C.Issuer))) Item.SetNumberField(TEXT("measure"), Value);
		}
		return true;
	}

	// The reserved key is outside the flat ID grammar. All data here is scoped to one host world.
	bool Publish(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent || !OptionalFields(A, EJson::Object, {TEXT("locations"), TEXT("overrides")}) ||
			!IdList(A, TEXT("unavailable")) || !OptionalIntegers(A, {TEXT("travel"), TEXT("revision")}, 0))
			return C.Fail(TEXT("invalid_guidance"));
		const int64 Travel = Int(A, TEXT("travel"), -1);
		auto& Locations = Ensure(Ensure(C.State(TEXT("quests")), TEXT("$views")), C.Issuer);
		const int64 Revision = Int(Locations, TEXT("revision"));
		if (Travel < Int(Locations, TEXT("travel")) || Revision != Int(A, TEXT("revision"), -1))
			return C.Fail(TEXT("stale_guidance"));
		for (const TCHAR* Field : {TEXT("locations"), TEXT("overrides")})
		{
			const auto* Values = Obj(A, Field);
			if (!Values) continue;
			if (Values->Values.Num() > 256) return C.Fail(TEXT("invalid_guidance"));
			for (const auto& Pair : Values->Values)
			{
				if (!Id(FString(*Pair.Key))) return C.Fail(TEXT("invalid_guidance"));
				if (FCString::Strcmp(Field, TEXT("locations")) == 0)
				{
					if (!Id(Str(*Values, FString(*Pair.Key)))) return C.Fail(TEXT("invalid_guidance"));
				}
				else
				{
					const auto* Assignments = AsRow(Pair.Value);
					if (!Assignments || Assignments->Values.Num() > 64) return C.Fail(TEXT("invalid_guidance"));
					for (const auto& Item : Assignments->Values)
						if (!Id(FString(*Item.Key)) || !Id(Str(*Assignments, FString(*Item.Key)))) return C.Fail(TEXT("invalid_guidance"));
				}
			}
		}
		Locations.Values.Reset();
		for (const TCHAR* Field : {TEXT("travel"), TEXT("locations"), TEXT("overrides"), TEXT("unavailable")})
			if (A.HasField(Field)) Locations.SetField(Field, A.Values[Field]);
		Locations.SetNumberField(TEXT("revision"), Revision + 1);
		Locations.SetNumberField(TEXT("baseline"), Committed(*C.Root));
		Locations.SetNumberField(TEXT("published_at"), C.Now);
		return Tracker(C, A);
	}

	bool Tracker(FESGContext& C, const FRow& A)
	{
		const auto* Views = Rows(*C.Root, TEXT("$views"));
		const auto* Current = Views ? Obj(*Views, C.Issuer) : nullptr;
		if ((A.HasField(TEXT("travel")) && Int(A, TEXT("travel"), -1) != (Current ? Int(*Current, TEXT("travel")) : 0)) ||
			(A.HasField(TEXT("scope")) && Str(A, TEXT("scope")) != C.Scope)) return C.Fail(TEXT("stale_guidance"));
		// Before the host names any places the quests are there without the markers that depend on them.
		if (!Journal(C, Current ? *Current : FRow())) return false;
		C.Output->SetStringField(TEXT("scope"), C.Scope);
		C.Output->SetNumberField(TEXT("revision"), Current ? Int(*Current, TEXT("revision")) : 0);
		const bool bGuest = IsGuest(C);
		const int64 High = Committed(*C.Root), Oldest = Trimmed(*C.Root);
		const int64 From = FMath::Max(Current ? Int(*Current, TEXT("baseline")) : 0, Int(A, TEXT("after"), bGuest ? 0 : High));
		if (From > High) return C.Fail(TEXT("stale_guidance"));
		// A player is told the place of the last own cue, not of the last event. Otherwise the window would change with
		// everything that happens in the world.
		int64 Through = bGuest ? From : High;
		// A missing history primes the current view silently. Never replay stale celebration cues.
		if (bGuest || From >= Oldest)
			for (int64 I = FMath::Max(From, Oldest) + 1; I <= High; ++I)
			{
				const auto* E = EventAt(*C.Root, I);
				if (!E || (Str(*E, TEXT("event")) != TEXT("quest_done") && Str(*E, TEXT("event")) != TEXT("quest_ready"))) continue;
				const FString Key = Str(*E, TEXT("run"));
				const auto* Run = FindRun(*C.Root, Key);
				if (!Run || !AllowedViewer(*C.Root, *Run, C.Issuer)) continue;
				if (bGuest) Through = I;
				if (!bGuest || A.HasField(TEXT("after"))) Ensure(*C.Output, TEXT("feedback")).SetNumberField(Key, I);
			}
		C.Output->SetNumberField(TEXT("through"), Through);
		return true;
	}
}
