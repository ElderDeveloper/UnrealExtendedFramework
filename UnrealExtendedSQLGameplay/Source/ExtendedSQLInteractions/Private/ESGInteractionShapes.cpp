// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionInternal.h"

// What an object is: its verbs, states, parts and timers. They belong to the object itself or to a
// definition that many objects share. A definition can change while the world runs.
namespace ESG::Interactions
{
const FRow* Family(const FRow& Root, const TCHAR* Name)
{
	const FRow* State = Obj(Root, TEXT("interactions"));
	return State ? Obj(*State, Name) : nullptr;
}
FHeld Hold(const FRow* Rows, const FString& Key)
{
	return Rows && Obj(*Rows, Key) ? FHeld(Rows->TryGetField(Key)->AsObject()) : FHeld();
}
FRow& Table(FContext& C, const TCHAR* Name) { return Ensure(C.State(TEXT("interactions")), Name); }

bool Listed(const FRow& A, const TCHAR* List, const FString& Value)
{
	for (const auto& Entry : Arr(A, List))
		if (Entry && Entry->Type == EJson::String && Entry->AsString() == Value) return true;
	return false;
}

// --- Values of an object

static bool FitsType(const FString& Type, const FValue& V)
{
	if (!V) return false;
	if (Type == TEXT("boolean")) return V->Type == EJson::Boolean;
	if (Type == TEXT("id")) return V->Type == EJson::String && Id(V->AsString());
	return Type == TEXT("integer") && V->Type == EJson::Number && FMath::Abs(V->AsNumber()) <= double(LastTick) && FMath::Frac(V->AsNumber()) == 0;
}
static bool Typed(const FRow& Schema, const FRow& Values)
{
	for (const auto& Field : Values.Values)
		if (!Id(FString(*Field.Key)) || !FitsType(Str(Schema, FString(*Field.Key)), Field.Value)) return false;
	return true;
}

FValue ValueOf(const FObject& O, const FString& Name)
{
	const FRow* Types = Obj(*O.Shape, TEXT("types"));
	if (!Types || !Types->HasField(Name)) return {};
	// A value whose type changed with the definition falls back to the new default. The old one stays in the row.
	for (const FRow* Row : {O.Row.Get(), O.Shape.Get()})
		if (const FRow* Values = Obj(*Row, TEXT("values")))
			if (const FValue V = Values->TryGetField(Name); FitsType(Str(*Types, Name), V)) return V;
	return {};
}

bool Known(const FObject& O)
{
	return !O.Shape->HasField(TEXT("states")) || Listed(*O.Shape, TEXT("states"), Str(*O, TEXT("state")));
}

// --- Stamps

static bool IsLabel(const FString& Field)
{
	// The counter of a use is none of its terms. A verb that only got a new name keeps its open uses.
	static const TSet<FString> Labels = {TEXT("prompt"), TEXT("icon"), TEXT("args"), TEXT("cue"), TEXT("reason"), TEXT("priority"), TEXT("order"), TEXT("block"), TEXT("fallback"), TEXT("stamp"), TEXT("counts_as")};
	return Labels.Contains(Field) || Field.StartsWith(TEXT("_"));
}
static FString Digest(const FRow& Row)
{
	const FString Text = Json(Row);
	return FString::Printf(TEXT("%08x%08x"), Draw(Text, MAX_uint32), Draw(TEXT("stamp|") + Text, MAX_uint32));
}
FString StampOf(const FRow& V)
{
	if (V.HasField(TEXT("stamp"))) return Str(V, TEXT("stamp"));
	FRow Bare;
	for (const auto& Pair : V.Values) if (!IsLabel(FString(*Pair.Key))) Bare.SetField(FString(*Pair.Key), Pair.Value);
	return Digest(Bare);
}
FString SessionStamp(const FRow& V)
{
	FRow Bare;
	for (const TCHAR* Field : {TEXT("role"), TEXT("roles"), TEXT("part"), TEXT("slot"), TEXT("session_actions"), TEXT("session_inputs"), TEXT("handoff")})
		if (V.HasField(Field)) Bare.SetField(Field, V.TryGetField(Field));
	return Digest(Bare);
}

FHeld VerbOf(const FObject& O, const FString& Name)
{
	const FHeld V = O ? Hold(Obj(*O.Shape, TEXT("verbs")), Name) : FHeld();
	const FRow* All = V && O.Shape != O.Row ? Obj(*O, TEXT("overrides")) : nullptr;
	const FRow* Own = All ? Obj(*All, Name) : nullptr;
	if (!Own) return V;
	auto Mixed = MakeShared<FRow>(*V);
	for (const auto& Pair : Own->Values) Mixed->SetField(Pair.Key, Pair.Value);
	Mixed->RemoveField(TEXT("stamp"));
	Mixed->SetStringField(TEXT("stamp"), StampOf(*Mixed));
	return Mixed;
}

// --- Checks of a definition. The first mistake is refused with its place, so an author finds it in a long file.

struct FProof
{
	FContext& C;
	const TCHAR* Reason;

