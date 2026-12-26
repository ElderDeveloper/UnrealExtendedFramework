// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"

namespace ESG::Quests
{
	FRow& RunTable(FRow& Module, bool bCreate)
	{
		const auto* Family = Obj(Module, TEXT("runs"));
		if (Family && !Family->HasTypedField<EJson::String>(TEXT("run"))) return Ensure(Module, TEXT("runs"));
		// Keep existing scopes in place. Converting a large legacy save in a
		// normal command could overrun its write or per-value budget.
		if (bCreate && (Module.Values.IsEmpty() || (Module.Values.Num() == 1 && Module.HasField(TEXT("$views")))))
			return Ensure(Module, TEXT("runs"));
		return Module;
	}

	bool Eligible(FESGContext& C, const FRow& Row, const FString& Field, bool& bAllowed)
	{
		bAllowed = true;
		if (!Row.HasField(Field)) return true;
		FRow Query;
		Query.SetField(TEXT("when"), Row.Values[Field]);
		if (!C.Run(TEXT("rule_evaluate"), Query)) return false;
		const FString Answer = Str(*C.Output, TEXT("answer"));
		bAllowed = Answer == TEXT("true");
		return Answer != TEXT("unknown") || C.Fail(TEXT("unknown"));
	}

	static bool Bind(FESGContext& C, FRow& S, const FRow& Updates, bool bOpening)
	{
		const auto* Roles = Obj(Updates, TEXT("roles"));
		if (!Roles) return !Updates.HasField(TEXT("roles")) || C.Fail(TEXT("invalid_binding"));
		if (Roles->Values.Num() > 64) return C.Fail(TEXT("binding_limit"));
		auto& Stored = Ensure(S, TEXT("roles"));
		for (const auto& Pair : Roles->Values)
		{
			if (!Id(Pair.Key) || !Id(Str(*Roles, Pair.Key))) return C.Fail(TEXT("invalid_binding"));
			if (!bOpening && (!Stored.HasField(Pair.Key) ||
				!Arr(S, TEXT("replaceable")).ContainsByPredicate([&](const FValue& V){ return V->AsString() == Pair.Key; })))
				return C.Fail(TEXT("binding_locked"));
			Stored.SetStringField(Pair.Key, Str(*Roles, Pair.Key));
		}
		return true;
	}

	static bool Roster(FESGContext& C, FRow& S, const FRow& A)
	{
		if (!A.HasField(TEXT("members"))) return true;
		if (!IdList(A, TEXT("members")) || Arr(A, TEXT("members")).Num() > 128) return C.Fail(TEXT("invalid_members"));
		auto Next = MakeShared<FRow>();
		for (const auto& Person : Arr(A, TEXT("members"))) Next->SetNumberField(Person->AsString(), 1);
		S.SetObjectField(TEXT("members"), Next);
		return true;
	}

