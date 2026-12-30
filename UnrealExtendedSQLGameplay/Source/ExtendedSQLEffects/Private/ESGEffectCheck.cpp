// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"
#include "ESGEffectCurves.h"
#include "ESGEffectGrants.h"

namespace ESGEffects
{
static constexpr int32 MaxEntries = 64;

int64 Millis(const FJsonObject& D, const TCHAR* Seconds, const TCHAR* Ms)
{
	if (D.HasField(Ms)) return Int(D,Ms,-1);
	if (!D.HasField(Seconds)) return 0;
	const double N = Num(D,Seconds,-1);
	return N >= .0005 && N <= 2147483647. ? FMath::FloorToInt64(N * 1000 + .5) : -1;
}

FString Lifetime(const FJsonObject& D)
{
	return Str(D,TEXT("lifetime"),D.HasField(TEXT("seconds")) || D.HasField(TEXT("duration_ms")) ? TEXT("timed") : TEXT("instant"));
}

bool CheckRange(const FJsonObject& E)
{
	const auto& Range = Arr(E,TEXT("random"));
	if (Range.Num() != 2 || Range[0]->Type != EJson::Number || Range[1]->Type != EJson::Number ||
		(E.HasField(TEXT("whole")) && !E.HasTypedField<EJson::Boolean>(TEXT("whole")) && !OptionalIntegers(E,{TEXT("whole")},0,1))) return false;
	const double L = Range[0]->AsNumber(), H = Range[1]->AsNumber();
	if (!FMath::IsFinite(L) || !FMath::IsFinite(H) || L > H || L < MIN_int32 || H > MAX_int32) return false;
	return !(Bool(E,TEXT("whole")) || Int(E,TEXT("whole")) == 1) || (L == int32(L) && H == int32(H) && H-L < MAX_int32);
}

bool CurveValue(const FJsonObject& E, double At, double& Out)
{
	const auto& Points = Arr(E,TEXT("curve"));
	if (Points.Num() < 2) return false;
	const auto Shape = Str(E,TEXT("shape"),TEXT("linear"));
	const auto Outside = Str(E,TEXT("outside"),TEXT("stay"));
	auto Point = [&](int32 I, int32 K) { return Points[I]->AsArray()[K]->AsNumber(); };
	const int32 Last = Points.Num()-1;
	if (At < Point(0,0) || At > Point(Last,0))
	{
		if (Outside == TEXT("refuse")) return false;
		const int32 Edge = At < Point(0,0) ? 0 : Last;
		Out = Point(Edge,1);
		if (Outside == TEXT("stay") || Shape == TEXT("step")) return true;
		if (Shape == TEXT("smooth"))
		{
			Out += (At-Point(Edge,0))*Point(Edge,Edge ? 3 : 2);
			return true;
		}
	}
	int32 R = 1;
	while (R < Last && At > Point(R,0)) ++R;
	const int32 L = R-1;
	const double Width = Point(R,0)-Point(L,0), T = (At-Point(L,0))/Width;
	const double A = Point(L,1), B = Point(R,1);
	if (Shape == TEXT("step")) Out = T >= 1 ? B : A;
	else if (Shape == TEXT("smooth"))
	{
		const double U = 1-T;
		Out = (1+2*T)*U*U*A + T*U*U*Width*Point(L,3) + T*T*(3-2*T)*B - T*T*U*Width*Point(R,2);
	}
	else Out = A+(B-A)*T;
	return true;
}

// Give every random draw and every value that is read once a stable place in the program.
static void Places(FJsonObject& Node, const FString& Path)
{
	if (Node.HasField(TEXT("random"))) Node.SetStringField(TEXT("draw_slot"),Path);
	if (Str(Node,TEXT("when")) == TEXT("start")) Node.SetStringField(TEXT("slot"),Path);
	for (const auto& Pair : Node.Values)
	{
		if (Pair.Value->Type == EJson::Object) Places(*Pair.Value->AsObject(),Path + TEXT("/") + Pair.Key);
		if (Pair.Value->Type != EJson::Array) continue;
		int32 Index = 0;
		for (const auto& V : Pair.Value->AsArray())
		{
			if (V->Type == EJson::Object) Places(*V->AsObject(),Path + TEXT("/") + Pair.Key + TEXT("/") + LexToString(Index));
			++Index;
		}
	}
}
// A name that starts with an underline is a note of the author.
static void DropNotes(FJsonObject& Node)
{
	for (auto It = Node.Values.CreateIterator(); It; ++It)
	{
		if (FString(*It.Key()).StartsWith(TEXT("_"))) { It.RemoveCurrent(); continue; }
		if (It.Value()->Type == EJson::Object) DropNotes(*It.Value()->AsObject());
		else if (It.Value()->Type == EJson::Array)
			for (const auto& V : It.Value()->AsArray()) if (V->Type == EJson::Object) DropNotes(*V->AsObject());
	}
}

FRow Program(const FJsonObject& D)
{
	auto P = Clone(D);
	for (const TCHAR* K : {TEXT("do"),TEXT("owner"),TEXT("source"),TEXT("origin"),TEXT("generation"),TEXT("inputs"),TEXT("grant"),TEXT("level"),TEXT("copies"),
		TEXT("strength"),TEXT("seed"),TEXT("ordinal"),TEXT("remaining"),TEXT("next_in_ms"),TEXT("use"),TEXT("source_kind"),TEXT("others"),TEXT("calculated")}) P->RemoveField(K);
	DropNotes(*P);
	if (P->HasField(TEXT("effect_id")))
	{
		if (!P->HasField(TEXT("effect"))) P->SetField(TEXT("effect"),P->TryGetField(TEXT("effect_id")));
		P->RemoveField(TEXT("effect_id"));
	}
	if (P->HasField(TEXT("gives")))
	{
		auto Labels = Arr(*P,TEXT("labels"));
		for (const auto& V : Arr(*P,TEXT("gives"))) if (V->Type != EJson::String || !Has(Labels,V->AsString())) Labels.Add(V);
		P->SetArrayField(TEXT("labels"),Labels);
		P->RemoveField(TEXT("gives"));
	}
	if (const auto* Policy = Obj(*P,TEXT("stacking")); Policy && Policy->Values.IsEmpty()) P->RemoveField(TEXT("stacking"));
	for (const auto& V : Arr(*P,TEXT("shows")))
		if (V->Type == EJson::Object && V->AsObject()->HasField(TEXT("missing")))
		{
			auto& Show = *V->AsObject();
			if (!Show.HasField(TEXT("fallback"))) Show.SetField(TEXT("fallback"),Show.TryGetField(TEXT("missing")));
			Show.RemoveField(TEXT("missing"));
		}
	Places(*P,TEXT("program"));
	return P;
}

bool NeedsSeed(const FJsonObject& Node)
{
	if (Node.HasField(TEXT("random"))) return true;
	for (const auto& Pair : Node.Values)
	{
		if (Pair.Value->Type == EJson::Object && NeedsSeed(*Pair.Value->AsObject())) return true;
		if (Pair.Value->Type == EJson::Array)
			for (const auto& V : Pair.Value->AsArray())
				if (V->Type == EJson::Object && NeedsSeed(*V->AsObject())) return true;
	}
	return false;
}

/** Where an amount stands decides what it may read. */
enum EWhere : uint32 { Anywhere = 0, Living = 1, KnowsHit = 2, IsInput = 4, IsShow = 8, IsLoop = 16, IsFixed = 32, KnowsTick = 64 };

/** Walks a definition and stops at the first mistake. Field names its place, Reason the kind. */
struct FCheck
{
	bool bStored = false;
	const FJsonObject* Whole = nullptr;
	FString Field, Reason;

	bool Bad(const FString& Path, const TCHAR* Why = nullptr)
	{
		if (Field.IsEmpty()) Field = Path;
		if (Why && Reason.IsEmpty()) Reason = Why;
		return false;
	}
	bool Blame(const TCHAR* Why, const FString& Path) { Bad(Path); if (Reason.IsEmpty()) Reason = Why; return false; }

	/** A misspelled field would otherwise be a rule that nobody misses until it matters. */
	bool Keys(const FJsonObject& O, const FString& Path, const TCHAR* Words, const TCHAR* More = TEXT(""))
	{
		if (bStored) return true;
		for (const FString& Key : World::SortedKeys(O))
			if (!Key.StartsWith(TEXT("_")) && !Listed(Words,Key) && !Listed(More,Key)) return Bad(Path.IsEmpty() ? Key : Path + TEXT("/") + Key,TEXT("unknown_field"));
		return true;
	}
	bool Words(const FJsonObject& O, const FString& Key, const FString& Path, int32 Most = 256)
	{
		return (IdList(O,Key) && (bStored || Arr(O,Key).Num() <= Most)) || Bad(Path + TEXT("/") + Key);
	}
	bool Bounds(const FJsonObject& E, const TCHAR* Low, const TCHAR* High, const FString& Path)
	{
		if (!OptionalFields(E,EJson::Number,{Low,High})) return Bad(Path + TEXT("/") + (E.HasField(Low) && !E.HasTypedField<EJson::Number>(Low) ? Low : High));
		return Num(E,Low,-1.e100) <= Num(E,High,1.e100) || Bad(Path + TEXT("/") + High);
	}

