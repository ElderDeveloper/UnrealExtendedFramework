// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDynamicTypes.h"
#include "ESGValidation.h"

namespace ESG::Dynamic
{
	static bool Shape(const FRow& Port)
	{
		const FString Type = Str(Port, TEXT("type"));
		return (Type == TEXT("integer") || Type == TEXT("number") || Type == TEXT("id") || Type == TEXT("bool") ||
			Type == TEXT("object") || Type == TEXT("array")) &&
			OptionalIds(Port, {TEXT("unit")}) && OptionalFields(Port, EJson::Number, {TEXT("min"), TEXT("max")}) &&
			OptionalFields(Port, EJson::Boolean, {TEXT("optional")}) &&
			Num(Port, TEXT("min"), -1.e30) <= Num(Port, TEXT("max"), 1.e30);
	}

	static FString Signature(const FRow& Port)
	{
		return Str(Port, TEXT("type")) + TEXT("|") + Str(Port, TEXT("unit"));
	}

	static bool Fits(const FRow& Port, const FValue& V)
	{
		if (!V) return false;
		const FString Type = Str(Port, TEXT("type"));
		if (Type == TEXT("id")) return V->Type == EJson::String && Id(V->AsString());
		if (Type == TEXT("bool")) return V->Type == EJson::Boolean;
		if (Type == TEXT("object")) return V->Type == EJson::Object;
		if (Type == TEXT("array")) return V->Type == EJson::Array;
		if (V->Type != EJson::Number) return false;
		const double N = V->AsNumber();
		return FMath::IsFinite(N) && N >= Num(Port, TEXT("min"), -1.e30) && N <= Num(Port, TEXT("max"), 1.e30) &&
			(Type == TEXT("number") || (Type == TEXT("integer") && FMath::Abs(N) <= 9007199254740991. && static_cast<int64>(N) == N));
	}

	bool ValidHandler(const FRow& Node)
	{
		const auto* Params=Obj(Node,TEXT("params"));
		if (!Params || !Id(Str(*Params,TEXT("do")))) return false;
		const auto Handler=OwnerOf(Str(*Params,TEXT("do")));
		return !Handler.IsEmpty() && Handler!=TEXT("dynamic_actions") &&
			(!Node.HasField(TEXT("provider")) || Handler==Str(Node,TEXT("provider")));
	}

	static bool Expand(FESGContext& C, FRow& Node, const FRow* Templates, TSet<FString>& Stack, int32 Depth, int32& Budget)
	{
		if (Depth > 16 || --Budget < 0) return C.Fail(TEXT("template_budget"));
		if (Node.HasField(TEXT("$insertion")) || Node.HasField(TEXT("$original"))) return C.Fail(TEXT("invalid_graph"));
		const FString Name = Str(Node, TEXT("use"));
		if (Node.HasField(TEXT("use")))
		{
			const auto* Prototype = Templates ? Obj(*Templates, Name) : nullptr;
			if (!Id(Name) || !Prototype || !Id(Str(Node, TEXT("id"))) || !OptionalFields(Node, EJson::Object, {TEXT("with")}))
				return C.Fail(TEXT("missing_template"));
			if (Stack.Contains(Name)) return C.Fail(TEXT("recursive_template"));
			auto Copy = Clone(*Prototype);
			for (const auto& Property : Node.Values)
			{
				if (Property.Key == TEXT("with") || Property.Key == TEXT("use")) continue;
				if (Property.Key != TEXT("id") && Property.Key != TEXT("weight") && Property.Key != TEXT("when") && Property.Key != TEXT("edge"))
					return C.Fail(TEXT("invalid_override"));
				Copy->SetField(Property.Key, Property.Value);
			}
			if (const auto* Overrides = Obj(Node, TEXT("with")))
			{
				auto& Params = Ensure(*Copy, TEXT("params"));
				const auto* Inputs = Obj(*Copy, TEXT("inputs"));
				for (const auto& Pair : Overrides->Values)
				{
					const auto* Port = Inputs ? Obj(*Inputs, Pair.Key) : nullptr;
					if (!Port || Pair.Key == TEXT("do")) return C.Fail(TEXT("unknown_input"));
					if (Pair.Value->Type == EJson::Null && Bool(*Port, TEXT("optional"))) Params.RemoveField(Pair.Key);
					else if (const auto* Typed = AsRow(Pair.Value); Typed && Typed->HasField(TEXT("value")))
					{
						if (Str(*Typed, TEXT("unit")) != Str(*Port, TEXT("unit"))) return C.Fail(TEXT("unit_mismatch"));
						Params.SetField(Pair.Key, Typed->Values[TEXT("value")]);
					}
					else Params.SetField(Pair.Key, Pair.Value);
				}
			}
			Node.Values = MoveTemp(Copy->Values);
			Stack.Add(Name);
			const bool bValid = Expand(C, Node, Templates, Stack, Depth + 1, Budget);
			Stack.Remove(Name);
			return bValid;
		}
		// Publication has no equipped sources. Validate handler ownership in
		// every reachable modifier before a player can acquire its first stack.
		if (C.Operation==TEXT("dynamic_define") && Str(Node,TEXT("type"))==TEXT("action") && !ValidHandler(Node))
			return C.Fail(TEXT("invalid_graph"));
		for (const auto& V : Arr(Node, TEXT("children")))
		{
			if (V->Type == EJson::String && V->AsString() == TEXT("$wrapped")) continue;
			if (!AsRow(V)) return C.Fail(TEXT("invalid_graph"));
			if (!Expand(C, *V->AsObject(), Templates, Stack, Depth + 1, Budget)) return false;
		}
		return true;
	}