	bool At(const FString& Path) const { C.Where = Path; return C.Fail(Reason); }
	bool Each(const FRow& Row, const FString& Path, std::initializer_list<const TCHAR*> Fields, TFunctionRef<bool(const TCHAR*)> Fits) const
	{
		for (const TCHAR* Field : Fields) if (Row.HasField(Field) && !Fits(Field)) return At(Path + Field);
		return true;
	}
	bool Ids(const FRow& Row, const FString& Path, std::initializer_list<const TCHAR*> Fields) const { return Each(Row, Path, Fields, [&Row](const TCHAR* Field) { return Id(Str(Row, Field)); }); }
	bool Lists(const FRow& Row, const FString& Path, std::initializer_list<const TCHAR*> Fields) const { return Each(Row, Path, Fields, [&Row](const TCHAR* Field) { return IdList(Row, Field); }); }
	bool Kind(EJson Type, const FRow& Row, const FString& Path, std::initializer_list<const TCHAR*> Fields) const
	{
		return Each(Row, Path, Fields, [&Row, Type](const TCHAR* Field) { return OptionalFields(Row, Type, {Field}); });
	}
	bool Range(const FRow& Row, const FString& Path, std::initializer_list<const TCHAR*> Fields, int64 Low, int64 High) const
	{
		return Each(Row, Path, Fields, [&Row, Low, High](const TCHAR* Field) { return OptionalIntegers(Row, {Field}, Low, High); });
	}
	/** A misspelled field would silently change what a verb does. A name that starts with an underline is a note. */
	bool Only(const FRow& Row, const FString& Path, const TSet<FString>& Known) const
	{
		for (const FString& Key : SortedKeys(Row))
		{
			if (Known.Contains(Key) || Key.StartsWith(TEXT("_"), ESearchCase::CaseSensitive)) continue;
			const FString Name = Id(Key) ? Key : FString(TEXT("name"));
			C.Where = Path + Name;
			return C.Fail(TEXT("unknown_argument_") + Name);
		}
		return true;
	}
	bool Steps(const FRow& Row, const FString& Path, std::initializer_list<const TCHAR*> Fields) const
	{
		for (const TCHAR* Field : Fields)
		{
			if (!Row.HasField(Field)) continue;
			const auto& Work = Arr(Row, Field);
			if (!Row.HasTypedField<EJson::Array>(Field) || Work.Num() > 64) return At(Path + Field);
			for (int32 I = 0; I < Work.Num(); ++I)
				if (const FRow* Step = AsRow(Work[I]); !Step || !OptionalIds(*Step, {TEXT("as")}) || (!Step->HasField(TEXT("when")) && !Id(Str(*Step, TEXT("do")))))
					return At(FString::Printf(TEXT("%s%s[%d]"), *Path, Field, I));
		}
		return true;
	}
};

/** What a player may choose while using a verb. Every choice has bounds, because the steps run with the rights of their author. */
static bool CheckInputs(const FProof& P, const FRow& V, const FString& Path, const TCHAR* Field)
{
	static const TSet<FString> Fields = {TEXT("type"), TEXT("min"), TEXT("max"), TEXT("of"), TEXT("prompt")};
	if (!V.HasField(Field)) return true;
	const FRow* Inputs = Obj(V, Field);
	if (!Inputs || Inputs->Values.Num() > 16) return P.At(Path + Field);
	for (const FString& Name : SortedKeys(*Inputs))
	{
		const FString Place = Path + Field + TEXT(".") + Name;
		const FRow* Input = Obj(*Inputs, Name);
		if (!Input || !Id(Name)) return P.At(Place);
		if (!P.Only(*Input, Place + TEXT("."), Fields)) return false;
		const FString Type = Str(*Input, TEXT("type"));
		if (Type == TEXT("integer"))
		{
			if (!Input->HasField(TEXT("min")) || !Input->HasField(TEXT("max")) || !OptionalIntegers(*Input, {TEXT("min"), TEXT("max")}) || Int(*Input, TEXT("min")) > Int(*Input, TEXT("max"))) return P.At(Place + TEXT(".min"));
		}
		else if (Type == TEXT("id"))
		{
			if (!IdList(*Input, TEXT("of")) || Arr(*Input, TEXT("of")).IsEmpty() || Arr(*Input, TEXT("of")).Num() > 256) return P.At(Place + TEXT(".of"));
		}
		else if (Type != TEXT("boolean")) return P.At(Place + TEXT(".type"));
	}
	return true;
}

static bool CheckLimits(const FProof& P, const FRow& V, const FString& Path, bool bShared)
{
	static const TSet<FString> Fields = {TEXT("name"), TEXT("pool"), TEXT("per"), TEXT("of"), TEXT("count"), TEXT("period"), TEXT("calendar"), TEXT("cooldown")};
	if (!V.HasField(TEXT("limits"))) return true;
	const auto& Limits = Arr(V, TEXT("limits"));
	if (!V.HasTypedField<EJson::Array>(TEXT("limits")) || Limits.Num() > 8) return P.At(Path + TEXT("limits"));
	for (int32 I = 0; I < Limits.Num(); ++I)
	{
		const FString Place = FString::Printf(TEXT("%slimits[%d]"), *Path, I);
		const FRow* L = AsRow(Limits[I]);
		if (!L) return P.At(Place);
		const FString In = Place + TEXT("."), Per = Str(*L, TEXT("per"), TEXT("player")), Of = Str(*L, TEXT("of"), L->HasField(TEXT("pool")) ? TEXT("pool") : TEXT("object"));
		if (!P.Only(*L, In, Fields) || !P.Kind(EJson::String, *L, In, {TEXT("per"), TEXT("of")}) || !P.Ids(*L, In, {TEXT("name"), TEXT("pool"), TEXT("calendar")}) ||
			!P.Range(*L, In, {TEXT("count"), TEXT("period"), TEXT("cooldown")}, 1, MAX_int32)) return false;
		if (Per != TEXT("player") && Per != TEXT("performer") && Per != TEXT("party") && Per != TEXT("world")) return P.At(In + TEXT("per"));
		if ((Of != TEXT("object") && Of != TEXT("pool") && (Of != TEXT("definition") || !bShared)) || (Of == TEXT("pool")) != L->HasField(TEXT("pool"))) return P.At(In + TEXT("of"));
		if (!L->HasField(TEXT("count")) && (!L->HasField(TEXT("cooldown")) || L->HasField(TEXT("period")) || L->HasField(TEXT("calendar")))) return P.At(In + TEXT("count"));
	}
	return true;
}

static bool HasChance(const FValue& V)
{
	if (!V) return false;
	if (V->Type == EJson::Array) return V->AsArray().ContainsByPredicate([](const FValue& Part) { return HasChance(Part); });
	if (V->Type != EJson::Object) return false;
	for (const auto& Pair : V->AsObject()->Values) if (Pair.Key == TEXT("chance") || HasChance(Pair.Value)) return true;
	return false;
}

/** The fields of a verb by themselves. */
static bool CheckVerb(FContext& C, const FRow& V, const FString& Path, bool bShared)
{
	static const TSet<FString> Fields = {
		TEXT("state"), TEXT("states"), TEXT("next"), TEXT("slot"), TEXT("part"), TEXT("role"), TEXT("roles"), TEXT("reason"), TEXT("cue"), TEXT("counts_as"), TEXT("payer"), TEXT("recipient"),
		TEXT("parallel"), TEXT("exclusive"), TEXT("hidden"), TEXT("disabled"), TEXT("block"), TEXT("fallback"), TEXT("skill"), TEXT("restock"), TEXT("transferable"),
		TEXT("prompt"), TEXT("quote"), TEXT("icon"), TEXT("args"), TEXT("chance"), TEXT("seed"), TEXT("costs"), TEXT("handoff"), TEXT("hold"), TEXT("cooldown"), TEXT("grace"), TEXT("priority"), TEXT("order"),
		TEXT("period"), TEXT("quota"), TEXT("session_ttl"), TEXT("session_max"), TEXT("session_actions"), TEXT("session_inputs"), TEXT("ttl"), TEXT("max_ttl"), TEXT("ready_when"), TEXT("inputs"), TEXT("limits"), TEXT("wait"),
		TEXT("reserve"), TEXT("actions"), TEXT("failure"), TEXT("refund"), TEXT("set"), TEXT("stock"), TEXT("stamp")};
	const FProof P{C, TEXT("invalid_verb")};
	if (!P.Only(V, Path, Fields) || !P.Ids(V, Path, {TEXT("state"), TEXT("next"), TEXT("slot"), TEXT("part"), TEXT("role"), TEXT("reason"), TEXT("cue"), TEXT("counts_as"), TEXT("payer"), TEXT("recipient")}) ||
		!P.Lists(V, Path, {TEXT("states"), TEXT("roles"), TEXT("args")}) ||
		!P.Kind(EJson::Boolean, V, Path, {TEXT("parallel"), TEXT("exclusive"), TEXT("hidden"), TEXT("disabled"), TEXT("block"), TEXT("fallback"), TEXT("skill"), TEXT("restock"), TEXT("transferable")}) ||
		!P.Kind(EJson::String, V, Path, {TEXT("prompt"), TEXT("quote"), TEXT("icon")}) || !P.Kind(EJson::Number, V, Path, {TEXT("chance")}) ||
		!P.Kind(EJson::Object, V, Path, {TEXT("costs"), TEXT("handoff"), TEXT("session_actions"), TEXT("session_inputs"), TEXT("set"), TEXT("stock"), TEXT("wait")}) || !P.Range(V, Path, {TEXT("seed")}, MIN_int32, MAX_int32) ||
		!P.Range(V, Path, {TEXT("hold"), TEXT("cooldown"), TEXT("grace")}, 0, MAX_int32) || !P.Range(V, Path, {TEXT("priority"), TEXT("order")}, MIN_int32, MAX_int32) ||
		!P.Range(V, Path, {TEXT("period"), TEXT("quota"), TEXT("session_ttl"), TEXT("session_max"), TEXT("ttl"), TEXT("max_ttl")}, 1, MAX_int32) ||
		!P.Steps(V, Path, {TEXT("reserve"), TEXT("actions"), TEXT("failure"), TEXT("refund")}) || !CheckInputs(P, V, Path, TEXT("inputs")) || !CheckLimits(P, V, Path, bShared)) return false;
	const int64 Ttl = Int(V, TEXT("ttl"), 30000);
	const FString Kept = Str(V, TEXT("state"));
	const bool bLeaves = V.HasField(TEXT("next")) && Str(V, TEXT("next")) != Kept;
	if (V.HasField(TEXT("state")) == V.HasField(TEXT("states")) || (V.HasField(TEXT("states")) && Arr(V, TEXT("states")).IsEmpty())) return P.At(Path + TEXT("states"));
	if (Num(V, TEXT("chance"), 1) < 0 || Num(V, TEXT("chance"), 1) > 1) return P.At(Path + TEXT("chance"));
	if (V.HasField(TEXT("seed")) && !V.HasField(TEXT("chance"))) return P.At(Path + TEXT("seed"));
	if (Int(V, TEXT("max_ttl"), Ttl) < Ttl) return P.At(Path + TEXT("max_ttl"));
	if (Int(V, TEXT("hold")) >= Ttl) return P.At(Path + TEXT("hold"));
	if (const FRow* Stock = Obj(V, TEXT("stock")))
	{
		static const TSet<FString> Known = {TEXT("value"), TEXT("take"), TEXT("empty")};
		const FString In = Path + TEXT("stock.");
		if (!P.Only(*Stock, In, Known) || !P.Ids(*Stock, In, {TEXT("empty")}) || !P.Range(*Stock, In, {TEXT("take")}, 1, MAX_int32)) return false;
		if (!Id(Str(*Stock, TEXT("value"))) || (Obj(V, TEXT("set")) && Obj(V, TEXT("set"))->HasField(Str(*Stock, TEXT("value"))))) return P.At(In + TEXT("value"));
		if (Bool(V, TEXT("parallel")) || V.HasField(TEXT("handoff"))) return P.At(Path + TEXT("stock"));
	}
	// What several do at once cannot change the object for the others.
	if (Bool(V, TEXT("parallel")) && (Bool(V, TEXT("restock")) || bLeaves || V.HasField(TEXT("set")))) return P.At(Path + TEXT("parallel"));
	if (V.HasField(TEXT("session_actions")) != V.HasField(TEXT("session_ttl"))) return P.At(Path + TEXT("session_ttl"));
	if (V.HasField(TEXT("session_max")) && Int(V, TEXT("session_max")) < Int(V, TEXT("session_ttl"), MAX_int32)) return P.At(Path + TEXT("session_max"));
	for (const TCHAR* Field : {TEXT("payer"), TEXT("recipient")})
		if (const FString Who = Str(V, Field, TEXT("holder")); Who != TEXT("holder") && Who != TEXT("performer") && Who != TEXT("owner") && Who != TEXT("party")) return P.At(Path + Field);
	if (const FValue When = V.TryGetField(TEXT("ready_when")); When && (HasChance(When) || (When->Type != EJson::Object && When->Type != EJson::Array))) return P.At(Path + TEXT("ready_when"));
	if (const FRow* W = Obj(V, TEXT("wait")))
	{
		static const TSet<FString> Known = {TEXT("timeout"), TEXT("limit"), TEXT("order")};
		const FString In = Path + TEXT("wait."), Order = Str(*W, TEXT("order"), TEXT("arrival"));
		if (!P.Only(*W, In, Known) || !P.Range(*W, In, {TEXT("limit")}, 1, 1024) || !P.Kind(EJson::String, *W, In, {TEXT("order")})) return false;
		if (!Positive(*W, TEXT("timeout"))) return P.At(In + TEXT("timeout"));
		if (Order != TEXT("arrival") && Order != TEXT("rank")) return P.At(In + TEXT("order"));
	}
	if (const FRow* Costs = Obj(V, TEXT("costs")))
	{
		if (Costs->Values.IsEmpty() || Costs->Values.Num() > 64) return P.At(Path + TEXT("costs"));
		for (const FString& Name : SortedKeys(*Costs)) if (!Id(Name) || !Positive(*Costs, Name)) return P.At(Path + TEXT("costs.") + Name);
	}
	const FRow* List = Obj(V, TEXT("session_actions"));
	if (List && List->Values.Num() > 64) return P.At(Path + TEXT("session_actions"));
	if (List) for (const FString& Name : SortedKeys(*List)) if (!Id(Name)) return P.At(Path + TEXT("session_actions.") + Name); else if (!P.Steps(*List, Path + TEXT("session_actions."), {*Name})) return false;
	if (const FRow* Inputs = Obj(V, TEXT("session_inputs")))
		for (const FString& Name : SortedKeys(*Inputs)) if (!List || !List->HasField(Name)) return P.At(Path + TEXT("session_inputs.") + Name); else if (!CheckInputs(P, *Inputs, Path + TEXT("session_inputs."), *Name)) return false;
	if (const FRow* Dest = Obj(V, TEXT("handoff")))
	{
		static const TSet<FString> Known = {TEXT("destination"), TEXT("ttl"), TEXT("actions")};
		const FString In = Path + TEXT("handoff.");
		if (!P.Only(*Dest, In, Known) || !P.Steps(*Dest, In, {TEXT("actions")})) return false;
		if (!Id(Str(*Dest, TEXT("destination")))) return P.At(In + TEXT("destination"));
		if (!Positive(*Dest, TEXT("ttl"))) return P.At(In + TEXT("ttl"));
		if (Arr(*Dest, TEXT("actions")).IsEmpty()) return P.At(In + TEXT("actions"));
		// The arrival is the result. Nothing else may happen before the destination has answered.
		for (const TCHAR* Field : {TEXT("session_ttl"), TEXT("chance"), TEXT("reserve"), TEXT("refund"), TEXT("actions"), TEXT("set")}) if (V.HasField(Field)) return P.At(Path + Field);
		for (const TCHAR* Field : {TEXT("restock"), TEXT("skill")}) if (Bool(V, Field)) return P.At(Path + Field);
		if (bLeaves) return P.At(Path + TEXT("next"));
	}
	return true;
}

/** What a verb names in its definition: parts, states, values and arguments. */
static bool CheckLinks(FContext& C, const FRow& Shape, const FRow& V, const FString& Path)
{
	const FProof P{C, TEXT("invalid_definition")};
	const FRow Nothing;
	const FRow* Types = Obj(Shape, TEXT("types"));
	if (Shape.HasField(TEXT("parts")) && !Listed(Shape, TEXT("parts"), Str(V, TEXT("part")))) return P.At(Path + TEXT("part"));
	if (Shape.HasField(TEXT("states")))
	{
		for (const TCHAR* Field : {TEXT("state"), TEXT("next")}) if (V.HasField(Field) && !Listed(Shape, TEXT("states"), Str(V, Field))) return P.At(Path + Field);
		for (const auto& From : Arr(V, TEXT("states"))) if (!Listed(Shape, TEXT("states"), From->AsString())) return P.At(Path + TEXT("states"));
	}
	if (const FRow* Changes = Obj(V, TEXT("set")); Changes && !Typed(Types ? *Types : Nothing, *Changes)) return P.At(Path + TEXT("set"));
	if (const FRow* Stock = Obj(V, TEXT("stock")))
	{
		if (!Types || Str(*Types, Str(*Stock, TEXT("value"))) != TEXT("integer")) return P.At(Path + TEXT("stock.value"));
		if (Shape.HasField(TEXT("states")) && Stock->HasField(TEXT("empty")) && !Listed(Shape, TEXT("states"), Str(*Stock, TEXT("empty")))) return P.At(Path + TEXT("stock.empty"));
	}
	for (const auto& Argument : Arr(V, TEXT("args"))) if (!Listed(Shape, TEXT("public"), Argument->AsString())) return P.At(Path + TEXT("args"));
	return true;
}

static bool CheckTimers(FContext& C, const FRow& Shape)
{
	static const TSet<FString> Fields = {TEXT("after"), TEXT("next"), TEXT("restock"), TEXT("actions")};
	const FProof P{C, TEXT("invalid_definition")};
	const FRow* Timers = Obj(Shape, TEXT("timers"));
	if (!Timers) return true;
	if (Timers->Values.Num() > 64) return P.At(TEXT("timers"));
	const bool bStates = Shape.HasField(TEXT("states"));
	for (const FString& State : SortedKeys(*Timers))
	{
		const FString Place = TEXT("timers.") + State, In = Place + TEXT(".");
		const FRow* T = Obj(*Timers, State);
		if (!T || !Id(State) || (bStates && !Listed(Shape, TEXT("states"), State))) return P.At(Place);
		if (!P.Only(*T, In, Fields) || !P.Ids(*T, In, {TEXT("next")}) || !P.Kind(EJson::Boolean, *T, In, {TEXT("restock")}) || !P.Steps(*T, In, {TEXT("actions")})) return false;
		if (!Positive(*T, TEXT("after"))) return P.At(In + TEXT("after"));
		if (bStates && !Listed(Shape, TEXT("states"), Str(*T, TEXT("next"), State))) return P.At(In + TEXT("next"));
	}
	return true;
}

/** States, parts, types and timers. */
static bool CheckShape(FContext& C, const FRow& Shape)
{
	const FProof P{C, TEXT("invalid_definition")};
	const FString Kind = Str(Shape, TEXT("kind"), TEXT("logical")), Top;
	if (!P.Ids(Shape, Top, {TEXT("kind")}) || !P.Kind(EJson::Object, Shape, Top, {TEXT("types"), TEXT("values"), TEXT("verbs"), TEXT("timers")}) ||
		!P.Lists(Shape, Top, {TEXT("states"), TEXT("parts"), TEXT("public"), TEXT("overridable")})) return false;
	if (Kind != TEXT("placed") && Kind != TEXT("spawned") && Kind != TEXT("logical")) return P.At(TEXT("kind"));
	for (const TCHAR* Key : {TEXT("states"), TEXT("parts"), TEXT("public"), TEXT("overridable")}) if (Arr(Shape, Key).Num() > 64) return P.At(Key);
	if (Kind != TEXT("logical") && Arr(Shape, TEXT("parts")).IsEmpty()) return P.At(TEXT("parts"));
	if (Shape.HasField(TEXT("states")) && !Listed(Shape, TEXT("states"), Str(Shape, TEXT("state")))) return P.At(TEXT("state"));
	if (const FString Leaves = Str(Shape, TEXT("on_remove"), TEXT("store")); Leaves != TEXT("store") && Leaves != TEXT("drop") && Leaves != TEXT("refuse")) return P.At(TEXT("on_remove"));
	if (Shape.HasField(TEXT("reach")) && Num(Shape, TEXT("reach")) <= 0) return P.At(TEXT("reach"));
	const FRow Nothing;
	const FRow* Types = Obj(Shape, TEXT("types"));
	const FRow* Values = Obj(Shape, TEXT("values"));
	if (!Types) Types = &Nothing;
	if (!Values) Values = &Nothing;
	if (Types->Values.Num() > 64) return P.At(TEXT("types"));
	if (Types->Values.Num() != Values->Values.Num() || !Typed(*Types, *Values)) return P.At(TEXT("values"));
	for (const auto& Entry : Arr(Shape, TEXT("public"))) if (!Types->HasField(Entry->AsString())) return P.At(TEXT("public"));
	return CheckTimers(C, Shape);
}

/** Every "@use." name in a list of steps exists when the list runs. Answers holds what earlier lists called their
 * answers, and receives the names of this one. */
static bool CheckTerms(FContext& C, const TArray<FValue>& Work, const TSet<FString>& Known, TSet<FString>& Answers, const FString& Path)
{
	for (int32 I = 0; I < Work.Num(); ++I)
	{
		FValue Step = Work[I];
		const bool bKnown = FillNames(C, Step, [&](const FString& Name, FValue&)
		{
			const bool bMinus = Name.StartsWith(TEXT("-use."), ESearchCase::CaseSensitive);
			if (!bMinus && !Name.StartsWith(TEXT("use."), ESearchCase::CaseSensitive)) return true;
			for (const FString& Term : NamesIn(Name.RightChop(bMinus ? 5 : 4)))
			{
				FString Head, Tail;
				if (Known.Contains(Term) || (Term.Split(TEXT("."), &Head, &Tail) && (Answers.Contains(Head) || (I > 0 && Head == TEXT("last"))))) continue;
				const FString Flat = Term.Replace(TEXT("."), TEXT("_"));
				return C.Fail(TEXT("unknown_term_") + (Id(Flat) ? Flat : FString(TEXT("name"))));
			}
			return true;
		});
		if (!bKnown) { C.Where = Path.EndsWith(TEXT("ready_when")) ? Path : FString::Printf(TEXT("%s[%d]"), *Path, I); return false; }
		if (const FRow* Row = AsRow(Step)) if (const FString As = Str(*Row, TEXT("as")); !As.IsEmpty()) Answers.Add(As);
	}
	return true;
}

/** Check the steps under one field. Only the first level may name its answer for the steps that follow. */
static bool CheckList(FContext& C, const FRow& V, const TCHAR* Field, const FString& Path, const TSet<FString>& Known, TSet<FString>& Answers)
{
	TArray<FValue> Plain;
	for (const auto& Step : Arr(V, Field))
	{
		auto Row = MakeShared<FRow>(*Step->AsObject());
		Row->RemoveField(TEXT("as"));
		Plain.Add(MakeShared<FJsonValueObject>(Row));
	}
	const FString Reason = CheckSteps(C, Plain, C.Where, Path + Field, true);
	return Reason.IsEmpty() ? CheckTerms(C, Arr(V, Field), Known, Answers, Path + Field) : C.Fail(Reason);
}

/** What the steps of an object may name: the object itself and its values. */
static TSet<FString> ObjectTerms(const FRow& Shape)
{
	TSet<FString> Terms = {TEXT("object"), TEXT("generation"), TEXT("binding"), TEXT("revision"), TEXT("cycle"), TEXT("state"), TEXT("definition"), TEXT("owner"), TEXT("support")};
	if (const FRow* Types = Obj(Shape, TEXT("types"))) for (const auto& Pair : Types->Values) Terms.Add(TEXT("value.") + FString(*Pair.Key));
	return Terms;
}
static TSet<FString> WithInputs(TSet<FString> Terms, const FRow* Inputs)
{
	if (Inputs) for (const auto& Pair : Inputs->Values) Terms.Add(TEXT("args.") + FString(*Pair.Key));
	return Terms;
}

bool CheckWork(FContext& C, const FRow& A, const TCHAR* Field)
{
	if (!FProof{C, TEXT("invalid_steps")}.Steps(A, FString(), {Field})) return false;
	// They run with the rights of their author, also when the plan of a guest brings them along.
	TGuardValue<bool> Author(C.bResolvedIntent, false);
	const FString Reason = CheckSteps(C, Arr(A, Field), C.Where, Field, true);
	return Reason.IsEmpty() || C.Fail(Reason);
}

/** Every operation, question, argument and term in the steps of a verb exists. */
static bool CheckVerbSteps(FContext& C, const FRow& Shape, const FRow& V, const FString& Path)
{
	TSet<FString> Asked = ObjectTerms(Shape);
	for (const TCHAR* Name : {TEXT("holder"), TEXT("performer"), TEXT("party"), TEXT("role"), TEXT("slot"), TEXT("part")}) Asked.Add(Name);
	TSet<FString> Used = Asked;
	for (const TCHAR* Name : {TEXT("attempt"), TEXT("verb"), TEXT("payer"), TEXT("recipient"), TEXT("fence")}) Used.Add(Name);
	const TSet<FString> Known = WithInputs(Used, Obj(V, TEXT("inputs")));
	TSet<FString> Reserved, Result, Failed;
	// The refund runs after the reserve and may give back what one of its answers says.
	if (!CheckList(C, V, TEXT("reserve"), Path, Known, Reserved) || !CheckList(C, V, TEXT("refund"), Path, Known, Reserved) || !CheckList(C, V, TEXT("actions"), Path, Known, Result) ||
		!CheckList(C, V, TEXT("failure"), Path, Known, Failed)) return false;
	TSet<FString> Arrived;
	if (const FRow* Dest = Obj(V, TEXT("handoff"))) if (!CheckList(C, *Dest, TEXT("actions"), Path + TEXT("handoff."), Known, Arrived)) return false;
	const FRow* Inputs = Obj(V, TEXT("session_inputs"));
	if (const FRow* List = Obj(V, TEXT("session_actions")))
		for (const FString& Action : SortedKeys(*List))
		{
			const FRow* Own = Inputs ? Obj(*Inputs, Action) : nullptr;
			TSet<FString> Answers;
			if (!CheckList(C, *List, *Action, Path + TEXT("session_actions."), Own ? WithInputs(Used, Own) : Known, Answers)) return false;
		}
	const FValue When = V.TryGetField(TEXT("ready_when"));
	if (!When) return true;
	if (const FString Reason = CheckCondition(C, When, C.Where, Path + TEXT("ready_when"), true); !Reason.IsEmpty()) return C.Fail(Reason);
	// The condition is asked before anybody has chosen anything.
	TSet<FString> Nothing;
	return CheckTerms(C, {When}, Asked, Nothing, Path + TEXT("ready_when"));
}

/** Changes of a single object to a shared verb. They pass the same checks as the verb itself. */
static bool CheckOverrides(FContext& C, const FRow& Shape, const FRow& Overrides)
{
	const FProof P{C, TEXT("invalid_definition")};
	const FRow* Verbs = Obj(Shape, TEXT("verbs"));
	for (const FString& Name : SortedKeys(Overrides))
	{
		const FString Place = TEXT("overrides.") + Name, In = Place + TEXT(".");
		const FRow* Own = Obj(Overrides, Name);
		const FRow* V = Verbs ? Obj(*Verbs, Name) : nullptr;
		if (!Own || !V) return P.At(Place);
		for (const FString& Field : SortedKeys(*Own))
			if (Field != TEXT("prompt") && Field != TEXT("icon") && Field != TEXT("args") && !Listed(Shape, TEXT("overridable"), Field)) return P.At(In + Field);
		auto Mixed = MakeShared<FRow>(*V);
		for (const auto& Field : Own->Values) Mixed->SetField(Field.Key, Field.Value);
		if (!CheckVerb(C, *Mixed, In, true) || !CheckLinks(C, Shape, *Mixed, In) || !CheckVerbSteps(C, Shape, *Mixed, In)) return false;
	}
	return true;
}

/** Check a shape and stamp its verbs. */
static bool Settle(FContext& C, FRow& Shape, bool bShared)
{
	const FProof P{C, TEXT("invalid_definition")};
	FRow& Verbs = Ensure(Shape, TEXT("verbs"));
	if (const FRow* Overrides = bShared ? nullptr : Obj(Shape, TEXT("overrides")))
	{
		// A presentation override of a single object cannot change custody or authorization.
		for (const FString& Name : SortedKeys(*Overrides))
		{
			const FRow* Own = Obj(*Overrides, Name);
			if (!Own || !Obj(Verbs, Name)) return P.At(TEXT("overrides.") + Name);
			for (const auto& Field : Own->Values)
			{
				if (Field.Key != TEXT("prompt") && Field.Key != TEXT("icon") && Field.Key != TEXT("args")) return P.At(TEXT("overrides.") + Name + TEXT(".") + Field.Key);
				Ensure(Verbs, Name).SetField(Field.Key, Field.Value);
			}
		}
		Shape.RemoveField(TEXT("overrides"));
	}
	if (Shape.HasField(TEXT("overrides"))) return P.At(TEXT("overrides"));
	if (!CheckShape(C, Shape)) return false;
	for (const FString& Name : SortedKeys(Verbs))
	{
		const FString Path = TEXT("verbs.") + Name + TEXT(".");
		if (!Id(Name) || !Obj(Verbs, Name)) return P.At(TEXT("verbs.") + Name);
		FRow& V = Ensure(Verbs, Name);
		if (!CheckVerb(C, V, Path, bShared) || !CheckLinks(C, Shape, V, Path) || !CheckVerbSteps(C, Shape, V, Path)) return false;
		V.RemoveField(TEXT("stamp"));
		V.SetStringField(TEXT("stamp"), StampOf(V));
	}
	TSet<FString> Answers;
	if (const FRow* Timers = Obj(Shape, TEXT("timers")))
		for (const FString& State : SortedKeys(*Timers)) if (!CheckList(C, *Obj(*Timers, State), TEXT("actions"), TEXT("timers.") + State + TEXT("."), ObjectTerms(Shape), Answers)) return false;
	C.Where.Reset();
	return true;
}

/** States that no verb and no timer leads to. The author sees them, nothing is refused. */
static TArray<FValue> Unreachable(const FRow& Shape)
{
	TSet<FString> Seen = {Str(Shape, TEXT("state"))};
	const FRow* Verbs = Obj(Shape, TEXT("verbs"));
	const FRow* Timers = Obj(Shape, TEXT("timers"));
	for (bool bMore = true; bMore;)
	{
		const int32 Before = Seen.Num();
		for (const auto& Pair : Verbs->Values)
		{
			const FRow& V = *AsRow(Pair.Value);
			bool bFrom = Seen.Contains(Str(V, TEXT("state")));
			for (const auto& From : Arr(V, TEXT("states"))) bFrom |= Seen.Contains(From->AsString());
			if (bFrom && V.HasField(TEXT("next"))) Seen.Add(Str(V, TEXT("next")));
			if (const FRow* Stock = Obj(V, TEXT("stock")); bFrom && Stock && Stock->HasField(TEXT("empty"))) Seen.Add(Str(*Stock, TEXT("empty")));
		}
		if (Timers) for (const auto& Pair : Timers->Values) if (Seen.Contains(FString(*Pair.Key)) && AsRow(Pair.Value)->HasField(TEXT("next"))) Seen.Add(Str(*AsRow(Pair.Value), TEXT("next")));
		bMore = Seen.Num() > Before;
	}
	TArray<FValue> Out;
	for (const auto& State : Arr(Shape, TEXT("states"))) if (!Seen.Contains(State->AsString())) Out.Add(State);
	return Out;
}

// --- Renames

static bool ValidRenames(const FRow& A, const FRow& Shape)
{
	if (!A.HasField(TEXT("renames"))) return true;
	const FRow* All = Obj(A, TEXT("renames"));
	if (!All) return false;
	for (const auto& Pair : All->Values)
	{
		const FRow* Names = AsRow(Pair.Value);
		if (!Names || (Pair.Key != TEXT("states") && Pair.Key != TEXT("verbs") && Pair.Key != TEXT("parts") && Pair.Key != TEXT("values"))) return false;
		for (const auto& Name : Names->Values)
		{
			const FString To = Str(*Names, FString(*Name.Key));
			if (!Id(FString(*Name.Key)) || !Id(To)) return false;
			if (Pair.Key == TEXT("verbs") ? !Obj(*Obj(Shape, TEXT("verbs")), To) : Pair.Key == TEXT("values") ? !Obj(Shape, TEXT("types")) || !Obj(Shape, TEXT("types"))->HasField(To) :
				Shape.HasField(Pair.Key) && !Listed(Shape, *Pair.Key, To)) return false;
		}
	}
	return true;
}

static void RenameKeys(FRow& Row, const TCHAR* Field, const FRow& Names)
{
	if (!Obj(Row, Field)) return;
	FRow& Map = Ensure(Row, Field);
	TMap<FString, FValue> Moved;
	for (const auto& Name : Names.Values)
		if (const FValue V = Map.TryGetField(FString(*Name.Key))) { Moved.Add(Str(Names, FString(*Name.Key)), V); Map.RemoveField(FString(*Name.Key)); }
	for (const auto& Pair : Moved) Map.SetField(Pair.Key, Pair.Value);
}

/** Row is a private copy of an object. */
static void Rename(FRow& Row, const FRow& Names)
{
	if (const FRow* States = Obj(Names, TEXT("states"))) Row.SetStringField(TEXT("state"), Str(*States, Str(Row, TEXT("state")), Str(Row, TEXT("state"))));
	if (const FRow* Parts = Obj(Names, TEXT("parts"))) RenameKeys(Row, TEXT("bindings"), *Parts);
	if (const FRow* Values = Obj(Names, TEXT("values"))) RenameKeys(Row, TEXT("values"), *Values);
	if (const FRow* Verbs = Obj(Names, TEXT("verbs"))) RenameKeys(Row, TEXT("overrides"), *Verbs);
}

/** A renamed verb keeps the counters of its old name, in this version and in all that follow. */
static void KeepCounters(const FRow& A, const FRow* Before, FRow& Shape)
{
	const FRow* All = Obj(A, TEXT("renames"));
	const FRow* Names = All ? Obj(*All, TEXT("verbs")) : nullptr;
	FRow& Verbs = Ensure(Shape, TEXT("verbs"));
	if (Names)
		for (const FString& From : SortedKeys(*Names))
		{
			const FRow* Old = Before ? Obj(*Before, From) : nullptr;
			if (FRow& V = Ensure(Verbs, Str(*Names, From)); !V.HasField(TEXT("counts_as"))) V.SetStringField(TEXT("counts_as"), Old ? Str(*Old, TEXT("counts_as"), From) : From);
		}
	if (Before)
		for (const FString& Name : SortedKeys(Verbs))
			if (const FRow* Old = Obj(*Before, Name); Old && Old->HasField(TEXT("counts_as")) && Obj(Verbs, Name) && !Obj(Verbs, Name)->HasField(TEXT("counts_as")))
				Ensure(Verbs, Name).SetStringField(TEXT("counts_as"), Str(*Old, TEXT("counts_as")));
}

/** The renames of one version for objects that follow later. They are kept as texts: an announced name is followed into
 * every map of verbs, and this one has to go on naming the old ones. */
static FValue Packed(const FRow& Names, int64 Revision)
{
	TArray<FValue> Texts;
	for (const FString& Kind : SortedKeys(Names))
		for (const FString& From : SortedKeys(*Obj(Names, Kind))) Texts.Add(MakeShared<FJsonValueString>(Kind + TEXT("/") + From + TEXT("/") + Str(*Obj(Names, Kind), From)));
	auto Row = MakeShared<FRow>();
	Row->SetNumberField(TEXT("revision"), Revision);
	Row->SetArrayField(TEXT("names"), Texts);
	return MakeShared<FJsonValueObject>(Row);
}
static TSharedRef<FRow> Unpacked(const FRow& Entry)
{
	auto Names = MakeShared<FRow>();
	for (const FValue& Text : Arr(Entry, TEXT("names")))
	{
		TArray<FString> Parts;
		Text->AsString().ParseIntoArray(Parts, TEXT("/"));
		if (Parts.Num() == 3) Ensure(*Names, Parts[0]).SetStringField(Parts[1], Parts[2]);
	}
	return Names;
}

/** What an object without values of its own shows of its definition. */
static FString Defaults(const FRow& Shape)
{
	FString Text;
	const FRow* Values = Obj(Shape, TEXT("values"));
	if (Values) for (const FValue& Name : Arr(Shape, TEXT("public"))) if (const FValue V = Values->TryGetField(Name->AsString()))
	{
		FRow Only;
		Only.SetField(Name->AsString(), V);
		Text += Json(Only);
	}
	return Text;
}

/** Claims on an object after its verbs changed. A renamed verb goes on under its new name. */
static void RenameClaims(FContext& C, const FRow& A, TFunctionRef<bool(const FString&)> Affects)
{
	const FRow* All = Obj(A, TEXT("renames"));
	const FRow* Verbs = All ? Obj(*All, TEXT("verbs")) : nullptr;
	const FRow* Parts = All ? Obj(*All, TEXT("parts")) : nullptr;
	const FRow* States = All ? Obj(*All, TEXT("states")) : nullptr;
	const FRow* Values = All ? Obj(*All, TEXT("values")) : nullptr;
	const FRow* Attempts = Family(*C.Root, TEXT("attempts"));
	if (!Attempts || (!Verbs && !Parts && !States && !Values)) return;
	for (const FString& Key : SortedKeys(*Attempts))
	{
		if (!Affects(Str(*Obj(*Family(*C.Root, TEXT("attempts")), Key), TEXT("object")))) continue;
		FRow& T = Ensure(Table(C, TEXT("attempts")), Key);
		if (Verbs) for (const TCHAR* Field : {TEXT("verb"), TEXT("tap")}) if (T.HasField(Field)) T.SetStringField(Field, Str(*Verbs, Str(T, Field), Str(T, Field)));
		if (Parts && T.HasField(TEXT("part"))) T.SetStringField(TEXT("part"), Str(*Parts, Str(T, TEXT("part")), Str(T, TEXT("part"))));
		if (States) for (const TCHAR* Field : {TEXT("result"), TEXT("state")}) if (T.HasField(Field)) T.SetStringField(Field, Str(*States, Str(T, Field), Str(T, Field)));
		if (Values) for (const TCHAR* Field : {TEXT("deal"), TEXT("tap_deal")}) RenameKeys(T, Field, *Values);
	}
}

/** A definition that has another ID now. Its objects and counters go along. */
static void MoveDefinition(FContext& C, const FString& Was, const FString& Key)
{
	const auto Shape = Clone(*Obj(*Family(*C.Root, TEXT("definitions")), Was));
	Table(C, TEXT("definitions")).RemoveField(Was);
	Table(C, TEXT("definitions")).SetObjectField(Key, Shape);
	const auto Move = [&C](const TCHAR* Name, TFunctionRef<FString(const FString&)> To)
	{
		const FRow* Rows = Family(*C.Root, Name);
		for (const FString& Old : Rows ? SortedKeys(*Rows) : TArray<FString>())
		{
			const FString New = To(Old);
			if (New == Old) continue;
			const auto Row = Clone(*Obj(*Family(*C.Root, Name), Old));
			Table(C, Name).RemoveField(Old);
			Table(C, Name).SetObjectField(New, Row);
		}
	};
	Move(TEXT("timers"), [&](const FString& Old) { return Old == TEXT("definition/") + Was ? TEXT("definition/") + Key : Old; });
	const FString From = TEXT("/definition/") + Was + TEXT("/"), To = TEXT("/definition/") + Key + TEXT("/");
	Move(TEXT("usage"), [&](const FString& Old) { return Old.Replace(*From, *To, ESearchCase::CaseSensitive); });
}

/** Tell every other feature about a new ID. The steps of this one may name it too, so nobody is left out. */
static bool Announce(FContext& C, const TCHAR* Kind, const FString& From, const FString& To)
{
	FRow A;
	A.SetStringField(TEXT("kind"), Kind);
	A.SetStringField(TEXT("from"), From);
	A.SetStringField(TEXT("to"), To);
	TGuardValue<FString> Everybody(C.Module, TEXT("rules"));
	TGuardValue<FString> Nobody(C.CallingFeature, TEXT("rules"));
	return C.Run(TEXT("rule_rename"), A);
}

/** A verb is only a word of its object. Another object that still uses it keeps the filters of others as they are. */
static bool VerbInUse(const FRow& Root, const FString& Verb)
{
	for (const TCHAR* Kind : {TEXT("definitions"), TEXT("instances")})
		if (const FRow* Rows = Family(Root, Kind))
			for (const auto& Pair : Rows->Values) if (const FRow* Verbs = Obj(*AsRow(Pair.Value), TEXT("verbs")); Verbs && Verbs->HasField(Verb)) return true;
	return false;
}

static bool AnnounceVerbs(FContext& C, const FRow& A)
{
	const FRow* All = Obj(A, TEXT("renames"));
	const FRow* Verbs = All ? Obj(*All, TEXT("verbs")) : nullptr;
	if (Verbs) for (const FString& From : SortedKeys(*Verbs)) if (const FString To = Str(*Verbs, From); To != From && !VerbInUse(*C.Root, From) && !Announce(C, TEXT("verb"), From, To)) return false;
	return true;
}

// --- Objects

FObject Find(const FRow& Root, const FString& Key, bool bRemoved)
{
	FObject O;
	O.Key = Key;
	O.Row = Hold(Family(Root, TEXT("instances")), Key);
	if (!O.Row) return O;
	if (Bool(*O.Row, TEXT("removed")))
	{
		if (bRemoved) O.Shape = O.Row;
		else O.Row.Reset();
		return O;
	}
	const FString Name = Str(*O.Row, TEXT("definition"));
	if (Name.IsEmpty()) { O.Shape = O.Row; return O; }
	O.Shape = Hold(Family(Root, TEXT("definitions")), Name);
	const int64 Seen = Int(*O.Row, TEXT("definition_revision"));
	if (!O.Shape || Seen == Int(*O.Shape, TEXT("revision"))) return O;
	auto Row = Clone(*O.Row);
	for (const auto& Entry : Arr(*O.Shape, TEXT("renames")))
		if (Int(*AsRow(Entry), TEXT("revision")) > Seen) Rename(*Row, *Unpacked(*AsRow(Entry)));
	// New values of the definition are news for everybody who looked at this object.
	if (const int64 News = Int(*O.Shape, TEXT("defaults")) - Int(*Row, TEXT("defaults")); News > 0)
	{
		Row->SetNumberField(TEXT("revision"), Int(*Row, TEXT("revision")) + News);
		Row->SetField(TEXT("defaults"), O.Shape->TryGetField(TEXT("defaults")));
	}
	Row->SetNumberField(TEXT("definition_revision"), Int(*O.Shape, TEXT("revision")));
	O.Row = Row;
	return O;
}

static const FRow* OldBucket(const FRow& Root, const FString& Name)
{
	// The first release kept the places of all objects in one row.
	const FRow* Bank = Family(Root, TEXT("bank"));
	const FRow* Buckets = Bank ? Obj(*Bank, TEXT("buckets")) : nullptr;
	return Buckets ? Obj(*Buckets, Name) : nullptr;
}

FRow& Edit(FContext& C, const FString& Key)
{
	const FObject O = Find(*C.Root, Key, true);
	FRow& Rows = Table(C, TEXT("instances"));
	const FRow* Stored = Obj(Rows, Key);
	// A translation is a private copy already.
	if (O.Row && Stored != O.Row.Get()) Rows.SetObjectField(Key, ConstCastSharedPtr<FRow>(O.Row));
	FRow& Row = Ensure(Rows, Key);
	if (O.Row && !Row.HasField(TEXT("capacity")) && !Row.HasField(TEXT("definition")) && !Bool(Row, TEXT("removed")))
	{
		const FRow* Old = OldBucket(*C.Root, Key);
		Row.SetNumberField(TEXT("capacity"), Old ? Int(*Old, TEXT("capacity"), 1) : 1);
		if (Old && Old->HasField(TEXT("holder_cap"))) Row.SetField(TEXT("holder_cap"), Old->TryGetField(TEXT("holder_cap")));
		MoveUsage(C, Key, Row);
		Row.RemoveField(TEXT("usage"));
	}
	return Row;
}

FPlace PlaceOf(const FRow& Root, const FString& Name)
{
	FPlace P;
	auto Read = [&P](const FRow& Row, const FRow* Base)
	{
		P.Capacity = Int(Row.HasField(TEXT("capacity")) || !Base ? Row : *Base, TEXT("capacity"), 1);
		P.HolderCap = Int(Row.HasField(TEXT("holder_cap")) || !Base ? Row : *Base, TEXT("holder_cap"), -1);
		P.Generation = Int(Row, TEXT("generation"), 1);
	};
	const FObject O = Find(Root, Name, true);
	if (O.Row)
	{
		if (O && !Bool(*O, TEXT("removed"))) Read(*O, O.Shape != O.Row ? O.Shape.Get() : O->HasField(TEXT("capacity")) ? nullptr : OldBucket(Root, Name));
		return P;
	}
	const FRow* Rows = Family(Root, TEXT("resources"));
	const FRow* Row = Rows ? Obj(*Rows, Name) : nullptr;
	if (!Row) Row = OldBucket(Root, Name);
	if (Row) Read(*Row, nullptr);
	return P;
}

/** True when claims hold more of a place than a new capacity allows. */
static bool Overfull(const FContext& C, const FString& Name, int64 Capacity)
{
	const FOccupancy Now(C, FString());
	return Now.Used.FindRef(Name) > Capacity;
}

static const TCHAR* const ShapeFields[] = {TEXT("kind"), TEXT("states"), TEXT("parts"), TEXT("public"), TEXT("types"), TEXT("verbs"), TEXT("timers"), TEXT("offer_ttl"), TEXT("capacity"), TEXT("holder_cap"), TEXT("reach"), TEXT("on_remove")};

static bool Numbers(const FRow& A)
{
	return OptionalIntegers(A, {TEXT("offer_ttl"), TEXT("capacity"), TEXT("holder_cap")}, 1, MAX_int32);
}

static bool SetAudience(FContext& C, const FRow& A, FRow& O)
{
	if (!A.HasField(TEXT("audience"))) return true;
	const FRow* Roles = Obj(A, TEXT("audience"));
	if (!Roles) return C.Fail(TEXT("invalid_object"));
	if (Roles->Values.Num() > 256) return C.Fail(TEXT("audience_limit"));
	for (const auto& P : Roles->Values) if (!Id(FString(*P.Key)) || !Id(Str(*Roles, FString(*P.Key)))) return C.Fail(TEXT("invalid_audience"));
	O.SetObjectField(TEXT("audience"), Clone(*Roles));
	const int64 Revision = Int(O, TEXT("access_revision")) + 1;
	O.SetNumberField(TEXT("access_revision"), Revision);
	C.Output->SetNumberField(TEXT("access_revision"), Revision);
	return true;
}

static bool RegisterObject(FContext& C, const FRow& A)
{
	const FString Object = Str(A, TEXT("object")), Name = Str(A, TEXT("definition"));
	const int64 Gen = Positive(A, TEXT("generation"), 1);
	const FRow* Verbs = Obj(A, TEXT("verbs"));
	const bool bShared = A.HasField(TEXT("definition"));
	if (!Trusted(C) || !Id(Object) || !Gen || !OptionalFields(A, EJson::Object, {TEXT("audience"), TEXT("overrides"), TEXT("values")}) || !OptionalIds(A, {TEXT("definition"), TEXT("state"), TEXT("owner")}) || !Numbers(A) ||
		(bShared ? A.HasField(TEXT("verbs")) : !Verbs || Verbs->Values.Num() > 64 || !A.HasField(TEXT("state")))) return C.Fail(TEXT("invalid_object"));
	const FRow* Rows = Family(*C.Root, TEXT("instances"));
	const FRow* Old = Rows ? Obj(*Rows, Object) : nullptr;
	if (Old && (!Bool(*Old, TEXT("removed")) || Int(*Old, TEXT("generation")) >= Gen)) return C.Fail(TEXT("object_in_use"));
	if (const FRow* Shared = Family(*C.Root, TEXT("resources")); Shared && Shared->HasField(Object)) return C.Fail(TEXT("busy_object"));
	auto O = MakeShared<FRow>();
	if (bShared)
	{
		const FHeld Shape = Hold(Family(*C.Root, TEXT("definitions")), Name);
		if (!Shape) return C.Fail(TEXT("missing_definition"));
		for (const TCHAR* Field : {TEXT("types"), TEXT("states"), TEXT("parts"), TEXT("public"), TEXT("timers"), TEXT("kind")}) if (A.HasField(Field)) return C.Fail(TEXT("invalid_object"));
		O->SetStringField(TEXT("definition"), Name);
		O->SetNumberField(TEXT("definition_revision"), Int(*Shape, TEXT("revision")));
		if (Shape->HasField(TEXT("defaults"))) O->SetField(TEXT("defaults"), Shape->TryGetField(TEXT("defaults")));
		// What has been set for the whole kind before the level brought this one.
		const FRow* Begins = Obj(*Shape, TEXT("begins"));
		O->SetStringField(TEXT("state"), Str(A, TEXT("state"), Begins ? Str(*Begins, TEXT("state"), Str(*Shape, TEXT("state"))) : Str(*Shape, TEXT("state"))));
		if (const FRow* Set = Begins ? Obj(*Begins, TEXT("values")) : nullptr) O->SetObjectField(TEXT("values"), Clone(*Set));
		const FRow Nothing;
		const FRow* Types = Obj(*Shape, TEXT("types"));
		const FRow* Values = Obj(A, TEXT("values"));
		const FRow* Overrides = Obj(A, TEXT("overrides"));
		const FProof P{C, TEXT("invalid_definition")};
		if (Shape->HasField(TEXT("states")) && !Listed(*Shape, TEXT("states"), Str(*O, TEXT("state")))) return P.At(TEXT("state"));
		if (Values && !Typed(Types ? *Types : Nothing, *Values)) return P.At(TEXT("values"));
		if (Overrides && !CheckOverrides(C, *Shape, *Overrides)) return false;
		if (Values) for (const auto& Pair : Values->Values) Ensure(*O, TEXT("values")).SetField(Pair.Key, Clone(Pair.Value));
		if (Overrides) O->SetObjectField(TEXT("overrides"), Clone(*Overrides));
	}
	else
	{
		for (const TCHAR* Field : ShapeFields) if (const FValue V = A.TryGetField(Field)) O->SetField(Field, V);
		for (const TCHAR* Field : {TEXT("state"), TEXT("values"), TEXT("overrides")}) if (const FValue V = A.TryGetField(Field)) O->SetField(Field, V);
		O = Clone(*O);
		if (!Settle(C, *O, false)) return false;
		if (!O->HasField(TEXT("kind"))) O->SetStringField(TEXT("kind"), TEXT("logical"));
		O->SetNumberField(TEXT("definition_revision"), 1);
	}
	for (const TCHAR* Field : {TEXT("capacity"), TEXT("holder_cap"), TEXT("offer_ttl"), TEXT("owner")}) if (const FValue V = A.TryGetField(Field)) O->SetField(Field, V);
	if (!bShared && !O->HasField(TEXT("capacity"))) O->SetNumberField(TEXT("capacity"), 1);
	if (!SetAudience(C, A, *O)) return false;
	O->SetStringField(TEXT("object"), Object);
	O->SetNumberField(TEXT("generation"), Gen);
	for (const TCHAR* Field : {TEXT("binding"), TEXT("revision"), TEXT("cycle")}) O->SetNumberField(Field, 1);
	Table(C, TEXT("instances")).SetObjectField(Object, O);
	Arm(C, Object);
	C.Output->SetNumberField(TEXT("generation"), Gen);
	return true;
}

static bool Resource(FContext& C, const FRow& A)
{
	const FString Name = Str(A, TEXT("resource"));
	if (!Trusted(C) || !Id(Name) || !OptionalIntegers(A, {TEXT("holder_cap"), TEXT("generation")}, 1, MAX_int32) || !OptionalFields(A, EJson::Boolean, {TEXT("close")})) return C.Fail(TEXT("bad_resource"));
	const FRow* Objects = Family(*C.Root, TEXT("instances"));
	const FPlace Old = PlaceOf(*C.Root, Name);
	const FOccupancy Now(C, FString());
	const int64 Used = Now.Used.FindRef(Name), Generation = Int(A, TEXT("generation"), FMath::Max<int64>(1, Old.Generation));
	if (Objects && Obj(*Objects, Name) && !Bool(*Obj(*Objects, Name), TEXT("removed")))
	{
		// The places of an object belong to the object. They can be changed here too, as in the first release.
		if (Bool(A, TEXT("close")) || (A.HasField(TEXT("generation")) && Generation != Old.Generation) || Used > Int(A, TEXT("capacity"), Old.Capacity) || Int(A, TEXT("capacity"), 1) < 1) return C.Fail(TEXT("bad_resource"));
		FRow& Places = Edit(C, Name);
		for (const TCHAR* Field : {TEXT("capacity"), TEXT("holder_cap")}) if (A.HasField(Field)) Places.SetField(Field, A.TryGetField(Field));
		CallNext(C);
		return C.Error.IsEmpty();
	}
	if (Bool(A, TEXT("close")))
	{
		if (!Old || Used) return C.Fail(TEXT("bad_resource"));
		Table(C, TEXT("resources")).RemoveField(Name);
		return true;
	}
	const int64 Capacity = Int(A, TEXT("capacity"), -1);
	if (Capacity < 0 || Capacity > MAX_int32 || Used > Capacity || Generation < Old.Generation || (Used && Generation != Old.Generation)) return C.Fail(TEXT("bad_resource"));
	auto Row = MakeShared<FRow>();
	Row->SetNumberField(TEXT("capacity"), Capacity);
	Row->SetNumberField(TEXT("generation"), Generation);
	if (A.HasField(TEXT("holder_cap"))) Row->SetField(TEXT("holder_cap"), A.TryGetField(TEXT("holder_cap")));
	Table(C, TEXT("resources")).SetObjectField(Name, Row);
	CallNext(C);
	return C.Error.IsEmpty();
}

// --- Changes of a definition

static bool Define(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("definition"));
	const FString Was = Str(A, TEXT("was"));
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Id(Key) || !OptionalIds(A, {TEXT("was")}) || !OptionalFields(A, EJson::Boolean, {TEXT("close"), TEXT("quarantine")}) || !Numbers(A)) return C.Fail(TEXT("invalid_definition"));
	if (!Was.IsEmpty())
	{
		const FRow* Known = Family(*C.Root, TEXT("definitions"));
		if (Was == Key || !Known || !Known->HasField(Was) || Known->HasField(Key)) return C.Fail(TEXT("invalid_rename"));
		MoveDefinition(C, Was, Key);
		if (!Announce(C, TEXT("interaction"), Was, Key)) return false;
	}
	const FHeld Old = Hold(Family(*C.Root, TEXT("definitions")), Key);
	const int64 Before = Old ? Int(*Old, TEXT("revision")) : 0;
	if (Int(A, TEXT("revision"), -1) != Before) return C.Fail(TEXT("stale_definition"));
	// Nothing but another name.
	if (!Was.IsEmpty() && !A.HasField(TEXT("verbs"))) { C.Output = MakeShared<FRow>(); C.Output->SetNumberField(TEXT("revision"), Before); return true; }
	TArray<FString> Users;
	if (const FRow* Rows = Family(*C.Root, TEXT("instances")))
		for (const FString& Object : SortedKeys(*Rows))
			if (const FRow& O = *Obj(*Rows, Object); Str(O, TEXT("definition")) == Key && !Bool(O, TEXT("removed"))) Users.Add(Object);
	if (Bool(A, TEXT("close")))
	{
		if (!Old) return C.Fail(TEXT("missing_definition"));
		if (Users.Num()) return C.Fail(TEXT("definition_in_use"));
		// Content of other features may register objects of it later.
		FRow Asked;
		Asked.SetStringField(TEXT("kind"), TEXT("interaction"));
		Asked.SetStringField(TEXT("id"), Key);
		if (!C.Run(TEXT("rule_uses"), Asked)) return false;
		if (const auto& Places = Arr(*C.Output, TEXT("places")); Places.Num()) { C.Where = Places[0]->AsString(); return C.Fail(TEXT("definition_in_use")); }
		C.Output = MakeShared<FRow>();
		Table(C, TEXT("definitions")).RemoveField(Key);
		if (const FRow* Timers = Family(*C.Root, TEXT("timers")); Timers && Timers->HasField(TEXT("definition/") + Key)) Table(C, TEXT("timers")).RemoveField(TEXT("definition/") + Key);
		return true;
	}
	if (!Obj(A, TEXT("verbs")) || Obj(A, TEXT("verbs"))->Values.Num() > 64 || !Id(Str(A, TEXT("state")))) return C.Fail(TEXT("invalid_definition"));
	auto Shape = MakeShared<FRow>();
	for (const TCHAR* Field : ShapeFields) if (const FValue V = A.TryGetField(Field)) Shape->SetField(Field, V);
	for (const TCHAR* Field : {TEXT("state"), TEXT("values"), TEXT("overridable")}) if (const FValue V = A.TryGetField(Field)) Shape->SetField(Field, V);
	Shape = Clone(*Shape);
	if (!ValidRenames(A, *Shape)) return C.Fail(TEXT("invalid_rename"));
	KeepCounters(A, Old ? Obj(*Old, TEXT("verbs")) : nullptr, *Shape);
	if (!Settle(C, *Shape, true)) return false;
	if (const int64 Shown = Old ? Int(*Old, TEXT("defaults")) + (Defaults(*Old) != Defaults(*Shape)) : 0) Shape->SetNumberField(TEXT("defaults"), Shown);
	auto Renames = Old ? Arr(*Old, TEXT("renames")) : TArray<FValue>();
	if (const FRow* Names = Obj(A, TEXT("renames")))
	{
		// Forget the renames that every object has taken over.
		int64 Seen = Before;
		for (const FString& User : Users) Seen = FMath::Min(Seen, Int(*Obj(*Family(*C.Root, TEXT("instances")), User), TEXT("definition_revision")));
		Renames.RemoveAll([Seen](const FValue& V) { return Int(*AsRow(V), TEXT("revision")) <= Seen; });
		if (Renames.Num() >= 64) return C.Fail(TEXT("rename_limit"));
		Renames.Add(Packed(*Names, Before + 1));
	}
	if (Renames.Num()) Shape->SetArrayField(TEXT("renames"), Renames);
	if (const FRow* Set = Old ? Obj(*Old, TEXT("begins")) : nullptr)
	{
		// What has been set for the whole kind stays, as far as the new version knows it.
		const auto Begins = Clone(*Set);
		if (const FRow* Names = Obj(A, TEXT("renames"))) Rename(*Begins, *Names);
		if (Str(*Begins, TEXT("state")).IsEmpty() || (Shape->HasField(TEXT("states")) && !Listed(*Shape, TEXT("states"), Str(*Begins, TEXT("state"))))) Begins->RemoveField(TEXT("state"));
		const FRow* Types = Obj(*Shape, TEXT("types"));
		if (const FRow* Values = Obj(*Begins, TEXT("values")); Values && (!Types || !Typed(*Types, *Values))) Begins->RemoveField(TEXT("values"));
		if (Begins->Values.Num()) Shape->SetObjectField(TEXT("begins"), Begins);
	}
	Shape->SetNumberField(TEXT("revision"), Before + 1);
	const bool bTimers = Shape->HasField(TEXT("timers")) && (!Old || !Old->HasField(TEXT("timers")) || !Same(*Old->TryGetField(TEXT("timers")), *Shape->TryGetField(TEXT("timers"))));
	Table(C, TEXT("definitions")).SetObjectField(Key, Shape);
	// The new revision is in place. Everything below looks at the objects through it, or refuses the whole change.
	int64 Lost = 0;
	const FOccupancy Now(C, FString());
	for (const FString& User : Users)
	{
		const FObject O = Find(*C.Root, User);
		if (Now.Used.FindRef(User) > PlaceOf(*C.Root, User).Capacity) return C.Fail(TEXT("capacity_in_use"));
		if (O->HasField(TEXT("bindings"))) DropParts(C, User);
		if (Known(O)) continue;
		if (!Bool(A, TEXT("quarantine"))) return C.Fail(TEXT("unmapped_state_") + Str(*O, TEXT("state")));
		++Lost;
	}
	TSet<FString> Affected(Users);
	RenameClaims(C, A, [&](const FString& Object) { return Affected.Contains(Object); });
	if (bTimers && Users.Num())
	{
		auto Row = MakeShared<FRow>();
		Row->SetNumberField(TEXT("at"), C.Now);
		Table(C, TEXT("timers")).SetObjectField(TEXT("definition/") + Key, Row);
	}
	Release(C, Affected);
	// The new version may have more places.
	CallNext(C);
	if (!AnnounceVerbs(C, A)) return false;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("revision"), Before + 1);
	C.Output->SetNumberField(TEXT("objects"), Users.Num());
	C.Output->SetNumberField(TEXT("quarantined"), Lost);
	if (const auto Lonely = Unreachable(*Shape); Lonely.Num()) C.Output->SetArrayField(TEXT("unreachable"), Lonely);
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("definition"), Key);
	if (!Was.IsEmpty()) Event->SetStringField(TEXT("was"), Was);
	for (const TCHAR* Field : {TEXT("revision"), TEXT("objects"), TEXT("quarantined")}) Event->SetField(Field, C.Output->TryGetField(Field));
	C.EmitOwned(TEXT("definition_changed"), Event);
	return C.Error.IsEmpty();
}

