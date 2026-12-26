// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGValidation.h"
#include "ESGWorld.h"
#include "ESGEffectCalculationPrivate.h"
#include "ESGEffectGrants.h"
#include "ESGEffectCurves.h"
#include "EFLog.h"

namespace ESGEffects
{
using namespace ESG;
static constexpr int64 LastMillisecond = 9007199254740991LL;
using FRow = TSharedRef<FJsonObject>;
using FList = TArray<TSharedPtr<FJsonValue>>;
static bool Has(const FList& Names, const FString& Name)
{
	return Names.ContainsByPredicate([&](const auto& V) { return V->Type == EJson::String && V->AsString() == Name; });
}
static int64 Millis(const FJsonObject& D, const FString& Seconds, const FString& Ms)
{
	if (D.HasField(Ms)) return Int(D, Ms, -1);
	if (!D.HasField(Seconds)) return 0;
	const double N = Num(D, Seconds, -1);
	return N >= .0005 && N <= 2147483647. ? FMath::FloorToInt64(N * 1000 + .5) : -1;
}
static bool Choice(const FJsonObject& D, const FString& Key, std::initializer_list<const TCHAR*> Options)
{
	if (!D.HasField(Key)) return true;
	for (const auto* Value : Options) if (Str(D, Key) == Value) return true;
	return false;
}
static void DrawSlots(FJsonObject& Node, const FString& Path)
{
	if (Node.HasField(TEXT("random"))) Node.SetStringField(TEXT("draw_slot"),Path);
	for (const auto& Pair : Node.Values)
	{
		if (Pair.Value->Type == EJson::Object) DrawSlots(*Pair.Value->AsObject(),Path+TEXT("/")+Pair.Key);
		if (Pair.Value->Type == EJson::Array)
		{
			int32 Index = 0;
			for (const auto& V : Pair.Value->AsArray())
			{
				if (V->Type == EJson::Object) DrawSlots(*V->AsObject(),Path+TEXT("/")+Pair.Key+TEXT("/")+LexToString(Index));
				++Index;
			}
		}
	}
}

static bool CheckRange(const FJsonObject& Expr)
{
	const auto& Range = Arr(Expr,TEXT("random"));
	if (Range.Num()!=2 || Range[0]->Type!=EJson::Number || Range[1]->Type!=EJson::Number ||
		(Expr.HasField(TEXT("whole")) && !Expr.HasTypedField<EJson::Boolean>(TEXT("whole")) && !OptionalIntegers(Expr,{TEXT("whole")},0,1))) return false;
	const double L=Range[0]->AsNumber(), H=Range[1]->AsNumber();
	if (!FMath::IsFinite(L) || !FMath::IsFinite(H) || L>H || L < MIN_int32 || H > MAX_int32) return false;
	return !(Bool(Expr,TEXT("whole")) || Int(Expr,TEXT("whole"))==1) || (L == int32(L) && H == int32(H) && H-L < MAX_int32);
}

static bool CurveValue(const FJsonObject& Expr, double At, double& Out)
{
	const auto& Points = Arr(Expr,TEXT("curve"));
	if (Points.Num()<2) return false;
	const auto Shape = Str(Expr,TEXT("shape"),TEXT("linear"));
	const auto Outside = Str(Expr,TEXT("outside"),TEXT("stay"));
	auto Point = [&](int32 I,int32 K){ return Points[I]->AsArray()[K]->AsNumber(); };
	const int32 Last = Points.Num()-1;
	if (At < Point(0,0) || At > Point(Last,0))
	{
		if (Outside==TEXT("refuse")) return false;
		const int32 Edge = At < Point(0,0) ? 0 : Last;
		Out = Point(Edge,1);
		if (Outside==TEXT("stay") || Shape==TEXT("step")) return true;
		if (Shape==TEXT("smooth"))
		{
			Out += (At-Point(Edge,0))*Point(Edge,Edge ? 3 : 2);
			return true;
		}
	}
	int32 R = 1;
	while (R < Last && At > Point(R,0)) ++R;
	const int32 L = R-1;
	const double Span = Point(R,0)-Point(L,0), T = (At-Point(L,0))/Span;
	const double A = Point(L,1), B = Point(R,1);
	if (Shape==TEXT("step")) Out = T>=1 ? B : A;
	else if (Shape==TEXT("smooth"))
	{
		const double U = 1-T;
		Out = (1+2*T)*U*U*A + T*U*U*Span*Point(L,3) + T*T*(3-2*T)*B - T*T*U*Span*Point(R,2);
	}
	else Out = A+(B-A)*T;
	return true;
}

static FRow Program(const FJsonObject& D)
{
	auto P = Clone(D);
	for (const auto* K : {TEXT("do"),TEXT("owner"),TEXT("source"),TEXT("origin"),TEXT("generation"),TEXT("inputs"),TEXT("grant"),TEXT("level"),TEXT("copies"),TEXT("strength"),TEXT("seed"),TEXT("ordinal"),TEXT("remaining"),TEXT("next_in_ms"),TEXT("use"),TEXT("source_kind"),TEXT("others")}) P->RemoveField(K);
	DrawSlots(*P,TEXT("program"));
	return P;
}
static bool ValidNumber(const FJsonObject& D, const FString& Key, bool Continuous, int32 Depth = 0)
{
	if (Depth > 8) return false;
	if (D.HasTypedField<EJson::Number>(Key)) return FMath::Abs(Num(D, Key, 1.e101)) <= 1.e100;
	const auto* E = Obj(D, Key);
	if (!E || E->HasField(TEXT("call")) || E->HasField(TEXT("out")) || !OptionalIds(*E, {TEXT("given"),TEXT("attribute"),TEXT("of"),TEXT("read")}) ||
		!OptionalFields(*E, EJson::Number, {TEXT("level"),TEXT("copies"),TEXT("stacks"),TEXT("times"),TEXT("before"),TEXT("plus"),TEXT("least"),TEXT("most"),TEXT("hit")}) ||
		!IdList(*E, TEXT("only_from")) || !Choice(*E, TEXT("when"), {TEXT("start"),TEXT("tick"),TEXT("always")}) || !Choice(*E, TEXT("read"), {TEXT("amount"),TEXT("final"),TEXT("base"),TEXT("earned"),TEXT("bonus"),TEXT("share")}) ||
		Num(*E, TEXT("least"), -1.e100) > Num(*E, TEXT("most"), 1.e100) || (Continuous && Str(*E, TEXT("when")) == TEXT("tick"))) return false;
	int32 Sources = 0;
	for (const auto* K : {TEXT("given"),TEXT("attribute"),TEXT("curve"),TEXT("level"),TEXT("copies"),TEXT("stacks"),TEXT("hit"),TEXT("random"),TEXT("number")}) Sources += E->HasField(K);
	if (Sources != 1) return false;
	if (E->HasField(TEXT("random"))) return CheckRange(*E) && (!Continuous || Str(*E,TEXT("when"))==TEXT("start"));
	if (E->HasField(TEXT("number"))) return E->HasTypedField<EJson::Number>(TEXT("number"));
	if (!E->HasField(TEXT("curve"))) return true;
	if (!Choice(*E,TEXT("shape"),{TEXT("linear"),TEXT("step"),TEXT("smooth")}) || !Choice(*E,TEXT("outside"),{TEXT("stay"),TEXT("extend"),TEXT("refuse")})) return false;
	const auto& Points = Arr(*E, TEXT("curve"));
	return ValidCurve(Points,Str(*E,TEXT("shape"))==TEXT("smooth") ? 4 : 2) &&
		ValidNumber(*E, TEXT("at"), Continuous, Depth + 1);
}
static bool Condition(const FJsonObject& Q,int32 Depth=0)
{
	if (Depth>=12 || !OptionalIds(Q,{TEXT("there"),TEXT("attribute"),TEXT("of"),TEXT("label"),TEXT("effect"),TEXT("why")}) ||
		!OptionalFields(Q,EJson::Number,{TEXT("least_level"),TEXT("most_level"),TEXT("at_least"),TEXT("at_most")}) ||
		Num(Q,TEXT("at_least"),-1.e100)>Num(Q,TEXT("at_most"),1.e100) || Num(Q,TEXT("least_level"),-1.e100)>Num(Q,TEXT("most_level"),1.e100) ||
		!OptionalFields(Q,EJson::Object,{TEXT("not"),TEXT("tags"),TEXT("labels"),TEXT("origin_labels"),TEXT("origin_now")}) ||
		!OptionalIntegers(Q,{TEXT("count"),TEXT("stacks")},1,128) || (Q.HasField(TEXT("count")) && Q.HasField(TEXT("stacks"))) ||
		!OptionalFields(Q,EJson::Boolean,{TEXT("own"),TEXT("whole")})) return false;
	bool Recognized = Q.HasField(TEXT("there")) || Q.HasField(TEXT("attribute")) || Q.HasField(TEXT("label")) || Q.HasField(TEXT("effect")) ||
		Q.HasField(TEXT("least_level")) || Q.HasField(TEXT("most_level"));
	if (const auto* Invert = Obj(Q,TEXT("not")))
	{
		if (!Condition(*Invert,Depth+1)) return false;
		Recognized = true;
	}
	for (const auto* Operation : {TEXT("all"),TEXT("any")})
	{
		if (!Q.HasField(Operation)) continue;
		if (Arr(Q,Operation).IsEmpty() || Arr(Q,Operation).Num()>64) return false;
		for (const auto& V : Arr(Q,Operation))
			if (V->Type!=EJson::Object || !Condition(*V->AsObject(),Depth+1)) return false;
		Recognized=true;
	}
	for (const auto* Name : {TEXT("ids"),TEXT("effects"),TEXT("sources"),TEXT("kinds"),TEXT("origins"),TEXT("changes")})
	{
		if (!Q.HasField(Name)) continue;
		if (!IdList(Q,Name) || Arr(Q,Name).IsEmpty()) return false;
		Recognized=true;
	}
	for (const auto* Name : {TEXT("tags"),TEXT("labels"),TEXT("origin_labels"),TEXT("origin_now")})
	{
		const auto* Words = Obj(Q,Name);
		if (!Words) continue;
		if (Words->Values.IsEmpty()) return false;
		for (const auto& Pair : Words->Values)
			if ((Pair.Key!=TEXT("all") && Pair.Key!=TEXT("any") && Pair.Key!=TEXT("none")) ||
				!IdList(*Words,Pair.Key) || Arr(*Words,Pair.Key).IsEmpty()) return false;
		Recognized=true;
	}
	return Recognized;
}

static bool RequiresSeed(const FJsonObject& Node)
{
	if (Node.HasField(TEXT("random"))) return true;
	for (const auto& Pair : Node.Values)
	{
		if (Pair.Value->Type==EJson::Object && RequiresSeed(*Pair.Value->AsObject())) return true;
		if (Pair.Value->Type==EJson::Array)
			for (const auto& V : Pair.Value->AsArray())
				if (V->Type==EJson::Object && RequiresSeed(*V->AsObject())) return true;
	}
	return false;
}

static bool Occurrence(const FJsonObject& Row)
{
	return Choice(Row,TEXT("on"),{TEXT("applied"),TEXT("first"),TEXT("stacked"),TEXT("full"),TEXT("ticked"),TEXT("altered"),TEXT("held"),TEXT("resumed"),TEXT("lost"),TEXT("over"),TEXT("removed"),TEXT("ended")});
}

// Additional role names live under a separate object. A designer-supplied
// name must never be interpreted as an arbitrary field of a private member.
static FString RoleID(const FJsonObject& M, const FString& Role)
{
	if (Role == TEXT("target")) return Str(M,TEXT("owner"));
	if (Role == TEXT("owner") || Role == TEXT("origin") || Role == TEXT("source") || Role == TEXT("striker")) return Str(M,Role);
	const auto* Other = Obj(M,TEXT("others"));
	return Other ? Str(*Other,Role) : FString();
}

static bool OtherRoles(const FJsonObject& A)
{
	if (!A.HasField(TEXT("others"))) return true;
	const auto* Others = Obj(A,TEXT("others"));
	if (!Others || Others->Values.Num()>16) return false;
	for (const auto& Pair : Others->Values)
		if (!Id(Pair.Key) || !Id(Str(*Others,Pair.Key)) || Pair.Key == TEXT("source") || Pair.Key == TEXT("origin") ||
			Pair.Key == TEXT("owner") || Pair.Key == TEXT("target") || Pair.Key == TEXT("striker")) return false;
	return true;
}

// A new reader is not in the live dependency graph yet. Check all of its
// bindings against the same parked set for direct and deferred admissions.
static bool HasParkedRole(const FJsonObject& Step, const TSet<FString>& Parked)
{
	if (Parked.IsEmpty()) return false;
	for (const auto* Role : {TEXT("owner"),TEXT("origin"),TEXT("source"),TEXT("striker")})
		if (Parked.Contains(Str(Step,Role))) return true;
	if (const auto* Others = Obj(Step,TEXT("others")))
		for (const auto& Pair : Others->Values)
			if (Parked.Contains(Str(*Others,Pair.Key))) return true;
	return false;
}

static bool Reachable(const FJsonObject& D, const FJsonObject& Row, const FString& Life, bool Ticks)
{
	if (!Occurrence(Row)) return false;
	const auto Moment = Str(Row,TEXT("on"));
	if (Moment.IsEmpty()) return true;
	if (Life == TEXT("instant")) return Moment == TEXT("applied") || Moment == TEXT("first") || Moment == TEXT("ticked");
	if (Moment == TEXT("ticked") && !Ticks) return false;
	if (Moment == TEXT("altered") && Arr(D,TEXT("alters")).IsEmpty()) return false;
	if (Moment == TEXT("over") && Life != TEXT("timed")) return false;
	if (Moment == TEXT("lost") || Moment == TEXT("stacked") || Moment == TEXT("full"))
	{
		const auto* Stack = Obj(D,TEXT("stacking"));
		if (!Stack || Str(*Stack,TEXT("by")) == TEXT("none") || Bool(Row,TEXT("first"))) return false;
		if (Moment != TEXT("full") && Int(*Stack,TEXT("max"),1) < 2) return false;
	}
	return true;
}

static bool DisplayNumber(const FJsonObject& Show, const FJsonObject& Values, const FString& Key, bool Loop)
{
	const auto* Expr = Obj(Values,Key);
	if (!Expr || (!Expr->HasField(TEXT("change")) && !Expr->HasField(TEXT("group")))) return ValidNumber(Values,Key,Loop);
	const bool Delta = Expr->HasField(TEXT("change"));
	if (Delta == Expr->HasField(TEXT("group")) || !OptionalFields(*Expr,EJson::Number,{TEXT("before"),TEXT("times"),TEXT("plus")})) return false;
	for (const auto& Pair : Expr->Values)
		if (Pair.Key!=TEXT("change") && Pair.Key!=TEXT("group") && Pair.Key!=TEXT("before") && Pair.Key!=TEXT("times") && Pair.Key!=TEXT("plus")) return false;
	return Delta ? Str(Show,TEXT("on"))==TEXT("ticked") && Id(Str(*Expr,TEXT("change"))) : Int(*Expr,TEXT("group"))==1;
}

static bool Calculations(const FJsonObject& D, bool Periodic)
{
	if (!OptionalFields(D,EJson::Array,{TEXT("calculates")}) || Arr(D,TEXT("calculates")).Num()>8) return false;
	TSet<FString> Names;
	for (const auto& V : Arr(D,TEXT("calculates")))
	{
		if (V->Type!=EJson::Object) return false;
		const auto& Entry=*V->AsObject();
		const auto Name=Str(Entry,TEXT("name"));
		const auto* Outputs=Obj(Entry,TEXT("outputs"));
		for (const auto& Pair : Entry.Values)
			if (Pair.Key!=TEXT("name") && Pair.Key!=TEXT("outputs") && Pair.Key!=TEXT("version") && Pair.Key!=TEXT("when") &&
				Pair.Key!=TEXT("world") && Pair.Key!=TEXT("call") && Pair.Key!=TEXT("revision") && Pair.Key!=TEXT("of") &&
				Pair.Key!=TEXT("with") && Pair.Key!=TEXT("settings")) return false;
		if (!Id(Name) || Names.Contains(Name) || !Outputs || Outputs->Values.IsEmpty() || Outputs->Values.Num()>16 ||
			Int(Entry,TEXT("version"))<1 || Int(Entry,TEXT("version"))>MAX_int32 || Entry.HasField(TEXT("world"))==Entry.HasField(TEXT("call")) ||
			!Choice(Entry,TEXT("when"),{TEXT("start"),TEXT("tick")}) || (Str(Entry,TEXT("when"))==TEXT("tick") && !Periodic) ||
			!OptionalIds(Entry,{TEXT("world"),TEXT("call"),TEXT("revision"),TEXT("of")}) || !OptionalFields(Entry,EJson::Object,{TEXT("with"),TEXT("settings")})) return false;
		Names.Add(Name);
		for (const auto& Output : Outputs->Values)
			if (!Id(Output.Key) || !Choice(*Outputs,Output.Key,{TEXT("number"),TEXT("whole")})) return false;
		if (Entry.HasField(TEXT("call")) && (Entry.HasField(TEXT("revision")) || Entry.HasField(TEXT("of")))) return false;
		if (Entry.HasField(TEXT("world")) && (!Id(Str(Entry,TEXT("revision"))) || Str(Entry,TEXT("revision"))==Str(Entry,TEXT("world")) ||
			Str(Entry,TEXT("of"))==TEXT("striker") ||
			Outputs->Values.Num()!=1 || !Outputs->HasField(TEXT("value")) || Entry.HasField(TEXT("with")) || Entry.HasField(TEXT("settings")))) return false;
		if (const auto* Inputs=Obj(Entry,TEXT("with")))
		{
			if (Inputs->Values.Num()>16) return false;
			for (const auto& Input : Inputs->Values)
			{
				if (!Id(Input.Key) || !ValidNumber(*Inputs,Input.Key,false)) return false;
				const auto* Read=Obj(*Inputs,Input.Key);
				if (Read && (Str(*Read,TEXT("of"))==TEXT("striker") || Read->HasField(TEXT("curve")) || Read->HasField(TEXT("hit")) || Read->HasField(TEXT("random")) ||
					Read->HasField(TEXT("stacks")) || Read->HasField(TEXT("when")))) return false;
			}
		}
		if (const auto* Settings=Obj(Entry,TEXT("settings")))
		{
			if (Settings->Values.Num()>16) return false;
			for (const auto& Setting : Settings->Values)
				if (!Id(Setting.Key) || Setting.Value->Type!=EJson::Number || FMath::Abs(Num(*Settings,Setting.Key,1.e101))>1.e100)
					return false;
		}
		// A tick declaration must have an execution that can actually park.
		bool Used=false;
		for (const auto* Field : {TEXT("on_tick"),TEXT("while_active")})
			for (const auto& Row : Arr(D,Field))
				if (const auto* Amount=Row->Type==EJson::Object ? Obj(*Row->AsObject(),TEXT("amount")) : nullptr)
					Used |= Str(*Amount,TEXT("call"))==Name;
		if (!Used) return false;
	}
	return true;
}

static bool ValidAmount(const FJsonObject& D, const FJsonObject& Entry, bool Active)
{
	const auto* Expr=Obj(Entry,TEXT("amount"));
	if (!Expr || !Expr->HasField(TEXT("call"))) return ValidNumber(Entry,TEXT("amount"),Active);
	if (!Id(Str(*Expr,TEXT("call"))) || !Id(Str(*Expr,TEXT("out"))) ||
		!OptionalFields(*Expr,EJson::Number,{TEXT("before"),TEXT("times"),TEXT("plus"),TEXT("least"),TEXT("most")}) ||
		Num(*Expr,TEXT("least"),-1.e100)>Num(*Expr,TEXT("most"),1.e100)) return false;
	for (const auto& Pair : Expr->Values)
		if (Pair.Key!=TEXT("call") && Pair.Key!=TEXT("out") && Pair.Key!=TEXT("before") && Pair.Key!=TEXT("times") &&
			Pair.Key!=TEXT("plus") && Pair.Key!=TEXT("least") && Pair.Key!=TEXT("most")) return false;
	for (const auto& V : Arr(D,TEXT("calculates")))
	{
		const auto& Call=*V->AsObject();
		if (Str(Call,TEXT("name"))!=Str(*Expr,TEXT("call"))) continue;
		if (Str(Call,TEXT("when"))==TEXT("tick") && (Active || (Bool(D,TEXT("at_once")) && Str(Entry,TEXT("only"))!=TEXT("ticks")))) return false;
		return Obj(Call,TEXT("outputs"))->HasField(Str(*Expr,TEXT("out")));
	}
	return false;
}

static bool Validate(FESGContext& C, const FJsonObject& D)
{
	const int64 Duration = Millis(D, TEXT("seconds"), TEXT("duration_ms")), Period = Millis(D, TEXT("period"), TEXT("period_ms"));
	const auto Lifetime = Str(D, TEXT("lifetime"), Duration ? TEXT("timed") : TEXT("instant"));
	if (!Calculations(D,Period>0)) return C.Fail(TEXT("invalid_calculation"));
	if (!OptionalIds(D, {TEXT("lifetime"), TEXT("final_tick")}) || !OptionalFields(D, EJson::Object, {TEXT("stacking"), TEXT("inputs"), TEXT("needs"), TEXT("reacts")}) || !IdList(D, TEXT("tags"))
		|| !OptionalFields(D, EJson::Boolean, {TEXT("at_once"), TEXT("protected"), TEXT("ends_on_death")})
		|| !OptionalFields(D, EJson::Number, {TEXT("level"), TEXT("copies"), TEXT("strength")}) || !IdList(D, TEXT("labels"))
		|| (D.HasField(TEXT("seconds")) && D.HasField(TEXT("duration_ms"))) || (D.HasField(TEXT("period")) && D.HasField(TEXT("period_ms")))
		|| (D.HasField(TEXT("final_tick")) && Str(D, TEXT("final_tick")) != TEXT("expiry_first") && Str(D, TEXT("final_tick")) != TEXT("tick_first"))
		|| Duration < 0 || Period < 0 || Duration > 2147483647000LL || Period > 2147483647000LL
		|| (D.HasField(TEXT("duration_ms")) && !Duration) || (D.HasField(TEXT("period_ms")) && !Period)
		|| (Lifetime == TEXT("timed")) != (Duration > 0) || (Lifetime != TEXT("timed") && Lifetime != TEXT("instant") && Lifetime != TEXT("endless"))
		|| (Lifetime == TEXT("instant") && (Period || Bool(D,TEXT("ends_on_death")) || D.HasField(TEXT("alters")) || D.HasField(TEXT("while_active")) || D.HasField(TEXT("labels")) || D.HasField(TEXT("stacking"))))
		|| (Lifetime != TEXT("instant") && D.HasField(TEXT("on_tick")) && !Period && !Bool(D, TEXT("at_once")))) return C.Fail(TEXT("invalid_effect"));
	for (const auto& Field : {TEXT("while_active"), TEXT("on_tick"), TEXT("alters")})
	{
		if (D.HasField(Field) && !D.HasTypedField<EJson::Array>(Field)) return C.Fail(TEXT("invalid_entries"));
		int32 Index=0;
		for (const auto& E : Arr(D, Field))
		{
			C.Output->SetStringField(TEXT("field"),FString(Field)+TEXT("/")+LexToString(Index++));
			if (E->Type != EJson::Object) return C.Fail(TEXT("invalid_entry"));
			const auto& P = *E->AsObject();
			if (!Id(Str(P, TEXT("attribute"))) || !OptionalIds(P, {TEXT("op"),TEXT("key")}) || !OptionalFields(P, EJson::Number, {TEXT("not_below")}) ||
				!OptionalFields(P, EJson::Boolean, {TEXT("per_stack"),TEXT("per_copy"),TEXT("refuse")}) || !OptionalFields(P, EJson::Object, {TEXT("from"),TEXT("if")}) || !OptionalIntegers(P,{TEXT("layer")}) || !Choice(P,TEXT("only"),{TEXT("at_once"),TEXT("ticks")})) return C.Fail(TEXT("invalid_entry"));
			for (const auto* K : {TEXT("from"),TEXT("if")})
				if (const auto* Filter = Obj(P,K); Filter && !Condition(*Filter)) return C.Fail(TEXT("invalid_filter"));
			if (FString(Field) == TEXT("alters"))
			{
				if (!Choice(P, TEXT("on"), {TEXT("loss"),TEXT("gain"),TEXT("any")})) return C.Fail(TEXT("invalid_guard"));
				for (const auto* K : {TEXT("times"),TEXT("plus"),TEXT("least"),TEXT("most")})
					if (P.HasField(K) && !ValidNumber(P, K, false)) return C.Fail(TEXT("invalid_guard"));
			}
			else
			{
				const bool Active = FString(Field) == TEXT("while_active");
				if (P.HasField(TEXT("only")) && (Active || (Str(P,TEXT("only"))==TEXT("ticks") && !Period) ||
					(Str(P,TEXT("only"))==TEXT("at_once") && Lifetime!=TEXT("instant") && !Bool(D,TEXT("at_once"))))) return C.Fail(TEXT("invalid_moment"));
				if (!ValidAmount(D,P,Active) ||
					(Active ? !Choice(P, TEXT("op"), {TEXT("add"),TEXT("multiply"),TEXT("divide"),TEXT("set"),TEXT("percent"),TEXT("percent_less"),TEXT("add_last")}) :
						!Choice(P, TEXT("op"), {TEXT("add"),TEXT("multiply"),TEXT("divide"),TEXT("set")}))) return C.Fail(TEXT("invalid_entry"));
				if ((Bool(P, TEXT("per_stack")) || Bool(P, TEXT("per_copy"))) && Str(P, TEXT("op")) == TEXT("set")) return C.Fail(TEXT("invalid_scaling"));
				const auto* Stack = Obj(D, TEXT("stacking"));
				if (Bool(P, TEXT("per_stack")) && (!Stack || Str(*Stack, TEXT("numbers")) == TEXT("each"))) return C.Fail(TEXT("invalid_scaling"));
			}
		}
	}
	C.Output->RemoveField(TEXT("field"));
	if (!OptionalFields(D,EJson::Array,{TEXT("shows")}) || Arr(D,TEXT("shows")).Num() > 32) return C.Fail(TEXT("invalid_cue"));
	TSet<FString> Cues;
	for (const auto& Value : Arr(D,TEXT("shows")))
	{
		if (Value->Type != EJson::Object) return C.Fail(TEXT("invalid_cue"));
		const auto& Cue = *Value->AsObject();
		const auto ID = Str(Cue,TEXT("cue"));
		const bool Loop = Bool(Cue,TEXT("lasts")) || Int(Cue,TEXT("lasts"))==1;
		if (!Id(ID) || Cues.Contains(ID) || !OptionalFields(Cue,EJson::Boolean,{TEXT("first"),TEXT("absolute"),TEXT("reliable")}) ||
			!OptionalFields(Cue,EJson::Object,{TEXT("if"),TEXT("with")}) || !Choice(Cue,TEXT("only"),{TEXT("worked"),TEXT("changed"),TEXT("always")}) ||
			!Choice(Cue,TEXT("outside"),{TEXT("stay"),TEXT("go_on"),TEXT("skip")}) ||
			!OptionalIds(Cue,{TEXT("socket"),TEXT("at")}) || !Choice(Cue,TEXT("for"),{TEXT("target"),TEXT("owner"),TEXT("source"),TEXT("origin")}) ||
			!Choice(Cue,TEXT("fallback"),{TEXT("skip"),TEXT("world")}) || !Choice(Cue,TEXT("at"),{TEXT("target"),TEXT("owner"),TEXT("source"),TEXT("origin")}) ||
			Loop==Cue.HasField(TEXT("on")) || (Loop && Lifetime==TEXT("instant")) || !Reachable(D,Cue,Lifetime,Period>0 || Bool(D,TEXT("at_once"))) ||
			(Cue.HasField(TEXT("only")) && Str(Cue,TEXT("only"))!=TEXT("always") && Str(Cue,TEXT("on"))!=TEXT("ticked"))) return C.Fail(TEXT("invalid_cue"));
		if (const auto* Gate = Obj(Cue,TEXT("if")); Gate && !Condition(*Gate)) return C.Fail(TEXT("invalid_cue"));
		if (Cue.HasField(TEXT("amount")) && !DisplayNumber(Cue,Cue,TEXT("amount"),Loop)) return C.Fail(TEXT("invalid_cue"));
		if (const auto* Extras = Obj(Cue,TEXT("with")))
		{
			if (Extras->Values.Num()>32) return C.Fail(TEXT("invalid_cue"));
			for (const auto& Pair : Extras->Values)
				if (!Id(Pair.Key) || !DisplayNumber(Cue,*Extras,Pair.Key,Loop)) return C.Fail(TEXT("invalid_cue"));
		}
		if (Cue.HasField(TEXT("range")))
		{
			const auto& Range = Arr(Cue,TEXT("range"));
			if (Range.Num()!=2 || Range[0]->Type!=EJson::Number || Range[1]->Type!=EJson::Number ||
				!FMath::IsFinite(Range[0]->AsNumber()) || !FMath::IsFinite(Range[1]->AsNumber()) ||
				Range[1]->AsNumber() <= Range[0]->AsNumber()) return C.Fail(TEXT("invalid_cue"));
		}
		Cues.Add(ID);
	}
	if (!OptionalFields(D,EJson::Array,{TEXT("starts")}) || Arr(D,TEXT("starts")).Num() > 32) return C.Fail(TEXT("invalid_child"));
	for (const auto& V : Arr(D,TEXT("starts")))
	{
		if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_child"));
		const auto& Child = *V->AsObject();
		if (!Id(Str(Child,TEXT("effect"))) || !Child.HasField(TEXT("on")) ||
			!Reachable(D,Child,Lifetime,Period>0 || Bool(D,TEXT("at_once"))) ||
			!OtherRoles(Child) || !OptionalIds(Child,{TEXT("whom"),TEXT("from"),TEXT("about")}) ||
			(Str(Child,TEXT("on"))!=TEXT("altered") && (Str(Child,TEXT("whom"))==TEXT("striker") || Str(Child,TEXT("from"))==TEXT("striker"))) ||
			!OptionalFields(Child,EJson::Object,{TEXT("inputs"),TEXT("when"),TEXT("if")}) || (Child.HasField(TEXT("level")) && !ValidNumber(Child,TEXT("level"),false)) ||
			!OptionalFields(Child,EJson::Boolean,{TEXT("required"),TEXT("first"),TEXT("retry")}) || (Bool(Child,TEXT("required")) && Bool(Child,TEXT("retry"))) || (Bool(Child,TEXT("required")) &&
				!Choice(Child,TEXT("on"),{TEXT("applied"),TEXT("first"),TEXT("stacked"),TEXT("full")}))) return C.Fail(TEXT("invalid_child"));
		for (const auto* K : {TEXT("when"),TEXT("if")})
			if (const auto* Gate=Obj(Child,K); Gate && !Condition(*Gate)) return C.Fail(TEXT("invalid_child"));
		if (const auto* Inputs = Obj(Child,TEXT("inputs")))
			for (const auto& Pair : Inputs->Values)
				if (!Id(Pair.Key) || !ValidNumber(*Inputs,Pair.Key,false)) return C.Fail(TEXT("invalid_child"));
	}
	if (const auto* Needs = Obj(D,TEXT("needs")))
	{
		for (const auto& V : Arr(*Needs,TEXT("pauses")))
			if (V->Type!=EJson::String || (V->AsString()!=TEXT("values") && V->AsString()!=TEXT("labels") && V->AsString()!=TEXT("ticks") &&
				V->AsString()!=TEXT("guards") && V->AsString()!=TEXT("time"))) return C.Fail(TEXT("invalid_needs"));
		for (const auto* Field : {TEXT("to_start"),TEXT("to_work"),TEXT("to_last")})
			if (const auto* Gate=Obj(*Needs,Field); Gate && !Condition(*Gate)) return C.Fail(TEXT("invalid_needs"));
		if (!OptionalFields(*Needs,EJson::Object,{TEXT("to_start"),TEXT("to_work"),TEXT("to_last")}) || !IdList(*Needs,TEXT("pauses")) ||
			!Choice(*Needs,TEXT("back"),{TEXT("restart"),TEXT("tick"),TEXT("keep")}) || !OptionalFields(*Needs,EJson::Number,{TEXT("chance")}) ||
			Num(*Needs,TEXT("chance"),1)<0 || Num(*Needs,TEXT("chance"),1)>1) return C.Fail(TEXT("invalid_needs"));
	}
	if (const auto* Reactions = Obj(D,TEXT("reacts")))
	{
		for (const auto* Field : {TEXT("immune_to"),TEXT("removes")})
			for (const auto& V : Arr(*Reactions,Field))
				if (V->Type!=EJson::Object || !Condition(*V->AsObject())) return C.Fail(TEXT("invalid_filter"));
		if (!OptionalFields(*Reactions,EJson::Array,{TEXT("immune_to"),TEXT("removes")}) || !IdList(*Reactions,TEXT("blocks")) || !IdList(*Reactions,TEXT("allows")) || !IdList(*Reactions,TEXT("cancels"))) return C.Fail(TEXT("invalid_reaction"));
	}
	if (const auto* Policy = Obj(D, TEXT("stacking")))
	{
		const FString By = Str(*Policy, TEXT("by"), TEXT("target")), Numbers = Str(*Policy, TEXT("numbers"), TEXT("newest"));
		const bool Independent = Str(*Policy, TEXT("time")) == TEXT("each");
		const auto Full = Str(*Policy, TEXT("full"), Independent ? TEXT("replace") : TEXT("refresh"));
		const auto AtEnd = Str(*Policy, TEXT("at_end"), TEXT("all"));
		const auto Again = Str(*Policy, TEXT("again"), TEXT("restart"));
		if (!Choice(*Policy, TEXT("time"), {TEXT("each"),TEXT("together")}) || !Choice(*Policy, TEXT("again"), {TEXT("restart"),TEXT("keep"),TEXT("extend")}) ||
			!Choice(*Policy, TEXT("rhythm"), {TEXT("restart"),TEXT("keep"),TEXT("own")}) || !Choice(*Policy, TEXT("leaves_first"), {TEXT("oldest"),TEXT("newest")}) ||
			!Choice(*Policy, TEXT("full"), {TEXT("refresh"),TEXT("replace"),TEXT("refuse"),TEXT("clear")}) || !Choice(*Policy, TEXT("at_end"), {TEXT("all"),TEXT("one"),TEXT("renew")}) ||
			!OptionalFields(*Policy, EJson::Boolean, {TEXT("only_equal")}) || (AtEnd != TEXT("all") && Lifetime != TEXT("timed")) ||
			(Independent && (AtEnd != TEXT("all") || Again != TEXT("restart") || Full == TEXT("refresh"))) ||
			(Numbers != TEXT("each") && (Independent || Str(*Policy, TEXT("rhythm")) == TEXT("own") || Full == TEXT("replace"))) ||
			(Again == TEXT("extend") && (!Duration || Millis(*Policy, TEXT("extend_to"), TEXT("extend_to_ms")) < Duration))) return C.Fail(TEXT("invalid_stacking"));
		if (!OptionalIds(*Policy, {TEXT("by"), TEXT("numbers"), TEXT("time"), TEXT("again"), TEXT("rhythm"), TEXT("full")}) || !OptionalIntegers(*Policy, {TEXT("max")}, 1, 128)
			|| (By != TEXT("target") && By != TEXT("origin") && By != TEXT("source") && By != TEXT("none"))
			|| (Numbers != TEXT("each") && Numbers != TEXT("newest") && Numbers != TEXT("strongest") && Numbers != TEXT("equal"))
			|| Int(*Policy, TEXT("max"), 1) < 1 || Int(*Policy, TEXT("max"), 1) > 128) return C.Fail(TEXT("invalid_stacking"));
	}
	return true;
}
static bool Define(FESGContext& C, const FJsonObject& A)
{
	const auto Name = Str(A, TEXT("effect"));
	if (!Id(Name) || !Validate(C, A)) return C.Fail(TEXT("invalid_effect"));
	if (!SupportsItemGrant(A) && UsedByItems(*C.Root,Name))
	{
		C.Output->SetStringField(TEXT("field"),Str(A,TEXT("lifetime"))==TEXT("endless") ? TEXT("stacking") : TEXT("lifetime"));
		return C.Fail(TEXT("incompatible_grant"));
	}
	auto& Catalog = Ensure(C.State(TEXT("effects")), TEXT("catalog"));
	Catalog.SetObjectField(Name, Clone(A));
	TSet<FString> Path;
	int32 Count = 0;
	TFunction<bool(const FString&)> Check = [&](const FString& Key)
	{
		if (Path.Contains(Key)) return C.Fail(TEXT("child_cycle"));
		if (Path.Num() > 8 || ++Count > 65) return C.Fail(TEXT("child_limit"));
		const auto* D = Obj(Catalog, Key);
		if (!D) return C.Fail(TEXT("missing_child"));
		Path.Add(Key);
		for (const auto& V : Arr(*D,TEXT("starts")))
		{
			const auto& Rule = *V->AsObject();
			if (Bool(Rule,TEXT("required")) && !Check(Str(Rule,TEXT("effect")))) return false;
		}
		Path.Remove(Key);
		return true;
	};
	if (!Check(Name))
	{
		C.Output->SetStringField(TEXT("field"),TEXT("starts"));
		return false;
	}
	return true;
}
static bool Eligible(const FJsonObject& Member)
{
	return !Member.HasField(TEXT("paused_at")) && !Member.HasField(TEXT("inhibited"));
}

// An explicit mask only applies to a known-false condition. Missing inputs
// fail closed. An unrelated freeze must still suspend the entire member.
static bool FamilyActive(const FJsonObject& Member, const FString& Family)
{
	if (Eligible(Member)) return true;
	if (!Bool(Member,TEXT("partial_hold"))) return false;
	if (Member.HasField(TEXT("paused_at")))
	{
		const auto* Holds = Obj(Member,TEXT("freezes"));
		if (!Holds || Holds->Values.Num()!=1 || !Holds->HasField(TEXT("@condition"))) return false;
	}
	const auto* Needs = Obj(*Obj(Member,TEXT("program")),TEXT("needs"));
	if (!Needs || !Needs->HasField(TEXT("pauses"))) return false;
	const auto& Mask = Arr(*Needs,TEXT("pauses"));
	return !Has(Mask,Family) && !(Family==TEXT("ticks") && Has(Mask,TEXT("time")));
}

static bool TickEnabled(const FJsonObject& M)
{
	return FamilyActive(M,TEXT("ticks")) && !M.HasField(TEXT("suppressed")) && Bool(M,TEXT("tick_selected"),Bool(M,TEXT("selected")));
}

static int64 BoundGeneration(const FJsonObject& M, const FString& Role)
{
	if (Role == TEXT("owner") || Role == TEXT("target")) return Int(M,TEXT("generation"));
	const auto* Bindings = Obj(M,TEXT("bindings"));
	return Bindings ? Int(*Bindings,Role) : 0;
}

// Magnitude and the decision to show a cue can each reveal a field. Collect
// dependencies from the pinned expression even when Number used a snapshot.
// Never carry these identities or the expression into a viewer's projection.
struct FCueAccess
{
	const FJsonObject& Member;
	FJsonObject& Required;

