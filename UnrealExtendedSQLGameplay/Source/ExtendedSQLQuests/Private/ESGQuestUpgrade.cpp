// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"

// A released quest changes while people play it. What they have earned and counted stays theirs, and an upgrade that
// would cost somebody the quest is refused instead.
namespace ESG::Quests
{
	static bool SameEvidence(const FRow& Previous, const FRow& Next)
	{
		for (const TCHAR* Field : {TEXT("event"), TEXT("subject"), TEXT("counts"), TEXT("count_key"), TEXT("default_amount"), TEXT("sequence"), TEXT("scale"), TEXT("unit"),
			TEXT("per_event"), TEXT("floor"), TEXT("per_actor"), TEXT("per_subject"), TEXT("subject_key"), TEXT("exclusive"), TEXT("since"), TEXT("evidence"),
			TEXT("if_wrong"), TEXT("actor_role"), TEXT("subject_role"), TEXT("filter"), TEXT("also"),
			TEXT("contributors"), TEXT("attempt_key"), TEXT("run_key"), TEXT("participants_key"), TEXT("eligible_key"),
			TEXT("measure"), TEXT("hand_in"), TEXT("partial"), TEXT("duration"), TEXT("since_admission")})
		{
			// Runs of an earlier version do not write out that a live amount reads a fact.
			const bool bMeter = FCString::Strcmp(Field, TEXT("measure")) == 0;
			const auto L = bMeter ? MeterOf(Previous) : Previous.TryGetField(Field), R = bMeter ? MeterOf(Next) : Next.TryGetField(Field);
			if ((L.IsValid() != R.IsValid()) || (L && !Same(*L, *R))) return false;
		}
		return true;
	}

	static bool Named(const FRow& A, const FString& List, const FString& IdKey)
	{
		return Arr(A, List).ContainsByPredicate([&](const FValue& V){ return V->AsString() == IdKey; });
	}

	/** Add the counts of an old step to a new one that takes its place together with others. */
	static void Merge(FRow& Into, const FRow& Other, const FRow& Def, bool bAny)
	{
		const FString Left = Str(Into, TEXT("status")), Right = Str(Other, TEXT("status"));
		auto Lost = [](const FString& Status) { return Status == TEXT("skipped") || Status == TEXT("failed"); };
		const bool bDone = bAny ? Left == TEXT("done") || Right == TEXT("done") : Left == TEXT("done") && Right == TEXT("done");
		for (const TCHAR* Field : {TEXT("credited"), TEXT("by_subject"), TEXT("contributions")})
			if (const FRow* More = Obj(Other, Field))
				for (const auto& Pair : More->Values) Ensure(Into, Field).SetNumberField(FString(*Pair.Key), Int(Ensure(Into, Field), FString(*Pair.Key)) + Int(*More, FString(*Pair.Key)));
		if (const FRow* Seen = Obj(Other, TEXT("seen")))
			for (const auto& Pair : Seen->Values) Ensure(Into, TEXT("seen")).SetBoolField(Pair.Key, true);
		const int64 Sum = Str(Def, TEXT("counts")) == TEXT("different") && Obj(Into, TEXT("seen")) ? Obj(Into, TEXT("seen"))->Values.Num() : Int(Into, TEXT("count")) + Int(Other, TEXT("count"));
		Into.SetNumberField(TEXT("count"), FMath::Min(Sum, TargetOf(Def)));
		for (const TCHAR* Field : {TEXT("attempt"), TEXT("opened_after"), TEXT("from"), TEXT("seq")})
			if (Other.HasField(Field)) Into.SetNumberField(Field, FMath::Max(Int(Into, Field), Int(Other, Field)));
		if (Other.HasField(TEXT("last_actor"))) Into.SetField(TEXT("last_actor"), Other.TryGetField(TEXT("last_actor")));
		const FString Status = bDone ? FString(TEXT("done")) : Lost(Left) && Lost(Right) ? Left : FString(TEXT("open"));
		Into.SetStringField(TEXT("status"), Status);
		if (Status == TEXT("open")) Into.RemoveField(TEXT("reason"));
	}

