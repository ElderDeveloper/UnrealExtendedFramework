// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"
#include "ESGEffectCalculationPrivate.h"

namespace ESGEffects
{
// An explicit mask only applies to a known-false condition. Missing inputs
// fail closed. An unrelated freeze must still suspend the entire member.
bool FEffects::Works(const FJsonObject& M, const TCHAR* Part) const
{
	if (IsOn(M)) return true;
	if (!Bool(M,TEXT("partial_hold"))) return false;
	if (M.HasField(TEXT("paused_at")))
	{
		const auto* Holds = Obj(M,TEXT("freezes"));
		if (!Holds || Holds->Values.Num() != 1 || !Holds->HasField(TEXT("@condition"))) return false;
	}
	const auto* Needs = Obj(ProgramOf(M),TEXT("needs"));
	if (!Needs || !Needs->HasField(TEXT("pauses"))) return false;
	const auto& Mask = Arr(*Needs,TEXT("pauses"));
	return !Has(Mask,Part) && !(!FCString::Strcmp(Part,TEXT("ticks")) && Has(Mask,TEXT("time")));
}
bool FEffects::Strikes(const FJsonObject& M) const
{
	return Works(M,TEXT("ticks")) && !M.HasField(TEXT("suppressed")) && Bool(M,TEXT("tick_selected"),Bool(M,TEXT("selected")));
}

static bool Grants(const FEffects& E, const FJsonObject& M, const FString& Label)
{
	return Has(Arr(E.ProgramOf(M),TEXT("labels")),Label) || Has(Arr(M,TEXT("labels")),Label);
}
int32 FEffects::LabelCount(const FString& Owner, const FString& Label) const
{
	int32 Count = 0;
	const auto* Row = Find(TEXT("owners"),Owner);
	if (const auto* Members = Row ? Obj(*Row,TEXT("members")) : nullptr)
		for (const auto& Pair : Members->Values)
			if (const auto* M = Member(FString(*Pair.Key))) Count += Grants(*this,*M,Label) && Works(*M,TEXT("labels"));
	// Labels that the game itself asserts.
	if (const auto* Given = Find(TEXT("labels"),Owner); Given && Int(*Given,TEXT("generation")) == GenerationOf(Owner))
		if (const auto* Names = Obj(*Given,TEXT("given")))
			if (const auto* Suppliers = Obj(*Names,Label)) Count += Suppliers->Values.Num();
	return Count;
}
TArray<FString> FEffects::LabelsOf(const FString& Owner) const
{
	TArray<FString> Names;
	for (const FString& Handle : Ordered(Owner))
	{
		const auto& M = *Member(Handle);
		if (!Works(M,TEXT("labels"))) continue;
		for (const auto& V : Arr(ProgramOf(M),TEXT("labels"))) Names.AddUnique(V->AsString());
		for (const auto& V : Arr(M,TEXT("labels"))) Names.AddUnique(V->AsString());
	}
	if (const auto* Row = Find(TEXT("labels"),Owner); Row && Int(*Row,TEXT("generation")) == GenerationOf(Owner))
		if (const auto* Given = Obj(*Row,TEXT("given")))
			for (const FString& Name : World::SortedKeys(*Given)) Names.AddUnique(Name);
	return Names;
}

int64 FEffects::Bound(const FJsonObject& M, const FString& Role) const
{
	if (Role == TEXT("owner") || Role == TEXT("target")) return Int(M,TEXT("generation"));
	const auto* Bindings = Obj(M,TEXT("bindings"));
	return Bindings ? Int(*Bindings,Role) : 0;
}
bool FEffects::Meets(const FJsonObject& M, const FString& Role) const
{
	const FString Owner = RoleID(M,Role);
	const auto* Row = Owner.IsEmpty() ? nullptr : Target(Owner);
	if (!Row || Row->HasField(TEXT("quarantine")) || Away(Owner)) return false;
	const auto* Bindings = Obj(M,TEXT("bindings"));
	return !Bindings || !Bindings->HasField(Role) || Int(*Bindings,Role) == Int(*Row,TEXT("generation"));
}

// Conditions and filters use three values. An unknown operand stays unknown
// under negation and cannot authorize admission, immunity bypass or removal.
int32 FEffects::Match(const FJsonObject& Q, const FJsonObject& M, int32 Depth)
{
	if (Depth >= 12) return -1;
	int32 Combined = 1;
	bool bKnown = false;
	auto Test = [&](int32 V)
	{
		bKnown = true;
		if (V == 0 || (V < 0 && Combined == 1)) Combined = V;
	};
	if (const auto* Not = Obj(Q,TEXT("not")))
	{
		const int32 Value = Match(*Not,M,Depth+1);
		Test(Value < 0 ? -1 : 1-Value);
	}
	for (const TCHAR* Op : {TEXT("all"),TEXT("any")})
	{
		if (!Q.HasField(Op)) continue;
		const bool bAll = FString(Op) == TEXT("all");
		if (Arr(Q,Op).IsEmpty()) return -1;
		int32 Decision = int32(bAll);
		for (const auto& V : Arr(Q,Op))
		{
			const int32 Result = V->Type == EJson::Object ? Match(*V->AsObject(),M,Depth+1) : -1;
			if (Result == int32(!bAll)) { Decision = Result; break; }
			if (Result < 0) Decision = -1;
		}
		Test(Decision);
	}
	const auto& D = ProgramOf(M);
	const auto Who = Str(Q,TEXT("of"),TEXT("owner"));
	const auto Owner = RoleID(M,Who);
	// A count or an amount within the bounds of this question.
	auto Within = [&](double Value) -> int32
	{
		double Low = -MAX_dbl, High = MAX_dbl;
		if (Q.HasField(TEXT("at_least")) && !Number(Q,TEXT("at_least"),M,Low)) return -1;
		if (Q.HasField(TEXT("at_most")) && !Number(Q,TEXT("at_most"),M,High)) return -1;
		return Value >= Low && Value <= High;
	};
	const bool bBounds = Q.HasField(TEXT("at_least")) || Q.HasField(TEXT("at_most"));
	for (const TCHAR* K : {TEXT("there"),TEXT("exists")})
	{
		if (!Q.HasField(K)) continue;
		// A name that is no role of this effect is the ID of somebody.
		const FString Role = Str(Q,K);
		const bool bRole = !RoleID(M,Role).IsEmpty();
		const FString Somebody = bRole ? RoleID(M,Role) : Role;
		const auto* Row = Target(Somebody);
		const auto* Bindings = Obj(M,TEXT("bindings"));
		const bool bSame = Row && (!bRole || !Bindings || !Bindings->HasField(Role) || Int(*Bindings,Role) == Int(*Row,TEXT("generation")));
		Test(FString(K) == TEXT("exists") ? bSame : bSame && !Row->HasField(TEXT("quarantine")) && !Away(Somebody));
	}
	if (Q.HasField(TEXT("set")))
	{
		if (!Meets(M,Who)) Test(-1);
		else Test(Str(*Target(Owner),TEXT("set_id")) == Str(Q,TEXT("set")));
	}
	int32 Sources = 0;
	const TCHAR* Kind = nullptr;
	for (const TCHAR* K : {TEXT("attribute"),TEXT("given"),TEXT("level"),TEXT("copies"),TEXT("stacks"),TEXT("hit"),TEXT("random"),TEXT("number"),TEXT("curve"),TEXT("call"),TEXT("component")})
		if (Q.HasField(K)) { Kind = K; ++Sources; }
	for (const TCHAR* K : {TEXT("label"),TEXT("effect")})
	{
		if (!Q.HasField(K)) continue;
		const FString Name = Str(Q,K);
		if (!Id(Name) || Owner.IsEmpty() || (Who != TEXT("owner") && Who != TEXT("target") && !Meets(M,Who))) return -1;
		int32 Count = 0;
		if (FString(K) == TEXT("label")) Count = LabelCount(Owner,Name);
		else
			for (const FString& Handle : Ordered(Owner))
				if (const auto* Other = Member(Handle); Other && IsOn(*Other) && Str(*Other,TEXT("effect")) == Name) ++Count;
		Test(bBounds && !Sources ? Within(Count) : int32(Count > 0));
	}
	if (Sources == 1)
	{
		double X = 0;
		const bool bPlain = FString(Kind) == TEXT("attribute") && !Meets(M,Who);
		if (bPlain || !Amount(Q,M,X)) Test(-1);
		else Test(bBounds ? Within(X) : FString(Kind) == TEXT("attribute") ? 1 : int32(X != 0));
	}
	else if (Sources > 1) return -1;
	if (Q.HasField(TEXT("least_level")) || Q.HasField(TEXT("most_level")))
	{
		if (!OptionalFields(Q,EJson::Number,{TEXT("least_level"),TEXT("most_level")})) return -1;
		Test(Num(M,TEXT("level"),1) >= Num(Q,TEXT("least_level"),-1.e100) && Num(M,TEXT("level"),1) <= Num(Q,TEXT("most_level"),1.e100));
	}
	const struct { const TCHAR* Word; const TCHAR* Field; } Identities[] = {{TEXT("effects"),TEXT("effect")}, {TEXT("ids"),TEXT("handle")}, {TEXT("sources"),TEXT("source")},
		{TEXT("origins"),TEXT("origin")}, {TEXT("kinds"),TEXT("source_kind")}};
	for (const auto& Entry : Identities)
	{
		if (!Q.HasField(Entry.Word)) continue;
		if (!IdList(Q,Entry.Word) || Arr(Q,Entry.Word).IsEmpty()) return -1;
		Test(Has(Arr(Q,Entry.Word),Str(M,Entry.Field)));
	}
	if (Q.HasField(TEXT("changes")))
	{
		const auto& Names = Arr(Q,TEXT("changes"));
		if (!IdList(Q,TEXT("changes")) || Names.IsEmpty()) return -1;
		// A blow changes one attribute, whatever else its effect does.
		bool bAffected = Has(Names,Str(M,TEXT("attribute")));
		if (!M.HasField(TEXT("attribute")))
			for (const TCHAR* List : {TEXT("on_tick"),TEXT("while_active"),TEXT("alters")})
				for (const auto& V : Arr(D,List)) bAffected |= Has(Names,Str(*V->AsObject(),TEXT("attribute")));
		Test(bAffected);
	}
	for (const TCHAR* K : {TEXT("tags"),TEXT("labels"),TEXT("origin_labels"),TEXT("origin_now")})
	{
		if (!Q.HasField(K)) continue;
		const auto* Mask = Obj(Q,K);
		if (!Mask) return -1;
		const FString Key = K;
		for (const TCHAR* Op : {TEXT("all"),TEXT("any"),TEXT("none")})
		{
			if (!Mask->HasField(Op)) continue;
			if (!IdList(*Mask,Op) || Arr(*Mask,Op).IsEmpty()) return -1;
			if (Key == TEXT("origin_now") && !Meets(M,TEXT("origin"))) return -1;
			int32 Count = 0;
			for (const auto& Word : Arr(*Mask,Op))
				Count += Key == TEXT("origin_now") ? Labelled(Str(M,TEXT("origin")),Word->AsString()) : Has(Arr(M,K),Word->AsString()) ||
					(Key != TEXT("origin_labels") && Has(Arr(D,K),Word->AsString()));
			Test(FString(Op) == TEXT("any") ? Count > 0 : FString(Op) == TEXT("none") ? Count == 0 : Count == Arr(*Mask,Op).Num());
		}
	}
	return bKnown ? Combined : -1;
}

static bool Missing(FEffects& E, ELack Kind, const FString& What)
{
	E.Lack = Kind;
	E.LackOf = What;
	return false;
}
bool FEffects::Number(const FJsonObject& Holder, const FString& Field, const FJsonObject& M, double& Value, int32 Depth)
{
	if (Depth > 8) return Missing(*this,ELack::Never,Field);
	if (Holder.HasTypedField<EJson::Number>(Field)) { Value = Num(Holder,Field); return true; }
	const auto* E = Obj(Holder,Field);
	return E ? Amount(*E,M,Value,Depth) : Missing(*this,ELack::Never,Field);
}

/** Read one attribute for an amount. A contribution can be left out, and temporary changes can join the ordinary fold. */
static bool ReadAttribute(FEffects& E, const FJsonObject& Expr, const FJsonObject& M, double& X, int32 Depth)
{
	auto& C = E.C;
	const FString Who = Str(Expr,TEXT("of"),TEXT("owner")), Name = Str(Expr,TEXT("attribute"));
	const FString Owner = RoleID(M,Who);
	const FString What = Who + TEXT(".") + Name;
	if (Owner.IsEmpty()) return Missing(E,ELack::Never,What);
	const auto* Row = E.Target(Owner);
	const auto* Bindings = Obj(M,TEXT("bindings"));
	// Somebody who is only away comes back. An owner that was replaced or removed never does.
	if (!Row || (Bindings && Bindings->HasField(Who) && Int(*Bindings,Who) != Int(*Row,TEXT("generation")))) return Missing(E,ELack::Never,What);
	if (E.Away(Owner) || Row->HasField(TEXT("quarantine"))) return Missing(E,ELack::Waits,What);
	const auto* Fields = Obj(*Row,TEXT("attributes"));
	const auto* D = Fields ? Obj(*Fields,Name) : nullptr;
	if (!D) return Missing(E,ELack::Never,What);
	if (!Bool(*D,TEXT("available"),true)) return Missing(E,ELack::Waits,What);
	TSharedPtr<FJsonObject> Filtered;
	if (Expr.HasField(TEXT("only_from")) || Expr.HasField(TEXT("changed_by")))
	{
		FESGContext Query;
		Query.Root = Share(*C.Root);
		Query.Issuer = C.Issuer;
		Query.Module = TEXT("effects");
		Query.Now = C.Now;
		Query.Worker = C.Worker;
		static const FString Temporary(TEXT("changed_by"));
		if (Expr.HasField(TEXT("changed_by")))
		{
			FList Parts;
			for (const auto& V : Arr(Expr,TEXT("changed_by")))
			{
				const auto& Change = *V->AsObject();
				double Value;
				if (!E.Number(Change,TEXT("amount"),M,Value,Depth+1)) return false;
				auto Part = MakeShared<FJsonObject>();
				Part->SetStringField(TEXT("attribute"),Name);
				Part->SetStringField(TEXT("op"),Str(Change,TEXT("op"),TEXT("add")));
				Part->SetStringField(TEXT("key"),TEXT("part_") + LexToString(Parts.Num()));
				Part->SetNumberField(TEXT("amount"),Value);
				if (Change.HasField(TEXT("layer"))) Part->SetNumberField(TEXT("layer"),Int(Change,TEXT("layer")));
				Parts.Add(MakeShared<FJsonValueObject>(Part));
			}
			FJsonObject Join;
			Join.SetStringField(TEXT("owner"),Owner);
			Join.SetStringField(TEXT("source"),Temporary);
			Join.SetArrayField(TEXT("parts"),MoveTemp(Parts));
			if (!Query.Run(TEXT("attribute_modify"),Join)) return Missing(E,ELack::Never,What);
		}
		FJsonObject Args;
		Args.SetStringField(TEXT("owner"),Owner);
		Args.SetStringField(TEXT("attribute"),Name);
		if (Expr.HasField(TEXT("only_from")))
		{
			auto Sources = Arr(Expr,TEXT("only_from"));
			if (Expr.HasField(TEXT("changed_by"))) Sources.Add(MakeShared<FJsonValueString>(Temporary));
			Args.SetArrayField(TEXT("include_sources"),Sources);
		}
		if (!Query.Run(TEXT("attribute_amount"),Args)) return Missing(E,ELack::Never,What);
		Filtered = Query.Output;
		D = Filtered.Get();
	}
	const auto Read = Str(Expr,TEXT("read"),TEXT("value"));
	const bool bPool = Str(*D,TEXT("kind")) == TEXT("pool");
	if (Read == TEXT("earned") || Read == TEXT("bonus"))
	{
		if (bPool) return Missing(E,ELack::Never,What);
		X = Read == TEXT("earned") ? Num(*D,TEXT("base")) - Num(*D,TEXT("initial")) : Num(*D,TEXT("amount")) - Num(*D,TEXT("base"));
		return true;
	}
	const FString Key = Listed(TEXT("value final"),Read) ? FString(TEXT("amount")) : Read;
	if (!D->HasTypedField<EJson::Number>(Key) || (Key == TEXT("share") && !D->HasField(TEXT("cap_id")) && !D->HasField(TEXT("maximum")))) return Missing(E,ELack::Never,What);
	X = Num(*D,Key);
	return true;
}

// With a seed of the host only its decision, the effect and the owner count. Without one the number of the member does too,
// so two of them never share their luck. A trial draws that differently, or it would tell what is going to happen.
FString FEffects::Luck(const FJsonObject& M) const
{
	const FString Seed = LexToString(Int(M,TEXT("seed"))) + TEXT("|");
	if (Int(M,TEXT("random_version")) == 2) return Seed + Str(M,TEXT("effect")) + TEXT("|") + Str(M,TEXT("owner"));
	return Seed + Str(M,TEXT("handle")) + (Rows().HasField(TEXT("trial")) ? TEXT("|trial") : TEXT(""));
}

// times * (before + input) + plus, then the bounds. Every operand can be an amount of its own.
// A missing optional capture disables the entire guard. It never silently contributes zero.
bool FEffects::Amount(const FJsonObject& E, const FJsonObject& M, double& Value, int32 Depth)
{
	if (Depth > 8) return Missing(*this,ELack::Never,TEXT("depth"));
	if (Str(E,TEXT("when")) == TEXT("start"))
	{
		const auto* Stored = Obj(M,TEXT("snapshots"));
		const FString Key = E.HasField(TEXT("slot")) ? Str(E,TEXT("slot")) : Json(E);
		if (Stored && Stored->HasTypedField<EJson::Number>(Key)) { Value = Num(*Stored,Key); return true; }
	}
	double X = 0;
	if (E.HasField(TEXT("random")))
	{
		if (IsPreview() || !M.HasField(TEXT("seed")) || !CheckRange(E)) return Missing(*this,ELack::Never,TEXT("random"));
		const auto& Range = Arr(E,TEXT("random"));
		const double L = Range[0]->AsNumber(), H = Range[1]->AsNumber();
		// The decision is pinned with the seed. Every draw has its own place, so frames and retries agree.
		FString Stream = TEXT("effect_v1|") + Luck(M) + TEXT("|") + LexToString(Int(M,TEXT("ordinal"))) + TEXT("|") + Str(E,TEXT("draw_slot")) + TEXT("|") + (bImmediate ? TEXT("start") : TEXT("tick")) + TEXT("|") + LexToString(Int(M,TEXT("hit_index")));
		if (M.HasField(TEXT("blow"))) Stream += TEXT("|") + Str(M,TEXT("blow"));
		if (Bool(E,TEXT("whole")) || Int(E,TEXT("whole")) == 1) X = L + World::Draw(Stream,uint32(H-L)+1);
		else X = L + (H-L) * (double(World::Draw(Stream,MAX_uint32)) / double(MAX_uint32));
	}
	else if (E.HasField(TEXT("number"))) X = Num(E,TEXT("number"));
	else if (E.HasField(TEXT("attribute")))
	{
		if (!ReadAttribute(*this,E,M,X,Depth)) return false;
	}
	else if (E.HasField(TEXT("call")))
	{
		const auto Name = Str(E,TEXT("call")), Output = Str(E,TEXT("out"));
		bool bDeclared = false;
		for (const auto& V : Arr(ProgramOf(M),TEXT("calculates"))) bDeclared |= Str(*V->AsObject(),TEXT("name")) == Name;
		if (bDeclared)
		{
			const auto* Start = Obj(M,TEXT("calculated"));
			const auto* Tick = Obj(M,TEXT("tick_calculated"));
			const auto* Result = Start ? Obj(*Start,Name) : nullptr;
			if (!Result && Tick && !bImmediate) Result = Obj(*Tick,Name);
			if (!Result || !Result->HasTypedField<EJson::Number>(Output)) return Missing(*this,ELack::Waits,Name);
			X = Num(*Result,Output);
		}
		else
		{
			FJsonObject With;
			static const FJsonObject Nothing{};
			if (const auto* Inputs = Obj(E,TEXT("with")))
				for (const auto& Pair : Inputs->Values)
				{
					double Input;
					if (!Number(*Inputs,FString(*Pair.Key),M,Input,Depth+1)) return false;
					With.SetNumberField(Pair.Key,Input);
				}
			const auto* Settings = Obj(E,TEXT("settings"));
			if (!CallFunction(Name,int32(Int(E,TEXT("version"))),With,Settings ? *Settings : Nothing,Output,X)) return Missing(*this,ELack::Never,Name);
		}
	}
	else if (E.HasField(TEXT("component")))
	{
		const auto* All = Obj(M,TEXT("components"));
		const auto* Part = All ? Obj(*All,Str(E,TEXT("component"))) : nullptr;
		const auto* State = Part ? Obj(*Part,TEXT("state")) : nullptr;
		if (!State || !State->HasTypedField<EJson::Number>(Str(E,TEXT("out")))) return Missing(*this,ELack::Never,Str(E,TEXT("component")));
		X = Num(*State,Str(E,TEXT("out")));
	}
	else if (E.HasField(TEXT("given")))
	{
		const auto Name = Str(E,TEXT("given"));
		const auto* Inputs = Obj(M,TEXT("inputs"));
		const bool bGiven = Inputs && Inputs->HasTypedField<EJson::Number>(Name);
		if (!bGiven && !E.HasTypedField<EJson::Number>(TEXT("default"))) return Missing(*this,ELack::Waits,Name);
		X = bGiven ? Num(*Inputs,Name) : Num(E,TEXT("default"));
	}
	else if (E.HasField(TEXT("curve")))
	{
		double At;
		if (!Number(E,TEXT("at"),M,At,Depth+1)) return false;
		if (!CurveValue(E,At,X)) return Missing(*this,ELack::Never,TEXT("curve"));
	}
	else if (E.HasField(TEXT("hit")))
	{
		if (!M.HasField(TEXT("hit"))) return Missing(*this,ELack::Never,TEXT("hit"));
		X = Num(E,TEXT("hit")) * Num(M,TEXT("hit"));
	}
	else if (E.HasField(TEXT("level"))) X = Num(E,TEXT("level")) * Num(M,TEXT("level"),1);
	else if (E.HasField(TEXT("copies"))) X = Num(E,TEXT("copies")) * Num(M,TEXT("copies"),1);
	else if (E.HasField(TEXT("stacks"))) X = Num(E,TEXT("stacks")) * Num(M,TEXT("stacks"),1);
	else return Missing(*this,ELack::Never,TEXT("amount"));
	double Before = 0, Times = 1, Plus = 0;
	if ((E.HasField(TEXT("before")) && !Number(E,TEXT("before"),M,Before,Depth+1)) || (E.HasField(TEXT("times")) && !Number(E,TEXT("times"),M,Times,Depth+1)) ||
		(E.HasField(TEXT("plus")) && !Number(E,TEXT("plus"),M,Plus,Depth+1))) return false;
	Value = Times * (X + Before) + Plus;
	if (!FMath::IsFinite(Value) || FMath::Abs(Value) > 1.e100) return Missing(*this,ELack::Never,TEXT("overflow"));
	Value = FMath::Clamp(Value,Num(E,TEXT("least"),-1.e100),Num(E,TEXT("most"),1.e100));
	return true;
}

bool FEffects::Span(const FJsonObject& D, const TCHAR* Seconds, const TCHAR* Ms, const FJsonObject& M, int64& Out)
{
	const bool bMs = D.HasField(Ms);
	const TCHAR* Key = bMs ? Ms : Seconds;
	Out = 0;
	if (!D.HasField(Key)) return true;
	if (!Obj(D,Key)) { Out = Millis(D,Seconds,Ms); return Out > 0; }
	double Value;
	if (!Number(D,Key,M,Value)) return false;
	Value = FMath::FloorToDouble((bMs ? Value : Value * 1000) + .5);
	if (Value < 1 || Value > 2147483647000.) return Missing(*this,ELack::Never,Key);
	Out = int64(Value);
	return true;
}

/** Store every value that a program reads once, under its place in the program. */
static bool Snap(FEffects& E, const FJsonObject& Node, FJsonObject& M, bool bLaunch)
{
	const bool bTarget = bLaunch && Node.HasField(TEXT("attribute")) && Listed(TEXT("owner target"),Str(Node,TEXT("of"),TEXT("owner")));
	if (Str(Node,TEXT("when")) == TEXT("start") && !bTarget)
	{
		double Value;
		if (!E.Amount(Node,M,Value)) return false;
		Ensure(M,TEXT("snapshots")).SetNumberField(Node.HasField(TEXT("slot")) ? Str(Node,TEXT("slot")) : Json(Node),Value);
		return true;
	}
	for (const auto& Pair : Node.Values)
	{
		if (Pair.Value->Type == EJson::Object && !Snap(E,*Pair.Value->AsObject(),M,bLaunch)) return false;
		if (Pair.Value->Type == EJson::Array)
			for (const auto& V : Pair.Value->AsArray()) if (V->Type == EJson::Object && !Snap(E,*V->AsObject(),M,bLaunch)) return false;
	}
	return true;
}
bool FEffects::Pin(FJsonObject& M, bool bLaunch)
{
	for (const TCHAR* Who : {TEXT("owner"),TEXT("origin"),TEXT("source")})
		if (const auto* Row = Target(Str(M,Who))) Ensure(M,TEXT("bindings")).SetNumberField(Who,Int(*Row,TEXT("generation")));
	if (const auto* Roles = Obj(M,TEXT("others")))
		for (const FString& Role : World::SortedKeys(*Roles))
		{
			const auto* Row = Target(Str(*Roles,Role));
			if (!Row) return C.Fail(TEXT("missing_target"));
			Ensure(M,TEXT("bindings")).SetNumberField(Role,Int(*Row,TEXT("generation")));
		}
	const auto& D = ProgramOf(M);
	for (const TCHAR* List : {TEXT("on_tick"),TEXT("while_active"),TEXT("alters"),TEXT("shows"),TEXT("starts")})
		for (const auto& V : Arr(D,List))
			if (!Snap(*this,*V->AsObject(),M,bLaunch)) return C.Fail(TEXT("missing_number"));
	if (const auto* Needs = Obj(D,TEXT("needs")))
		for (const TCHAR* K : {TEXT("to_work"),TEXT("to_last")})
			if (const auto* Node = Obj(*Needs,K); Node && !Snap(*this,*Node,M,bLaunch)) return C.Fail(TEXT("missing_number"));
	return true;
}

void FEffects::AskAgain(const FJsonObject& M)
{
	TMap<FString,TSet<FString>> Living;
	TSet<FString> Striking;
	Reads(M,Living,Striking);
	for (const auto& Pair : Living) Dirty.Add(Pair.Key);
}

// The entries of one list with their amounts. An input that never comes leaves only its own entry out.
bool FEffects::Capture(const FJsonObject& M, const TCHAR* Field, FList& Entries, bool bAll)
{
	const auto& D = ProgramOf(M);
	const bool bTicks = FString(Field) == TEXT("on_tick");
	int32 Index = 0;
	for (const auto& V : Arr(D,Field))
	{
		const int32 Slot = Index++;
		const auto& Template = *V->AsObject();
		if (Template.HasField(TEXT("only")) && Str(Template,TEXT("only")) != (bImmediate ? TEXT("at_once") : TEXT("ticks"))) continue;
		if (const auto* Gate = Obj(Template,TEXT("if")); Gate && Match(*Gate,M) != 1) continue;
		auto Entry = MakeShared<FJsonObject>();
		const auto Op = Str(Template,TEXT("op"),TEXT("add"));
		Entry->SetStringField(TEXT("attribute"),Str(Template,TEXT("attribute")));
		Entry->SetStringField(TEXT("op"),Op);
		Entry->SetStringField(TEXT("key"),Str(Template,TEXT("key"),TEXT("part_") + LexToString(Slot)));
		Entry->SetNumberField(TEXT("hit_index"),Slot);
		if (Template.HasField(TEXT("layer"))) Entry->SetNumberField(TEXT("layer"),Int(Template,TEXT("layer")));
		if (Template.HasField(TEXT("tags"))) Entry->SetArrayField(TEXT("tags"),Arr(Template,TEXT("tags")));
		Lack = ELack::None;
		double Value = 0, Floor = 0;
		bool bKnown = Number(Template,TEXT("amount"),M,Value) && (!Template.HasField(TEXT("not_below")) || Number(Template,TEXT("not_below"),M,Floor));
		for (const TCHAR* Scale : {TEXT("copies"),TEXT("stacks")})
		{
			if (!bKnown || !Bool(Template,FString(Scale) == TEXT("copies") ? TEXT("per_copy") : TEXT("per_stack"))) continue;
			const double Times = Num(M,Scale,1);
			Value = Op == TEXT("multiply") || Op == TEXT("divide") ? FMath::Pow(Value,Times) : Value * Times;
			if (Op == TEXT("set") || !FMath::IsFinite(Value)) bKnown = Missing(*this,ELack::Never,TEXT("overflow"));
		}
		if (bKnown)
		{
			Entry->SetNumberField(TEXT("amount"),Value);
			if (Template.HasField(TEXT("not_below"))) Entry->SetNumberField(TEXT("not_below"),Floor);
		}
		else if (bAll || (bTicks && !bImmediate && Lack == ELack::Never) || (bTicks && LackOf == TEXT("random") && IsPreview())) Entry->SetStringField(TEXT("missing"),LackOf);
		else return false;
		Entries.Add(MakeShared<FJsonValueObject>(Entry));
	}
	return true;
}

bool FEffects::Ticket(const FJsonObject& Step, const FJsonObject& D, const FJsonObject& M, bool bTick, FJsonObject& Out)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	auto& Subjects = Ensure(Out,TEXT("subjects"));
	auto CaptureSubject = [&](const FString& Role, bool bRequired)
	{
		const auto ID = RoleID(M,Role);
		const auto* Row = Id(ID) ? Target(ID) : nullptr;
		// An item or a place without attributes has no revision.
		if (!Row && !bRequired) return !bTick || !Bound(M,Role);
		if (!Row || Away(ID) || Row->HasField(TEXT("quarantine")) || (bTick && Bound(M,Role) != Int(*Row,TEXT("generation")))) return false;
		auto& Subject = Ensure(Subjects,Role);
		Subject.SetStringField(TEXT("owner"),ID);
		Subject.SetNumberField(TEXT("generation"),Int(*Row,TEXT("generation")));
		Subject.SetNumberField(TEXT("revision"),Int(*Row,TEXT("changes")));
		return true;
	};
	if (!CaptureSubject(TEXT("owner"),true)) return C.Fail(TEXT("stale_calculation"));
	for (const TCHAR* Role : {TEXT("source"),TEXT("origin")})
		if (M.HasField(Role) && !CaptureSubject(Role,false)) return C.Fail(TEXT("stale_calculation"));
	if (const auto* Others = Obj(M,TEXT("others")))
		for (const FString& Role : World::SortedKeys(*Others)) if (!CaptureSubject(Role,true)) return C.Fail(TEXT("stale_calculation"));
	auto Input = Clone(Step);
	Input->RemoveField(TEXT("calculated"));
	Out.SetObjectField(TEXT("step"),Input);
	Out.SetStringField(TEXT("program"),Json(*Program(D)));
	Out.SetStringField(TEXT("issuer"),C.Issuer);
	Out.SetStringField(TEXT("scope"),C.Scope);
	FList List;
	for (const auto& V : Arr(D,TEXT("calculates")))
	{
		const auto& Decl = *V->AsObject();
		if ((Str(Decl,TEXT("when")) == TEXT("tick")) != bTick) continue;
		auto Call = Clone(Decl);
		if (Decl.HasField(TEXT("world")))
		{
			const auto Subject = RoleID(M,Str(Decl,TEXT("of"),TEXT("owner")));
			if (!Id(Subject)) return C.Fail(TEXT("missing_target"));
			Call->SetStringField(TEXT("target"),Subject);
		}
		else
		{
			auto Captures = MakeShared<FJsonObject>();
			if (const auto* Known = Obj(Decl,TEXT("with")))
				for (const auto& Pair : Known->Values)
				{
					double X;
					if (!Number(*Known,FString(*Pair.Key),M,X)) return C.Fail(TEXT("missing_number"));
					Captures->SetNumberField(Pair.Key,X);
				}
			Call->SetObjectField(TEXT("with"),Captures);
			Ensure(*Call,TEXT("settings"));
		}
		List.Add(MakeShared<FJsonValueObject>(Call));
	}
	if (List.IsEmpty()) return C.Fail(TEXT("no_calculation"));
	Out.SetArrayField(TEXT("calls"),List);
	return Json(Out).Len() <= 32768 || C.Fail(TEXT("calculation_too_large"));
}

