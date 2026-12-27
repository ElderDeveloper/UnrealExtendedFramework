// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGExtensions.h"
#include "ESGPlan.h"

namespace ESG::Extensions
{
	bool NativeQuestion(const FString& Name)
	{
		static const TSet<FString> Allowed = { TEXT("rule_scalar"), TEXT("rule_read"), TEXT("rule_count"), TEXT("rule_total"), TEXT("rule_group"), TEXT("rule_now"), TEXT("rule_world"), TEXT("rule_setting_read"), TEXT("rule_trait_read"), TEXT("rule_line"),
			TEXT("item_count"), TEXT("item_compare"), TEXT("item_quote"), TEXT("item_attempt_status"), TEXT("item_attachment_info"), TEXT("item_export_check"),
			TEXT("item_watch"), TEXT("item_pin_read"), TEXT("item_job_quote"), TEXT("item_job_status"), TEXT("attribute_amount"), TEXT("effect_labels"), TEXT("quest_view"),
			TEXT("progression_rank"), TEXT("progression_season"), TEXT("progression_knowledge"), TEXT("progression_preview_grant"), TEXT("dialogue_view"), TEXT("dialogue_replay"), TEXT("dialogue_times"), TEXT("dialogue_visited"),
			TEXT("dynamic_scope_info"), TEXT("dynamic_status"), TEXT("dynamic_growth"), TEXT("dynamic_build_info"), TEXT("item_weight"), TEXT("item_tagged"), TEXT("item_gives"), TEXT("item_room"),
			TEXT("effect_check"), TEXT("effect_hinders"), TEXT("effect_preview"), TEXT("effect_try"), TEXT("effect_levels"),
			TEXT("effect_stacks"), TEXT("effect_left"), TEXT("effect_find"), TEXT("effect_ready"), TEXT("effect_cues"), TEXT("effect_alarm"), TEXT("effect_unresolved"), TEXT("effect_child"), TEXT("effect_calculation"), TEXT("loot_times"), TEXT("loot_view"), TEXT("loot_receipt"), TEXT("loot_pending"),
			TEXT("attribute_reach"), TEXT("attribute_relation"), TEXT("attribute_reach_why"), TEXT("quest_journal"), TEXT("quest_status"), TEXT("quest_step_count"),
			TEXT("quest_wait"), TEXT("quest_rewards"), TEXT("quest_tracker"), TEXT("scenario_lot_status"), TEXT("scenario_summary"), TEXT("scenario_read"), TEXT("scenario_active"), TEXT("scenario_can_extract"), TEXT("scenario_claim_status"), TEXT("scenario_round_status"),
			TEXT("director_view"), TEXT("director_load"), TEXT("director_read"), TEXT("director_query"), TEXT("director_capacity"), TEXT("director_ready"),
			TEXT("simulation_work_state"), TEXT("simulation_next_duty"), TEXT("simulation_capacity"), TEXT("simulation_read"), TEXT("interaction_read"),
			TEXT("interaction_outcome"), TEXT("interaction_offers"), TEXT("director_plan") };
		const FString Op = Name == TEXT("rule_fact") ? FString(TEXT("rule_read")) : Name;
		return Allowed.Contains(Op) && !OwnerOf(Op).IsEmpty();
	}

	static const FJsonObject* Find(const FESGContext& C, const FString& Name, int64 Version)
	{
		const auto* Rules = Obj(*C.Root, TEXT("rules"));
		const auto* Definitions = Rules ? Obj(*Rules, TEXT("extensions")) : nullptr;
		const auto* Versions = Definitions ? Obj(*Definitions, Name) : nullptr;
		return Versions && Version > 0 ? Obj(*Versions, LexToString(Version)) : nullptr;
	}

	static bool Reserved(const FString& Name)
	{
		return Name == TEXT("ask") || Name == TEXT("do") || Name == TEXT("version") || Name == TEXT("when") ||
			Name == TEXT("at_least") || Name == TEXT("at_most") || Name == TEXT("is") || Name == TEXT("field");
	}

	static bool ValidCall(const FESGContext& C, const FJsonObject& Value, bool bQuestion)
	{
		const FString Name = Str(Value, bQuestion ? TEXT("ask") : TEXT("do"));
		if (Name == TEXT("rule_define") || Name == TEXT("rule_plan")) return false;
		if (!OwnerOf(Name).IsEmpty()) return !bQuestion || NativeQuestion(Name);
		if (!Value.HasTypedField<EJson::Number>(TEXT("version"))) return false;
		const auto* D = Find(C, Name, Int(Value, TEXT("version")));
		return D && D->HasField(bQuestion ? TEXT("condition") : TEXT("actions"));
	}

