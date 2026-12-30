// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDynamicTypes.h"
#include "ESGDynamicBuild.h"
#include "ESGValidation.h"
#include <limits>

namespace ESG::Dynamic
{
	bool FProblems::Add(const FString& Code, const FString& Where, const FString& Detail)
	{
		if (Reason.IsEmpty()) Reason = Code;
		if (List.Num() >= 64) return false;
		auto Row = MakeShared<FRow>();
		Row->SetStringField(TEXT("code"), Code);
		Row->SetStringField(TEXT("path"), Where);
		if (!Modifier.IsEmpty()) Row->SetStringField(TEXT("modifier"), Modifier);
		if (!Operation.IsEmpty()) Row->SetStringField(TEXT("operation"), Operation);
		if (!Detail.IsEmpty()) Row->SetStringField(TEXT("detail"), Detail);
		List.Add(MakeShared<FJsonValueObject>(Row));
		return false;
	}

	bool FProblems::Known(const FRow& Row, const FString& Where, std::initializer_list<const TCHAR*> Names)
	{
		if (!bStrict) return true;
		for (const auto& Pair : Row.Values)
		{
			if (FString(*Pair.Key).StartsWith(TEXT("_"))) continue;
			bool bFound = false;
			for (const TCHAR* Name : Names) bFound |= FString(*Pair.Key).Equals(Name, ESearchCase::CaseSensitive);
			if (!bFound) return Add(TEXT("unknown_field_") + (Id(FString(*Pair.Key)) ? FString(*Pair.Key) : FString(TEXT("name"))), Where);
		}
		return true;
	}

	// A copy in which everything that is only known when the step runs is a name. The core lets names pass that are filled in
	// later, and looks at the shape of the rest.
	static FValue Ahead(const FValue& V, bool bList = false)
	{
		FString Name;
		const auto* Row = AsRow(V);
		if (Row ? RefOf(*Row, Name) != ERef::None : V && V->Type == EJson::String && TokenOf(V->AsString(), Name) != ERef::None)
		{
			FList One{MakeShared<FJsonValueString>(TEXT("$later"))};
			return bList ? FValue(MakeShared<FJsonValueArray>(One)) : One[0];
		}
		if (Row)
		{
			auto Copy = MakeShared<FRow>();
			for (const auto& Pair : Row->Values) Copy->SetField(Pair.Key, Ahead(Pair.Value, Pair.Key == TEXT("members")));
			return MakeShared<FJsonValueObject>(Copy);
		}
		if (!V || V->Type != EJson::Array) return V;
		FList Items;
		for (const auto& Item : V->AsArray()) Items.Add(Ahead(Item));
		return MakeShared<FJsonValueArray>(Items);
	}

	bool FProblems::Names(const FESGContext& C, const FList& Steps, const FString& Where)
	{
		FString At;
		const FString Problem = bStrict ? CheckSteps(C, Ahead(MakeShared<FJsonValueArray>(Steps))->AsArray(), At, Where, bComplete) : FString();
		return Problem.IsEmpty() || Add(Problem, At);
	}

	// Only what the command does at once. Steps that a job or a trigger keeps for later may start an action.
	static FString StartsAction(const FESGContext& C, const FList& Steps, int32 Depth)
	{
		static const TSet<FString> Outside = {TEXT("dynamic_start"), TEXT("dynamic_preview"), TEXT("dynamic_settle_pulse"), TEXT("dynamic_reject_pulse"), TEXT("dynamic_update_targets"), TEXT("dynamic_resume"),
			TEXT("dynamic_migrate_wait"), TEXT("dynamic_held"), TEXT("dynamic_release"), TEXT("dynamic_cancel"), TEXT("dynamic_end"), TEXT("dynamic_abandon"), TEXT("dynamic_dispatch"), TEXT("dynamic_emit"),
			TEXT("dynamic_advance"), TEXT("dynamic_reset"), TEXT("dynamic_rename"), TEXT("dynamic_draft"), TEXT("dynamic_quote"), TEXT("dynamic_scope_bind"), TEXT("dynamic_transfer_scope"), TEXT("dynamic_scope_unbind"),
			TEXT("dynamic_leave"), TEXT("dynamic_arrive")};
		for (const auto& V : Steps)
		{
			const auto* Step = Depth < 16 ? AsRow(V) : nullptr;
			if (!Step) continue;
			const FString Name = Str(*Step, TEXT("do"));
			if (Outside.Contains(Name)) return Name;
			for (const TCHAR* Inner : {TEXT("do"), TEXT("then"), TEXT("else")})
				if (const FString Found = StartsAction(C, Arr(*Step, Inner), Depth + 1); !Found.IsEmpty()) return Found;
			if (Name == TEXT("rule_each"))
				if (const FString Found = StartsAction(C, Arr(*Step, TEXT("steps")), Depth + 1); !Found.IsEmpty()) return Found;
			if (!Name.StartsWith(TEXT("custom_"), ESearchCase::CaseSensitive)) continue;
			const auto* Rules = Obj(*C.Root, TEXT("rules"));
			const auto* Commands = Rules ? Obj(*Rules, TEXT("extensions")) : nullptr;
			const auto* Versions = Commands ? Obj(*Commands, Name) : nullptr;
			const auto* Body = Versions ? Obj(*Versions, LexToString(Int(*Step, TEXT("version")))) : nullptr;
			if (const FString Found = Body ? StartsAction(C, Arr(*Body, TEXT("actions")), Depth + 1) : FString(); !Found.IsEmpty()) return Found;
		}
		return {};
	}
	bool FProblems::Command(const FESGContext& C, const FRow& Call, const FString& Where)
	{
		const FString Found = bStrict ? StartsAction(C, {MakeShared<FJsonValueObject>(MakeShared<FRow>(Call))}, 0) : FString();
		return Found.IsEmpty() || Add(TEXT("recursive_action"), Where, Found);
	}
	bool FProblems::Condition(const FESGContext& C, const FValue& When, const FString& Where)
	{
		FString At;
		const FString Problem = bStrict && When ? CheckCondition(C, Ahead(When), At, Where, true) : FString();
		return Problem.IsEmpty() || Add(Problem, At);
	}
	bool FProblems::Question(const FESGContext& C, const FValue& Asked, const FString& Where)
	{
		if (!bStrict || !AsRow(Asked)) return !bStrict || !Asked || Add(TEXT("invalid_condition"), Where);
		// The answer itself is wanted here. So nothing is missing when nothing is compared with it.
		auto Compared = MakeShared<FRow>(*AsRow(Asked));
		bool bCompared = false;
		for (const TCHAR* Bound : {TEXT("is"), TEXT("at_least"), TEXT("at_most")}) bCompared |= Compared->HasField(Bound);
		if (!bCompared) Compared->SetStringField(TEXT("is"), TEXT("$later"));
		return Condition(C, MakeShared<FJsonValueObject>(Compared), Where);
	}