bool FEffects::BindCalculations(const FJsonObject& Step, const FJsonObject& D, FJsonObject& M, bool bTick)
{
	bool bRequired = false;
	for (const auto& V : Arr(D,TEXT("calculates"))) bRequired |= (Str(*V->AsObject(),TEXT("when")) == TEXT("tick")) == bTick;
	if (!bRequired) return !Step.HasField(TEXT("calculated")) || C.Fail(TEXT("invalid_calculation"));
	const auto* Evidence = Obj(Step,TEXT("calculated"));
	if (!Evidence) return C.Fail(TEXT("missing_calculation"));
	const auto* Original = Obj(*Evidence,TEXT("ticket"));
	const auto* Values = Obj(*Evidence,TEXT("values"));
	const auto* Providers = Obj(*Evidence,TEXT("providers"));
	FJsonObject Expected;
	if (!Original || !Values || !Providers || !Ticket(Step,D,M,bTick,Expected) ||
		!Json(Expected).Equals(Json(*Original),ESearchCase::CaseSensitive)) return C.Fail(TEXT("stale_calculation"));
	const auto& List = Arr(Expected,TEXT("calls"));
	if (Values->Values.Num() != List.Num()) return C.Fail(TEXT("invalid_calculation_output"));
	for (const auto& V : List)
	{
		const auto& Call = *V->AsObject();
		const auto Name = Str(Call,TEXT("name"));
		const auto* Result = Obj(*Values,Name);
		if (!Result || !ValidOutputs(Call,*Result)) return C.Fail(TEXT("invalid_calculation_output"));
		if (Call.HasField(TEXT("world")))
		{
			const auto* Stamp = Obj(*Providers,Name);
			if (!Stamp || !CheckProvider(C,Call,*Stamp)) return C.Fail(TEXT("stale_calculation"));
		}
	}
	M.SetObjectField(bTick ? TEXT("tick_calculated") : TEXT("calculated"),Clone(*Values));
	return true;
}

