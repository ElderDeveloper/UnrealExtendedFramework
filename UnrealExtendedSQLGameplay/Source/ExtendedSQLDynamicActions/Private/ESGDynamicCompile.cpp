// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDynamicBuild.h"
#include "ESGValidation.h"
#include "Algo/Reverse.h"

namespace ESG::Dynamic
{
	FString EdgeOf(const FRow& N) { return Str(N, TEXT("edge"), Str(N, TEXT("id"))); }
	FString EntryOf(const FRow& N) { return N.HasField(TEXT("$insertion")) ? EdgeOf(N) + TEXT("|$") + Str(N, TEXT("$insertion")) : EdgeOf(N); }
	FValue GateOf(const FRow& N) { return N.TryGetField(Str(N, TEXT("type")) == TEXT("branch") ? TEXT("$gate") : TEXT("when")); }
	bool IsChoice(const FString& Type) { return Type == TEXT("cycle") || Type == TEXT("weighted") || Type == TEXT("branch") || Type == TEXT("periodic"); }
	FString RuleKey(const FRow& Rule) { return Str(Rule, TEXT("modifier")) + TEXT("|") + Str(Rule, TEXT("key")); }

	FString FPlace::Address(const FRow& N) const { return Base + TEXT("|") + EntryOf(N); }
	FPlace FPlace::Below(const FRow& N, const FRow& Child) const
	{
		FPlace Next = *this;
		if (N.HasField(TEXT("$insertion"))) Next.Homes.Add(Base);
		// A wrapped original still descends from the former parent, also under nested wraps.
		Next.Base = Bool(Child, TEXT("$original")) && Next.Homes.Num() ? Next.Homes.Pop() : Address(N);
		return Next;
	}

	struct FHit
	{
		FRow* Node = nullptr;
		FString Address;
	};

	static bool Selects(const FRow& N, const FRow& Filter, const FString& Address, const TSet<FString>& Path)
	{
		for (const TCHAR* Key : {TEXT("id"), TEXT("type"), TEXT("on")})
			if (Filter.HasField(Key) && Str(Filter, Key) != Str(N, Key)) return false;
		if (Filter.HasField(TEXT("occurrence")) && Str(Filter, TEXT("occurrence")) != Address) return false;
		if (Filter.HasField(TEXT("edge")) && Str(Filter, TEXT("edge")) != EdgeOf(N)) return false;
		auto Tagged = [&](const FString& Tag)
		{
			return Arr(N, TEXT("tags")).ContainsByPredicate([&](const FValue& V) { return V->Type == EJson::String && V->AsString() == Tag; });
		};
		if (Filter.HasField(TEXT("tag")) && !Tagged(Str(Filter, TEXT("tag")))) return false;
		const auto& Any = Arr(Filter, TEXT("any_tags"));
		if (!Any.IsEmpty() && !Any.ContainsByPredicate([&](const auto& V) { return Tagged(V->AsString()); })) return false;
		for (const auto& V : Arr(Filter, TEXT("all_tags"))) if (!Tagged(V->AsString())) return false;
		for (const auto& V : Arr(Filter, TEXT("without_tags"))) if (Tagged(V->AsString())) return false;
		for (const auto& V : Arr(Filter, TEXT("path_tags"))) if (!Path.Contains(V->AsString())) return false;
		return true;
	}

	static bool ValidSelector(const FRow& Filter, bool bStrict)
	{
		for (const TCHAR* List : {TEXT("all_tags"), TEXT("any_tags"), TEXT("without_tags"), TEXT("path_tags")}) if (!IdList(Filter, List)) return false;
		if (!OptionalIds(Filter, {TEXT("tag"), TEXT("id"), TEXT("type"), TEXT("edge"), TEXT("on")}) || (bStrict && !OptionalFields(Filter, EJson::String, {TEXT("occurrence")}))) return false;
		for (const auto& Pair : Filter.Values)
			if (Pair.Key != TEXT("tag") && Pair.Key != TEXT("id") && Pair.Key != TEXT("type") && Pair.Key != TEXT("edge") && Pair.Key != TEXT("on") &&
				Pair.Key != TEXT("occurrence") && Pair.Key != TEXT("all_tags") && Pair.Key != TEXT("any_tags") &&
				FString(*Pair.Key) != TEXT("without_tags") && FString(*Pair.Key) != TEXT("path_tags") && !FString(*Pair.Key).StartsWith(TEXT("_"))) return false;
		return true;
	}

	/** {"base":1,"per_stack":0.5} at the combined count, with "round" and between "min" and "max", or a plain number. */
	static bool FormulaOf(const FRow& Op, const FString& Field, int64 Stacks, double Default, double& Value)
	{
		if (!Op.HasField(Field)) Value = Default;
		else if (const auto* Formula = Obj(Op, Field))
		{
			const int32 Parts = int32(Formula->HasField(TEXT("base"))) + int32(Formula->HasField(TEXT("per_stack"))), Limits = int32(Formula->HasField(TEXT("min"))) + int32(Formula->HasField(TEXT("max"))) + int32(Formula->HasField(TEXT("round")));
			const double Low = Num(*Formula, TEXT("min"), -double(Largest)), High = Num(*Formula, TEXT("max"), double(Largest));
			if (!OptionalFields(*Formula, EJson::Number, {TEXT("base"), TEXT("per_stack"), TEXT("min"), TEXT("max")}) || !ValidRound(*Formula) || !Parts || Formula->Values.Num() != Parts + Limits || Low > High) return false;
			Value = FMath::Clamp(Rounded(Num(*Formula, TEXT("base")) + Num(*Formula, TEXT("per_stack")) * double(Stacks), Str(*Formula, TEXT("round"))), Low, High);
		}
		else if (Op.HasTypedField<EJson::Number>(Field)) Value = Op.GetNumberField(Field);
		else return false;
		return FMath::IsFinite(Value) && FMath::Abs(Value) <= double(Largest);
	}

	struct FFold
	{
		double Before = 0, After = 0;
		const TCHAR* Clamp = nullptr;
		bool bRounded = false;
	};

	static bool Factor(const FRow& Op, int64 Stacks, const FString& Mode, double& Out)
	{
		double Delta = 0;
		if (!FormulaOf(Op, TEXT("value"), Stacks, 0., Delta)) return false;
		// A constant works once per stack, a formula once at the combined count.
		Out = FMath::Pow(Delta, Obj(Op, TEXT("value")) ? 1. : double(Stacks));
		if (Mode == TEXT("divide")) Out = Out ? 1. / Out : NAN;
		return FMath::IsFinite(Out);
	}

	static bool FoldNumber(const FRow& Op, int64 Stacks, FFold& Fold)
	{
		const FString Mode = Str(Op, TEXT("mode"), TEXT("add"));
		double Delta = 0, N = Fold.Before;
		if (!Op.HasField(TEXT("value")) || !FormulaOf(Op, TEXT("value"), Stacks, 0., Delta) || !OptionalFields(Op, EJson::Number, {TEXT("min"), TEXT("max")}) || !ValidRound(Op)) return false;
		if (Mode == TEXT("add")) N += Delta * (Obj(Op, TEXT("value")) ? 1. : double(Stacks));
		else if (Mode == TEXT("set")) N = Delta;
		else if (Mode == TEXT("multiply") || Mode == TEXT("divide"))
		{
			// Divide by the divisor itself. A reciprocal would lose the last digit.
			if (!Factor(Op, Stacks, TEXT("multiply"), Delta) || (Mode == TEXT("divide") && !Delta)) return false;
			N = Mode == TEXT("divide") ? N / Delta : N * Delta;
		}
		else return false;
		const double Low = Num(Op, TEXT("min"), -double(Largest)), High = Num(Op, TEXT("max"), double(Largest));
		if (!FMath::IsFinite(N) || FMath::Abs(N) > double(Largest) || Low > High) return false;
		const double Even = Rounded(N, Str(Op, TEXT("round")));
		Fold.bRounded = Even != N;
		Fold.Clamp = Even < Low ? TEXT("min") : Even > High ? TEXT("max") : nullptr;
		Fold.After = FMath::Clamp(Even, Low, High);
		return true;
	}

	/** The same edit on a value that is only known when the step runs. A limit or a rounding belongs to the edit that brought
	 * it, as with a plain number. So whatever follows gets a place of its own behind it. */
	static bool FoldRef(const FRow& Op, int64 Stacks, FRow& Ref)
	{
		const FString Mode = Str(Op, TEXT("mode"), TEXT("add"));
		double Delta = 0;
		if (!Op.HasField(TEXT("value")) || !FormulaOf(Op, TEXT("value"), Stacks, 0., Delta) || !OptionalFields(Op, EJson::Number, {TEXT("min"), TEXT("max")}) || !ValidRound(Op) || Num(Op, TEXT("min"), -MAX_dbl) > Num(Op, TEXT("max"), MAX_dbl)) return false;
		const bool bAdd = Mode == TEXT("add");
		if (!bAdd && ((Mode != TEXT("multiply") && Mode != TEXT("divide")) || !Factor(Op, Stacks, Mode, Delta))) return false;
		if (bAdd && !Obj(Op, TEXT("value"))) Delta *= double(Stacks);
		FList Edits = Arr(Ref, TEXT("$edits"));
		FRow Last;
		Last.Values = (Edits.Num() ? *AsRow(Edits.Last()) : Ref).Values;
		const bool bClosed = Last.HasField(TEXT("min")) || Last.HasField(TEXT("max")) || Last.HasField(TEXT("round"));
		if (bClosed) Last.Values.Reset();
		if (bAdd) Last.SetNumberField(TEXT("plus"), Num(Last, TEXT("plus")) + Delta);
		else
		{
			Last.SetNumberField(TEXT("times"), Num(Last, TEXT("times"), 1.) * Delta);
			if (Last.HasField(TEXT("plus"))) Last.SetNumberField(TEXT("plus"), Num(Last, TEXT("plus")) * Delta);
		}
		for (const TCHAR* Field : {TEXT("round"), TEXT("min"), TEXT("max")}) if (const auto V = Op.TryGetField(Field)) Last.SetField(Field, V);
		if (Edits.IsEmpty() && !bClosed) { Ref.Values = MoveTemp(Last.Values); return true; }
		if (Edits.Num() && !bClosed) Edits.Pop();
		Edits.Add(MakeShared<FJsonValueObject>(MakeShared<FRow>(Last)));
		Ref.SetArrayField(TEXT("$edits"), Edits);
		return true;
	}

	// Only the explicit stack_value envelope is interpreted inside a provider's
	// payload. A normal object with e.g. a field called base remains ordinary data.
	static bool FoldEnvelope(FValue& Value, int64 Stacks, int32 Depth)
	{
		if (!Value || Depth > 48) return false;
		if (Value->Type == EJson::Array)
		{
			FList Items = Value->AsArray();
			for (auto& V : Items) if (!FoldEnvelope(V, Stacks, Depth + 1)) return false;
			Value = MakeShared<FJsonValueArray>(MoveTemp(Items));
		}
		else if (Value->Type == EJson::Object)
		{
			auto& Object = *Value->AsObject();
			if (Object.HasField(TEXT("stack_value")))
			{
				double Answer = 0;
				if (Object.Values.Num() != 1 || !Obj(Object, TEXT("stack_value")) || !FormulaOf(Object, TEXT("stack_value"), Stacks, 0, Answer)) return false;
				Value = MakeShared<FJsonValueNumber>(Answer);
			}
			else for (auto& Pair : Object.Values) if (!FoldEnvelope(Pair.Value, Stacks, Depth + 1)) return false;
		}
		return true;
	}

	/** The numbers that a node of the graph itself understands. */
	static bool IsCount(const FString& Type, const TCHAR* Field)
	{
		const FString Known = Type == TEXT("repeat") ? TEXT(" times ms every ") : Type == TEXT("periodic") ? TEXT(" frequency ") : Type == TEXT("each") ? TEXT(" limit ") : Type == TEXT("wait") || Type == TEXT("group") ? TEXT(" ms ") : TEXT("");
		return Known.Contains(TEXT(" ") + FString(Field) + TEXT(" "), ESearchCase::CaseSensitive);
	}

	// The counts of an inserted repeat, periodic, each or wait node may follow the stacks directly.
	static bool FoldCounts(FRow& Node, int64 Stacks)
	{
		const FString Type = Str(Node, TEXT("type"));
		for (const TCHAR* Field : {TEXT("times"), TEXT("frequency"), TEXT("limit"), TEXT("ms"), TEXT("every")})
		{
			const auto* Params = Obj(Node, TEXT("params"));
			const auto* Formula = Params && IsCount(Type, Field) ? Obj(*Params, Field) : nullptr;
			FString Name;
			if (Formula && (Formula->HasField(TEXT("base")) || Formula->HasField(TEXT("per_stack"))))
			{
				double Value = 0;
				if (!FormulaOf(*Params, Field, Stacks, 1., Value)) return false;
				if (Type == TEXT("periodic")) Value = FMath::Max(1., Value);
				else if ((FCString::Strcmp(Field, TEXT("times")) == 0 || FCString::Strcmp(Field, TEXT("limit")) == 0) && (Value < 0 || Value > (HasBeat(Node) ? 1024 : 64))) return false;
				Ensure(Node, TEXT("params")).SetNumberField(Field, Value);
			}
			else if (Formula && RefOf(*Formula, Name) == ERef::None) return false;
		}
		for (const auto& V : Arr(Node, TEXT("children"))) if (AsRow(V) && !FoldCounts(*V->AsObject(), Stacks)) return false;
		return true;
	}

	static bool FoldInsertion(FRow& Node, int64 Stacks)
	{
		for (auto& Pair : Node.Values) if (!FoldEnvelope(Pair.Value, Stacks, 0)) return false;
		return FoldCounts(Node, Stacks);
	}

	/** Put the original once where the template says $wrapped. Returns how often that was. */
	static int32 PutOriginal(FRow& Node, const FRow& Original)
	{
		int32 Count = 0;
		FList List = Arr(Node, TEXT("children"));
		for (auto& V : List)
		{
			if (V->Type == EJson::String && V->AsString().Equals(TEXT("$wrapped"), ESearchCase::CaseSensitive))
			{
				++Count;
				V = MakeShared<FJsonValueObject>(Clone(Original));
			}
			else if (AsRow(V)) Count += PutOriginal(*V->AsObject(), Original);
		}
		if (List.Num()) Node.SetArrayField(TEXT("children"), List);
		return Count;
	}

	static bool StepList(const FESGContext& C, const FRow& Def, const TCHAR* Field, FProblems& P)
	{
		if ((Def.HasField(Field) && !Def.HasTypedField<EJson::Array>(Field)) || Arr(Def, Field).Num() > 64) return P.Add(TEXT("invalid_steps"), Field);
		const auto& List = Arr(Def, Field);
		for (int32 I = 0; I < List.Num(); ++I)
		{
			const auto* Step = AsRow(List[I]);
			const FString Where = FString::Printf(TEXT("%s[%d]"), Field, I);
			// A step may have a condition of its own: {"when":...,"then":[...],"else":[...]}.
			if (Step && Step->HasField(TEXT("when")) && !Step->HasField(TEXT("do")))
			{
				if (!StepList(C, *Step, TEXT("then"), P) || !StepList(C, *Step, TEXT("else"), P)) return false;
				continue;
			}
			const FString Owner = Step ? HandlerOwner(C, HandlerKey(*Step)) : FString();
			if (Owner.IsEmpty() || Owner == TEXT("dynamic_actions")) return P.Add(TEXT("invalid_steps"), Where, Step ? Str(*Step, TEXT("do")) : FString());
			if (!P.Command(C, *Step, Where)) return false;
		}
		return P.Names(C, List, Field);
	}