	/** Bring one old step into its new form. */
	static TSharedRef<FRow> Carry(FESGContext& C, const FRow& S, const FRow& A, const FRow& Old, const FRow& Previous, const FRow& Def, bool bMerged)
	{
		const FString From = Str(Old, TEXT("quest_step_id"));
		auto Entry = Clone(Previous);
		const FString Status = Str(*Entry, TEXT("status"));
		const bool bLive = Status == TEXT("open") || Status == TEXT("suspended"), bRestart = Named(A, TEXT("restart"), From);
		if (!bLive)
		{
			if (bRestart) C.Fail(TEXT("terminal_attempt"));
			// A step that already counts although it is not open yet keeps its count only for the same evidence.
			if (Status.IsEmpty() && CountsEarly(Def) && !SameEvidence(Old, Def))
			{
				Entry->Values.Reset();
				Entry->SetNumberField(TEXT("from"), Int(S, TEXT("cursor")));
			}
			return Entry;
		}
		if (bRestart)
		{
			const int64 Attempt = Int(*Entry, TEXT("attempt"));
			Entry->Values.Reset();
			Entry->SetNumberField(TEXT("attempt"), Attempt + 1);
			if (CountsEarly(Def)) Entry->SetNumberField(TEXT("from"), Int(S, TEXT("cursor")));
		}
		else
		{
			if (!bMerged && !SameEvidence(Old, Def))
			{
				C.Fail(TEXT("restart_required"));
				return Entry;
			}
			if (Status == TEXT("open") && Entry->HasField(TEXT("due")))
				Entry->SetNumberField(TEXT("remaining"), FMath::Max<int64>(0, Int(*Entry, TEXT("due")) - Int(S, TEXT("clock"))));
		}
		Entry->RemoveField(TEXT("due"));
		Entry->SetStringField(TEXT("status"), TEXT("suspended"));
		return Entry;
	}

	/** An easier target may be reached already. The recorded prefix is the base of every later recount. */
	void Rebase(FRow& Entry, const FRow& Def)
	{
		if (Str(Entry, TEXT("status")) != TEXT("suspended")) return;
		// The full count stays until the step opens, because yet another version may ask for more again.
		if (Def.HasField(TEXT("event")) && Str(Def, TEXT("counts")) != TEXT("in_order") && Int(Entry, TEXT("count")) >= Int(Def, TEXT("target"), 1)) Entry.SetBoolField(TEXT("relaxed"), true);
		else Entry.RemoveField(TEXT("relaxed"));
		auto Base = MakeShared<FRow>();
		for (const TCHAR* Field : {TEXT("count"), TEXT("seen"), TEXT("credited"), TEXT("by_subject"), TEXT("hands"), TEXT("contributions"), TEXT("last_actor")})
			if (Entry.HasField(Field)) Base->SetField(Field, Entry.Values[Field]);
		Entry.SetObjectField(TEXT("baseline"), Clone(*Base));
	}