/** What Attributes folds of one entry, and nothing of the program. */
static FRow Part(const FJsonObject& Entry)
{
	auto Row = MakeShared<FJsonObject>();
	for (const TCHAR* Field : {TEXT("attribute"),TEXT("op"),TEXT("key"),TEXT("amount"),TEXT("layer")})
		if (const auto Value = Entry.TryGetField(Field)) Row->SetField(Field,Value);
	return Row;
}

bool FEffects::Contribute(const FString& Handle, bool bEnabled)
{
	const auto Row = Hold(Handle);
	if (!Row) return true;
	const auto& M = *Row;
	const auto& D = ProgramOf(M);
	const FString Owner = Str(M,TEXT("owner"));
	const auto* O = Target(Owner);
	const auto* Sources = O ? Obj(*O,TEXT("sources")) : nullptr;
	const auto* Current = Sources ? Obj(*Sources,TEXT("effects/") + Handle) : nullptr;
	// An effect whose definition is lost keeps its values until it ends. A new version of one may not give any more.
	if (D.Values.IsEmpty() ? bEnabled : !Current && !D.HasField(TEXT("while_active"))) return true;
	FList Entries, Parts;
	if (bEnabled && !Capture(M,TEXT("while_active"),Entries)) return C.Fail(TEXT("missing_number"));
	for (const auto& V : Entries) Parts.Add(MakeShared<FJsonValueObject>(Part(*V->AsObject())));
	if (!Current && Parts.IsEmpty()) return true;
	if (Current)
	{
		// A former release has left more in these rows than counts. That alone is no reason to write them again.
		FList Known;
		for (const auto& V : Arr(*Current,TEXT("parts"))) if (V->Type == EJson::Object) Known.Add(MakeShared<FJsonValueObject>(Part(*V->AsObject())));
		if (Same(FJsonValueArray(Known),FJsonValueArray(Parts))) return true;
	}
	FJsonObject A;
	A.SetStringField(TEXT("source"),Handle);
	A.SetStringField(TEXT("owner"),Owner);
	if (M.HasField(TEXT("generation"))) A.SetNumberField(TEXT("generation"),Int(M,TEXT("generation")));
	A.SetArrayField(TEXT("parts"),MoveTemp(Parts));
	Dirty.Add(Owner);
	++Calls;
	return C.Run(TEXT("attribute_modify"),A);
}