	bool ExpandTemplates(FESGContext& C, FRow& Definition)
	{
		if (!OptionalFields(Definition, EJson::Object, {TEXT("templates"), TEXT("modifiers")})) return C.Fail(TEXT("invalid_catalog"));
		const auto* Templates = Obj(Definition, TEXT("templates"));
		TSet<FString> Stack;
		int32 Budget = 2048;
		if (!Obj(Definition, TEXT("root"))) return C.Fail(TEXT("missing_entry"));
		if (!Expand(C, Ensure(Definition, TEXT("root")), Templates, Stack, 0, Budget)) return false;
		if (const auto* Mods = Obj(Definition, TEXT("modifiers")))
			for (const auto& Mod : Mods->Values)
			{
				if (!AsRow(Mod.Value)) return C.Fail(TEXT("invalid_modifier"));
				for (const auto& Op : Arr(*AsRow(Mod.Value), TEXT("ops")))
				{
					if (!AsRow(Op)) return C.Fail(TEXT("invalid_modifier"));
					if (Obj(*AsRow(Op), TEXT("node")) &&
						!Expand(C, Ensure(*Op->AsObject(), TEXT("node")), Templates, Stack, 0, Budget)) return false;
				}
			}
		return true;
	}

	using FPorts = TMap<FString, FString>;

	bool CallbackValue(const FRow& Binding, const FValue& Value)
	{
		if (const auto* Port = Obj(Binding,TEXT("output"))) return Shape(*Port) && Fits(*Port,Value);
		FRow Integer;
		Integer.SetStringField(TEXT("type"),TEXT("integer"));
		return Fits(Integer, Value);
	}

	static bool Visit(const FRow& N, FPorts& Available, bool bRepeating)
	{
		const FString Type = Str(N, TEXT("type"));
		if (!OptionalFields(N, EJson::Object, {TEXT("inputs"), TEXT("outputs")})) return false;
		if (Type != TEXT("action") && (N.HasField(TEXT("inputs")) || N.HasField(TEXT("outputs")))) return false;
		if (Type == TEXT("action"))
		{
			for (const auto& Pair : Obj(N,TEXT("params"))->Values)
			{
				if (Pair.Value->Type != EJson::String) continue;
				const auto Value = Pair.Value->AsString();
				if (Value.StartsWith(TEXT("$answer:"),ESearchCase::CaseSensitive) &&
					!Available.Contains(Value)) return false;
			}
		}
		if (const auto* Inputs = Obj(N, TEXT("inputs")))
		{
			const auto& Params = *Obj(N, TEXT("params"));
			for (const auto& Pair : Inputs->Values)
			{
				const auto* Port = AsRow(Pair.Value);
				if (!Id(Pair.Key) || !Port || !Shape(*Port)) return false;
				const auto V = Params.TryGetField(Pair.Key);
				if (!V && Bool(*Port, TEXT("optional"))) continue;
				if (V && V->Type==EJson::String && (V->AsString()==TEXT("$event_point") || V->AsString()==TEXT("$trigger")))
				{
					if (Str(*Port,TEXT("type"))!=TEXT("object")) return false;
					continue;
				}
				if (V && V->Type==EJson::String && V->AsString().StartsWith(TEXT("$answer:"),ESearchCase::CaseSensitive))
				{
					if (Available.FindRef(V->AsString()) != Signature(*Port)) return false;
					continue;
				}
				if (const auto* Read = AsRow(V); Read && Read->HasField(TEXT("read")))
				{
					const FString Key = Str(*Read, TEXT("read"));
					if (!Id(Key) || (Read->HasField(TEXT("unit")) && Str(*Read, TEXT("unit")) != Str(*Port, TEXT("unit")))) return false;
					if (const auto* Resolved = Available.Find(Key))
					{
						if (*Resolved != Signature(*Port)) return false;
					}
					else if (!Fits(*Port, Read->TryGetField(TEXT("default")))) return false;
				}
				else if (!Fits(*Port, V)) return false;
			}
		}
		if (const auto* Outputs = Obj(N, TEXT("outputs")))
			for (const auto& Pair : Outputs->Values)
			{
				const auto* Port = AsRow(Pair.Value);
				if (!Id(Pair.Key) || !Port || !Shape(*Port) || !Id(Str(*Port, TEXT("field"))) ||
					(bRepeating && Str(*Port, TEXT("reduce")) != TEXT("last"))) return false;
				Available.Add(Pair.Key, Signature(*Port));
			}
		const bool bChoice = Type == TEXT("weighted") || Type == TEXT("cycle") || Type == TEXT("branch") || Type == TEXT("periodic");
		bool bFirst = true;
		FPorts Shared;
		for (const auto& V : Arr(N, TEXT("children")))
		{
			const auto& Child = *AsRow(V);
			if (!bChoice)
			{
				if (!Visit(Child, Available, bRepeating || Type == TEXT("repeat"))) return false;
				continue;
			}
			FPorts Branch = Available;
			if (!Visit(Child, Branch, bRepeating)) return false;
			if (bFirst) Shared = MoveTemp(Branch);
			else
				for (auto It = Shared.CreateIterator(); It; ++It)
					if (Branch.FindRef(It.Key()) != It.Value()) It.RemoveCurrent();
			bFirst = false;
		}
		if (bChoice) Available = MoveTemp(Shared);
		return true;
	}