	bool PinTerms(FESGContext& C, FRow& S, const FRow& A)
	{
		if (!OptionalFields(A, EJson::Boolean, {TEXT("personal")}) || !OptionalFields(A, EJson::Array, {TEXT("on_fail")}) ||
			!OptionalIntegers(A, {TEXT("day_ms"), TEXT("first_invalid_day")}, 1, MAX_int32) ||
			(A.HasField(TEXT("day_ms")) != A.HasField(TEXT("first_invalid_day"))) ||
			(A.HasField(TEXT("day_ms")) && (Bool(A, TEXT("personal")) || A.HasField(TEXT("deadline")))) ||
			Arr(A, TEXT("on_fail")).Num() > 64) return C.Fail(TEXT("invalid_admission"));
		for (const auto& Action : Arr(A, TEXT("on_fail")))
			if (!AsRow(Action) || !Id(Str(*AsRow(Action), TEXT("do")))) return C.Fail(TEXT("invalid_failure"));
		if (A.HasField(TEXT("day_ms")))
		{
			const auto Rollover = Int(A, TEXT("day_ms")) * Int(A, TEXT("first_invalid_day"));
			if (Rollover <= 1 || Rollover > 9007199254740991LL) return C.Fail(TEXT("invalid_calendar"));
			S.SetNumberField(TEXT("calendar_deadline"), Rollover - 1);
		}
		if (!Bind(C, S, A, true) || !Roster(C, S, A)) return false;
		if (!IdList(A, TEXT("replaceable")) || !OptionalFields(A, EJson::Boolean,
			{TEXT("share"), TEXT("can_give_up"), TEXT("allow_roster_change")}) ||
			!OptionalIntegers(A, {TEXT("rest"), TEXT("failure_rest"), TEXT("most_runs"), TEXT("period")}, 0, MAX_int32) ||
			!OptionalIds(A, {TEXT("exclusion"), TEXT("source"), TEXT("repeats"), TEXT("ends")}) ||
			!Positive(A, TEXT("version"), 1)) return C.Fail(TEXT("invalid_admission"));
		auto& Roles = Ensure(S, TEXT("roles"));
		for (const auto& V : Arr(A, TEXT("replaceable")))
			if (!Roles.HasField(V->AsString())) return C.Fail(TEXT("unknown_role"));
		for (const auto& V : Arr(A, TEXT("steps")))
		{
			const auto& D = *AsRow(V);
			for (const TCHAR* Field : {TEXT("actor_role"), TEXT("subject_role"), TEXT("show_role")})
				if (D.HasField(Field) && !Roles.HasField(Str(D, Field))) return C.Fail(TEXT("unknown_role"));
			if (!OptionalIds(D, {TEXT("poi"), TEXT("fallback_poi")}) ||
				!OptionalFields(D, EJson::Boolean, {TEXT("quiet")}) ||
				!OptionalIntegers(D, {TEXT("priority")}, MIN_int32, MAX_int32)) return C.Fail(TEXT("invalid_step"));
			if (D.HasField(TEXT("measure")))
			{
				const auto* Spec = Obj(D, TEXT("measure"));
				if (!Spec || D.HasField(TEXT("event")) || !OptionalIds(*Spec, {TEXT("ask"), TEXT("field")}) ||
					(D.HasField(TEXT("duration")) && Str(D, TEXT("when_over")) == TEXT("done"))) return C.Fail(TEXT("invalid_meter"));
				const FString Name = Str(*Spec, TEXT("ask"), TEXT("rule_read"));
				if (Name != TEXT("rule_read") && Name != TEXT("rule_scalar") && Name != TEXT("item_count") && Name != TEXT("attribute_amount")) return C.Fail(TEXT("invalid_meter"));
			}
			if (D.HasField(TEXT("hand_in")))
			{
				const auto& Commands = Arr(D, TEXT("hand_in"));
				if (!D.HasField(TEXT("measure")) || Commands.IsEmpty() || Commands.Num() > 64) return C.Fail(TEXT("invalid_exchange"));
				for (const auto& Command : Commands)
					if (!AsRow(Command) || !Id(Str(*AsRow(Command), TEXT("do")))) return C.Fail(TEXT("invalid_exchange"));
			}
			if (D.HasField(TEXT("recovery")))
			{
				const auto* Recovery = Obj(D, TEXT("recovery"));
				if (!Recovery || !Recovery->HasField(TEXT("when")) || Arr(*Recovery, TEXT("actions")).IsEmpty() ||
					!OptionalIds(*Recovery, {TEXT("alternate")})) return C.Fail(TEXT("invalid_recovery"));
			}
		}
		S.SetNumberField(TEXT("version"), Int(A, TEXT("version"), 1));
		S.SetNumberField(TEXT("admitted"), C.Now);
		S.SetStringField(TEXT("scope"), C.Scope);
		S.SetStringField(TEXT("issuer"), C.Issuer);
		S.SetStringField(TEXT("cause"), C.Request);
		for (const TCHAR* Key : {TEXT("source"), TEXT("exclusion"), TEXT("allow_roster_change"), TEXT("share"),
			TEXT("replaceable"), TEXT("rest"), TEXT("failure_rest"), TEXT("most_runs"), TEXT("period"), TEXT("personal"), TEXT("on_fail")})
			if (A.HasField(Key)) S.SetField(Key, A.Values[Key]);
		return true;
	}

	bool AllowedViewer(const FRow& S, const FString& Player)
	{
		if (Str(S, TEXT("owner")) == Player) return true;
		const auto* Members = Obj(S, TEXT("members"));
		return Bool(S, TEXT("share")) && Members && Members->HasField(Player);
	}