	// A dependency must already exist. Immutable version references cannot form a cycle.
	static bool Check(const FESGContext& C, const FJsonObject& Params, const TSharedPtr<FJsonValue>& V, int32 Depth, int32& Budget, bool bLiteral = false)
	{
		if (!V || Depth > 32 || --Budget < 0) return false;
		if (V->Type == EJson::String)
		{
			const FString Text = V->AsString();
			return !Text.StartsWith(TEXT("$")) || Text.StartsWith(TEXT("$$")) || Params.HasField(Text.Mid(1));
		}
		if (V->Type == EJson::Array)
		{
			for (const auto& Child : V->AsArray()) if (!Check(C, Params, Child, Depth + 1, Budget, bLiteral)) return false;
		}
		else if (V->Type == EJson::Object)
		{
			const auto& O = *V->AsObject();
			if (!bLiteral && ((O.HasField(TEXT("do")) && !ValidCall(C, O, false)) ||
				(O.HasField(TEXT("ask")) && !ValidCall(C, O, true)))) return false;
			const auto Op=Str(O,TEXT("do"));
			for (const auto& Pair : O.Values)
			{
				// Event field names are data. Their values still need valid bindings.
				const bool Literal=bLiteral || (Op==TEXT("rule_note") && Pair.Key==TEXT("payload")) ||
					(Op==TEXT("rule_register_event") && Pair.Key==TEXT("fields"));
				if (!Check(C, Params, Pair.Value, Depth + 1, Budget,Literal)) return false;
			}
		}
		return true;
	}

	static bool Define(FESGContext& C, const FJsonObject& A)
	{
		const FString Name = Str(A, TEXT("name"));
		const int64 Version = Int(A, TEXT("version"));
		const auto* Params = Obj(A, TEXT("params"));
		const bool bQuestion = A.HasField(TEXT("condition"));
		if (!Id(Name) || !Name.StartsWith(TEXT("custom_"), ESearchCase::CaseSensitive) || Name.Len() <= 7 || !OwnerOf(Name).IsEmpty() ||
			Version < 1 || Version > MAX_int32 || !Params || Params->Values.Num() > 32 || bQuestion == A.HasField(TEXT("actions")))
			return C.Fail(TEXT("invalid_extension"));
		if (Find(C, Name, Version)) return C.Fail(TEXT("duplicate_extension"));
		for (const auto& Pair : Params->Values)
		{
			const FString Type = Str(*Params, Pair.Key);
			if (!Id(Pair.Key) || Reserved(Pair.Key) || (Type != TEXT("int") && Type != TEXT("number") && Type != TEXT("id") &&
				Type != TEXT("bool") && Type != TEXT("text"))) return C.Fail(TEXT("invalid_parameter"));
		}
		if (bQuestion)
		{
			const auto* Condition = Obj(A, TEXT("condition"));
			if (!Condition || Condition->HasField(TEXT("do")) || !(Condition->HasField(TEXT("ask")) ||
				Condition->HasField(TEXT("all")) || Condition->HasField(TEXT("any")) || Condition->HasField(TEXT("not"))))
				return C.Fail(TEXT("invalid_question"));
		}
		else
		{
			const auto& List = Arr(A, TEXT("actions"));
			if (List.IsEmpty() || List.Num() > 64) return C.Fail(TEXT("invalid_actions"));
			for (const auto& V : List)
				if (V->Type != EJson::Object || (!V->AsObject()->HasField(TEXT("do")) && !V->AsObject()->HasField(TEXT("when"))))
					return C.Fail(TEXT("invalid_actions"));
		}
		int32 Budget = 1024;
		const FString Key = bQuestion ? TEXT("condition") : TEXT("actions");
		if (!Check(C, *Params, A.TryGetField(Key), 0, Budget)) return C.Fail(TEXT("invalid_dependency"));
		auto& Catalog = Ensure(C.State(TEXT("rules")), TEXT("extensions"));
		auto& Versions = Ensure(Catalog, Name);
		auto& Saved = Ensure(Versions, LexToString(Version));
		Saved.SetObjectField(TEXT("params"), Clone(*Params));
		Saved.SetField(Key, FJsonValue::Duplicate(A.TryGetField(Key)));
		return true;
	}