	bool CheckFlow(const FRow& Root, const FRow& Definition)
	{
		FPorts Available;
		if (const auto* Slots=Obj(Definition,TEXT("callbacks")))
			for (const auto& Pair : Slots->Values)
			{
				const auto* Binding=AsRow(Pair.Value);
				if (!Binding || !OptionalFields(*Binding,EJson::Object,{TEXT("output")})) return false;
				const auto* Port=Obj(*Binding,TEXT("output"));
				if (Port && (!Shape(*Port) || !Binding->HasField(TEXT("result")))) return false;
				if (Binding->HasField(TEXT("result")))
					Available.Add(TEXT("$answer:")+Str(*Binding,TEXT("result")),Port ? Signature(*Port) : FString(TEXT("integer|")));
			}
		return Visit(Root, Available, false);
	}

	bool BindInputs(const FRow& Node, FRow& Call, const FRow& Values, const FRow* Answers)
	{
		if (const auto* Inputs = Obj(Node, TEXT("inputs")))
			for (const auto& Pair : Inputs->Values)
			{
				const FString Token=Str(Call,Pair.Key);
				if (Token.StartsWith(TEXT("$answer:"),ESearchCase::CaseSensitive))
				{
					if (!Answers) return false;
					const auto Value=Answers->TryGetField(Token.Mid(8));
					if (!Fits(*AsRow(Pair.Value),Value)) return false;
					Call.SetField(Pair.Key,Value);
					continue;
				}
				const auto* Read = Obj(Call, Pair.Key);
				if (!Read || !Read->HasField(TEXT("read"))) continue;
				auto V = Values.TryGetField(Str(*Read, TEXT("read")));
				if (!V) V = Read->TryGetField(TEXT("default"));
				if (!Fits(*AsRow(Pair.Value), V)) return false;
				Call.SetField(Pair.Key, V);
			}
		return true;
	}

	bool CaptureOutputs(const FRow& Node, const FRow& Reply, FRow& Values)
	{
		if (const auto* Outputs = Obj(Node, TEXT("outputs")))
			for (const auto& Pair : Outputs->Values)
			{
				const auto& Port = *AsRow(Pair.Value);
				const auto V = Reply.TryGetField(Str(Port, TEXT("field")));
				if (!Fits(Port, V)) return false;
				Values.SetField(Pair.Key, V);
			}
		return true;
	}

	bool TestCondition(FESGContext& C, const FRow& Node, bool& bPass)
	{
		bPass = true;
		if (!Node.HasField(TEXT("when"))) return true;
		FRow Query;
		Query.SetField(TEXT("when"), Node.Values[TEXT("when")]);
		if (!C.Run(TEXT("rule_evaluate"), Query)) return false;
		const FString Answer = Str(*C.Output, TEXT("answer"));
		if (Answer == TEXT("unknown")) return C.Fail(TEXT("unknown"));
		bPass = Answer == TEXT("true");
		return true;
	}
}