	bool Field(const FString& Role,const FString& Name)
	{
		const auto Owner = RoleID(Member,Role);
		const int64 Generation = BoundGeneration(Member,Role);
		if (!Id(Owner) || !Id(Name) || Generation<=0) return false;
		auto& Grant = Ensure(Ensure(Required,TEXT("owners")),Owner);
		if (Int(Grant,TEXT("generation"),Generation)!=Generation) return false;
		Grant.SetNumberField(TEXT("generation"),Generation);
		Ensure(Grant,TEXT("fields")).SetBoolField(Name,true);
		return true;
	}

	bool Expression(const FJsonObject& Node,int32 Depth=0)
	{
		if (Depth>12) return false;
		if (Node.HasField(TEXT("change")))
		{
			const auto Name = Str(Node,TEXT("change"));
			if (!Field(TEXT("owner"),Name)) return false;
			Ensure(Ensure(Ensure(Required,TEXT("owners")),Str(Member,TEXT("owner"))),TEXT("deltas")).SetBoolField(Name,true);
		}
		if (Node.HasField(TEXT("attribute")) && !Field(Str(Node,TEXT("of"),TEXT("owner")),Str(Node,TEXT("attribute")))) return false;
		if (Node.HasField(TEXT("given")))
		{
			Required.SetStringField(TEXT("effect"),Str(Member,TEXT("effect")));
			Ensure(Required,TEXT("inputs")).SetBoolField(Str(Node,TEXT("given")),true);
		}
		for (const auto& Entry : Arr(Node,TEXT("changes")))
			if (!Field(TEXT("owner"),Entry->AsString())) return false;
		for (const auto* Key : {TEXT("at"),TEXT("not")})
			if (const auto* Child = Obj(Node,Key); Child && !Expression(*Child,Depth+1)) return false;
		for (const auto* Key : {TEXT("all"),TEXT("any")})
			for (const auto& Entry : Arr(Node,Key))
				if (!Entry || Entry->Type!=EJson::Object || !Expression(*Entry->AsObject(),Depth+1)) return false;
		return true;
	}

	bool Gather(const FJsonObject& Show)
	{
		for (const auto* Key : {TEXT("amount"),TEXT("if")})
			if (const auto* Node = Obj(Show,Key); Node && !Expression(*Node)) return false;
		if (const auto* Extra = Obj(Show,TEXT("with")))
			for (const auto& Pair : Extra->Values)
				if (Pair.Value->Type == EJson::Object && !Expression(*Pair.Value->AsObject())) return false;
		if (Str(Show,TEXT("only"),TEXT("always"))!=TEXT("always"))
		{
			// TEXT("worked") and TEXT("changed") combine all the tick's target fields.
			for (const auto& Entry : Arr(*Obj(Member,TEXT("program")),TEXT("on_tick")))
				if (!Field(TEXT("owner"),Str(*Entry->AsObject(),TEXT("attribute")))) return false;
		}
		return true;
	}
};

struct FEffects
{
	FESGContext& C;
	FJsonObject& State;
	FJsonObject& Live;
	explicit FEffects(FESGContext& Context) : C(Context), State(C.State(TEXT("effects"))), Live(Ensure(State, TEXT("live"))) {}

	TArray<FString> Ordered(const FString& Owner = {}, const FString& Group = {}) const
	{
		// Sort precomputed sequence numbers, never re-read JSON during comparisons.
		struct FKey { const FString* Name; int64 Order; };
		TArray<FKey> Entries;
		for (const auto& Pair : Live.Values)
		{
			const auto& M = *Pair.Value->AsObject();
			if ((!Owner.IsEmpty() && Str(M,TEXT("owner")) != Owner) || (!Group.IsEmpty() && Str(M,TEXT("group")) != Group)) continue;
			Entries.Add(FKey{&Pair.Key,Int(M,TEXT("sequence"))});
		}
		Entries.Sort([](const FKey& A, const FKey& B)
		{
			return A.Order == B.Order ? *A.Name < *B.Name : A.Order < B.Order;
		});
		TArray<FString> Keys;
		Keys.Reserve(Entries.Num());
		for (const auto& Entry : Entries) Keys.Add(*Entry.Name);
		return Keys;
	}

	// Only admission predicates, live reads and parked inputs can change
	// outside this member's own clock and explicit controls.
	static bool Follows(const FJsonObject& D)
	{
		if (D.HasField(TEXT("needs"))) return true;
		for (const auto& Part : Arr(D,TEXT("while_active")))
		{
			const auto& Entry = *Part->AsObject();
			if (Entry.HasField(TEXT("if"))) return true;
			for (auto* Expr = Obj(Entry,TEXT("amount")); Expr && Str(*Expr,TEXT("when"))!=TEXT("start"); Expr = Obj(*Expr,TEXT("at")))
				if (Expr->HasField(TEXT("attribute"))) return true;
		}
		return false;
	}

	// Index the first runnable deadline on the module header when no external
	// input can change it. A dirty dynamic world uses the full dependency path.
	bool StaticHead(int64& Head) const
	{
		Head = MAX_int64;
		for (const auto& Pair : Live.Values)
		{
			const auto& M = *Pair.Value->AsObject();
			if (M.HasField(TEXT("blocked")) || Bool(M,TEXT("follows"),true))
				return false;
			if (M.HasField(TEXT("paused_at"))) continue;
			Head = FMath::Min(Head,FMath::Min(Int(M,TEXT("next"),MAX_int64),Int(M,TEXT("end"),MAX_int64)));
		}
		if (const auto* Controls = Obj(State,TEXT("controls")))
			for (const auto& Pair : Controls->Values)
			{
				const auto& Control = *Pair.Value->AsObject();
				if (Obj(Live,Str(Control,TEXT("handle")))) Head = FMath::Min(Head,Int(Control,TEXT("due")));
			}
		if (Head==MAX_int64) Head=-1;
		return true;
	}
	bool IndexClock()
	{
		int64 Head;
		if (!StaticHead(Head))
		{
			State.RemoveField(TEXT("wake_at"));
			return false;
		}
		State.SetNumberField(TEXT("wake_at"),Head);
		State.RemoveField(TEXT("watches"));
		return true;
	}
	bool Away(const FString& Owner) const
	{
		const auto* Absent = Obj(State,TEXT("away"));
		return Absent && Absent->HasField(Owner);
	}
	bool Label(const FString& Owner, const FString& Key) const
	{
		for (const auto& Pair : Live.Values)
		{
			const auto& M = *Pair.Value->AsObject();
			if (FamilyActive(M,TEXT("labels")) && Str(M, TEXT("owner")) == Owner && Has(Arr(*Obj(M, TEXT("program")), TEXT("labels")), Key)) return true;
		}
		return false;
	}

	// Conditions and filters use three values. An unknown operand stays unknown
	// under negation and cannot authorize admission, immunity bypass or removal.
	int32 Match(const FJsonObject& Rule, const FJsonObject& M, int32 Depth = 0) const
	{
		if (Depth >= 12) return -1;
		int32 Combined = 1;
		bool Known = false;
		auto Test = [&](int32 V)
		{
			Known = true;
			if (V==0 || (V<0 && Combined==1)) Combined=V;
		};
		if (const auto* Not=Obj(Rule,TEXT("not")))
		{
			const int32 Value = Match(*Not,M,Depth+1);
			Test(Value<0 ? -1 : 1-Value);
		}
		for (const auto* Op : {TEXT("all"),TEXT("any")})
		{
			if (!Rule.HasField(Op)) continue;
			const bool All = FString(Op) == TEXT("all");
			if (Arr(Rule,Op).IsEmpty()) return -1;
			int32 Decision = int32(All);
			for (const auto& V : Arr(Rule,Op))
			{
				const int32 Result = V->Type == EJson::Object ? Match(*V->AsObject(),M,Depth+1) : -1;
				if (Result == int32(!All)) { Decision=Result; break; }
				if (Result<0) Decision=-1;
			}
			Test(Decision);
		}
		const auto* Spec = Obj(M,TEXT("program"));
		const auto& D = Spec ? *Spec : M;
		const auto Who = Str(Rule,TEXT("of"),TEXT("owner"));
		const auto Owner = RoleID(M,Who);
		const auto* Owners = Obj(C.State(TEXT("attributes")),TEXT("owners"));
		const auto* Bindings = Obj(M,TEXT("bindings"));
		auto Bound = [&](const FString& Role)
		{
			const auto Key = RoleID(M,Role);
			const auto* O = Owners ? Obj(*Owners,Key) : nullptr;
			return O && !O->HasField(TEXT("quarantine")) && !Away(Key) &&
				(!Bindings || !Bindings->HasField(Role) || Int(*Bindings,Role)==Int(*O,TEXT("generation")));
		};
		if (Rule.HasField(TEXT("there"))) Test(Bound(Str(Rule,TEXT("there"))));
		if (Rule.HasField(TEXT("label")))
		{
			if (!Id(Str(Rule,TEXT("label"))) || Owner.IsEmpty() || (Who!=TEXT("owner") && !Bound(Who))) return -1;
			Test(Label(Owner,Str(Rule,TEXT("label"))));
		}
		if (Rule.HasField(TEXT("effect")))
		{
			if (!Id(Str(Rule,TEXT("effect"))) || Owner.IsEmpty() || (Who!=TEXT("owner") && !Bound(Who))) return -1;
			bool Found = false;
			for (const auto& Pair : Live.Values)
			{
				const auto& Other = *Pair.Value->AsObject();
				if (Eligible(Other) && Str(Other,TEXT("owner"))==Owner && Str(Other,TEXT("effect"))==Str(Rule,TEXT("effect"))) { Found=true; break; }
			}
			Test(Found);
		}
		if (Rule.HasField(TEXT("attribute")))
		{
			if (!Bound(Who) || !OptionalFields(Rule,EJson::Number,{TEXT("at_least"),TEXT("at_most")})) return -1;
			const auto* Fields = Obj(*Obj(*Owners,Owner),TEXT("attributes"));
			const auto* Field = Fields ? Obj(*Fields,Str(Rule,TEXT("attribute"))) : nullptr;
			if (!Field || !Bool(*Field,TEXT("available"),true)) Test(-1);
			else Test(Num(*Field,TEXT("amount"))>=Num(Rule,TEXT("at_least"),-1.e100) && Num(*Field,TEXT("amount"))<=Num(Rule,TEXT("at_most"),1.e100));
		}
		if (Rule.HasField(TEXT("least_level")) || Rule.HasField(TEXT("most_level")))
		{
			if (!OptionalFields(Rule,EJson::Number,{TEXT("least_level"),TEXT("most_level")})) return -1;
			Test(Num(M,TEXT("level"),1)>=Num(Rule,TEXT("least_level"),-1.e100) && Num(M,TEXT("level"),1)<=Num(Rule,TEXT("most_level"),1.e100));
		}
		for (const auto* K : {TEXT("effects"),TEXT("ids"),TEXT("sources"),TEXT("origins"),TEXT("kinds")})
		{
			if (!Rule.HasField(K)) continue;
			if (!IdList(Rule,K) || Arr(Rule,K).IsEmpty()) return -1;
			const FString Field = K;
			const auto* Property = Field==TEXT("effects") ? TEXT("effect") : Field==TEXT("ids") ? TEXT("handle") : Field==TEXT("sources") ? TEXT("source") : Field==TEXT("kinds") ? TEXT("source_kind") : TEXT("origin");
			Test(Has(Arr(Rule,K),Str(M,Property)));
		}
		if (Rule.HasField(TEXT("changes")))
		{
			if (!IdList(Rule,TEXT("changes")) || Arr(Rule,TEXT("changes")).IsEmpty()) return -1;
			bool Affected = Has(Arr(Rule,TEXT("changes")),Str(M,TEXT("attribute")));
			for (const auto* Name : {TEXT("on_tick"),TEXT("while_active"),TEXT("alters")})
				for (const auto& V : Arr(D,Name)) Affected |= Has(Arr(Rule,TEXT("changes")),Str(*V->AsObject(),TEXT("attribute")));
			Test(Affected);
		}
		for (const auto* K : {TEXT("tags"),TEXT("labels"),TEXT("origin_labels"),TEXT("origin_now")})
		{
			const auto* Mask = Obj(Rule,K);
			if (Rule.HasField(K) && !Mask) return -1;
			if (!Mask) continue;
			const FString Key=K;
			for (const auto* Op : {TEXT("all"),TEXT("any"),TEXT("none")})
			{
				if (!Mask->HasField(Op)) continue;
				if (!IdList(*Mask,Op) || Arr(*Mask,Op).IsEmpty()) return -1;
				int32 Count = 0;
				for (const auto& Word : Arr(*Mask,Op))
				{
					if (Key==TEXT("origin_now") && !Bound(TEXT("origin"))) return -1;
					const bool Present = Key==TEXT("origin_now") ? Label(Str(M,TEXT("origin")),Word->AsString()) :
						Has(Arr(Key==TEXT("origin_labels") ? M : D,K),Word->AsString());
					if (Present) ++Count;
				}
				Test(FString(Op)==TEXT("any") ? Count>0 : FString(Op)==TEXT("none") ? Count==0 : Count==Arr(*Mask,Op).Num());
			}
		}
		return Known ? Combined : -1;
	}

	bool Admit(const FJsonObject& M)
	{
		const auto& D = *Obj(M, TEXT("program"));
		if (const auto* Needs = Obj(D, TEXT("needs")); Needs && Needs->HasField(TEXT("to_start")))
		{
			const auto* Condition = Obj(*Needs, TEXT("to_start"));
			if (!Condition || Match(*Condition,M) != 1) return C.Fail(TEXT("not_now"));
		}
		for (const auto& Key : Ordered(Str(M,TEXT("owner"))))
		{
			const auto& Active = *Obj(Live,Key);
			if (!FamilyActive(Active,TEXT("guards")) || Str(Active,TEXT("owner")) != Str(M,TEXT("owner"))) continue;
			const auto* Reactions = Obj(*Obj(Active,TEXT("program")),TEXT("reacts"));
			if (!Reactions) continue;
			for (const auto& Filter : Arr(*Reactions,TEXT("immune_to")))
			{
				if (Filter->Type != EJson::Object) return C.Fail(TEXT("invalid_filter"));
				const int32 Result = Match(*Filter->AsObject(), M);
				if (Result != 0) return C.Fail(Result == 1 ? TEXT("immune") : TEXT("unknown_immunity"));
			}
		}
		return true;
	}

	bool Cleanse(const FJsonObject& M)
	{
		const auto* Reactions = Obj(*Obj(M, TEXT("program")), TEXT("reacts"));
		if (!Reactions) return true;
		if (!Arr(*Reactions,TEXT("cancels")).IsEmpty())
			for (const auto& ID : Ordered())
			{
				const auto& Existing = *Obj(Live,ID);
				// Cancellations belong to the ability's actor even when a member
				// affects another target. Legacy rows predate activation metadata.
				if (Str(Existing,TEXT("use_owner"),Str(Existing,TEXT("owner")))!=Str(M,TEXT("owner")) ||
					Int(Existing,TEXT("use_generation"),Int(Existing,TEXT("generation")))!=Int(M,TEXT("generation")) ||
					!Has(Arr(*Reactions,TEXT("cancels")),Str(Existing,TEXT("use"))) ||
					Bool(Existing,TEXT("equipment_grant")) || Bool(*Obj(Existing,TEXT("program")),TEXT("protected"))) continue;
				if (!End(ID,C.Now)) return false;
			}
		for (const auto& V : Arr(*Reactions,TEXT("removes")))
		{
			if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_filter"));
			const auto& Filter = *V->AsObject();
			if ((Filter.HasField(TEXT("count")) && Filter.HasField(TEXT("stacks"))) ||
				!OptionalIntegers(Filter,{TEXT("count"),TEXT("stacks")},1,128) || !OptionalFields(Filter,EJson::Boolean,{TEXT("whole"),TEXT("own")}))
				return C.Fail(TEXT("invalid_filter"));
			TSet<FString> Seen;
			TArray<FString> Chosen;
			for (const auto& ID : Ordered())
			{
				const auto& Member = *Obj(Live, ID);
				const auto Group = Str(Member,TEXT("group"));
				if (Group == Str(M,TEXT("group")) || Str(Member,TEXT("owner")) != Str(M,TEXT("owner")) || Seen.Contains(Group) ||
					(Bool(Filter,TEXT("own")) && Str(Member,TEXT("source")) != Str(M,TEXT("source"))) || Match(Filter, Member) != 1) continue;
				if (Seen.Num() >= Int(Filter,TEXT("count"),128)) break;
				Seen.Add(Group);
				TArray<FString> Matches;
				for (const auto& Candidate : Ordered())
				{
					const auto& Other = *Obj(Live, Candidate);
					if (Str(Other,TEXT("group")) == Group && !Bool(*Obj(Other,TEXT("program")),TEXT("protected")) && !Bool(Other,TEXT("equipment_grant")) &&
						(!Bool(Filter,TEXT("own")) || Str(Other,TEXT("source")) == Str(M,TEXT("source"))) &&
						(Bool(Filter,TEXT("whole")) || Match(Filter,Other) == 1)) Matches.Add(Candidate);
				}
				const auto* Policy = Obj(*Obj(Member,TEXT("program")),TEXT("stacking"));
				const bool Newest = Policy && Str(*Policy,TEXT("leaves_first")) == TEXT("newest");
				for (int32 I = 0; I < Matches.Num() && Chosen.Num() < Int(Filter,TEXT("stacks"),128); ++I)
					Chosen.Add(Matches[Newest ? Matches.Num() - 1 - I : I]);
			}
			for (const auto& Key : Chosen) if (!End(Key, C.Now)) return false;
		}
		return true;
	}

	// A missing optional capture disables the entire guard. It never silently contributes zero.
	bool Immediate = false;
	bool Number(const FJsonObject& E, const FString& Field, const FJsonObject& M, double& Value, int32 Depth = 0)
	{
		if (Depth > 8) return false;
		if (E.HasTypedField<EJson::Number>(Field)) { Value = Num(E, Field); return true; }
		const auto* Expr = Obj(E, Field);
		if (!Expr) return false;
		if (Str(*Expr, TEXT("when")) == TEXT("start"))
		{
			const auto* Stored = Obj(M, TEXT("snapshots"));
			const auto Key = Json(*Expr);
			if (Stored && Stored->HasTypedField<EJson::Number>(Key)) { Value = Num(*Stored, Key); return true; }
		}
		double X = 0;
		if (Expr->HasField(TEXT("random")))
		{
			if (C.bLiveQuestion || !M.HasField(TEXT("seed")) || !CheckRange(*Expr)) return false;
			const auto& Range = Arr(*Expr,TEXT("random"));
			const double L=Range[0]->AsNumber(), H=Range[1]->AsNumber();
			const FString Stream = TEXT("effect_v1|")+LexToString(Int(M,TEXT("seed")))+TEXT("|")+Str(M,TEXT("handle"))+TEXT("|")+
				LexToString(Int(M,TEXT("ordinal")))+TEXT("|")+Str(*Expr,TEXT("draw_slot"))+TEXT("|")+(Immediate ? TEXT("start") : TEXT("tick"))+TEXT("|")+LexToString(Int(M,TEXT("hit_index")));
			if (Bool(*Expr,TEXT("whole")) || Int(*Expr,TEXT("whole"))==1) X = L + World::Draw(Stream, uint32(H-L)+1);
			else X = L + (H-L) * (double(World::Draw(Stream,MAX_uint32)) / double(MAX_uint32));
		}
		else if (Expr->HasField(TEXT("number"))) X=Num(*Expr,TEXT("number"));
		else if (Expr->HasField(TEXT("attribute")))
		{
			const FString Who = Str(*Expr, TEXT("of"), TEXT("owner"));
			const FString ID = RoleID(M,Who);
			if (ID.IsEmpty() || Away(ID)) return false;
			const auto* O = Obj(Ensure(C.State(TEXT("attributes")), TEXT("owners")), ID);
			const auto* Attrs = O ? Obj(*O, TEXT("attributes")) : nullptr;
			const auto* D = Attrs ? Obj(*Attrs, Str(*Expr, TEXT("attribute"))) : nullptr;
			if (!D || !Bool(*D, TEXT("available"), true)) return false;
			if (const auto* Bindings = Obj(M,TEXT("bindings")); Bindings && Bindings->HasField(Who) && Int(*Bindings, Who) != Int(*O, TEXT("generation"))) return false;
			const auto Read = Str(*Expr, TEXT("read"), TEXT("amount"));
			TSharedPtr<FJsonObject> Filtered;
			if (Expr->HasField(TEXT("only_from")))
			{
				FESGContext Query;
				Query.Root = C.Root;
				Query.Issuer = C.Issuer;
				FJsonObject Args;
				Args.SetStringField(TEXT("owner"), ID);
				Args.SetStringField(TEXT("attribute"), Str(*Expr, TEXT("attribute")));
				Args.SetArrayField(TEXT("include_sources"), Arr(*Expr, TEXT("only_from")));
				if (!Query.Run(TEXT("attribute_amount"), Args)) return false;
				Filtered = Query.Output;
				D = Filtered.Get();
			}
			if (Read == TEXT("earned") || Read == TEXT("bonus"))
			{
				if (Str(*D, TEXT("kind")) == TEXT("pool")) return false;
				X = Read == TEXT("earned") ? Num(*D,TEXT("base")) - Num(*D,TEXT("initial")) : Num(*D,TEXT("amount")) - Num(*D,TEXT("base"));
			}
			else
			{
				const auto Key = Read == TEXT("final") ? FString(TEXT("amount")) : Read;
				if (!D->HasTypedField<EJson::Number>(Key) || (Key == TEXT("share") && !D->HasField(TEXT("cap_id")) && !D->HasField(TEXT("maximum")))) return false;
				X = Num(*D, Key);
			}
		}
		else if (Expr->HasField(TEXT("call")))
		{
			const auto Name=Str(*Expr,TEXT("call")), Output=Str(*Expr,TEXT("out"));
			const auto* Start=Obj(M,TEXT("calculated"));
			const auto* Tick=Obj(M,TEXT("tick_calculated"));
			const auto* Result=Start ? Obj(*Start,Name) : nullptr;
			if (!Result && Tick && !Immediate) Result=Obj(*Tick,Name);
			if (!Result || !Result->HasTypedField<EJson::Number>(Output)) return false;
			X=Num(*Result,Output);
		}
		else if (Expr->HasField(TEXT("given")))
		{
			const auto* Inputs = Obj(M, TEXT("inputs"));
			if (!Inputs || !Inputs->HasTypedField<EJson::Number>(Str(*Expr, TEXT("given")))) return false;
			X = Num(*Inputs, Str(*Expr, TEXT("given")));
		}
		else if (Expr->HasField(TEXT("curve")))
		{
			double At;
			if (!Number(*Expr, TEXT("at"), M, At, Depth + 1)) return false;
			if (!CurveValue(*Expr,At,X)) return false;
		}
		else if (Expr->HasField(TEXT("hit")) && M.HasField(TEXT("hit"))) X = Num(*Expr, TEXT("hit")) * Num(M, TEXT("hit"));
		else if (Expr->HasField(TEXT("level"))) X = Num(*Expr, TEXT("level")) * Num(M, TEXT("level"), 1);
		else if (Expr->HasField(TEXT("copies"))) X = Num(*Expr, TEXT("copies")) * Num(M, TEXT("copies"), 1);
		else if (Expr->HasField(TEXT("stacks"))) X = Num(*Expr, TEXT("stacks")) * Num(M, TEXT("stacks"), 1);
		else return false;
		Value = Num(*Expr, TEXT("times"), 1) * (X + Num(*Expr, TEXT("before"))) + Num(*Expr, TEXT("plus"));
		if (!FMath::IsFinite(Value) || FMath::Abs(Value) > 1.e100) return false;
		Value = FMath::Clamp(Value, Num(*Expr, TEXT("least"), -1.e100), Num(*Expr, TEXT("most"), 1.e100));
		return true;
	}