	/** A number that is whole and in range, or a value that is folded or known later. */
	static bool Whole(const FValue& V, int64 Low, int64 High, bool bStat = true, bool bLater = true)
	{
		if (!V) return true;
		FString Name;
		ERef Kind = ERef::None;
		if (V->Type == EJson::String) Kind = TokenOf(V->AsString(), Name);
		else if (const auto* Ref = AsRow(V)) Kind = RefOf(*Ref, Name);
		else return V->Type == EJson::Number && V->AsNumber() >= double(Low) && V->AsNumber() <= double(High) && FMath::Frac(V->AsNumber()) == 0;
		return (bStat && Kind == ERef::Stat && V->Type == EJson::Object) || (bLater && (Kind == ERef::Input || Kind == ERef::Sample));
	}

	FValue ValueAt(const FRow& Definition, const FString& Path)
	{
		const FRow* Row = &Definition;
		FString Head, Rest = Path;
		while (Row && Rest.Split(TEXT("."), &Head, &Rest)) Row = Obj(*Row, Head);
		return Row ? Row->TryGetField(Rest) : FValue();
	}

	void EachNumber(const FRow& Def, TFunctionRef<void(const FNumber&)> Visit)
	{
		static const TArray<FNumber> All = {{TEXT("pulses"), 1, 1024, true, TEXT("floor")}, {TEXT("target_limit"), 1, 64, true, TEXT("floor")}, {TEXT("target_min"), 1, 64, true, TEXT("floor")},
			{TEXT("warmup"), 0, MAX_int32}, {TEXT("interval"), 0, MAX_int32}, {TEXT("lock_ms"), 0, MAX_int32}, {TEXT("grace_ms"), 0, MAX_int32}, {TEXT("timeout_ms"), 1, MAX_int32}, {TEXT("target_age_ms"), 1, MAX_int32},
			{TEXT("cooldown.ms"), 0, MAX_int32}, {TEXT("charges.max"), 1, 1000, false, TEXT("floor")}, {TEXT("charges.recharge_ms"), 1, MAX_int32}, {TEXT("hold.linger_ms"), 1, MAX_int32}, {TEXT("hold.tap_ms"), 1, 10000},
			{TEXT("input.buffer_ms"), 1, 10000, false}, {TEXT("input.from_ms"), 0, MAX_int32}, {TEXT("input.until_ms"), 1, MAX_int32}};
		for (const auto& Number : All) if (ValueAt(Def, Number.Path)) Visit(Number);
		if (const auto* Windows = Obj(Def, TEXT("follow_ups")))
			for (const FString& Name : SortedKeys(*Windows))
				for (const TCHAR* Field : {TEXT(".opens_ms"), TEXT(".closes_ms")})
					if (const FString Path = TEXT("follow_ups.") + Name + Field; ValueAt(Def, Path)) Visit({Path, FCString::Strcmp(Field, TEXT(".closes_ms")) == 0, MAX_int32});
	}

	// Before the compiler has folded them, numbers may be global values. Afterwards only the start may still decide some.
	static bool CheckNumbers(const FRow& Def, bool bFolded, FProblems& P)
	{
		bool bGood = true;
		EachNumber(Def, [&](const FNumber& Number)
		{
			if (bGood && !Whole(ValueAt(Def, Number.Path), Number.Low, Number.High, !bFolded, Number.bLater)) bGood = P.Add(bFolded ? TEXT("invalid_stat") : TEXT("invalid_action"), Number.Path);
		});
		return bGood;
	}

	static bool OneOf(const FRow& Row, const TCHAR* Field, std::initializer_list<const TCHAR*> Names)
	{
		if (!Row.HasField(Field)) return true;
		for (const TCHAR* Name : Names) if (Row.HasTypedField<EJson::String>(Field) && Str(Row, Field) == Name) return true;
		return false;
	}

	static bool CheckPorts(const FRow& Def, const TCHAR* Field, FProblems& P)
	{
		if (!OptionalFields(Def, EJson::Object, {Field})) return P.Add(TEXT("invalid_action"), Field);
		if (const auto* Ports = Obj(Def, Field))
		{
			if (Ports->Values.Num() > 32) return P.Add(TEXT("invalid_action"), Field, TEXT("32 at most"));
			for (const auto& Pair : Ports->Values)
				if (!Id(FString(*Pair.Key)) || !AsRow(Pair.Value) || !ValidPort(*AsRow(Pair.Value)) || (AsRow(Pair.Value)->HasField(TEXT("default")) && !FitsPort(*AsRow(Pair.Value), AsRow(Pair.Value)->TryGetField(TEXT("default")))))
					return P.Add(TEXT("invalid_action"), FString(Field) + TEXT(".") + Pair.Key);
		}
		return true;
	}

	static bool CheckPhases(FESGContext& C, const FRow& Def, FProblems& P)
	{
		if (!OptionalFields(Def, EJson::Object, {TEXT("cooldown"), TEXT("charges"), TEXT("burst"), TEXT("hold"), TEXT("input"), TEXT("follow_ups"), TEXT("ends"), TEXT("cues"), TEXT("public"), TEXT("stats"), TEXT("units")}))
			return P.Add(TEXT("invalid_action"), TEXT("definition"));
		if (const auto* Cooldown = Obj(Def, TEXT("cooldown")))
			if (!P.Known(*Cooldown, TEXT("cooldown"), {TEXT("ms"), TEXT("from")}) || !Cooldown->HasField(TEXT("ms")) || !OneOf(*Cooldown, TEXT("from"), {TEXT("start"), TEXT("pulse"), TEXT("finish")}))
				return P.Add(TEXT("invalid_action"), TEXT("cooldown"));
		if (const auto* Charges = Obj(Def, TEXT("charges")))
			if (!P.Known(*Charges, TEXT("charges"), {TEXT("max"), TEXT("recharge_ms")}) || !Charges->HasField(TEXT("max")) || !Charges->HasField(TEXT("recharge_ms"))) return P.Add(TEXT("invalid_action"), TEXT("charges"));
		if (const auto* Burst = Obj(Def, TEXT("burst")))
			if (!P.Known(*Burst, TEXT("burst"), {TEXT("reserve"), TEXT("release"), TEXT("partial")}) || !OptionalFields(*Burst, EJson::Boolean, {TEXT("partial")}) ||
				Arr(*Burst, TEXT("reserve")).IsEmpty() || !StepList(C, *Burst, TEXT("reserve"), P) || !StepList(C, *Burst, TEXT("release"), P)) return P.Add(TEXT("invalid_action"), TEXT("burst"));
		if (const auto* Hold = Obj(Def, TEXT("hold")))
		{
			if (!P.Known(*Hold, TEXT("hold"), {TEXT("levels"), TEXT("on_release"), TEXT("linger_ms"), TEXT("next"), TEXT("min_level"), TEXT("tap"), TEXT("tap_ms")}) || !OptionalFields(*Hold, EJson::Array, {TEXT("levels")}) ||
				!OneOf(*Hold, TEXT("on_release"), {TEXT("stop"), TEXT("complete"), TEXT("linger"), TEXT("transition"), TEXT("keep")}) ||
				!OptionalIds(*Hold, {TEXT("next"), TEXT("tap")}) || !OptionalIntegers(*Hold, {TEXT("min_level")}, 0, 32) || Hold->HasField(TEXT("tap")) != Hold->HasField(TEXT("tap_ms")) ||
				(Str(*Hold, TEXT("on_release")) == TEXT("linger")) != Hold->HasField(TEXT("linger_ms")) || (Str(*Hold, TEXT("on_release")) == TEXT("transition")) != Hold->HasField(TEXT("next")))
				return P.Add(TEXT("invalid_action"), TEXT("hold"));
			const auto& Levels = Arr(*Hold, TEXT("levels"));
			double Last = 0;
			for (const auto& V : Levels)
			{
				if (V->Type == EJson::Object) continue; // Folded below, checked with the build.
				if (V->Type != EJson::Number || V->AsNumber() <= Last || FMath::Frac(V->AsNumber()) != 0 || V->AsNumber() > MAX_int32) return P.Add(TEXT("invalid_action"), TEXT("hold.levels"));
				Last = V->AsNumber();
			}
			if (Levels.Num() > 32) return P.Add(TEXT("invalid_action"), TEXT("hold.levels"));
		}
		if (const auto* Input = Obj(Def, TEXT("input")))
			if (!P.Known(*Input, TEXT("input"), {TEXT("conflict"), TEXT("buffer_ms"), TEXT("priority"), TEXT("hold"), TEXT("from_ms"), TEXT("until_ms"), TEXT("locked"), TEXT("follow_only")}) ||
				!OneOf(*Input, TEXT("conflict"), {TEXT("reject"), TEXT("queue"), TEXT("replace"), TEXT("interrupt")}) ||
				!OptionalIntegers(*Input, {TEXT("priority")}, MIN_int32, MAX_int32) || !OptionalFields(*Input, EJson::Boolean, {TEXT("hold"), TEXT("locked"), TEXT("follow_only")})) return P.Add(TEXT("invalid_action"), TEXT("input"));
		if (const auto* Windows = Obj(Def, TEXT("follow_ups")))
		{
			if (Windows->Values.Num() > 16) return P.Add(TEXT("invalid_action"), TEXT("follow_ups"));
			for (const auto& Pair : Windows->Values)
			{
				const auto* Window = AsRow(Pair.Value);
				const FString Where = TEXT("follow_ups.") + FString(*Pair.Key);
				if (!Id(FString(*Pair.Key)) || !Window || !P.Known(*Window, Where, {TEXT("after"), TEXT("ordinal"), TEXT("opens_ms"), TEXT("closes_ms"), TEXT("action"), TEXT("slot"), TEXT("costs"), TEXT("interrupt")}) ||
					!OneOf(*Window, TEXT("after"), {TEXT("start"), TEXT("pulse"), TEXT("finish")}) || !Id(Str(*Window, TEXT("action"))) || !OptionalIds(*Window, {TEXT("slot")}) || !OptionalIntegers(*Window, {TEXT("ordinal")}, 1, 1024) ||
					!OptionalFields(*Window, EJson::Boolean, {TEXT("interrupt")}) || !Window->HasField(TEXT("closes_ms")) || !StepList(C, *Window, TEXT("costs"), P))
					return P.Add(TEXT("invalid_action"), Where);
			}
		}
		if (const auto* Ends = Obj(Def, TEXT("ends")))
		{
			if (!P.Known(*Ends, TEXT("ends"), {TEXT("lease"), TEXT("swap"), TEXT("owner_lost"), TEXT("disconnect"), TEXT("restore")})) return false;
			for (const auto& Pair : Ends->Values) if (!FString(*Pair.Key).StartsWith(TEXT("_")) && !OneOf(*Ends, *Pair.Key, {TEXT("keep"), TEXT("release"), TEXT("cancel")})) return P.Add(TEXT("invalid_action"), TEXT("ends.") + FString(*Pair.Key));
		}
		if (const auto* Cues = Obj(Def, TEXT("cues")))
		{
			if (Cues->Values.Num() > 16) return P.Add(TEXT("invalid_action"), TEXT("cues"));
			for (const auto& Pair : Cues->Values)
			{
				const auto* Cue = AsRow(Pair.Value);
				const FString Where = TEXT("cues.") + FString(*Pair.Key);
				if (!Id(FString(*Pair.Key)) || !Cue || !P.Known(*Cue, Where, {TEXT("on"), TEXT("event"), TEXT("audience"), TEXT("persistent"), TEXT("location"), TEXT("surface"), TEXT("magnitude"), TEXT("once")}) ||
					!OneOf(*Cue, TEXT("on"), {TEXT("start"), TEXT("pulse"), TEXT("finish"), TEXT("cancel"), TEXT("release"), TEXT("signal")}) || !Cue->HasField(TEXT("on")) || !OptionalIds(*Cue, {TEXT("event"), TEXT("surface")}) ||
					(Str(*Cue, TEXT("on")) == TEXT("signal")) != Cue->HasField(TEXT("event")) || !OneOf(*Cue, TEXT("audience"), {TEXT("owner"), TEXT("others"), TEXT("all")}) || !OneOf(*Cue, TEXT("location"), {TEXT("owner"), TEXT("target"), TEXT("point")}) ||
					!OneOf(*Cue, TEXT("once"), {TEXT("activation"), TEXT("pulse"), TEXT("target")}) || !OptionalFields(*Cue, EJson::Boolean, {TEXT("persistent")})) return P.Add(TEXT("invalid_action"), Where);
			}
		}
		if (const auto* Public = Obj(Def, TEXT("public")))
			if (!P.Known(*Public, TEXT("public"), {TEXT("values"), TEXT("reasons"), TEXT("tags")}) || !OptionalFields(*Public, EJson::Object, {TEXT("values"), TEXT("reasons")}) || !IdList(*Public, TEXT("tags")) ||
				(Obj(*Public, TEXT("values")) && Obj(*Public, TEXT("values"))->Values.Num() > 32)) return P.Add(TEXT("invalid_action"), TEXT("public"));
		if (const auto* Stats = Obj(Def, TEXT("stats")))
		{
			if (Stats->Values.Num() > 64) return P.Add(TEXT("invalid_action"), TEXT("stats"));
			for (const auto& Pair : Stats->Values)
			{
				const auto* Stat = AsRow(Pair.Value);
				const FString Where = TEXT("stats.") + FString(*Pair.Key);
				if (!Id(FString(*Pair.Key)) || (Stat ? !P.Known(*Stat, Where, {TEXT("value"), TEXT("unit"), TEXT("min"), TEXT("max"), TEXT("round")}) || !Stat->HasField(TEXT("value")) || !OptionalFields(*Stat, EJson::Number, {TEXT("value"), TEXT("min"), TEXT("max")}) || !OptionalIds(*Stat, {TEXT("unit")}) || !ValidRound(*Stat) :
					!Stats->HasTypedField<EJson::Number>(Pair.Key))) return P.Add(TEXT("invalid_stat"), Where);
			}
		}
		if (const auto* Units = Obj(Def, TEXT("units")))
			for (const auto& From : Units->Values)
			{
				if (!Id(FString(*From.Key)) || !AsRow(From.Value)) return P.Add(TEXT("invalid_action"), TEXT("units.") + FString(*From.Key));
				for (const auto& To : AsRow(From.Value)->Values) if (!Id(FString(*To.Key)) || Num(*AsRow(From.Value), FString(*To.Key)) <= 0) return P.Add(TEXT("invalid_action"), TEXT("units.") + FString(*From.Key) + TEXT(".") + FString(*To.Key));
			}
		return true;
	}