	bool RebindGraph(FESGContext& C, FRow& S, const FRow& A, const TArray<FValue>& Ordered, int64 Threshold)
	{
		if (!IdList(A, TEXT("remove")) || !IdList(A, TEXT("restart")) || !Positive(A, TEXT("version")) ||
			Int(A, TEXT("version")) <= Int(S, TEXT("version"))) return C.Fail(TEXT("invalid_upgrade"));
		const auto& OldProgress = Ensure(S, TEXT("progress"));
		const auto& OldClaims = Ensure(S, TEXT("claims"));
		const auto& OldReplacements = Ensure(S, TEXT("recovered"));
		FRow Definitions, FutureRewards;
		auto IndexAwards = [&](const FRow& Step)
		{
			for (const auto& V : Arr(Step, TEXT("rewards")))
				FutureRewards.SetStringField(Str(*AsRow(V), TEXT("reward_id")), Str(Step, TEXT("quest_step_id")));
		};
		IndexAwards(A);
		for (const auto& V : Ordered)
		{
			Definitions.SetField(Str(*AsRow(V), TEXT("quest_step_id")), V);
			IndexAwards(*AsRow(V));
		}
		const auto* Names = Obj(A, TEXT("step_map"));
		const auto* Merges = Obj(A, TEXT("merge"));
		const auto* Rewards = Obj(A, TEXT("reward_map"));
		for (const TCHAR* Field : {TEXT("step_map"), TEXT("reward_map"), TEXT("merge")})
			if (A.HasField(Field) && !Obj(A, Field)) return C.Fail(TEXT("invalid_remap"));
		// One name moves a step. A list of names splits it, and each part goes on with what was counted.
		auto NewNames = [&](const FString& Old)
		{
			TArray<FString> To;
			if (Names && Names->HasTypedField<EJson::Array>(Old))
				for (const auto& V : Arr(*Names, Old)) To.Add(V->Type == EJson::String ? V->AsString() : FString());
			else To.Add(Names && Names->HasField(Old) ? Str(*Names, Old) : Old);
			if (To.IsEmpty()) To.AddDefaulted();
			return To;
		};
		if (Names)
			for (const auto& Pair : Names->Values)
			{
				if (!OldProgress.HasField(Pair.Key)) return C.Fail(TEXT("invalid_remap"));
				for (const FString& To : NewNames(FString(*Pair.Key)))
					if (!Id(To) || !Definitions.HasField(To)) return C.Fail(TEXT("invalid_remap"));
			}
		if (Merges)
			for (const auto& Pair : Merges->Values)
				if (!Definitions.HasField(FString(*Pair.Key)) || (Str(*Merges, FString(*Pair.Key)) != TEXT("any") && Str(*Merges, FString(*Pair.Key)) != TEXT("all"))) return C.Fail(TEXT("invalid_remap"));
		for (const TCHAR* List : {TEXT("remove"), TEXT("restart")})
			for (const auto& V : Arr(A, List))
				if (!OldProgress.HasField(V->AsString())) return C.Fail(TEXT("invalid_remap"));
		auto Progress = MakeShared<FRow>(), Claims = MakeShared<FRow>(), Replacements = MakeShared<FRow>();
		for (const auto& V : Arr(S, TEXT("steps")))
		{
			const auto& Old = *AsRow(V);
			const FString From = Str(Old, TEXT("quest_step_id"));
			if (Named(A, TEXT("remove"), From))
			{
				if (Definitions.HasField(From) || (Names && Names->HasField(From))) return C.Fail(TEXT("invalid_remap"));
				continue;
			}
			for (const FString& To : NewNames(From))
			{
				const auto* Def = Obj(Definitions, To);
				const auto* Previous = Obj(OldProgress, From);
				const bool bMerged = Merges && Merges->HasField(To);
				if (!Def || !Previous || (Progress->HasField(To) && !bMerged)) return C.Fail(TEXT("invalid_remap"));
				const auto Entry = Carry(C, S, A, Old, *Previous, *Def, bMerged);
				if (!C.Error.IsEmpty()) return false;
				if (OldReplacements.HasField(From)) Replacements->SetField(To, OldReplacements.Values[*From]);
				if (!Progress->HasField(To))
				{
					Progress->SetObjectField(To, Entry);
					continue;
				}
				// Both were laid aside together. For the comparison of their states they count as open.
				auto& Into = Ensure(*Progress, To);
				for (FRow* Part : {&Into, &*Entry})
					if (Str(*Part, TEXT("status")) == TEXT("suspended")) Part->SetStringField(TEXT("status"), TEXT("open"));
				Merge(Into, *Entry, *Def, Str(*Merges, To) == TEXT("any"));
				if (Str(Into, TEXT("status")) == TEXT("open")) Into.SetStringField(TEXT("status"), TEXT("suspended"));
			}
		}
		for (const auto& V : Ordered)
		{
			const auto& Def = *AsRow(V);
			const FString Name = Str(Def, TEXT("quest_step_id"));
			if (Progress->HasField(Name)) Rebase(Ensure(*Progress, Name), Def);
			// Nobody kept evidence for a step that did not exist. It counts from here on.
			else if (CountsEarly(Def)) Ensure(*Progress, Name).SetNumberField(TEXT("from"), Int(S, TEXT("cursor")));
		}
		if (Rewards)
			for (const auto& Pair : Rewards->Values)
				if (!OldClaims.HasField(FString(*Pair.Key)) || !Id(Str(*Rewards, FString(*Pair.Key)))) return C.Fail(TEXT("invalid_remap"));
		for (const auto& Pair : OldClaims.Values)
		{
			const FString Target = Rewards ? Str(*Rewards, FString(*Pair.Key), FString(*Pair.Key)) : FString(*Pair.Key);
			auto Claim = Clone(*AsRow(Pair.Value));
			const FString Original = Str(*Claim, TEXT("step"));
			const FString Updated = Original.IsEmpty() ? Original : NewNames(Original)[0];
			if (Target != FString(*Pair.Key) && Claim->HasField(TEXT("jobs"))) return C.Fail(TEXT("delivery_bound"));
			const auto* P = Obj(*Progress, Updated);
			if (Claims->HasField(Target) || (FutureRewards.HasField(Target) &&
				(!P || Str(*P, TEXT("status")) != TEXT("done") || Str(FutureRewards, Target) != Updated)))
				return C.Fail(TEXT("claim_collision"));
			Claim->SetStringField(TEXT("step"), Updated);
			Claims->SetObjectField(Target, Claim);
		}
		if (S.HasField(TEXT("tracking")))
		{
			auto& Tracking = Ensure(S, TEXT("tracking"));
			for (const FString& Who : SortedKeys(Tracking))
			{
				auto& Pref = Ensure(Tracking, Who);
				const FString Focus = Str(Pref, TEXT("focus"));
				const FString Next = Focus.IsEmpty() ? Focus : NewNames(Focus)[0];
				Pref.SetStringField(TEXT("focus"), Definitions.HasField(Next) ? Next : FString());
			}
		}
		S.SetObjectField(TEXT("progress"), Progress);
		S.SetObjectField(TEXT("claims"), Claims);
		S.SetObjectField(TEXT("recovered"), Replacements);
		S.SetArrayField(TEXT("steps"), Ordered);
		S.SetArrayField(TEXT("rewards"), Arr(A, TEXT("rewards")));
		S.SetNumberField(TEXT("needs_steps"), Threshold);
		S.SetNumberField(TEXT("version"), Int(A, TEXT("version")));
		return true;
	}