	bool Ticket(const FJsonObject& Step,const FJsonObject& D,const FJsonObject& M,bool Tick,FJsonObject& Out)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
		const auto& Owners=Ensure(C.State(TEXT("attributes")),TEXT("owners"));
		auto& Subjects=Ensure(Out,TEXT("subjects"));
		auto CaptureSubject=[&](const FString& Role)
		{
			const auto ID=RoleID(M,Role);
			const auto* Row=Obj(Owners,ID);
			if (!Id(ID) || !Row || Away(ID) || Row->HasField(TEXT("quarantine")) ||
				(Tick && BoundGeneration(M,Role)!=Int(*Row,TEXT("generation")))) return false;
			auto& Bound=Ensure(Subjects,Role);
			Bound.SetStringField(TEXT("owner"),ID);
			Bound.SetNumberField(TEXT("generation"),Int(*Row,TEXT("generation")));
			Bound.SetNumberField(TEXT("revision"),Int(*Row,TEXT("changes")));
			return true;
		};
		if (!CaptureSubject(TEXT("owner"))) return C.Fail(TEXT("stale_calculation"));
		for (const auto* Role : {TEXT("source"),TEXT("origin")})
			if (M.HasField(Role) && !CaptureSubject(Role)) return C.Fail(TEXT("stale_calculation"));
		if (const auto* Others=Obj(M,TEXT("others")))
			for (const auto& Pair : Others->Values) if (!CaptureSubject(Pair.Key)) return C.Fail(TEXT("stale_calculation"));
		auto Input=Clone(Step);
		Input->RemoveField(TEXT("calculated"));
		Out.SetObjectField(TEXT("step"),Input);
		Out.SetStringField(TEXT("program"),Json(*Program(D)));
		Out.SetStringField(TEXT("issuer"),C.Issuer);
		Out.SetStringField(TEXT("scope"),C.Scope);
		FList Calls;
		for (const auto& V : Arr(D,TEXT("calculates")))
		{
			const auto& Decl=*V->AsObject();
			if ((Str(Decl,TEXT("when"))==TEXT("tick"))!=Tick) continue;
			auto Call=Clone(Decl);
			if (Decl.HasField(TEXT("world")))
			{
				const auto Target=RoleID(M,Str(Decl,TEXT("of"),TEXT("owner")));
				if (!Id(Target)) return C.Fail(TEXT("missing_target"));
				Call->SetStringField(TEXT("target"),Target);
			}
			else
			{
				auto Captures=MakeShared<FJsonObject>();
				if (const auto* Known=Obj(Decl,TEXT("with")))
					for (const auto& Pair : Known->Values)
					{
						double X;
						if (!Number(*Known,Pair.Key,M,X)) return C.Fail(TEXT("missing_number"));
						Captures->SetNumberField(Pair.Key,X);
					}
				Call->SetObjectField(TEXT("with"),Captures);
				Ensure(*Call,TEXT("settings"));
			}
			Calls.Add(MakeShared<FJsonValueObject>(Call));
		}
		if (Calls.IsEmpty()) return C.Fail(TEXT("no_calculation"));
		Out.SetArrayField(TEXT("calls"),Calls);
		return Json(Out).Len()<=32768 || C.Fail(TEXT("calculation_too_large"));
	}

	bool BindCalculations(const FJsonObject& Step,const FJsonObject& D,FJsonObject& M,bool Tick)
	{
		bool Required=false;
		for (const auto& V : Arr(D,TEXT("calculates"))) Required |= (Str(*V->AsObject(),TEXT("when"))==TEXT("tick"))==Tick;
		if (!Required) return !Step.HasField(TEXT("calculated")) || C.Fail(TEXT("invalid_calculation"));
		const auto* Evidence=Obj(Step,TEXT("calculated"));
		if (!Evidence) return C.Fail(TEXT("missing_calculation"));
		const auto* Original=Obj(*Evidence,TEXT("ticket"));
		const auto* Values=Obj(*Evidence,TEXT("values"));
		const auto* Providers=Obj(*Evidence,TEXT("providers"));
		FJsonObject Expected;
		if (!Original || !Values || !Providers || !Ticket(Step,D,M,Tick,Expected) ||
			!Json(Expected).Equals(Json(*Original),ESearchCase::CaseSensitive)) return C.Fail(TEXT("stale_calculation"));
		const auto& Calls=Arr(Expected,TEXT("calls"));
		if (Values->Values.Num()!=Calls.Num()) return C.Fail(TEXT("invalid_calculation_output"));
		for (const auto& V : Calls)
		{
			const auto& Call=*V->AsObject();
			const auto Name=Str(Call,TEXT("name"));
			const auto* Result=Obj(*Values,Name);
			if (!Result || !ValidOutputs(Call,*Result)) return C.Fail(TEXT("invalid_calculation_output"));
			if (Call.HasField(TEXT("world")))
			{
				const auto* Stamp=Obj(*Providers,Name);
				if (!Stamp || !CheckProvider(C,Call,*Stamp)) return C.Fail(TEXT("stale_calculation"));
			}
		}
		M.SetObjectField(Tick ? TEXT("tick_calculated") : TEXT("calculated"),Clone(*Values));
		return true;
	}

	bool Snapshot(const FJsonObject& E, const FString& Field, FJsonObject& M)
	{
		const auto* Expr = Obj(E, Field);
		if (!Expr) return true;
		if (Str(*Expr, TEXT("when")) == TEXT("start"))
		{
			double Value;
			if (!Number(E, Field, M, Value)) return false;
			Ensure(M, TEXT("snapshots")).SetNumberField(Json(*Expr), Value);
			return true;
		}
		return Snapshot(*Expr, TEXT("at"), M);
	}
	bool Pin(FJsonObject& M)
	{
		const auto& Owners = Ensure(C.State(TEXT("attributes")), TEXT("owners"));
		for (const auto* Who : {TEXT("owner"),TEXT("origin"),TEXT("source")})
		{
			const auto* Data = Obj(Owners, Str(M, Who));
			if (Data) Ensure(M, TEXT("bindings")).SetNumberField(Who, Int(*Data,TEXT("generation")));
		}
		if (const auto* Roles = Obj(M,TEXT("others")))
			for (const auto& Pair : Roles->Values)
			{
				const auto* Data = Obj(Owners,Str(*Roles,Pair.Key));
				if (!Data) return C.Fail(TEXT("missing_target"));
				Ensure(M,TEXT("bindings")).SetNumberField(Pair.Key,Int(*Data,TEXT("generation")));
			}
		for (const auto* Field : {TEXT("on_tick"),TEXT("while_active"),TEXT("alters"),TEXT("shows")})
			for (const auto& V : Arr(*Obj(M,TEXT("program")), Field))
				for (const auto* K : {TEXT("amount"),TEXT("times"),TEXT("plus"),TEXT("least"),TEXT("most")})
					if (!Snapshot(*V->AsObject(), K, M)) return C.Fail(TEXT("missing_number"));
		for (const auto* Field : {TEXT("shows"),TEXT("starts")})
			for (const auto& V : Arr(*Obj(M,TEXT("program")),Field))
			{
				const auto& Entry = *V->AsObject();
				if (const auto* Extra = Obj(Entry,FString(Field)==TEXT("shows") ? TEXT("with") : TEXT("inputs")))
					for (const auto& Pair : Extra->Values)
						if (!Snapshot(*Extra,Pair.Key,M)) return C.Fail(TEXT("missing_number"));
				if (!Snapshot(Entry,TEXT("level"),M)) return C.Fail(TEXT("missing_number"));
			}
		return true;
	}

	// A required admission child shares its parent's transaction. Later moments
	// retain the captured target, generation, program and inputs in the outbox.
	// Immediate starts inherit the parent allowance. A new clock ordinal owns
	// one fresh allowance shared by its starts and all reactions to its hits.
	static FString ChainRoot(const FJsonObject& M, bool Recurring)
	{
		return Recurring ? Str(M,TEXT("handle")) + TEXT("_tick_") + LexToString(Int(M,TEXT("ordinal")) + 1)
			: Str(M,TEXT("chain"),Str(M,TEXT("handle")));
	}

	bool GroupEdge(const FJsonObject& M, const FString& Moment) const
	{
		if (Moment == TEXT("applied") || Moment == TEXT("first")) return Str(M,TEXT("handle")) == Str(M,TEXT("cue_group"));
		const bool Ending = Moment == TEXT("lost") || Moment == TEXT("over") || Moment == TEXT("removed") || Moment == TEXT("ended");
		for (const auto& Pair : Live.Values)
		{
			const auto& Other = *Pair.Value->AsObject();
			if (Pair.Key == Str(M,TEXT("handle")) || Str(Other,TEXT("group")) != Str(M,TEXT("group"))) continue;
			if (Ending || (Eligible(Other) && Bool(Other,TEXT("selected")) && Int(Other,TEXT("sequence")) < Int(M,TEXT("sequence")))) return false;
		}
		return true;
	}

	bool Trigger(const FString& Moment, const FJsonObject& M, bool Recurring = false)
	{
		if (Moment!=TEXT("ticked")) Cue(Moment,M);
		const auto& Rules = Arr(*Obj(M,TEXT("program")), TEXT("starts"));
		for (int32 Index = 0; Index < Rules.Num(); ++Index)
		{
			const auto& Rule = *Rules[Index]->AsObject();
			if (Str(Rule, TEXT("on")) != Moment || (Bool(Rule,TEXT("first")) && !GroupEdge(M,Moment))) continue;
			if (const auto* Gate = Obj(Rule,TEXT("if")); Gate && Match(*Gate,M) != 1) continue;
			if (const auto* Condition = Obj(Rule,TEXT("when")); Condition && Match(*Condition,M) != 1) continue;
			const bool Required = Bool(Rule,TEXT("required"));
			const auto Name = Str(Rule,TEXT("effect"));
			const auto* Definition = Obj(Ensure(State,TEXT("catalog")), Name);
			if (!Definition) return C.Fail(TEXT("missing_child"));
			const auto Whom = Str(Rule,TEXT("whom"),TEXT("owner"));
			const FString Target = RoleID(M,Whom);
			if (!Id(Target)) { if (Required) return C.Fail(TEXT("missing_target")); continue; }
			const auto& Owners = Ensure(C.State(TEXT("attributes")),TEXT("owners"));
			auto GenerationOf = [&](const FString& Role) -> int64
			{
				if (Role!=TEXT("striker")) return BoundGeneration(M,Role);
				const auto* O = Obj(Owners,RoleID(M,Role));
				return O ? Int(*O,TEXT("generation")) : 0;
			};
			auto Step = MakeShared<FJsonObject>();
			bool Complete = true;
			FList Missing;
			Step->SetStringField(TEXT("owner"), Target);
			if (M.HasField(TEXT("seed"))) Step->SetNumberField(TEXT("seed"),Int(M,TEXT("seed")));
			Step->SetStringField(TEXT("effect"), Name);
			const auto From = Str(Rule,TEXT("from"),M.HasField(TEXT("origin")) ? TEXT("origin") : TEXT("owner"));
			auto CapturedRoles = MakeShared<FJsonObject>();
			Step->SetStringField(TEXT("origin"),RoleID(M,From));
			CapturedRoles->SetNumberField(TEXT("origin"),GenerationOf(From));
			Step->SetStringField(TEXT("source"), Str(M,TEXT("handle")));
			Step->SetNumberField(TEXT("generation"),GenerationOf(Whom));
			if (const auto* Others = Obj(Rule,TEXT("others")))
				for (const auto& Pair : Others->Values)
				{
					const auto Role = Pair.Value->AsString();
					Ensure(*Step,TEXT("others")).SetStringField(Pair.Key,RoleID(M,Role));
					CapturedRoles->SetNumberField(Pair.Key,GenerationOf(Role));
				}
			double Level = Num(M,TEXT("level"),1);
			if (Rule.HasField(TEXT("level")) && !Number(Rule,TEXT("level"),M,Level))
			{
				if (Required) return C.Fail(TEXT("missing_child_input"));
				Complete = false;
			}
			else Step->SetNumberField(TEXT("level"),Level);
			if (const auto* Inputs = Obj(Rule,TEXT("inputs")))
			{
				auto& Values = Ensure(*Step,TEXT("inputs"));
				for (const auto& Pair : Inputs->Values)
				{
					double Value;
					if (!Number(*Inputs,Pair.Key,M,Value))
					{
						if (Required) return C.Fail(TEXT("missing_child_input"));
						Complete = false;
						Missing.Add(MakeShared<FJsonValueString>(Pair.Key));
						continue;
					}
					Values.SetNumberField(Pair.Key,Value);
				}
			}
			const FString Root = ChainRoot(M,Recurring);
			const int64 Depth = Recurring ? 1 : Int(M,TEXT("depth")) + 1;
			auto& Totals = Ensure(State,TEXT("descendants"));
			if (Depth > 8 || Int(Totals,Root) >= 64)
			{
				if (Required) return C.Fail(TEXT("child_limit"));
				EF_LOG(SQLEffects, Warning, TEXT("Stopped reaction to %s at depth %lld after %lld children"), *Root, Depth, Int(Totals,Root));
				C.Emit(TEXT("effect_child_limit"), *Step);
				continue;
			}
			Totals.SetNumberField(Root, Int(Totals,Root) + 1);
			auto Job = MakeShared<FJsonObject>();
			Job->SetStringField(TEXT("chain"),Root);
			Job->SetObjectField(TEXT("role_generations"),CapturedRoles);
			Job->SetNumberField(TEXT("depth"),Depth);
			if (Required)
			{
				if (!Apply(*Step,false,&*Job)) return false;
				continue;
			}
			const int64 Sequence = Int(State,TEXT("queue_sequence")) + 1;
			State.SetNumberField(TEXT("queue_sequence"),Sequence);
			const FString Key = TEXT("child_") + LexToString(Sequence);
			Job->SetStringField(TEXT("parent"),Str(M,TEXT("handle")));
			Job->SetStringField(TEXT("moment"),Moment);
			Job->SetNumberField(TEXT("ordinal"),Int(M,TEXT("ordinal")));
			Job->SetNumberField(TEXT("slot"),Index);
			Job->SetNumberField(TEXT("created"),C.Now);
			Job->SetNumberField(TEXT("sequence"),Sequence);
			Job->SetNumberField(TEXT("generation"),Int(*Step,TEXT("generation")));
			if (!Complete) Job->SetBoolField(TEXT("missing_inputs"),true);
			if (!Missing.IsEmpty()) Job->SetArrayField(TEXT("missing"),MoveTemp(Missing));
			Job->SetStringField(TEXT("status"),Complete ? TEXT("waiting") : TEXT("blocked"));
			if (Bool(Rule,TEXT("retry")))
			{
				Job->SetStringField(TEXT("status"),TEXT("retrying"));
				Job->SetNumberField(TEXT("retry_at"),C.Now);
				Ensure(State,TEXT("retry_queue")).SetNumberField(Key,C.Now);
				State.SetNumberField(TEXT("retry_head"),FMath::Min(C.Now,Int(State,TEXT("retry_head"),MAX_int64)));
			}
			Job->SetObjectField(TEXT("program"),Clone(*Definition));
			Job->SetObjectField(TEXT("step"),Step);
			Ensure(State,TEXT("queue")).SetObjectField(Key,Job);
			FJsonObject EventRow;
			EventRow.SetStringField(TEXT("child"),Key);
			EventRow.SetStringField(TEXT("owner"),Target);
			EventRow.SetStringField(TEXT("moment"),Moment);
			EventRow.SetStringField(TEXT("parent"),Str(M,TEXT("handle")));
			EventRow.SetNumberField(TEXT("ordinal"),Int(M,TEXT("ordinal")));
			EventRow.SetNumberField(TEXT("slot"),Index);
			if (Rule.HasField(TEXT("about"))) EventRow.SetStringField(TEXT("about"),Str(Rule,TEXT("about")));
			C.Emit(Complete ? TEXT("effect_child_queued") : TEXT("effect_child_blocked"), EventRow);
		}
		return true;
	}

	bool Hit(const FJsonObject& A, bool Scheduled = false, bool FromProgram = false)
	{
		const auto Owner = Str(A, TEXT("owner")), Attribute = Str(A,TEXT("attribute"));
		auto Call = Clone(A);
		Call->RemoveField(TEXT("guards"));
		const auto* Target = Obj(Ensure(C.State(TEXT("attributes")),TEXT("owners")), Owner);
		const auto* Fields = Target ? Obj(*Target, TEXT("attributes")) : nullptr;
		const auto* D = Fields ? Obj(*Fields, Attribute) : nullptr;
		if (!D || !A.HasTypedField<EJson::Number>(TEXT("amount")) || !OptionalIds(A, {TEXT("op")})) return C.Run(TEXT("attribute_change"), *Call);
		const auto Op = Str(A, TEXT("op"), TEXT("add"));
		const double Before = Num(*D, Str(*D, TEXT("kind")) == TEXT("pool") ? TEXT("amount") : TEXT("base"));
		const double Amount = Num(A,TEXT("amount"));
		if (FMath::Abs(Amount) > 1.e100 || (Op == TEXT("divide") && FMath::Abs(Amount) <= 1.e-9) ||
			(Op != TEXT("add") && Op != TEXT("set") && Op != TEXT("multiply") && Op != TEXT("divide"))) return C.Run(TEXT("attribute_change"), *Call);
		const double Requested = Op == TEXT("set") ? Amount - Before : Op == TEXT("multiply") ? Before * Amount - Before :
			Op == TEXT("divide") ? Before / Amount - Before : Amount;
		if (!FMath::IsFinite(Requested) || FMath::Abs(Requested) > 1.e100) return C.Fail(TEXT("invalid_amount"));
		double Magnitude = FMath::Abs(Requested);
		const auto Direction = Requested < 0 ? FString(TEXT("loss")) : FString(TEXT("gain"));
		// Each direct blow owns one allowance shared by all reacting guards.
		// The first queued child allocates this sequence in the same transaction.
		// A blow without a child consumes neither a sequence nor a budget row.
		const FString Root = FromProgram ? Str(A,TEXT("chain")) :
			TEXT("hit_") + LexToString(Int(State,TEXT("queue_sequence"))+1);
		bool Altered = false;
		// Keep the first unavailable guard in a trusted direct hit receipt.
		// Do not emit a reaction, make an event or expose its source to a viewer.
		FString Missing;
		int32 Skipped = 0;
		for (const auto& ID : Ordered(Owner))
		{
			const auto& M = *Obj(Live, ID);
			if (!FamilyActive(M,TEXT("guards")) || !Bool(M,TEXT("guard_selected"),Bool(M,TEXT("selected"))) || !Requested) continue;
			for (const auto& V : Arr(*Obj(M, TEXT("program")), TEXT("alters")))
			{
				const auto& G = *V->AsObject();
				if (Str(G,TEXT("attribute")) != Attribute || (Str(G,TEXT("on"),TEXT("loss")) != Direction && Str(G,TEXT("on")) != TEXT("any"))) continue;
				if (const auto* From = Obj(G,TEXT("from")); From && Match(*From, A) != 1) continue;
				auto Context = Clone(M);
				Context->SetStringField(TEXT("striker"), Str(A,TEXT("striker")));
				Context->SetNumberField(TEXT("hit"), Magnitude);
				Context->SetStringField(TEXT("chain"), Root);
				Context->SetNumberField(TEXT("depth"), FromProgram ? Int(A,TEXT("depth")) : 0);
				if (const auto* Gate = Obj(G,TEXT("if")); Gate && Match(*Gate,*Context)!=1) continue;
				Context->SetNumberField(TEXT("hit_index"),Int(A,TEXT("hit_index")));
				double Times = 1, Plus = 0, Min = 0, Max = 1.e100;
				const auto Operand = [&](const TCHAR* Key, double& Value)
				{
					if (!G.HasField(Key) || Number(G,Key,*Context,Value)) return true;
					if (Skipped++ == 0) Missing = Key;
					return false;
				};
				if (!Operand(TEXT("times"),Times) || !Operand(TEXT("plus"),Plus) ||
					!Operand(TEXT("least"),Min) || !Operand(TEXT("most"),Max)) continue;
				if (Max < FMath::Max(0., Min))
				{
					if (Skipped++ == 0) Missing = TEXT("bounds");
					continue;
				}
				if (Bool(G,TEXT("refuse")))
				{
					if (!Scheduled) return C.Fail(TEXT("hit_refused"));
					C.Output=MakeShared<FJsonObject>();
					C.Emit(TEXT("effect_hit_refused"), A);
					return true;
				}
				const double Next = Magnitude * Times + Plus;
				if (!FMath::IsFinite(Next) || FMath::Abs(Next) > 1.e100) return C.Fail(TEXT("bad_guard"));
				if (!Trigger(TEXT("altered"), *Context)) return false;
				Magnitude = FMath::Clamp(Next, FMath::Max(0., Min), Max);
				Altered = true;
			}
		}
		if (Altered)
		{
			Call->SetStringField(TEXT("op"),TEXT("add"));
			Call->SetNumberField(TEXT("amount"), Requested < 0 ? -Magnitude : Magnitude);
		}
		auto ShieldTotal = [&]()
		{
			double Total = 0;
			auto Name = Str(*D,TEXT("absorbed_by"));
			for (int32 Index=0; Index<8 && !Name.IsEmpty(); ++Index)
			{
				const auto* Shield = Obj(*Fields,Name);
				if (!Shield) break;
				Total += Num(*Shield,TEXT("amount"));
				Name = Str(*Shield,TEXT("absorbed_by"));
			}
			return Total;
		};
		const double Shields = ShieldTotal();
		if (!C.Run(TEXT("attribute_change"), *Call)) return false;
		if (Skipped && !FromProgram && !C.bResolvedIntent && !C.VisibleQuestions)
		{
			C.Output->SetNumberField(TEXT("skipped_guards"),Skipped);
			C.Output->SetStringField(TEXT("guard_problem"),Missing);
		}
		C.Output->SetNumberField(TEXT("absorbed"),Shields-ShieldTotal());
		C.Output->SetNumberField(TEXT("requested"), Requested);
		C.Output->SetNumberField(TEXT("guarded"), Requested < 0 ? -Magnitude : Magnitude);
		C.Output->SetNumberField(TEXT("applied"), Num(*C.Output, Str(*D, TEXT("kind")) == TEXT("pool") ? TEXT("amount") : TEXT("base")) - Before);
		return true;
	}

	// Store the presentation decision at settlement. A later read uses the
	// event's signed change and recipient binding even if another hit intervenes.
	bool ShowNumber(const FJsonObject& Values, const FString& Key, const FJsonObject& M,
		const FJsonObject* Changes, double& Value)
	{
		const auto* Expr = Obj(Values,Key);
		if (!Expr || (!Expr->HasField(TEXT("change")) && !Expr->HasField(TEXT("group")))) return Number(Values,Key,M,Value);
		double Base = Num(M,TEXT("stacks"),1);
		if (Expr->HasField(TEXT("change")))
		{
			const auto Name = Str(*Expr,TEXT("change"));
			const auto* Owner = Obj(Ensure(C.State(TEXT("attributes")),TEXT("owners")),Str(M,TEXT("owner")));
			const auto* Fields = Owner ? Obj(*Owner,TEXT("attributes")) : nullptr;
			const auto* D = Fields ? Obj(*Fields,Name) : nullptr;
			if (!D || !Bool(*D,TEXT("tells")) || !Changes || !Changes->HasField(Name)) return false;
			Base = Num(*Changes,Name);
		}
		Value = (Base + Num(*Expr,TEXT("before"))) * Num(*Expr,TEXT("times"),1) + Num(*Expr,TEXT("plus"));
		return FMath::IsFinite(Value) && FMath::Abs(Value)<=1.e100;
	}

	bool ShowValue(const FJsonObject& Show, const FJsonObject& M, const FJsonObject* Changes, double& Strength,
		FJsonObject& Extras)
	{
		if (const auto* Gate=Obj(Show,TEXT("if")); Gate && Match(*Gate,M)!=1) return false;
		Strength = 1;
		if (Show.HasField(TEXT("amount")) && !ShowNumber(Show,TEXT("amount"),M,Changes,Strength)) return false;
		if (const auto* With = Obj(Show,TEXT("with")))
			for (const auto& Pair : With->Values)
			{
				double Value;
				if (!ShowNumber(*With,Pair.Key,M,Changes,Value)) return false;
				Extras.SetNumberField(Pair.Key,Value);
			}
		if (Bool(Show,TEXT("absolute"))) Strength=FMath::Abs(Strength);
		const auto& Range = Arr(Show,TEXT("range"));
		if (Range.Num()==2)
		{
			Strength=(Strength-Range[0]->AsNumber())/(Range[1]->AsNumber()-Range[0]->AsNumber());
			const auto End=Str(Show,TEXT("outside"),TEXT("stay"));
			if (End==TEXT("skip") && (Strength<0 || Strength>1)) return false;
			if (End==TEXT("stay")) Strength=FMath::Clamp(Strength,0.,1.);
		}
		return FMath::IsFinite(Strength) && FMath::Abs(Strength)<=1.e100;
	}

	void Cue(const FString& Moment,const FJsonObject& M,const FJsonObject* Changes=nullptr,bool Worked=false)
	{
		if (C.bLiveQuestion) return;
		bool Changed=false;
		if (Changes)
			for (const auto& V : Changes->Values) Changed |= Num(*Changes,V.Key)!=0;
		for (const auto& V : Arr(*Obj(M,TEXT("program")),TEXT("shows")))
		{
			const auto& Show=*V->AsObject();
			if (Str(Show,TEXT("on"))!=Moment || (Str(Show,TEXT("only"))==TEXT("worked") && !Worked) ||
				(Str(Show,TEXT("only"))==TEXT("changed") && !Changed)) continue;
			if (Bool(Show,TEXT("first")) && !GroupEdge(M,Moment)) continue;
			const auto Role=Str(Show,TEXT("for"),TEXT("target"));
			const auto Recipient=Str(M,Role==TEXT("target") ? FString(TEXT("owner")) : Role);
			if (!Id(Recipient)) continue;
			double Strength;
			auto Extras = MakeShared<FJsonObject>();
			if (!ShowValue(Show,M,Changes,Strength,*Extras)) continue;
			auto Required = MakeShared<FJsonObject>();
			if (!FCueAccess{M,*Required}.Gather(Show)) continue;
			FJsonObject Notice;
			Notice.SetObjectField(TEXT("cue_access"),Required);
			if (!Extras->Values.IsEmpty()) Notice.SetObjectField(TEXT("with"),Extras);
			Notice.SetStringField(TEXT("recipient"),Recipient);
			Notice.SetStringField(TEXT("cue"),Str(Show,TEXT("cue")));
			Notice.SetStringField(TEXT("owner"),Str(M,TEXT("owner")));
			Notice.SetNumberField(TEXT("generation"),Int(M,TEXT("generation")));
			Notice.SetStringField(TEXT("attach"),Str(Show,TEXT("at"),TEXT("target")));
			Notice.SetStringField(TEXT("socket"),Str(Show,TEXT("socket")));
			Notice.SetStringField(TEXT("fallback"),Str(Show,TEXT("fallback"),TEXT("skip")));
			Notice.SetNumberField(TEXT("strength"),Strength);
			Notice.SetBoolField(TEXT("reliable"),Bool(Show,TEXT("reliable")));
			if (const auto* Expr = Obj(Show,TEXT("amount")); Expr && Expr->HasField(TEXT("change")))
			{
				const auto Key = Str(*Expr,TEXT("change"));
				const auto* Owner = Obj(Ensure(C.State(TEXT("attributes")),TEXT("owners")),Str(M,TEXT("owner")));
				const auto* Fields = Owner ? Obj(*Owner,TEXT("attributes")) : nullptr;
				const auto* D = Fields ? Obj(*Fields,Key) : nullptr;
				if (!D || !Bool(*D,TEXT("tells"))) continue;
				Notice.SetStringField(TEXT("field"),Key);
			}
			Notice.SetNumberField(TEXT("recipient_generation"),BoundGeneration(M,Role));
			C.Emit(TEXT("effect_cue"),Notice);
		}
	}