	static bool IsNumeric(const FString& Type) { return Type == TEXT("integer") || Type == TEXT("number"); }

	bool ValidPort(const FRow& Port)
	{
		const FString Type = Str(Port, TEXT("type")), Reduce = Str(Port, TEXT("reduce"));
		return (IsNumeric(Type) || Type == TEXT("id") || Type == TEXT("bool") || Type == TEXT("object") || Type == TEXT("array")) &&
			OptionalIds(Port, {TEXT("unit"), TEXT("reduce"), TEXT("fit"), TEXT("zero")}) &&
			(!Port.HasField(TEXT("fit")) || (IsNumeric(Type) && (Str(Port, TEXT("fit")) == TEXT("nearest") || Str(Port, TEXT("fit")) == TEXT("floor") || Str(Port, TEXT("fit")) == TEXT("ceil") || Str(Port, TEXT("fit")) == TEXT("limits")))) &&
			(!Port.HasField(TEXT("zero")) || (IsNumeric(Type) && Str(Port, TEXT("zero")) == TEXT("skip"))) && OptionalFields(Port, EJson::Number, {TEXT("min"), TEXT("max")}) &&
			OptionalFields(Port, EJson::Boolean, {TEXT("optional"), TEXT("host")}) &&
			(Reduce.IsEmpty() || Reduce == TEXT("last") || (Reduce == TEXT("list") && Type != TEXT("array")) || (Reduce == TEXT("sum") && IsNumeric(Type))) &&
			Num(Port, TEXT("min"), -1.e30) <= Num(Port, TEXT("max"), 1.e30);
	}

	// A list collects values of the port, everything else has its own type.
	static FString ResultType(const FRow& Port)
	{
		return Str(Port, TEXT("reduce")) == TEXT("list") ? FString(TEXT("array")) : Str(Port, TEXT("type"));
	}
	FString PortText(const FRow& Port) { return ResultType(Port) + TEXT("|") + Str(Port, TEXT("unit")); }