	/** The definition that the world knows by now, with the changes that lead to it from the version of this run. */
	static bool FromCatalog(FESGContext& C, const FRow& S, FRow& Out)
	{
		const FRow* Known = Definition(*C.Root, Str(S, TEXT("quest_id")));
		const FRow* Terms = Known ? Obj(*Known, TEXT("terms")) : nullptr;
		if (!Terms) return C.Fail(TEXT("missing_definition"));
		// Whoever started this run has given it terms of its own. They stay.
		static const TSet<FString> Ends{TEXT("deadline"), TEXT("time_limit"), TEXT("day_ms"), TEXT("clock"), TEXT("first_invalid_day")};
		TSet<FString> Own;
		for (const auto& V : Arr(S, TEXT("own"))) Own.Add(V->AsString());
		const bool bOwnEnd = Own.Intersect(Ends).Num() > 0;
		for (const auto& Pair : Terms->Values)
			if (!Out.HasField(FString(*Pair.Key)) && FString(*Pair.Key) != TEXT("begins") && FString(*Pair.Key) != TEXT("begins_for") && !Own.Contains(FString(*Pair.Key)) && !(bOwnEnd && Ends.Contains(FString(*Pair.Key)))) Out.SetField(FString(*Pair.Key), Pair.Value);
		if (const FRow* All = Obj(*Known, TEXT("upgrades")))
			if (const FRow* Changes = Obj(*All, LexToString(Int(S, TEXT("version")))))
				for (const auto& Pair : Changes->Values) Out.SetField(Pair.Key, Pair.Value);
		Out.SetNumberField(TEXT("version"), Int(*Known, TEXT("version")));
		return true;
	}

	static int64 RequiredSteps(const FRow& Row)
	{
		int64 Count = 0;
		for (const auto& V : Arr(Row, TEXT("steps"))) Count += AsRow(V) && !Bool(*AsRow(V), TEXT("optional")) && !AsRow(V)->HasField(TEXT("replaces"));
		return Count;
	}