	bool ValidDefinition(FESGContext& C, const FRow& Def, FProblems& P)
	{
		const FString Kind = Str(Def, TEXT("scope"), TEXT("owner"));
		if (!P.Known(Def, TEXT("definition"), {TEXT("addressing"), TEXT("templates"), TEXT("modifiers"), TEXT("root"), TEXT("costs"), TEXT("opening_costs"), TEXT("target_costs"), TEXT("permission"), TEXT("reserve"), TEXT("on_finish"), TEXT("on_cancel"),
			TEXT("scope"), TEXT("memory_key"), TEXT("coefficient"), TEXT("generation_limit"), TEXT("pulses"), TEXT("warmup"), TEXT("interval"), TEXT("wait_for"), TEXT("callbacks"), TEXT("timeout_ms"), TEXT("listen_ms"),
			TEXT("targets"), TEXT("lock_ms"), TEXT("grace_ms"), TEXT("target_min"), TEXT("target_limit"), TEXT("target_sort"), TEXT("target_set"), TEXT("target_keep"), TEXT("target_empty"), TEXT("target_failure"), TEXT("target_events"), TEXT("target_age_ms"), TEXT("target_question"), TEXT("otherwise"),
			TEXT("inputs"), TEXT("samples"), TEXT("stats"), TEXT("units"), TEXT("cooldown"), TEXT("charges"), TEXT("burst"), TEXT("hold"), TEXT("input"), TEXT("follow_ups"), TEXT("ends"), TEXT("auto"), TEXT("cues"), TEXT("visible"), TEXT("public"), TEXT("signals"), TEXT("grants")})) return false;
		if (!OptionalFields(Def, EJson::Object, {TEXT("grants")})) return P.Add(TEXT("invalid_action"), TEXT("grants"));
		if (const auto* Own = Obj(Def, TEXT("grants")))
			for (const auto& Pair : Own->Values) if (!Id(FString(*Pair.Key)) || !Positive(*Own, FString(*Pair.Key), 0, 256) || Own->Values.Num() > 64) return P.Add(TEXT("invalid_stack"), TEXT("grants.") + FString(*Pair.Key));
		if (!OptionalIds(Def, {TEXT("memory_key"), TEXT("scope")}) || (Kind != TEXT("owner") && Kind != TEXT("activation") && !SharedScope(Kind))) return P.Add(TEXT("invalid_scope"), TEXT("scope"));
		if (!Positive(Def, TEXT("generation_limit"), 4, 4) || !Positive(Def, TEXT("addressing"), 1, 2)) return P.Add(TEXT("invalid_action"), TEXT("generation_limit"));
		for (const auto* Field : {TEXT("reserve"), TEXT("on_cancel"), TEXT("on_finish"), TEXT("permission"), TEXT("costs"), TEXT("opening_costs"), TEXT("target_costs")})
			if (!StepList(C, Def, Field, P)) return false;
		if (!CheckNumbers(Def, false, P)) return false;
		if (!IdList(Def, TEXT("wait_for")) || !OptionalFields(Def, EJson::Boolean, {TEXT("targets"), TEXT("target_keep"), TEXT("target_events"), TEXT("auto")}) || !OptionalIntegers(Def, {TEXT("listen_ms")}, 1, 600000) ||
			(Def.HasTypedField<EJson::Number>(TEXT("target_min")) && (!Def.HasField(TEXT("target_limit")) || Def.HasTypedField<EJson::Number>(TEXT("target_limit"))) && Int(Def, TEXT("target_min")) > Int(Def, TEXT("target_limit"), 64)) ||
			!OneOf(Def, TEXT("target_sort"), {TEXT("id"), TEXT("order"), TEXT("oldest"), TEXT("newest")}) || !OneOf(Def, TEXT("target_set"), {TEXT("refresh"), TEXT("snapshot")}) ||
			!OneOf(Def, TEXT("target_empty"), {TEXT("refuse"), TEXT("skip"), TEXT("otherwise")}) || !OneOf(Def, TEXT("target_failure"), {TEXT("all"), TEXT("each")}) || !OneOf(Def, TEXT("visible"), {TEXT("all"), TEXT("holder"), TEXT("host")}) ||
			!OptionalFields(Def, EJson::Object, {TEXT("target_question"), TEXT("otherwise"), TEXT("callbacks")}) || (Str(Def, TEXT("target_empty")) == TEXT("otherwise")) != Def.HasField(TEXT("otherwise")) ||
			!OptionalFields(Def, EJson::Number, {TEXT("coefficient")}) || Num(Def, TEXT("coefficient"), 1.) < 0 || Num(Def, TEXT("coefficient"), 1.) > 64) return P.Add(TEXT("invalid_action"), TEXT("definition"));
		if (!CheckPorts(Def, TEXT("inputs"), P) || !CheckPorts(Def, TEXT("samples"), P) || !CheckPhases(C, Def, P) || !OptionalFields(Def, EJson::Object, {TEXT("signals")})) return P.Add(TEXT("invalid_action"), TEXT("definition"));
		if (const auto* Signals = Obj(Def, TEXT("signals")))
			for (const auto& Pair : Signals->Values)
			{
				if (!Id(FString(*Pair.Key)) || !AsRow(Pair.Value) || AsRow(Pair.Value)->Values.Num() > 16) return P.Add(TEXT("invalid_action"), TEXT("signals.") + FString(*Pair.Key));
				for (const auto& Port : AsRow(Pair.Value)->Values) if (!Id(FString(*Port.Key)) || !AsRow(Port.Value) || !ValidPort(*AsRow(Port.Value))) return P.Add(TEXT("invalid_action"), TEXT("signals.") + FString(*Pair.Key) + TEXT(".") + FString(*Port.Key));
			}
		if (const auto* Samples = Obj(Def, TEXT("samples")))
			for (const auto& Pair : Samples->Values)
				if (const auto& Sample = *AsRow(Pair.Value); !Obj(Sample, TEXT("question")) || !Obj(Sample, TEXT("question"))->HasField(TEXT("ask")) || !OneOf(Sample, TEXT("at"), {TEXT("start"), TEXT("pulse"), TEXT("target"), TEXT("finish")}) ||
					!P.Question(C, Sample.TryGetField(TEXT("question")), TEXT("samples.") + FString(*Pair.Key) + TEXT(".question")))
					return P.Add(TEXT("invalid_action"), TEXT("samples.") + FString(*Pair.Key));
		if (Def.HasField(TEXT("target_question")) && !P.Question(C, Def.TryGetField(TEXT("target_question")), TEXT("target_question"))) return false;
		// Without a caller somebody has to know the targets of an automatic pulse.
		if (Bool(Def, TEXT("auto")) && Bool(Def, TEXT("targets")) && !Def.HasField(TEXT("target_question"))) return P.Add(TEXT("invalid_action"), TEXT("target_question"), TEXT("auto"));
		const auto& Slots = Arr(Def, TEXT("wait_for"));
		if (Slots.Num() > 64) return P.Add(TEXT("invalid_slot"), TEXT("wait_for"));
		TSet<FString> Results;
		if (const auto* Bindings = Obj(Def, TEXT("callbacks")))
			for (const auto& Pair : Bindings->Values)
			{
				const auto* Binding = AsRow(Pair.Value);
				const FString Where = TEXT("callbacks.") + FString(*Pair.Key);
				if (Binding && Binding->HasField(TEXT("result")))
				{
					const FString Name = Str(*Binding, TEXT("result"));
					if (!Id(Name) || Results.Contains(Name)) return P.Add(TEXT("invalid_slot"), Where, TEXT("result"));
					Results.Add(Name);
				}
				if (!Binding || !P.Known(*Binding, Where, {TEXT("provider"), TEXT("generation"), TEXT("target"), TEXT("result"), TEXT("output")}) || !Id(Str(*Binding, TEXT("provider"))) || !Positive(*Binding, TEXT("generation")) ||
					!Slots.ContainsByPredicate([&](const FValue& V) { return V->AsString() == FString(*Pair.Key); }) ||
					(Binding->HasField(TEXT("target")) && (!Bool(Def, TEXT("targets")) || !Id(Str(*Binding, TEXT("target")))))) return P.Add(TEXT("invalid_slot"), Where);
			}
		return true;
	}

	static bool CheckOperation(FProblems& P, const FRow& Op, const FString& Where)
	{
		const FString Kind = Str(Op, TEXT("op"));
		const bool bStat = Kind == TEXT("stat"), bRule = Kind == TEXT("rule");
		const TCHAR* Code = bStat ? TEXT("invalid_stat") : bRule ? TEXT("invalid_reaction") : TEXT("invalid_edit");
		if (!OptionalIds(Op, {TEXT("key")})) return P.Add(TEXT("duplicate_operation"), Where, TEXT("key"));
		if (bRule)
		{
			double N = 0;
			return P.Known(Op, Where, {TEXT("op"), TEXT("key"), TEXT("event"), TEXT("source"), TEXT("slot"), TEXT("occurrence"), TEXT("path_tags"), TEXT("frequency"), TEXT("chance"), TEXT("factor"), TEXT("cooldown"),
				TEXT("generation"), TEXT("defer"), TEXT("node"), TEXT("when"), TEXT("scope"), TEXT("memory_key")}) &&
				((Obj(Op, TEXT("node")) && Id(Str(Op, TEXT("key"))) && Id(Str(Op, TEXT("event"))) && OptionalFields(Op, EJson::String, {TEXT("occurrence")}) && OptionalIds(Op, {TEXT("source"), TEXT("slot"), TEXT("memory_key")}) &&
				FormulaOf(Op, TEXT("frequency"), 1, 1, N) && FormulaOf(Op, TEXT("chance"), 1, 1, N) && FormulaOf(Op, TEXT("factor"), 1, 1, N) && FormulaOf(Op, TEXT("cooldown"), 1, 0, N)) || P.Add(Code, Where));
		}
		if (!bStat && Kind != TEXT("child") && Kind != TEXT("entry") && Kind != TEXT("wrap") && Kind != TEXT("replace") && Kind != TEXT("weight")) return P.Add(Code, Where, TEXT("op"));
		const bool bKnown = bStat ? P.Known(Op, Where, {TEXT("op"), TEXT("key"), TEXT("target"), TEXT("match"), TEXT("stat"), TEXT("field"), TEXT("mode"), TEXT("value"), TEXT("min"), TEXT("max"), TEXT("round")}) :
			Kind == TEXT("weight") ? P.Known(Op, Where, {TEXT("op"), TEXT("key"), TEXT("target"), TEXT("match"), TEXT("entry"), TEXT("value")}) :
			Kind == TEXT("replace") ? P.Known(Op, Where, {TEXT("op"), TEXT("key"), TEXT("target"), TEXT("match"), TEXT("node"), TEXT("inherit"), TEXT("keep")}) :
			Kind == TEXT("entry") ? P.Known(Op, Where, {TEXT("op"), TEXT("key"), TEXT("target"), TEXT("match"), TEXT("node"), TEXT("once")}) && OptionalFields(Op, EJson::Boolean, {TEXT("once")}) :
			P.Known(Op, Where, {TEXT("op"), TEXT("key"), TEXT("target"), TEXT("match"), TEXT("node")});
		if (!bKnown) return false;
		if (!OneOf(Op, TEXT("match"), {TEXT("all"), TEXT("first"), TEXT("exact")})) return P.Add(Code, Where, TEXT("match"));
		if (Op.HasField(TEXT("stat")) ? !bStat || !Id(Str(Op, TEXT("stat"))) || Op.HasField(TEXT("target")) || Op.HasField(TEXT("field")) || Op.HasField(TEXT("match")) : !Obj(Op, TEXT("target")) || !ValidSelector(*Obj(Op, TEXT("target")), true))
			return P.Add(Code, Where, TEXT("target"));
		if (bStat)
		{
			double N = 0;
			if (!Op.HasField(TEXT("value")) || !FormulaOf(Op, TEXT("value"), 1, 0, N) || !OptionalFields(Op, EJson::Number, {TEXT("min"), TEXT("max")}) || !OptionalFields(Op, EJson::String, {TEXT("field")}) || !ValidRound(Op) ||
				!OneOf(Op, TEXT("mode"), {TEXT("add"), TEXT("set"), TEXT("multiply"), TEXT("divide")})) return P.Add(Code, Where, TEXT("value"));
		}
		else if (Kind == TEXT("weight"))
		{
			double N = 0;
			if (!Id(Str(Op, TEXT("entry"))) || !Op.HasField(TEXT("value")) || !FormulaOf(Op, TEXT("value"), 1, 0, N) || N < 0 || (!Obj(Op, TEXT("value")) && FMath::Frac(N) != 0)) return P.Add(Code, Where, TEXT("value"));
		}
		else if (!Obj(Op, TEXT("node")) || !IdList(Op, TEXT("inherit")) || !IdList(Op, TEXT("keep"))) return P.Add(Code, Where, TEXT("node"));
		return true;
	}

	bool CheckModifier(FESGContext& C, const FRow& Modifier, const FString& Where, bool bShared, FProblems& P)
	{
		auto Selector = [](const FValue& V) { return AsRow(V) && ValidSelector(*AsRow(V), true); };
		const auto Applies = Modifier.TryGetField(TEXT("applies"));
		bool bApplies = !Applies || Selector(Applies);
		if (Applies && Applies->Type == EJson::Array) bApplies = Applies->AsArray().Num() > 0 && Applies->AsArray().Num() <= 8 && !Applies->AsArray().ContainsByPredicate([&](const FValue& V) { return !Selector(V); });
		if (!P.Known(Modifier, Where, {TEXT("ops"), TEXT("priority"), TEXT("applies"), TEXT("modifier_id")})) return false;
		if (!Modifier.HasTypedField<EJson::Array>(TEXT("ops")) || Arr(Modifier, TEXT("ops")).Num() > 64 || !OptionalIntegers(Modifier, {TEXT("priority")}, MIN_int32, MAX_int32) || !bApplies ||
			(bShared && !Applies)) return P.Add(TEXT("invalid_modifier"), Where, bApplies ? FString() : FString(TEXT("applies")));
		TSet<FString> Keys;
		const auto& Ops = Arr(Modifier, TEXT("ops"));
		for (int32 I = 0; I < Ops.Num(); ++I)
		{
			const FString At = Where + FString::Printf(TEXT(".ops[%d]"), I);
			if (!AsRow(Ops[I]) || !CheckOperation(P, *AsRow(Ops[I]), At)) return P.Add(TEXT("invalid_modifier"), At);
			const FString Key = Str(*AsRow(Ops[I]), TEXT("key"));
			if (!Key.IsEmpty() && Keys.Contains(Key)) return P.Add(TEXT("duplicate_operation"), At, Key);
			Keys.Add(Key);
		}
		return true;
	}

	static void FitNode(FRow& N);

	static bool Waits(const FRow& N)
	{
		const FString Type = Str(N, TEXT("type"));
		return Type == TEXT("wait") || Type == TEXT("group") || HasBeat(N) || Arr(N, TEXT("children")).ContainsByPredicate([](const FValue& V) { return AsRow(V) && Waits(*AsRow(V)); });
	}

	struct FCompiler
	{
		FESGContext& C;
		const FRow& Def;
		FCompiled& Out;
		FProblems& P;
		FNode Root;
		FList Rules;
		/** Nodes that all selectors together may visit. */
		int32 Budget = 16384;
		bool bKeyed = false;
		FRow Stats;