	static bool Matches(const FJsonObject& Args, const FString& Key, const FString& Type)
	{
		if (Type == TEXT("int")) return Int(Args, Key, MIN_int64) != MIN_int64;
		if (Type == TEXT("number")) return Args.HasTypedField<EJson::Number>(Key) && FMath::IsFinite(Args.GetNumberField(Key));
		if (Type == TEXT("bool")) return Args.HasTypedField<EJson::Boolean>(Key);
		if (Type == TEXT("id")) return Id(Str(Args, Key));
		return Type == TEXT("text") && Args.HasTypedField<EJson::String>(Key) && Str(Args, Key).Len() <= 1024;
	}

	static void Bind(TSharedPtr<FJsonValue>& V, const FJsonObject& Args)
	{
		if (V->Type == EJson::String && V->AsString().StartsWith(TEXT("$")))
		{
			const FString Key = V->AsString().Mid(1);
			if (Key.StartsWith(TEXT("$"))) V = MakeShared<FJsonValueString>(Key);
			else V = Args.TryGetField(Key);
		}
		else if (V->Type == EJson::Object)
			for (auto& Pair : V->AsObject()->Values) Bind(Pair.Value, Args);
		else if (V->Type == EJson::Array)
		{
			auto Values = V->AsArray();
			for (auto& Element : Values) Bind(Element, Args);
			V = MakeShared<FJsonValueArray>(MoveTemp(Values));
		}
	}

	static TSharedPtr<FJsonObject> Resolve(FESGContext& C, const FJsonObject& A, const FString& Name, bool bQuestion)
	{
		const auto* D = Find(C, Name, Int(A, TEXT("version")));
		if (!D)
		{
			C.Fail(bQuestion ? FString(TEXT("unknown_question")) : TEXT("missing_handler_") + Name);
			return {};
		}
		const auto* Params = Obj(*D, TEXT("params"));
		const FString Body = bQuestion ? TEXT("condition") : TEXT("actions");
		if (!Params || !D->HasField(Body))
		{
			C.Fail(TEXT("extension_kind"));
			return {};
		}
		for (const auto& Pair : Params->Values)
		{
			if (!Matches(A, Pair.Key, Str(*Params, Pair.Key)))
			{
				C.Fail(TEXT("invalid_argument_") + Pair.Key);
				return {};
			}
		}
		for (const auto& Pair : A.Values)
		{
			if (!Params->HasField(Pair.Key) && !Reserved(Pair.Key))
			{
				C.Fail(TEXT("unexpected_argument_") + Pair.Key);
				return {};
			}
		}
		auto Bound = Clone(*D);
		Bind(Bound->Values[Body], A);
		return Bound;
	}

	bool Action(FESGContext& C, const FJsonObject& A)
	{
		auto D = Resolve(C, A, C.Operation, false);
		return D && Actions(C, Arr(*D, TEXT("actions")));
	}

	TSharedPtr<FJsonValue> Question(FESGContext& C, const FJsonObject& A)
	{
		auto D = Resolve(C, A, Str(A, TEXT("ask")), true);
		if (!D) return {};
		FJsonObject Q;
		Q.SetField(TEXT("when"), D->Values[TEXT("condition")]);
		// Reuse the caller's action and depth budgets for every nested question.
		TGuardValue<TSharedRef<FJsonObject>> Saved(C.Output, C.Output);
		if (!C.Run(TEXT("rule_evaluate"), Q)) return {};
		const FString Answer = Str(*C.Output, TEXT("answer"));
		if (Answer == TEXT("unknown")) return {};
		return MakeShared<FJsonValueBoolean>(Answer == TEXT("true"));
	}
}

bool ESG::HasDefinedAction(const FESGContext& Context, const FJsonObject& Call)
{
	const FString Name = Str(Call, TEXT("do"));
	if (!Name.StartsWith(TEXT("custom_"), ESearchCase::CaseSensitive)) return false;
	const auto* Definition = Extensions::Find(Context, Name, Int(Call, TEXT("version")));
	return Definition && Definition->HasTypedField<EJson::Array>(TEXT("actions")) &&
		!Arr(*Definition, TEXT("actions")).IsEmpty();
}

void RegisterESGExtensions()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_define"), &ESG::Extensions::Define);
}