	bool Upgrade(FESGContext& C, const FString& Run, const FRow& A)
	{
		auto& S = EditRun(C, Run);
		S.SetNumberField(TEXT("clock"), FMath::Max(Int(S, TEXT("clock")), Int(S, TEXT("paused_at"), C.Now)));
		auto Given = MakeShared<FRow>(A);
		if (!A.HasField(TEXT("steps")) && !FromCatalog(C, S, *Given)) return false;
		// What the new version does not mention stays as it was accepted.
		if (!Given->HasField(TEXT("rewards"))) Given->SetArrayField(TEXT("rewards"), Arr(S, TEXT("rewards")));
		for (const TCHAR* Field : {TEXT("roles"), TEXT("args")})
		{
			const FRow* Old = Obj(S, Field);
			const FRow* New = Obj(*Given, Field);
			if (!Old && !New) continue;
			auto Both = New ? MakeShared<FRow>(*New) : MakeShared<FRow>();
			// A version can add names. Who plays a role was decided at the start.
			if (Old)
				for (const auto& Pair : Old->Values) Both->SetField(Pair.Key, Pair.Value);
			Given->SetObjectField(Field, Both);
		}
		for (const TCHAR* Field : {TEXT("holder"), TEXT("cycle_since"), TEXT("allow_roster_change")})
			if (S.HasField(Field)) Given->SetField(Field, S.TryGetField(Field));
		TArray<FValue> People;
		if (const FRow* Members = Obj(S, TEXT("members")))
			for (const FString& Person : SortedKeys(*Members)) People.Add(MakeShared<FJsonValueString>(Person));
		Given->SetArrayField(TEXT("members"), People);
		// "One of three" stays one of them. Only a quest that asked for all steps asks for all of the new ones.
		const int64 Goal = Int(S, TEXT("needs_steps"));
		if (Given->HasField(TEXT("needs_steps"))) S.SetBoolField(TEXT("needs_all"), false);
		else if (!Bool(S, TEXT("needs_all"), Goal == RequiredSteps(S))) Given->SetNumberField(TEXT("needs_steps"), FMath::Clamp<int64>(Goal, 1, FMath::Max<int64>(1, RequiredSteps(*Given))));
		TSharedRef<FRow> Whole = MakeShared<FRow>();
		TArray<FValue> Ordered;
		int64 Threshold = 0;
		if (!Prepared(C, *Given, Whole) || !CompileGraph(C, *Whole, Ordered, Threshold)) return false;

		// The other terms are checked like those of a start. They replace the old ones where the version names them.
		auto Terms = MakeShared<FRow>(*Whole);
		for (const TCHAR* Field : {TEXT("members"), TEXT("holder"), TEXT("generation"), TEXT("needs_roles")}) Terms->RemoveField(Field);
		FRow Trial;
		if (!PinTerms(C, Trial, *Terms)) return false;
		for (const TCHAR* Field : {TEXT("repeats"), TEXT("ends"), TEXT("can_give_up"), TEXT("share"), TEXT("members_act"), TEXT("act_role"), TEXT("replaceable"), TEXT("rest"), TEXT("failure_rest"),
			TEXT("most_runs"), TEXT("period"), TEXT("once_per"), TEXT("on_fail"), TEXT("penalty"), TEXT("on_loss"), TEXT("open_claims"), TEXT("turn_in_poi"), TEXT("turn_in_role"), TEXT("args"), TEXT("roles"), TEXT("travels"), TEXT("ends_on_failure"), TEXT("excuses_skipped"), TEXT("data")})
			if (Whole->HasField(Field)) S.SetField(Field, Whole->Values[Field]);
		// An end that would have passed already is not taken over. The run keeps the one that it was accepted with.
		const int64 Clock = Int(S, TEXT("clock"));
		if (const int64 End = Int(*Whole, TEXT("deadline")); Whole->HasField(TEXT("deadline")) && (!End || End >= Clock)) S.SetNumberField(TEXT("deadline"), End);
		if (const int64 Limit = Int(*Whole, TEXT("time_limit")))
		{
			// Pauses and journeys have moved the end. So it moves by what the new version adds or takes.
			const int64 Before = Int(S, TEXT("time_limit"));
			const int64 End = Before ? Later(Int(S, TEXT("deadline")), Limit) - Before : Later(Clock, Limit);
			if (End >= Clock)
			{
				S.SetNumberField(TEXT("deadline"), End);
				S.SetNumberField(TEXT("time_limit"), Limit);
			}
		}
		if (!RebindGraph(C, S, *Whole, Ordered, Threshold) || !SettleGraph(C, S, {}) || !ReadEvents(C, S, Int(S, TEXT("cursor")), 0)) return false;
		// A new version may finish a quest. It may never cost somebody the quest.
		return Str(S, TEXT("status")) != TEXT("failed") || C.Fail(TEXT("impossible_upgrade"));
	}