		FRow& Info(const FString& Modifier) { return Ensure(Ensure(*Out.Report, TEXT("provenance")), Modifier); }
		void Note(const TCHAR* Code, const FString& Modifier, const FString& Key, const FString& Detail)
		{
			auto Notes = Arr(*Out.Report, TEXT("notes"));
			if (Notes.Num() >= 64) return;
			auto Row = MakeShared<FRow>();
			Row->SetStringField(TEXT("code"), Code);
			Row->SetStringField(TEXT("modifier"), Modifier);
			if (!Key.IsEmpty()) Row->SetStringField(TEXT("operation"), Key);
			if (!Detail.IsEmpty()) Row->SetStringField(TEXT("detail"), Detail);
			Notes.Add(MakeShared<FJsonValueObject>(Row));
			Out.Report->SetArrayField(TEXT("notes"), Notes);
		}
		void Record(const FString& Modifier, const FString& Where, const FString& Field, const FFold& Fold)
		{
			auto Folds = Arr(*Out.Report, TEXT("folds"));
			if (Folds.Num() >= 64) return;
			auto Row = MakeShared<FRow>();
			Row->SetStringField(TEXT("modifier"), Modifier);
			Row->SetStringField(TEXT("path"), Where);
			Row->SetStringField(TEXT("field"), Field);
			Row->SetNumberField(TEXT("before"), Fold.Before);
			Row->SetNumberField(TEXT("after"), Fold.After);
			if (Fold.Clamp) Row->SetStringField(TEXT("clamped"), Fold.Clamp);
			if (Fold.bRounded) Row->SetBoolField(TEXT("rounded"), true);
			Folds.Add(MakeShared<FJsonValueObject>(Row));
			Out.Report->SetArrayField(TEXT("folds"), Folds);
		}

		/** An edit of a value that nobody knows yet: what will be done to it instead of before and after. */
		void RecordLater(const FString& Modifier, const FString& Where, const FString& Field, const FRow& Op, int64 Stacks)
		{
			auto Folds = Arr(*Out.Report, TEXT("folds"));
			if (Folds.Num() >= 64) return;
			auto Row = MakeShared<FRow>();
			Row->SetStringField(TEXT("modifier"), Modifier);
			Row->SetStringField(TEXT("path"), Where);
			Row->SetStringField(TEXT("field"), Field);
			Row->SetBoolField(TEXT("later"), true);
			Row->SetStringField(TEXT("mode"), Str(Op, TEXT("mode"), TEXT("add")));
			Row->SetNumberField(TEXT("stacks"), Stacks);
			for (const TCHAR* Part : {TEXT("value"), TEXT("min"), TEXT("max"), TEXT("round")}) if (const auto V = Op.TryGetField(Part)) Row->SetField(Part, V);
			Folds.Add(MakeShared<FJsonValueObject>(Row));
			Out.Report->SetArrayField(TEXT("folds"), Folds);
		}
		/** A global value met its own limit after all edits. Everybody who moved it there is told. */
		void RecordLimit(const FString& Stat, const FFold& Fold)
		{
			auto Folds = Arr(*Out.Report, TEXT("folds"));
			int32 Last = INDEX_NONE;
			for (int32 I = 0; I < Folds.Num(); ++I)
			{
				if (Str(*AsRow(Folds[I]), TEXT("path")) != TEXT("stats") || Str(*AsRow(Folds[I]), TEXT("field")) != Stat) continue;
				Last = I;
				if (Fold.Clamp) Folds[I]->AsObject()->SetStringField(TEXT("clamped"), Fold.Clamp);
			}
			if (Last == INDEX_NONE) return;
			Folds[Last]->AsObject()->SetNumberField(TEXT("after"), Fold.After);
			if (Fold.bRounded) Folds[Last]->AsObject()->SetBoolField(TEXT("rounded"), true);
		}

		// Freeze matches before editing so a modifier never selects its own insertion.
		bool Locate(FRow& N, const FRow& Filter, TArray<FHit>& Found, int32 Depth, const FPlace& At, TSet<FString> Path = {})
		{
			if (Depth > 16 || --Budget < 0) return P.Add(TEXT("compiler_budget"), At.Base);
			if (!IdList(N, TEXT("tags"))) return P.Add(TEXT("invalid_graph"), At.Base, TEXT("tags"));
			const FString Address = At.Address(N);
			for (const auto& Tag : Arr(N, TEXT("tags"))) Path.Add(Tag->AsString());
			if (Selects(N, Filter, Address, Path)) Found.Add(FHit{&N, Address});
			for (const auto& V : Arr(N, TEXT("children")))
			{
				if (!AsRow(V)) return P.Add(TEXT("invalid_edit"), Address, TEXT("children"));
				if (!Locate(*V->AsObject(), Filter, Found, Depth + 1, At.Below(N, *AsRow(V)), Path)) return false;
			}
			return true;
		}
		bool LocateAll(const FRow& Filter, TArray<FHit>& Found)
		{
			if (!ValidSelector(Filter, P.bStrict)) return P.Add(TEXT("invalid_edit"), TEXT("target"));
			if (!Locate(*Root, Filter, Found, 0, FPlace{TEXT("root")})) return false;
			for (const auto& V : Rules)
				if (!Locate(Ensure(*V->AsObject(), TEXT("node")), Filter, Found, 0, FPlace{RuleKey(*AsRow(V))})) return false;
			return true;
		}
		// Any selector of a list may match another node. All of them have to match something.
		bool Applies(const FRow& Modifier, bool& bApplies)
		{
			bApplies = true;
			const auto V = Modifier.TryGetField(TEXT("applies"));
			if (!V) return true;
			for (const auto& Part : V->Type == EJson::Array ? V->AsArray() : FList{V})
			{
				TArray<FHit> Found;
				if (!AsRow(Part)) return P.Add(TEXT("invalid_modifier"), TEXT("applies"));
				if (!LocateAll(*AsRow(Part), Found)) return false;
				if (Found.IsEmpty()) { bApplies = false; return true; }
			}
			return true;
		}

		/** What hangs on the edge from the parent: the edge itself, weight, gate and continuation. */
		static void TakeEdge(const FRow& From, FRow& To, FRow* Inner)
		{
			for (const TCHAR* Field : {TEXT("weight"), TEXT("on")})
				if (From.HasField(Field) && !To.HasField(Field)) To.SetField(Field, From.TryGetField(Field));
			if (Inner) Inner->RemoveField(TEXT("on"));
			const auto Gate = GateOf(From), Own = GateOf(To);
			// A replacement may bring a condition of its own. A wrapper that has one keeps both, because the original is in it.
			if (!Gate || (Own && !Inner)) return;
			// The condition for the way to a branch is another one than the question that the branch asks.
			const TCHAR* Place = Str(To, TEXT("type")) == TEXT("branch") ? TEXT("$gate") : TEXT("when");
			if (Own) To.SetArrayField(Place, {Own, Gate});
			else To.SetField(Place, Gate);
			if (Inner) Inner->RemoveField(Str(From, TEXT("type")) == TEXT("branch") ? TEXT("$gate") : TEXT("when"));
		}

		bool Edit(const FHit& Hit, const FRow& Op, const FString& Kind, int64 Stacks, const FString& Origin, const FString& Modifier)
		{
			FRow& N = *Hit.Node;
			const FString Type = Str(N, TEXT("type"));
			auto Insert = Clone(*Obj(Op, TEXT("node")));
			auto Bad = [&](const TCHAR* Detail) { return P.Add(TEXT("invalid_edit"), Hit.Address, Detail); };
			if (!FoldInsertion(*Insert, Stacks)) return Bad(TEXT("stack value"));
			if (bKeyed) Insert->SetStringField(TEXT("$insertion"), Origin);
			if (Kind == TEXT("child") || Kind == TEXT("entry"))
			{
				if (Type == TEXT("branch") || Type == TEXT("periodic")) return Bad(TEXT("both arms are taken"));
				if ((Type == TEXT("weighted") || Type == TEXT("cycle")) != (Kind == TEXT("entry"))) return Bad(TEXT("unsupported node"));
				FList List = Arr(N, TEXT("children"));
				// Two upgrades may bring the same thing. It is not twice as likely then.
				if (Bool(Op, TEXT("once")) && List.ContainsByPredicate([&](const FValue& V) { return EdgeOf(*AsRow(V)) == EdgeOf(*Insert); })) return true;
				List.Add(MakeShared<FJsonValueObject>(Insert));
				N.SetArrayField(TEXT("children"), List);
				return true;
			}
			if (bKeyed)
			{
				if (Insert->HasField(TEXT("edge")) && EdgeOf(*Insert) != EdgeOf(N)) return Bad(TEXT("edge"));
				Insert->SetStringField(TEXT("edge"), EdgeOf(N));
				if (Bool(N, TEXT("$original"))) Insert->SetBoolField(TEXT("$original"), true);
			}
			else if (N.HasField(TEXT("edge")) && !Insert->HasField(TEXT("edge"))) Insert->SetField(TEXT("edge"), N.TryGetField(TEXT("edge")));
			if (Kind == TEXT("wrap"))
			{
				auto Original = Clone(N);
				if (bKeyed) Original->SetBoolField(TEXT("$original"), true);
				TakeEdge(N, *Insert, &Original.Get());
				if (PutOriginal(*Insert, *Original) != 1) return Bad(TEXT("one $wrapped"));
				N.Values = MoveTemp(Insert->Values);
				return true;
			}
			TakeEdge(N, *Insert, nullptr);
			const auto* Params = Obj(N, TEXT("params"));
			for (const auto& V : Arr(Op, TEXT("inherit")))
			{
				const FString Field = V->AsString();
				if (Field == TEXT("do")) return Bad(TEXT("inherit"));
				if (!Params || !Params->HasField(Field)) continue;
				auto& Next = Ensure(*Insert, TEXT("params"));
				if (!Next.HasField(Field)) Next.SetField(Field, Clone(Params->TryGetField(Field)));
			}
			FString Lost;
			for (const TCHAR* Field : {TEXT("children"), TEXT("event"), TEXT("outputs"), TEXT("tags"), TEXT("carry"), TEXT("point_from")})
			{
				if (!N.HasField(Field)) continue;
				const bool bKeep = Arr(Op, TEXT("keep")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == Field; });
				if (bKeep && FCString::Strcmp(Field, TEXT("children")) == 0)
				{
					FList List = Arr(*Insert, Field);
					List.Append(Arr(N, Field));
					Insert->SetArrayField(Field, List);
				}
				else if (bKeep && !Insert->HasField(Field)) Insert->SetField(Field, Clone(N.TryGetField(Field)));
				else if (!Insert->HasField(Field)) Lost += (Lost.IsEmpty() ? TEXT("") : TEXT(" ")) + FString(Field);
			}
			if (Arr(Op, TEXT("keep")).ContainsByPredicate([](const FValue& V) { return V->AsString() == TEXT("id"); })) Insert->SetStringField(TEXT("id"), Str(N, TEXT("id")));
			for (const auto& V : Arr(Op, TEXT("keep")))
				if (!FString(TEXT("|id|children|event|outputs|tags|carry|point_from|")).Contains(TEXT("|") + V->AsString() + TEXT("|"), ESearchCase::CaseSensitive)) return Bad(TEXT("keep"));
			if (!Lost.IsEmpty()) Note(TEXT("replacement_drops"), Modifier, Str(Op, TEXT("key")), Hit.Address + TEXT(": ") + Lost);
			N.Values = MoveTemp(Insert->Values);
			return true;
		}

		/** One if the number was there, zero if the node has no such field, minus one for a mistake. */
		int32 EditField(const FHit& Hit, const FRow& Op, int64 Stacks, const FString& Modifier)
		{
			TArray<FString> Parts;
			const FString Path = Str(Op, TEXT("field"), TEXT("amount"));
			Path.ParseIntoArray(Parts, TEXT("."), false);
			if (Parts.IsEmpty() || Parts.Num() > 8) return -1;
			const auto* Look = Obj(*Hit.Node, TEXT("params"));
			for (int32 I = 0; I < Parts.Num(); ++I)
			{
				if (!Id(Parts[I])) return -1;
				if (!Look || !Look->HasField(Parts[I])) return 0;
				if (I + 1 < Parts.Num()) Look = Obj(*Look, Parts[I]);
			}
			FRow* Params = &Ensure(*Hit.Node, TEXT("params"));
			for (int32 I = 0; I + 1 < Parts.Num(); ++I) Params = &Ensure(*Params, Parts[I]);
			const FString& Field = Parts.Last();
			const bool bSet = Str(Op, TEXT("mode"), TEXT("add")) == TEXT("set");
			FString Name;
			// "$input:n" means the same as {"input":"n"}, but only the second one has room for an edit.
			if (const auto Longer = bSet ? nullptr : ReferenceOf(Str(*Params, Field))) Params->SetObjectField(Field, Longer);
			if (const auto* Ref = Obj(*Params, Field); Ref && RefOf(*Ref, Name) != ERef::None && !bSet)
			{
				if (!FoldRef(Op, Stacks, Ensure(*Params, Field))) return -1;
				RecordLater(Modifier, Hit.Address, Path, Op, Stacks);
				return 1;
			}
			FFold Fold;
			if (Params->HasTypedField<EJson::Number>(Field)) Fold.Before = Num(*Params, Field);
			else if (!bSet || (Obj(*Params, Field) && RefOf(*Obj(*Params, Field), Name) == ERef::None) || Params->HasTypedField<EJson::Array>(Field) || Params->HasTypedField<EJson::Boolean>(Field)) return -1;
			if (!FoldNumber(Op, Stacks, Fold)) return -1;
			Params->SetNumberField(Field, Fold.After);
			Hit.Node->SetBoolField(TEXT("$fit"), true);
			Record(Modifier, Hit.Address, Path, Fold);
			return 1;
		}