static bool Update(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object"));
	const FObject Old = Find(*C.Root, Key);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Old) return C.Fail(TEXT("unknown_object"));
	if (Bool(*Old, TEXT("retiring")) || (A.HasField(TEXT("generation")) && Int(A, TEXT("generation")) != Int(*Old, TEXT("generation"))) ||
		(A.HasField(TEXT("definition_revision")) && Int(A, TEXT("definition_revision")) != Int(*Old, TEXT("definition_revision"), 1))) return C.Fail(TEXT("stale_object"));
	if (!OptionalIds(A, {TEXT("definition"), TEXT("state")}) || !OptionalFields(A, EJson::Object, {TEXT("verbs"), TEXT("overrides"), TEXT("values"), TEXT("audience"), TEXT("types"), TEXT("timers")}) || !Numbers(A)) return C.Fail(TEXT("invalid_object"));
	FRow& O = Edit(C, Key);
	const FString Before = Str(O, TEXT("state"));
	const bool bSwitch = A.HasField(TEXT("definition")), bShared = bSwitch || O.HasField(TEXT("definition"));
	if (bShared)
	{
		for (const TCHAR* Field : {TEXT("verbs"), TEXT("types"), TEXT("states"), TEXT("parts"), TEXT("public"), TEXT("timers"), TEXT("kind")}) if (A.HasField(Field)) return C.Fail(TEXT("shared_definition"));
		if (bSwitch) O.SetStringField(TEXT("definition"), Str(A, TEXT("definition")));
		const FHeld Shape = Hold(Family(*C.Root, TEXT("definitions")), Str(O, TEXT("definition")));
		if (!Shape) return C.Fail(TEXT("missing_definition"));
		if (!ValidRenames(A, *Shape)) return C.Fail(TEXT("invalid_rename"));
		if (const FRow* Names = Obj(A, TEXT("renames"))) Rename(O, *Names);
		if (bSwitch)
		{
			// Places that the object did not choose for itself follow the definition.
			for (const TCHAR* Field : ShapeFields) O.RemoveField(Field);
			if (!A.HasField(TEXT("overrides"))) O.RemoveField(TEXT("overrides"));
			O.RemoveField(TEXT("defaults"));
			if (Shape->HasField(TEXT("defaults"))) O.SetField(TEXT("defaults"), Shape->TryGetField(TEXT("defaults")));
		}
		O.SetNumberField(TEXT("definition_revision"), Int(*Shape, TEXT("revision")));
		if (const FRow* Overrides = Obj(A, TEXT("overrides"))) O.SetObjectField(TEXT("overrides"), Clone(*Overrides));
		if (const FRow* Own = Obj(O, TEXT("overrides")); Own && !CheckOverrides(C, *Shape, *Own)) return false;
		if (const FRow* Values = Obj(A, TEXT("values")))
		{
			const FRow Nothing;
			const FRow* Types = Obj(*Shape, TEXT("types"));
			if (!Typed(Types ? *Types : Nothing, *Values)) return FProof{C, TEXT("invalid_definition")}.At(TEXT("values"));
			for (const auto& Pair : Values->Values) Ensure(O, TEXT("values")).SetField(Pair.Key, Pair.Value);
		}
	}
	else
	{
		auto Next = Clone(O);
		const FRow* Verbs = Obj(*Old, TEXT("verbs"));
		for (const TCHAR* Field : ShapeFields) if (const FValue V = A.TryGetField(Field)) Next->SetField(Field, V);
		if (A.HasField(TEXT("overrides"))) Next->SetField(TEXT("overrides"), A.TryGetField(TEXT("overrides")));
		if (!ValidRenames(A, *Next)) return C.Fail(TEXT("invalid_rename"));
		if (const FRow* Names = Obj(A, TEXT("renames"))) Rename(*Next, *Names);
		if (const FRow* Values = Obj(A, TEXT("values"))) for (const auto& Pair : Values->Values) Ensure(*Next, TEXT("values")).SetField(Pair.Key, Pair.Value);
		if (const FRow* Types = Obj(*Next, TEXT("types")); A.HasField(TEXT("types")) && Obj(*Next, TEXT("values")))
			for (const FString& Name : SortedKeys(*Obj(*Next, TEXT("values")))) if (!Types->HasField(Name)) Ensure(*Next, TEXT("values")).RemoveField(Name);
		if (A.HasField(TEXT("state"))) Next->SetStringField(TEXT("state"), Str(A, TEXT("state")));
		Next = Clone(*Next);
		KeepCounters(A, Verbs, *Next);
		if (Next->HasField(TEXT("states")) && !Listed(*Next, TEXT("states"), Str(*Next, TEXT("state")))) return C.Fail(TEXT("unmapped_state_") + Str(*Next, TEXT("state")));
		if (!Settle(C, *Next, false)) return false;
		Next->SetNumberField(TEXT("definition_revision"), Int(O, TEXT("definition_revision"), 1) + 1);
		O.Values = Next->Values;
	}
	if (A.HasField(TEXT("state"))) O.SetStringField(TEXT("state"), Str(A, TEXT("state")));
	for (const TCHAR* Field : {TEXT("capacity"), TEXT("holder_cap"), TEXT("offer_ttl")}) if (const FValue V = A.TryGetField(Field)) O.SetField(Field, V);
	if (!SetAudience(C, A, O)) return false;
	const FObject New = Find(*C.Root, Key);
	if (!Known(New)) return C.Fail(TEXT("unmapped_state_") + Str(*New, TEXT("state")));
	if (Overfull(C, Key, PlaceOf(*C.Root, Key).Capacity)) return C.Fail(TEXT("capacity_in_use"));
	RenameClaims(C, A, [&](const FString& Object) { return Object == Key; });
	// A new state, value or definition is a new thing to look at. A changed verb is noticed by its own stamp, and a new
	// name for the same state is no change.
	const FRow* Renames = Obj(A, TEXT("renames"));
	const FRow* States = Renames ? Obj(*Renames, TEXT("states")) : nullptr;
	const bool bState = (States ? Str(*States, Before, Before) : Before) != Str(*New, TEXT("state"));
	if (bState || bSwitch || A.HasField(TEXT("values"))) Edit(C, Key).SetNumberField(TEXT("revision"), Int(*New, TEXT("revision")) + 1);
	if (bState || A.HasField(TEXT("timers")) || bSwitch) Arm(C, Key);
	DropParts(C, Key);
	Release(C, {Key});
	CallNext(C);
	if (!AnnounceVerbs(C, A)) return false;
	const FObject Last = Find(*C.Root, Key);
	C.Output = MakeShared<FRow>();
	C.Output->SetStringField(TEXT("object"), Key);
	for (const TCHAR* Field : {TEXT("state"), TEXT("revision"), TEXT("definition_revision"), TEXT("access_revision")}) if (Last->HasField(Field)) C.Output->SetField(Field, Last->TryGetField(Field));
	C.Emit(TEXT("object_updated"), *C.Output);
	return C.Error.IsEmpty();
}