	/** Factors of the longest product, or -1 after a mistake. A constant has none. */
	int32 Amount(const FJsonObject& Holder, const FString& Key, const FString& Path, uint32 Where, int32 Depth = 0)
	{
		const FString Here = Path + TEXT("/") + Key;
		if (Holder.HasTypedField<EJson::Number>(Key))
		{
			if (FMath::Abs(Num(Holder,Key,1.e101)) <= 1.e100) return 0;
			Bad(Here);
			return -1;
		}
		const auto* E = Obj(Holder,Key);
		if (!E || Depth > 8) { Bad(Here); return -1; }
		const int32 Factors = Expression(*E,Here,Where,Depth,false);
		if (Factors > 3) { Bad(Here,TEXT("formula_too_large")); return -1; }
		return Factors;
	}

	static const TCHAR* SourceOf(const FJsonObject& E, bool bCondition, int32& Count)
	{
		const TCHAR* Found = nullptr;
		for (const TCHAR* K : {TEXT("given"),TEXT("attribute"),TEXT("curve"),TEXT("level"),TEXT("copies"),TEXT("stacks"),TEXT("hit"),TEXT("random"),TEXT("number"),TEXT("call"),TEXT("component")})
			if (E.HasField(K)) { Found = K; ++Count; }
		return Found;
	}

	int32 Expression(const FJsonObject& E, const FString& Path, uint32 Where, int32 Depth, bool bCondition)
	{
		auto Wrong = [&](const TCHAR* Key, const TCHAR* Why = nullptr) { Bad(Path + TEXT("/") + Key,Why); return -1; };
		int32 Count = 0;
		const TCHAR* Kind = SourceOf(E,bCondition,Count);
		if (Count != 1) { Bad(Path); return -1; }
		const FString Name(Kind);
		const TCHAR* Own = Name == TEXT("attribute") ? TEXT("attribute of read only_from changed_by") : Name == TEXT("curve") ? TEXT("curve at shape outside") :
			Name == TEXT("given") ? TEXT("given default") : Name == TEXT("random") ? TEXT("random whole draw_slot") : Name == TEXT("call") ? TEXT("call out version with settings") :
			Name == TEXT("component") ? TEXT("component out") : Kind;
		if (!bCondition && !Keys(E,Path,TEXT("before times plus least most when slot"),Own)) return -1;
		if (!Choice(E,TEXT("when"),TEXT("start tick always"))) return Wrong(TEXT("when"));
		const FString When = Str(E,TEXT("when"));
		if ((Where & Living) && When == TEXT("tick")) return Wrong(TEXT("when"));
		if (!Bounds(E,TEXT("least"),TEXT("most"),Path)) return -1;
		int32 Factors = 1;
		if (Name == TEXT("given") || Name == TEXT("component"))
		{
			if (!Id(Str(E,Kind))) return Wrong(Kind);
			if (E.HasField(TEXT("default")) && (Name != TEXT("given") || !E.HasTypedField<EJson::Number>(TEXT("default")) || FMath::Abs(Num(E,TEXT("default"),1.e101)) > 1.e100)) return Wrong(TEXT("default"));
			if (Name == TEXT("component") && (!Id(Str(E,TEXT("out"))) || (!bStored && !DeclaresComponent(Str(E,Kind))))) return Wrong(Id(Str(E,TEXT("out"))) ? Kind : TEXT("out"));
		}
		else if (Name == TEXT("attribute"))
		{
			if (!Id(Str(E,Kind))) return Wrong(Kind);
			if (!OptionalIds(E,{TEXT("of")})) return Wrong(TEXT("of"));
			if ((Where & IsInput) && Str(E,TEXT("of")) == TEXT("striker")) return Wrong(TEXT("of"));
			if (!Choice(E,TEXT("read"),TEXT("value final amount base bonus earned share"))) return Wrong(TEXT("read"));
			if (!IdList(E,TEXT("only_from"))) return Wrong(TEXT("only_from"));
			if (E.HasField(TEXT("changed_by")))
			{
				const auto& Changes = Arr(E,TEXT("changed_by"));
				if (Changes.IsEmpty() || Changes.Num() > 16) return Wrong(TEXT("changed_by"));
				for (int32 I=0; I<Changes.Num(); ++I)
				{
					const FString Place = Path + TEXT("/changed_by/") + LexToString(I);
					if (Changes[I]->Type != EJson::Object) { Bad(Place); return -1; }
					const auto& Change = *Changes[I]->AsObject();
					if (!Keys(Change,Place,TEXT("op amount layer"))) return -1;
					if (!Choice(Change,TEXT("op"),TEXT("add percent percent_less multiply divide add_last set")) || !OptionalIntegers(Change,{TEXT("layer")})) { Bad(Place + TEXT("/op")); return -1; }
					if (Amount(Change,TEXT("amount"),Place,Where,Depth+1) < 0) return -1;
				}
			}
		}
		else if (Name == TEXT("random"))
		{
			if (!CheckRange(E) || (Where & (IsInput | IsLoop))) return Wrong(Kind);
			if ((Where & Living) && When != TEXT("start")) return Wrong(TEXT("when"));
		}
		else if (Name == TEXT("curve"))
		{
			if (Where & IsInput) return Wrong(Kind);
			if (!Choice(E,TEXT("shape"),TEXT("linear step smooth"))) return Wrong(TEXT("shape"));
			if (!Choice(E,TEXT("outside"),TEXT("stay extend refuse"))) return Wrong(TEXT("outside"));
			if (!ValidCurve(Arr(E,Kind),Str(E,TEXT("shape")) == TEXT("smooth") ? 4 : 2)) return Wrong(Kind);
			if (Amount(E,TEXT("at"),Path,Where,Depth+1) < 0) return -1;
		}
		else if (Name == TEXT("call"))
		{
			if (!Call(E,Path,Where,Depth)) return -1;
		}
		else
		{
			// A coefficient for the level, the copies, the stacks or the hit.
			if (!E.HasTypedField<EJson::Number>(Kind) || (Name == TEXT("hit") && !bStored && !(Where & KnowsHit)) ||
				(Name == TEXT("stacks") && (Where & IsInput))) return Wrong(Kind);
			if (Name == TEXT("number")) Factors = 0;
		}
		if ((Where & IsInput) && When != TEXT("") && !(Name == TEXT("attribute") && When == TEXT("start"))) return Wrong(TEXT("when"));
		// times * (before + input) + plus
		int32 Parts[3] = {0,0,0};
		int32 Index = 0;
		for (const TCHAR* K : {TEXT("before"),TEXT("times"),TEXT("plus")})
		{
			if (E.HasField(K) && (Parts[Index] = Amount(E,K,Path,Where,Depth+1)) < 0) return -1;
			++Index;
		}
		return FMath::Max(Parts[1] + FMath::Max(Parts[0],Factors),Parts[2]);
	}

	bool DeclaresComponent(const FString& Key) const
	{
		if (!Whole) return true;
		return Arr(*Whole,TEXT("components")).ContainsByPredicate([&](const auto& V)
			{ return V->Type == EJson::Object && Str(*V->AsObject(),TEXT("key"),Str(*V->AsObject(),TEXT("component"))) == Key; });
	}

	/** A result that the host brings for a name in calculates, or a registered pure function. */
	bool Call(const FJsonObject& E, const FString& Path, uint32 Where, int32 Depth)
	{
		const FString Name = Str(E,TEXT("call"));
		if (!Id(Name)) return Bad(Path + TEXT("/call"));
		if (Whole)
			for (const auto& V : Arr(*Whole,TEXT("calculates")))
			{
				if (V->Type != EJson::Object || Str(*V->AsObject(),TEXT("name")) != Name) continue;
				const auto& Entry = *V->AsObject();
				if (E.HasField(TEXT("with")) || E.HasField(TEXT("settings")) || E.HasField(TEXT("version"))) return Bad(Path + TEXT("/with"));
				const auto* Outputs = Obj(Entry,TEXT("outputs"));
				if (!Id(Str(E,TEXT("out"))) || !Outputs || !Outputs->HasField(Str(E,TEXT("out")))) return Bad(Path + TEXT("/out"));
				// A value of each tick exists only while that tick strikes.
				return Str(Entry,TEXT("when")) != TEXT("tick") || (Where & KnowsTick) || Bad(Path + TEXT("/call"));
			}
		if (bStored) return true;
		if ((Where & IsInput) || !HasFunction(Name,int32(Int(E,TEXT("version"))))) return Bad(Path + TEXT("/call"),TEXT("unknown_calculation"));
		if (!GivesOutput(Name,int32(Int(E,TEXT("version"))),Str(E,TEXT("out")))) return Bad(Path + TEXT("/out"));
		if (!OptionalFields(E,EJson::Object,{TEXT("with"),TEXT("settings")})) return Bad(Path + TEXT("/with"));
		if (const auto* With = Obj(E,TEXT("with")))
		{
			if (With->Values.Num() > 16) return Bad(Path + TEXT("/with"));
			for (const FString& Key : World::SortedKeys(*With))
				if (!Id(Key) || Amount(*With,Key,Path + TEXT("/with"),Where,Depth+1) < 0) return Bad(Path + TEXT("/with/") + Key);
		}
		if (const auto* Settings = Obj(E,TEXT("settings")))
			for (const FString& Key : World::SortedKeys(*Settings))
				if (!Id(Key) || !Settings->HasTypedField<EJson::Number>(Key) || FMath::Abs(Num(*Settings,Key,1.e101)) > 1.e100) return Bad(Path + TEXT("/settings/") + Key);
		return true;
	}