// Each part of a member has its own representative. So a stop that only silences the ticks of the newest
// member leaves its value in charge and lets the next one strike.
bool FEffects::Sync(const FString& Group)
{
	for (int32 Round=0; Round<=128; ++Round)
	{
		const auto Members = InGroup(Group);
		if (Members.IsEmpty()) return true;
		const auto* Policy = StackingOf(ProgramOf(*Member(Members[0])));
		const FString Mode = Policy ? Str(*Policy,TEXT("numbers"),TEXT("newest")) : FString(TEXT("each"));
		FString Values, Beats, Guards;
		int32 Total = 0;
		for (const FString& Key : Members)
		{
			const auto& M = *Member(Key);
			auto Consider = [&](FString& Winner)
			{
				if (Winner.IsEmpty() || Mode == TEXT("newest") || (Mode == TEXT("strongest") && Num(M,TEXT("strength")) > Num(*Member(Winner),TEXT("strength")))) Winner = Key;
			};
			const bool bValues = Works(M,TEXT("values")), bBeats = Works(M,TEXT("ticks")), bGuards = Works(M,TEXT("guards"));
			if (bValues || bBeats || bGuards || Works(M,TEXT("labels"))) ++Total;
			if (bValues) Consider(Values);
			if (bBeats && !M.HasField(TEXT("suppressed"))) Consider(Beats);
			if (bGuards) Consider(Guards);
		}
		bool bAgain = false;
		for (const FString& Key : Members)
		{
			const auto Row = Hold(Key);
			const auto& Old = *Row;
			const bool bEach = Mode == TEXT("each");
			const bool bValue = Works(Old,TEXT("values")) && (bEach || Key == Values);
			const bool bBeat = Works(Old,TEXT("ticks")) && (bEach || Key == Beats), bGuard = Works(Old,TEXT("guards")) && (bEach || Key == Guards);
			auto Differs = [&](const TCHAR* Field, bool bWanted) { return bWanted == bValue ? Old.HasField(Field) : !Old.HasField(Field) || Bool(Old,Field) != bWanted; };
			if (Int(Old,TEXT("stacks")) != Total || !Old.HasField(TEXT("selected")) || Bool(Old,TEXT("selected")) != bValue || Differs(TEXT("tick_selected"),bBeat) || Differs(TEXT("guard_selected"),bGuard))
			{
				auto& M = Edit(Key);
				M.SetNumberField(TEXT("stacks"),Total);
				M.SetBoolField(TEXT("selected"),bValue);
				if (bBeat != bValue) M.SetBoolField(TEXT("tick_selected"),bBeat); else M.RemoveField(TEXT("tick_selected"));
				if (bGuard != bValue) M.SetBoolField(TEXT("guard_selected"),bGuard); else M.RemoveField(TEXT("guard_selected"));
			}
			if (!bIsolate)
			{
				if (!Contribute(Key,bValue)) return false;
				continue;
			}
			FString Refusal;
			if (Try([&] { return Contribute(Key,bValue); },Refusal)) continue;
			if (IsCapacity(Refusal)) return C.Fail(Refusal);
			if (!bValue)
			{
				// What it gave cannot be taken back now. Say so once, and try again when its owner changes.
				if (const auto* Known = Obj(Old,TEXT("trouble")); Known && Str(*Known,TEXT("reason")) == Refusal) continue;
				Watch(Key,false);
				Ensure(Edit(Key),TEXT("trouble")).SetStringField(TEXT("reason"),Refusal);
				Watch(Key,true);
				Event(TEXT("effect_unstable"),*Member(Key),C.Now,Refusal);
				continue;
			}
			// Attributes cannot fold this value. The effect rests with its reason and is asked again when its owner changes.
			Watch(Key,false);
			auto& M = Edit(Key);
			M.SetBoolField(TEXT("inhibited"),true);
			M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
			Ensure(M,TEXT("trouble")).SetStringField(TEXT("reason"),Refusal);
			M.RemoveField(TEXT("partial_hold"));
			Watch(Key,true);
			Try([&] { return Contribute(Key,false); },Refusal);
			Event(TEXT("effect_unstable"),*Member(Key),C.Now,Str(*Obj(*Member(Key),TEXT("trouble")),TEXT("reason")));
			bAgain = true;
			break;
		}
		if (!bAgain) return C.Error.IsEmpty();
	}
	return true;
}