	bool Execute(const FJsonObject& M,const FList& Entries,bool Scheduled)
	{
		FJsonObject Changes;
		bool Worked=false;
		for (const auto& V : Entries)
		{
			const auto& Entry=*V->AsObject();
			if (!Hit(Entry,Scheduled,true)) return false;
			if (!C.Output->HasField(TEXT("applied"))) continue;
			const auto Name=Str(Entry,TEXT("attribute"));
			Changes.SetNumberField(Name,Num(Changes,Name)+Num(*C.Output,TEXT("applied")));
			Worked=true;
		}
		Cue(TEXT("ticked"),M,&Changes,Worked);
		return true;
	}

	bool Capture(const FJsonObject& M, const FString& Field, FList& Entries)
	{
		const auto& D = *Obj(M, TEXT("program"));
		int32 Index = 0;
		for (const auto& V : Arr(D, Field))
		{
			const int32 Slot = Index++;
			const auto& Template = *V->AsObject();
			if (const auto* Gate=Obj(Template,TEXT("if")); Gate && Match(*Gate,M)!=1) continue;
			if (Template.HasField(TEXT("only")) && Str(Template,TEXT("only"))!=(Immediate ? TEXT("at_once") : TEXT("ticks"))) continue;
			auto Entry = Clone(Template);
			Entry->SetNumberField(TEXT("hit_index"),Slot);
			double Amount;
			if (!Number(*Entry, TEXT("amount"), M, Amount)) return false;
			const auto Op = Str(*Entry, TEXT("op"), TEXT("add"));
			for (const auto& Scale : {TEXT("copies"), TEXT("stacks")})
			{
				if (!Bool(*Entry, FString(TEXT("per_")) + (FString(Scale) == TEXT("copies") ? TEXT("copy") : TEXT("stack")))) continue;
				if (Op == TEXT("set")) return false;
				const double Times = Num(M, Scale, 1);
				Amount = (Op == TEXT("multiply") || Op == TEXT("divide")) ? FMath::Pow(Amount, Times) : Amount * Times;
			}
			if (!FMath::IsFinite(Amount)) return false;
			Entry->SetNumberField(TEXT("amount"), Amount);
			Entry->SetStringField(TEXT("op"), Op);
			Entry->SetStringField(TEXT("owner"), Str(M, TEXT("owner")));
			Entry->SetStringField(TEXT("source"), Str(M, TEXT("handle")));
			Entry->SetStringField(TEXT("striker"), Str(M, TEXT("origin")));
			Entry->SetStringField(TEXT("effect"), Str(M,TEXT("effect")));
			const bool Recurring = Field == TEXT("on_tick") && !Immediate;
			Entry->SetStringField(TEXT("chain"),ChainRoot(M,Recurring));
			Entry->SetNumberField(TEXT("depth"),Recurring ? 0 : Int(M,TEXT("depth")));
			if (!Entry->HasField(TEXT("tags"))) Entry->SetArrayField(TEXT("tags"), Arr(D,TEXT("tags")));
			if (M.HasField(TEXT("generation"))) Entry->SetNumberField(TEXT("generation"), Int(M, TEXT("generation")));
			if (!Entry->HasField(TEXT("key"))) Entry->SetStringField(TEXT("key"), FString::Printf(TEXT("part_%d"), Slot));
			Entries.Add(MakeShared<FJsonValueObject>(Entry));
		}
		return true;
	}

	bool Contribute(FJsonObject& M, bool Enabled)
	{
		if (!Obj(M, TEXT("program"))->HasField(TEXT("while_active"))) return true;
		FList Parts;
		if (Enabled && !Capture(M, TEXT("while_active"), Parts)) return C.Fail(TEXT("missing_number"));
		FJsonObject A;
		A.SetStringField(TEXT("source"), Str(M, TEXT("handle")));
		A.SetStringField(TEXT("owner"), Str(M, TEXT("owner")));
		if (M.HasField(TEXT("generation"))) A.SetNumberField(TEXT("generation"), Int(M, TEXT("generation")));
		A.SetArrayField(TEXT("parts"), Parts);
		const auto* O = Obj(Ensure(C.State(TEXT("attributes")), TEXT("owners")), Str(M,TEXT("owner")));
		const auto* Sources = O ? Obj(*O,TEXT("sources")) : nullptr;
		const auto* Current = Sources ? Obj(*Sources, TEXT("effects/") + Str(M,TEXT("handle"))) : nullptr;
		if (!Current && Parts.IsEmpty()) return true;
		if (Current && Arr(*Current,TEXT("parts")).Num() == Parts.Num())
		{
			bool Identical = true;
			for (int32 I = 0; I < Parts.Num(); ++I)
				if (!Json(*Parts[I]->AsObject()).Equals(Json(*Arr(*Current,TEXT("parts"))[I]->AsObject()), ESearchCase::CaseSensitive)) { Identical = false; break; }
			if (Identical) return true;
		}
		return C.Run(TEXT("attribute_modify"), A);
	}

	bool Sync(const FString& Group)
	{
		const auto Members = Ordered({},Group);
		if (Members.IsEmpty())
		{
			if (State.HasField(TEXT("groups"))) Ensure(State,TEXT("groups")).RemoveField(Group);
			return true;
		}
		const auto& Program = *Obj(*Obj(Live, Members[0]), TEXT("program"));
		const auto* Policy = Obj(Program, TEXT("stacking"));
		const auto Mode = Policy ? Str(*Policy, TEXT("numbers"), TEXT("newest")) : FString(TEXT("each"));
		FString Values, Ticks, Guards;
		int32 Total = 0;
		for (const auto& Key : Members)
		{
			const auto& M = *Obj(Live, Key);
			auto Consider = [&](FString& Winner)
			{
				if (Winner.IsEmpty() || Mode == TEXT("newest") ||
					(Mode == TEXT("strongest") && Num(M,TEXT("strength")) > Num(*Obj(Live,Winner),TEXT("strength")))) Winner = Key;
			};
			const bool Provides = FamilyActive(M,TEXT("values")), Strikes = FamilyActive(M,TEXT("ticks")), Protects = FamilyActive(M,TEXT("guards"));
			if (Provides || Strikes || Protects || FamilyActive(M,TEXT("labels"))) ++Total;
			if (Provides) Consider(Values);
			if (Strikes) Consider(Ticks);
			if (Protects) Consider(Guards);
		}
		for (const auto& Key : Members)
		{
			auto& M = Ensure(Live, Key);
			M.SetNumberField(TEXT("stacks"),Total);
			const bool Selected = FamilyActive(M,TEXT("values")) && (Mode==TEXT("each") || Key==Values);
			M.SetBoolField(TEXT("selected"),Selected);
			const bool Tick = FamilyActive(M,TEXT("ticks")) && (Mode==TEXT("each") || Key==Ticks);
			const bool Guard = FamilyActive(M,TEXT("guards")) && (Mode==TEXT("each") || Key==Guards);
			if (Tick != Selected) M.SetBoolField(TEXT("tick_selected"),Tick); else M.RemoveField(TEXT("tick_selected"));
			if (Guard != Selected) M.SetBoolField(TEXT("guard_selected"),Guard); else M.RemoveField(TEXT("guard_selected"));
			if (!Contribute(M,Selected)) return false;
		}
		if (Policy && Str(*Policy,TEXT("by"))!=TEXT("none"))
			Ensure(State,TEXT("groups")).SetObjectField(Group,GroupRecord(Members));
		return true;
	}

	// An independent member is its own group. Shared policies additionally
	// keep a single membership record ordered by the durable member sequence.
	FRow GroupRecord(const TArray<FString>& Members) const
	{
		const auto& First = *Obj(Live,Members[0]);
		auto Row = MakeShared<FJsonObject>();
		for (const auto* Field : {TEXT("owner"),TEXT("generation"),TEXT("effect"),TEXT("cue_group")})
			if (First.HasField(Field)) Row->SetField(Field,First.TryGetField(Field));
		FList Handles;
		for (const auto& Handle : Members) Handles.Add(MakeShared<FJsonValueString>(Handle));
		Row->SetArrayField(TEXT("members"),MoveTemp(Handles));
		return Row;
	}

	// Subscribe by owner generation and Attributes revision. A bare attribute
	// commit (including a provider answer) can make a parked deadline runnable
	// or change an endless modifier without changing an effect handle.
	FRow Watches() const
	{
		auto Result = MakeShared<FJsonObject>();
		const auto& Owners = Ensure(C.State(TEXT("attributes")),TEXT("owners"));
		for (const auto& Pair : Live.Values)
		{
			const auto& M = *Pair.Value->AsObject();
			const auto& D = *Obj(M,TEXT("program"));
			if (!M.HasField(TEXT("blocked")) && !(M.HasField(TEXT("follows")) ? Bool(M,TEXT("follows")) : Follows(D))) continue;
			TArray<FString> Roles{TEXT("owner"),TEXT("origin"),TEXT("source")};
			if (const auto* Other = Obj(M,TEXT("others")))
				for (const auto& Entry : Other->Values) Roles.Add(Entry.Key);
			for (const auto& Role : Roles)
			{
				const auto Key = RoleID(M,Role);
				if (Key.IsEmpty()) continue;
				auto& Watch = Ensure(*Result,Key);
				Ensure(Watch,TEXT("members")).SetBoolField(Pair.Key,true);
				if (Watch.HasField(TEXT("revision"))) continue;
				const auto* Owner = Obj(Owners,Key);
				Watch.SetStringField(TEXT("revision"),Owner ? LexToString(Int(*Owner,TEXT("generation"))) + TEXT("/") +
					LexToString(Int(*Owner,TEXT("changes"))) : FString(TEXT("absent")));
			}
		}
		return Result;
	}

	bool WakeChanged() const
	{
		const auto Current = Watches();
		const auto* Last = Obj(State,TEXT("watches"));
		if (!Last) return !Current->Values.IsEmpty();
		return Last->Values.Num()!=Current->Values.Num() || !Json(*Last).Equals(Json(*Current),ESearchCase::CaseSensitive);
	}

	// The first alarm probe checks the saved indexes against the primary
	// members and jobs. A mismatch schedules one checked repair transaction.
	// Never infer a lost job or member from a secondary index.
	bool RestoreIndexes(bool Repair, bool& Changed)
	{
		TMap<FString,TArray<FString>> Members;
		for (const auto& Pair : Live.Values)
		{
			const auto* M=Obj(Live,Pair.Key);
			const auto* D=M ? Obj(*M,TEXT("program")) : nullptr;
			if (!D || Str(*M,TEXT("handle"))!=Pair.Key || Str(*M,TEXT("group")).IsEmpty() ||
				Int(*M,TEXT("sequence"))<1 || Int(*M,TEXT("sequence"))>Int(State,TEXT("sequence")) ||
				Pair.Key!=TEXT("effect_")+LexToString(Int(*M,TEXT("sequence"))))
				return C.Fail(TEXT("invalid_member"));
			const auto* Stack=Obj(*D,TEXT("stacking"));
			if (Stack && Str(*Stack,TEXT("by"))!=TEXT("none")) Members.FindOrAdd(Str(*M,TEXT("group"))).Add(Pair.Key);
		}
		auto Groups=MakeShared<FJsonObject>();
		for (auto& Pair : Members)
		{
			Pair.Value.Sort([this](const FString& A,const FString& B)
				{ return Int(*Obj(Live,A),TEXT("sequence"))<Int(*Obj(Live,B),TEXT("sequence")); });
			Groups->SetObjectField(Pair.Key,GroupRecord(Pair.Value));
		}
		auto Times=MakeShared<FJsonObject>();
		int64 Retry=MAX_int64;
		if (const auto* Jobs=Obj(State,TEXT("queue")))
			for (const auto& Pair : Jobs->Values)
			{
				const auto* Job=Obj(*Jobs,Pair.Key);
				if (!Job) return C.Fail(TEXT("invalid_retry"));
				const auto Status=Str(*Job,TEXT("status"));
				if (Status==TEXT("delivered") || Status==TEXT("discarded")) continue;
				if (!Obj(*Job,TEXT("step")) || !Obj(*Job,TEXT("program")) ||
					Int(*Job,TEXT("sequence"))<1 || Int(*Job,TEXT("sequence"))>Int(State,TEXT("queue_sequence")) ||
					Pair.Key!=TEXT("child_")+LexToString(Int(*Job,TEXT("sequence"))))
					return C.Fail(TEXT("invalid_retry"));
				if (Status!=TEXT("retrying")) continue;
				const int64 Due=Int(*Job,TEXT("retry_at"),-1);
				if (Due<0 || Due>LastMillisecond || Int(*Job,TEXT("attempts"))>=4) return C.Fail(TEXT("invalid_retry"));
				Times->SetNumberField(Pair.Key,Due);
				Retry=FMath::Min(Retry,Due);
			}
		auto Replace=[&](const TCHAR* Key,const FRow& Expected)
		{
			const auto* Saved=Obj(State,Key);
			if (!Saved && Expected->Values.IsEmpty()) return;
			if (Saved && Json(*Saved).Equals(Json(*Expected),ESearchCase::CaseSensitive)) return;
			Changed=true;
			if (Repair) State.SetObjectField(Key,Expected);
		};
		Replace(TEXT("groups"),Groups);
		Replace(TEXT("retry_queue"),Times);
		if (Int(State,TEXT("retry_head"),MAX_int64)!=Retry)
		{
			Changed=true;
			if (Repair)
			{
				if (Retry==MAX_int64) State.RemoveField(TEXT("retry_head"));
				else State.SetNumberField(TEXT("retry_head"),Retry);
			}
		}
		int64 Head;
		if (StaticHead(Head))
		{
			if (Int(State,TEXT("wake_at"),-1)!=Head || State.HasField(TEXT("watches"))) Changed=true;
		}
		else if (State.HasField(TEXT("wake_at")) || WakeChanged()) Changed=true;
		if (Repair) IndexClock();
		return true;
	}

	// Only live reads block a dependent owner. A pinned launch value no longer
	// needs the origin to run, and a replacement generation is a different owner.
	void Propagate(TSet<FString>& Parked) const
	{
		if (Parked.IsEmpty()) return;
		const auto& Owners = Ensure(C.State(TEXT("attributes")),TEXT("owners"));
		TMultiMap<FString,FString> Readers;
		for (const auto& Pair : Live.Values)
		{
			const auto& M = *Pair.Value->AsObject();
			if (M.HasField(TEXT("paused_at"))) continue;
			const auto Target = Str(M,TEXT("owner"));
			auto Link = [&](const FString& Role)
			{
				if (Role.IsEmpty() || Role==TEXT("owner") || Role==TEXT("target")) return;
				const auto Source = RoleID(M,Role);
				const auto* Provider = Obj(Owners,Source);
				if (Provider && Source != Target && BoundGeneration(M,Role) == Int(*Provider,TEXT("generation")))
					Readers.AddUnique(Source, Target);
			};
			TFunction<void(const FJsonObject&)> Scan = [&](const FJsonObject& Node)
			{
				if (Str(Node,TEXT("when")) == TEXT("start")) return;
				Link(Str(Node,TEXT("of")));
				Link(Str(Node,TEXT("there")));
				if (Node.HasField(TEXT("origin_now"))) Link(TEXT("origin"));
				for (const auto& Child : Node.Values)
				{
					if (Child.Key == TEXT("to_start")) continue;
					if (Child.Value->Type == EJson::Object) Scan(*Child.Value->AsObject());
					else if (Child.Value->Type == EJson::Array)
						for (const auto& V : Child.Value->AsArray())
							if (V->Type == EJson::Object) Scan(*V->AsObject());
				}
			};
			if (M.HasField(TEXT("origin")) || M.HasField(TEXT("source")) || M.HasField(TEXT("others"))) Scan(*Obj(M,TEXT("program")));
		}
		auto Frontier = Parked.Array();
		for (int32 I=0; I<Frontier.Num(); ++I)
		{
			const FString Provider = Frontier[I];
			for (auto It = Readers.CreateConstKeyIterator(Provider); It; ++It)
				if (!Parked.Contains(It.Value()))
				{
					Parked.Add(It.Value());
					Frontier.Add(It.Value());
				}
		}
	}

	// Build a group graph from the pinned programs and resolved owner bindings.
	// Caps and attribute formulas can carry a changed value into another input.
	bool Reconcile()
	{
		if (IndexClock()) return true;
		TGuardValue<TSharedRef<FJsonObject>> Saved(C.Output, C.Output);
		const auto IDs = Ordered();
		TMultiMap<FString,FString> Producers;
		TMap<FString,TSet<FString>> Inputs;
		TArray<FString> Groups;
		const auto& Owners = Ensure(C.State(TEXT("attributes")),TEXT("owners"));
		for (const auto& ID : IDs)
		{
			const auto& M = *Obj(Live, ID);
			const auto& D = *Obj(M,TEXT("program"));
			const auto Owner = Str(M,TEXT("owner")), Group = Str(M,TEXT("group"));
			const auto* Target = Obj(Owners,Owner);
			const auto* Readers = Target ? Obj(*Target, TEXT("readers")) : nullptr;
			Producers.Add(Owner+TEXT("/!")+Str(M,TEXT("effect")),Group);
			for (const auto& LabelID : Arr(D, TEXT("labels"))) Producers.Add(Owner + TEXT("/#") + LabelID->AsString(), Group);
			TFunction<void(const FJsonObject&,bool)> Watch = [&](const FJsonObject& Node,bool bNumeric)
			{
				if (Str(Node,TEXT("when")) == TEXT("start")) return;
				const auto Source = RoleID(M,Str(Node,TEXT("of"),TEXT("owner")));
				if (Node.HasField(TEXT("attribute")))
				{
					// Numeric captures use the same source IDs as attribute_amount.
					// Keep even an empty selection live for changes to the base.
					auto& Edges=Inputs.FindOrAdd(Group);
					const auto Field=Source + TEXT("/") + Str(Node,TEXT("attribute"));
					if (bNumeric && Node.HasField(TEXT("only_from")))
					{
						for (const auto& IDValue : Arr(Node,TEXT("only_from")))
							Edges.Add(Field + TEXT("/") + IDValue->AsString());
					}
					else Edges.Add(Field);
				}
				if (Node.HasField(TEXT("label"))) Inputs.FindOrAdd(Group).Add(Source + TEXT("/#") + Str(Node,TEXT("label")));
				if (Node.HasField(TEXT("effect"))) Inputs.FindOrAdd(Group).Add(Source + TEXT("/!") + Str(Node,TEXT("effect")));
				if (const auto* Current = Obj(Node,TEXT("origin_now")))
					for (const auto* Mask : {TEXT("all"),TEXT("any"),TEXT("none")})
						for (const auto& Word : Arr(*Current,Mask))
							Inputs.FindOrAdd(Group).Add(Str(M,TEXT("origin")) + TEXT("/#") + Word->AsString());
				if (const auto* At=Obj(Node,TEXT("at"))) Watch(*At,bNumeric);
				for (const auto* K : {TEXT("not"),TEXT("to_work"),TEXT("to_last")}) if (const auto* Child = Obj(Node,K)) Watch(*Child,false);
				for (const auto* K : {TEXT("all"),TEXT("any")})
					for (const auto& V : Arr(Node,K)) if (V->Type == EJson::Object) Watch(*V->AsObject(),false);
			};
			if (const auto* Needs = Obj(D,TEXT("needs"))) { Inputs.FindOrAdd(Group); Watch(*Needs,false); }
			for (const auto& V : Arr(D,TEXT("while_active")))
			{
				const auto& Part = *V->AsObject();
				if (const auto* Amount = Obj(Part,TEXT("amount"))) Watch(*Amount,true);
				if (const auto* Gate = Obj(Part,TEXT("if"))) { Inputs.FindOrAdd(Group); Watch(*Gate,false); }
				TArray<FString> Work{Str(Part,TEXT("attribute"))};
				for (int32 I = 0; I < Work.Num(); ++I)
				{
					const auto Field=Owner + TEXT("/") + Work[I];
					Producers.Add(Field, Group);
					// Contribute uses this member's handle as the source, including
					// for downstream formula and cap reads of this attribute.
					Producers.Add(Field + TEXT("/") + ID,Group);
					const auto* Children = Readers ? Obj(*Readers, Work[I]) : nullptr;
					if (Children) for (const auto& Pair : Children->Values) Work.AddUnique(Pair.Key);
				}
			}
			if (Inputs.Contains(Group)) Groups.AddUnique(Group);
		}
		TArray<FString> Path;
		TSet<FString> Done;
		TFunction<bool(const FString&)> Visit = [&](const FString& Group)
		{
			if (Done.Contains(Group) || !Inputs.Contains(Group)) return true;
			if (Path.Contains(Group) || Path.Num() >= 32)
			{
				Path.Add(Group);
				EF_LOG(SQLEffects, Warning, TEXT("Live effect dependency cycle or overlong dependency path: %s"), *FString::Join(Path,TEXT(" -> ")));
				return C.Fail(TEXT("effect_dependency_cycle"));
			}
			Path.Add(Group);
			TArray<FString> Before;
			for (const auto& Input : Inputs.FindChecked(Group))
				for (auto It = Producers.CreateConstKeyIterator(Input); It; ++It) Before.AddUnique(It.Value());
			Before.Sort();
			for (const auto& Dependency : Before) if (!Visit(Dependency)) return false;
			Path.Pop(EAllowShrinking::No);
			Done.Add(Group);
			TArray<FString> Leaving;
			for (const auto& ID : IDs)
			{
				const auto* Active = Obj(Live,ID);
				if (!Active || Str(*Active,TEXT("group")) != Group) continue;
				auto& M = Ensure(Live, ID);
				if (Away(Str(M,TEXT("owner")))) continue;
				const auto* Needs = Obj(*Obj(M,TEXT("program")),TEXT("needs"));
				const auto* Work = Needs ? Obj(*Needs,TEXT("to_work")) : nullptr;
				const auto* Last = Needs ? Obj(*Needs,TEXT("to_last")) : nullptr;
				const int32 Stay = Last ? Match(*Last, M) : 1;
				if (Stay == 0 && !Bool(M,TEXT("equipment_grant"))) { Leaving.Add(ID); continue; }
				FList Check;
				const int32 Working = Work ? Match(*Work,M) : 1;
				const bool HasNumbers = Stay == 1 && Working >= 0 && Capture(M,TEXT("while_active"),Check);
				const bool Allowed = Working == 1 && HasNumbers;
				if (Working == 0 && HasNumbers && Needs && Needs->HasField(TEXT("pauses"))) M.SetBoolField(TEXT("partial_hold"),true);
				else M.RemoveField(TEXT("partial_hold"));
				if (Needs && Has(Arr(*Needs,TEXT("pauses")),TEXT("time")))
				{
					const auto* Freezes = Obj(M,TEXT("freezes"));
					const bool AlreadyHeld = Freezes && Freezes->HasField(TEXT("@condition"));
					if (Allowed == AlreadyHeld)
					{
						M.RemoveField(TEXT("inhibited"));
						if (!Pause(M,TEXT("@condition"),!Allowed,false,Str(*Needs,TEXT("back"),TEXT("keep")),false)) return false;
					}
					continue;
				}
				if (Allowed == M.HasField(TEXT("inhibited")))
				{
					if (Allowed) M.RemoveField(TEXT("inhibited")); else M.SetBoolField(TEXT("inhibited"),true);
					M.SetNumberField(TEXT("revision"), Int(M,TEXT("revision")) + 1);
					if (!M.HasField(TEXT("paused_at")) && !M.HasField(TEXT("suppressed")))
					{
						if (!Trigger(Allowed ? TEXT("resumed") : TEXT("held"), M)) return false;
						Event(Allowed ? TEXT("effect_resumed") : TEXT("effect_held"), M, C.Now);
					}
				}
			}
			for (const auto& Key : Leaving) if (!End(Key,C.Now)) return false;
			return Sync(Group);
		};
		for (const auto& Group : Groups) if (!Visit(Group)) return false;
		auto Watched = Watches();
		if (Watched->Values.IsEmpty()) State.RemoveField(TEXT("watches"));
		else State.SetObjectField(TEXT("watches"),Watched);
		return true;
	}