void Arm(FContext& C, const FString& Key)
{
	const FObject O = Find(*C.Root, Key);
	const FRow* Timers = O ? Obj(*O.Shape, TEXT("timers")) : nullptr;
	const FRow* T = Timers ? Obj(*Timers, Str(*O, TEXT("state"))) : nullptr;
	if (!T)
	{
		if (const FRow* Rows = Family(*C.Root, TEXT("timers")); Rows && Rows->HasField(Key)) Table(C, TEXT("timers")).RemoveField(Key);
		return;
	}
	auto Row = MakeShared<FRow>();
	Row->SetNumberField(TEXT("at"), FMath::Min(LastTick, C.Now + Int(*T, TEXT("after"))));
	Row->SetNumberField(TEXT("generation"), Int(*O, TEXT("generation")));
	Row->SetStringField(TEXT("state"), Str(*O, TEXT("state")));
	Table(C, TEXT("timers")).SetObjectField(Key, Row);
}

void Enter(FContext& C, const FString& Key, const FString& State, bool bRestock)
{
	FRow& O = Edit(C, Key);
	O.SetStringField(TEXT("state"), State);
	O.SetNumberField(TEXT("revision"), Int(O, TEXT("revision")) + 1);
	if (bRestock) O.SetNumberField(TEXT("cycle"), Int(O, TEXT("cycle")) + 1);
	Arm(C, Key);
}