/** What the living parts of one group read, and what the group changes for others. */
static void Edges(FEffects& E, const FString& Group, TSet<FString>& Inputs, TMultiMap<FString,FString>& Producers)
{
	for (const FString& Handle : E.InGroup(Group))
	{
		const auto& M = *E.Member(Handle);
		const auto& D = E.ProgramOf(M);
		const auto Owner = Str(M,TEXT("owner"));
		const auto* Attributes = Obj(*E.C.Root,TEXT("attributes"));
		const auto* People = Attributes ? Obj(*Attributes,TEXT("owners")) : nullptr;
		Producers.AddUnique(Owner + TEXT("/!") + Str(M,TEXT("effect")),Group);
		for (const auto& Label : Arr(D,TEXT("labels"))) Producers.AddUnique(Owner + TEXT("/#") + Label->AsString(),Group);
		for (const auto& Label : Arr(M,TEXT("labels"))) Producers.AddUnique(Owner + TEXT("/#") + Label->AsString(),Group);
		TFunction<void(const FJsonObject&)> Look = [&](const FJsonObject& Node)
		{
			if (Str(Node,TEXT("when")) == TEXT("start")) return;
			const auto Source = RoleID(M,Str(Node,TEXT("of"),TEXT("owner")));
			// The base moves with hits only. No contribution can feed it.
			if (Node.HasField(TEXT("attribute")) && !Listed(TEXT("base earned"),Str(Node,TEXT("read"))))
			{
				// Keep even an empty selection live for changes to the base.
				const auto Field = Source + TEXT("/") + Str(Node,TEXT("attribute"));
				if (Node.HasField(TEXT("only_from")))
					for (const auto& V : Arr(Node,TEXT("only_from"))) Inputs.Add(Field + TEXT("/") + V->AsString());
				else Inputs.Add(Field);
			}
			if (Node.HasField(TEXT("label"))) Inputs.Add(Source + TEXT("/#") + Str(Node,TEXT("label")));
			if (Node.HasField(TEXT("effect"))) Inputs.Add(Source + TEXT("/!") + Str(Node,TEXT("effect")));
			if (const auto* Current = Obj(Node,TEXT("origin_now")))
				for (const TCHAR* Mask : {TEXT("all"),TEXT("any"),TEXT("none")})
					for (const auto& Word : Arr(*Current,Mask)) Inputs.Add(Str(M,TEXT("origin")) + TEXT("/#") + Word->AsString());
			for (const auto& Pair : Node.Values)
			{
				if (Pair.Value->Type == EJson::Object) Look(*Pair.Value->AsObject());
				else if (Pair.Value->Type == EJson::Array)
					for (const auto& V : Pair.Value->AsArray()) if (V->Type == EJson::Object) Look(*V->AsObject());
			}
		};
		if (const auto* Needs = Obj(D,TEXT("needs")))
			for (const TCHAR* K : {TEXT("to_work"),TEXT("to_last")}) if (const auto* Node = Obj(*Needs,K)) Look(*Node);
		for (const auto& V : Arr(D,TEXT("while_active")))
		{
			const auto& Part = *V->AsObject();
			for (const TCHAR* K : {TEXT("amount"),TEXT("if")}) if (const auto* Node = Obj(Part,K)) Look(*Node);
			// Caps and attribute formulas carry a changed value into other fields, and links into other owners.
			TArray<FPlace> Work{FPlace(Owner,Str(Part,TEXT("attribute")))};
			for (int32 I=0; I<Work.Num(); ++I)
			{
				const FPlace Place = Work[I];
				const auto Field = Place.Key + TEXT("/") + Place.Value;
				Producers.AddUnique(Field,Group);
				Producers.AddUnique(Field + TEXT("/") + Handle,Group);
				if (People) AddFollowers(*People,Place,Work);
			}
		}
	}
}