	void Report(const FJsonObject& M)
	{
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("handle"), Str(M, TEXT("handle")));
		C.Output->SetStringField(TEXT("owner"), Str(M, TEXT("owner")));
		C.Output->SetNumberField(TEXT("revision"), Int(M, TEXT("revision")));
		C.Output->SetNumberField(TEXT("stacks"), Int(M, TEXT("stacks")));
		C.Output->SetBoolField(TEXT("selected"), Bool(M,TEXT("selected")));
		C.Output->SetBoolField(TEXT("blocked"), M.HasField(TEXT("blocked")));
		C.Output->SetBoolField(TEXT("paused"), M.HasField(TEXT("paused_at")));
		C.Output->SetBoolField(TEXT("suppressed"), M.HasField(TEXT("suppressed")));
		C.Output->SetNumberField(TEXT("generation"), Int(M,TEXT("generation")));
		if (!C.bResolvedIntent && !C.VisibleQuestions && M.HasField(TEXT("use_occurrence")))
			for (const auto* K : {TEXT("use"),TEXT("use_owner"),TEXT("use_generation"),TEXT("use_version"),TEXT("use_occurrence"),TEXT("use_cancellable")})
				if (M.HasField(K)) C.Output->SetField(K,M.TryGetField(K));
		C.Output->SetNumberField(TEXT("next"), Int(M,TEXT("next"),-1));
		if (M.HasField(TEXT("blocked")))
		{
			C.Output->SetNumberField(TEXT("due"),Int(M,TEXT("blocked")));
			if (M.HasField(TEXT("capture_failures"))) C.Output->SetNumberField(TEXT("capture_failures"),Int(M,TEXT("capture_failures")));
			if (M.HasField(TEXT("capture_retry_at"))) C.Output->SetNumberField(TEXT("retry_at"),Int(M,TEXT("capture_retry_at")));
		}
		C.Output->SetNumberField(TEXT("ordinal"), Int(M,TEXT("ordinal")));
		C.Output->SetNumberField(TEXT("remaining"), M.HasField(TEXT("end")) ? FMath::Max<int64>(0, Int(M, TEXT("end")) - Int(M, TEXT("paused_at"), C.Now)) : -1);
	}
	void Event(const FString& Type, const FJsonObject& M, int64 Due)
	{
		FJsonObject Payload;
		Payload.SetStringField(TEXT("handle"), Str(M, TEXT("handle")));
		Payload.SetStringField(TEXT("effect"), Str(M, TEXT("effect")));
		Payload.SetStringField(TEXT("owner"), Str(M, TEXT("owner")));
		Payload.SetNumberField(TEXT("ordinal"), Int(M, TEXT("ordinal")));
		Payload.SetNumberField(TEXT("revision"), Int(M,TEXT("revision")));
		Payload.SetNumberField(TEXT("generation"), Int(M,TEXT("generation")));
		Payload.SetNumberField(TEXT("due"), Due);
		for (const auto* K : {TEXT("use"),TEXT("use_owner"),TEXT("use_generation"),TEXT("use_version"),TEXT("use_occurrence")})
			if (M.HasField(K)) Payload.SetField(K,M.TryGetField(K));
		C.Emit(Type, Payload);
	}
	bool End(const FString& Key, int64 Due, bool Natural = false, bool Retiring = false)
	{
		auto& M = Ensure(Live, Key);
		const auto Group = Str(M, TEXT("group"));
		if (!Contribute(M, false)) return false;
		const auto* Stack = Obj(*Obj(M,TEXT("program")),TEXT("stacking"));
		const bool Shared = Stack && Str(*Stack,TEXT("by"))!=TEXT("none");
		if (!Retiring)
		{
			bool Survivors = false;
			if (Shared)
				for (const auto& Other : Live.Values)
					if (Other.Key != Key && Str(*Other.Value->AsObject(),TEXT("group")) == Group) { Survivors = true; break; }
			if ((Survivors && !Trigger(TEXT("lost"),M)) || !Trigger(Natural ? TEXT("over") : TEXT("removed"), M) || !Trigger(TEXT("ended"),M)) return false;
		}
		Event(Natural ? TEXT("effect_expired") : Retiring ? TEXT("effect_retired") : TEXT("effect_removed"), M, Due);
		Event(TEXT("effect_ended"), M, Due);
		auto& Controls = Ensure(State,TEXT("controls"));
		for (auto It = Controls.Values.CreateIterator(); It; ++It)
			if (Str(*It.Value()->AsObject(),TEXT("handle")) == Key) It.RemoveCurrent();
		Live.RemoveField(Key);
		return !Shared || Sync(Group);
	}
	bool Expire(const FString& Key, int64 Due)
	{
		const auto& M = *Obj(Live, Key);
		const auto& D = *Obj(M, TEXT("program"));
		const auto* Policy = Obj(D, TEXT("stacking"));
		const auto Kind = Policy ? Str(*Policy, TEXT("at_end"), TEXT("all")) : FString(TEXT("all"));
		if (Kind == TEXT("all")) return End(Key, Due, true);
		const auto Group = Str(M, TEXT("group"));
		const int64 Duration = Millis(D, TEXT("seconds"), TEXT("duration_ms"));
		TArray<FString> Batch;
		for (const auto& ID : Ordered())
		{
			const auto& Other = *Obj(Live, ID);
			if (Str(Other,TEXT("group")) == Group && Int(Other,TEXT("end")) == Due && !Other.HasField(TEXT("paused_at")) && !Other.HasField(TEXT("blocked"))) Batch.Add(ID);
		}
		if (Kind == TEXT("one"))
		{
			const auto Gone = Batch[0];
			Batch.RemoveAt(0);
			if (!End(Gone, Due, true)) return false;
		}
		for (const auto& ID : Batch)
		{
			auto& Survivor = Ensure(Live, ID);
			if (Due > LastMillisecond - FMath::Max(Duration,Int(Survivor,TEXT("period")))) return C.Fail(TEXT("clock_overflow"));
			Survivor.SetNumberField(TEXT("end"), Due + Duration);
			if (Survivor.HasField(TEXT("next"))) Survivor.SetNumberField(TEXT("next"), Due + Int(Survivor,TEXT("period")));
			Survivor.SetNumberField(TEXT("revision"), Int(Survivor,TEXT("revision")) + 1);
			Event(TEXT("effect_renewed"), Survivor, Due);
		}
		return true;
	}

	// Freeze and suppression are independent. Only the final freeze release
	// shifts the clock, even when a connection and a cutscene overlap.
	bool Pause(FJsonObject& M, const FString& Reason, bool Stop, bool Ticks, const FString& Resume, bool Scheduled)
	{
		const bool PreviouslyHeld = !Eligible(M) || M.HasField(TEXT("suppressed"));
		auto& Freezes = Ensure(M,TEXT("freezes"));
		auto& Silences = Ensure(M,TEXT("silences"));
		const bool Present = Freezes.HasField(Reason) || Silences.HasField(Reason);
		if (Stop == Present)
		{
			if (!Scheduled) return C.Fail(Stop ? TEXT("already_stopped") : TEXT("wrong_reason"));
			Event(TEXT("effect_control_skipped"), M, C.Now);
			return true;
		}
		if (Stop)
		{
			if (Ticks)
			{
				Silences.SetBoolField(Reason,true);
				M.SetBoolField(TEXT("suppressed"),true);
			}
			else
			{
				Freezes.SetBoolField(Reason,true);
				if (!M.HasField(TEXT("paused_at"))) M.SetNumberField(TEXT("paused_at"),C.Now);
			}
		}
		else
		{
			Silences.RemoveField(Reason);
			Freezes.RemoveField(Reason);
			if (!Silences.Values.Num()) M.RemoveField(TEXT("suppressed"));
			if (!Freezes.Values.Num() && M.HasField(TEXT("paused_at")))
			{
				const int64 Gap = C.Now - Int(M,TEXT("paused_at"));
				if (Gap < 0) return C.Fail(TEXT("stale_clock"));
				for (auto Field : {TEXT("next"),TEXT("end"),TEXT("blocked"),TEXT("capture_retry_at")})
				{
					if (!M.HasField(Field)) continue;
					if (Gap > LastMillisecond - Int(M,Field)) return C.Fail(TEXT("clock_overflow"));
					M.SetNumberField(Field,Int(M,Field)+Gap);
				}
				M.RemoveField(TEXT("paused_at"));
			}
		}
		M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
		const bool Held = !Eligible(M) || M.HasField(TEXT("suppressed"));
		if (PreviouslyHeld == Held) return true;
		if (!Held && M.HasField(TEXT("period")) && Resume != TEXT("keep"))
		{
			const int64 Delay = Resume == TEXT("tick") ? 0 : Int(M,TEXT("period"));
			if (C.Now > LastMillisecond-Delay) return C.Fail(TEXT("clock_overflow"));
			M.SetNumberField(TEXT("next"),C.Now+Delay);
			M.RemoveField(TEXT("blocked"));
		}
		if (!Trigger(Held ? TEXT("held") : TEXT("resumed"),M)) return false;
		Event(Held ? TEXT("effect_held") : TEXT("effect_resumed"),M,C.Now);
		return true;
	}

	bool Control(const FJsonObject& Step)
	{
		const FString Key = Str(Step,TEXT("handle")), Action = Str(Step,TEXT("action"));
		const auto* Target = Obj(Live,Key);
		if (!Target || Int(*Target,TEXT("generation")) != Int(Step,TEXT("generation"))) return true;
		const FString Group = Str(*Target,TEXT("group"));
		if (Action == TEXT("refresh"))
		{
			const auto& D = *Obj(*Target,TEXT("program"));
			const auto* Stack = Obj(D,TEXT("stacking"));
			const bool Shared = Stack && Str(*Stack,TEXT("time")) != TEXT("each");
			const int64 Duration = Millis(D,TEXT("seconds"),TEXT("duration_ms"));
			for (const auto& ID : Ordered())
			{
				auto& M = Ensure(Live,ID);
				if (ID != Key && (!Shared || Str(M,TEXT("group")) != Group)) continue;
				const int64 Base = Int(M,TEXT("paused_at"),C.Now);
				if (Base > LastMillisecond - FMath::Max(Duration,Int(M,TEXT("period")))) return C.Fail(TEXT("clock_overflow"));
				M.SetNumberField(TEXT("end"),Base+Duration);
				if (Stack && Str(*Stack,TEXT("rhythm")) == TEXT("restart") && M.HasField(TEXT("period")))
					M.SetNumberField(TEXT("next"),Base+Int(M,TEXT("period")));
				M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
				Event(TEXT("effect_refreshed"),M,C.Now);
			}
			return true;
		}
		if (!Pause(Ensure(Live,Key), Str(Step,TEXT("reason")), Action != TEXT("resume"), Action == TEXT("suppress"),
			Str(Step,TEXT("resume"),TEXT("keep")), true)) return false;
		return Sync(Group);
	}

	int64 Deadline(const TArray<FString>& Keys, TSet<FString>& Parked, bool Probe)
	{
		int64 Due = MAX_int64;
		for (const auto& Key : Keys)
		{
			auto& M = Ensure(Live,Key);
			if (!M.HasField(TEXT("blocked")) || M.HasField(TEXT("paused_at"))) continue;
			if (M.HasField(TEXT("capture_retry_at")))
			{
				const int64 RetryAt = Int(M,TEXT("capture_retry_at"));
				if (!Probe || RetryAt>C.Now)
				{
					if (!Probe) Due=FMath::Min(Due,RetryAt);
					Parked.Add(Str(M,TEXT("owner")));
					continue;
				}
				M.RemoveField(TEXT("capture_retry_at"));
				Event(TEXT("effect_capture_due"),M,Int(M,TEXT("blocked")));
			}
			FList Entries;
			if (Probe && (!TickEnabled(M) || Capture(M,TEXT("on_tick"),Entries)))
				M.RemoveField(TEXT("blocked"));
			else Parked.Add(Str(M,TEXT("owner")));
		}
		Propagate(Parked);
		for (const auto& Key : Keys)
		{
			const auto& M = *Obj(Live,Key);
			if (M.HasField(TEXT("paused_at")) || Parked.Contains(Str(M,TEXT("owner")))) continue;
			Due = FMath::Min(Due,FMath::Min(Int(M,TEXT("next"),MAX_int64),Int(M,TEXT("end"),MAX_int64)));
		}
		if (const auto* Controls = Obj(State,TEXT("controls")))
			for (const auto& Pair : Controls->Values)
			{
				const auto& Step = *Pair.Value->AsObject();
				if (Obj(Live,Str(Step,TEXT("handle"))) && !Parked.Contains(Str(Step,TEXT("owner"))))
					Due = FMath::Min(Due,Int(Step,TEXT("due")));
			}
		return Due;
	}

	bool Advance(int32 Limit, bool Admission = false)
	{
		const auto Head = Int(State,TEXT("wake_at"),0);
		if (Head < 0 || Head > C.Now) return true;
		int32 Iteration = 0;
		for (;;)
		{
			if (!Reconcile()) return false;
			const auto Keys = Ordered();
			TSet<FString> Parked;
			const int64 Due = Deadline(Keys,Parked,true);
			if (Due > C.Now || Due == MAX_int64) return true;
			// Leave room for the caller's own entries. A large backlog belongs to
			// standalone alarm transactions, never a partially admitted plan.
			if (Iteration >= Limit || (Admission && Iteration && C.Events.Num() >= 96))
			{
				C.Output->SetBoolField(TEXT("more"), true);
				return true;
			}
			TGuardValue<int64> LogicalTime(C.Now,Due);
			auto& Controls = Ensure(State,TEXT("controls"));
			TArray<FString> Batch;
			for (const auto& Pair : Controls.Values)
			{
				const auto& Step = *Pair.Value->AsObject();
				if (Int(Step,TEXT("due")) == Due && !Parked.Contains(Str(Step,TEXT("owner")))) Batch.Add(Pair.Key);
			}
			Batch.Sort([&](const FString& L,const FString& R){ return Int(*Obj(Controls,L),TEXT("order")) < Int(*Obj(Controls,R),TEXT("order")); });
			for (const auto& Key : Batch)
			{
				if (!Control(*Obj(Controls,Key))) return false;
				Controls.RemoveField(Key);
			}
			if (Batch.Num() && !Reconcile()) return false;
			bool Progress = !Batch.IsEmpty();
			bool Expired = false;
			for (const auto& Key : Keys)
			{
				if (!Obj(Live, Key)) continue;
				const auto& M = *Obj(Live, Key);
				if (!Parked.Contains(Str(M,TEXT("owner"))) && !M.HasField(TEXT("paused_at")) && !M.HasField(TEXT("blocked")) && Int(M, TEXT("end"), -1) == Due &&
					Str(*Obj(M, TEXT("program")), TEXT("final_tick")) != TEXT("tick_first"))
				{
					if (!Expire(Key, Due)) return false;
					Expired = true;
				}
			}
			if (Expired && !Reconcile()) return false;
			// All inputs at this instant are captured against the same post-expiry state.
			struct FExecution { FRow Member; FList Hits; };
			TArray<FExecution> Executions;
			TMap<FString,FList> Captures;
			TSet<FString> NewlyParked;
			for (const auto& Key : Keys)
			{
				const auto* M = Obj(Live,Key);
				if (!M || !TickEnabled(*M) ||
					Int(*M,TEXT("next"),-1) != Due || Parked.Contains(Str(*M,TEXT("owner")))) continue;
				if (!Capture(*M,TEXT("on_tick"),Captures.Add(Key)))
				{
					Ensure(Live,Key).SetNumberField(TEXT("blocked"),Due);
					NewlyParked.Add(Str(*M,TEXT("owner")));
					Event(TEXT("effect_waiting"),*M,Due);
				}
			}
			// Collect every missing input for one owner at this timestamp.
			Parked.Append(MoveTemp(NewlyParked));
			// A later member can park a provider already read by an earlier
			// member at this same instant. Publish none of those captures.
			Propagate(Parked);
			for (const auto& Key : Keys)
			{
				if (!Obj(Live, Key)) continue;
				auto& M = Ensure(Live, Key);
				if (Parked.Contains(Str(M,TEXT("owner"))) || M.HasField(TEXT("paused_at")) || M.HasField(TEXT("blocked")) || Int(M, TEXT("next"), -1) != Due) continue;
				if (TickEnabled(M))
				{
					auto& Entries = Captures.FindChecked(Key);
					auto Captured = Arr(*Obj(M,TEXT("program")),TEXT("shows")).IsEmpty() ? Live.TryGetField(Key)->AsObject().ToSharedRef() : Clone(M);
					Executions.Add(FExecution{Captured,MoveTemp(Entries)});
					if (!Trigger(TEXT("ticked"),M,true)) return false;
					Event(TEXT("effect_tick"), M, Due);
				}
				else Event(TEXT("effect_tick_skipped"), M, Due);
				Progress = true;
				if (Due > LastMillisecond - Int(M,TEXT("period"))) return C.Fail(TEXT("clock_overflow"));
				M.RemoveField(TEXT("tick_calculated"));
				M.RemoveField(TEXT("capture_failures"));
				M.RemoveField(TEXT("capture_reason"));
				M.SetNumberField(TEXT("ordinal"), Int(M, TEXT("ordinal")) + 1);
				M.SetNumberField(TEXT("next"), Due + Int(M, TEXT("period")));
			}
			for (const auto& BatchEntries : Executions) if (!Execute(*BatchEntries.Member,BatchEntries.Hits,true)) return false;
			for (const auto& Key : Keys)
			{
				if (const auto* M = Obj(Live, Key); M && !Parked.Contains(Str(*M,TEXT("owner"))) && !M->HasField(TEXT("paused_at")) &&
					!M->HasField(TEXT("blocked")) && Int(*M, TEXT("end"), -1) == Due)
				{
					if (!Expire(Key,Due)) return false;
					Expired = true;
				}
			}
			if (Progress || Expired) ++Iteration;
		}
	}
	bool Barrier(const FJsonObject* Admission = nullptr, const FJsonObject* Action = nullptr)
	{
		const bool Durable = C.ExtraWrites != nullptr;
		if (!Advance(64,Durable)) return false;
		if (Admission && Durable && State.HasField(TEXT("watches")))
		{
			TSet<FString> Parked;
			Deadline(Ordered(),Parked,false);
			if (HasParkedRole(*Admission,Parked)) return C.Fail(TEXT("alarm_first"));
			if (Action && !Parked.IsEmpty())
				for (const auto& Step : Arr(*Action,TEXT("effects")))
					if (Step->Type==EJson::Object && HasParkedRole(*Step->AsObject(),Parked))
						return C.Fail(TEXT("alarm_first"));
		}
		return !Bool(*C.Output, TEXT("more")) || C.Fail(Durable ? TEXT("alarm_first") : TEXT("pending_ticks"));
	}
	bool Apply(const FJsonObject& A, bool Migrating = false, const FJsonObject* Chain = nullptr, const FJsonObject* Activation = nullptr)
	{
		const FString Name = Str(A, TEXT("effect")), Owner = Str(A, TEXT("owner"));
		if (Away(Owner)) return C.Fail(TEXT("owner_away"));
		if (!Id(Owner) || !Id(Name) || !OtherRoles(A) || !OptionalIds(A, {TEXT("origin"), TEXT("source"), TEXT("grant")})
			|| !OptionalFields(A, EJson::Object, {TEXT("inputs")}) || !OptionalIntegers(A,{TEXT("seed")},MIN_int32,MAX_int32) || !OptionalFields(A, EJson::Number, {TEXT("level"), TEXT("copies"), TEXT("strength")}))
			return C.Fail(TEXT("invalid_effect"));
		if (const auto* Bindings = Chain ? Obj(*Chain,TEXT("role_generations")) : nullptr)
			for (const auto& Pair : Bindings->Values)
			{
				const auto* Bound = Obj(Ensure(C.State(TEXT("attributes")),TEXT("owners")),RoleID(A,Pair.Key));
				if ((Bound ? Int(*Bound,TEXT("generation")) : 0) != Int(*Bindings,Pair.Key)) return C.Fail(TEXT("stale_owner"));
			}
		const auto* Frozen = Chain ? Obj(*Chain,TEXT("program")) : nullptr;
		const auto* Catalog = Frozen ? Frozen : Migrating ? nullptr : Obj(Ensure(State, TEXT("catalog")), Name);
		const bool EquipmentGrant = C.Caller == TEXT("items") && A.HasField(TEXT("grant"));
		if (!Catalog && (EquipmentGrant || (!A.HasField(TEXT("on_tick")) && !A.HasField(TEXT("while_active")) &&
			!A.HasField(TEXT("labels")) && !A.HasField(TEXT("alters")) && !A.HasField(TEXT("lifetime")) && !A.HasField(TEXT("duration_ms")) && !A.HasField(TEXT("seconds")))))
			return C.Fail(TEXT("unknown_effect"));
		const auto& D = Catalog ? *Catalog : A;
		auto Pinned = Program(D);
		if (!Validate(C,D)) return false;
		// Validate launch evidence before any refresh or replacement. An
		// expired stack can otherwise bypass the check or change its own inputs.
		TSharedPtr<FJsonObject> Launch;
		if (A.HasField(TEXT("calculated")) || D.HasField(TEXT("calculates")))
		{
			for (const auto& V : Arr(D,TEXT("calculates")))
				if (!Catalog && Str(*V->AsObject(),TEXT("when"))!=TEXT("tick")) return C.Fail(TEXT("catalog_required"));
			Launch=Clone(A);
			Launch->RemoveField(TEXT("calculated"));
			if (!BindCalculations(A,D,*Launch,false)) return false;
		}
		if (RequiresSeed(D) && (!A.HasField(TEXT("seed")) || C.bLiveQuestion)) return C.Fail(TEXT("missing_seed"));
		for (const auto& V : Arr(D,TEXT("starts")))
			if (!Obj(Ensure(State,TEXT("catalog")), Str(*V->AsObject(),TEXT("effect")))) return C.Fail(TEXT("missing_child"));
		const int64 Duration = Millis(D, TEXT("seconds"), TEXT("duration_ms")), Period = Millis(D, TEXT("period"), TEXT("period_ms"));
		const bool Instant = Str(D, TEXT("lifetime"), Duration ? TEXT("timed") : TEXT("instant")) == TEXT("instant");
		if (C.Now > LastMillisecond - FMath::Max(Duration, Period)) return C.Fail(TEXT("clock_overflow"));
		const auto* Policy = Obj(D, TEXT("stacking"));
		const auto By = Policy ? Str(*Policy, TEXT("by"), TEXT("target")) : FString(TEXT("none"));
		if (EquipmentGrant && !SupportsItemGrant(D)) return C.Fail(TEXT("incompatible_grant"));
		const auto* AttrOwner = Obj(Ensure(C.State(TEXT("attributes")), TEXT("owners")), Owner);
		const int64 Generation = AttrOwner ? Int(*AttrOwner, TEXT("generation")) : 0;
		if (A.HasField(TEXT("generation")) && Int(A, TEXT("generation"), -1) != Generation) return C.Fail(TEXT("stale_owner"));
		const int64 NumberID = Int(State, TEXT("sequence")) + 1;
		const FString Handle = FString::Printf(TEXT("effect_%lld"), NumberID);
		FString Group = Owner + TEXT("/") + FString::Printf(TEXT("%lld"), Generation) + TEXT("/") + Name;
		if (By == TEXT("none")) Group += TEXT("/") + Handle;
		if (By == TEXT("origin"))
		{
			if (!Id(Str(A, TEXT("origin")))) return C.Fail(TEXT("missing_origin"));
			Group += TEXT("/") + Str(A, TEXT("origin"));
		}
		if (Policy && Str(*Policy, TEXT("numbers")) == TEXT("strongest") && !A.HasTypedField<EJson::Number>(TEXT("strength"))) return C.Fail(TEXT("missing_strength"));
		if (By == TEXT("source"))
		{
			if (!Id(Str(A, TEXT("source")))) return C.Fail(TEXT("missing_source"));
			Group += TEXT("/") + C.Caller + TEXT("/") + Str(A, TEXT("source")) + TEXT("/") + Str(A, TEXT("grant"));
		}
		auto Candidate = Clone(A);
		Candidate->SetObjectField(TEXT("program"), Pinned);
		Candidate->SetStringField(TEXT("group"), Group);
		FList OriginLabels;
		TSet<FString> Captured;
		if (A.HasField(TEXT("origin")))
			for (const auto& ID : Ordered())
			{
				const auto& Actor = *Obj(Live,ID);
				if (!FamilyActive(Actor,TEXT("labels")) || Str(Actor,TEXT("owner"))!=Str(A,TEXT("origin"))) continue;
				for (const auto& V : Arr(*Obj(Actor,TEXT("program")),TEXT("labels")))
					if (!Captured.Contains(V->AsString())) { OriginLabels.Add(V); Captured.Add(V->AsString()); }
			}
		Candidate->SetArrayField(TEXT("origin_labels"),OriginLabels);
		if (!Migrating && !Admit(*Candidate)) return false;
		if (!Migrating)
			if (const auto* Conditions = Obj(D,TEXT("needs")); Conditions && Num(*Conditions,TEXT("chance"),1)<1)
			{
				if (C.bLiveQuestion || !A.HasField(TEXT("seed"))) return C.Fail(TEXT("missing_seed"));
				const auto Stream = TEXT("effect_chance_v1|")+LexToString(Int(A,TEXT("seed")))+TEXT("|")+Name+TEXT("|")+Owner+TEXT("|")+Handle;
				if (double(World::Draw(Stream,MAX_uint32))/double(MAX_uint32) >= Num(*Conditions,TEXT("chance"))) return C.Fail(TEXT("chance"));
			}
		auto Existing = By == TEXT("none") ? TArray<FString>() : Ordered(Owner,Group);
		bool Refresh = false, Overflow = false;
		const bool FirstAdmission = Existing.IsEmpty();
		if (Migrating && (!Existing.IsEmpty() || Instant || !OptionalIntegers(A,{TEXT("ordinal"),TEXT("remaining"),TEXT("next_in_ms")},0) ||
			(Duration && (!A.HasField(TEXT("remaining")) || Int(A,TEXT("remaining")) > Duration)) ||
			(Period && (!A.HasField(TEXT("next_in_ms")) || Int(A,TEXT("next_in_ms")) > Period)))) return C.Fail(TEXT("invalid_migration"));
		if (Policy && !Existing.IsEmpty())
		{
			const auto& Old = *Obj(Live, Existing[0]);
			if (!Json(*Program(*Obj(Old, TEXT("program")))).Equals(Json(*Pinned), ESearchCase::CaseSensitive)) return C.Fail(TEXT("program_conflict"));
			if (Str(*Policy, TEXT("numbers")) == TEXT("equal") || Bool(*Policy, TEXT("only_equal")))
			{
				for (const auto* K : {TEXT("level"), TEXT("copies")}) if (Num(A, K, 1) != Num(Old, K, 1)) return C.Fail(TEXT("different"));
				for (const auto* K : {TEXT("origin"), TEXT("source"), TEXT("grant")}) if (Str(A, K) != Str(Old, K)) return C.Fail(TEXT("different"));
				const auto* Values = Obj(A, TEXT("inputs"));
				const auto* Prior = Obj(Old, TEXT("inputs"));
				if ((Values != nullptr) != (Prior != nullptr) || (Values && !Json(*Values).Equals(Json(*Prior), ESearchCase::CaseSensitive))) return C.Fail(TEXT("different"));
			}
			if (Existing.Num() >= Int(*Policy, TEXT("max"), 1))
			{
				// A full group must never refresh another grant's handle or
				// evict an equipped contributor behind the inventory's back.
				if (EquipmentGrant || Existing.ContainsByPredicate([&](const FString& ID)
					{ return Bool(*Obj(Live,ID),TEXT("equipment_grant")); })) return C.Fail(TEXT("stack_full"));
				Overflow = true;
				const auto Full = Str(*Policy, TEXT("full"), Str(*Policy, TEXT("time")) == TEXT("each") ? TEXT("replace") : TEXT("refresh"));
				if (Full == TEXT("clear"))
				{
					if (Bool(*Obj(Old, TEXT("program")), TEXT("protected")) || EquipmentGrant) return C.Fail(TEXT("protected"));
					auto OldCopy = Clone(Old);
					for (const auto& ID : Existing) if (!End(ID, C.Now)) return false;
					if (!Trigger(TEXT("full"),*OldCopy) || !Reconcile()) return false;
					C.Output = MakeShared<FJsonObject>();
					C.Output->SetStringField(TEXT("status"), TEXT("cleared"));
					return true;
				}
				if (Full == TEXT("replace"))
				{
					if (Bool(*Obj(Old, TEXT("program")), TEXT("protected"))) return C.Fail(TEXT("protected"));
					if (!End(Existing[0], C.Now)) return false;
					Existing.RemoveAt(0);
				}
				else if (Full == TEXT("refresh") && Str(*Policy, TEXT("time")) != TEXT("each")) Refresh = true;
				else return C.Fail(TEXT("stack_full"));
			}
			if (Str(*Policy, TEXT("time")) != TEXT("each"))
			{
				for (const auto& ID : Existing)
				{
					auto& M = Ensure(Live, ID);
					const int64 Base = Int(M, TEXT("paused_at"), C.Now);
					const auto Again = Str(*Policy, TEXT("again"), TEXT("restart"));
					if (Duration && Again == TEXT("extend"))
					{
						const int64 Cap = Millis(*Policy, TEXT("extend_to"), TEXT("extend_to_ms"));
						if (Cap < Duration) return C.Fail(TEXT("invalid_extension"));
						M.SetNumberField(TEXT("end"), FMath::Min(Base + Cap, Int(M, TEXT("end")) + Duration));
					}
					else if (Duration && Again != TEXT("keep"))
					{
						const int64 Deadline = Str(*Policy, TEXT("numbers")) == TEXT("strongest") ? FMath::Max(Int(M,TEXT("end")), Base + Duration) : Base + Duration;
						M.SetNumberField(TEXT("end"), Deadline);
					}
					if (Period && Str(*Policy, TEXT("rhythm")) == TEXT("restart")) M.SetNumberField(TEXT("next"), Base + Period);
					M.SetNumberField(TEXT("revision"), Int(M, TEXT("revision")) + 1);
				}
			}
		}
		if (Refresh)
		{
			auto Retained = Clone(*Obj(Live, Existing.Last()));
			const auto& Prior = *Retained;
			if (!Trigger(TEXT("full"),Prior)) return false;
			Report(Prior);
			Event(TEXT("effect_refreshed"), Prior, C.Now);
			return Reconcile();
		}

		State.SetNumberField(TEXT("sequence"), NumberID);
		auto M = MakeShared<FJsonObject>();
		M->SetStringField(TEXT("effect"), Name);
		if (Chain)
		{
			M->SetStringField(TEXT("chain"),Str(*Chain,TEXT("chain")));
			if (const auto* Snapshots=Obj(*Chain,TEXT("snapshots"))) M->SetObjectField(TEXT("snapshots"),Clone(*Snapshots));
			M->SetNumberField(TEXT("depth"),Int(*Chain,TEXT("depth")));
		}
		M->SetArrayField(TEXT("origin_labels"),OriginLabels);
		if (EquipmentGrant) M->SetBoolField(TEXT("equipment_grant"), true);
		M->SetStringField(TEXT("handle"), Handle);
		M->SetStringField(TEXT("owner"), Owner);
		M->SetStringField(TEXT("group"), Group);
		M->SetStringField(TEXT("cue_group"), Existing.IsEmpty() ? Handle :
			Str(*Obj(Live,Existing[0]),TEXT("cue_group"),Existing[0]));
		M->SetNumberField(TEXT("sequence"), NumberID);
		M->SetNumberField(TEXT("revision"), 1);
		if (Generation) M->SetNumberField(TEXT("generation"), Generation);
		if (Activation && !EquipmentGrant)
		{
			M->SetStringField(TEXT("use_owner"),Str(*Activation,TEXT("owner")));
			M->SetNumberField(TEXT("use_generation"),Int(*Activation,TEXT("generation")));
			M->SetNumberField(TEXT("use_version"),Int(*Activation,TEXT("version")));
			M->SetNumberField(TEXT("use_occurrence"),Int(*Activation,TEXT("occurrence")));
			if (Bool(*Activation,TEXT("cancellable"))) M->SetBoolField(TEXT("use_cancellable"),true);
		}
		for (const auto& K : {TEXT("inputs"), TEXT("origin"), TEXT("source"), TEXT("grant"), TEXT("level"), TEXT("strength"), TEXT("copies"),TEXT("seed"),TEXT("use"),TEXT("source_kind"),TEXT("others")})
			if (A.HasField(K)) M->SetField(K, A.TryGetField(K));
		M->SetObjectField(TEXT("program"), Pinned);
		M->SetBoolField(TEXT("follows"),Follows(D));
		if (A.HasField(TEXT("seed"))) M->SetNumberField(TEXT("random_version"),1);
		if (Launch && Launch->HasField(TEXT("calculated"))) M->SetField(TEXT("calculated"),Launch->TryGetField(TEXT("calculated")));
		if (!Pin(*M) || (!Migrating && !Cleanse(*M))) return false;
		if (const auto* Needs = Obj(D,TEXT("needs")))
		{
			if (const auto* Work = Obj(*Needs,TEXT("to_work")))
			{
				const int32 Working = Match(*Work,*M);
				if (Working != 1) M->SetBoolField(TEXT("inhibited"),true);
				FList Check;
				if (Working == 0 && Needs->HasField(TEXT("pauses")) && Capture(*M,TEXT("while_active"),Check))
					M->SetBoolField(TEXT("partial_hold"),true);
			}
			if (const auto* Last = Obj(*Needs,TEXT("to_last")); Last && Match(*Last,*M) != 1) return C.Fail(TEXT("not_now"));
		}
		if (Duration) M->SetNumberField(TEXT("end"), C.Now + Duration);
		if (Period) { M->SetNumberField(TEXT("period"), Period); M->SetNumberField(TEXT("next"), C.Now + Period); }
		if (Migrating)
		{
			M->SetNumberField(TEXT("ordinal"),Int(A,TEXT("ordinal")));
			if (Duration) M->SetNumberField(TEXT("end"),C.Now + Int(A,TEXT("remaining")));
			if (Period) M->SetNumberField(TEXT("next"), C.Now + Int(A,TEXT("next_in_ms")));
		}
		if (!Existing.IsEmpty() && Policy)
		{
			const auto& First = *Obj(Live, Existing[0]);
			if (Duration && Str(*Policy, TEXT("time")) != TEXT("each")) M->SetNumberField(TEXT("end"), Int(First, TEXT("end")));
			if (Period && Str(*Policy, TEXT("rhythm")) != TEXT("own")) M->SetNumberField(TEXT("next"), Int(First, TEXT("next")));
		}
		if (!Instant)
		{
			Live.SetObjectField(Handle, M);
			if (!Sync(Group)) return false;
		}
		if (!Migrating && (!Trigger(TEXT("applied"), *M) || !Trigger(FirstAdmission ? TEXT("first") : TEXT("stacked"), *M) || (Overflow && !Trigger(TEXT("full"), *M)))) return false;
		if (!Migrating && FamilyActive(*M,TEXT("ticks")) && (Instant || Bool(D, TEXT("at_once"))))
		{
			TGuardValue<bool> IsInitial(Immediate,true);
			FList Entries;
			if (!Capture(*M, TEXT("on_tick"), Entries)) return C.Fail(TEXT("missing_number"));
			if (!Execute(*M,Entries,false)) return false;
			if (!Trigger(TEXT("ticked"),*M)) return false;
		}
		if (!Reconcile()) return false;
		Report(*M);
		Event(Migrating ? TEXT("effect_restored") : TEXT("effect_applied"), *M, C.Now);
		return true;
	}
};