static void EmitState(FContext& C, const FObject& O, const FString& Before, const TCHAR* Cause)
{
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("object"), O.Key);
	Event->SetStringField(TEXT("before"), Before);
	Event->SetStringField(TEXT("cause"), Cause);
	Event->SetStringField(TEXT("result"), Str(*O, TEXT("state")));
	for (const TCHAR* Field : {TEXT("state"), TEXT("generation"), TEXT("revision"), TEXT("cycle"), TEXT("definition")}) if (O->HasField(Field)) Event->SetField(Field, O->TryGetField(Field));
	C.EmitOwned(TEXT("state_changed"), Event);
}

/** Give up to 32 objects of a changed definition the timer that their state has now. */
static bool AdoptTimers(FContext& C, const FString& Entry)
{
	const FString Key = Entry.RightChop(11);
	const FString After = Str(*Obj(*Family(*C.Root, TEXT("timers")), Entry), TEXT("after"));
	const FRow* Rows = Family(*C.Root, TEXT("instances"));
	const TArray<FString> Names = Rows ? SortedKeys(*Rows) : TArray<FString>();
	FString Last;
	int32 Left = 32;
	for (const FString& Object : Names)
	{
		const FRow* Timers = Family(*C.Root, TEXT("timers"));
		if (Object.Compare(After, ESearchCase::CaseSensitive) <= 0 || (Timers && Timers->HasField(Object)) ||
			Str(*Obj(*Family(*C.Root, TEXT("instances")), Object), TEXT("definition")) != Key) continue;
		if (Left-- <= 0) break;
		Last = Object;
		Arm(C, Object);
	}
	FRow& Table_ = Table(C, TEXT("timers"));
	if (Left >= 0) Table_.RemoveField(Entry);
	else Ensure(Table_, Entry).SetStringField(TEXT("after"), Last);
	return true;
}