// Ask the conditions of one member again. Whoever is asked twice stays as it is.
bool FEffects::Ask(const FString& Handle, bool& bLeaves)
{
	auto Row = Hold(Handle);
	if (!Row) return true;
	const FString Owner = Str(*Row,TEXT("owner"));
	if (Away(Owner)) return true;
	auto Frozen = [&Row](const TCHAR* Reason)
	{
		const auto* Holds = Obj(*Row,TEXT("freezes"));
		return Holds && Holds->HasField(Reason);
	};
	if (Frozen(TEXT("@set")))
	{
		const auto* Life = Target(Owner);
		if (!Life || Life->HasField(TEXT("quarantine"))) return true;
		// The attributes of this owner are readable again.
		Watch(Handle,false);
		const bool bResumed = Pause(Handle,TEXT("@set"),false,false,TEXT("keep"),false);
		Watch(Handle,true);
		if (!bResumed) return false;
		Row = Hold(Handle);
	}
	if (Row->HasField(TEXT("trouble")))
	{
		// Its value could not be folded before. Try it on its own first, without telling anybody.
		FString Refusal;
		if (!Try([&]
		{
			Watch(Handle,false);
			auto& M = Edit(Handle);
			M.RemoveField(TEXT("trouble"));
			M.RemoveField(TEXT("inhibited"));
			Watch(Handle,true);
			return Contribute(Handle,Works(*Member(Handle),TEXT("values")));
		},Refusal))
		{
			if (IsCapacity(Refusal)) return C.Fail(Refusal);
			return true;
		}
		auto& M = Edit(Handle);
		M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
		if (!Trigger(TEXT("resumed"),*Member(Handle))) return false;
		Event(TEXT("effect_resumed"),*Member(Handle),C.Now);
		Row = Hold(Handle);
	}
	if (Row->HasField(TEXT("stuck")) && Int(*Row,TEXT("retry_at")) > Time(*Row)) Edit(Handle).SetNumberField(TEXT("retry_at"),Time(*Row));
	if (Row->HasField(TEXT("blocked")) && !Row->HasField(TEXT("capture_retry_at")) && !Row->HasField(TEXT("paused_at")))
	{
		// The input may have come back without a reply of the host.
		FList Known;
		if (!Strikes(*Row) || Capture(*Row,TEXT("on_tick"),Known)) { Block(Handle,-1); Row = Hold(Handle); }
	}
	const bool bRested = !Works(*Row,TEXT("ticks"));
	const auto* Needs = Obj(ProgramOf(*Row),TEXT("needs"));
	const auto* Work = Needs ? Obj(*Needs,TEXT("to_work")) : nullptr;
	const auto* Last = Needs ? Obj(*Needs,TEXT("to_last")) : nullptr;
	const int32 Stay = Last ? Match(*Last,*Row) : 1;
	if (Stay == 0 && !Bool(*Row,TEXT("equipment_grant"))) { bLeaves = true; return true; }
	FList Check;
	const int32 Working = Work ? Match(*Work,*Row) : 1;
	const bool bNumbers = Stay == 1 && Working >= 0 && Capture(*Row,TEXT("while_active"),Check);
	const bool bAllowed = Working == 1 && bNumbers;
	const bool bPartial = Working == 0 && bNumbers && Needs && Needs->HasField(TEXT("pauses"));
	const FString Back = Needs ? Str(*Needs,TEXT("back"),TEXT("keep")) : FString(TEXT("keep"));
	const bool bStops = Needs && Has(Arr(*Needs,TEXT("pauses")),TEXT("time")), bHeld = Frozen(TEXT("@condition")), bInhibited = Row->HasField(TEXT("inhibited"));
	if (bPartial != Bool(*Row,TEXT("partial_hold")))
	{
		auto& M = Edit(Handle);
		if (bPartial) M.SetBoolField(TEXT("partial_hold"),true); else M.RemoveField(TEXT("partial_hold"));
	}
	if (bStops)
	{
		if (bAllowed != bHeld) return true;
		Edit(Handle).RemoveField(TEXT("inhibited"));
		if (!Pause(Handle,TEXT("@condition"),!bAllowed,false,Back,false)) return false;
		return true;
	}
	if (bAllowed != bInhibited) return true;
	auto& M = Edit(Handle);
	if (bAllowed) M.RemoveField(TEXT("inhibited")); else M.SetBoolField(TEXT("inhibited"),true);
	M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
	if (M.HasField(TEXT("paused_at")) || M.HasField(TEXT("suppressed"))) return true;
	if (bAllowed && bRested && M.HasField(TEXT("period")) && Back != TEXT("keep"))
	{
		// The ticks rested with the condition, so the setting decides how their rhythm goes on.
		Block(Handle,-1);
		Beat(Edit(Handle),Time(*Row),Back == TEXT("tick"));
	}
	if (!Trigger(bAllowed ? TEXT("resumed") : TEXT("held"),*Member(Handle))) return false;
	Event(bAllowed ? TEXT("effect_resumed") : TEXT("effect_held"),*Member(Handle),C.Now);
	return true;
}

