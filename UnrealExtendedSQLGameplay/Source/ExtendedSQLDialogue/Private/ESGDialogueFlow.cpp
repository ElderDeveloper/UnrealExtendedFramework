// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGValidation.h"

namespace ESG::Dialogue
{
	static bool Typed(const FString& Type, const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value) return false;
		if (Type == TEXT("bool")) return Value->Type == EJson::Boolean;
		if (Type == TEXT("id")) return Value->Type == EJson::String && Id(Value->AsString());
		return Type == TEXT("integer") && Value->Type == EJson::Number && FMath::Abs(Value->AsNumber()) <= 9007199254740991. &&
			static_cast<int64>(Value->AsNumber()) == Value->AsNumber();
	}

	static bool Signature(const FJsonObject& N, const FString& Field)
	{
		if (!N.HasField(Field)) return true;
		const auto* Ports = Obj(N, Field);
		if (!Ports || Ports->Values.Num() > 32) return false;
		for (const auto& P : Ports->Values)
		{
			const FString Type = Str(*Ports, P.Key);
			if (!Id(P.Key) || (Type != TEXT("integer") && Type != TEXT("id") && Type != TEXT("bool"))) return false;
		}
		return true;
	}

	static bool Matches(const FJsonObject* SignatureRow, const FJsonObject* Data, bool bAllowReference)
	{
		if ((SignatureRow ? SignatureRow->Values.Num() : 0) != (Data ? Data->Values.Num() : 0)) return false;
		if (SignatureRow)
			for (const auto& P : SignatureRow->Values)
			{
				const auto* Ref = Obj(*Data, P.Key);
				if (bAllowReference && Ref && Id(Str(*Ref, TEXT("local")))) continue;
				if (!Typed(Str(*SignatureRow, P.Key), Data->TryGetField(P.Key))) return false;
			}
		return true;
	}

	bool PrepareGraph(FJsonObject& Nodes)
	{
		for (const auto& Pair : Nodes.Values)
		{
			if (Pair.Value->Type != EJson::Object) return false;
			auto& N = *Pair.Value->AsObject();
			const FString Kind = Str(N, TEXT("type"));
			if (!Signature(N, TEXT("inputs")) || !Signature(N, TEXT("returns")) || !IdList(N, TEXT("variants")) ||
				!OptionalFields(N, EJson::Object, {TEXT("args"), TEXT("values"), TEXT("words"), TEXT("by_role")}) ||
				!OptionalIds(N, {TEXT("speaker"), TEXT("save_as"), TEXT("text"), TEXT("memory")}) ||
				!OptionalIntegers(N, {TEXT("cap")}, 1, MAX_int32) || !OptionalIntegers(N, {TEXT("cooldown")}, 0, MAX_int32) ||
				!OptionalIntegers(N, {TEXT("bonus"), TEXT("threshold")}, MIN_int32, MAX_int32)) return false;
			if (Kind == TEXT("call"))
			{
				const auto* Entry = Obj(Nodes, Str(N, TEXT("entry")));
				if (!Entry || !Matches(Obj(*Entry, TEXT("inputs")), Obj(N, TEXT("args")), true)) return false;
			}
			if (Kind == TEXT("step") && N.HasField(TEXT("service")) &&
				(!Id(Str(N, TEXT("service"))) || !Id(Str(N, TEXT("operation"))) || N.HasField(TEXT("actions")) ||
				!OptionalFields(N, EJson::Boolean, {TEXT("external")}))) return false;
			for (const FString& Field : {FString(TEXT("tests")), FString(TEXT("interrupts"))})
			{
				if (!N.HasField(Field)) continue;
				const bool bTests = Field == TEXT("tests");
				if ((bTests && (Kind != TEXT("check") || N.HasField(TEXT("yes")) || N.HasField(TEXT("guard")))) ||
					(!bTests && (Kind != TEXT("line") || N.HasField(TEXT("interrupt"))))) return false;
				auto Routes = Arr(N, Field);
				if (Routes.IsEmpty() || Routes.Num() > 32) return false;
				TSet<int64> Priorities;
				for (const auto& V : Routes)
				{
					if (V->Type != EJson::Object) return false;
					const auto& R = *V->AsObject();
					const int64 Priority = Int(R, TEXT("priority"), MIN_int64);
					if (Priority < MIN_int32 || Priority > MAX_int32 || Priorities.Contains(Priority) ||
						!Id(Str(R, TEXT("to"))) || !Obj(R, TEXT("when"))) return false;
					Priorities.Add(Priority);
				}
				Routes.Sort([](const TSharedPtr<FJsonValue>& L, const TSharedPtr<FJsonValue>& R)
				{
					return Int(*L->AsObject(), TEXT("priority")) < Int(*R->AsObject(), TEXT("priority"));
				});
				N.SetArrayField(Field, Routes);
			}
		}
		return true;
	}

	static bool ValidLocals(const FJsonObject& State)
	{
		const auto* Locals = Obj(State, TEXT("locals"));
		if (!Locals) return false;
		for (const auto& P : Locals->Values)
			if (!Id(P.Key) || (!Typed(TEXT("id"), P.Value) && !Typed(TEXT("integer"), P.Value) &&
				!Typed(TEXT("bool"), P.Value))) return false;
		return true;
	}

	bool CompatibleFrames(const FJsonObject& S, const FJsonObject& Nodes)
	{
		const auto* At = Obj(Nodes, Str(S, TEXT("node")));
		if (!At || (S.HasField(TEXT("locals")) && !ValidLocals(S)) ||
			!OptionalFields(S, EJson::Array, {TEXT("frames")})) return false;
		const FString Saved = Str(S, TEXT("phase"));
		const FString Phase = Saved == TEXT("suspended") ? Str(S, TEXT("held")) : Saved;
		if (Phase == TEXT("waiting") || Phase == TEXT("confirming"))
		{
			if (Str(*At, TEXT("type")) != TEXT("line")) return false;
			if (Phase == TEXT("confirming"))
			{
				const auto* Choice = Obj(Nodes, Str(S, TEXT("proposal")));
				if (!Choice || !Obj(*Choice, TEXT("price"))) return false;
			}
		}
		else if ((Phase != TEXT("service") && Phase != TEXT("reconciling") && Phase != TEXT("settled")) ||
			Str(*At, TEXT("type")) != TEXT("step") || !At->HasField(TEXT("service")) ||
			Str(*At, TEXT("operation")) != Str(S, TEXT("operation"))) return false;
		const auto& Frames = Arr(S, TEXT("frames"));
		if (Frames.Num() > 8) return false;
		for (const auto& V : Frames)
		{
			// The initial save format stored only a continuation ID.
			if (V->Type == EJson::String)
			{
				if (!Obj(Nodes, V->AsString())) return false;
				continue;
			}
			if (V->Type != EJson::Object) return false;
			const auto& Frame = *V->AsObject();
			const auto Next = Str(Frame, TEXT("next"));
			if (!Obj(Nodes, Next) || !ValidLocals(Frame) || !Signature(Frame, TEXT("returns"))) return false;
			if (!Frame.HasField(TEXT("call"))) continue;
			const auto* Call = Obj(Nodes, Str(Frame, TEXT("call")));
			if (!Call || Str(*Call, TEXT("type")) != TEXT("call") || Str(*Call, TEXT("next")) != Next) return false;
			const auto* Types = Obj(*Call, TEXT("returns"));
			const auto* Stored = Obj(Frame, TEXT("returns"));
			if ((Types != nullptr) != (Stored != nullptr)) return false;
			if (Types)
			{
				if (Types->Values.Num() != Stored->Values.Num()) return false;
				for (const auto& P : Types->Values)
					if (Str(*Types, P.Key) != Str(*Stored, P.Key)) return false;
			}
		}
		return true;
	}

	bool BindLocals(FESGContext& C, const FJsonObject& S, FJsonObject& Plan)
	{
		const auto* Locals = Obj(S, TEXT("locals"));
		for (auto& Pair : Plan.Values)
		{
			if (Pair.Value->Type != EJson::Object) continue;
			const auto& Source = *Pair.Value->AsObject();
			if (!Source.HasField(TEXT("local"))) continue;
			const auto Value = Locals ? Locals->TryGetField(Str(Source, TEXT("local"))) : nullptr;
			if (!Value || Source.Values.Num() != 1 || Pair.Key == TEXT("do")) return C.Fail(TEXT("missing_local"));
			Pair.Value = Value;
		}
		return true;
	}

	bool BindArguments(FESGContext& C, FJsonObject& S, const FJsonObject& Entry, const FJsonObject& Args)
	{
		if (!Matches(Obj(Entry, TEXT("inputs")), Obj(Args, TEXT("args")), false)) return C.Fail(TEXT("invalid_arguments"));
		if (const auto* Data = Obj(Args, TEXT("args"))) S.SetObjectField(TEXT("locals"), Clone(*Data));
		else S.SetObjectField(TEXT("locals"), MakeShared<FJsonObject>());
		return true;
	}

	bool Enter(FESGContext& C, FJsonObject& S, const FJsonObject& Call)
	{
		auto Frames = Arr(S, TEXT("frames"));
		if (Frames.Num() >= 8) return C.Fail(TEXT("dialogue_depth"));
		auto Frame = MakeShared<FJsonObject>();
		Frame->SetStringField(TEXT("call"), Str(S, TEXT("node")));
		Frame->SetStringField(TEXT("next"), Str(Call, TEXT("next")));
		Frame->SetObjectField(TEXT("locals"), Clone(Ensure(S, TEXT("locals"))));
		if (const auto* Types = Obj(Call, TEXT("returns"))) Frame->SetObjectField(TEXT("returns"), Clone(*Types));
		auto Bound = Clone(Call);
		if (!BindLocals(C, S, Ensure(*Bound, TEXT("args")))) return false;
		const auto* Entry = Obj(Ensure(S, TEXT("nodes")), Str(Call, TEXT("entry")));
		if (!Entry || !BindArguments(C, S, *Entry, *Bound)) return C.Fail(TEXT("invalid_arguments"));
		Frames.Add(MakeShared<FJsonValueObject>(Frame));
		S.SetArrayField(TEXT("frames"), Frames);
		return true;
	}

	bool Return(FESGContext& C, FJsonObject& S, const FJsonObject& End, FString& Next)
	{
		auto Frames = Arr(S, TEXT("frames"));
		const auto Last = Frames.Pop();
		if (Last->Type == EJson::String) Next = Last->AsString(); // v1 continuation
		else
		{
			if (Last->Type != EJson::Object) return C.Fail(TEXT("invalid_frame"));
			const auto Frame = Last->AsObject();
			Next = Str(*Frame, TEXT("next"));
			auto Returned = Obj(End, TEXT("values")) ? Clone(*Obj(End, TEXT("values"))) : MakeShared<FJsonObject>();
			if (!BindLocals(C, S, *Returned) || !Matches(Obj(*Frame, TEXT("returns")), &Returned.Get(), false))
				return C.Fail(TEXT("invalid_return"));
			auto& Locals = Ensure(*Frame, TEXT("locals"));
			for (const auto& Pair : Returned->Values) Locals.SetField(Pair.Key, Pair.Value);
			S.SetObjectField(TEXT("locals"), Clone(Locals));
		}
		S.SetArrayField(TEXT("frames"), Frames);
		return true;
	}

	bool Route(FESGContext& C, const FJsonObject& S, const FJsonObject& N, const FString& Field, FString& To)
	{
		const auto* Locals = Obj(S, TEXT("locals"));
		for (const auto& V : Arr(N, Field))
		{
			const auto& Row = *V->AsObject();
			const auto& Condition = *Obj(Row, TEXT("when"));
			bool bMatch = false;
			if (Condition.HasField(TEXT("local")))
			{
				const auto Value = Locals ? Locals->TryGetField(Str(Condition, TEXT("local"))) : nullptr;
				const auto Expected = Condition.TryGetField(TEXT("is"));
				if (!Value || !Expected || Expected->Type != Value->Type) return C.Fail(TEXT("invalid_test"));
				bMatch = FJsonValue::CompareEqual(*Value, *Expected);
			}
			else
			{
				TGuardValue<FString> Leader(C.Issuer, Str(S, TEXT("leader")));
				if (!C.Run(TEXT("rule_evaluate"), Row)) return false;
				const FString Answer = Str(*C.Output, TEXT("answer"));
				if (Answer == TEXT("unknown")) return C.Fail(TEXT("unknown"));
				bMatch = Answer == TEXT("true");
			}
			if (bMatch) { To = Str(Row, TEXT("to")); break; }
		}
		return true;
	}
}