	// ---- A new name for a quest

	static void AddPast(FRow& Into, const FRow& More)
	{
		for (const TCHAR* Field : {TEXT("runs"), TEXT("done"), TEXT("failed"), TEXT("retired")})
			if (More.HasField(Field)) Into.SetNumberField(Field, Int(Into, Field) + Int(More, Field));
		for (const TCHAR* Field : {TEXT("cursor"), TEXT("rest_until")})
			if (More.HasField(Field)) Into.SetNumberField(Field, FMath::Max(Int(Into, Field), Int(More, Field)));
		if (Bool(More, TEXT("taken"))) Into.SetBoolField(TEXT("taken"), true);
		if (More.HasField(TEXT("most_runs"))) Into.SetNumberField(TEXT("most_runs"), FMath::Min(Int(Into, TEXT("most_runs"), MaxUnits), Int(More, TEXT("most_runs"))));
		if (Int(More, TEXT("ended_at")) >= Int(Into, TEXT("ended_at")))
			for (const TCHAR* Field : {TEXT("ended_at"), TEXT("status"), TEXT("run"), TEXT("once_per"), TEXT("day")})
				if (More.HasField(Field)) Into.SetField(Field, More.TryGetField(Field));
		for (const TCHAR* Field : {TEXT("cycles"), TEXT("triggers"), TEXT("last")})
		{
			auto Both = Arr(Into, Field);
			Both.Append(Arr(More, Field));
			if (Both.Num()) Into.SetArrayField(Field, Both);
		}
		if (const FRow* Crew = Obj(More, TEXT("members")))
			for (const auto& Pair : Crew->Values) Ensure(Into, TEXT("members")).SetNumberField(Pair.Key, 1);
	}