// Unresolved payloads live outside the owner and the alarm. The public query
// returns status and revision only. Migration is an explicit trusted host input.
static bool Recovery(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	const auto ID = Str(A,TEXT("recovery")), Owner = Str(A,TEXT("owner"));
	if (!Id(ID) || !Id(Owner)) return C.Fail(TEXT("invalid_recovery"));
	auto& Rows = Ensure(E.State,TEXT("unresolved"));
	const auto* Current = Obj(Rows, ID);
	auto Project = [&]()
	{
		const auto& R = *Obj(Rows,ID);
		C.Output = MakeShared<FJsonObject>();
		for (const auto* Field : {TEXT("recovery"),TEXT("status"),TEXT("revision"),TEXT("handle"),TEXT("generation"),TEXT("ordinal")})
			if (R.HasField(Field)) C.Output->SetField(Field,R.TryGetField(Field));
	};
	const bool Import = C.Operation == TEXT("effect_import");
	if (Import || C.Operation == TEXT("effect_suspend"))
	{
		if (Current) return C.Fail(TEXT("duplicate_recovery"));
		if (!OptionalIds(A,{TEXT("delivery"),TEXT("provider")}) || !OptionalIntegers(A,{TEXT("version"),TEXT("generation")},1) ||
			!OptionalFields(A,EJson::String,{TEXT("payload")})) return C.Fail(TEXT("invalid_recovery"));
		auto Record = MakeShared<FJsonObject>();
		Record->SetStringField(TEXT("recovery"),ID);
		Record->SetStringField(TEXT("owner"),Owner);
		Record->SetStringField(TEXT("issuer"), C.Issuer);
		Record->SetStringField(TEXT("status"),A.HasField(TEXT("delivery")) ? TEXT("pending") : TEXT("suspended"));
		Record->SetNumberField(TEXT("revision"),1);
		Record->SetNumberField(TEXT("frozen"),C.Now);
		for (const auto* Field : {TEXT("delivery"),TEXT("provider"),TEXT("payload"),TEXT("version")}) if (A.HasField(Field)) Record->SetField(Field,A.TryGetField(Field));
		if (Import)
		{
			if (!A.HasField(TEXT("generation")) || !A.HasField(TEXT("version")) || Str(A,TEXT("payload")).IsEmpty()) return C.Fail(TEXT("invalid_recovery"));
			Record->SetNumberField(TEXT("generation"), Int(A,TEXT("generation")));
		}
		else
		{
			const auto Handle = Str(A,TEXT("handle"));
			const auto* M = Obj(E.Live,Handle);
			if (!M || Str(*M,TEXT("owner")) != Owner || Int(*M,TEXT("revision")) != Int(A,TEXT("revision")) ||
				(A.HasField(TEXT("generation")) && Int(*M,TEXT("generation")) != Int(A,TEXT("generation")))) return C.Fail(TEXT("changed_already"));
			if (Bool(*M,TEXT("equipment_grant"))) return C.Fail(TEXT("active_item_grants"));
			if (A.HasField(TEXT("delivery")) && (!M->HasField(TEXT("next")) || Int(*M,TEXT("next")) > C.Now || M->HasField(TEXT("paused_at"))))
				return C.Fail(TEXT("invalid_delivery"));
			Record->SetStringField(TEXT("handle"),Handle);
			Record->SetNumberField(TEXT("generation"),Int(*M,TEXT("generation")));
			Record->SetNumberField(TEXT("ordinal"),Int(*M,TEXT("ordinal")));
			Record->SetObjectField(TEXT("member"),Clone(*M));
			const FString Group = Str(*M,TEXT("group"));
			if (!E.Contribute(Ensure(E.Live,Handle),false)) return false;
			E.Live.RemoveField(Handle);
			if (!E.Sync(Group) || !E.Reconcile()) return false;
		}
		Rows.SetObjectField(ID,Record);
		Project();
		C.Emit(TEXT("effect_suspended"),*C.Output);
		return true;
	}
	if (!Current || Str(*Current,TEXT("owner")) != Owner || Str(*Current,TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("unknown_recovery"));
	if (C.Operation == TEXT("effect_unresolved")) { Project(); return true; }
	auto& Record = Ensure(Rows,ID);
	if (Int(A,TEXT("revision")) != Int(Record,TEXT("revision"))) return C.Fail(TEXT("stale_recovery"));
	const auto Status = Str(Record,TEXT("status"));
	if (Status == TEXT("recovered") || Status == TEXT("discarded")) return C.Fail(TEXT("settled"));
	const auto* Member = Obj(Record,TEXT("member"));
	FString Next;
	if (C.Operation == TEXT("effect_reconcile"))
	{
		if (Status != TEXT("pending") || Str(A,TEXT("delivery")) != Str(Record,TEXT("delivery")) || !A.HasTypedField<EJson::Boolean>(TEXT("applied"))) return C.Fail(TEXT("invalid_delivery"));
		Record.SetBoolField(TEXT("applied"),Bool(A,TEXT("applied")));
		// An imported opaque operation confirmed as performed has no safe
		// replay. An existing member can resume after its confirmed ordinal.
		Next = !Member && Bool(A,TEXT("applied")) ? TEXT("recovered") : TEXT("confirmed");
	}
	else if (Status == TEXT("pending")) return C.Fail(TEXT("outcome_unknown"));
	else if (C.Operation == TEXT("effect_discard"))
	{
		if (!Id(Str(A,TEXT("reason")))) return C.Fail(TEXT("invalid_reason"));
		Record.SetStringField(TEXT("reason"),Str(A,TEXT("reason")));
		Next = TEXT("discarded");
	}
	else
	{
		const auto* Target = Obj(Ensure(C.State(TEXT("attributes")),TEXT("owners")), Owner);
		if ((Target ? Int(*Target,TEXT("generation")) : 0) != Int(Record,TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
		if (Member)
		{
			const auto Handle = Str(*Member,TEXT("handle")), Group = Str(*Member,TEXT("group"));
			if (E.Live.HasField(Handle)) return C.Fail(TEXT("duplicate_member"));
			const auto& D = *Obj(*Member,TEXT("program"));
			if (!Validate(C,D)) return false;
			const auto* Policy = Obj(D,TEXT("stacking"));
			int32 Count = 0;
			for (const auto& Pair : E.Live.Values)
			{
				const auto& Other = *Pair.Value->AsObject();
				if (Str(Other,TEXT("group")) != Group) continue;
				if (!Policy || Str(*Policy,TEXT("time")) != TEXT("each") || !Json(*Obj(Other,TEXT("program"))).Equals(Json(D),ESearchCase::CaseSensitive))
					return C.Fail(TEXT("program_conflict"));
				++Count;
			}
			if (Policy && Count >= Int(*Policy,TEXT("max"),1)) return C.Fail(TEXT("stack_full"));
			auto Restored = Clone(*Member);
			Restored->RemoveField(TEXT("capture_retry_at"));
			Restored->RemoveField(TEXT("capture_failures"));
			Restored->RemoveField(TEXT("capture_reason"));
			if (!Restored->HasField(TEXT("paused_at")))
			{
				const int64 Gap = C.Now - Int(Record,TEXT("frozen"));
				if (Gap < 0) return C.Fail(TEXT("stale_clock"));
				for (const auto* K : {TEXT("end"),TEXT("next"),TEXT("blocked")})
					if (Restored->HasField(K)) Restored->SetNumberField(K, Int(*Restored,K) + Gap);
			}
			if (Bool(Record,TEXT("applied")))
			{
				Restored->SetNumberField(TEXT("next"), Int(*Restored,TEXT("next")) + Int(*Restored,TEXT("period")));
				Restored->SetNumberField(TEXT("ordinal"), Int(*Restored,TEXT("ordinal")) + 1);
				Restored->RemoveField(TEXT("blocked"));
			}
			Record.SetNumberField(TEXT("ordinal"),Int(*Restored,TEXT("ordinal")));
			Restored->SetNumberField(TEXT("revision"),Int(*Restored,TEXT("revision")) + 1);
			E.Live.SetObjectField(Handle, Restored);
			if (!E.Sync(Group) || !E.Reconcile()) return false;
		}
		else
		{
			const auto* Migration = Obj(A,TEXT("migrated"));
			if (!Migration || Int(A,TEXT("version")) != Int(Record,TEXT("version"))) return C.Fail(TEXT("migration_required"));
			auto Spec = Clone(*Migration);
			Spec->SetStringField(TEXT("owner"),Owner);
			Spec->SetNumberField(TEXT("generation"),Int(Record,TEXT("generation")));
			if (!E.Apply(*Spec,true)) return false;
			Record.SetStringField(TEXT("handle"),Str(*C.Output,TEXT("handle")));
			Record.SetNumberField(TEXT("ordinal"),Int(*C.Output,TEXT("ordinal")));
		}
		Next = TEXT("recovered");
	}
	Record.SetStringField(TEXT("status"), Next);
	Record.SetNumberField(TEXT("revision"), Int(Record,TEXT("revision")) + 1);
	Project();
	C.Emit(TEXT("effect_recovery_changed"), *C.Output);
	return true;
}

static void RetryHead(FEffects& E)
{
	int64 Head = MAX_int64;
	if (const auto* Times = Obj(E.State,TEXT("retry_queue")))
		for (const auto& Pair : Times->Values)
			Head = FMath::Min(Head,Int(*Times,Pair.Key));
	if (Head == MAX_int64) E.State.RemoveField(TEXT("retry_head"));
	else E.State.SetNumberField(TEXT("retry_head"),Head);
}

static void ChildStatus(FESGContext& C, const FString& ID, const FJsonObject& Job)
{
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("child"),ID);
	for (const auto* Key : {TEXT("status"),TEXT("moment"),TEXT("attempts"),TEXT("reason"),TEXT("retry_at"),TEXT("generation"),TEXT("created"),TEXT("completed"),TEXT("depth"),TEXT("ordinal")})
		if (Job.HasField(Key)) C.Output->SetField(Key,Job.TryGetField(Key));
	C.Output->SetNumberField(TEXT("attempts"),Int(Job,TEXT("attempts")));
	C.Output->SetNumberField(TEXT("age_ms"),FMath::Max<int64>(0,C.Now-Int(Job,TEXT("created"),C.Now)));
}

// A failed provider evaluation must not leak partial hits into the transaction
// which records its retry. Probe this frozen program in an isolated context
// and execute a successful operation once on the actual checked plan.
static bool Attempt(FEffects& E, const FString& ID)
{
	auto& C = E.C;
	auto& Jobs = Ensure(E.State,TEXT("queue"));
	if (!Obj(Jobs,ID)) return C.Fail(TEXT("unknown_child"));
	auto& Job = Ensure(Jobs,ID);
	const auto* Step = Obj(Job,TEXT("step"));
	if (!Step || !Obj(Job,TEXT("program"))) return C.Fail(TEXT("settled"));
	const int64 Number = Int(Job,TEXT("attempts"))+1;
	if (Number>5) return C.Fail(TEXT("child_limit"));
	FString Problem;
	if (Bool(Job,TEXT("missing_inputs")) || !Step->HasField(TEXT("level"))) Problem = TEXT("missing_child_input");
	const auto& State = E.State;
	if (Problem.IsEmpty() && State.HasField(TEXT("watches")))
	{
		TSet<FString> Parked;
		E.Deadline(E.Ordered(),Parked,false);
		if (HasParkedRole(*Step,Parked)) Problem = TEXT("pending_capture");
	}
	if (Problem.IsEmpty())
	{
		FESGContext Trial;
		Trial.Module = TEXT("effects");
		Trial.Caller = TEXT("effects");
		Trial.Issuer = C.Issuer;
		Trial.Scope = C.Scope;
		Trial.Request = C.Request;
		Trial.Now = C.Now;
		Trial.Root = Clone(*C.Root);
		FEffects Sandbox(Trial);
		if (!Sandbox.Apply(*Step,false,&Job) || !Trial.Error.IsEmpty())
			Problem = Trial.Error.IsEmpty() ? FString(TEXT("refused")) : Trial.Error;
		else if (Trial.Events.Num()>=256) Problem = TEXT("indivisible_child");
		else if (Trial.Events.Num()+C.Events.Num()>=256) return C.Fail(TEXT("action_budget"));
	}
	Job.SetNumberField(TEXT("attempts"),Number);
	Job.RemoveField(TEXT("retry_at"));
	Ensure(E.State,TEXT("retry_queue")).RemoveField(ID);
	if (Problem.IsEmpty())
	{
		if (!E.Apply(*Step,false,&Job)) return false;
		Job.SetStringField(TEXT("status"),TEXT("delivered"));
		Job.SetNumberField(TEXT("completed"),C.Now);
		Job.RemoveField(TEXT("program"));
		Job.RemoveField(TEXT("step"));
		Job.RemoveField(TEXT("reason"));
	}
	else
	{
		Job.SetStringField(TEXT("reason"),Problem);
		const bool Temporary = Problem==TEXT("missing_number") || Problem==TEXT("missing_child_input") ||
			Problem==TEXT("missing_target") || Problem==TEXT("owner_away") || Problem==TEXT("pending_capture") || Problem==TEXT("missing_child");
		const int64 Delay = 100LL << (Number-1);
		if (Temporary && Number<4 && C.Now<=LastMillisecond-Delay)
		{
			Job.SetStringField(TEXT("status"),TEXT("retrying"));
			Job.SetNumberField(TEXT("retry_at"),C.Now+Delay);
			Ensure(E.State,TEXT("retry_queue")).SetNumberField(ID,C.Now+Delay);
		}
		else Job.SetStringField(TEXT("status"),Temporary && Number==4 ? TEXT("exhausted") : TEXT("failed"));
	}
	RetryHead(E);
	ChildStatus(C,ID,Job);
	C.Emit(TEXT("effect_child_")+Str(Job,TEXT("status")),*C.Output);
	return true;
}

// A later provider can fill a gap but cannot replace an already observed value.
static bool CompleteChild(FESGContext& C, FJsonObject& Job, const FJsonObject& A)
{
	auto& Step = Ensure(Job,TEXT("step"));
	if (A.HasField(TEXT("inputs")))
	{
		const auto* Inputs = Obj(A,TEXT("inputs"));
		if (!Inputs || Inputs->Values.Num()>64) return C.Fail(TEXT("invalid_capture"));
		auto& Captured = Ensure(Step,TEXT("inputs"));
		for (const auto& Pair : Inputs->Values)
		{
			if (!Id(Pair.Key) || Pair.Value->Type!=EJson::Number || !FMath::IsFinite(Pair.Value->AsNumber()) ||
				(Captured.HasField(Pair.Key) && Num(Captured,Pair.Key)!=Pair.Value->AsNumber())) return C.Fail(TEXT("invalid_capture"));
			Captured.SetField(Pair.Key,Pair.Value);
		}
		for (const auto& Name : Arr(Job,TEXT("missing")))
			if (!Captured.HasField(Name->AsString())) return C.Fail(TEXT("missing_child_input"));
		Job.RemoveField(TEXT("missing"));
		Job.RemoveField(TEXT("missing_inputs"));
	}
	if (A.HasField(TEXT("level")))
	{
		if (!A.HasTypedField<EJson::Number>(TEXT("level")) || Step.HasField(TEXT("level"))) return C.Fail(TEXT("invalid_capture"));
		Step.SetNumberField(TEXT("level"),Num(A,TEXT("level")));
		if (!Job.HasField(TEXT("missing"))) Job.RemoveField(TEXT("missing_inputs"));
	}
	return true;
}

static bool Retry(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	const auto ID = Str(A,TEXT("child"));
	auto& Jobs = Ensure(E.State,TEXT("queue"));
	if (!Obj(Jobs,ID)) return C.Fail(TEXT("unknown_child"));
	auto& Job = Ensure(Jobs,ID);
	if (C.Operation==TEXT("effect_child")) { ChildStatus(C,ID,Job); return true; }
	if (Int(A,TEXT("attempts"),-1) != Int(Job,TEXT("attempts"))) return C.Fail(TEXT("stale_attempt"));
	const auto Status = Str(Job,TEXT("status"));
	if (Status==TEXT("exhausted"))
	{
		if (!Id(Str(A,TEXT("reason")))) return C.Fail(TEXT("invalid_reason"));
		Job.SetStringField(TEXT("operator_reason"),Str(A,TEXT("reason")));
	}
	else if (Status==TEXT("retrying")) return C.Fail(TEXT("retry_scheduled"));
	else if (Status!=TEXT("waiting") && Status!=TEXT("blocked")) return C.Fail(TEXT("settled"));
	if (!E.Barrier()) return false;
	if (!CompleteChild(C,Job,A)) return false;
	return Attempt(E,ID);
}

static bool RetryDue(FEffects& E)
{
	if (Int(E.State,TEXT("retry_head"),MAX_int64)>E.C.Now) return true;
	const auto* Times = Obj(E.State,TEXT("retry_queue"));
	const auto* Queue = Obj(E.State,TEXT("queue"));
	if (!Times || !Queue) return E.C.Fail(TEXT("invalid_retry"));
	FString Earliest;
	int64 Order = MAX_int64;
	for (const auto& Pair : Times->Values)
	{
		if (Int(*Times,Pair.Key)!=Int(E.State,TEXT("retry_head"))) continue;
		const auto* Job = Obj(*Queue,Pair.Key);
		if (!Job || Str(*Job,TEXT("status"))!=TEXT("retrying")) return E.C.Fail(TEXT("invalid_retry"));
		const int64 Sequence = Int(*Job,TEXT("sequence"));
		if (Earliest.IsEmpty() || Sequence<Order || (Sequence==Order && Pair.Key<Earliest))
		{
			Earliest=Pair.Key;
			Order=Sequence;
		}
	}
	if (Earliest.IsEmpty()) return E.C.Fail(TEXT("invalid_retry"));
	return Attempt(E,Earliest);
}

static bool Dispatch(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	auto& Queue = Ensure(E.State,TEXT("queue"));
	const auto ID = Str(A,TEXT("child"));
	if (!Obj(Queue,ID)) return C.Fail(TEXT("unknown_child"));
	auto& Job = Ensure(Queue,ID);
	if (A.HasField(TEXT("attempts")) && Int(A,TEXT("attempts"),-1)!=Int(Job,TEXT("attempts"))) return C.Fail(TEXT("stale_attempt"));
	if (Str(Job,TEXT("status")) == TEXT("blocked"))
	{
		if (!Bool(A,TEXT("discard")))
		{
			if (!CompleteChild(C,Job,A)) return false;
			if (Bool(Job,TEXT("missing_inputs")) || !Ensure(Job,TEXT("step")).HasField(TEXT("level")))
				return C.Fail(TEXT("missing_child_input"));
		}
	}
	else if (Str(Job,TEXT("status")) != TEXT("waiting"))
	{
		if (!Bool(A,TEXT("discard")) || !Obj(Job,TEXT("step"))) return C.Fail(TEXT("settled"));
	}
	if (!E.Barrier(Bool(A,TEXT("discard")) ? nullptr : Obj(Job,TEXT("step")))) return false;
	const bool Discard = Bool(A,TEXT("discard"));
	if (Discard)
	{
		if (!Id(Str(A,TEXT("reason")))) return C.Fail(TEXT("invalid_reason"));
		Job.SetStringField(TEXT("reason"), Str(A,TEXT("reason")));
		Job.RemoveField(TEXT("retry_at"));
		Ensure(E.State,TEXT("retry_queue")).RemoveField(ID);
		RetryHead(E);
	}
	else
	{
		const auto* Step=Obj(Job,TEXT("step"));
		if (!Step || !Obj(Job,TEXT("program"))) return C.Fail(TEXT("invalid_retry"));
		if (!E.Apply(*Step,false,&Job)) return false;
		Job.SetNumberField(TEXT("attempts"),Int(Job,TEXT("attempts"))+1);
	}
	Job.SetStringField(TEXT("status"),Discard ? TEXT("discarded") : TEXT("delivered"));
	Job.SetNumberField(TEXT("completed"),C.Now);
	Job.RemoveField(TEXT("program"));
	Job.RemoveField(TEXT("step"));
	Job.RemoveField(TEXT("missing"));
	Job.RemoveField(TEXT("missing_inputs"));
	FJsonObject Notice;
	Notice.SetStringField(TEXT("child"),ID);
	if (Discard) Notice.SetStringField(TEXT("reason"),Str(Job,TEXT("reason")));
	C.Emit(Discard ? TEXT("effect_child_discarded") : TEXT("effect_child_delivered"), Notice);
	return true;
}

static void AlarmResult(FESGContext& C, int64 Deadline, int32 Parked, int64 Waiting)
{
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("next"),Deadline == MAX_int64 ? -1 : Deadline);
	C.Output->SetNumberField(TEXT("parked"),Parked);
	C.Output->SetNumberField(TEXT("oldest_wait"),Waiting == MAX_int64 ? -1 : Waiting);
	C.Output->SetNumberField(TEXT("lag_ms"),FMath::Max<int64>(0,C.Now-FMath::Min(Deadline,Waiting)));
	C.Output->SetBoolField(TEXT("more"),Deadline <= C.Now);
}

static void DescribeAlarm(FEffects& E)
{
	TSet<FString> Parked;
	const auto Keys = E.Ordered();
	const int64 Deadline = FMath::Min(E.Deadline(Keys,Parked,false),Int(E.State,TEXT("retry_head"),MAX_int64));
	int64 Waiting = MAX_int64;
	for (const auto& Key : Keys)
	{
		const auto& Member = *Obj(E.Live,Key);
		if (!Member.HasField(TEXT("paused_at"))) Waiting = FMath::Min(Waiting,Int(Member,TEXT("blocked"),MAX_int64));
	}
	AlarmResult(E.C,Deadline,Parked.Num(),Waiting);
}

static bool Alarm(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	bool Repair=false;
	if (Bool(A,TEXT("restore")))
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
		if (!E.RestoreIndexes(false,Repair)) return false;
	}
	DescribeAlarm(E);
	if (Repair || (Bool(A,TEXT("probe")) && E.WakeChanged()))
	{
		if (Repair) C.Output->SetBoolField(TEXT("repair"),true);
		C.Output->SetNumberField(TEXT("next"),C.Now);
		C.Output->SetBoolField(TEXT("more"),true);
	}
	return true;
}

// A host callback must name the exact parked execution. It cannot attach to
// the next ordinal of the same member after a late or duplicated reply.
static bool Calculation(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	const auto* Step=Obj(A,TEXT("step"));
	if (!Step || Step->HasField(TEXT("calculated")) || !OtherRoles(*Step)) return C.Fail(TEXT("invalid_calculation"));
	FEffects E(C);
	if (Str(*Step,TEXT("do"))==TEXT("effect_apply"))
	{
		const auto* D=Obj(Ensure(E.State,TEXT("catalog")),Str(*Step,TEXT("effect")));
		if (!D) return C.Fail(TEXT("unknown_effect"));
		return E.Ticket(*Step,*D,*Step,false,*C.Output);
	}
	if (Str(*Step,TEXT("do"))!=TEXT("effect_capture")) return C.Fail(TEXT("invalid_calculation"));
	const auto* M=Obj(E.Live,Str(*Step,TEXT("handle")));
	if (!M || !M->HasField(TEXT("blocked")) || M->HasField(TEXT("paused_at")) || Str(*M,TEXT("owner"))!=Str(*Step,TEXT("owner")) ||
		Int(*M,TEXT("ordinal"))!=Int(*Step,TEXT("ordinal"),-1) || Int(*M,TEXT("revision"))!=Int(*Step,TEXT("revision"),-1) ||
		Int(*M,TEXT("generation"))!=Int(*Step,TEXT("generation"),-1) || Int(*M,TEXT("blocked"))!=Int(*Step,TEXT("due"),-1)) return C.Fail(TEXT("stale_capture"));
	auto Input=Clone(*Step);
	if (!Input->HasField(TEXT("inputs")))
	{
		if (const auto* Existing=Obj(*M,TEXT("inputs"))) Input->SetObjectField(TEXT("inputs"),Clone(*Existing));
		else Ensure(*Input,TEXT("inputs"));
	}
	if (!Obj(*Input,TEXT("inputs"))) return C.Fail(TEXT("invalid_capture"));
	auto Sample=Clone(*M);
	Sample->SetField(TEXT("inputs"),Input->TryGetField(TEXT("inputs")));
	return E.Ticket(*Input,*Obj(*M,TEXT("program")),*Sample,true,*C.Output);
}

static bool CaptureOne(FEffects& E, const FJsonObject& A)
{
	auto& C=E.C;
	const auto Key = Str(A,TEXT("handle"));
	const auto* Member = Obj(E.Live,Key);
	const auto* Inputs = Obj(A,TEXT("inputs"));
	if (C.bResolvedIntent || !Member || !Member->HasField(TEXT("blocked")) || Member->HasField(TEXT("paused_at")) ||
		Str(*Member,TEXT("owner")) != Str(A,TEXT("owner")) ||
		Int(*Member,TEXT("generation")) != Int(A,TEXT("generation"),-1) ||
		Int(*Member,TEXT("ordinal")) != Int(A,TEXT("ordinal"),-1) ||
		Int(*Member,TEXT("revision")) != Int(A,TEXT("revision"),-1) ||
		Int(*Member,TEXT("blocked")) != Int(A,TEXT("due"),-1)) return C.Fail(TEXT("stale_capture"));
	if (A.HasField(TEXT("failure")))
	{
		if (!Id(Str(A,TEXT("failure"))) || A.HasField(TEXT("inputs"))) return C.Fail(TEXT("invalid_capture"));
		if (Int(*Member,TEXT("capture_retry_at"))>C.Now) return C.Fail(TEXT("retry_scheduled"));
		auto& Failed = Ensure(E.Live,Key);
		const int64 Attempts = Int(Failed,TEXT("capture_failures"))+1;
		Failed.SetNumberField(TEXT("capture_failures"),Attempts);
		Failed.SetStringField(TEXT("capture_reason"),Str(A,TEXT("failure")));
		const int64 Delay = Attempts==1 ? 100 : 200;
		if (Attempts>=3 || C.Now>LastMillisecond-Delay)
		{
			// Preserve the pinned program, blocked ordinal and unrelated holds
			// through the existing audited, generation-fenced recovery path.
			FJsonObject Suspend;
			Suspend.SetStringField(TEXT("owner"),Str(Failed,TEXT("owner")));
			Suspend.SetStringField(TEXT("handle"),Key);
			Suspend.SetNumberField(TEXT("revision"),Int(Failed,TEXT("revision")));
			Suspend.SetStringField(TEXT("recovery"),FString::Printf(TEXT("capture_%lld_%lld_%lld"),
				Int(Failed,TEXT("sequence")),Int(Failed,TEXT("ordinal")),Int(Failed,TEXT("revision"))));
			if (!C.Run(TEXT("effect_suspend"),Suspend)) return false;
			C.Output->SetNumberField(TEXT("capture_failures"),Attempts);
			C.Emit(TEXT("effect_capture_exhausted"),*C.Output);
			return true;
		}
		Failed.SetNumberField(TEXT("capture_retry_at"),C.Now+Delay);
		Failed.SetNumberField(TEXT("revision"),Int(Failed,TEXT("revision"))+1);
		E.Report(Failed);
		C.Emit(TEXT("effect_capture_retry"),*C.Output);
		return true;
	}
	if (!Inputs || Inputs->Values.Num() > 64) return C.Fail(TEXT("invalid_capture"));
	for (const auto& Pair : Inputs->Values)
		if (!Id(Pair.Key) || Pair.Value->Type != EJson::Number || !FMath::IsFinite(Pair.Value->AsNumber())) return C.Fail(TEXT("invalid_capture"));
	auto& M = Ensure(E.Live,Key);
	M.SetObjectField(TEXT("inputs"),Clone(*Inputs));
	if (!E.BindCalculations(A,*Obj(M,TEXT("program")),M,true)) return false;
	M.RemoveField(TEXT("capture_retry_at"));
	M.RemoveField(TEXT("capture_failures"));
	M.RemoveField(TEXT("capture_reason"));
	FList Probe;
	if (!E.Capture(M,TEXT("on_tick"),Probe)) return C.Fail(TEXT("missing_number"));
	M.RemoveField(TEXT("blocked"));
	M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
	return true;
}

static bool CaptureReply(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	if (!A.HasField(TEXT("captures")))
	{
		if (!CaptureOne(E,A)) return false;
		if (A.HasField(TEXT("failure"))) return true;
	}
	else
	{
		// Simultaneous reads of a single owner have to be released together.
		// Check every revision against the same image before applying any hit.
		const auto& Group=Arr(A,TEXT("captures"));
		if (Group.IsEmpty() || Group.Num()>32 || A.HasField(TEXT("failure"))) return C.Fail(TEXT("invalid_capture"));
		int64 Due=-1;
		for (const auto& V : Group)
		{
			if (V->Type!=EJson::Object) return C.Fail(TEXT("invalid_capture"));
			const auto& Step=*V->AsObject();
			if (Str(Step,TEXT("do"))!=TEXT("effect_capture") || Step.HasField(TEXT("failure")) || Step.HasField(TEXT("captures")) ||
				(Due>=0 && Due!=Int(Step,TEXT("due")))) return C.Fail(TEXT("invalid_capture"));
			if (!CaptureOne(E,Step)) return false;
			Due=Int(Step,TEXT("due"));
		}
	}
	if (!E.Advance(1)) return false;
	// Never persist an unconsumed sample. An earlier deadline or another
	// blocked reader could otherwise make stale world values runnable later.
	for (const auto& Pair : E.Live.Values)
		if (Pair.Value->AsObject()->HasField(TEXT("tick_calculated"))) return C.Fail(TEXT("capture_pending"));
	DescribeAlarm(E);
	return true;
}