	bool MatchesRoles(const FRow& S, const FRow& Step, const FRow& E)
	{
		if (!Step.HasField(TEXT("actor_role")) && !Step.HasField(TEXT("subject_role"))) return true;
		const auto* Roles = Obj(S, TEXT("roles"));
		// A replacement applies only to events strictly after its recorded sequence.
		const auto& History = Arr(S, TEXT("binding_history"));
		for (int32 I = History.Num() - 1; I >= 0; --I)
		{
			const auto& Change = *AsRow(History[I]);
			if (Int(E, TEXT("seq")) > Int(Change, TEXT("after"))) break;
			Roles = Obj(Change, TEXT("prior"));
		}
		if (!Roles) return false;
		for (const TCHAR* Field : {TEXT("actor"), TEXT("subject")})
		{
			const FString Role = Str(Step, FString(Field) + TEXT("_role"));
			if (!Role.IsEmpty() && (!Roles->HasField(Role) || Str(*Roles, Role) != Str(E, Field))) return false;
		}
		return true;
	}

	bool Change(FESGContext& C, FRow& S, const FRow& A)
	{
		if (Str(S, TEXT("status")) != TEXT("active") || Str(S, TEXT("owner")) != C.Issuer ||
			(!A.HasField(TEXT("roles")) && !A.HasField(TEXT("members")))) return C.Fail(TEXT("change_unavailable"));
		if (Int(A, TEXT("revision"), -1) != Int(S, TEXT("revision"))) return C.Fail(TEXT("stale_quest"));
		if (Int(S, TEXT("cursor")) != Int(C.State(TEXT("rules")), TEXT("seq")) || !C.Events.IsEmpty())
			return C.Fail(TEXT("advance_required"));
		if (A.HasField(TEXT("members")) && !Bool(S, TEXT("allow_roster_change"))) return C.Fail(TEXT("roster_locked"));
		if (A.HasField(TEXT("roles")))
		{
			auto History = Arr(S, TEXT("binding_history"));
			if (History.Num() >= 128) return C.Fail(TEXT("binding_limit"));
			auto Entry = MakeShared<FRow>();
			Entry->SetNumberField(TEXT("after"), Int(S, TEXT("cursor")));
			Entry->SetObjectField(TEXT("prior"), Clone(Ensure(S, TEXT("roles"))));
			History.Add(MakeShared<FJsonValueObject>(Entry));
			S.SetArrayField(TEXT("binding_history"), History);
			if (!Bind(C, S, A, false)) return false;
		}
		if (!Roster(C, S, A)) return false;
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Str(S, TEXT("run")));
		Payload.SetNumberField(TEXT("after"), Int(S, TEXT("cursor")));
		C.Emit(TEXT("quest_changed"), Payload);
		return true;
	}

	bool Recover(FESGContext& C, FRow& S, const FRow& A)
	{
		const FString Key = Str(A, TEXT("quest_step_id"));
		if (Str(S, TEXT("status")) != TEXT("active") || Str(S, TEXT("owner")) != C.Issuer)
			return C.Fail(TEXT("recovery_unavailable"));
		if (Int(S, TEXT("cursor")) != Int(C.State(TEXT("rules")), TEXT("seq"))) return C.Fail(TEXT("advance_required"));
		const auto* Progress = Obj(Ensure(S, TEXT("progress")), Key);
		if (!Progress || Str(*Progress, TEXT("status")) != TEXT("open") || Int(*Progress, TEXT("attempt")) != Int(A, TEXT("attempt")))
			return C.Fail(TEXT("stale_attempt"));
		const auto* Definition = Arr(S, TEXT("steps")).FindByPredicate([&](const FValue& V)
			{ return Str(*AsRow(V), TEXT("quest_step_id")) == Key; });
		const auto* Terms = Definition ? Obj(*AsRow(*Definition), TEXT("recovery")) : nullptr;
		auto& Receipts = Ensure(S, TEXT("recovered"));
		if (!Terms || Receipts.HasField(Key)) return C.Fail(TEXT("recovery_unavailable"));
		bool bEligible = false;
		if (!Eligible(C, *Terms, TEXT("when"), bEligible)) return false;
		if (!bEligible) return C.Fail(TEXT("recovery_unavailable"));
		Receipts.SetStringField(Key, C.Request);
		if (!Steps(C, *Terms, TEXT("actions"))) return false;
		FRow Payload;
		Payload.SetStringField(TEXT("run"), Str(S, TEXT("run")));
		Payload.SetStringField(TEXT("subject"), Key);
		C.Emit(TEXT("quest_recovered"), Payload);
		return true;
	}
}