bool Ring(FContext& C, const FString& Key)
{
	if (Key.StartsWith(TEXT("definition/"), ESearchCase::CaseSensitive)) return AdoptTimers(C, Key);
	const FHeld Row = Hold(Family(*C.Root, TEXT("timers")), Key);
	const FObject O = Find(*C.Root, Key);
	Table(C, TEXT("timers")).RemoveField(Key);
	const FRow* Timers = O ? Obj(*O.Shape, TEXT("timers")) : nullptr;
	const FString Before = O ? Str(*O, TEXT("state")) : FString();
	const FHeld T = Hold(Timers, Before);
	if (!T || Int(*O, TEXT("generation")) != Int(*Row, TEXT("generation"))) return true;
	// No player is here. A step that names no owner means the owner of the object, or the object itself.
	TGuardValue<FString> Actor(C.Issuer, Str(*O, TEXT("owner"), Key));
	Enter(C, Key, Str(*T, TEXT("next"), Before), Bool(*T, TEXT("restock")));
	// The steps see the object as it is from now on, with the new filling.
	if (!Act(C, Arr(*T, TEXT("actions")), TermsOf(Find(*C.Root, Key), FRow()))) return false;
	// The steps may have removed or replaced the object.
	if (const FObject Now = Find(*C.Root, Key); Now && Int(*Now, TEXT("generation")) == Int(*Row, TEXT("generation"))) EmitState(C, Now, Before, TEXT("timer"));
	Release(C, {Key});
	return C.Error.IsEmpty();
}