		bool Apply(const FRow& Op, int64 Stacks, const FString& From)
		{
			const FString Kind = Str(Op, TEXT("op")), Key = Str(Op, TEXT("key"));
			const bool bStat = Kind == TEXT("stat");
			const TCHAR* Code = bStat ? TEXT("invalid_stat") : TEXT("invalid_edit");
			TGuardValue<FString> By(P.Modifier, From), With(P.Operation, Key.IsEmpty() ? Kind : Key);
			const auto* Target = Obj(Op, TEXT("target"));
			TArray<FHit> Matches;
			if (!Target) return P.Add(Code, TEXT("target"));
			if (!ValidSelector(*Target, P.bStrict)) return P.Add(Code, TEXT("target"), TEXT("selector"));
			if (!LocateAll(*Target, Matches)) return false;
			const FString Mode = Str(Op, TEXT("match"), TEXT("all"));
			if (Mode != TEXT("all") && Mode != TEXT("first") && Mode != TEXT("exact")) return P.Add(Code, TEXT("match"));
			if (Mode == TEXT("exact") && Matches.Num() != 1)
			{
				// The step may belong to an upgrade that this player does not have, or two of them brought one each.
				if (Matches.IsEmpty() || !P.bAlone) P.Missed = From;
				return P.Add(Code, TEXT("match"), Matches.IsEmpty() ? TEXT("exact match found nothing") : TEXT("exact match found several"));
			}
			if (Mode == TEXT("first") && Matches.Num() > 1) Matches.SetNum(1);
			// The inner one of two nested matches comes first. What goes around it takes it along as it is then.
			if (Kind == TEXT("wrap") || Kind == TEXT("replace")) Algo::Reverse(Matches);
			int32 Done = 0;
			if (bStat)
			{
				for (const auto& Hit : Matches)
				{
					const int32 Result = EditField(Hit, Op, Stacks, From);
					// Another upgrade may have put a step there that has no such number.
					if (!Result && Mode == TEXT("exact") && !P.bAlone) P.Missed = From;
					if (Result < 0 || (!Result && Mode == TEXT("exact"))) return P.Add(Code, Hit.Address, Str(Op, TEXT("field"), TEXT("amount")));
					Done += Result;
				}
				if (Matches.Num() && !Done && P.bAlone) return P.Add(Code, Matches[0].Address, Str(Op, TEXT("field"), TEXT("amount")));
			}
			else if (Kind == TEXT("weight"))
			{
				double Weight = 0;
				if (!Op.HasField(TEXT("value")) || !FormulaOf(Op, TEXT("value"), Stacks, 0, Weight) || Weight < 0 || Weight > MAX_int32 || FMath::Frac(Weight) != 0) return P.Add(Code, TEXT("value"));
				for (const auto& Hit : Matches)
				{
					if (Str(*Hit.Node, TEXT("type")) != TEXT("weighted")) return P.Add(Code, Hit.Address, TEXT("only a weighted choice has weights"));
					for (const auto& V : Arr(*Hit.Node, TEXT("children")))
						if (EdgeOf(*AsRow(V)) == Str(Op, TEXT("entry")))
						{
							V->AsObject()->SetNumberField(TEXT("weight"), Weight);
							++Done;
						}
				}
				if (Mode == TEXT("exact") && !Done) return P.Add(Code, Matches[0].Address, Str(Op, TEXT("entry")));
			}
			else
			{
				const FString Named = Str(Op, TEXT("key"), Obj(Op, TEXT("node")) ? Str(*Obj(Op, TEXT("node")), TEXT("id")) : FString());
				if (!Obj(Op, TEXT("node")) || (bKeyed && !Id(Named))) return P.Add(Code, TEXT("node"));
				for (const auto& Hit : Matches) if (!Edit(Hit, Op, Kind, Stacks, From + TEXT("|") + Named, From)) return false;
				Done = Matches.Num();
			}
			auto& Row = Info(From);
			Row.SetNumberField(TEXT("matches"), Int(Row, TEXT("matches")) + Done);
			if (!Done) Note(TEXT("no_match"), From, P.Operation, Json(*Target));
			return true;
		}

		bool ApplyStat(const FRow& Op, int64 Stacks, const FString& From)
		{
			const FString Name = Str(Op, TEXT("stat"));
			TGuardValue<FString> By(P.Modifier, From), With(P.Operation, Str(Op, TEXT("key"), TEXT("stat")));
			if (!Obj(Stats, Name)) { Note(TEXT("no_match"), From, P.Operation, TEXT("stat ") + Name); return true; }
			auto& Stat = Ensure(Stats, Name);
			FFold Fold;
			Fold.Before = Num(Stat, TEXT("value"));
			if (!FoldNumber(Op, Stacks, Fold)) return P.Add(TEXT("invalid_stat"), TEXT("stats.") + Name);
			Stat.SetNumberField(TEXT("value"), Fold.After);
			Record(From, TEXT("stats"), Name, Fold);
			auto& Row = Info(From);
			Row.SetNumberField(TEXT("matches"), Int(Row, TEXT("matches")) + 1);
			return true;
		}

		bool AddRule(const FRow& Op, int64 Stacks, const FString& From)
		{
			TGuardValue<FString> By(P.Modifier, From), With(P.Operation, Str(Op, TEXT("key")));
			double Frequency = 0, Chance = 0, Factor = 0, Cooldown = 0;
			const FString Kind = Str(Op, TEXT("scope"));
			if (!Obj(Op, TEXT("node")) || !Id(Str(Op, TEXT("key"))) || !Id(Str(Op, TEXT("event"))) ||
				!FormulaOf(Op, TEXT("frequency"), Stacks, 1., Frequency) || FMath::Frac(Frequency) != 0 || (!Obj(Op, TEXT("frequency")) && Frequency < 1) ||
				!FormulaOf(Op, TEXT("chance"), Stacks, 1., Chance) || Chance < 0 || !FormulaOf(Op, TEXT("factor"), Stacks, 1., Factor) || Factor < 0 || Factor > 64 ||
				!FormulaOf(Op, TEXT("cooldown"), Stacks, 0., Cooldown) || FMath::Frac(Cooldown) != 0 || (!Obj(Op, TEXT("cooldown")) && Cooldown < 0) || Cooldown > MAX_int32 ||
				!OptionalIds(Op, {TEXT("source"), TEXT("slot"), TEXT("scope"), TEXT("memory_key")}) || !IdList(Op, TEXT("path_tags")) || !OptionalFields(Op, EJson::Boolean, {TEXT("defer")}) ||
				(!Kind.IsEmpty() && Kind != TEXT("owner") && Kind != TEXT("activation") && !SharedScope(Kind)) || !OptionalIntegers(Op, {TEXT("generation")}, 0, 4) || Rules.Num() >= 32) return P.Add(TEXT("invalid_reaction"), From);
			auto Rule = Clone(Op);
			if (!FoldInsertion(Ensure(*Rule, TEXT("node")), Stacks)) return P.Add(TEXT("invalid_reaction"), From, TEXT("stack value"));
			Rule->SetNumberField(TEXT("frequency"), FMath::Max(1., Frequency));
			Rule->SetNumberField(TEXT("chance"), Chance);
			Rule->SetNumberField(TEXT("factor"), Factor);
			if (Rule->HasField(TEXT("cooldown"))) Rule->SetNumberField(TEXT("cooldown"), FMath::Max(0., Cooldown));
			Rule->SetStringField(TEXT("modifier"), From);
			if (Obj(Op, TEXT("frequency")) && Frequency < 1)
			{
				FFold Fold;
				Fold.Before = Frequency;
				Fold.After = 1;
				Fold.Clamp = TEXT("min");
				Record(From, RuleKey(*Rule), TEXT("frequency"), Fold);
			}
			auto& Row = Info(From);
			Row.SetNumberField(TEXT("matches"), Int(Row, TEXT("matches")) + 1);
			Rules.Add(MakeShared<FJsonValueObject>(Rule));
			return true;
		}

		/** Replace {"stat":...} by its final number, in the unit that the place expects. */
		bool FoldStats(FValue& V, const FString& Unit, const FString& Where, int32 Depth = 0)
		{
			if (!V || Depth > 48) return true;
			if (V->Type == EJson::Array)
			{
				FList Items = V->AsArray();
				for (auto& Item : Items) if (!FoldStats(Item, {}, Where, Depth + 1)) return false;
				V = MakeShared<FJsonValueArray>(MoveTemp(Items));
				return true;
			}
			if (V->Type != EJson::Object) return true;
			auto& Row = *V->AsObject();
			FString Name;
			const ERef Kind = RefOf(Row, Name);
			if (Kind == ERef::None)
			{
				for (auto& Pair : Row.Values) if (!FoldStats(Pair.Value, {}, Where + TEXT(".") + Pair.Key, Depth + 1)) return false;
				return true;
			}
			if (Kind == ERef::Stat && !Obj(Def, TEXT("stats"))) return true; // No global values here, so this is data.
			const auto* Declared = Kind == ERef::Stat ? Obj(Stats, Name) : nullptr;
			if (Kind == ERef::Input || Kind == ERef::Sample)
				if (const auto* Ports = Obj(Def, Kind == ERef::Input ? TEXT("inputs") : TEXT("samples"))) Declared = Obj(*Ports, Name);
			if (Kind == ERef::Stat && !Declared)
			{
				const auto Default = Row.TryGetField(TEXT("default"));
				if (!Default || Default->Type != EJson::Number) return P.Add(TEXT("unknown_stat"), Where, Name);
				V = Default;
				return true;
			}
			if (!Declared || (Kind != ERef::Stat && Kind != ERef::Input && Kind != ERef::Sample)) return true;
			const FString From = Str(*Declared, TEXT("unit")), To = Str(Row, TEXT("unit"), Unit);
			if (!Unit.IsEmpty() && To != Unit) return P.Add(TEXT("unit_mismatch"), Where, Name);
			const double Scale = To.IsEmpty() && Unit.IsEmpty() && !Row.HasField(TEXT("unit")) ? 1. : UnitFactor(Def, From, To);
			if (!Scale) return P.Add(TEXT("unit_mismatch"), Where, From + TEXT(" to ") + To);
			if (Kind != ERef::Stat)
			{
				if (Scale == 1) return true;
				Row.SetNumberField(TEXT("times"), Num(Row, TEXT("times"), 1.) * Scale);
				Row.SetStringField(TEXT("unit"), To);
				return true;
			}
			FValue Result;
			if (!ApplyRef(Row, MakeShared<FJsonValueNumber>(Num(*Declared, TEXT("value")) * Scale), Result)) return P.Add(TEXT("invalid_stat"), Where, Name);
			V = Result;
			return true;
		}
		bool FoldGraph(FRow& N, const FString& Where)
		{
			if (Obj(N, TEXT("params")))
			{
				const auto* Inputs = Obj(N, TEXT("inputs"));
				for (auto& Pair : Ensure(N, TEXT("params")).Values)
				{
					const auto* Port = Inputs ? Obj(*Inputs, FString(*Pair.Key)) : nullptr;
					if (!FoldStats(Pair.Value, Port ? Str(*Port, TEXT("unit")) : FString(), Where + TEXT(".") + Pair.Key)) return false;
				}
			}
			for (const TCHAR* Field : {TEXT("when"), TEXT("$gate")}) if (auto* When = N.Values.Find(Field); When && !FoldStats(*When, {}, Where + TEXT(".when"))) return false;
			for (const auto& V : Arr(N, TEXT("children"))) if (AsRow(V) && !FoldGraph(*V->AsObject(), Where + TEXT("|") + EdgeOf(*AsRow(V)))) return false;
			return true;
		}

		/** What a step may be made of, wherever it stands. */
		static bool IsStep(FProblems& P, const FRow& N, const FString& Where)
		{
			const FString Type = Str(N, TEXT("type"));
			for (const TCHAR* Known : {TEXT("action"), TEXT("wait"), TEXT("sequence"), TEXT("repeat"), TEXT("signal"), TEXT("group"), TEXT("each"), TEXT("stop")}) if (Type == Known) return KnownFields(P, N, Where);
			return IsChoice(Type) ? KnownFields(P, N, Where) : P.Add(TEXT("invalid_graph"), Where, TEXT("type"));
		}
		static bool KnownFields(FProblems& P, const FRow& N, const FString& Where)
		{
			return P.Known(N, Where, {TEXT("id"), TEXT("type"), TEXT("edge"), TEXT("tags"), TEXT("when"), TEXT("weight"), TEXT("children"), TEXT("event"), TEXT("on"), TEXT("params"), TEXT("inputs"), TEXT("outputs"), TEXT("provider"),
				TEXT("shared"), TEXT("point_from"), TEXT("outcome"), TEXT("continues"), TEXT("try"), TEXT("kind"), TEXT("carry"), TEXT("opaque"), TEXT("fallback"), TEXT("scope"), TEXT("memory_key"), TEXT("answer"), TEXT("version"),
				TEXT("thread"), TEXT("reads"), TEXT("work"), TEXT("$insertion"), TEXT("$original"), TEXT("$gate")});
		}