	bool FitsPort(const FRow& Port, const FValue& V)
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
			(Type == TEXT("number") || (FMath::Abs(N) <= double(Largest) && FMath::Frac(N) == 0));
	}

	// A command of a project is named with its version, because a later version is another command.
	FString HandlerKey(const FRow& Call)
	{
		const FString Name = Str(Call, TEXT("do"));
		return Name.StartsWith(TEXT("custom_"), ESearchCase::CaseSensitive) ? Name + TEXT("|") + LexToString(Int(Call, TEXT("version"))) : Name;
	}

	FString HandlerOwner(const FESGContext& C, const FString& Key)
	{
		FString Name, Version;
		if (!Key.Split(TEXT("|"), &Name, &Version)) return OwnerOf(Key);
		FRow Call;
		Call.SetStringField(TEXT("do"), Name);
		Call.SetNumberField(TEXT("version"), FCString::Atoi64(*Version));
		return HasDefinedAction(C, Call) ? TEXT("rules") : FString();
	}

	bool ValidHandler(const FESGContext& C, const FRow& Node)
	{
		const auto* Params = Obj(Node, TEXT("params"));
		if (!Params || !Id(Str(*Params, TEXT("do")))) return false;
		const FString Owner = HandlerOwner(C, HandlerKey(*Params));
		return !Owner.IsEmpty() && Owner != TEXT("dynamic_actions") && Str(*Params, TEXT("do")) != TEXT("rule_plan") &&
			(!Node.HasField(TEXT("provider")) || Owner == Str(Node, TEXT("provider")));
	}

	ERef RefOf(const FRow& Value, FString& Name)
	{
		static const TPair<const TCHAR*, ERef> Kinds[] = {{TEXT("stat"), ERef::Stat}, {TEXT("read"), ERef::Read}, {TEXT("input"), ERef::Input},
			{TEXT("sample"), ERef::Sample}, {TEXT("answer"), ERef::Answer}, {TEXT("context"), ERef::Context}};
		ERef Found = ERef::None;
		for (const auto& Kind : Kinds)
			if (Value.HasField(Kind.Key))
			{
				if (Found != ERef::None || !Id(Str(Value, Kind.Key))) return ERef::None;
				Found = Kind.Value;
				Name = Str(Value, Kind.Key);
			}
		if (Found == ERef::None) return Found;
		// An object with any other field is data of the command.
		for (const auto& Pair : Value.Values)
		{
			if (Pair.Key == TEXT("$edits")) continue;
			const bool bMath = Pair.Key == TEXT("times") || Pair.Key == TEXT("plus") || Pair.Key == TEXT("min") || Pair.Key == TEXT("max");
			if (bMath ? Pair.Value->Type != EJson::Number : Pair.Key != TEXT("round") && Pair.Key != TEXT("default") && Pair.Key != TEXT("unit") &&
				!(Pair.Value->Type == EJson::String && Pair.Value->AsString() == Name)) return ERef::None;
		}
		return Found;
	}

	ERef TokenOf(const FString& Text, FString& Name)
	{
		if (!Text.StartsWith(TEXT("$"), ESearchCase::CaseSensitive)) return ERef::None;
		FString Head, Tail;
		if (Text.Split(TEXT(":"), &Head, &Tail))
		{
			Name = Tail;
			if (!Id(Tail)) return ERef::None;
			return Head == TEXT("$answer") ? ERef::Answer : Head == TEXT("$input") ? ERef::Input : Head == TEXT("$sample") ? ERef::Sample :
				Head == TEXT("$read") ? ERef::Read : ERef::None;
		}
		Name = Text.Mid(1);
		for (const TCHAR* Known : {TEXT("issuer"), TEXT("target"), TEXT("target_generation"), TEXT("targets"), TEXT("activation"), TEXT("action"),
			TEXT("ordinal"), TEXT("unique"), TEXT("event_point"), TEXT("trigger"), TEXT("level"), TEXT("held_ms"), TEXT("beat")})
			if (Name.Equals(Known, ESearchCase::CaseSensitive)) return ERef::Context;
		return ERef::None;
	}

	// The type of a value that the runtime itself supplies.
	static FString ContextType(const FString& Name)
	{
		if (Name == TEXT("event_point") || Name == TEXT("trigger")) return TEXT("object");
		return Name == TEXT("issuer") || Name == TEXT("target") || Name == TEXT("activation") || Name == TEXT("action") || Name == TEXT("unique") ? TEXT("id") : TEXT("integer");
	}

	TSharedPtr<FRow> ReferenceOf(const FString& Token)
	{
		FString Name;
		const ERef Kind = TokenOf(Token, Name);
		if (Kind == ERef::None || (Kind == ERef::Context && ContextType(Name) != TEXT("integer"))) return nullptr;
		auto Ref = MakeShared<FRow>();
		Ref->SetStringField(Kind == ERef::Read ? TEXT("read") : Kind == ERef::Input ? TEXT("input") : Kind == ERef::Sample ? TEXT("sample") : Kind == ERef::Answer ? TEXT("answer") : TEXT("context"), Name);
		return Ref;
	}

	bool HasMath(const FRow& Ref)
	{
		return Ref.HasField(TEXT("times")) || Ref.HasField(TEXT("plus")) || Ref.HasField(TEXT("min")) || Ref.HasField(TEXT("max")) || Ref.HasField(TEXT("round")) || Ref.HasField(TEXT("$edits"));
	}

	bool ValidRound(const FRow& Row)
	{
		const FString Mode = Str(Row, TEXT("round"));
		return !Row.HasField(TEXT("round")) || Mode == TEXT("floor") || Mode == TEXT("ceil") || Mode == TEXT("nearest");
	}

	// Half goes away from zero, as in Attributes.
	double Rounded(double Value, const FString& Mode)
	{
		if (Mode == TEXT("floor")) return FMath::FloorToDouble(Value + 1.e-9);
		if (Mode == TEXT("ceil")) return FMath::CeilToDouble(Value - 1.e-9);
		if (Mode == TEXT("nearest")) return Value < 0 ? FMath::CeilToDouble(Value - .5 - 1.e-9) : FMath::FloorToDouble(Value + .5 + 1.e-9);
		return Value;
	}

	static bool Calculate(const FRow& Math, double& N)
	{
		if (!ValidRound(Math)) return false;
		N = Rounded(N * Num(Math, TEXT("times"), 1.) + Num(Math, TEXT("plus")), Str(Math, TEXT("round")));
		if (Math.HasField(TEXT("min"))) N = FMath::Max(N, Num(Math, TEXT("min")));
		if (Math.HasField(TEXT("max"))) N = FMath::Min(N, Num(Math, TEXT("max")));
		return FMath::IsFinite(N) && FMath::Abs(N) <= double(Largest);
	}
	bool ApplyRef(const FRow& Ref, const FValue& Raw, FValue& Out)
	{
		if (!Raw) return false;
		Out = Raw;
		if (!HasMath(Ref)) return true;
		if (Raw->Type != EJson::Number) return false;
		double N = Raw->AsNumber();
		if (!Calculate(Ref, N)) return false;
		for (const auto& V : Arr(Ref, TEXT("$edits"))) if (!AsRow(V) || !Calculate(*AsRow(V), N)) return false;
		Out = MakeShared<FJsonValueNumber>(N);
		return true;
	}

	double MostOf(const FRow& Ref)
	{
		constexpr double UnboundedValue = std::numeric_limits<double>::infinity();
		double Low = -UnboundedValue, High = UnboundedValue;
		auto Follow = [&](const FRow& Math)
		{
			const double Times = Num(Math, TEXT("times"), 1.), Plus = Num(Math, TEXT("plus"));
			const double A = Times ? Low * Times : 0, B = Times ? High * Times : 0;
			const FString Mode = Str(Math, TEXT("round"));
			Low = FMath::Clamp(Rounded(FMath::Min(A, B) + Plus, Mode), Num(Math, TEXT("min"), -UnboundedValue), Num(Math, TEXT("max"), UnboundedValue));
			High = FMath::Clamp(Rounded(FMath::Max(A, B) + Plus, Mode), Num(Math, TEXT("min"), -UnboundedValue), Num(Math, TEXT("max"), UnboundedValue));
		};
		Follow(Ref);
		for (const auto& V : Arr(Ref, TEXT("$edits"))) if (AsRow(V)) Follow(*AsRow(V));
		return High;
	}

	double UnitFactor(const FRow& Definition, const FString& From, const FString& To)
	{
		if (From == To) return 1;
		const auto* Units = Obj(Definition, TEXT("units"));
		const auto* Forward = Units ? Obj(*Units, From) : nullptr;
		if (Forward && Num(*Forward, To) > 0) return Num(*Forward, To);
		const auto* Back = Units ? Obj(*Units, To) : nullptr;
		return Back && Num(*Back, From) > 0 ? 1. / Num(*Back, From) : 0;
	}


	bool BindNames(FValue& V, FLookup Look, FString& Missing, int32 Depth)
	{
		if (!V || Depth > 48) return false;
		FString Name;
		auto Take = [&](const FValue& Found)
		{
			// The step may store what it receives. It must never share a row with the activation.
			V = Clone(Found);
			return true;
		};
		auto Absent = [&](const FString& Text)
		{
			// Deeper text can belong to the command, for example the parameters of a named rule.
			if (Depth > 0) return true;
			if (Missing.IsEmpty()) Missing = Text;
			return false;
		};
		if (V->Type == EJson::String)
		{
			const FString Text = V->AsString();
			const ERef Kind = TokenOf(Text, Name);
			if (Kind == ERef::None) return true;
			const auto Found = Look(Kind, Name);
			return Found ? Take(Found) : Absent(Text.Mid(1));
		}
		if (V->Type == EJson::Array)
		{
			FList Items = V->AsArray();
			for (auto& Item : Items) if (!BindNames(Item, Look, Missing, Depth + 1)) return false;
			V = MakeShared<FJsonValueArray>(MoveTemp(Items));
			return true;
		}
		if (V->Type != EJson::Object) return true;
		const TSharedPtr<FRow> Row = V->AsObject();
		const ERef Kind = RefOf(*Row, Name);
		if (Kind != ERef::None && Kind != ERef::Stat)
		{
			FValue Raw = Look(Kind, Name), Result;
			if (!Raw) Raw = Row->TryGetField(TEXT("default"));
			if (!Raw) return Absent(Name);
			if (!ApplyRef(*Row, Raw, Result)) { Missing = Name; return false; }
			return Take(Result);
		}
		for (auto& Pair : Row->Values) if (!BindNames(Pair.Value, Look, Missing, Depth + 1)) return false;
		return true;
	}

	bool BindRow(FRow& Row, FLookup Look, FString& Missing)
	{
		for (auto& Pair : Row.Values) if (!BindNames(Pair.Value, Look, Missing)) return false;
		return true;
	}

	const FRow* FindNativeStep(const FString& Name);
	static bool ExpandNode(FESGContext& C, FRow& Node, const FRow* Templates, FProblems& P, FRow& Uses, TArray<FString>& Stack, const FString& Where, int32 Depth, int32& Budget)
	{
		if (Depth > 16 || --Budget < 0) return P.Add(TEXT("template_budget"), Where);
		if (Node.HasField(TEXT("$insertion")) || Node.HasField(TEXT("$original")) || Node.HasField(TEXT("$gate"))) return P.Add(TEXT("invalid_graph"), Where, TEXT("reserved name"));
		if (Node.HasField(TEXT("use")))
		{
			const FString Name = Str(Node, TEXT("use"));
			const auto* Prototype = Templates ? Obj(*Templates, Name) : nullptr;
			if (!Prototype)
			{
				// A template of the scope serves every action. One of the definition itself comes first.
				const auto* Module = Obj(*C.Root, TEXT("dynamic_actions"));
				const auto* Library = Module ? Obj(*Module, TEXT("library")) : nullptr;
				const auto* Shared = Library ? Obj(*Library, TEXT("template|") + Name) : nullptr;
				Prototype = Shared ? Obj(*Shared, TEXT("body")) : nullptr;
				if (Prototype) Uses.SetNumberField(TEXT("template|") + Name, Int(*Shared, TEXT("revision")));
				else if ((Prototype = FindNativeStep(Name)) != nullptr) Uses.SetNumberField(TEXT("step|") + Name, Int(*Prototype, TEXT("version")));
			}
			if (!Id(Name) || !Prototype || !Id(Str(Node, TEXT("id"))) || !OptionalFields(Node, EJson::Object, {TEXT("with")}))
				return P.Add(TEXT("missing_template"), Where, Name);
			if (Stack.Contains(Name)) return P.Add(TEXT("recursive_template"), Where, FString::Join(Stack, TEXT(" > ")) + TEXT(" > ") + Name);
			auto Copy = Clone(*Prototype);
			for (const auto& Property : Node.Values)
			{
				if (Property.Key == TEXT("with") || Property.Key == TEXT("use")) continue;
				if (FString(*Property.Key) != TEXT("id") && FString(*Property.Key) != TEXT("weight") && FString(*Property.Key) != TEXT("when") && FString(*Property.Key) != TEXT("edge") && FString(*Property.Key) != TEXT("on") && !FString(*Property.Key).StartsWith(TEXT("_")))
					return P.Add(TEXT("invalid_override"), Where + TEXT(".") + Property.Key);
				Copy->SetField(Property.Key, Property.Value);
			}
			if (const auto* Overrides = Obj(Node, TEXT("with")))
			{
				auto& Params = Ensure(*Copy, TEXT("params"));
				const auto* Inputs = Obj(*Copy, TEXT("inputs"));
				for (const auto& Pair : Overrides->Values)
				{
					const auto* Port = Inputs ? Obj(*Inputs, FString(*Pair.Key)) : nullptr;
					if (!Port || Pair.Key == TEXT("do")) return P.Add(TEXT("unknown_input"), Where + TEXT(".with.") + Pair.Key);
					const auto* Typed = AsRow(Pair.Value);
					// {"value":3,"unit":"ore"} names its unit. An object port also takes an object with a field called value.
					const bool bTyped = Typed && Typed->HasField(TEXT("value")) &&
						(Str(*Port, TEXT("type")) != TEXT("object") || (Typed->HasField(TEXT("unit")) && Typed->Values.Num() == 2));
					if (Pair.Value->Type == EJson::Null && Bool(*Port, TEXT("optional"))) Params.RemoveField(Pair.Key);
					else if (bTyped)
					{
						if (Str(*Typed, TEXT("unit")) != Str(*Port, TEXT("unit"))) return P.Add(TEXT("unit_mismatch"), Where + TEXT(".with.") + Pair.Key);
						Params.SetField(Pair.Key, Typed->Values[TEXT("value")]);
					}
					else Params.SetField(Pair.Key, Pair.Value);
				}
			}
			Node.Values = MoveTemp(Clone(*Copy)->Values);
			Stack.Add(Name);
			const bool bValid = ExpandNode(C, Node, Templates, P, Uses, Stack, Where, Depth + 1, Budget);
			Stack.Pop();
			return bValid;
		}
		if (Node.HasField(TEXT("with")))
		{
			if (P.bStrict) return P.Add(TEXT("invalid_override"), Where + TEXT(".with"));
			// An older release stored such a step and never looked at the field.
			Node.RemoveField(TEXT("with"));
		}
		// Publication has no equipped sources. Validate handler ownership in
		// every reachable modifier before a player can acquire its first stack.
		if (P.bStrict && Str(Node, TEXT("type")) == TEXT("action") && !ValidHandler(C, Node))
			return P.Add(TEXT("invalid_graph"), Where, Obj(Node, TEXT("params")) ? Str(*Obj(Node, TEXT("params")), TEXT("do")) : FString(TEXT("params")));
		for (const auto& V : Arr(Node, TEXT("children")))
		{
			if (V->Type == EJson::String && V->AsString() == TEXT("$wrapped")) continue;
			if (!AsRow(V)) return P.Add(TEXT("invalid_graph"), Where, TEXT("children"));
			if (!ExpandNode(C, *V->AsObject(), Templates, P, Uses, Stack, Where + TEXT("|") + Str(*AsRow(V), TEXT("edge"), Str(*AsRow(V), TEXT("id"))), Depth + 1, Budget)) return false;
		}
		return true;
	}

	bool ExpandTemplates(FESGContext& C, FRow& Definition, FProblems& P, FRow& Uses)
	{
		if (!OptionalFields(Definition, EJson::Object, {TEXT("templates"), TEXT("modifiers")})) return P.Add(TEXT("invalid_catalog"), TEXT("definition"));
		const auto* Templates = Obj(Definition, TEXT("templates"));
		TArray<FString> Stack;
		int32 Budget = 2048;
		if (Obj(Definition, TEXT("root")) && !ExpandNode(C, Ensure(Definition, TEXT("root")), Templates, P, Uses, Stack, TEXT("root"), 0, Budget)) return false;
		if (const auto* Mods = Obj(Definition, TEXT("modifiers")))
			for (const auto& Mod : Mods->Values)
			{
				if (!AsRow(Mod.Value)) return P.Add(TEXT("invalid_modifier"), TEXT("modifiers.") + FString(*Mod.Key));
				const auto& Ops = Arr(*AsRow(Mod.Value), TEXT("ops"));
				for (int32 I = 0; I < Ops.Num(); ++I)
				{
					const FString Where = FString::Printf(TEXT("modifiers.%s.ops[%d]"), *Mod.Key, I);
					if (!AsRow(Ops[I])) return P.Add(TEXT("invalid_modifier"), Where);
					if (Obj(*AsRow(Ops[I]), TEXT("node")) &&
						!ExpandNode(C, Ensure(*Ops[I]->AsObject(), TEXT("node")), Templates, P, Uses, Stack, Where, 0, Budget)) return false;
				}
			}
		return true;
	}

	bool CallbackValue(const FRow& Binding, const FValue& Value)
	{
		if (const auto* Port = Obj(Binding, TEXT("output"))) return ValidPort(*Port) && FitsPort(*Port, Value);
		FRow Integer;
		Integer.SetStringField(TEXT("type"), TEXT("integer"));
		return FitsPort(Integer, Value);
	}

	static FString PortKey(ERef Kind, const FString& Name)
	{
		return Kind == ERef::Read ? Name : (Kind == ERef::Answer ? TEXT("$answer:") : Kind == ERef::Input ? TEXT("$input:") : TEXT("$sample:")) + Name;
	}

	// An integer may enter a number. Everything else has to agree.
	static bool Accepts(const FRow& Port, const FString& Has)
	{
		FString Type, Unit;
		if (!Has.Split(TEXT("|"), &Type, &Unit)) Type = Has;
		return Unit == Str(Port, TEXT("unit")) && (Type == Str(Port, TEXT("type")) || (Type == TEXT("integer") && Str(Port, TEXT("type")) == TEXT("number")));
	}

	// Deep inside a payload a text like "$input:x" can belong to the command, unless the action itself has such a name.
	// Then it would go out as a text. Nobody but a graph writes $read.
	static bool MayBeData(ERef Kind, const FString& Name, const FPorts& Available, int32 Depth)
	{
		return Depth > 0 && Kind != ERef::Read && !Available.Contains(TEXT("!") + PortKey(Kind, Name));
	}

	static bool CheckName(FProblems& P, const FValue& V, const FRow* Port, const FPorts& Available, const FString& Where, int32 Depth)
	{
		if (!V || Depth > 48) return P.Add(TEXT("invalid_flow"), Where);
		FString Name;
		if (V->Type == EJson::String)
		{
			const FString Text = V->AsString();
			const ERef Kind = TokenOf(Text, Name);
			if (Kind == ERef::None)
			{
				if (P.bStrict && !Depth && Text.StartsWith(TEXT("$")) && !Text.StartsWith(TEXT("$$"))) return P.Add(TEXT("unknown_token"), Where, Text);
				return !Port || FitsPort(*Port, V) || P.Add(TEXT("invalid_flow"), Where, TEXT("value"));
			}
			if (Kind == ERef::Context) return !Port || Accepts(*Port, ContextType(Name)) || P.Add(TEXT("invalid_flow"), Where, Text);
			const auto* Has = Available.Find(PortKey(Kind, Name));
			// A stored definition of an older release runs as it did.
			if (!Has) return (Depth && !P.bStrict) || MayBeData(Kind, Name, Available, Depth) || P.Add(TEXT("invalid_flow"), Where, Text);
			return !Port || Accepts(*Port, *Has) || P.Add(TEXT("invalid_flow"), Where, Text);
		}
		if (V->Type == EJson::Array)
		{
			if (Port && !FitsPort(*Port, V)) return P.Add(TEXT("invalid_flow"), Where, TEXT("value"));
			for (const auto& Item : V->AsArray()) if (!CheckName(P, Item, nullptr, Available, Where, Depth + 1)) return false;
			return true;
		}
		const auto* Row = AsRow(V);
		if (!Row) return !Port || FitsPort(*Port, V) || P.Add(TEXT("invalid_flow"), Where, TEXT("value"));
		const ERef Kind = RefOf(*Row, Name);
		if (Kind == ERef::None || Kind == ERef::Stat)
		{
			if (Port && !FitsPort(*Port, V)) return P.Add(TEXT("invalid_flow"), Where, TEXT("value"));
			for (const auto& Pair : Row->Values) if (!CheckName(P, Pair.Value, nullptr, Available, Where + TEXT(".") + Pair.Key, Depth + 1)) return false;
			return true;
		}
		FString Word;
		if (Kind == ERef::Context && TokenOf(TEXT("$") + Name, Word) != ERef::Context) return P.Add(TEXT("unknown_token"), Where, Name);
		FString Has = Kind == ERef::Context ? ContextType(Name) + TEXT("|") : Available.FindRef(PortKey(Kind, Name));
		const auto Default = Row->TryGetField(TEXT("default"));
		if (Has.IsEmpty() && !Default) return MayBeData(Kind, Name, Available, Depth) || P.Add(TEXT("invalid_flow"), Where, Name);
		if (!ValidRound(*Row)) return P.Add(TEXT("invalid_flow"), Where, TEXT("round"));
		if (HasMath(*Row))
		{
			if (!Has.IsEmpty() && !Has.StartsWith(TEXT("integer|")) && !Has.StartsWith(TEXT("number|"))) return P.Add(TEXT("invalid_flow"), Where, Name);
			FString Type, Unit;
			Has.Split(TEXT("|"), &Type, &Unit);
			const auto& Edits = Arr(*Row, TEXT("$edits"));
			if (!Has.IsEmpty()) Has = ((Edits.Num() ? AsRow(Edits.Last()) : Row)->HasField(TEXT("round")) ? TEXT("integer|") : TEXT("number|")) + Unit;
		}
		if (!Port) return true;
		if (Row->HasField(TEXT("unit")) && Str(*Row, TEXT("unit")) != Str(*Port, TEXT("unit"))) return P.Add(TEXT("invalid_flow"), Where, TEXT("unit"));
		if (!Has.IsEmpty()) return Accepts(*Port, Has) || P.Add(TEXT("invalid_flow"), Where, Name);
		return FitsPort(*Port, Default) || P.Add(TEXT("invalid_flow"), Where, TEXT("default"));
	}

	/** True if a stop somewhere below can end this step before its time. */
	static bool IsStopped(const FRow& N, const FRow& Below, bool bInner)
	{
		auto Loops = [](const FString& Type) { return Type == TEXT("repeat") || Type == TEXT("each"); };
		for (const auto& V : Arr(Below, TEXT("children")))
		{
			const auto* Child = AsRow(V);
			if (!Child) continue;
			const FString Type = Str(*Child, TEXT("type"));
			if (Type == TEXT("stop"))
			{
				const auto* Params = Obj(*Child, TEXT("params"));
				const FString Of = Params ? Str(*Params, TEXT("of")) : FString();
				if (Of.IsEmpty() ? !bInner && Loops(Str(N, TEXT("type"))) : Str(N, TEXT("id")) == Of || Arr(N, TEXT("tags")).ContainsByPredicate([&](const FValue& Tag) { return Tag->AsString() == Of; })) return true;
			}
			if (IsStopped(N, *Child, bInner || Loops(Type))) return true;
		}
		return false;
	}

	static bool VisitNode(FProblems& P, const FRow& N, FPorts& Available, const FString& Where, bool bRepeating)
	{
		const FString Type = Str(N, TEXT("type"));
		const bool bAction = Type == TEXT("action"), bWait = Type == TEXT("wait");
		if (!OptionalFields(N, EJson::Object, {TEXT("inputs"), TEXT("outputs")})) return P.Add(TEXT("invalid_flow"), Where, TEXT("ports"));
		if (!bAction && (N.HasField(TEXT("inputs")) || N.HasField(TEXT("outputs")))) return P.Add(TEXT("invalid_flow"), Where, TEXT("ports"));
		for (const TCHAR* When : {TEXT("when"), TEXT("$gate")})
			if (P.bStrict && N.HasField(When) && !CheckName(P, N.TryGetField(When), nullptr, Available, Where + TEXT(".when"), 0)) return false;
		const auto* Inputs = Obj(N, TEXT("inputs"));
		if (const auto* Params = Obj(N, TEXT("params")))
			for (const auto& Pair : Params->Values)
			{
				const auto* Port = Inputs ? Obj(*Inputs, FString(*Pair.Key)) : nullptr;
				if (!Port && !CheckName(P, Pair.Value, nullptr, Available, Where + TEXT(".") + Pair.Key, 0)) return false;
			}
		if (Inputs)
			for (const auto& Pair : Inputs->Values)
			{
				const auto* Port = AsRow(Pair.Value);
				if (!Id(FString(*Pair.Key)) || !Port || !ValidPort(*Port)) return P.Add(TEXT("invalid_flow"), Where + TEXT(".inputs.") + FString(*Pair.Key));
				const auto V = Obj(N, TEXT("params"))->TryGetField(Pair.Key);
				if (!V && Bool(*Port, TEXT("optional"))) continue;
				if (!V || !CheckName(P, V, Port, Available, Where + TEXT(".") + Pair.Key, 0)) return P.Add(TEXT("invalid_flow"), Where + TEXT(".") + Pair.Key);
			}
		auto Offer = [&](const FString& Name, const FRow& Port)
		{
			if (bRepeating && !Port.HasField(TEXT("reduce"))) return false;
			Available.Add(Name, PortText(Port));
			return true;
		};
		if (const auto* Outputs = Obj(N, TEXT("outputs")))
			for (const auto& Pair : Outputs->Values)
			{
				const auto* Port = AsRow(Pair.Value);
				if (!Id(FString(*Pair.Key)) || !Port || !ValidPort(*Port) || !Id(Str(*Port, TEXT("field")))) return P.Add(TEXT("invalid_flow"), Where + TEXT(".outputs.") + FString(*Pair.Key));
				if (!Offer(FString(*Pair.Key), *Port)) return P.Add(TEXT("invalid_flow"), Where + TEXT(".outputs.") + FString(*Pair.Key), TEXT("reduce"));
			}
		// A refused step has no outputs, a wait that ran out has no answer. Such a value exists only in the
		// continuation of the good outcome, unless the port declares an empty case.
		FPorts Only;
		FString Outcome;
		if (bAction && Bool(N, TEXT("try")))
		{
			Outcome = TEXT("done");
			if (const auto* Outputs = Obj(N, TEXT("outputs")))
				for (const auto& Pair : Outputs->Values)
					if (!AsRow(Pair.Value)->HasField(TEXT("empty")))
					{
						Only.Add(FString(*Pair.Key), PortText(*AsRow(Pair.Value)));
						Available.Remove(FString(*Pair.Key));
					}
		}
		if (bWait)
		{
			const auto* Params = Obj(N, TEXT("params"));
			const FString Result = Params ? Str(*Params, TEXT("result")) : FString();
			if (!Result.IsEmpty())
			{
				const auto* Port = Obj(N, TEXT("answer"));
				FRow Integer;
				Integer.SetStringField(TEXT("type"), TEXT("integer"));
				const FRow& Answer = Port ? *Port : Integer;
				if (!ValidPort(Answer)) return P.Add(TEXT("invalid_flow"), Where + TEXT(".answer"));
				if (bRepeating && !Answer.HasField(TEXT("reduce"))) return P.Add(TEXT("invalid_flow"), Where + TEXT(".answer"), TEXT("reduce"));
				if (!Params->HasField(TEXT("ms")) || Answer.HasField(TEXT("empty"))) Available.Add(Result, PortText(Answer));
				else
				{
					Only.Add(Result, PortText(Answer));
					Outcome = TEXT("answered");
				}
			}
		}
		const bool bChoice = Type == TEXT("weighted") || Type == TEXT("cycle") || Type == TEXT("branch") || Type == TEXT("periodic");
		const bool bLoops = bRepeating || Type == TEXT("repeat") || Type == TEXT("each");
		// These may find nothing to do. Then nobody wrote the value.
		const bool bZero = Type == TEXT("each") || HasBeat(N) || (Type == TEXT("repeat") && Obj(N, TEXT("params")) && Obj(*Obj(N, TEXT("params")), TEXT("times")));
		bool bFirst = true;
		FPorts Shared;
		const FPorts Before = Available;
		const auto* Group = Type == TEXT("group") ? &N : nullptr;
		if (Group)
		{
			// Members run side by side and see only what came before the group. Its continuation sees them all.
			const auto* Params = Obj(N, TEXT("params"));
			const bool bCertain = !Params || (!Params->HasField(TEXT("ms")) && Str(*Params, TEXT("mode")) != TEXT("atomic"));
			Outcome = TEXT("done");
			for (const auto& V : Arr(N, TEXT("children")))
			{
				const auto& Child = *AsRow(V);
				if (Child.HasField(TEXT("on"))) continue;
				FPorts Inner = Before;
				if (!VisitNode(P, Child, Inner, Where + TEXT("|") + Str(Child, TEXT("edge"), Str(Child, TEXT("id"))), bRepeating)) return false;
				if (GateOf(Child)) continue;
				for (const auto& Pair : Inner) if (Before.FindRef(Pair.Key) != Pair.Value) Only.Add(Pair.Key, Pair.Value);
			}
			if (bCertain) Available.Append(Only);
		}
		for (const auto& V : Arr(N, TEXT("children")))
		{
			const auto& Child = *AsRow(V);
			const FString At = Where + TEXT("|") + Str(Child, TEXT("edge"), Str(Child, TEXT("id")));
			if (Group && !Child.HasField(TEXT("on"))) continue;
			if (!bChoice)
			{
				const bool bMaybe = GateOf(Child) || Child.HasField(TEXT("on"));
				FPorts Inner = Group ? Before : Available;
				if (Child.HasField(TEXT("on")) && Str(Child, TEXT("on")) == Outcome) Inner.Append(Only);
				const FPorts Prior = Inner;
				if (!VisitNode(P, Child, Inner, At, bLoops)) return false;
				for (const auto& Pair : Inner)
				{
					if (Prior.FindRef(Pair.Key) == Pair.Value) continue;
					if (!bMaybe && !bZero) { Available.Add(Pair.Key, Pair.Value); continue; }
					if (Available.FindRef(Pair.Key) != Pair.Value) Available.Remove(Pair.Key);
				}
				continue;
			}
			FPorts Branch = Before;
			if (!VisitNode(P, Child, Branch, At, bRepeating)) return false;
			if (bFirst) Shared = MoveTemp(Branch);
			else
				for (auto It = Shared.CreateIterator(); It; ++It)
					if (Branch.FindRef(It.Key()) != It.Value()) It.RemoveCurrent();
			bFirst = false;
		}
		if (bChoice) Available = MoveTemp(Shared);
		// Whoever comes after a step that a stop can end early cannot count on its values.
		if (IsStopped(N, N, false))
			for (auto It = Available.CreateIterator(); It; ++It)
				if (Before.FindRef(It.Key()) != It.Value()) It.RemoveCurrent();
		return true;
	}

	bool CheckNames(FProblems& P, const FValue& Value, const FPorts& Known, const FString& Where) { return !Value || !P.bStrict || CheckName(P, Value, nullptr, Known, Where, 0); }

	// Outputs with an empty case exist from the start, whatever part of the graph runs.
	static void OfferEmpty(const FRow& N, FPorts& Known)
	{
		if (const auto* Outputs = Obj(N, TEXT("outputs")))
			for (const auto& Pair : Outputs->Values)
				if (const auto* Port = AsRow(Pair.Value); Port && Port->HasField(TEXT("empty"))) Known.Add(FString(*Pair.Key), PortText(*Port));
		if (const auto* Answer = Obj(N, TEXT("answer")); Answer && Answer->HasField(TEXT("empty")))
			if (const auto* Params = Obj(N, TEXT("params"))) Known.Add(Str(*Params, TEXT("result")), PortText(*Answer));
		for (const auto& V : Arr(N, TEXT("children"))) if (AsRow(V)) OfferEmpty(*AsRow(V), Known);
	}

	FPorts DefinitionPorts(const FRow& Definition, const FString& Moments)
	{
		FPorts Known;
		if (const auto* Slots = Obj(Definition, TEXT("callbacks")))
			for (const auto& Pair : Slots->Values)
				if (const auto* Binding = AsRow(Pair.Value); Binding && Binding->HasField(TEXT("result")))
				{
					const auto* Port = Obj(*Binding, TEXT("output"));
					Known.Add(TEXT("$answer:") + Str(*Binding, TEXT("result")), Port ? PortText(*Port) : FString(TEXT("integer|")));
				}
		if (const auto* Inputs = Obj(Definition, TEXT("inputs")))
			for (const auto& Pair : Inputs->Values)
				if (const auto* Port = AsRow(Pair.Value); Port && (!Bool(*Port, TEXT("optional")) || Port->HasField(TEXT("default")))) Known.Add(TEXT("$input:") + FString(*Pair.Key), PortText(*Port));
		if (const auto* Samples = Obj(Definition, TEXT("samples")))
			for (const auto& Pair : Samples->Values)
				if (const auto* Sampled = AsRow(Pair.Value))
				{
					const FString Name = TEXT("$sample:") + FString(*Pair.Key);
					if ((TEXT(" ") + Moments + TEXT(" ")).Contains(TEXT(" ") + Str(*Sampled, TEXT("at"), TEXT("start")) + TEXT(" "), ESearchCase::CaseSensitive)) Known.Add(Name, PortText(*Sampled));
					else Known.Add(TEXT("!") + Name, FString());
				}
		return Known;
	}

	bool CheckFlow(FProblems& P, const FRow& Root, const FRow& Definition, const FString& Where, const FString& Moments, const FPorts* Carried)
	{
		if (const auto* Slots = Obj(Definition, TEXT("callbacks")))
			for (const auto& Pair : Slots->Values)
			{
				const auto* Binding = AsRow(Pair.Value);
				const auto* Port = Binding ? Obj(*Binding, TEXT("output")) : nullptr;
				if (!Binding || !OptionalFields(*Binding, EJson::Object, {TEXT("output")}) || (Port && (!ValidPort(*Port) || !Binding->HasField(TEXT("result")))))
					return P.Add(TEXT("invalid_flow"), TEXT("callbacks.") + FString(*Pair.Key));
			}
		FPorts Available = DefinitionPorts(Definition, Moments);
		if (Carried) Available.Append(*Carried);
		OfferEmpty(Root, Available);
		return VisitNode(P, Root, Available, Where, false);
	}

	FPorts CarriedBy(const FRow& Node, const FPorts& Known)
	{
		FPorts Carried;
		for (const auto& V : Arr(Node, TEXT("carry")))
			if (const auto* Has = Known.Find(V->AsString())) Carried.Add(V->AsString(), *Has);
		return Carried;
	}

	void FitInputs(const FRow& Node, FRow& Call)
	{
		if (const auto* Inputs = Obj(Node, TEXT("inputs")))
			for (const auto& Pair : Inputs->Values)
				if (const auto& Port = *AsRow(Pair.Value); Port.HasField(TEXT("fit")) && Call.HasTypedField<EJson::Number>(Pair.Key))
					Call.SetNumberField(FString(*Pair.Key), FMath::Clamp(Rounded(Num(Call, FString(*Pair.Key)), Str(Port, TEXT("fit"))), Num(Port, TEXT("min"), -double(Largest)), Num(Port, TEXT("max"), double(Largest))));
	}

	bool SkipsZero(const FRow& Node, const FRow& Call)
	{
		if (const auto* Inputs = Obj(Node, TEXT("inputs")))
			for (const auto& Pair : Inputs->Values)
				if (AsRow(Pair.Value)->HasField(TEXT("zero")) && Call.HasTypedField<EJson::Number>(FString(*Pair.Key)) && !Num(Call, FString(*Pair.Key))) return true;
		return false;
	}

	bool HasBeat(const FRow& Node)
	{
		const auto* Params = Obj(Node, TEXT("params"));
		return Params && Params->HasField(TEXT("every")) && Str(Node, TEXT("type")) == TEXT("repeat");
	}

	bool CheckInputs(const FRow& Node, const FRow& Call)
	{
		if (const auto* Inputs = Obj(Node, TEXT("inputs")))
			for (const auto& Pair : Inputs->Values)
			{
				const auto V = Call.TryGetField(Pair.Key);
				if (!V && Bool(*AsRow(Pair.Value), TEXT("optional"))) continue;
				if (!FitsPort(*AsRow(Pair.Value), V)) return false;
			}
		return true;
	}

	static bool Keep(FRow& Values, const FString& Name, const FRow& Port, const FValue& V)
	{
		const FString Reduce = Str(Port, TEXT("reduce"));
		const auto Has = Values.TryGetField(Name);
		if (Reduce == TEXT("list"))
		{
			FList Items = Has && Has->Type == EJson::Array ? Has->AsArray() : FList();
			if (Items.Num() >= 192) return false;
			Items.Add(V);
			Values.SetArrayField(Name, Items);
		}
		else if (Reduce == TEXT("sum") && Has && Has->Type == EJson::Number)
		{
			const double Sum = Has->AsNumber() + V->AsNumber();
			if (FMath::Abs(Sum) > double(Largest)) return false;
			Values.SetNumberField(Name, Sum);
		}
		else Values.SetField(Name, V);
		return true;
	}

	bool CaptureOutputs(const FRow& Node, const FRow& Reply, FRow& Values)
	{
		if (const auto* Outputs = Obj(Node, TEXT("outputs")))
			for (const auto& Pair : Outputs->Values)
			{
				const auto& Port = *AsRow(Pair.Value);
				auto V = Reply.TryGetField(Str(Port, TEXT("field")));
				if (V) V = Clone(V);
				if (!FitsPort(Port, V) || !Keep(Values, FString(*Pair.Key), Port, V)) return false;
			}
		return true;
	}

	bool CaptureAnswer(const FRow& Wait, const FValue& Answer, FRow& Values)
	{
		const FString Result = Str(Wait, TEXT("result"));
		if (Result.IsEmpty()) return !Answer;
		const auto* Port = Obj(Wait, TEXT("answer"));
		FRow Integer;
		Integer.SetStringField(TEXT("type"), TEXT("integer"));
		const FRow& Type = Port ? *Port : Integer;
		return FitsPort(Type, Answer) && Keep(Values, Result, Type, Clone(Answer));
	}

	void FillEmpty(const FRow& N, FRow& Values)
	{
		if (const auto* Outputs = Obj(N, TEXT("outputs")))
			for (const auto& Pair : Outputs->Values)
				if (const auto V = AsRow(Pair.Value)->TryGetField(TEXT("empty"))) Values.SetField(Pair.Key, V);
		if (const auto* Answer = Obj(N, TEXT("answer")))
			if (const auto V = Answer->TryGetField(TEXT("empty"))) Values.SetField(Str(*Obj(N, TEXT("params")), TEXT("result")), V);
		for (const auto& V : Arr(N, TEXT("children"))) FillEmpty(*AsRow(V), Values);
	}

	// rule_explain reports what a question returned. The comparison only has to accept the type.
	static FNode AnyAnswer(const FQuestion& Question)
	{
		auto Leaf = Clone(*Question.Ask);
		if (IsNumeric(Question.Type)) Leaf->SetNumberField(TEXT("at_least"), -1.e300);
		else if (Question.Type == TEXT("id")) Leaf->SetStringField(TEXT("is"), FString());
		else if (Question.Type == TEXT("object")) Leaf->SetObjectField(TEXT("is"), MakeShared<FRow>());
		else if (Question.Type == TEXT("array")) Leaf->SetArrayField(TEXT("is"), {MakeShared<FJsonValueArray>(FList())});
		return Leaf;
	}

	bool AskValues(FESGContext& C, TArray<FQuestion>& Questions)
	{
		for (int32 First = 0; First < Questions.Num(); First += 96)
		{
			const int32 Count = FMath::Min(96, Questions.Num() - First);
			FList Leaves;
			for (int32 I = 0; I < Count; ++I) Leaves.Add(MakeShared<FJsonValueObject>(AnyAnswer(Questions[First + I])));
			FRow Query;
			Query.SetArrayField(TEXT("when"), Leaves);
			if (!C.Run(TEXT("rule_explain"), Query)) return false;
			const auto& Parts = Arr(*C.Output, TEXT("parts"));
			if (Parts.Num() != Count) return C.Fail(TEXT("invalid_question"));
			for (int32 I = 0; I < Count; ++I)
			{
				Questions[First + I].Value = AsRow(Parts[I])->TryGetField(TEXT("have"));
				if (Questions[First + I].Value && Questions[First + I].Value->Type == EJson::Null) Questions[First + I].Value.Reset();
			}
		}
		C.Output = MakeShared<FRow>();
		return true;
	}
}