static bool Timer(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object"));
	const FHeld Row = Hold(Family(*C.Root, TEXT("timers")), Key);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Row) return C.Fail(TEXT("missing_timer"));
	const int64 At = Int(A, TEXT("at"), C.Now);
	if (!OptionalFields(A, EJson::Boolean, {TEXT("drop")}) || !OptionalIntegers(A, {TEXT("at")}, C.Now)) return C.Fail(TEXT("invalid_timer"));
	if (Bool(A, TEXT("drop"))) { Table(C, TEXT("timers")).RemoveField(Key); return true; }
	FRow& Next = Ensure(Table(C, TEXT("timers")), Key);
	for (const TCHAR* Field : {TEXT("held"), TEXT("tries"), TEXT("reason")}) Next.RemoveField(Field);
	Next.SetNumberField(TEXT("at"), At);
	C.Output->SetNumberField(TEXT("at"), At);
	return true;
}

/** Set the state or typed values of an object, from the host or from an authored step. */
static bool SetValues(FContext& C, const FRow& A);

/** Every object of one kind. The level may bring some of them only later, and those begin like this too. */
static bool SetKind(FContext& C, const FRow& A)
{
	const FString Name = Str(A, TEXT("definition")), State = Str(A, TEXT("state"));
	const FRow* Known = Family(*C.Root, TEXT("definitions"));
	const FRow* Shape = Known ? Obj(*Known, Name) : nullptr;
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Shape) return C.Fail(TEXT("missing_definition"));
	const FRow* Values = Obj(A, TEXT("values"));
	const FRow* Types = Obj(*Shape, TEXT("types"));
	if (A.HasField(TEXT("object")) || A.HasField(TEXT("generation")) || A.HasField(TEXT("revision")) || !OptionalIds(A, {TEXT("state")}) || !OptionalFields(A, EJson::Object, {TEXT("values")}) ||
		(!State.IsEmpty() && Shape->HasField(TEXT("states")) && !Listed(*Shape, TEXT("states"), State)) || (Values && (!Types || !Typed(*Types, *Values)))) return C.Fail(TEXT("invalid_value"));
	{
		FRow& Begins = Ensure(Ensure(Table(C, TEXT("definitions")), Name), TEXT("begins"));
		if (!State.IsEmpty()) Begins.SetStringField(TEXT("state"), State);
		if (Values) for (const auto& Pair : Values->Values) Ensure(Begins, TEXT("values")).SetField(Pair.Key, Pair.Value);
	}
	int64 Count = 0;
	if (const FRow* Rows = Family(*C.Root, TEXT("instances")))
		for (const FString& Object : SortedKeys(*Rows))
		{
			const FRow* O = Obj(*Family(*C.Root, TEXT("instances")), Object);
			if (!O || Str(*O, TEXT("definition")) != Name || Bool(*O, TEXT("removed"))) continue;
			FRow One(A);
			One.RemoveField(TEXT("definition"));
			One.SetStringField(TEXT("object"), Object);
			if (!SetValues(C, One)) return false;
			++Count;
		}
	C.Output = MakeShared<FRow>();
	if (!State.IsEmpty()) C.Output->SetStringField(TEXT("state"), State);
	C.Output->SetNumberField(TEXT("count"), Count);
	return C.Error.IsEmpty();
}