	/** True if V names the quest. Then V is a copy with the new name. bNamed says that its field names a quest. */
	static bool FollowName(FValue& V, const FString& From, const FString& To, bool bNamed)
	{
		if (!V) return false;
		if (V->Type == EJson::String)
		{
			if (!bNamed || !V->AsString().Equals(From, ESearchCase::CaseSensitive)) return false;
			V = MakeShared<FJsonValueString>(To);
			return true;
		}
		if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			bool bFound = false;
			for (auto& Item : Items) bFound |= FollowName(Item, From, To, bNamed);
			if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Items));
			return bFound;
		}
		if (V->Type != EJson::Object) return false;
		// These events are about the quest itself. Their subject is its name.
		static const TSet<FString> OfQuest{TEXT("quest_started"), TEXT("quest_ready"), TEXT("quest_done"), TEXT("quest_failed"), TEXT("quest_retired"), TEXT("quest_penalty_paid")};
		const FRow& Row = *V->AsObject();
		const bool bEvent = OfQuest.Contains(Str(Row, TEXT("event")));
		TSharedPtr<FRow> Next;
		for (const auto& Pair : Row.Values)
		{
			const bool bThis = Pair.Key == TEXT("quest_id") || Pair.Key == TEXT("quest") || Pair.Key == TEXT("quests") || (bEvent && Pair.Key == TEXT("subject"));
			FValue Child = Pair.Value;
			if (!FollowName(Child, From, To, bThis)) continue;
			if (!Next) Next = MakeShared<FRow>(Row);
			Next->SetField(Pair.Key, Child);
		}
		if (Next) V = MakeShared<FJsonValueObject>(Next);
		return Next.IsValid();
	}

	bool Rename(FESGContext& C, const FRow& A)
	{
		const FString From = Str(A, TEXT("quest_id")), To = Str(A, TEXT("to"));
		const int64 Limit = Positive(A, TEXT("limit"), 64, 256);
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
		if (!Id(From) || !Id(To) || From == To || !Limit) return C.Fail(TEXT("invalid_rename"));
		int64 Count = 0;
		bool bMore = false;
		// Other quests can name this one too, in a condition, a filter or a reward.
		for (const FString& Run : RunNames(*C.Root, [](const FRow&) { return true; }))
		{
			FValue Row = MakeShared<FJsonValueObject>(MakeShared<FRow>(*FindRun(*C.Root, Run)));
			if (!FollowName(Row, From, To, false)) continue;
			if (Count >= Limit)
			{
				bMore = true;
				break;
			}
			auto& S = EditRun(C, Run);
			Row = MakeShared<FJsonValueObject>(Clone(S));
			FollowName(Row, From, To, false);
			S.Values = Row->AsObject()->Values;
			S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
			++Count;
		}
		if (!bMore)
		{
			if (const FRow* All = Rows(*C.Root, TEXT("$ledger")))
				for (const FString& Key : SortedKeys(*All))
				{
					const FRow Copy = *Obj(*Rows(*C.Root, TEXT("$ledger")), Key);
					if (Str(Copy, TEXT("quest_id")) != From) continue;
					const FString Next = Key.Replace(*(TEXT("/") + From), *(TEXT("/") + To), ESearchCase::CaseSensitive);
					auto& Ledger = Ensure(C.State(TEXT("quests")), TEXT("$ledger"));
					Ledger.RemoveField(Key);
					auto& Row = Ensure(Ledger, Next);
					if (Row.Values.IsEmpty()) Row.Values = Copy.Values;
					else AddPast(Row, Copy);
					Row.SetStringField(TEXT("quest_id"), To);
					++Count;
				}
			if (const FRow* Known = Definition(*C.Root, From))
			{
				auto Copy = Clone(*Known);
				Ensure(*Copy, TEXT("terms")).SetStringField(TEXT("quest_id"), To);
				for (const TCHAR* Field : {TEXT("asks"), TEXT("asks_from")}) Copy->RemoveField(Field);
				const bool bNew = !Definition(*C.Root, To);
				ForgetOffer(C, From);
				auto& Catalog = Ensure(C.State(TEXT("quests")), TEXT("$catalog"));
				Catalog.RemoveField(From);
				// The new name may be defined already. Then only the old one leaves.
				if (bNew) Catalog.SetObjectField(To, Copy);
				WatchOffer(C, To);
				++Count;
			}
			if (const FRow* All = Rows(*C.Root, TEXT("$catalog")))
				for (const FString& Quest : SortedKeys(*All))
				{
					FValue Row = Rows(*C.Root, TEXT("$catalog"))->TryGetField(Quest);
					if (!FollowName(Row, From, To, false)) continue;
					Ensure(C.State(TEXT("quests")), TEXT("$catalog")).SetObjectField(Quest, Clone(*Row->AsObject()));
					++Count;
				}
			FRow Payload;
			Payload.SetStringField(TEXT("subject"), From);
			Payload.SetStringField(TEXT("quest_id"), To);
			C.Emit(TEXT("quest_renamed"), Payload);
			// Plans for later, triggers, offers and prizes of other features follow.
			FRow Others;
			Others.SetStringField(TEXT("kind"), TEXT("quest"));
			Others.SetStringField(TEXT("from"), From);
			Others.SetStringField(TEXT("to"), To);
			if (!C.Run(TEXT("rule_rename"), Others)) return false;
			// The answer counts the records of quests. The event of the other rename tells how many followed.
			C.Output = MakeShared<FRow>();
		}
		C.Output->SetNumberField(TEXT("count"), Count);
		C.Output->SetBoolField(TEXT("more"), bMore);
		return C.Error.IsEmpty();
	}
}