static bool Schedule(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	if (!E.Barrier()) return false;
	const auto Key = Str(A,TEXT("handle")), Action = Str(A,TEXT("action"));
	const auto Due = Int(A,TEXT("due"),-1);
	const auto* Member = Obj(E.Live,Key);
	if (!Member || Str(*Member,TEXT("owner")) != Str(A,TEXT("owner")) ||
		Int(*Member,TEXT("revision")) != Int(A,TEXT("revision"))) return C.Fail(TEXT("changed_already"));
	if (Due <= C.Now || !Id(Action) || !Choice(A,TEXT("action"),{TEXT("refresh"),TEXT("freeze"),TEXT("suppress"),TEXT("resume")}) ||
		!Choice(A,TEXT("resume"),{TEXT("keep"),TEXT("restart"),TEXT("tick")}) ||
		(Action == TEXT("refresh") ? !Member->HasField(TEXT("end")) : !Id(Str(A,TEXT("reason"))))) return C.Fail(TEXT("invalid_control"));
	auto& Controls = Ensure(E.State,TEXT("controls"));
	const int64 Order = Int(E.State,TEXT("control_sequence"))+1;
	if (Order > LastMillisecond || Controls.Values.Num() >= 128) return C.Fail(TEXT("control_limit"));
	auto& Step = Ensure(Controls,LexToString(Order));
	Step.SetNumberField(TEXT("order"),Order);
	Step.SetStringField(TEXT("handle"),Key);
	Step.SetStringField(TEXT("owner"),Str(*Member,TEXT("owner")));
	Step.SetNumberField(TEXT("generation"),Int(*Member,TEXT("generation")));
	Step.SetNumberField(TEXT("due"),Due);
	Step.SetStringField(TEXT("action"),Action);
	Step.SetStringField(TEXT("reason"),C.Issuer + TEXT("/") + Str(A,TEXT("reason")));
	Step.SetStringField(TEXT("resume"),Str(A,TEXT("resume"),TEXT("keep")));
	E.State.SetNumberField(TEXT("control_sequence"),Order);
	E.IndexClock();
	C.Output = Clone(Step);
	return true;
}