static bool SetValues(FContext& C, const FRow& A)
{
	if (A.HasField(TEXT("definition"))) return SetKind(C, A);
	const FString Key = Str(A, TEXT("object"));
	const FObject O = Find(*C.Root, Key);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!O) return C.Fail(TEXT("unknown_object"));
	if ((A.HasField(TEXT("generation")) && Int(A, TEXT("generation")) != Int(*O, TEXT("generation"))) || (A.HasField(TEXT("revision")) && Int(A, TEXT("revision")) != Int(*O, TEXT("revision")))) return C.Fail(TEXT("stale_object"));
	const FRow* Values = Obj(A, TEXT("values"));
	const FRow* Types = Obj(*O.Shape, TEXT("types"));
	const FString Before = Str(*O, TEXT("state")), State = Str(A, TEXT("state"), Before);
	if (!OptionalIds(A, {TEXT("state")}) || !OptionalFields(A, EJson::Object, {TEXT("values")}) || !OptionalFields(A, EJson::Boolean, {TEXT("restock")}) ||
		(O.Shape->HasField(TEXT("states")) && !Listed(*O.Shape, TEXT("states"), State)) || (Values && (!Types || !Typed(*Types, *Values)))) return C.Fail(TEXT("invalid_value"));
	bool bSeen = false;
	if (Values)
		for (const auto& Pair : Values->Values)
		{
			const FValue Old = ValueOf(O, FString(*Pair.Key));
			if (Old && Same(*Old, *Pair.Value)) continue;
			bSeen |= Listed(*O.Shape, TEXT("public"), FString(*Pair.Key));
			Ensure(Edit(C, Key), TEXT("values")).SetField(Pair.Key, Pair.Value);
		}
	// The state that is there already is no change. Its timer runs on.
	if (State != Before || Bool(A, TEXT("restock"))) Enter(C, Key, State, Bool(A, TEXT("restock")));
	else if (bSeen) Edit(C, Key).SetNumberField(TEXT("revision"), Int(*O, TEXT("revision")) + 1);
	if (State != Before || bSeen || Bool(A, TEXT("restock")))
	{
		EmitState(C, Find(*C.Root, Key), Before, TEXT("set"));
		Release(C, {Key});
	}
	const FObject Now = Find(*C.Root, Key);
	C.Output = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("state"), TEXT("revision"), TEXT("cycle")}) C.Output->SetField(Field, Now->TryGetField(Field));
	return C.Error.IsEmpty();
}

static bool Owner(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("object")), Next = Str(A, TEXT("owner"));
	const FObject O = Find(*C.Root, Key);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!O) return C.Fail(TEXT("unknown_object"));
	const FString Before = Str(*O, TEXT("owner"));
	if (!OptionalIds(A, {TEXT("owner"), TEXT("from")}) || (A.HasField(TEXT("from")) && Str(A, TEXT("from")) != Before)) return C.Fail(TEXT("stale_owner"));
	FRow& Row = Edit(C, Key);
	if (Next.IsEmpty()) Row.RemoveField(TEXT("owner"));
	else Row.SetStringField(TEXT("owner"), Next);
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("object"), Key);
	Event->SetStringField(TEXT("before"), Before);
	Event->SetStringField(TEXT("owner"), Next);
	C.EmitOwned(TEXT("object_owner_changed"), Event);
	// What the former owner has open with the rights of an owner ends here.
	Release(C, {Key});
	return C.Error.IsEmpty();
}

void RegisterObjects()
{
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_register"), &RegisterObject, TEXT("host object:id state:id? verbs:object? definition:id? generation:count? kind:id? states:ids? parts:ids? types:object? values:object? public:ids? overrides:object? timers:object? audience:object? owner:id? capacity:count? holder_cap:count? offer_ttl:count? reach:number? on_remove:store|drop|refuse? > generation:int access_revision:int?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_define"), &Define, TEXT("host definition:id revision:int was:id? state:id? verbs:object? kind:id? states:ids? parts:ids? types:object? values:object? public:ids? overridable:ids? timers:object? capacity:count? holder_cap:count? offer_ttl:count? reach:number? on_remove:store|drop|refuse? renames:object? quarantine:bool? close:bool? > revision:int? objects:int? quarantined:int? unreachable:ids?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_update"), &Update, TEXT("host object:id generation:count? definition_revision:count? definition:id? state:id? verbs:object? kind:id? states:ids? parts:ids? types:object? values:object? public:ids? overrides:object? timers:object? audience:object? capacity:count? holder_cap:count? offer_ttl:count? reach:number? on_remove:store|drop|refuse? renames:object? > object:id state:id revision:int definition_revision:int access_revision:int?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_resource"), &Resource, TEXT("host resource:id capacity:int? generation:count? holder_cap:count? close:bool?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_set"), &SetValues, TEXT("host object:id? definition:id? generation:count? revision:count? state:id? values:object? restock:bool? > state:id? revision:int? cycle:int? count:int?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_owner"), &Owner, TEXT("host object:id owner:id? from:id?"));
	FESGContext::Register(TEXT("interactions"), TEXT("interaction_timer"), &Timer, TEXT("host object:id at:int? drop:bool? > at:int?"));
}
}