// Ask one group. Its providers were asked before. False also says that the rest of it needs another page.
bool FEffects::Visit(const FString& Group)
{
	TArray<FString> Leaving;
	if (!bIsolate)
	{
		for (const FString& Handle : InGroup(Group))
		{
			bool bLeaves = false;
			if (!Ask(Handle,bLeaves)) return false;
			if (bLeaves) Leaving.Add(Handle);
		}
		for (const FString& Handle : Leaving) if (!End(Handle,C.Now,EEnd::Removed)) return false;
		return Sync(Group);
	}
	auto One = [&](const FString& Handle, TFunctionRef<bool()> Body)
	{
		bool bStop = Yields();
		// Nothing below refuses for a reason of its own. Leave the member as it is then and say so.
		if (!bStop) Piece(true,bStop,Body,[&](const FString& Why) { if (const auto* M = Member(Handle)) Event(TEXT("effect_unstable"),*M,C.Now,Why); });
		return !bStop && C.Error.IsEmpty();
	};
	const auto Members = InGroup(Group);
	for (const FString& Handle : Members)
	{
		bool bLeaves = false;
		if (!One(Handle,[&] { return Ask(Handle,bLeaves); })) return false;
		if (bLeaves) Leaving.Add(Handle);
	}
	for (const FString& Handle : Leaving) if (!One(Handle,[&] { return End(Handle,C.Now,EEnd::Removed); })) return false;
	return Members.IsEmpty() || One(Members[0],[&] { return Sync(Group); });
}