static bool Presence(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	const FString Owner = Str(A,TEXT("owner"));
	const auto* Attributes = Obj(Ensure(C.State(TEXT("attributes")),TEXT("owners")),Owner);
	if (C.bResolvedIntent || !Attributes || Int(*Attributes,TEXT("generation")) != Int(A,TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
	if (!A.HasTypedField<EJson::Boolean>(TEXT("present"))) return C.Fail(TEXT("invalid_presence"));
	const bool Present = Bool(A,TEXT("present"));
	auto& Absent = Ensure(E.State,TEXT("away"));
	if (Present != Absent.HasField(Owner)) return C.Fail(TEXT("unchanged_presence"));
	if (!E.Barrier()) return false;
	if (Present) Absent.RemoveField(Owner);
	else Absent.SetNumberField(Owner,Int(*Attributes,TEXT("generation")));
	TArray<FString> Groups;
	for (const auto& Key : E.Ordered())
	{
		auto& M = Ensure(E.Live,Key);
		if (Str(M,TEXT("owner")) != Owner) continue;
		if (!E.Pause(M,TEXT("@owner"),!Present,false,TEXT("keep"),false)) return false;
		Groups.AddUnique(Str(M,TEXT("group")));
	}
	for (const auto& Group : Groups) if (!E.Sync(Group)) return false;
	if (!E.Reconcile()) return false;
	C.Emit(TEXT("effect_presence_changed"),A);
	DescribeAlarm(E);
	return true;
}

// Rejoining viewers receive desired loops, never past impacts. No source
// identity, program body or captured attribute is part of the projection.
static bool Cues(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	const auto Owner = Str(A,TEXT("owner"));
	const auto& Owners = Ensure(C.State(TEXT("attributes")),TEXT("owners"));
	const auto* Target = Obj(Owners,Owner);
	const int64 Generation = Target ? Int(*Target,TEXT("generation")) : 0;
	if (!Id(Owner) || !OptionalFields(A,EJson::Boolean,{TEXT("visible")}) || Int(A,TEXT("generation"),-1) != Generation)
		return C.Fail(TEXT("stale_owner"));
	C.Output->SetStringField(TEXT("owner"),Owner);
	C.Output->SetNumberField(TEXT("generation"),Generation);
	const auto& Rules = C.State(TEXT("rules"));
	const int64 Committed = Int(Rules,TEXT("seq"));
	int64 Watermark = Committed + C.Events.Num();
	if (!OptionalFields(A,EJson::Boolean,{TEXT("socket_ready")}) || !IdList(A,TEXT("fields")) ||
		!OptionalFields(A,EJson::Object,{TEXT("related_fields"),TEXT("input_fields")}) ||
		!OptionalIntegers(A,{TEXT("after")},0,Watermark)) return C.Fail(TEXT("invalid_cursor"));
	const auto* Related = Obj(A,TEXT("related_fields"));
	const auto* Inputs = Obj(A,TEXT("input_fields"));
	if (Related)
		for (const auto& Pair : Related->Values)
		{
			const auto* Grant = World::AsRow(Pair.Value);
			if (!Id(Pair.Key) || Pair.Key==Owner || !Grant || Int(*Grant,TEXT("generation"))<=0 ||
				!Grant->HasField(TEXT("fields")) || !IdList(*Grant,TEXT("fields"))) return C.Fail(TEXT("invalid_fields"));
		}
	if (Inputs)
		for (const auto& Pair : Inputs->Values)
			if (!Id(Pair.Key) || !IdList(*Inputs,Pair.Key)) return C.Fail(TEXT("invalid_fields"));
	const auto* Viewer = Obj(Owners,C.Issuer);
	const int64 ViewerGeneration = Viewer ? Int(*Viewer,TEXT("generation")) : 0;
	if (A.HasField(TEXT("viewer_generation")) && Int(A,TEXT("viewer_generation"),-1)!=ViewerGeneration)
		return C.Fail(TEXT("stale_viewer"));
	if (A.HasField(TEXT("cue_ticket")))
	{
		const auto Ticket = Str(A,TEXT("cue_ticket"));
		if (!Id(Ticket)) return C.Fail(TEXT("invalid_cursor"));
		C.Output->SetStringField(TEXT("cue_ticket"),Ticket);
	}
	const bool Visible = Bool(A,TEXT("visible"),true) && !E.Away(Owner) && !E.Away(C.Issuer) &&
		(!Viewer || !Viewer->HasField(TEXT("quarantine"))) && (!Target || !Target->HasField(TEXT("quarantine")));
	auto Permitted = [&](const FJsonObject& Required)
	{
		if (const auto* People = Obj(Required,TEXT("owners")))
		{
			for (const auto& Pair : People->Values)
			{
				const auto* Need = World::AsRow(Pair.Value);
				const auto* Fields = Need ? Obj(*Need,TEXT("fields")) : nullptr;
				const auto* Subject = Obj(Owners,Pair.Key);
				const auto* Attributes = Subject ? Obj(*Subject,TEXT("attributes")) : nullptr;
				const auto* Grant = Pair.Key==Owner ? &A : Related ? Obj(*Related,Pair.Key) : nullptr;
				if (!Fields || !Grant || !Attributes || E.Away(Pair.Key) || Subject->HasField(TEXT("quarantine")) ||
					Int(*Subject,TEXT("generation"))!=Int(*Need,TEXT("generation")) ||
					Int(*Grant,TEXT("generation"))!=Int(*Need,TEXT("generation"))) return false;
				for (const auto& Field : Fields->Values)
				{
					const auto* D = Obj(*Attributes,Field.Key);
					if (!D || !Bool(*D,TEXT("available"),true) || !Has(Arr(*Grant,TEXT("fields")),Field.Key)) return false;
					if (const auto* Deltas = Obj(*Need,TEXT("deltas")); Deltas && Deltas->HasField(Field.Key) && !Bool(*D,TEXT("tells"))) return false;
				}
			}
		}
		if (const auto* Names = Obj(Required,TEXT("inputs")))
			for (const auto& Pair : Names->Values)
				if (!Inputs || !Has(Arr(*Inputs,Str(Required,TEXT("effect"))),Pair.Key)) return false;
		return true;
	};
	auto Attach = [&](FJsonObject& Notice)
	{
		if (Str(Notice,TEXT("socket")).IsEmpty() || Bool(A,TEXT("socket_ready"),true)) return true;
		if (Str(Notice,TEXT("fallback"))!=TEXT("world")) return false;
		Notice.SetStringField(TEXT("attach"),TEXT("world"));
		Notice.RemoveField(TEXT("socket"));
		return true;
	};
	FList Impacts;
	if (A.HasField(TEXT("after")) && Visible)
	{
		const int64 After=Int(A,TEXT("after"));
		const auto* History = Obj(Rules,TEXT("history"));
		if (After<Int(Rules,TEXT("trimmed"))) C.Output->SetBoolField(TEXT("reset"),true);
		else for (int64 Seq=After+1; Seq<=Watermark; ++Seq)
		{
			const auto* Entry=Seq>Committed ? C.Events[Seq-Committed-1]->AsObject().Get() :
				(History ? Obj(*History,LexToString(Seq)) : nullptr);
			if (!Entry || Str(*Entry,TEXT("event"))!=TEXT("effect_cue") || Str(*Entry,TEXT("owner"))!=Owner ||
				Int(*Entry,TEXT("generation"))!=Generation || Str(*Entry,TEXT("recipient"))!=C.Issuer) continue;
			// Earlier events did not record formula dependencies. They cannot
			// safely be exposed to a viewer after upgrading a saved world.
			const auto* Required = Obj(*Entry,TEXT("cue_access"));
			if (!Required || Int(*Entry,TEXT("recipient_generation"),-1)!=ViewerGeneration || !Permitted(*Required)) continue;
			auto Notice=MakeShared<FJsonObject>();
			Notice->SetNumberField(TEXT("seq"),Seq);
			for (const auto* Field : {TEXT("cue"),TEXT("attach"),TEXT("socket"),TEXT("fallback"),TEXT("strength"),TEXT("reliable"),TEXT("with")})
				if (Entry->HasField(Field)) Notice->SetField(Field,Entry->TryGetField(Field));
			if (Attach(*Notice)) Impacts.Add(MakeShared<FJsonValueObject>(Notice));
			if (Impacts.Num()==64) { Watermark=Seq; break; }
		}
	}
	C.Output->SetArrayField(TEXT("impacts"),Impacts);
	C.Output->SetNumberField(TEXT("watermark"),Watermark);
	auto& Loops = Ensure(*C.Output,TEXT("loops"));
	if (Visible)
	{
		for (const auto& Key : E.Ordered())
		{
			const auto& M = *Obj(E.Live,Key);
			if (Str(M,TEXT("owner")) != Owner || !Eligible(M) || !Bool(M,TEXT("selected")) || Int(M,TEXT("generation")) != Generation) continue;
			for (const auto& V : Arr(*Obj(M,TEXT("program")),TEXT("shows")))
			{
				if (V->Type != EJson::Object) continue;
				const auto& Show = *V->AsObject();
				if (Show.HasField(TEXT("on"))) continue;
				const FString Audience = Str(Show,TEXT("for"),TEXT("target"));
				if (Str(M,Audience == TEXT("target") ? FString(TEXT("owner")) : Audience) != C.Issuer ||
					BoundGeneration(M,Audience)!=ViewerGeneration) continue;
				const FString Cue = Str(Show,TEXT("cue"));
				const FString ID = (Bool(Show,TEXT("first")) ? Str(M,TEXT("cue_group"),Key) : Key) + TEXT("/") + Cue;
				if (Loops.HasField(ID)) continue;
				FJsonObject Required;
				if (!FCueAccess{M,Required}.Gather(Show) || !Permitted(Required)) continue;
				double Strength = 1;
				auto Extras = MakeShared<FJsonObject>();
				if (!E.ShowValue(Show,M,nullptr,Strength,*Extras)) continue;
				auto& Loop = Ensure(Loops,ID);
				Loop.SetStringField(TEXT("cue"),Cue);
				if (!Extras->Values.IsEmpty()) Loop.SetObjectField(TEXT("with"),Extras);
				Loop.SetStringField(TEXT("attach"),Str(Show,TEXT("at"),TEXT("target")));
				Loop.SetStringField(TEXT("socket"),Str(Show,TEXT("socket")));
				Loop.SetStringField(TEXT("fallback"),Str(Show,TEXT("fallback"),TEXT("skip")));
				Loop.SetNumberField(TEXT("strength"),Strength);
				if (!Attach(Loop)) Loops.RemoveField(ID);
			}
		}
	}
	C.Output->SetNumberField(TEXT("count"),Loops.Values.Num());
	return true;
}

// The Rules worker admits this path only after CanAdvanceInWorker proves that
// ending one member cannot schedule, suspend or otherwise change another.
// Keep the normal withdrawal and event path, but order only the due subset.
static bool AdvanceIsolated(FEffects& E, int32 Limit)
{
	struct FEnd
	{
		FString Handle;
		int64 Due, Sequence;
		bool bAfterTick;
	};
	TArray<FEnd> Ready;
	int64 Next = MAX_int64;
	for (const auto& Pair : E.Live.Values)
	{
		const auto& M = *Pair.Value->AsObject();
		const int64 Due = Int(M,TEXT("end"));
		if (Due>E.C.Now)
		{
			Next=FMath::Min(Next,Due);
			continue;
		}
		const auto& D = *Obj(M,TEXT("program"));
		Ready.Add(FEnd{Pair.Key,Due,Int(M,TEXT("sequence")),Str(D,TEXT("final_tick"))==TEXT("tick_first")});
	}
	Ready.Sort([](const FEnd& L,const FEnd& R)
	{
		if (L.Due!=R.Due) return L.Due<R.Due;
		if (L.bAfterTick!=R.bAfterTick) return !L.bAfterTick;
		return L.Sequence==R.Sequence ? L.Handle<R.Handle : L.Sequence<R.Sequence;
	});
	int64 At=-1;
	for (const auto& Row : Ready)
	{
		if (Row.Due!=At)
		{
			// One logical instant is indivisible, even if it covers many owners.
			if (!Limit) { Next=Row.Due; break; }
			--Limit;
			At=Row.Due;
		}
		TGuardValue<int64> LogicalTime(E.C.Now,At);
		if (!E.End(Row.Handle,At,true)) return false;
	}
	E.State.SetNumberField(TEXT("wake_at"),Next==MAX_int64 ? -1 : Next);
	AlarmResult(E.C,Next,0,MAX_int64);
	return true;
}

static bool Advance(FESGContext& C, const FJsonObject& A)
{
	const int64 Limit = Int(A, TEXT("limit"), A.HasField(TEXT("limit")) ? 0 : 32);
	if (Limit < 1 || Limit > 64) return C.Fail(TEXT("invalid_limit"));
	FEffects E(C);
	if (C.Worker) return AdvanceIsolated(E,int32(Limit));
	if (Bool(A,TEXT("restore")))
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
		bool Changed=false;
		if (!E.RestoreIndexes(true,Changed)) return false;
	}
	if (!E.Advance(Limit)) return false;
	// One bounded retry after earlier clock work. Remaining jobs keep the
	// deadline armed, including when an earlier page already used the budget.
	if (!Bool(*C.Output,TEXT("more")) && C.Events.Num()<128 && !RetryDue(E)) return false;
	DescribeAlarm(E);
	return true;
}
static bool Apply(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	return E.Barrier(&A) && E.Apply(A);
}
static bool Hit(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	return E.Barrier(&A) && E.Hit(A) && E.Reconcile();
}
// A single Submit receipt owns the decision. The ordered entries are part
// of that receipt even for an instant effect or a refresh with no new member.
static bool Settle(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	const auto& Steps=Arr(A,TEXT("steps"));
	if (Steps.IsEmpty() || Steps.Num()>64) return C.Fail(TEXT("invalid_batch"));
	for (const auto& Value : Steps)
	{
		if (Value->Type!=EJson::Object) return C.Fail(TEXT("invalid_entry"));
		const auto& Step=*Value->AsObject();
		const auto Op=Str(Step,TEXT("do"));
		if ((Op!=TEXT("effect_apply") && Op!=TEXT("effect_hit")) || !Id(Str(Step,TEXT("owner"))) ||
			Step.HasField(TEXT("when")) || Step.HasField(TEXT("ask")) || Step.HasField(TEXT("then")) || Step.HasField(TEXT("else")) ||
			!OptionalIntegers(Step,{TEXT("generation")},0) ||
			(Op==TEXT("effect_apply") ? !Id(Str(Step,TEXT("effect"))) :
				(!Id(Str(Step,TEXT("attribute"))) || !Step.HasTypedField<EJson::Number>(TEXT("amount")))))
			return C.Fail(TEXT("invalid_entry"));
	}
	FList Entries;
	for (const auto& Value : Steps)
	{
		const auto& Step=*Value->AsObject();
		const auto Op=Str(Step,TEXT("do"));
		auto Row=MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("ordinal"),Entries.Num());
		Row->SetStringField(TEXT("operation"),Op);
		for (const auto* Field : {TEXT("owner"),TEXT("effect"),TEXT("attribute"),TEXT("seed")})
			if (Step.HasField(Field)) Row->SetField(Field,Step.TryGetField(Field));
		if (Op==TEXT("effect_apply"))
		{
			const auto* D=Obj(Ensure(C.State(TEXT("effects")),TEXT("catalog")),Str(Step,TEXT("effect")));
			Row->SetNumberField(TEXT("version"),Int(D ? *D : Step,TEXT("version"),1));
		}
		if (!C.Run(Op,Step)) return false;
		Row->SetObjectField(TEXT("result"),C.Output);
		Entries.Add(MakeShared<FJsonValueObject>(Row));
	}
	C.Output=MakeShared<FJsonObject>();
	C.Output->SetArrayField(TEXT("entries"),MoveTemp(Entries));
	return true;
}
static bool Change(FESGContext& C, const FJsonObject& A, const FString& Action)
{
	FEffects E(C);
	if (!E.Barrier()) return false;
	const auto Key = Str(A, TEXT("handle"));
	if (!Obj(E.Live, Key)) return C.Fail(TEXT("ended"));
	auto& M = Ensure(E.Live, Key);
	const auto Owner = Str(M, TEXT("owner"));
	if (Owner != Str(A, TEXT("owner")) || (C.Caller != TEXT("items") && Int(M, TEXT("revision")) != Int(A, TEXT("revision")))) return C.Fail(TEXT("changed_already"));
	if (A.HasField(TEXT("generation")) && Int(A,TEXT("generation"),-1) != Int(M,TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
	if (Action == TEXT("remove"))
	{
		if (C.Caller != TEXT("items") && Bool(M, TEXT("equipment_grant"))) return C.Fail(TEXT("active_item_grants"));
		return E.End(Key, C.Now) && E.Reconcile();
	}
	if (Action == TEXT("amend") || Action == TEXT("repair"))
	{
		if ((Bool(M,TEXT("equipment_grant")) && C.Caller!=TEXT("items")) || (Action==TEXT("repair") && (!Bool(M,TEXT("equipment_grant")) || C.Caller!=TEXT("items"))))
			return C.Fail(TEXT("active_item_grants"));
		if (Action==TEXT("repair"))
		{
			if (!E.Sync(Str(M,TEXT("group"))) || !E.Reconcile()) return false;
			E.Report(M);
			return true;
		}
		if (!OptionalFields(A,EJson::Number,{TEXT("level"),TEXT("copies"),TEXT("strength")}) || !OptionalFields(A,EJson::Object,{TEXT("inputs")})) return C.Fail(TEXT("invalid_amendment"));
		for (const auto* K : {TEXT("copies"),TEXT("strength")}) if (A.HasField(K)) M.SetNumberField(K,Num(A,K));
		if (const auto* Inputs = Obj(A, TEXT("inputs"))) M.SetObjectField(TEXT("inputs"), Clone(*Inputs));
		if (A.HasField(TEXT("level"))) M.SetNumberField(TEXT("level"), Num(A, TEXT("level")));
		M.RemoveField(TEXT("blocked"));
		M.SetNumberField(TEXT("revision"), Int(M,TEXT("revision"))+1);
		E.Event(TEXT("effect_amended"),M,C.Now);
	}
	else
	{
		if (!OptionalIds(A,{TEXT("reason")}) || !OptionalFields(A,EJson::Boolean,{TEXT("ticks_only")}) ||
			!Choice(A,TEXT("resume"),{TEXT("keep"),TEXT("restart"),TEXT("tick")})) return C.Fail(TEXT("invalid_reason"));
		const auto Raw = Str(A,TEXT("reason"),TEXT("absent"));
		FString Reason = C.Issuer + TEXT("/") + Raw;
		if (Action == TEXT("keep") && (Ensure(M,TEXT("freezes")).HasField(Raw) || Ensure(M,TEXT("silences")).HasField(Raw))) Reason = Raw;
		if (!E.Pause(M,Reason,Action == TEXT("stop"),Bool(A,TEXT("ticks_only")),Str(A,TEXT("resume"),TEXT("keep")),false)) return false;
	}
	if (!E.Sync(Str(M,TEXT("group"))) || !E.Reconcile()) return false;
	if (Action == TEXT("keep") && Str(A,TEXT("resume")) == TEXT("tick") && !E.Barrier()) return false;
	if (!Obj(E.Live,Key)) return true;
	E.Report(M);
	return true;
}
static bool Stop(FESGContext& C, const FJsonObject& A) { return Change(C, A, TEXT("stop")); }
static bool Keep(FESGContext& C, const FJsonObject& A) { return Change(C, A, TEXT("keep")); }
static bool RepairGrant(FESGContext& C, const FJsonObject& A)
{
	if (A.HasField(TEXT("handle")) || !Bool(A,TEXT("prune_missing"))) return Change(C,A,TEXT("repair"));
	if (C.Caller!=TEXT("items") || C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
	// A missing live row can leave its modifier behind even when the item index
	// is also missing. Only Effects can retract entries in its source namespace.
	const auto* Attributes = Obj(*C.Root,TEXT("attributes"));
	const auto* Owners = Attributes ? Obj(*Attributes,TEXT("owners")) : nullptr;
	if (!Owners) return true;
	const auto* Live = Obj(C.State(TEXT("effects")),TEXT("live"));
	for (const auto& Owner : World::SortedKeys(*Owners))
	{
		const auto* Row = Obj(*Owners,Owner);
		const auto* Sources = Row ? Obj(*Row,TEXT("sources")) : nullptr;
		if (!Sources) continue;
		for (auto Source : World::SortedKeys(*Sources))
		{
			if (!Source.RemoveFromStart(TEXT("effects/"),ESearchCase::CaseSensitive) ||
				(Live && Live->HasField(Source))) continue;
			FJsonObject RemoveSource;
			RemoveSource.SetStringField(TEXT("owner"),Owner);
			RemoveSource.SetNumberField(TEXT("generation"),Int(*Row,TEXT("generation")));
			RemoveSource.SetStringField(TEXT("source"),Source);
			RemoveSource.SetArrayField(TEXT("parts"),FList{});
			if (!C.Run(TEXT("attribute_modify"),RemoveSource)) return false;
		}
	}
	return true;
}
static bool Amend(FESGContext& C, const FJsonObject& A) { return Change(C, A, TEXT("amend")); }
static bool Remove(FESGContext& C, const FJsonObject& A) { return Change(C, A, TEXT("remove")); }
static bool Find(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	const auto Owner = Str(A, TEXT("owner"));
	if (A.HasField(TEXT("query")) && (!Obj(A,TEXT("query")) || !Condition(*Obj(A,TEXT("query"))))) return C.Fail(TEXT("invalid_filter"));
	int32 Count = 0;
	for (const auto& Key : E.Ordered())
	{
		const auto& M = *Obj(E.Live, Key);
		if (const auto* Query=Obj(A,TEXT("query")); Query && E.Match(*Query,M)!=1) continue;
		if (Str(M, TEXT("owner")) != Owner || (A.HasField(TEXT("effect")) && Str(A, TEXT("effect")) != Str(M, TEXT("effect")))
			|| (A.HasField(TEXT("handle")) && Str(A, TEXT("handle")) != Key) || (Bool(A, TEXT("eligible")) && !Eligible(M))) continue;
		E.Report(M);
		++Count;
	}
	C.Output->SetNumberField(TEXT("count"), Count);
	if (A.HasField(TEXT("label")))
	{
		const bool Present = E.Label(Owner, Str(A, TEXT("label")));
		C.Output->SetBoolField(TEXT("present"), Present);
		C.Output->SetBoolField(TEXT("value"), Present);
	}
	if (C.Operation == TEXT("effect_left") && Count) C.Output->SetNumberField(TEXT("value"), Int(*C.Output, TEXT("remaining")));
	return true;
}
static bool Prepared(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	if (!E.Barrier(&A)) return false;
	const auto ID = Str(A,TEXT("preparation"));
	if (!Id(ID) || (C.bResolvedIntent && !Bool(A,TEXT("authorized")))) return C.Fail(TEXT("access_denied"));
	auto& Launches = Ensure(E.State,TEXT("prepared"));
	const auto* Saved = Obj(Launches,ID);
	const auto& Owners = Ensure(C.State(TEXT("attributes")),TEXT("owners"));
	if (C.Operation==TEXT("effect_prepare"))
	{
		if (Saved || Int(A,TEXT("ttl"))<1 || Int(A,TEXT("ttl"))>MAX_int32 || Int(A,TEXT("ttl"))>LastMillisecond-C.Now)
			return C.Fail(TEXT("invalid_preparation"));
		const auto* Catalog = Obj(Ensure(E.State,TEXT("catalog")),Str(A,TEXT("effect")));
		const auto* Source = Obj(Owners,Str(A,TEXT("source")));
		const auto* Target = Obj(Owners,Str(A,TEXT("owner")));
		if (!Catalog || !Source || !Target || Source->HasField(TEXT("quarantine")) || Target->HasField(TEXT("quarantine")) ||
			Int(A,TEXT("generation"),-1)!=Int(*Target,TEXT("generation")) || Int(A,TEXT("source_generation"),-1)!=Int(*Source,TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
		auto Record = MakeShared<FJsonObject>();
		for (const auto* K : {TEXT("owner"),TEXT("source"),TEXT("origin"),TEXT("effect"),TEXT("generation"),TEXT("inputs"),TEXT("level"),TEXT("seed"),TEXT("copies"),TEXT("strength")})
			if (A.HasField(K)) Record->SetField(K,A.TryGetField(K));
		Record->SetStringField(TEXT("issuer"),C.Issuer);
		Record->SetNumberField(TEXT("until"),C.Now+Int(A,TEXT("ttl")));
		Record->SetObjectField(TEXT("program"),Program(*Catalog));
		Record->SetStringField(TEXT("chain"),TEXT("prepared_")+ID);
		Record->SetStringField(TEXT("handle"),TEXT("prepared_")+ID);
		if (!E.Pin(*Record)) return false;
		Launches.SetObjectField(ID,Record);
		C.Output->SetStringField(TEXT("preparation"),ID);
		C.Output->SetNumberField(TEXT("until"),Int(*Record,TEXT("until")));
		return true;
	}
	if (!Saved || Str(*Saved,TEXT("issuer"))!=C.Issuer || Saved->HasField(TEXT("consumed"))) return C.Fail(TEXT("missing_preparation"));
	if (C.Now>=Int(*Saved,TEXT("until"))) return C.Fail(TEXT("expired_preparation"));
	const auto* Bindings = Obj(*Saved,TEXT("bindings"));
	if (!Bindings) return C.Fail(TEXT("stale_owner"));
	for (const auto& Pair : Bindings->Values)
	{
		const auto& Key = Pair.Key;
		const auto* Owner = Obj(Owners,Str(*Saved,Key));
		if (!Owner || Owner->HasField(TEXT("quarantine")) || Int(*Owner,TEXT("generation"))!=Int(*Bindings,Key)) return C.Fail(TEXT("stale_owner"));
	}
	auto Shot = Clone(*Saved);
	if (!E.Apply(*Shot,false,&*Shot)) return false;
	auto Done = MakeShared<FJsonObject>();
	Done->SetNumberField(TEXT("consumed"),C.Now);
	Launches.SetObjectField(ID,Done);
	return true;
}

// A hypothesis owns both the state tree and the event sink. It cannot inherit
// SQL side writes, native authority callbacks, counters or a paid receipt.
static bool Simulate(FESGContext& C, const FJsonObject& A)
{
	const auto* Plan = Obj(A,TEXT("plan"));
	const bool Preview = C.Operation==TEXT("effect_preview");
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	if (!Plan || !Plan->HasField(TEXT("do")) || !Choice(*Plan,TEXT("do"),{TEXT("effect_hit"),TEXT("effect_use"),TEXT("effect_apply"),TEXT("effect_amend"),TEXT("effect_remove")}) ||
		!OptionalIntegers(A,{TEXT("horizon_ms")},0,60000) || !IdList(A,TEXT("attributes")) ||
		Arr(A,TEXT("attributes")).Num()>64 || Int(A,TEXT("horizon_ms"))>LastMillisecond-C.Now) return C.Fail(TEXT("invalid_simulation"));
	FESGContext Trial;
	Trial.Issuer=C.Issuer;
	Trial.Scope=C.Scope;
	Trial.Request=C.Request;
	Trial.Now=C.Now;
	Trial.Root=Clone(*C.Root);
	Trial.bLiveQuestion=Preview;
	const bool Ran = Trial.Run(TEXT("rule_plan"),*Plan);
	auto Result = Trial.Output;
	if (Ran && !Preview && Int(A,TEXT("horizon_ms")))
	{
		Trial.Now+=Int(A,TEXT("horizon_ms"));
		FJsonObject AdvanceBy;
		AdvanceBy.SetNumberField(TEXT("limit"),32);
		if (Trial.Run(TEXT("effect_advance"),AdvanceBy) && Bool(*Trial.Output,TEXT("more"))) Trial.Fail(TEXT("horizon_limit"));
	}
	const bool Success = Ran && Trial.Error.IsEmpty();
	C.Output->SetBoolField(TEXT("value"),Success);
	C.Output->SetStringField(TEXT("status"),Success ? FString(TEXT("ready")) : Trial.Error);
	if (!Success) return true;
	C.Output->SetObjectField(TEXT("result"),Result);
	if (!Preview) C.Output->SetArrayField(TEXT("events"),Trial.Events);
	const auto* Actor = Obj(Ensure(Trial.State(TEXT("attributes")),TEXT("owners")),Str(*Plan,TEXT("owner")));
	const auto* Fields = Actor ? Obj(*Actor,TEXT("attributes")) : nullptr;
	auto& Values = Ensure(*C.Output,TEXT("values"));
	for (const auto& V : Arr(A,TEXT("attributes")))
	{
		const auto* D = Fields ? Obj(*Fields,V->AsString()) : nullptr;
		if (D && Bool(*D,TEXT("available"),true)) Values.SetNumberField(V->AsString(),Num(*D,TEXT("amount")));
	}
	return true;
}

static bool DefineUse(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	auto& Definitions = Ensure(C.State(TEXT("effects")),TEXT("actions"));
	const auto Name = Str(A,TEXT("use"));
	const auto* Prior = Obj(Definitions,Name);
	if (!Id(Name) || Int(A,TEXT("version"))!=(Prior ? Int(*Prior,TEXT("version"))+1 : 1)) return C.Fail(TEXT("stale_action"));
	if (!IdList(A,TEXT("tags")) || !OptionalIds(A,{TEXT("rest_label"),TEXT("rest_effect"),TEXT("block_label")}) ||
		!OptionalIntegers(A,{TEXT("cooldown_ms")},0,MAX_int32) || !OptionalFields(A,EJson::Object,{TEXT("only_when")}) ||
		!OptionalFields(A,EJson::Boolean,{TEXT("must_be_given"),TEXT("cancellable")}) || !OptionalFields(A,EJson::Array,{TEXT("costs"),TEXT("effects")}) ||
		Arr(A,TEXT("effects")).Num()>32 || Arr(A,TEXT("costs")).Num()>64 ||
		(A.HasField(TEXT("costs")) && Arr(A,TEXT("costs")).IsEmpty())) return C.Fail(TEXT("invalid_action"));
	for (const auto& V : Arr(A,TEXT("costs")))
		if (V->Type!=EJson::Object || !Id(Str(*V->AsObject(),TEXT("attribute"))) || Int(*V->AsObject(),TEXT("amount"))<1 ||
			!OptionalIds(*V->AsObject(),{TEXT("payer")}) || !OptionalIntegers(*V->AsObject(),{TEXT("generation")},1) ||
			V->AsObject()->HasField(TEXT("owner")) || (V->AsObject()->HasField(TEXT("payer")) && !V->AsObject()->HasField(TEXT("generation"))))
			return C.Fail(TEXT("invalid_action"));
	if (const auto* Gate=Obj(A,TEXT("only_when")); Gate && !Condition(*Gate)) return C.Fail(TEXT("invalid_action"));
	const auto& Catalog = Ensure(C.State(TEXT("effects")),TEXT("catalog"));
	for (const auto& V : Arr(A,TEXT("effects")))
		if (V->Type!=EJson::Object || !Obj(Catalog,Str(*V->AsObject(),TEXT("effect")))) return C.Fail(TEXT("unknown_effect"));
	if (A.HasField(TEXT("rest_effect")))
	{
		const auto* Rest = Obj(Catalog,Str(A,TEXT("rest_effect")));
		if (!Rest || Millis(*Rest,TEXT("seconds"),TEXT("duration_ms"))<=0) return C.Fail(TEXT("invalid_cooldown"));
	}
	Definitions.SetObjectField(Name,Clone(A));
	return true;
}

// The Attributes provider remains the single owner of pool scales, floors and
// overflow checks. Group all lines for a payer into one atomic spend.
static bool PayAction(FESGContext& C, const FJsonObject& A, FJsonObject* Explanation)
{
	const auto Actor=Str(A,TEXT("owner"));
	const auto& Costs=Arr(A,TEXT("costs"));
	if (Costs.IsEmpty() || Costs.Num()>64) return C.Fail(TEXT("invalid_cost"));
	TMap<FString,FList> Groups;
	TMap<FString,int64> Generations;
	TArray<FString> Order;
	for (const auto& V : Costs)
	{
		if (V->Type!=EJson::Object) return C.Fail(TEXT("invalid_cost"));
		const auto& Line=*V->AsObject();
		const FString Payer=Str(Line,TEXT("payer"),Actor);
		if (!Id(Payer) || Line.HasField(TEXT("owner")) || !OptionalIds(Line,{TEXT("payer")}) ||
			(Line.HasField(TEXT("payer")) && !Line.HasField(TEXT("generation")))) return C.Fail(TEXT("invalid_cost"));
		if (Payer!=Actor && C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
		const int64 Generation=Int(Line,TEXT("generation"),Int(A,TEXT("generation")));
		if (!OptionalIntegers(Line,{TEXT("generation")},1) || (Payer==Actor && Generation!=Int(A,TEXT("generation"))) ||
			(Generations.Contains(Payer) && Generations[Payer]!=Generation)) return C.Fail(TEXT("stale_owner"));
		if (!Groups.Contains(Payer)) Order.Add(Payer);
		Generations.Add(Payer,Generation);
		Groups.FindOrAdd(Payer).Add(V);
	}
	for (const auto& Payer : Order)
	{
		FJsonObject Debit;
		Debit.SetStringField(TEXT("owner"),Payer);
		Debit.SetNumberField(TEXT("generation"),Generations[Payer]);
		Debit.SetArrayField(TEXT("costs"),Groups[Payer]);
		if (!C.Run(TEXT("attribute_spend"),Debit))
		{
			// Only explain a provider-confirmed refusal. Preserve unknown for
			// fields without an exact stored balance.
			if (Explanation && C.Error==TEXT("too_expensive"))
			{
				const auto* Row=Obj(Ensure(C.State(TEXT("attributes")),TEXT("owners")),Payer);
				const auto* Fields=Row ? Obj(*Row,TEXT("attributes")) : nullptr;
				TMap<FString,int64> Totals;
				for (const auto& Price : Groups[Payer])
				{
					const auto& L=*Price->AsObject();
					const auto Pool=Str(L,TEXT("attribute"));
					int64& Total=Totals.FindOrAdd(Pool);
					const int64 Amount=Int(L,TEXT("amount"));
					if (Amount<=0 || Amount>LastMillisecond-Total) return false;
					Total+=Amount;
				}
				for (const auto& Price : Groups[Payer])
				{
					const auto Pool=Str(*Price->AsObject(),TEXT("attribute"));
					const auto* Field=Fields ? Obj(*Fields,Pool) : nullptr;
					if (!Field || !Field->HasField(TEXT("units"))) continue;
					const double Floor=Num(*Field,TEXT("minimum"))*Int(*Field,TEXT("scale"),1);
					if (!FMath::IsFinite(Floor) || FMath::Abs(Floor)>LastMillisecond) continue;
					const int64 Missing=Totals[Pool]-Int(*Field,TEXT("units"))+FMath::RoundToInt64(Floor);
					if (Missing<=0 || Missing>LastMillisecond) continue;
					Explanation->SetStringField(TEXT("payer"),Payer);
					Explanation->SetStringField(TEXT("attribute"),Pool);
					Explanation->SetNumberField(TEXT("shortfall"),Missing);
					break;
				}
			}
			return false;
		}
	}
	return true;
}

static bool TryUse(FESGContext& C, const FJsonObject& Input, FJsonObject* Explanation)
{
	FEffects E(C);
	const auto Owner = Str(Input,TEXT("owner")), Name = Str(Input,TEXT("use"));
	const auto* Stored = Obj(Ensure(E.State,TEXT("actions")),Name);
	if (C.bResolvedIntent && (!Stored || C.Issuer!=Owner || !Input.HasField(TEXT("generation")))) return C.Fail(TEXT("access_denied"));
	if (Input.HasField(TEXT("version")) && (!Stored || Int(Input,TEXT("version")) != Int(*Stored,TEXT("version")))) return C.Fail(TEXT("stale_action"));
	if (Stored && !Input.HasField(TEXT("version"))) return C.Fail(TEXT("stale_action"));
	auto Work = Stored ? Clone(*Stored) : Clone(Input);
	if (Stored)
	{
		for (const auto* K : {TEXT("costs"),TEXT("effects"),TEXT("cooldown_ms"),TEXT("inputs"),TEXT("block_label"),
			TEXT("must_be_given"),TEXT("rest_label"),TEXT("rest_effect"),TEXT("cancellable"),TEXT("only_when"),TEXT("occurrence")})
			if (Input.HasField(K)) return C.Fail(TEXT("invalid_action"));
		for (const auto* K : {TEXT("owner"),TEXT("generation"),TEXT("owner_revision"),TEXT("seed")}) if (Input.HasField(K)) Work->SetField(K,Input.TryGetField(K));
	}
	const auto& A = *Work;
	if (!E.Barrier(&Input,&A)) return false;
	if (E.Away(Owner)) return C.Fail(TEXT("owner_away"));
	if (!Id(Name) || !Id(Owner) || !OptionalIntegers(A, {TEXT("cooldown_ms")}, 0, MAX_int32) || !OptionalFields(A, EJson::Array, {TEXT("effects")})
		|| !OptionalFields(A, EJson::Boolean, {TEXT("must_be_given")}) || !OptionalIds(A, {TEXT("block_label"), TEXT("rest_label"),TEXT("rest_effect")})) return C.Fail(TEXT("invalid_action"));
	const auto RestEffect = Str(A,TEXT("rest_effect")), RestLabel = Str(A,TEXT("rest_label"));
	int64 Hold = 0;
	bool Given = E.Label(Owner,Name);
	if (E.Label(Owner,Str(A,TEXT("block_label"),Name+TEXT("_blocked")))) return C.Fail(TEXT("blocked"));
	for (const auto& Key : E.Ordered())
	{
		const auto& M = *Obj(E.Live,Key);
		if (Str(M,TEXT("owner"))!=Owner) continue;
		const auto& Program = *Obj(M,TEXT("program"));
		if ((!RestEffect.IsEmpty() && Str(M,TEXT("effect"))==RestEffect) ||
			(!RestLabel.IsEmpty() && FamilyActive(M,TEXT("labels")) && Has(Arr(Program,TEXT("labels")),RestLabel)))
		{
			// A paused or indefinite source has no predictable wake-up.
			if (M.HasField(TEXT("paused_at")) || !M.HasField(TEXT("end"))) Hold = -1;
			else if (Hold>=0) Hold = FMath::Max(Hold,Int(M,TEXT("end"))-C.Now);
		}
		if (!FamilyActive(M,TEXT("guards"))) continue;
		const auto* R = Obj(*Obj(M,TEXT("program")),TEXT("reacts"));
		if (!R) continue;
		if (Has(Arr(*R,TEXT("blocks")),Name)) return C.Fail(TEXT("blocked"));
		Given |= Has(Arr(*R,TEXT("allows")),Name);
	}
	if (Bool(A,TEXT("must_be_given")) && !Given) return C.Fail(TEXT("not_given"));
	auto& Cooldowns = Ensure(E.State, TEXT("cooldowns"));
	const auto* Attributes = Obj(*C.Root, TEXT("attributes"));
	const auto* Owners = Attributes ? Obj(*Attributes, TEXT("owners")) : nullptr;
	const auto* Current = Owners ? Obj(*Owners, Owner) : nullptr;
	const int64 Generation = Current ? Int(*Current, TEXT("generation")) : 0;
	if (Stored && (!Current || Current->HasField(TEXT("quarantine")))) return C.Fail(TEXT("owner_missing"));
	if (A.HasField(TEXT("generation")) && Int(A, TEXT("generation"), -1) != Generation) return C.Fail(TEXT("stale_owner"));
	if (Input.HasField(TEXT("owner_revision")) && (!Current || Int(Input,TEXT("owner_revision"),-1)!=Int(*Current,TEXT("changes")))) return C.Fail(TEXT("stale_attribute"));
	const auto Key = Owner + TEXT("/") + LexToString(Generation) + TEXT("/") + Str(A, TEXT("rest_label"), Name);
	if (Hold>=0) Hold=FMath::Max(Hold,Int(Cooldowns,Key)-C.Now);
	if (Hold)
	{
		if (Explanation) Explanation->SetNumberField(TEXT("remaining"),Hold);
		return C.Fail(TEXT("resting"));
	}
	if (const auto* When = Obj(A,TEXT("only_when")))
	{
		const int32 Test = E.Match(*When,A);
		if (Test!=1) return C.Fail(Test<0 ? TEXT("unknown") : TEXT("not_now"));
	}
	Work->SetNumberField(TEXT("generation"),Generation);
	if (A.HasField(TEXT("costs")) && !PayAction(C,A,Explanation)) return false;
	const int64 Delay = Int(A, TEXT("cooldown_ms"));
	if (Delay > LastMillisecond-C.Now) return C.Fail(TEXT("clock_overflow"));
	if (Delay) Cooldowns.SetNumberField(Key, C.Now + Delay);
	const int64 Occurrence = Int(E.State,TEXT("use_sequence"))+1;
	if (Occurrence>LastMillisecond) return C.Fail(TEXT("action_limit"));
	E.State.SetNumberField(TEXT("use_sequence"),Occurrence);
	Work->SetNumberField(TEXT("occurrence"),Occurrence);
	for (const auto& V : Arr(A, TEXT("effects")))
	{
		if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_effect"));
		auto Step = Clone(*V->AsObject());
		if (!Step->HasField(TEXT("owner"))) Step->SetStringField(TEXT("owner"), Owner);
		Step->SetStringField(TEXT("use"),Name);
		if (A.HasField(TEXT("seed"))) Step->SetField(TEXT("seed"),A.TryGetField(TEXT("seed")));
		if (!E.Apply(*Step,false,nullptr,&A)) return false;
	}
	if (!RestEffect.IsEmpty())
	{
		FJsonObject Rest;
		Rest.SetStringField(TEXT("effect"),RestEffect);
		Rest.SetStringField(TEXT("owner"),Owner);
		if (!E.Apply(Rest)) return false;
	}
	C.Emit(TEXT("effect_used"), A);
	C.Output->SetStringField(TEXT("use"),Name);
	C.Output->SetNumberField(TEXT("use_generation"),Generation);
	C.Output->SetNumberField(TEXT("occurrence"),Occurrence);
	C.Output->SetNumberField(TEXT("use_version"),Int(A,TEXT("version")));
	return true;
}

static bool Use(FESGContext& C, const FJsonObject& A)
{
	return TryUse(C,A,nullptr);
}

static bool CancelUse(FESGContext& C, const FJsonObject& A)
{
	const FString Actor=Str(A,TEXT("owner")), Action=Str(A,TEXT("use"));
	const int64 Generation=Int(A,TEXT("generation")), Version=Int(A,TEXT("version")), Occurrence=Int(A,TEXT("occurrence"));
	if (C.VisibleQuestions || (C.bResolvedIntent && Actor!=C.Issuer)) return C.Fail(TEXT("access_denied"));
	if (!Id(Actor) || !Id(Action) || Generation<1 || Version<1 || Occurrence<1) return C.Fail(TEXT("invalid_action"));
	FEffects E(C);
	if (!E.Barrier(&A)) return false;
	const auto* Owner=Obj(Ensure(C.State(TEXT("attributes")),TEXT("owners")),Actor);
	if (!Owner || Owner->HasField(TEXT("quarantine")) || Int(*Owner,TEXT("generation"))!=Generation)
		return C.Fail(TEXT("stale_owner"));
	// Act on the originally admitted occurrence. Republishing an action must
	// neither revoke a cancellable permission nor grant it retroactively.
	TArray<FString> Members;
	for (const auto& Key : E.Ordered())
	{
		const auto& M=*Obj(E.Live,Key);
		if (Int(M,TEXT("use_occurrence"))!=Occurrence || Int(M,TEXT("use_generation"))!=Generation ||
			Str(M,TEXT("use_owner"))!=Actor || Str(M,TEXT("use"))!=Action || Int(M,TEXT("use_version"))!=Version) continue;
		if (!Bool(M,TEXT("use_cancellable"))) return C.Fail(TEXT("cancel_denied"));
		if (!Bool(M,TEXT("equipment_grant")) && !Bool(*Obj(M,TEXT("program")),TEXT("protected"))) Members.Add(Key);
	}
	if (Members.IsEmpty()) return C.Fail(TEXT("inactive_action"));
	for (const auto& Key : Members)
		if (!E.End(Key,C.Now)) return false;
	if (!E.Reconcile()) return false;
	C.Output=Clone(A);
	C.Output->SetNumberField(TEXT("count"),Members.Num());
	C.Emit(TEXT("effect_use_cancelled"),*C.Output);
	return true;
}

static bool Levels(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	const auto Owner = Str(A,TEXT("owner")), Name = Str(A,TEXT("effect"));
	if (!Id(Owner) || !Id(Name) || ((C.bResolvedIntent || C.VisibleQuestions) && C.Issuer!=Owner)) return C.Fail(TEXT("access_denied"));
	double Total = 0;
	int32 Count = 0;
	for (const auto& Key : E.Ordered())
	{
		const auto& M = *Obj(E.Live,Key);
		if (!FamilyActive(M,TEXT("values")) || Str(M,TEXT("owner"))!=Owner || Str(M,TEXT("effect"))!=Name) continue;
		Total += Num(M,TEXT("level"),1);
		++Count;
	}
	if (!FMath::IsFinite(Total)) return C.Fail(TEXT("invalid_amount"));
	C.Output->SetNumberField(TEXT("value"),Total);
	C.Output->SetNumberField(TEXT("count"),Count);
	return true;
}

// Death is a selective member transition. Permanent retirement is handled
// separately and can remove the owning Attributes generation in the same plan.
static bool Death(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	if (!E.Barrier(&A)) return false;
	const auto Owner = Str(A,TEXT("owner"));
	const auto* Target = Obj(Ensure(C.State(TEXT("attributes")),TEXT("owners")),Owner);
	if (!Target || Int(*Target,TEXT("generation")) != Int(A,TEXT("generation"),-1)) return C.Fail(TEXT("stale_owner"));
	if (A.HasField(TEXT("owner_revision")) && Int(A,TEXT("owner_revision"),-1) != Int(*Target,TEXT("changes"))) return C.Fail(TEXT("stale_owner"));
	TArray<FString> Leaving;
	for (const auto& Key : E.Ordered())
	{
		const auto& M = *Obj(E.Live,Key);
		if (Str(M,TEXT("owner")) != Owner || Int(M,TEXT("generation")) != Int(*Target,TEXT("generation")) ||
			!Bool(*Obj(M,TEXT("program")),TEXT("ends_on_death"))) continue;
		if (Bool(M,TEXT("equipment_grant"))) return C.Fail(TEXT("active_item_grants"));
		Leaving.Add(Key);
	}
	for (const auto& Key : Leaving)
		if (!E.End(Key,C.Now)) return false;
	if (!E.Reconcile()) return false;
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetStringField(TEXT("owner"),Owner);
	C.Output->SetNumberField(TEXT("generation"),Int(*Target,TEXT("generation")));
	C.Output->SetNumberField(TEXT("count"),Leaving.Num());
	if (!Leaving.IsEmpty()) C.Emit(TEXT("effects_ended_on_death"),*C.Output);
	return true;
}

static bool Retire(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	const auto Owner = Str(A, TEXT("owner"));
	const auto* Attr = Obj(Ensure(C.State(TEXT("attributes")), TEXT("owners")), Owner);
	if (!Attr || Int(*Attr, TEXT("generation")) != Int(A, TEXT("generation"))) return C.Fail(TEXT("stale_owner"));
	// Only the inventory owner can withdraw equipment grants. A failed retirement leaves them intact.
	if (const auto* Items = Obj(*C.Root, TEXT("items")))
		if (const auto* Grants = Obj(*Items, TEXT("grants")))
			for (const auto& Pair : Grants->Values)
				if (Str(*Pair.Value->AsObject(), TEXT("owner")) == Owner) return C.Fail(TEXT("active_item_grants"));
	for (const auto& Key : E.Ordered())
		if (Str(*Obj(E.Live, Key), TEXT("owner")) == Owner && !E.End(Key, C.Now, false, true)) return false;
	auto& Cooldowns = Ensure(E.State, TEXT("cooldowns"));
	const FString Prefix = Owner + TEXT("/");
	for (auto It = Cooldowns.Values.CreateIterator(); It; ++It)
		if (It.Key().StartsWith(Prefix, ESearchCase::CaseSensitive)) It.RemoveCurrent();
	Ensure(E.State,TEXT("away")).RemoveField(Owner);
	return C.Run(TEXT("attribute_remove"), A) && E.Reconcile();
}
static bool Ready(FESGContext& C, const FJsonObject& A)
{
	const bool Restricted=C.bResolvedIntent || C.VisibleQuestions;
	if (Restricted && C.Issuer!=Str(A,TEXT("owner"))) return C.Fail(TEXT("access_denied"));
	FESGContext Trial;
	Trial.Root = Clone(*C.Root);
	Trial.Now = C.Now;
	Trial.Issuer = C.Issuer;
	Trial.Module = TEXT("effects");
	Trial.bResolvedIntent = Restricted;
	Trial.Scope = C.Scope;
	Trial.Request = C.Request;
	const bool ReadyNow = TryUse(Trial, A, Restricted ? nullptr : &C.Output.Get());
	C.Output->SetStringField(TEXT("status"), ReadyNow ? FString(TEXT("ready")) : Restricted ? FString(TEXT("refused")) : Trial.Error);
	C.Output->SetBoolField(TEXT("value"),C.Operation==TEXT("effect_hinders") ? !ReadyNow : ReadyNow);
	return true;
}
}
void RegisterESGEffectPrograms();
void RegisterESGEffects()
{
	RegisterESGEffectPrograms();
	FESGContext::Register(TEXT("effects"), TEXT("effect_alarm"), &ESGEffects::Alarm);
	FESGContext::Register(TEXT("effects"), TEXT("effect_schedule"), &ESGEffects::Schedule);
	FESGContext::Register(TEXT("effects"), TEXT("effect_calculation"), &ESGEffects::Calculation);
	FESGContext::Register(TEXT("effects"), TEXT("effect_capture"), &ESGEffects::CaptureReply);
	FESGContext::Register(TEXT("effects"), TEXT("effect_presence"), &ESGEffects::Presence);
	FESGContext::Register(TEXT("effects"), TEXT("effect_cues"), &ESGEffects::Cues);
	FESGContext::Register(TEXT("effects"), TEXT("effect_dispatch"), &ESGEffects::Dispatch);
	FESGContext::Register(TEXT("effects"), TEXT("effect_child"), &ESGEffects::Retry);
	FESGContext::Register(TEXT("effects"), TEXT("effect_retry"), &ESGEffects::Retry);
	FESGContext::Register(TEXT("effects"), TEXT("effect_suspend"), &ESGEffects::Recovery);
	FESGContext::Register(TEXT("effects"), TEXT("effect_import"), &ESGEffects::Recovery);
	FESGContext::Register(TEXT("effects"), TEXT("effect_unresolved"), &ESGEffects::Recovery);
	FESGContext::Register(TEXT("effects"), TEXT("effect_reconcile"), &ESGEffects::Recovery);
	FESGContext::Register(TEXT("effects"), TEXT("effect_recover"), &ESGEffects::Recovery);
	FESGContext::Register(TEXT("effects"), TEXT("effect_discard"), &ESGEffects::Recovery);
	FESGContext::Register(TEXT("effects"), TEXT("effect_define"), &ESGEffects::Define);
	FESGContext::Register(TEXT("effects"), TEXT("effect_apply"), &ESGEffects::Apply);
	FESGContext::Register(TEXT("effects"), TEXT("effect_hit"), &ESGEffects::Hit);
	FESGContext::Register(TEXT("effects"), TEXT("effect_settle"), &ESGEffects::Settle);
	FESGContext::Register(TEXT("effects"), TEXT("effect_advance"), &ESGEffects::Advance);
	FESGContext::Register(TEXT("effects"), TEXT("effect_stop"), &ESGEffects::Stop);
	FESGContext::Register(TEXT("effects"), TEXT("effect_keep"), &ESGEffects::Keep);
	FESGContext::Register(TEXT("effects"), TEXT("effect_repair_grant"), &ESGEffects::RepairGrant);
	FESGContext::Register(TEXT("effects"), TEXT("effect_amend"), &ESGEffects::Amend);
	FESGContext::Register(TEXT("effects"), TEXT("effect_remove"), &ESGEffects::Remove);
	FESGContext::Register(TEXT("effects"), TEXT("effect_find"), &ESGEffects::Find);
	FESGContext::Register(TEXT("effects"), TEXT("effect_left"), &ESGEffects::Find);
	FESGContext::Register(TEXT("effects"), TEXT("effect_stacks"), &ESGEffects::Find);
	FESGContext::Register(TEXT("effects"), TEXT("effect_labels"), &ESGEffects::Find);
	FESGContext::Register(TEXT("effects"), TEXT("effect_prepare"), &ESGEffects::Prepared);
	FESGContext::Register(TEXT("effects"), TEXT("effect_impact"), &ESGEffects::Prepared);
	FESGContext::Register(TEXT("effects"), TEXT("effect_try"), &ESGEffects::Simulate);
	FESGContext::Register(TEXT("effects"), TEXT("effect_preview"), &ESGEffects::Simulate);
	FESGContext::Register(TEXT("effects"), TEXT("effect_levels"), &ESGEffects::Levels);
	FESGContext::Register(TEXT("effects"), TEXT("effect_hinders"), &ESGEffects::Ready);
	FESGContext::Register(TEXT("effects"), TEXT("effect_use_def"), &ESGEffects::DefineUse);
	FESGContext::Register(TEXT("effects"), TEXT("effect_use"), &ESGEffects::Use);
	FESGContext::Register(TEXT("effects"), TEXT("effect_cancel_use"), &ESGEffects::CancelUse);
	FESGContext::Register(TEXT("effects"), TEXT("effect_death"), &ESGEffects::Death);
	FESGContext::Register(TEXT("effects"), TEXT("effect_retire"), &ESGEffects::Retire);
	FESGContext::Register(TEXT("effects"), TEXT("effect_ready"), &ESGEffects::Ready);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectDirectHitRoots, TEXT("UnrealExtendedSQLGameplay.Effects.DirectHitRoots"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectDirectHitRoots::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	if (!DB.Send(TEXT("ward"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":500}}},
		{"do":"attribute_add","owner":"hero","attributes":{"health":{"kind":"pool","amount":500}}},
		{"do":"effect_define","effect":"prick","on_tick":[{"attribute":"health","amount":-1}]},
		{"do":"effect_define","effect":"thorns","lifetime":"endless","alters":[{"attribute":"health","times":1}],
		 "starts":[{"on":"altered","whom":"striker","effect":"prick"}]},
		{"do":"effect_apply","owner":"wolf","origin":"wolf","effect":"thorns"}
	]})")).bAccepted) return false;
	const TCHAR* Attack=TEXT(R"({"do":"effect_hit","owner":"wolf","striker":"hero","attribute":"health","amount":-1})");
	auto Child=[](int32 Index)
	{
		return FString::Printf(TEXT(R"({"do":"effect_dispatch","child":"child_%d"})"),Index);
	};
	auto HasLimit=[](const FESGResult& Reply)
	{
		return Reply.Events.ContainsByPredicate([](const auto& V){return Str(*V->AsObject(),TEXT("event"))==TEXT("effect_child_limit");});
	};
	// Use several direct entries per plan. A request ID alone would merge their budgets.
	for (int32 Batch=0; Batch<9; ++Batch)
	{
		TArray<FString> Blows, Replies;
		for (int32 I=1; I<=8; ++I)
		{
			Blows.Add(Attack);
			Replies.Add(Child(Batch*8+I));
		}
		const auto Input=FString::Printf(TEXT(R"({"do":[%s]})"),*FString::Join(Blows,TEXT(",")));
		const auto Delivery=FString::Printf(TEXT(R"({"do":[%s]})"),*FString::Join(Replies,TEXT(",")));
		const auto Reply=DB.Send(*FString::Printf(TEXT("blows_%d"),Batch),*Input);
		if (!TestTrue(TEXT("No lifetime cap on unrelated hits"),Reply.bAccepted && !HasLimit(Reply))) return false;
		if (Batch==8 && !DB.Reopen()) return false;
		if (!DB.Send(*FString::Printf(TEXT("reflections_%d"),Batch),*Delivery).bAccepted) return false;
	}
	const TCHAR* Read=TEXT(R"({"do":"attribute_amount","owner":"hero","attribute":"health"})");
	TestEqual(TEXT("All 72 independent hits reflected"),Int(*Parse(DB.Send(TEXT("before"),Read).Output),TEXT("amount")),int64(428));

	DB.Send(TEXT("mirror"),TEXT(R"({"do":"effect_apply","owner":"hero","origin":"hero","effect":"thorns"})"));
	DB.Send(TEXT("start_chain"),Attack);
	for (int32 Depth=1; Depth<=8; ++Depth)
	{
		const auto Key=FString::Printf(TEXT("pass_%d"),Depth);
		const auto Body=Child(72+Depth);
		const auto Reply=DB.Send(*Key,*Body);
		if (!TestTrue(TEXT("Bound follows the original blow"),Reply.bAccepted && HasLimit(Reply)==(Depth==8))) return false;
		if (Depth==4)
		{
			if (!DB.Reopen()) return false;
			const auto Replay=DB.Send(*Key,*Body);
			TestTrue(TEXT("No second reflection on replay"),Replay.bReplay && Replay.Events.IsEmpty());
		}
	}
	DB.Send(TEXT("no_ninth"),*Child(81),0,TEXT("unknown_child"));
	TestEqual(TEXT("Four reflected hits on each side"),Int(*Parse(DB.Send(TEXT("after"),Read).Output),TEXT("amount")),int64(424));
	return true;
}
#endif