	bool Condition(const FJsonObject& Q, const FString& Path, uint32 Where, int32 Depth = 0, bool bRemoval = false)
	{
		if (Depth >= 12) return Bad(Path);
		if (!Keys(Q,Path,TEXT("all any not there label effect exists set of at_least at_most least_level most_level ids effects sources kinds origins changes tags labels origin_labels origin_now why"),
			bRemoval ? TEXT("count stacks own whole attribute read only_from times plus before given level copies call out version with settings component changed_by") :
			TEXT("attribute read only_from times plus before least most given level copies stacks hit number random whole draw_slot slot curve at shape outside call out version with settings component changed_by when"))) return false;
		for (const TCHAR* K : {TEXT("there"),TEXT("of"),TEXT("label"),TEXT("effect"),TEXT("exists"),TEXT("set"),TEXT("why")})
			if (!OptionalIds(Q,{K})) return Bad(Path + TEXT("/") + K);
		if (!Bounds(Q,TEXT("least_level"),TEXT("most_level"),Path)) return false;
		bool bKnown = false;
		for (const TCHAR* K : {TEXT("there"),TEXT("label"),TEXT("effect"),TEXT("exists"),TEXT("set"),TEXT("least_level"),TEXT("most_level")}) bKnown |= Q.HasField(K);
		if (bRemoval)
		{
			if (!OptionalIntegers(Q,{TEXT("count"),TEXT("stacks")},1,128) || (Q.HasField(TEXT("count")) && Q.HasField(TEXT("stacks")))) return Bad(Path + TEXT("/count"));
			if (!OptionalFields(Q,EJson::Boolean,{TEXT("own"),TEXT("whole")})) return Bad(Path + TEXT("/whole"));
		}
		int32 Sources = 0;
		SourceOf(Q,true,Sources);
		if (bRemoval && Q.HasField(TEXT("stacks"))) --Sources;
		const bool bBounds = Q.HasField(TEXT("at_least")) || Q.HasField(TEXT("at_most"));
		if (Sources)
		{
			auto Operand = MakeShared<FJsonObject>(Q);
			if (bRemoval) Operand->RemoveField(TEXT("stacks"));
			if (Expression(*Operand,Path,Where,Depth,true) < 0) return false;
			// Without a bound an attribute only has to exist and a result only has to differ from zero.
			if (!bBounds && !Q.HasField(TEXT("attribute")) && !Q.HasField(TEXT("call")) && !Q.HasField(TEXT("component"))) return Bad(Path + TEXT("/at_least"));
			bKnown = true;
		}
		else if (bBounds && int32(Q.HasField(TEXT("label"))) + int32(Q.HasField(TEXT("effect"))) != 1) return Bad(Path + TEXT("/at_least"));
		if (bBounds)
		{
			for (const TCHAR* K : {TEXT("at_least"),TEXT("at_most")})
				if (Q.HasField(K) && Amount(Q,K,Path,Where,Depth+1) < 0) return false;
			if (Q.HasTypedField<EJson::Number>(TEXT("at_least")) && Q.HasTypedField<EJson::Number>(TEXT("at_most")) && Num(Q,TEXT("at_least")) > Num(Q,TEXT("at_most"))) return Bad(Path + TEXT("/at_most"));
		}
		if (Q.HasField(TEXT("not")))
		{
			const auto* Child = Obj(Q,TEXT("not"));
			if (!Child || !Condition(*Child,Path + TEXT("/not"),Where,Depth+1)) return Bad(Path + TEXT("/not"));
			bKnown = true;
		}
		for (const TCHAR* K : {TEXT("all"),TEXT("any")})
		{
			if (!Q.HasField(K)) continue;
			const auto& Parts = Arr(Q,K);
			if (Parts.IsEmpty() || Parts.Num() > 64) return Bad(Path + TEXT("/") + K);
			for (int32 I=0; I<Parts.Num(); ++I)
			{
				const FString Place = Path + TEXT("/") + K + TEXT("/") + LexToString(I);
				if (Parts[I]->Type != EJson::Object || !Condition(*Parts[I]->AsObject(),Place,Where,Depth+1)) return Bad(Place);
			}
			bKnown = true;
		}
		for (const TCHAR* K : {TEXT("ids"),TEXT("effects"),TEXT("sources"),TEXT("kinds"),TEXT("origins"),TEXT("changes")})
		{
			if (!Q.HasField(K)) continue;
			if (!IdList(Q,K) || Arr(Q,K).IsEmpty()) return Bad(Path + TEXT("/") + K);
			bKnown = true;
		}
		for (const TCHAR* K : {TEXT("tags"),TEXT("labels"),TEXT("origin_labels"),TEXT("origin_now")})
		{
			if (!Q.HasField(K)) continue;
			const auto* Mask = Obj(Q,K);
			if (!Mask || Mask->Values.IsEmpty()) return Bad(Path + TEXT("/") + K);
			for (const auto& Pair : Mask->Values)
				if (!Listed(TEXT("all any none"),FString(*Pair.Key)) || !IdList(*Mask,FString(*Pair.Key)) || Arr(*Mask,FString(*Pair.Key)).IsEmpty()) return Bad(Path + TEXT("/") + K + TEXT("/") + FString(*Pair.Key));
			bKnown = true;
		}
		return bKnown || Bad(Path);
	}
	bool Optional(const FJsonObject& O, const TCHAR* Key, const FString& Path, uint32 Where)
	{
		if (!O.HasField(Key)) return true;
		const auto* Q = Obj(O,Key);
		return Q ? Condition(*Q,Path + TEXT("/") + Key,Where) : Bad(Path + TEXT("/") + Key);
	}