// Build the graph of the groups that a change can reach, then ask them from the providers to the readers.
bool FEffects::Evaluate(const TArray<FString>& Groups)
{
	TMap<FString,TSet<FString>> Inputs;
	TMultiMap<FString,FString> Producers;
	for (const FString& Group : Groups) Edges(*this,Group,Inputs.Add(Group),Producers);
	TArray<FString> Order, Path;
	TSet<FString> Done;
	TFunction<bool(const FString&)> Follow = [&](const FString& Group)
	{
		if (Done.Contains(Group)) return true;
		if (Path.Contains(Group) || Path.Num() >= 32)
		{
			Path.Add(Group);
			FList Steps;
			for (const FString& Step : Path) Steps.Add(MakeShared<FJsonValueString>(Step));
			C.Output->SetArrayField(TEXT("path"),Steps);
			EF_LOG(SQLEffects,Warning,TEXT("Live effect dependency cycle or overlong dependency path: %s"),*FString::Join(Path,TEXT(" -> ")));
			if (!bClock) return C.Fail(TEXT("effect_dependency_cycle"));
			// An admission is refused. Work that is due goes on and names the group, in whatever order is left.
			if (const auto Rest = InGroup(Group); !Rest.IsEmpty()) Event(TEXT("effect_unstable"),*Member(Rest[0]),C.Now,TEXT("effect_dependency_cycle"));
			Path.Pop();
			return true;
		}
		Path.Add(Group);
		TArray<FString> Before;
		for (const FString& Input : Inputs.FindChecked(Group))
			for (auto It = Producers.CreateConstKeyIterator(Input); It; ++It) Before.AddUnique(It.Value());
		Before.Sort();
		for (const FString& Dependency : Before) if (!Follow(Dependency)) return false;
		Path.Pop();
		Done.Add(Group);
		Order.Add(Group);
		return true;
	};
	for (const FString& Group : Groups) if (!Follow(Group)) return false;
	for (const FString& Group : Order)
	{
		if (InGroup(Group).IsEmpty()) continue;
		// Together only as long as they fit. Otherwise they are asked one by one, and the next page does the rest.
		if (!bIsolate && IsFull()) return C.Fail(TEXT("action_budget"));
		if (!Visit(Group)) return false;
	}
	return true;
}

// Look again at whatever reads an owner that has changed, here or through another module. Effects that read
// nothing of a changed owner cost nothing.
bool FEffects::Reconcile()
{
	const auto* Watches = Family(TEXT("watches"));
	const auto* Owed = Family(TEXT("dirty"));
	if (!Watches || Watches->Values.IsEmpty())
	{
		Dirty.Reset();
		if (Owed) Head().RemoveField(TEXT("dirty"));
		return true;
	}
	TSet<FString> Seen = Dirty;
	Dirty.Reset();
	if (Owed) for (const auto& Pair : Owed->Values) Seen.Add(FString(*Pair.Key));
	EachUnseen(Obj(*C.Root,TEXT("attributes")),*Watches,[&](const FString& Owner) { Seen.Add(Owner); });
	if (Seen.IsEmpty()) return true;
	const TSet<FString> Changed = Seen;
	auto Front = Seen.Array();
	Front.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	TArray<TPair<int64,FString>> Found;
	TSet<FString> Known;
	for (int32 I=0; I<Front.Num(); ++I)
	{
		const auto* Watch = Obj(*Watches,Front[I]);
		const auto* Readers = Watch ? Obj(*Watch,TEXT("members")) : nullptr;
		if (!Readers) continue;
		for (const auto& Reader : Readers->Values)
		{
			const auto* M = Member(FString(*Reader.Key));
			if (!M) { bTorn = true; continue; }
			const FString Group = Str(*M,TEXT("group")), Owner = Str(*M,TEXT("owner"));
			if (!Known.Contains(Group)) { Known.Add(Group); Found.Emplace(Int(*M,TEXT("sequence")),Group); }
			if (!Seen.Contains(Owner)) { Seen.Add(Owner); Front.Add(Owner); }
		}
	}
	Found.Sort([](const auto& L, const auto& R) { return L.Key < R.Key; });
	TArray<FString> Groups;
	for (const auto& Entry : Found) Groups.Add(Entry.Value);
	TGuardValue<TSharedRef<FJsonObject>> Saved(C.Output,C.Output);
	bool bDone = true;
	if (!Groups.IsEmpty())
	{
		if (bIsolate) bDone = Evaluate(Groups);
		else
		{
			// One effect that cannot settle must not refuse what somebody else does.
			FString Refusal;
			if (!Try([&] { return Evaluate(Groups); },Refusal))
			{
				if (Refusal == TEXT("effect_dependency_cycle")) return C.Fail(Refusal);
				TGuardValue<bool> Isolated(bIsolate,true);
				bDone = Evaluate(Groups);
			}
		}
	}
	if (!C.Error.IsEmpty()) return false;
	/** Owe the others at the same moment of the world. */
	auto Owe = [&](const TSet<FString>& Names)
	{
		auto Rest = MakeShared<FJsonObject>();
		const auto* Before = Family(TEXT("dirty"));
		for (const FString& Owner : Names) Rest->SetNumberField(Owner,Before ? Int(*Before,Owner,C.Now) : C.Now);
		if (Rest->Values.IsEmpty()) { if (Before) Head().RemoveField(TEXT("dirty")); else return; }
		else Head().SetObjectField(TEXT("dirty"),Rest);
		bQueueMoved = true;
	};
	if (!bDone)
	{
		// This plan is full. Whoever was asked stays as it is when the next one begins with the same owners.
		Owe(Changed);
		Dirty.Reset();
		return true;
	}
	TSet<FString> Late;
	for (const FString& Owner : Seen)
	{
		const auto* Watch = Find(TEXT("watches"),Owner);
		if (!Watch || !Watch->HasField(TEXT("members")) || !IsUnseen(Owner,*Watch)) continue;
		if (IsFull()) Late.Add(Owner); else MarkSeen(Owner);
	}
	Owe(Late);
	Dirty.Reset();
	return true;
}
}