		bool CheckGraph(const FRow& N, const FString& Parent, const FRow* Above, const FPlace& At, int32 Depth, int32& Nodes, int32& Cost)
		{
			const FString Where = At.Address(N), Type = Str(N, TEXT("type"));
			auto Bad = [&](const TCHAR* Detail) { return P.Add(TEXT("invalid_graph"), Where, Detail); };
			if (Depth > 16) return Bad(TEXT("16 levels at most"));
			if (--Nodes < 0) return Bad(TEXT("256 nodes at most"));
			if (!Id(Str(N, TEXT("id"))) || !OptionalIds(N, {TEXT("edge"), TEXT("on"), TEXT("fallback"), TEXT("outcome"), TEXT("scope"), TEXT("memory_key"), TEXT("event")})) return Bad(TEXT("names"));
			if (!IsStep(P, N, Where)) return false;
			if (!OptionalFields(N, EJson::Array, {TEXT("children")}) || !IdList(N, TEXT("tags")) || !IdList(N, TEXT("continues")) || !IdList(N, TEXT("carry")) || !OptionalFields(N, EJson::Object, {TEXT("params"), TEXT("answer")}) ||
				!OptionalFields(N, EJson::Boolean, {TEXT("try"), TEXT("opaque")}) || !OptionalIntegers(N, {TEXT("weight")}, 0, MAX_int32)) return Bad(TEXT("types"));
			const auto Shared = N.TryGetField(TEXT("shared"));
			if (Shared && Shared->Type != EJson::Boolean && !Id(Str(N, TEXT("shared")))) return Bad(TEXT("shared"));
			const auto* Params = Obj(N, TEXT("params"));
			const auto& Children = Arr(N, TEXT("children"));
			const bool bAction = Type == TEXT("action"), bWait = Type == TEXT("wait"), bChoice = IsChoice(Type);
			if (bAction ? !ValidHandler(C, N) : P.bStrict && (N.HasField(TEXT("provider")) || N.HasField(TEXT("point_from")) || N.HasField(TEXT("try")) || N.HasField(TEXT("kind")) || N.HasField(TEXT("shared")))) return Bad(bAction ? TEXT("command or provider") : TEXT("fields of an action"));
			if (!bAction && !bWait && (N.HasField(TEXT("outcome")) || N.HasField(TEXT("continues")))) return Bad(TEXT("continuations"));
			if (N.HasField(TEXT("point_from")) && (!N.HasField(TEXT("event")) || !Id(Str(N, TEXT("point_from"))))) return Bad(TEXT("point_from"));
			if (N.HasField(TEXT("carry")) && !N.HasField(TEXT("event"))) return Bad(TEXT("carry"));
			if (!OneOf(N, TEXT("kind"), {TEXT("value"), TEXT("command"), TEXT("delivery")})) return Bad(TEXT("kind"));
			const bool bDelivery = Str(N, TEXT("kind")) == TEXT("delivery");
			if (bDelivery && (!Params || Str(*Params, TEXT("do")) != TEXT("rule_enqueue"))) return Bad(TEXT("a delivery uses rule_enqueue"));
			// The host plans on any thread. What needs the game thread is told after the commit.
			if (!OneOf(N, TEXT("thread"), {TEXT("any"), TEXT("game")}) || (Str(N, TEXT("thread")) == TEXT("game") && !bDelivery)) return Bad(TEXT("a step of the game thread is a delivery"));
			if (!IdList(N, TEXT("reads")) || !OptionalIntegers(N, {TEXT("work")}, 1, 64)) return Bad(TEXT("reads and work"));
			for (const auto& V : Arr(N, TEXT("reads"))) if (!IsFeatureLoaded(V->AsString())) return P.Add(TEXT("missing_provider"), Where, V->AsString());
			if (N.HasField(TEXT("answer")) && !bWait) return Bad(TEXT("answer"));
			const FString Kind = Str(N, TEXT("scope"));
			if (!Kind.IsEmpty() && ((Type != TEXT("cycle") && Type != TEXT("periodic")) || (Kind != TEXT("owner") && Kind != TEXT("activation") && !SharedScope(Kind)))) return Bad(TEXT("scope"));
			if (bAction)
			{
				auto Call = MakeShared<FRow>(*Params);
				// A message without a key of its own gets one at every visit.
				if (Str(*Call, TEXT("do")) == TEXT("rule_enqueue") && !Call->HasField(TEXT("delivery"))) Call->SetStringField(TEXT("delivery"), TEXT("$unique"));
				if (!P.Names(C, {MakeShared<FJsonValueObject>(Call)}, Where) || !P.Command(C, *Call, Where)) return false;
			}
			for (const TCHAR* When : {TEXT("when"), TEXT("$gate")}) if (!P.Condition(C, N.TryGetField(When), Where + TEXT(".when"))) return false;
			// A gate belongs to an edge. The arms of a branch already have their condition.
			if (P.bStrict && GateOf(N) && (Parent.IsEmpty() || Parent == TEXT("branch") || Parent == TEXT("periodic"))) return Bad(TEXT("when has no effect here"));
			if (N.HasField(TEXT("on")))
			{
				const FString On = Str(N, TEXT("on"));
				const bool bKnown = Above && ((Str(*Above, TEXT("type")) == TEXT("wait") && (On == TEXT("answered") || On == TEXT("timeout"))) ||
					(Str(*Above, TEXT("type")) == TEXT("group") && (On == TEXT("done") || On == TEXT("timeout"))) || (Bool(*Above, TEXT("try")) && (On == TEXT("done") || On == TEXT("refused"))) ||
					Arr(*Above, TEXT("continues")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == On; }));
				if (!bKnown) return Bad(TEXT("undeclared continuation"));
			}
			if (Type == TEXT("branch") && (!N.HasField(TEXT("when")) || Children.Num() != 2)) return Bad(TEXT("a branch has a condition and two arms"));
			if (Type == TEXT("periodic") && (!Params || !Positive(*Params, TEXT("frequency"), 0, MAX_int32) || Children.Num() != 2)) return Bad(TEXT("a periodic node has a frequency and two arms"));
			if (Type == TEXT("signal") && (!N.HasField(TEXT("event")) || Children.Num())) return Bad(TEXT("a signal only has an event"));
			if (Type == TEXT("stop") && (Children.Num() || N.HasField(TEXT("event")) || (Params && (!P.Known(*Params, Where, {TEXT("of")}) || !OptionalIds(*Params, {TEXT("of")}))))) return Bad(TEXT("a stop only names what it ends"));
			int64 Turns = 1;
			FString Name;
			if (Type == TEXT("repeat"))
			{
				const auto* Ref = Params ? Obj(*Params, TEXT("times")) : nullptr;
				const bool bLater = Ref && RefOf(*Ref, Name) != ERef::None && MostOf(*Ref) >= 1, bBeat = HasBeat(N), bTimes = Params && Params->HasField(TEXT("times"));
				const int64 Most = bBeat ? 1024 : 64;
				if (!Params || !P.Known(*Params, Where, {TEXT("times"), TEXT("every"), TEXT("ms"), TEXT("held")}) || (bTimes && !bLater && (Ref || !Whole(Params->TryGetField(TEXT("times")), 0, Most, false, false))) || (bLater && MostOf(*Ref) > Most)) return Bad(TEXT("times"));
				if (!OptionalFields(*Params, EJson::Boolean, {TEXT("held")}) || (!bBeat && (!bTimes || Params->HasField(TEXT("ms")) || Params->HasField(TEXT("held"))))) return Bad(TEXT("times, or every with times or ms"));
				if (bBeat)
				{
					// It rests before each turn, and each one is a plan of its own. So one turn is what the pulse has to hold.
					for (const TCHAR* Time : {TEXT("every"), TEXT("ms")}) if (!Whole(Params->TryGetField(Time), FCString::Strcmp(Time, TEXT("ms")) == 0 ? 0 : 1, MAX_int32)) return Bad(Time);
					const double Beat = Num(*Params, TEXT("every")), Length = Num(*Params, TEXT("ms"));
					if ((bTimes && Params->HasField(TEXT("ms"))) || (Beat && Length / Beat >= 1025)) return Bad(TEXT("either times or ms, and 1024 turns at most"));
				}
				// A count that is only known later needs a maximum, so its work can be reserved.
				else Turns = bLater ? int64(MostOf(*Ref)) : Int(*Params, TEXT("times"));
			}
			if (Type == TEXT("each"))
			{
				Turns = Params ? Positive(*Params, TEXT("limit"), 16, 64) : 0;
				const auto Set = Params ? Params->TryGetField(TEXT("set")) : FValue();
				const bool bSet = Set && ((Set->Type == EJson::String && (Id(Set->AsString()) || TokenOf(Set->AsString(), Name) != ERef::None)) || (AsRow(Set) && RefOf(*AsRow(Set), Name) != ERef::None));
				if (!Turns || !bSet || !P.Known(*Params, Where, {TEXT("set"), TEXT("limit"), TEXT("once"), TEXT("skip_direct")}) || !OptionalIds(*Params, {TEXT("once")}) || !OptionalFields(*Params, EJson::Boolean, {TEXT("skip_direct")})) return Bad(TEXT("set"));
			}
			if (bWait)
			{
				const bool bSlot = Params && Params->HasField(TEXT("slot"));
				const auto* Ref = Params ? Obj(*Params, TEXT("ms")) : nullptr;
				const bool bTime = !Params || Whole(Params->TryGetField(TEXT("ms")), 1, MAX_int32) || (Ref && RefOf(*Ref, Name) != ERef::None);
				if (!Params || !bTime || !P.Known(*Params, Where, {TEXT("ms"), TEXT("slot"), TEXT("provider"), TEXT("result")}) || (!bSlot && !Params->HasField(TEXT("ms"))) || !OptionalIds(*Params, {TEXT("slot"), TEXT("provider"), TEXT("result")}) ||
					(!bSlot && (Params->HasField(TEXT("provider")) || Params->HasField(TEXT("result")) || N.HasField(TEXT("answer")))) || (N.HasField(TEXT("answer")) && !Params->HasField(TEXT("result")))) return Bad(TEXT("ms or slot"));
			}
			if (Type == TEXT("group"))
			{
				const auto* Ref = Params ? Obj(*Params, TEXT("ms")) : nullptr;
				if (Params && (!P.Known(*Params, Where, {TEXT("mode"), TEXT("ms")}) || !OneOf(*Params, TEXT("mode"), {TEXT("independent"), TEXT("atomic")}) ||
					!(Ref ? RefOf(*Ref, Name) != ERef::None : Whole(Params->TryGetField(TEXT("ms")), 1, MAX_int32)))) return Bad(TEXT("mode or ms"));
				const bool bAtomic = Params && Str(*Params, TEXT("mode")) == TEXT("atomic");
				int32 Members = 0;
				for (const auto& V : Children)
				{
					const auto* Child = AsRow(V);
					if (!Child || Child->HasField(TEXT("on"))) continue;
					++Members;
					// All answers come first and all commands together at the end. A second wait would break that.
					const bool bWaits = Str(*Child, TEXT("type")) == TEXT("wait");
					for (const auto& Inner : Arr(*Child, TEXT("children"))) if (bAtomic && bWaits && AsRow(Inner) && (Waits(*AsRow(Inner)) || Str(*AsRow(Inner), TEXT("on")) == TEXT("timeout"))) return Bad(TEXT("an atomic member waits only as its first step"));
					if (bAtomic && !bWaits && Waits(*Child)) return Bad(TEXT("an atomic member waits only as its first step"));
				}
				if (!Members) return Bad(TEXT("no members"));
			}
			if (N.HasField(TEXT("fallback")) && ((Type != TEXT("weighted") && Type != TEXT("cycle")) || !Children.ContainsByPredicate([&](const FValue& V) { return AsRow(V) && EdgeOf(*AsRow(V)) == Str(N, TEXT("fallback")); }))) return Bad(TEXT("fallback"));
			TSet<FString> Seen;
			TMap<FString, int32> Slots;
			int32 Plain = 0, Most = 0;
			int64 Total = 0;
			for (const auto& V : Children)
			{
				const auto* Child = AsRow(V);
				int32 ChildCost = 0;
				if (!Child) return Bad(TEXT("children"));
				const FPlace Below = At.Below(N, *Child);
				if (!CheckGraph(*Child, Type, &N, Below, Depth + 1, Nodes, ChildCost)) return false;
				// Two upgrades may add a step or an entry of the same name, because their addresses differ.
				const FString Address = Below.Address(*Child);
				if (Seen.Contains(Address)) return P.Add(TEXT("invalid_graph"), Address, TEXT("two nodes with one address"));
				Seen.Add(Address);
				if (Str(N, TEXT("fallback")) != EdgeOf(*Child)) Total += Int(*Child, TEXT("weight"), 1);
				if (bChoice) Most = FMath::Max(Most, ChildCost);
				else if (Child->HasField(TEXT("on"))) Slots.FindOrAdd(Str(*Child, TEXT("on"))) += ChildCost;
				else Plain += ChildCost;
			}
			// Continuations exclude each other.
			for (const auto& Pair : Slots) Most = FMath::Max(Most, Pair.Value);
			if ((!bAction && !bWait && Type != TEXT("signal") && Type != TEXT("stop") && Children.IsEmpty()) || (Type == TEXT("weighted") && ((!Total && !N.HasField(TEXT("fallback"))) || Total > MAX_int32))) return Bad(Type == TEXT("weighted") && Children.Num() ? TEXT("weights") : TEXT("no children"));
			const int64 Own = Int(N, TEXT("work"), 1);
			if (Own + Turns * (Plain + Most) > 192) return Bad(TEXT("192 visits at most"));
			Cost = int32(Own + Turns * (Plain + Most));
			return true;
		}

		void PinHandlers(FRow& Handlers, const FRow& N)
		{
			if (Str(N, TEXT("type")) == TEXT("action"))
			{
				const FString Key = HandlerKey(*Obj(N, TEXT("params")));
				Handlers.SetStringField(Key, HandlerOwner(C, Key));
			}
			for (const auto& Child : Arr(N, TEXT("children"))) PinHandlers(Handlers, *AsRow(Child));
		}
		void PinSteps(FRow& Handlers, const FList& Steps)
		{
			for (const auto& V : Steps)
			{
				const auto& Step = *AsRow(V);
				if (Step.HasField(TEXT("when")) && !Step.HasField(TEXT("do"))) { PinSteps(Handlers, Arr(Step, TEXT("then"))); PinSteps(Handlers, Arr(Step, TEXT("else"))); continue; }
				Handlers.SetStringField(HandlerKey(Step), HandlerOwner(C, HandlerKey(Step)));
			}
		}

		struct FEmitter { FSignal Signal; const FRow* Node; };
		void Emitters(const FRow& N, const FPlace& At, TSet<FString> Path, TArray<FEmitter>& Out_, FPorts& Known)
		{
			for (const auto& Tag : Arr(N, TEXT("tags"))) Path.Add(Tag->AsString());
			if (const auto* Outputs = Obj(N, TEXT("outputs")))
				for (const auto& Pair : Outputs->Values) Known.Add(FString(*Pair.Key), PortText(*AsRow(Pair.Value)));
			if (const auto* Answer = Obj(N, TEXT("answer"))) Known.Add(Str(*Obj(N, TEXT("params")), TEXT("result")), PortText(*Answer));
			if (N.HasField(TEXT("event")))
			{
				FEmitter Row;
				Row.Signal.Name = Str(N, TEXT("event"));
				Row.Signal.Source = Str(N, TEXT("id"));
				Row.Signal.Address = At.Address(N);
				Row.Signal.Slot = EdgeOf(N);
				Row.Signal.Path = Path;
				Row.Node = &N;
				Out_.Add(MoveTemp(Row));
			}
			for (const auto& V : Arr(N, TEXT("children"))) Emitters(*AsRow(V), At.Below(N, *AsRow(V)), Path, Out_, Known);
		}

		/** A list of steps, and which samples exist when it runs. */
		bool CheckList(FRow& Handlers, const FRow& Row, const TCHAR* Field, const FPorts& Known, const FString& Where)
		{
			PinSteps(Handlers, Arr(Row, Field));
			for (const auto& Step : Arr(Row, Field)) for (const auto& Pair : AsRow(Step)->Values) if (!CheckNames(P, Pair.Value, Known, Where + Field + TEXT(".") + Pair.Key)) return false;
			return true;
		}
		bool CheckMoments(const FRow& Build, FRow& Handlers)
		{
			const FPorts AtStart = DefinitionPorts(Def, TEXT("start")), AtPulse = DefinitionPorts(Def, TEXT("start pulse")), AtFinish = DefinitionPorts(Def, TEXT("start finish"));
			for (const TCHAR* Field : {TEXT("permission"), TEXT("opening_costs"), TEXT("reserve"), TEXT("on_cancel")}) if (!CheckList(Handlers, Build, Field, AtStart, FString())) return false;
			for (const TCHAR* Field : {TEXT("costs"), TEXT("target_costs")}) if (!CheckList(Handlers, Build, Field, AtPulse, FString())) return false;
			if (!CheckList(Handlers, Build, TEXT("on_finish"), AtFinish, FString())) return false;
			if (const auto* Burst = Obj(Build, TEXT("burst"))) for (const TCHAR* Field : {TEXT("reserve"), TEXT("release")}) if (!CheckList(Handlers, *Burst, Field, AtStart, TEXT("burst."))) return false;
			// The action that follows pays this price. It has other inputs and samples.
			if (const auto* Windows = Obj(Build, TEXT("follow_ups"))) for (const auto& Pair : Windows->Values) if (!CheckList(Handlers, *AsRow(Pair.Value), TEXT("costs"), {}, TEXT("follow_ups.") + FString(*Pair.Key) + TEXT("."))) return false;
			bool bGood = true;
			EachNumber(Build, [&](const FNumber& Number) { bGood = bGood && CheckNames(P, ValueAt(Build, Number.Path), AtStart, Number.Path); });
			if (!bGood || !CheckNames(P, Build.TryGetField(TEXT("target_question")), AtStart, TEXT("target_question"))) return false;
			if (const auto* Samples = Obj(Def, TEXT("samples")))
				for (const auto& Pair : Samples->Values)
				{
					// A question can build on what was sampled before it, not on its neighbours.
					const auto& Sampled = *AsRow(Pair.Value);
					if (!CheckNames(P, Sampled.TryGetField(TEXT("question")), Str(Sampled, TEXT("at"), TEXT("start")) == TEXT("start") ? DefinitionPorts(Def, FString()) : AtStart, TEXT("samples.") + FString(*Pair.Key) + TEXT(".question"))) return false;
				}
			if (const auto* Cues = Obj(Build, TEXT("cues")))
				for (const auto& Pair : Cues->Values)
					for (const TCHAR* Field : {TEXT("surface"), TEXT("magnitude")}) if (!CheckNames(P, AsRow(Pair.Value)->TryGetField(Field), AtStart, TEXT("cues.") + FString(*Pair.Key) + TEXT(".") + Field)) return false;
			return true;
		}

		bool Finish()
		{
			int32 Nodes = 256, Work = 0;
			const FPlace Top{TEXT("root")};
			static const TCHAR* InPulse = TEXT("start pulse target");
			if (!CheckGraph(*Root, FString(), nullptr, Top, 0, Nodes, Work) || !CheckFlow(P, *Root, Def, TEXT("root"), InPulse)) return false;
			auto& Build = *Out.Build;
			auto& Handlers = Ensure(Build, TEXT("handlers"));
			PinHandlers(Handlers, *Root);
			if (const auto* Otherwise = Obj(Build, TEXT("otherwise")))
			{
				int32 Cost = 0;
				if (!CheckGraph(*Otherwise, FString(), nullptr, FPlace{TEXT("otherwise")}, 0, Nodes, Cost) || !CheckFlow(P, *Otherwise, Def, TEXT("otherwise"), InPulse)) return false;
				PinHandlers(Handlers, *Otherwise);
			}
			TArray<FEmitter> All;
			FPorts Known;
			Emitters(*Root, Top, {}, All, Known);
			for (const auto& V : Rules) Emitters(*Obj(*AsRow(V), TEXT("node")), FPlace{RuleKey(*AsRow(V))}, {}, All, Known);
			if (const auto* Otherwise = Obj(Build, TEXT("otherwise"))) Emitters(*Otherwise, FPlace{TEXT("otherwise")}, {}, All, Known);
			for (const auto& V : Rules)
			{
				const auto& Rule = *AsRow(V);
				const auto& Reaction = *Obj(Rule, TEXT("node"));
				const FString Key = RuleKey(Rule);
				if (!P.Condition(C, Rule.TryGetField(TEXT("when")), Key + TEXT(".when"))) return false;
				TGuardValue<FString> By(P.Modifier, Str(Rule, TEXT("modifier"))), With(P.Operation, Str(Rule, TEXT("key")));
				int32 Cost = 0;
				FPorts Carried;
				bool bHeard = false, bLater = Bool(Rule, TEXT("defer"));
				// A report of the world brings the values that the definition declares for it.
				if (const auto* Signals = Obj(Def, TEXT("signals")))
					if (const auto* Ports = Obj(*Signals, Str(Rule, TEXT("event"))))
					{
						bHeard = bLater = true;
						for (const auto& Pair : Ports->Values) Carried.Add(FString(*Pair.Key), PortText(*AsRow(Pair.Value)));
					}
				for (auto& Emitter : All)
				{
					// Any depth will do here. The generation limit is checked when a signal arrives.
					Emitter.Signal.Generation = 0;
					if (!Hears(Build, Rule, Emitter.Signal)) continue;
					const FPorts Has = CarriedBy(*Emitter.Node, Known);
					if (!bHeard) Carried = Has;
					else for (auto It = Carried.CreateIterator(); It; ++It) if (Has.FindRef(It.Key()) != It.Value()) It.RemoveCurrent();
					bHeard = true;
				}
				// The filter may still be served by dynamic_emit, so this is a note and no mistake.
				if (!bHeard) Note(TEXT("no_source"), P.Modifier, P.Operation, Str(Rule, TEXT("event")));
				// What happens after the pulse no longer knows what was sampled for it.
				FPorts Heard = DefinitionPorts(Def, bLater ? TEXT("start") : TEXT("start pulse"));
				Heard.Append(Carried);
				if (!CheckNames(P, Rule.TryGetField(TEXT("when")), Heard, Key + TEXT(".when")) ||
					!CheckGraph(Reaction, FString(), nullptr, FPlace{Key}, 0, Nodes, Cost) || !CheckFlow(P, Reaction, Def, Key, bLater ? TEXT("start target") : InPulse, &Carried)) return P.Add(TEXT("invalid_reaction"), Key);
				PinHandlers(Handlers, Reaction);
			}
			if (!CheckMoments(Build, Handlers)) return false;
			Build.SetObjectField(TEXT("root"), Root);
			Build.SetArrayField(TEXT("rules"), Rules);
			Build.SetNumberField(TEXT("work"), Work);
			FReactionBounds Bounds{Build, {}};
			const auto Bound = Bounds.Root(1);
			auto& Row = Ensure(*Out.Report, TEXT("bound"));
			Row.SetNumberField(TEXT("visits"), Bound.Visits);
			Row.SetNumberField(TEXT("jobs"), Bound.Jobs);
			Row.SetStringField(TEXT("path"), Bound.Path);
			if (Json(Build).Len() > 262144) return P.Add(TEXT("build_too_large"), TEXT("definition"));
			return true;
		}
	};

	/** The finished numbers of a step that upgrades have changed: a time takes the nearest millisecond, a count loses its
	 * fraction, and none of them falls below what is possible. The ports of a command say so themselves. */
	static void FitNode(FRow& N)
	{
		const FString Type = Str(N, TEXT("type"));
		const bool bChanged = Bool(N, TEXT("$fit"));
		N.RemoveField(TEXT("$fit"));
		if (Obj(N, TEXT("params")) && (bChanged || Type == TEXT("action")))
		{
			auto& Params = Ensure(N, TEXT("params"));
			if (Type == TEXT("action")) FitInputs(N, Params);
			else
				for (const TCHAR* Field : {TEXT("times"), TEXT("frequency"), TEXT("limit"), TEXT("ms"), TEXT("every")})
				{
					if (!IsCount(Type, Field) || !Params.HasTypedField<EJson::Number>(Field)) continue;
					const FString Name = Field;
					const bool bTime = Name == TEXT("ms") || Name == TEXT("every"), bZero = Name == TEXT("times") || (Name == TEXT("ms") && Type == TEXT("repeat"));
					const double Value = Num(Params, Field), Even = FMath::Max(bZero ? 0. : 1., Rounded(Value, bTime ? TEXT("nearest") : TEXT("floor")));
					if (Even != Value) Params.SetNumberField(Field, Even);
				}
		}
		for (const auto& V : Arr(N, TEXT("children"))) if (AsRow(V)) FitNode(*V->AsObject());
	}

	static bool CompileOnce(FESGContext& C, const FRow& Definition, const FGrants& Grants, FCompiled& Out, FProblems& P)
	{
		if (!ValidDefinition(C, Definition, P)) return false;
		auto Expanded = Clone(Definition);
		if (!Obj(*Expanded, TEXT("root"))) return P.Add(TEXT("missing_entry"), TEXT("root"));
		if (!ExpandTemplates(C, *Expanded, P, Out.Uses)) return false;
		const auto& Def = *Expanded;
		auto Modifiers = Clone(Obj(Def, TEXT("modifiers")) ? *Obj(Def, TEXT("modifiers")) : FRow());
		for (const FString& Name : SortedKeys(*Modifiers))
		{
			const auto* Modifier = Obj(*Modifiers, Name);
			if (!Id(Name) || !Modifier || !Modifier->HasTypedField<EJson::Array>(TEXT("ops")) || !OptionalIntegers(*Modifier, {TEXT("priority")}, MIN_int32, MAX_int32)) return P.Add(TEXT("invalid_modifier"), TEXT("modifiers.") + Name);
			if (P.bStrict && !CheckModifier(C, *Modifier, TEXT("modifiers.") + Name, false, P)) return false;
		}
		// Shared modifiers serve every action that they apply to. One of the definition with the same name comes first.
		for (const auto& Pair : Grants)
		{
			if (Modifiers->HasField(Pair.Key)) continue;
			const auto* Shared = FindRow(C, TEXT("library"), TEXT("modifier|") + Pair.Key);
			if (!Shared || !Obj(*Shared, TEXT("body"))) continue;
			auto Part = MakeShared<FRow>();
			if (Obj(Def, TEXT("templates"))) Part->SetField(TEXT("templates"), Def.TryGetField(TEXT("templates")));
			Ensure(*Part, TEXT("modifiers")).SetObjectField(Pair.Key, Clone(*Obj(*Shared, TEXT("body"))));
			if (!ExpandTemplates(C, *Part, P, Out.Uses)) return false;
			Modifiers->SetField(Pair.Key, Obj(*Part, TEXT("modifiers"))->TryGetField(Pair.Key));
			Out.Uses.SetNumberField(TEXT("modifier|") + Pair.Key, Int(*Shared, TEXT("revision")));
		}
		struct FGrant { FString Name; int64 Layer, Priority, Stacks; const FRow* Body; };
		TArray<FGrant> List;
		FCompiler Work{C, Def, Out, P, Clone(*Obj(Def, TEXT("root")))};
		Work.bKeyed = Int(Def, TEXT("addressing"), 1) == 2;
		for (const auto& Pair : Grants)
		{
			const auto* Body = Obj(*Modifiers, Pair.Key);
			if (!Body || Pair.Value.Count <= 0) continue;
			Work.Info(Pair.Key).SetObjectField(TEXT("sources"), Clone(Pair.Value.Sources));
			if (Pair.Value.Count > 256) return P.Add(TEXT("stack_limit"), TEXT("modifiers.") + Pair.Key);
			List.Add(FGrant{Pair.Key, Pair.Value.Layer, Int(*Body, TEXT("priority")), Pair.Value.Count, Body});
		}
		List.Sort([](const FGrant& L, const FGrant& R)
		{
			if (L.Layer != R.Layer) return L.Layer < R.Layer;
			return L.Priority == R.Priority ? L.Name.Compare(R.Name, ESearchCase::CaseSensitive) < 0 : L.Priority < R.Priority;
		});
		if (const auto* Stats = Obj(Def, TEXT("stats")))
			for (const auto& Pair : Stats->Values)
				if (AsRow(Pair.Value)) Work.Stats.SetObjectField(Pair.Key, Clone(*AsRow(Pair.Value)));
				else Ensure(Work.Stats, FString(*Pair.Key)).SetField(TEXT("value"), Pair.Value);
		struct FNumeric { const FRow* Edit; int64 Count; FString From; };
		TArray<FNumeric> Numeric;
		for (const auto& Grant : List)
		{
			P.Modifier = Grant.Name;
			P.Operation.Reset();
			bool bApplies = false;
			if (!Work.Applies(*Grant.Body, bApplies)) return false;
			Work.Info(Grant.Name).SetBoolField(TEXT("eligible"), bApplies);
			if (!bApplies)
			{
				Work.Info(Grant.Name).SetField(TEXT("needs"), Grant.Body->TryGetField(TEXT("applies")));
				continue;
			}
			Ensure(*Out.Report, TEXT("stacks")).SetNumberField(Grant.Name, Grant.Stacks);
			TSet<FString> Keys;
			for (const auto& V : Arr(*Grant.Body, TEXT("ops")))
			{
				const auto* Op = AsRow(V);
				if (!Op) return P.Add(TEXT("invalid_modifier"), TEXT("modifiers.") + Grant.Name);
				const FString Kind = Str(*Op, TEXT("op"));
				if (Op->HasField(TEXT("key")))
				{
					const FString Key = Str(*Op, TEXT("key"));
					if (!Id(Key) || Keys.Contains(Key)) return P.Add(TEXT("duplicate_operation"), TEXT("modifiers.") + Grant.Name, Key);
					Keys.Add(Key);
				}
				if (Kind == TEXT("rule")) { if (!Work.AddRule(*Op, Grant.Stacks, Grant.Name)) return false; }
				else if (Kind == TEXT("stat")) Numeric.Add(FNumeric{Op, Grant.Stacks, Grant.Name});
				else if (Kind != TEXT("child") && Kind != TEXT("wrap") && Kind != TEXT("replace") && Kind != TEXT("entry") && Kind != TEXT("weight")) return P.Add(TEXT("invalid_edit"), TEXT("modifiers.") + Grant.Name, Kind);
				else if (!Work.Apply(*Op, Grant.Stacks, Grant.Name)) return false;
			}
		}
		P.Modifier.Reset();
		P.Operation.Reset();
		// Global values first, then the places that use them, then single fields of the finished graph.
		for (const auto& Row : Numeric) if (Row.Edit->HasField(TEXT("stat")) && !Work.ApplyStat(*Row.Edit, Row.Count, Row.From)) return false;
		for (const auto& Pair : Work.Stats.Values)
		{
			auto& Stat = Ensure(Work.Stats, FString(*Pair.Key));
			const double Low = Num(Stat, TEXT("min"), -double(Largest)), High = Num(Stat, TEXT("max"), double(Largest));
			FFold Fold;
			Fold.Before = Num(Stat, TEXT("value"));
			const double Even = Rounded(Fold.Before, Str(Stat, TEXT("round")));
			Fold.bRounded = Even != Fold.Before;
			Fold.Clamp = Even < Low ? TEXT("min") : Even > High ? TEXT("max") : nullptr;
			Fold.After = FMath::Clamp(Even, Low, High);
			if (Fold.Clamp || Fold.bRounded) Work.RecordLimit(FString(*Pair.Key), Fold);
			Stat.SetNumberField(TEXT("value"), Fold.After);
		}
		auto& Build = *Out.Build;
		for (const TCHAR* Field : {TEXT("generation_limit"), TEXT("costs"), TEXT("opening_costs"), TEXT("target_costs"), TEXT("permission"), TEXT("lock_ms"), TEXT("targets"), TEXT("interval"), TEXT("warmup"), TEXT("pulses"), TEXT("wait_for"),
			TEXT("coefficient"), TEXT("grace_ms"), TEXT("target_min"), TEXT("target_limit"), TEXT("target_sort"), TEXT("target_set"), TEXT("target_keep"), TEXT("target_empty"), TEXT("target_failure"), TEXT("target_events"), TEXT("target_age_ms"), TEXT("target_question"), TEXT("otherwise"),
			TEXT("callbacks"), TEXT("timeout_ms"), TEXT("listen_ms"), TEXT("scope"), TEXT("memory_key"), TEXT("reserve"), TEXT("on_cancel"), TEXT("on_finish"), TEXT("inputs"), TEXT("samples"), TEXT("cooldown"), TEXT("charges"), TEXT("burst"),
			TEXT("hold"), TEXT("input"), TEXT("follow_ups"), TEXT("ends"), TEXT("auto"), TEXT("cues"), TEXT("visible"), TEXT("public"), TEXT("signals")})
			if (Def.HasField(Field))
			{
				FValue V = Clone(Def.TryGetField(Field));
				if (!Work.FoldStats(V, {}, Field)) return false;
				Build.SetField(Field, V);
			}
		if (Work.Stats.Values.Num())
		{
			auto Final = MakeShared<FRow>();
			for (const auto& Pair : Work.Stats.Values) Final->SetNumberField(Pair.Key, Num(*AsRow(Pair.Value), TEXT("value")));
			Build.SetObjectField(TEXT("stats"), Final);
		}
		if (!Work.FoldGraph(*Work.Root, TEXT("root"))) return false;
		if (Obj(Build, TEXT("otherwise")) && !Work.FoldGraph(Ensure(Build, TEXT("otherwise")), TEXT("otherwise"))) return false;
		for (const auto& V : Work.Rules)
		{
			auto& Rule = *V->AsObject();
			if (!Work.FoldGraph(Ensure(Rule, TEXT("node")), RuleKey(Rule))) return false;
			if (auto* When = Rule.Values.Find(TEXT("when")); When && !Work.FoldStats(*When, {}, RuleKey(Rule))) return false;
		}
		for (const auto& Row : Numeric) if (!Row.Edit->HasField(TEXT("stat")) && !Work.Apply(*Row.Edit, Row.Count, Row.From)) return false;
		FitNode(*Work.Root);
		if (Obj(Build, TEXT("otherwise"))) FitNode(Ensure(Build, TEXT("otherwise")));
		for (const auto& V : Work.Rules) FitNode(Ensure(*V->AsObject(), TEXT("node")));
		P.Modifier.Reset();
		P.Operation.Reset();
		// Times take the nearest millisecond, counts lose their fraction. Then every number has to be a possible one.
		TArray<FNumber> Numbers;
		EachNumber(Build, [&](const FNumber& Number) { Numbers.Add(Number); });
		for (const auto& Number : Numbers)
		{
			FRow* Row = &Build;
			FString Part, Field = Number.Path;
			while (Field.Split(TEXT("."), &Part, &Field)) Row = &Ensure(*Row, Part);
			if (Row->HasTypedField<EJson::Number>(Field)) Row->SetNumberField(Field, Rounded(Num(*Row, Field), Number.Round));
		}
		if (Obj(Build, TEXT("hold")))
		{
			auto& Hold = Ensure(Build, TEXT("hold"));
			auto Levels = Arr(Hold, TEXT("levels"));
			double Last = 0;
			for (auto& V : Levels)
			{
				if (V->Type != EJson::Number) return P.Add(TEXT("invalid_stat"), TEXT("hold.levels"));
				V = MakeShared<FJsonValueNumber>(Rounded(V->AsNumber(), TEXT("nearest")));
				if (V->AsNumber() <= Last) return P.Add(TEXT("invalid_stat"), TEXT("hold.levels"), TEXT("ascending"));
				Last = V->AsNumber();
			}
			if (Levels.Num()) Hold.SetArrayField(TEXT("levels"), Levels);
		}
		return CheckNumbers(Build, true, P) && Work.Finish();
	}

	bool Compile(FESGContext& C, const FRow& Definition, const FGrants& Grants, FCompiled& Out, FProblems& P)
	{
		// An exact edit needs its step. Without it the whole upgrade stays out, and the action works as if nobody had it.
		// That may take the step of another one away, so begin again each time.
		FGrants Left = Grants;
		FList Missing;
		while (true)
		{
			FCompiled Built;
			FProblems Found = P;
			if (CompileOnce(C, Definition, Left, Built, Found))
			{
				Out = MoveTemp(Built);
				if (Missing.IsEmpty()) return true;
				FList Notes = Missing;
				Notes.Append(Arr(*Out.Report, TEXT("notes")));
				Out.Report->SetArrayField(TEXT("notes"), Notes);
				for (const auto& V : Missing)
				{
					const FString Name = Str(*AsRow(V), TEXT("modifier"));
					auto& Row = Ensure(Ensure(*Out.Report, TEXT("provenance")), Name);
					Row.SetObjectField(TEXT("sources"), Clone(Grants[Name].Sources));
					Row.SetBoolField(TEXT("eligible"), true);
					Row.SetNumberField(TEXT("matches"), 0);
				}
				return true;
			}
			if (Found.Missed.IsEmpty() || !Left.Contains(Found.Missed)) { P = MoveTemp(Found); return false; }
			auto Note = MakeShared<FRow>();
			const auto& Last = *AsRow(Found.List.Last());
			Note->SetStringField(TEXT("code"), TEXT("missed"));
			Note->SetStringField(TEXT("modifier"), Found.Missed);
			for (const TCHAR* Field : {TEXT("operation"), TEXT("detail")}) if (const auto V = Last.TryGetField(Field)) Note->SetField(Field, V);
			Missing.Add(MakeShared<FJsonValueObject>(Note));
			Left.Remove(Found.Missed);
		}
	}

	// A global value stands for some number until the action is known.
	static void AssumeStats(FValue& V, int32 Depth = 0)
	{
		if (!V || Depth > 48) return;
		FString Name;
		if (V->Type == EJson::Array)
		{
			FList Items = V->AsArray();
			for (auto& Item : Items) AssumeStats(Item, Depth + 1);
			V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		}
		else if (AsRow(V) && RefOf(*AsRow(V), Name) == ERef::Stat) V = MakeShared<FJsonValueNumber>(1.);
		else if (AsRow(V)) for (auto& Pair : V->AsObject()->Values) AssumeStats(Pair.Value, Depth + 1);
	}

	bool CheckInsertions(FESGContext& C, const FRow& Modifier, const FString& Where, FProblems& P)
	{
		FRow Nothing;
		FCompiled Built;
		FCompiler Work{C, Nothing, Built, P, MakeShared<FRow>()};
		const auto& Ops = Arr(Modifier, TEXT("ops"));
		for (int32 I = 0; I < Ops.Num(); ++I)
		{
			const auto& Op = *AsRow(Ops[I]);
			if (!Obj(Op, TEXT("node"))) continue;
			const FString Kind = Str(Op, TEXT("op")), At = Where + FString::Printf(TEXT(".ops[%d]"), I);
			FValue Added = MakeShared<FJsonValueObject>(Clone(*Obj(Op, TEXT("node"))));
			auto& Node = *Added->AsObject();
			if (!FoldInsertion(Node, 1)) return P.Add(TEXT("invalid_modifier"), At, TEXT("stack value"));
			FitNode(Node);
			AssumeStats(Added);
			// What it continues is decided by the step that it is added to.
			Node.RemoveField(TEXT("on"));
			FRow Original;
			for (const TCHAR* Field : {TEXT("id"), TEXT("event")}) Original.SetStringField(Field, TEXT("original"));
			Original.SetStringField(TEXT("type"), TEXT("signal"));
			if (Kind == TEXT("wrap") && PutOriginal(Node, Original) != 1) return P.Add(TEXT("invalid_modifier"), At, TEXT("one $wrapped"));
			TGuardValue<bool> Complete(P.bComplete, Arr(Op, TEXT("inherit")).IsEmpty());
			int32 Nodes = 256, Cost = 0;
			if (!Work.CheckGraph(Node, Kind == TEXT("rule") ? FString() : FString(TEXT("sequence")), nullptr, FPlace{At}, 0, Nodes, Cost)) return false;
			if (!P.Condition(C, Op.TryGetField(TEXT("when")), At + TEXT(".when"))) return false;
		}
		return true;
	}

	// The parameters of a template can come with its use. What kinds of steps it has is known now.
	bool CheckTemplate(const FRow& Node, const FString& Where, FProblems& P)
	{
		if (!FCompiler::IsStep(P, Node, Where)) return false;
		for (const auto& V : Arr(Node, TEXT("children")))
			if (AsRow(V) && !CheckTemplate(*AsRow(V), Where + TEXT("|") + EdgeOf(*AsRow(V)), P)) return false;
		return true;
	}

	bool Concerns(FESGContext& C, const FRow& Expanded, const FRow& Modifier)
	{
		if (!Obj(Expanded, TEXT("root"))) return false;
		FCompiled Built;
		FProblems Quiet;
		FCompiler Work{C, Expanded, Built, Quiet, Clone(*Obj(Expanded, TEXT("root")))};
		bool bApplies = false;
		return Work.Applies(Modifier, bApplies) && bApplies;
	}

	bool Hears(const FRow& Build, const FRow& Rule, const FSignal& E)
	{
		return E.Generation < Int(Build, TEXT("generation_limit"), 4) && E.Generation <= Int(Rule, TEXT("generation")) &&
			E.Name == Str(Rule, TEXT("event")) &&
			(!Rule.HasField(TEXT("source")) || Str(Rule, TEXT("source")) == E.Source) &&
			(!Rule.HasField(TEXT("occurrence")) || Str(Rule, TEXT("occurrence")) == E.Address) &&
			(!Rule.HasField(TEXT("slot")) || Str(Rule, TEXT("slot")) == E.Slot) &&
			!Arr(Rule, TEXT("path_tags")).ContainsByPredicate([&](const auto& Tag) { return !E.Path.Contains(Tag->AsString()); });
	}

	void FWorkBound::Add(const FWorkBound& Cost, int32 Times)
	{
		// Saturate at the first impossible value. No multiplier can exceed 64.
		Visits = FMath::Min(193, Visits + Times * Cost.Visits);
		Jobs = FMath::Min(65, Jobs + Times * Cost.Jobs);
	}

	FWorkBound FReactionBounds::Reaction(const FRow& Rule, int32 Generation)
	{
		const auto* Child = Obj(Rule, TEXT("node"));
		if (!Child || Generation < 1 || Generation > 4) return {193, 65};
		// Each reaction resets its path and occurrence namespace. Its children
		// depend on the rule and generation, never the source node's position.
		const FString Key = RuleKey(Rule), Cached = Key + TEXT("|") + LexToString(Generation);
		if (const auto* Known = Memo.Find(Cached)) return *Known;
		const auto Result = Node(*Child, FPlace{Key}, Generation, Num(Rule, TEXT("factor"), 1.) > 0.);
		Memo.Add(Cached, Result);
		return Result;
	}

	FWorkBound FReactionBounds::Node(const FRow& N, const FPlace& At, int32 Generation, bool bCanFire, TSet<FString> Path, int32 Depth)
	{
		if (Depth > 16) return {193, 65};
		for (const auto& Tag : Arr(N, TEXT("tags"))) Path.Add(Tag->AsString());
		const FString Type = Str(N, TEXT("type")), Address = At.Address(N);
		const bool bChoice = IsChoice(Type);
		FWorkBound Children, Most;
		TMap<FString, FWorkBound> Slots;
		auto Larger = [](FWorkBound& Best, const FWorkBound& Cost)
		{
			if (Cost.Visits > Best.Visits) Best.Path = Cost.Path;
			Best.Visits = FMath::Max(Best.Visits, Cost.Visits);
			Best.Jobs = FMath::Max(Best.Jobs, Cost.Jobs);
		};
		int32 Heaviest = 0;
		FString Deepest = Address;
		for (const auto& V : Arr(N, TEXT("children")))
		{
			const auto* Child = AsRow(V);
			if (!Child) return {193, 65};
			const auto Cost = Node(*Child, At.Below(N, *Child), Generation, bCanFire, Path, Depth + 1);
			if (Cost.Visits > Heaviest) { Heaviest = Cost.Visits; Deepest = Cost.Path; }
			if (bChoice) Larger(Most, Cost);
			else if (Child->HasField(TEXT("on"))) Slots.FindOrAdd(Str(*Child, TEXT("on"))).Add(Cost);
			else Children.Add(Cost);
		}
		for (const auto& Pair : Slots) Larger(Most, Pair.Value);
		Children.Add(Most);
		FWorkBound Bound{int32(FMath::Clamp<int64>(Int(N, TEXT("work"), 1), 1, 193)), 0};
		const auto* Params = Obj(N, TEXT("params"));
		int64 Times = 1;
		if (HasBeat(N))
		{
			// Each turn has visits of its own, but the queue of reactions is one for the whole action.
			const double Beat = Num(*Params, TEXT("every"), 1.), Length = Num(*Params, TEXT("ms"), -1.);
			Children.Jobs = int32(FMath::Min(65., Children.Jobs * (Length >= 0 && Beat > 0 ? FMath::FloorToDouble(Length / Beat) : Num(*Params, TEXT("times"), 65.))));
		}
		else if (Type == TEXT("repeat") && Params) Times = Obj(*Params, TEXT("times")) ? int64(FMath::Min(65., MostOf(*Obj(*Params, TEXT("times"))))) : Int(*Params, TEXT("times"));
		if (Type == TEXT("each") && Params) Times = Int(*Params, TEXT("limit"), 16);
		if (Times < 0 || Times > 64) return {193, 65};
		Bound.Add(Children, int32(Times));
		Bound.Path = Deepest;
		if (!bCanFire || !N.HasField(TEXT("event"))) return Bound;
		FSignal E;
		E.Name = Str(N, TEXT("event"));
		E.Source = Str(N, TEXT("id"));
		E.Address = Address;
		E.Generation = Generation;
		E.Slot = EdgeOf(N);
		E.Path = MoveTemp(Path);
		for (const auto& V : Arr(Build, TEXT("rules")))
		{
			const auto& Rule = *AsRow(V);
			if (!Hears(Build, Rule, E) || Num(Rule, TEXT("chance"), 1.) <= 0.) continue;
			// Delay, frequency and cooldown cannot guarantee a smaller upper bound.
			if (Bool(Rule, TEXT("defer"))) Bound.Add({1, 1});
			const auto Cost = Reaction(Rule, Generation + 1);
			if (Cost.Visits > Heaviest) { Heaviest = Cost.Visits; Bound.Path = Address + TEXT(" > ") + Cost.Path; }
			Bound.Add(Cost);
		}
		return Bound;
	}

	FWorkBound FReactionBounds::Root(int32 Targets)
	{
		FWorkBound Total;
		const auto One = Node(*Obj(Build, TEXT("root")), FPlace{TEXT("root")}, 0, Num(Build, TEXT("coefficient"), 1.) > 0.);
		Total.Add(One, Targets);
		Total.Path = One.Path;
		return Total;
	}

	bool FReactionBounds::Fits(FESGContext& C, const FRow& Activation, const FString& Origin, int64 Remaining, int32 Targets)
	{
		FWorkBound Total;
		if (Targets) Total = Root(Targets);
		// The activation shares its queue across all pulses. Visit counts belong
		// only to the originating pulse or report. Include the current head until it commits.
		if (const auto* Queue = Obj(Activation, TEXT("outbox")))
			for (const auto& Pair : Queue->Values)
			{
				const auto* Job = AsRow(Pair.Value);
				const auto* Rule = Job ? RuleOf(Build, *Job) : nullptr;
				if (!Rule || !Obj(*Rule, TEXT("node")) || !Positive(*Job, TEXT("generation"), 0, 4)) return C.Fail(TEXT("invalid_reaction"));
				auto Cost = Reaction(*Rule, int32(Int(*Job, TEXT("generation"))));
				if (OriginOf(*Job) != Origin) Cost.Visits = 0;
				Total.Add({0, 1});
				Total.Add(Cost);
			}
		if (Total.Visits <= Remaining && Total.Jobs <= 64) return true;
		// Name the way through the graph that costs most.
		if (C.Where.IsEmpty()) C.Where = Total.Path;
		return C.Fail(Total.Visits > Remaining ? TEXT("action_budget") : TEXT("reaction_limit"));
	}

	// Take an immutable sample in world centimeters. Opaque objects, extra
	// payloads and nonfinite coordinates must never reach a delayed provider.
	bool ValidPoint(const FRow* Point)
	{
		if (!Point || Point->Values.Num() != 3) return false;
		for (const auto* Axis : {TEXT("x"), TEXT("y"), TEXT("z")})
			if (FMath::Abs(Num(*Point, Axis, 1.e15)) > 1.e12) return false;
		return true;
	}
}