	bool Calculations(const FJsonObject& D, bool bPeriodic);
	bool Entries(const FJsonObject& D, const FString& Life, bool bPeriodic);
	bool Shows(const FJsonObject& D, const FString& Life, bool bTicks);
	bool Starts(const FJsonObject& D, const FString& Life, bool bTicks);
	bool Stacking(const FJsonObject& D, const FString& Life);
	bool Reachable(const FJsonObject& D, const FJsonObject& Row, const FString& Life, bool bTicks);
	bool ShowNumber(const FJsonObject& Show, const FJsonObject& Values, const FString& Key, const FString& Path, uint32 Where);
	bool Circular(const FJsonObject& D);
	bool Program(const FJsonObject& D);
};

bool FCheck::Reachable(const FJsonObject& D, const FJsonObject& Row, const FString& Life, bool bTicks)
{
	const auto Moment = Str(Row,TEXT("on"));
	if (!Row.HasField(TEXT("on"))) return true;
	if (!Listed(TEXT("applied first stacked full ticked altered held resumed lost over removed ended"),Moment)) return false;
	if (Life == TEXT("instant")) return Listed(TEXT("applied first ticked"),Moment);
	if (Moment == TEXT("ticked") && !bTicks) return false;
	if (Moment == TEXT("altered") && Arr(D,TEXT("alters")).IsEmpty()) return false;
	if (Moment == TEXT("over") && Life != TEXT("timed")) return false;
	if (Listed(TEXT("lost stacked full"),Moment))
	{
		const auto* Stack = StackingOf(D);
		if (!Stack || Str(*Stack,TEXT("by")) == TEXT("none") || Bool(Row,TEXT("first"))) return false;
		if (Moment != TEXT("full") && Int(*Stack,TEXT("max"),1) < 2) return false;
	}
	return true;
}

bool FCheck::ShowNumber(const FJsonObject& Show, const FJsonObject& Values, const FString& Key, const FString& Path, uint32 Where)
{
	const auto* E = Obj(Values,Key);
	if (!E || (!E->HasField(TEXT("change")) && !E->HasField(TEXT("group")))) return Amount(Values,Key,Path,Where) >= 0;
	const FString Here = Path + TEXT("/") + Key;
	const bool bDelta = E->HasField(TEXT("change"));
	if (bDelta == E->HasField(TEXT("group")) || !OptionalFields(*E,EJson::Number,{TEXT("before"),TEXT("times"),TEXT("plus")}) || !Keys(*E,Here,TEXT("change group before times plus"))) return Bad(Here);
	return (bDelta ? Str(Show,TEXT("on")) == TEXT("ticked") && Id(Str(*E,TEXT("change"))) : Int(*E,TEXT("group")) == 1) || Bad(Here);
}

bool FCheck::Calculations(const FJsonObject& D, bool bPeriodic)
{
	if (!OptionalFields(D,EJson::Array,{TEXT("calculates")}) || Arr(D,TEXT("calculates")).Num() > 8) return Bad(TEXT("calculates"));
	TSet<FString> Names;
	int32 Index = 0;
	for (const auto& V : Arr(D,TEXT("calculates")))
	{
		const FString Path = TEXT("calculates/") + LexToString(Index++);
		if (V->Type != EJson::Object) return Bad(Path);
		const auto& Entry = *V->AsObject();
		const auto Name = Str(Entry,TEXT("name"));
		const auto* Outputs = Obj(Entry,TEXT("outputs"));
		if (!Keys(Entry,Path,TEXT("name outputs version when world call revision of with settings"))) { Reason = TEXT("invalid_calculation"); return false; }
		if (!Id(Name) || Names.Contains(Name)) return Bad(Path + TEXT("/name"));
		if (!Outputs || Outputs->Values.IsEmpty() || Outputs->Values.Num() > 16) return Bad(Path + TEXT("/outputs"));
		if (Int(Entry,TEXT("version")) < 1 || Int(Entry,TEXT("version")) > MAX_int32) return Bad(Path + TEXT("/version"));
		if (Entry.HasField(TEXT("world")) == Entry.HasField(TEXT("call"))) return Bad(Path + TEXT("/call"));
		if (!Choice(Entry,TEXT("when"),TEXT("start tick")) || (Str(Entry,TEXT("when")) == TEXT("tick") && !bPeriodic)) return Bad(Path + TEXT("/when"));
		if (!OptionalIds(Entry,{TEXT("world"),TEXT("call"),TEXT("revision"),TEXT("of")}) || !OptionalFields(Entry,EJson::Object,{TEXT("with"),TEXT("settings")})) return Bad(Path);
		Names.Add(Name);
		for (const auto& Output : Outputs->Values)
			if (!Id(FString(*Output.Key)) || !Listed(TEXT("number whole"),Str(*Outputs,FString(*Output.Key)))) return Bad(Path + TEXT("/outputs/") + FString(*Output.Key));
		if (Entry.HasField(TEXT("call")) && (Entry.HasField(TEXT("revision")) || Entry.HasField(TEXT("of")))) return Bad(Path + TEXT("/revision"));
		if (Entry.HasField(TEXT("world")) && (!Id(Str(Entry,TEXT("revision"))) || Str(Entry,TEXT("revision")) == Str(Entry,TEXT("world")) || Str(Entry,TEXT("of")) == TEXT("striker") ||
			Outputs->Values.Num() != 1 || !Outputs->HasField(TEXT("value")) || Entry.HasField(TEXT("with")) || Entry.HasField(TEXT("settings")))) return Bad(Path + TEXT("/revision"));
		if (const auto* Inputs = Obj(Entry,TEXT("with")))
		{
			if (Inputs->Values.Num() > 16) return Bad(Path + TEXT("/with"));
			for (const FString& Key : World::SortedKeys(*Inputs))
				if (!Id(Key) || Amount(*Inputs,Key,Path + TEXT("/with"),IsInput) < 0) return Bad(Path + TEXT("/with/") + Key);
		}
		if (const auto* Settings = Obj(Entry,TEXT("settings")))
		{
			if (Settings->Values.Num() > 16) return Bad(Path + TEXT("/settings"));
			for (const FString& Key : World::SortedKeys(*Settings))
				if (!Id(Key) || FMath::Abs(Num(*Settings,Key,1.e101)) > 1.e100) return Bad(Path + TEXT("/settings/") + Key);
		}
		// Nobody would ever ask for the result of an entry that no formula names.
		TFunction<bool(const FJsonObject&)> Uses = [&](const FJsonObject& Node)
		{
			if (Str(Node,TEXT("call")) == Name && !Node.HasField(TEXT("outputs"))) return true;
			for (const auto& Pair : Node.Values)
			{
				if (Pair.Value->Type == EJson::Object && Uses(*Pair.Value->AsObject())) return true;
				if (Pair.Value->Type == EJson::Array)
					for (const auto& Child : Pair.Value->AsArray()) if (Child->Type == EJson::Object && Uses(*Child->AsObject())) return true;
			}
			return false;
		};
		bool bUsed = false;
		for (const auto& Pair : D.Values)
		{
			if (Pair.Key == TEXT("calculates")) continue;
			if (Pair.Value->Type == EJson::Object) bUsed |= Uses(*Pair.Value->AsObject());
			if (Pair.Value->Type == EJson::Array) for (const auto& Child : Pair.Value->AsArray()) if (Child->Type == EJson::Object) bUsed |= Uses(*Child->AsObject());
		}
		if (!bUsed) return Bad(Path + TEXT("/name"));
	}
	return true;
}

bool FCheck::Entries(const FJsonObject& D, const FString& Life, bool bPeriodic)
{
	const bool bAtOnce = Bool(D,TEXT("at_once"));
	const auto* Stack = StackingOf(D);
	for (const TCHAR* List : {TEXT("while_active"),TEXT("on_tick"),TEXT("alters")})
	{
		if (D.HasField(List) && !D.HasTypedField<EJson::Array>(List)) return Blame(TEXT("invalid_entries"),List);
		if (!bStored && Arr(D,List).Num() > MaxEntries) return Blame(TEXT("invalid_entries"),List);
		const bool bActive = FString(List) == TEXT("while_active"), bGuard = FString(List) == TEXT("alters");
		int32 Index = 0;
		TSet<FString> Parts;
		for (const auto& V : Arr(D,List))
		{
			const FString Path = FString(List) + TEXT("/") + LexToString(Index++);
			if (V->Type != EJson::Object) return Blame(TEXT("invalid_entry"),Path);
			const auto& P = *V->AsObject();
			if (!Keys(P,Path,bGuard ? TEXT("attribute on from times plus least most refuse if why key") : bActive ? TEXT("attribute op amount per_stack per_copy layer if key") :
				TEXT("attribute op amount per_stack per_copy not_below only if key tags"))) return false;
			if (!Id(Str(P,TEXT("attribute")))) return Blame(TEXT("invalid_entry"),Path + TEXT("/attribute"));
			if (!OptionalIds(P,{TEXT("op"),TEXT("key"),TEXT("why")}) || !OptionalFields(P,EJson::Boolean,{TEXT("per_stack"),TEXT("per_copy"),TEXT("refuse")}) ||
				!OptionalFields(P,EJson::Object,{TEXT("from"),TEXT("if")}) || !OptionalIntegers(P,{TEXT("layer")}) || !Choice(P,TEXT("only"),TEXT("at_once ticks")) || !IdList(P,TEXT("tags"))) return Blame(TEXT("invalid_entry"),Path);
			// Two parts of one source with the same key would replace each other.
			if (bActive && !bStored)
			{
				const FString Key = Str(P,TEXT("key"),TEXT("part_") + LexToString(Index-1));
				if (Parts.Contains(Key)) return Blame(TEXT("invalid_entry"),Path + TEXT("/key"));
				Parts.Add(Key);
			}
			if (!Optional(P,TEXT("if"),Path,bGuard ? KnowsHit : bActive ? Living : KnowsTick) || !Optional(P,TEXT("from"),Path,KnowsHit)) return Blame(TEXT("invalid_filter"),Path);
			if (bGuard)
			{
				if (!Choice(P,TEXT("on"),TEXT("loss gain any"))) return Blame(TEXT("invalid_guard"),Path + TEXT("/on"));
				for (const TCHAR* K : {TEXT("times"),TEXT("plus"),TEXT("least"),TEXT("most")})
					if (P.HasField(K) && Amount(P,K,Path,KnowsHit) < 0) return Blame(TEXT("invalid_guard"),Path + TEXT("/") + K);
				continue;
			}
			if (P.HasField(TEXT("only")) && (bActive || (Str(P,TEXT("only")) == TEXT("ticks") && !bPeriodic) ||
				(Str(P,TEXT("only")) == TEXT("at_once") && Life != TEXT("instant") && !bAtOnce))) return Blame(TEXT("invalid_moment"),Path + TEXT("/only"));
			// The first execution has no value that the host collects for a tick.
			const bool bTicked = !bActive && (!bAtOnce || Str(P,TEXT("only")) == TEXT("ticks"));
			if (Amount(P,TEXT("amount"),Path,bActive ? Living : bTicked ? KnowsTick : Anywhere) < 0) return Blame(TEXT("invalid_entry"),Path + TEXT("/amount"));
			if (P.HasField(TEXT("not_below")) && (bActive || Amount(P,TEXT("not_below"),Path,bTicked ? KnowsTick : Anywhere) < 0)) return Blame(TEXT("invalid_entry"),Path + TEXT("/not_below"));
			if (!Choice(P,TEXT("op"),bActive ? TEXT("add multiply divide set percent percent_less add_last") : TEXT("add multiply divide set"))) return Blame(TEXT("invalid_entry"),Path + TEXT("/op"));
			const bool bStacks = Bool(P,TEXT("per_stack")), bCopies = Bool(P,TEXT("per_copy")), bEach = Stack && Str(*Stack,TEXT("numbers")) == TEXT("each");
			if ((bStacks || bCopies) && Str(P,TEXT("op")) == TEXT("set")) return Blame(TEXT("invalid_scaling"),Path + TEXT("/op"));
			if (bStacks && (!Stack || bEach)) return Blame(TEXT("invalid_scaling"),Path + TEXT("/per_stack"));
			if (bStored) continue;
			// A count that the formula reads already must not multiply its result again, and members that count
			// each for themselves have no common number of stacks.
			TFunction<bool(const FJsonObject&,const TCHAR*)> ReadsCount = [&](const FJsonObject& E, const TCHAR* Count)
			{
				if (E.HasField(Count)) return true;
				for (const auto& Pair : E.Values) if (Pair.Value->Type == EJson::Object && ReadsCount(*Pair.Value->AsObject(),Count)) return true;
				return false;
			};
			if (const auto* E = Obj(P,TEXT("amount")))
				if ((ReadsCount(*E,TEXT("stacks")) && (bStacks || bEach)) || (ReadsCount(*E,TEXT("copies")) && bCopies)) return Blame(TEXT("invalid_scaling"),Path + TEXT("/amount"));
		}
	}
	return true;
}

bool FCheck::Shows(const FJsonObject& D, const FString& Life, bool bTicks)
{
	if (!OptionalFields(D,EJson::Array,{TEXT("shows")}) || Arr(D,TEXT("shows")).Num() > 32) return Bad(TEXT("shows"));
	TSet<FString> Names;
	int32 Index = 0;
	for (const auto& V : Arr(D,TEXT("shows")))
	{
		const FString Path = TEXT("shows/") + LexToString(Index++);
		if (V->Type != EJson::Object) return Bad(Path);
		const auto& Show = *V->AsObject();
		if (!Keys(Show,Path,TEXT("cue on lasts if amount absolute range outside with first only for at socket missing fallback reliable data"))) return false;
		const auto Name = Str(Show,TEXT("cue"));
		const bool bLoop = Bool(Show,TEXT("lasts")) || Int(Show,TEXT("lasts")) == 1;
		const uint32 Where = IsShow | (bLoop ? Living | IsLoop : Str(Show,TEXT("on")) == TEXT("altered") ? KnowsHit : Str(Show,TEXT("on")) == TEXT("ticked") ? KnowsTick : 0u);
		if (!Id(Name) || Names.Contains(Name)) return Bad(Path + TEXT("/cue"));
		if (!OptionalFields(Show,EJson::Boolean,{TEXT("first"),TEXT("absolute"),TEXT("reliable")}) || !OptionalFields(Show,EJson::Object,{TEXT("if"),TEXT("with"),TEXT("data")}) ||
			!OptionalIds(Show,{TEXT("socket"),TEXT("at")})) return Bad(Path);
		for (const TCHAR* K : {TEXT("for"),TEXT("at")}) if (!Choice(Show,K,TEXT("target owner source origin"))) return Bad(Path + TEXT("/") + K);
		for (const TCHAR* K : {TEXT("fallback"),TEXT("missing")}) if (!Choice(Show,K,TEXT("skip world"))) return Bad(Path + TEXT("/") + K);
		if (!Choice(Show,TEXT("only"),TEXT("worked changed always")) || (Show.HasField(TEXT("only")) && Str(Show,TEXT("only")) != TEXT("always") && Str(Show,TEXT("on")) != TEXT("ticked"))) return Bad(Path + TEXT("/only"));
		if (!Choice(Show,TEXT("outside"),TEXT("stay go_on skip"))) return Bad(Path + TEXT("/outside"));
		if (bLoop == Show.HasField(TEXT("on")) || (bLoop && Life == TEXT("instant")) || !Reachable(D,Show,Life,bTicks)) return Bad(Path + (bLoop ? TEXT("/lasts") : TEXT("/on")));
		if (!Optional(Show,TEXT("if"),Path,Where)) return false;
		if (Show.HasField(TEXT("amount")) && !ShowNumber(Show,Show,TEXT("amount"),Path,Where)) return false;
		if (const auto* Extras = Obj(Show,TEXT("with")))
		{
			if (Extras->Values.Num() > 32) return Bad(Path + TEXT("/with"));
			for (const FString& Key : World::SortedKeys(*Extras))
				if (!Id(Key) || !ShowNumber(Show,*Extras,Key,Path + TEXT("/with"),Where)) return Bad(Path + TEXT("/with/") + Key);
		}
		if (const auto* Data = Obj(Show,TEXT("data")))
		{
			// Plain values of the project for its cue, never a rule.
			if (Data->Values.Num() > 16) return Bad(Path + TEXT("/data"));
			for (const auto& Pair : Data->Values)
				if (!Id(FString(*Pair.Key)) || Pair.Value->Type == EJson::Object || Pair.Value->Type == EJson::Array || Pair.Value->Type == EJson::Null ||
					(Pair.Value->Type == EJson::String && Pair.Value->AsString().Len() > 256)) return Bad(Path + TEXT("/data/") + Pair.Key);
		}
		if (Show.HasField(TEXT("range")))
		{
			const auto& Range = Arr(Show,TEXT("range"));
			if (Range.Num() != 2 || Range[0]->Type != EJson::Number || Range[1]->Type != EJson::Number || !FMath::IsFinite(Range[0]->AsNumber()) || !FMath::IsFinite(Range[1]->AsNumber()) ||
				Range[1]->AsNumber() <= Range[0]->AsNumber()) return Bad(Path + TEXT("/range"));
		}
		Names.Add(Name);
	}
	return true;
}

bool FCheck::Starts(const FJsonObject& D, const FString& Life, bool bTicks)
{
	if (!OptionalFields(D,EJson::Array,{TEXT("starts")}) || Arr(D,TEXT("starts")).Num() > 32) return Bad(TEXT("starts"));
	int32 Index = 0;
	for (const auto& V : Arr(D,TEXT("starts")))
	{
		const FString Path = TEXT("starts/") + LexToString(Index++);
		if (V->Type != EJson::Object) return Bad(Path);
		const auto& Rule = *V->AsObject();
		if (!Keys(Rule,Path,TEXT("on effect whom from level if when required about inputs first others retry copies"))) return false;
		const FString Moment = Str(Rule,TEXT("on"));
		if (!Id(Str(Rule,TEXT("effect")))) return Bad(Path + TEXT("/effect"));
		if (Moment.IsEmpty() || !Reachable(D,Rule,Life,bTicks)) return Bad(Path + TEXT("/on"));
		if (!OptionalIds(Rule,{TEXT("whom"),TEXT("from"),TEXT("about")}) || !OptionalFields(Rule,EJson::Object,{TEXT("inputs"),TEXT("when"),TEXT("if"),TEXT("others")}) || !OtherRoles(Rule)) return Bad(Path);
		if (!OptionalFields(Rule,EJson::Boolean,{TEXT("required"),TEXT("first"),TEXT("retry")})) return Bad(Path + TEXT("/required"));
		if (Bool(Rule,TEXT("required")) && (Bool(Rule,TEXT("retry")) || !Listed(TEXT("applied first stacked full"),Moment))) return Bad(Path + TEXT("/required"));
		// Only a matched guard knows who strikes. Other names are read contexts that an application brings along.
		const bool bAltered = Moment == TEXT("altered");
		for (const TCHAR* K : {TEXT("whom"),TEXT("from")})
			if (Str(Rule,K) == TEXT("striker") && !bAltered) return Bad(Path + TEXT("/") + K);
		if (const auto* Others = Obj(Rule,TEXT("others")))
			for (const auto& Pair : Others->Values) if (Str(*Others,FString(*Pair.Key)) == TEXT("striker") && !bAltered) return Bad(Path + TEXT("/others/") + FString(*Pair.Key));
		const uint32 Where = bAltered ? KnowsHit : Moment == TEXT("ticked") && !Bool(D,TEXT("at_once")) ? KnowsTick : 0u;
		for (const TCHAR* K : {TEXT("level"),TEXT("copies")}) if (Rule.HasField(K) && Amount(Rule,K,Path,Where) < 0) return false;
		for (const TCHAR* K : {TEXT("when"),TEXT("if")}) if (!Optional(Rule,K,Path,Where)) return false;
		if (const auto* Inputs = Obj(Rule,TEXT("inputs")))
			for (const FString& Key : World::SortedKeys(*Inputs))
				if (!Id(Key) || Inputs->Values.Num() > 64 || Amount(*Inputs,Key,Path + TEXT("/inputs"),Where) < 0) return Bad(Path + TEXT("/inputs/") + Key);
	}
	return true;
}

bool FCheck::Stacking(const FJsonObject& D, const FString& Life)
{
	const auto* Policy = StackingOf(D);
	if (!Policy) return true;
	const FString Path(TEXT("stacking"));
	if (!Keys(*Policy,Path,TEXT("by max numbers time again extend_to extend_to_ms rhythm full at_end leaves_first only_equal strength"))) return false;
	const FString Numbers = Str(*Policy,TEXT("numbers"),TEXT("newest"));
	const bool bEach = Str(*Policy,TEXT("time")) == TEXT("each");
	const auto Full = Str(*Policy,TEXT("full"),bEach ? TEXT("replace") : TEXT("refresh"));
	const auto AtEnd = Str(*Policy,TEXT("at_end"),TEXT("all"));
	const auto Again = Str(*Policy,TEXT("again"),TEXT("restart"));
	const struct { const TCHAR* Key; const TCHAR* Words; } Choices[] = {{TEXT("by"),TEXT("target origin source none")}, {TEXT("numbers"),TEXT("each newest strongest equal")},
		{TEXT("time"),TEXT("each together")}, {TEXT("again"),TEXT("restart keep extend")}, {TEXT("rhythm"),TEXT("restart keep own")}, {TEXT("leaves_first"),TEXT("oldest newest")},
		{TEXT("full"),TEXT("refresh replace refuse clear")}, {TEXT("at_end"),TEXT("all one renew")}};
	for (const auto& Entry : Choices) if (!Choice(*Policy,Entry.Key,Entry.Words)) return Bad(Path + TEXT("/") + Entry.Key);
	if (!OptionalIntegers(*Policy,{TEXT("max")},1,128)) return Bad(Path + TEXT("/max"));
	if (!OptionalFields(*Policy,EJson::Boolean,{TEXT("only_equal")})) return Bad(Path + TEXT("/only_equal"));
	if (AtEnd != TEXT("all") && Life != TEXT("timed")) return Bad(Path + TEXT("/at_end"));
	if (bEach && AtEnd != TEXT("all")) return Bad(Path + TEXT("/at_end"));
	if (bEach && (Again != TEXT("restart") || Full == TEXT("refresh"))) return Bad(Path + (Full == TEXT("refresh") ? TEXT("/full") : TEXT("/again")));
	if (Numbers != TEXT("each") && (bEach || Str(*Policy,TEXT("rhythm")) == TEXT("own") || Full == TEXT("replace"))) return Bad(Path + TEXT("/numbers"));
	if (Policy->HasField(TEXT("strength")))
	{
		if (Numbers != TEXT("strongest") && !bStored) return Bad(Path + TEXT("/strength"));
		if (Amount(*Policy,TEXT("strength"),Path,Anywhere) < 0) return false;
	}
	if (Again != TEXT("extend")) return true;
	// A cap shorter than the effect itself would end a refreshed group early.
	const TCHAR* Cap = Policy->HasField(TEXT("extend_to_ms")) ? TEXT("extend_to_ms") : TEXT("extend_to");
	if (Life != TEXT("timed") || !Policy->HasField(Cap)) return Bad(Path + TEXT("/extend_to"));
	if (Obj(*Policy,Cap)) return Amount(*Policy,Cap,Path,Anywhere) >= 0;
	const int64 Most = Millis(*Policy,TEXT("extend_to"),TEXT("extend_to_ms"));
	const bool bLiteral = !Obj(D,TEXT("seconds")) && !Obj(D,TEXT("duration_ms"));
	return (Most > 0 && (!bLiteral || Most >= Millis(D,TEXT("seconds"),TEXT("duration_ms")))) || Bad(Path + TEXT("/extend_to"));
}

// A living amount that reads the attribute which the same effect raises would never come to rest. The base does not move with it.
bool FCheck::Circular(const FJsonObject& D)
{
	if (bStored) return false;
	TSet<FString> Changes;
	for (const auto& V : Arr(D,TEXT("while_active"))) Changes.Add(Str(*V->AsObject(),TEXT("attribute")));
	TFunction<bool(const FJsonObject&,const FString&)> Reads = [&](const FJsonObject& E, const FString& Path)
	{
		if (Str(E,TEXT("when")) == TEXT("start")) return false;
		if (E.HasField(TEXT("attribute")) && !E.HasField(TEXT("only_from")) && Listed(TEXT("owner target"),Str(E,TEXT("of"),TEXT("owner"))) &&
			!Listed(TEXT("base earned"),Str(E,TEXT("read"))) && Changes.Contains(Str(E,TEXT("attribute"))))
		{
			Bad(Path,TEXT("effect_dependency_cycle"));
			return true;
		}
		for (const auto& Pair : E.Values)
		{
			if (Pair.Value->Type == EJson::Object && Reads(*Pair.Value->AsObject(),Path + TEXT("/") + Pair.Key)) return true;
			if (Pair.Value->Type == EJson::Array)
			{
				int32 Index = 0;
				for (const auto& V : Pair.Value->AsArray())
					if (const FString Place = Path + TEXT("/") + Pair.Key + TEXT("/") + LexToString(Index++); V->Type == EJson::Object && Reads(*V->AsObject(),Place)) return true;
			}
		}
		return false;
	};
	int32 Index = 0;
	for (const auto& V : Arr(D,TEXT("while_active")))
	{
		const FString Path = TEXT("while_active/") + LexToString(Index++);
		for (const TCHAR* K : {TEXT("amount"),TEXT("if")})
			if (const auto* E = Obj(*V->AsObject(),K); E && Reads(*E,Path + TEXT("/") + K)) return true;
	}
	return false;
}

bool FCheck::Program(const FJsonObject& D)
{
	Whole = &D;
	if (!Keys(D,FString(),TEXT("do effect effect_id title description icon tags lifetime seconds duration_ms period period_ms at_once final_tick clock while_active on_tick gives labels stacking needs reacts alters starts calculates shows display protected ends_on_death travels seen_by revision version components"),
		TEXT("owner source origin generation inputs grant level copies strength seed use source_kind others calculated ordinal remaining next_in_ms"))) return false;
	const TCHAR* LongKey = D.HasField(TEXT("duration_ms")) ? TEXT("duration_ms") : TEXT("seconds");
	const TCHAR* BeatKey = D.HasField(TEXT("period_ms")) ? TEXT("period_ms") : TEXT("period");
	const bool bLong = D.HasField(LongKey), bPeriodic = D.HasField(BeatKey), bAtOnce = Bool(D,TEXT("at_once"));
	const FString Life = Lifetime(D);
	if (!Calculations(D,bPeriodic)) return Blame(TEXT("invalid_calculation"),TEXT("calculates"));
	auto Invalid = [&](const TCHAR* Key) { return Blame(TEXT("invalid_effect"),Key); };
	if (!Choice(D,TEXT("lifetime"),TEXT("instant timed endless"))) return Invalid(TEXT("lifetime"));
	if (!Choice(D,TEXT("final_tick"),TEXT("expiry_first tick_first"))) return Invalid(TEXT("final_tick"));
	if (!bStored && !Choice(D,TEXT("seen_by"),TEXT("everyone owner server"))) return Invalid(TEXT("seen_by"));
	if (!bStored && !OptionalIds(D,{TEXT("clock")})) return Invalid(TEXT("clock"));
	if (!bStored) for (const TCHAR* K : {TEXT("title"),TEXT("description"),TEXT("icon")}) if (D.HasField(K) && (!D.HasTypedField<EJson::String>(K) || Str(D,K).Len() > 1024)) return Invalid(K);
	if (!OptionalFields(D,EJson::Object,{TEXT("stacking"),TEXT("inputs"),TEXT("needs"),TEXT("reacts")})) return Invalid(TEXT("needs"));
	if (!bStored && (!OptionalFields(D,EJson::Object,{TEXT("display")}) || (Obj(D,TEXT("display")) && Json(*Obj(D,TEXT("display"))).Len() > 4096))) return Invalid(TEXT("display"));
	if (!OptionalFields(D,EJson::Boolean,{TEXT("at_once"),TEXT("protected"),TEXT("ends_on_death"),TEXT("travels")})) return Invalid(TEXT("at_once"));
	if (!OptionalFields(D,EJson::Number,{TEXT("level"),TEXT("copies"),TEXT("strength")})) return Invalid(TEXT("level"));
	for (const TCHAR* K : {TEXT("tags"),TEXT("labels"),TEXT("gives")}) if (!Words(D,K,FString(),MaxEntries)) return Invalid(K);
	if (D.HasField(TEXT("seconds")) && D.HasField(TEXT("duration_ms"))) return Invalid(TEXT("duration_ms"));
	if (D.HasField(TEXT("period")) && D.HasField(TEXT("period_ms"))) return Invalid(TEXT("period_ms"));
	int64 Literal[2] = {0,0};
	int32 Slot = 0;
	for (const TCHAR* K : {LongKey,BeatKey})
	{
		if (Obj(D,K)) { if (Amount(D,K,FString(),IsFixed) < 0) return Invalid(K); }
		else if (D.HasField(K))
		{
			Literal[Slot] = Slot ? Millis(D,TEXT("period"),TEXT("period_ms")) : Millis(D,TEXT("seconds"),TEXT("duration_ms"));
			if (Literal[Slot] <= 0 || Literal[Slot] > 2147483647000LL) return Invalid(K);
		}
		++Slot;
	}
	if ((Life == TEXT("timed")) != bLong) return Invalid(TEXT("lifetime"));
	if (Life == TEXT("instant"))
		for (const TCHAR* K : {TEXT("period"),TEXT("period_ms"),TEXT("alters"),TEXT("while_active"),TEXT("labels"),TEXT("gives"),TEXT("stacking"),TEXT("clock"),TEXT("components")})
			if (D.HasField(K) && !(bStored && FString(K) == TEXT("stacking") && !StackingOf(D))) return Invalid(K);
	if (Life == TEXT("instant"))
	{
		if (Bool(D,TEXT("ends_on_death"))) return Invalid(TEXT("ends_on_death"));
		// An instant effect has no later. It can remove and cancel, but it cannot protect or block anything.
		if (!bStored && Bool(D,TEXT("protected"))) return Invalid(TEXT("protected"));
		if (const auto* R = Obj(D,TEXT("reacts")); R && !bStored)
			for (const TCHAR* K : {TEXT("immune_to"),TEXT("blocks"),TEXT("allows")}) if (!Arr(*R,K).IsEmpty()) return Invalid(TEXT("reacts"));
	}
	if (Life != TEXT("instant") && D.HasField(TEXT("on_tick")) && !bPeriodic && !bAtOnce) return Invalid(TEXT("on_tick"));
	if (!Entries(D,Life,bPeriodic)) return false;
	const bool bTicks = bPeriodic || bAtOnce;
	if (!Shows(D,Life,bTicks)) return Blame(TEXT("invalid_cue"),TEXT("shows"));
	if (!Starts(D,Life,bTicks)) return Blame(TEXT("invalid_child"),TEXT("starts"));
	if (const auto* Needs = Obj(D,TEXT("needs")))
	{
		if (!Keys(*Needs,TEXT("needs"),TEXT("to_start to_work to_last asks chance pauses back"))) return false;
		for (const auto& V : Arr(*Needs,TEXT("pauses")))
			if (V->Type != EJson::String || !Listed(TEXT("values labels ticks guards time"),V->AsString())) return Blame(TEXT("invalid_needs"),TEXT("needs/pauses"));
		for (const TCHAR* K : {TEXT("to_start"),TEXT("to_work"),TEXT("to_last")}) if (!Optional(*Needs,K,TEXT("needs"),FString(K) == TEXT("to_start") ? Anywhere : Living)) return Blame(TEXT("invalid_needs"),TEXT("needs"));
		if (!IdList(*Needs,TEXT("pauses")) || !Choice(*Needs,TEXT("back"),TEXT("restart tick keep"))) return Blame(TEXT("invalid_needs"),TEXT("needs/back"));
		if (Needs->HasField(TEXT("chance")) && (Amount(*Needs,TEXT("chance"),TEXT("needs"),Anywhere) < 0 ||
			(!Obj(*Needs,TEXT("chance")) && (Num(*Needs,TEXT("chance"),-1) < 0 || Num(*Needs,TEXT("chance")) > 1)))) return Blame(TEXT("invalid_needs"),TEXT("needs/chance"));
	}
	if (const auto* Reactions = Obj(D,TEXT("reacts")))
	{
		if (!Keys(*Reactions,TEXT("reacts"),TEXT("immune_to removes blocks allows cancels"))) return false;
		for (const TCHAR* K : {TEXT("immune_to"),TEXT("removes")})
		{
			if (Reactions->HasField(K) && !Reactions->HasTypedField<EJson::Array>(K)) return Blame(TEXT("invalid_reaction"),FString(TEXT("reacts/")) + K);
			int32 Index = 0;
			for (const auto& V : Arr(*Reactions,K))
			{
				const FString Path = FString(TEXT("reacts/")) + K + TEXT("/") + LexToString(Index++);
				if (V->Type != EJson::Object || !Condition(*V->AsObject(),Path,Anywhere,0,FString(K) == TEXT("removes"))) return Blame(TEXT("invalid_filter"),Path);
			}
		}
		for (const TCHAR* K : {TEXT("blocks"),TEXT("allows"),TEXT("cancels")}) if (!Words(*Reactions,K,TEXT("reacts"))) return Blame(TEXT("invalid_reaction"),TEXT("reacts"));
	}
	if (!Stacking(D,Life)) return Blame(TEXT("invalid_stacking"),TEXT("stacking"));
	if (const FString Problem = CheckComponents(D); !Problem.IsEmpty() && !bStored) return Blame(TEXT("invalid_component"),Problem);
	if (Circular(D)) return false;
	// A tick after the end never comes. A group that can last longer may still reach it.
	if (!bStored && Literal[0] && Literal[1] && !bAtOnce && !StackingOf(D) && (Literal[1] > Literal[0] || (Literal[1] == Literal[0] && Str(D,TEXT("final_tick")) != TEXT("tick_first"))) &&
		(!Arr(D,TEXT("on_tick")).IsEmpty())) return Blame(TEXT("unreachable_tick"),BeatKey);
	return true;
}

bool CheckProgram(FESGContext& C, const FJsonObject& D, bool bStored)
{
	FCheck Check;
	Check.bStored = bStored;
	if (Check.Program(D)) return true;
	C.Output->SetStringField(TEXT("field"),Check.Field);
	C.Where = Check.Field;
	return C.Fail(Check.Reason.IsEmpty() ? TEXT("invalid_effect") : Check.Reason);
}
bool CheckCondition(const FJsonObject& Q, FString& Field)
{
	FCheck Check;
	if (Check.Condition(Q,TEXT("query"),Anywhere)) return true;
	Field = Check.Field;
	return false;
}
bool CheckAmount(const FJsonObject& Holder, const FString& Key, FString& Field)
{
	FCheck Check;
	if (Check.Amount(Holder,Key,FString(),Anywhere) >= 0) return true;
	Field = Check.Field;
	return false;
}

/** Two versions of a definition with the same rules and words. The number alone changes nothing. */
static bool SameRules(const FJsonObject& L, const FJsonObject& R)
{
	auto Left = MakeShared<FJsonObject>(L), Right = MakeShared<FJsonObject>(R);
	for (const auto& Row : {Left,Right}) Row->RemoveField(TEXT("revision"));
	return Same(FJsonValueObject(Left),FJsonValueObject(Right));
}

// Members of the former revision go on with it. Queued children and launches take their copy along.
static void Install(FEffects& E, const FString& Name, const FRow& D)
{
	const auto* Old = E.Definition(Name);
	const int64 Before = Old ? Int(*Old,TEXT("revision")) : 0;
	if (Old)
	{
		if (SameRules(*Old,*D)) return;
		const auto Kept = Clone(*Old);
		int64 Users = 0;
		if (const auto* Live = E.Family(TEXT("live")))
			for (const auto& Pair : Live->Values)
			{
				const auto& M = *Pair.Value->AsObject();
				Users += Int(M,TEXT("pin")) == Before && Str(M,TEXT("effect")) == Name;
			}
		if (Users)
		{
			auto Former = MakeShared<FJsonObject>(*Kept);
			Former->SetNumberField(TEXT("users"),Users);
			E.Table(TEXT("programs")).SetObjectField(Name + TEXT("@") + LexToString(Before),Former);
		}
		for (const TCHAR* Waiting : {TEXT("queue"),TEXT("prepared")})
			if (const auto* Rows = E.Family(Waiting))
				for (const FString& Key : World::SortedKeys(*Rows))
					if (const auto* Row = E.Find(Waiting,Key); Row && Int(*Row,TEXT("pin")) == Before && Str(*Row,TEXT("effect")) == Name)
					{
						auto& Copy = Ensure(E.Table(Waiting),Key);
						Copy.RemoveField(TEXT("pin"));
						// A launch has frozen the values of whoever made it in a copy of its own.
						if (!Obj(Copy,TEXT("program"))) Copy.SetObjectField(TEXT("program"),Clone(*Kept));
					}
	}
	D->SetNumberField(TEXT("revision"),FMath::Max(Before+1,Int(*D,TEXT("revision"))));
	E.Table(TEXT("catalog")).SetObjectField(Name,D);
}

/** A definition can leave when nothing runs it, waits for it or names it any more. */
static bool Withdraw(FEffects& E, const FString& Name)
{
	auto& C = E.C;
	if (!E.IsFormer()) E.Convert();
	if (!E.Definition(Name)) return C.Fail(TEXT("unknown_effect"));
	auto InUse = [&](const FString& Place) { C.Where = Place; return C.Fail(TEXT("effect_in_use")); };
	for (const FString& Handle : E.Everybody()) if (Str(*E.Member(Handle),TEXT("effect")) == Name) return InUse(TEXT("effects/live/") + Handle);
	for (const TCHAR* Table : {TEXT("queue"),TEXT("prepared"),TEXT("unresolved")})
		if (const auto* Rows = E.Family(Table)) for (const FString& Key : World::SortedKeys(*Rows)) if (Str(*E.Find(Table,Key),TEXT("effect")) == Name) return InUse(FString(TEXT("effects/")) + Table + TEXT("/") + Key);
	if (const auto* Uses = E.Family(TEXT("actions")))
		for (const FString& Key : World::SortedKeys(*Uses))
		{
			const auto& Row = *E.Find(TEXT("actions"),Key);
			if (Str(Row,TEXT("rest_effect")) == Name || Arr(Row,TEXT("effects")).ContainsByPredicate([&](const auto& V) { return Str(*V->AsObject(),TEXT("effect")) == Name; })) return InUse(TEXT("effects/actions/") + Key);
		}
	if (const auto* All = E.Family(TEXT("catalog")))
		for (const FString& Key : World::SortedKeys(*All))
			if (Key != Name && Arr(*E.Definition(Key),TEXT("starts")).ContainsByPredicate([&](const auto& V) { return Str(*V->AsObject(),TEXT("effect")) == Name; })) return InUse(TEXT("effects/catalog/") + Key);
	if (UsedByItems(*C.Root,Name)) return InUse(TEXT("items/catalog"));
	FJsonObject Question;
	Question.SetStringField(TEXT("kind"),TEXT("effect"));
	Question.SetStringField(TEXT("id"),Name);
	if (!C.Run(TEXT("rule_uses"),Question)) return false;
	if (Int(*C.Output,TEXT("value"))) return InUse(Arr(*C.Output,TEXT("places"))[0]->AsString());
	C.Output = MakeShared<FJsonObject>();
	E.Erase(TEXT("catalog"),Name);
	E.Index();
	C.Output->SetStringField(TEXT("effect"),Name);
	C.Output->SetNumberField(TEXT("revision"),0);
	return true;
}

bool Define(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	const auto Name = Str(A,TEXT("effect"),Str(A,TEXT("effect_id")));
	if (!Id(Name)) return C.Fail(TEXT("invalid_effect"));
	if (Bool(A,TEXT("remove"))) return Withdraw(E,Name);
	// A project publishes its definitions before a world of a former release is opened. Only the one with this name is
	// converted for that.
	if (!E.IsFormer()) E.Convert();
	else if (E.Definition(Name)) E.ConvertRow(TEXT("catalog"),Name);
	for (const TCHAR* K : {TEXT("owner"),TEXT("source"),TEXT("origin"),TEXT("generation"),TEXT("inputs"),TEXT("grant"),TEXT("level"),TEXT("copies"),TEXT("strength"),TEXT("seed"),TEXT("use"),
		TEXT("source_kind"),TEXT("others"),TEXT("calculated")})
		if (A.HasField(K))
		{
			C.Output->SetStringField(TEXT("field"),K);
			C.Where = K;
			return C.Fail(TEXT("unknown_field"));
		}
	if (!OptionalIntegers(A,{TEXT("revision"),TEXT("version")},1,MAX_int32)) return C.Fail(TEXT("invalid_effect"));
	if (!CheckProgram(C,A)) return false;
	if (const auto* Needs = Obj(A,TEXT("needs")); Needs && Needs->HasField(TEXT("asks")))
		if (const FString Problem = ESG::CheckCondition(C,Needs->TryGetField(TEXT("asks")),C.Where,TEXT("needs.asks"),true); !Problem.IsEmpty()) return C.Fail(Problem);
	if (!SupportsItemGrant(A) && UsedByItems(*C.Root,Name))
	{
		C.Output->SetStringField(TEXT("field"),Str(A,TEXT("lifetime")) == TEXT("endless") ? TEXT("stacking") : TEXT("lifetime"));
		return C.Fail(TEXT("incompatible_grant"));
	}
	auto D = Program(A);
	D->SetStringField(TEXT("effect"),Name);
	if (A.HasField(TEXT("revision")))
		if (const auto* Old = E.Definition(Name))
			if (Int(A,TEXT("revision")) < Int(*Old,TEXT("revision")) && !SameRules(*Old,*D)) return C.Fail(TEXT("stale_definition"));
	Install(E,Name,D);
	// Every required child joins the batch of its parent, so the whole tree has to fit and to end.
	TArray<FString> Path;
	int32 Count = 0;
	TFunction<bool(const FString&)> Check = [&](const FString& Key)
	{
		if (Path.Contains(Key)) return C.Fail(TEXT("child_cycle"));
		if (Path.Num() > 8 || ++Count > 65) return C.Fail(TEXT("child_limit"));
		const auto* Child = E.Definition(Key);
		if (!Child) return C.Fail(TEXT("missing_child"));
		Path.Add(Key);
		for (const auto& V : Arr(*Child,TEXT("starts")))
			if (const auto& Rule = *V->AsObject(); Bool(Rule,TEXT("required")) && !Check(Str(Rule,TEXT("effect")))) return false;
		Path.Pop();
		return true;
	};
	if (!Check(Name))
	{
		C.Output->SetStringField(TEXT("field"),TEXT("starts"));
		return false;
	}
	E.Index();
	C.Output->SetStringField(TEXT("effect"),Name);
	C.Output->SetNumberField(TEXT("revision"),Int(*E.Definition(Name),TEXT("revision")));
	return true;
}

bool CheckActivity(FESGContext& C, const FJsonObject& A)
{
	FCheck Check;
	int32 Index = 0;
	for (const auto& V : Arr(A,TEXT("costs")))
	{
		const FString Path = TEXT("costs/") + LexToString(Index++);
		if (V->Type == EJson::Object) Check.Keys(*V->AsObject(),Path,TEXT("attribute amount payer generation"));
	}
	Index = 0;
	for (const auto& V : Arr(A,TEXT("effects")))
	{
		const FString Path = TEXT("effects/") + LexToString(Index++);
		if (V->Type != EJson::Object) { Check.Blame(TEXT("invalid_effect"),Path); continue; }
		const auto& Entry = *V->AsObject();
		// Whoever writes a whole effect here is checked when it is applied.
		if (FEffects(C).Definition(Str(Entry,TEXT("effect")))) Check.Keys(Entry,Path,TEXT("effect of required owner generation origin source source_kind grant others level copies strength inputs calculated tags labels revision seed"));
		// "target" is whoever this use is aimed at.
		if (Entry.HasField(TEXT("of")) && (Str(Entry,TEXT("of")) != TEXT("target") || Entry.HasField(TEXT("owner")))) Check.Blame(TEXT("invalid_effect"),Path + TEXT("/of"));
		if (!OptionalFields(Entry,EJson::Boolean,{TEXT("required")})) Check.Blame(TEXT("invalid_effect"),Path + TEXT("/required"));
	}
	if (Check.Field.IsEmpty()) return true;
	C.Where = Check.Field;
	return C.Fail(Check.Reason);
}

bool DefineUse(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	const auto Name = Str(A,TEXT("use"));
	if (!E.IsFormer()) E.Convert();
	else if (E.Find(TEXT("actions"),Name)) E.ConvertRow(TEXT("actions"),Name);
	if (const FString Was = Str(A,TEXT("was")); !Was.IsEmpty())
	{
		// Only the name is another one: also of what runs, of a rest, and of everything that names it.
		if (!Id(Name) || !Id(Was) || !E.Find(TEXT("actions"),Was) || E.Find(TEXT("actions"),Name)) return C.Fail(TEXT("invalid_action"));
		auto Moved = Clone(*E.Find(TEXT("actions"),Was));
		Moved->SetStringField(TEXT("use"),Name);
		E.Erase(TEXT("actions"),Was);
		E.Table(TEXT("actions")).SetObjectField(Name,Moved);
		for (const FString& Handle : E.Everybody()) if (Str(*E.Member(Handle),TEXT("use")) == Was) E.Edit(Handle).SetStringField(TEXT("use"),Name);
		if (const auto* Rests = E.Family(TEXT("cooldowns")))
			for (const FString& Key : World::SortedKeys(*Rests))
				if (const auto* Known = Obj(*E.Find(TEXT("cooldowns"),Key),TEXT("rests")); Known && Known->HasField(Was))
				{
					auto& Mine = Ensure(Ensure(E.Table(TEXT("cooldowns")),Key),TEXT("rests"));
					const auto Until = Mine.TryGetField(Was);
					Mine.RemoveField(Was);
					Mine.SetField(Name,Until);
				}
		E.Index();
		FJsonObject Others;
		Others.SetStringField(TEXT("kind"),TEXT("use"));
		Others.SetStringField(TEXT("from"),Was);
		Others.SetStringField(TEXT("to"),Name);
		if (!C.Run(TEXT("rule_rename"),Others)) return false;
		C.Output = MakeShared<FJsonObject>();
		return true;
	}
	const auto* Prior = E.Find(TEXT("actions"),Name);
	if (Bool(A,TEXT("remove")))
	{
		if (!Prior) return C.Fail(TEXT("invalid_action"));
		E.Erase(TEXT("actions"),Name);
		E.Index();
		return true;
	}
	auto Row = Clone(A);
	Row->RemoveField(TEXT("do"));
	// A game that publishes its rules at every start changes nothing with the same ones.
	if (Prior && Same(FJsonValueObject(Row),*E.Family(TEXT("actions"))->TryGetField(Name))) return true;
	if (!Id(Name) || Int(A,TEXT("version")) != (Prior ? Int(*Prior,TEXT("version"))+1 : 1)) return C.Fail(TEXT("stale_action"));
	FCheck Check;
	if (!Check.Keys(A,FString(),TEXT("do use version title description icon tags costs rest_effect rest_label cooldown_ms block_label effects must_be_given cancellable only_when asks display seen_by"))) { C.Where = Check.Field; return C.Fail(TEXT("unknown_field")); }
	if (!IdList(A,TEXT("tags")) || !OptionalIds(A,{TEXT("rest_label"),TEXT("rest_effect"),TEXT("block_label")}) || !Choice(A,TEXT("seen_by"),TEXT("owner server")) ||
		!OptionalIntegers(A,{TEXT("cooldown_ms")},0,MAX_int32) || !OptionalFields(A,EJson::Object,{TEXT("only_when"),TEXT("display")}) ||
		!OptionalFields(A,EJson::Boolean,{TEXT("must_be_given"),TEXT("cancellable")}) || !OptionalFields(A,EJson::Array,{TEXT("costs"),TEXT("effects")}) ||
		Arr(A,TEXT("effects")).Num() > 32 || Arr(A,TEXT("costs")).Num() > 64 || (A.HasField(TEXT("costs")) && Arr(A,TEXT("costs")).IsEmpty())) return C.Fail(TEXT("invalid_action"));
	for (const auto& V : Arr(A,TEXT("costs")))
		if (V->Type != EJson::Object || !Id(Str(*V->AsObject(),TEXT("attribute"))) || Int(*V->AsObject(),TEXT("amount")) < 1 ||
			!OptionalIds(*V->AsObject(),{TEXT("payer")}) || !OptionalIntegers(*V->AsObject(),{TEXT("generation")},1) ||
			V->AsObject()->HasField(TEXT("owner")) || (V->AsObject()->HasField(TEXT("payer")) && !V->AsObject()->HasField(TEXT("generation"))))
			return C.Fail(TEXT("invalid_action"));
	FString Field;
	if (const auto* Gate = Obj(A,TEXT("only_when")); Gate && !CheckCondition(*Gate,Field)) return C.Fail(TEXT("invalid_action"));
	if (const auto Asks = A.TryGetField(TEXT("asks")))
		if (const FString Problem = ESG::CheckCondition(C,Asks,C.Where,TEXT("asks"),true); !Problem.IsEmpty()) return C.Fail(Problem);
	for (const auto& V : Arr(A,TEXT("effects")))
		if (V->Type != EJson::Object || !E.Definition(Str(*V->AsObject(),TEXT("effect")))) return C.Fail(TEXT("unknown_effect"));
	if (!CheckActivity(C,A)) return false;
	if (A.HasField(TEXT("rest_effect")))
	{
		const auto* Rest = E.Definition(Str(A,TEXT("rest_effect")));
		if (!Rest || Lifetime(*Rest) != TEXT("timed")) return C.Fail(TEXT("invalid_cooldown"));
	}
	for (const TCHAR* K : {TEXT("title"),TEXT("description"),TEXT("icon")}) if (A.HasField(K) && (!A.HasTypedField<EJson::String>(K) || Str(A,K).Len() > 1024)) return C.Fail(TEXT("invalid_action"));
	E.Table(TEXT("actions")).SetObjectField(Name,Row);
	E.Index();
	return true;
}

/** Bounds of a reaction chain. A project that imports rules of another game keeps the bounds of that game. */
bool Limits(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	if (!OptionalIntegers(A,{TEXT("depth")},1,64) || !OptionalIntegers(A,{TEXT("total")},1,1024)) return C.Fail(TEXT("invalid_limit"));
	FEffects E(C);
	if (!E.IsFormer()) E.Convert();
	if (A.HasField(TEXT("depth"))) E.Head().SetNumberField(TEXT("depth_limit"),Int(A,TEXT("depth")));
	if (A.HasField(TEXT("total"))) E.Head().SetNumberField(TEXT("chain_limit"),Int(A,TEXT("total")));
	E.Index();
	C.Output->SetNumberField(TEXT("depth"),E.DepthLimit());
	C.Output->SetNumberField(TEXT("total"),E.ChainLimit());
	return true;
}
}
