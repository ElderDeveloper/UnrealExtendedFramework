// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGValidation.h"
#include "ESGWorld.h"
#include "ESGLootCustody.h"

namespace ESGLoot
{
using namespace ESG;
using FRow = TSharedRef<FJsonObject>;
using FList = TArray<TSharedPtr<FJsonValue>>;
constexpr int32 MaxActions = 128;
constexpr int32 MaxDraws = 4096;
constexpr int64 Exact = 9007199254740991LL;

static bool AllowedField(const FString& Key, bool Entry, bool Chance)
{
	if (Entry)
	{
		if (Key == (Chance ? TEXT("chance") : TEXT("weight"))) return true;
		for (const auto* K : {TEXT("count"),TEXT("min"),TEXT("max"),TEXT("count_rolls"),TEXT("value"),TEXT("quality"),TEXT("quality_min"),TEXT("quality_max"),TEXT("help_step"),TEXT("party_step")})
			if (Key == K) return true;
	}
	else for (const auto* K : {TEXT("gate"),TEXT("multiplier"),TEXT("picks"),TEXT("max_picks"),TEXT("most_value"),TEXT("quality_bias")}) if (Key == K) return true;
	return false;
}

// Overrides are field-wise and never switch an independent roll into a pool entry.
static bool Tier(const FJsonObject& Row, int32 Level, bool ExactTier, FRow& Result)
{
	const auto* ByLevel = Obj(Row,TEXT("by_level"));
	if (!ByLevel) return !Row.HasField(TEXT("by_level"));
	if (ByLevel->Values.Num() > 128) return false;
	TMap<FString,int32> Best;
	for (const auto& Pair : ByLevel->Values)
	{
		int32 At = 0;
		if (!LexTryParseString(At,*Pair.Key) || At < 0 || LexToString(At) != Pair.Key || Pair.Value->Type != EJson::Object) return false;
		for (const auto& Override : Pair.Value->AsObject()->Values)
		{
			if (!AllowedField(Override.Key,Row.HasField(TEXT("id")),Row.HasField(TEXT("chance"))) || Override.Value->Type != EJson::Number ||
				!FMath::IsFinite(Override.Value->AsNumber()) || Override.Value->AsNumber() < 0) return false;
			if (At > Level || (ExactTier && Level != At) || (Best.Contains(Override.Key) && Best[Override.Key] > At)) continue;
			Result->SetField(Override.Key,Override.Value);
			Best.Add(Override.Key,At);
		}
	}
	return true;
}
static bool TypedRange(const FJsonObject& Row, int32& Low, int32& High)
{
	const auto& Values = Arr(Row,TEXT("roll"));
	if (Values.Num() != 2 || Row.Values.Num() != 1) return false;
	for (const auto& V : Values)
		if (V->Type != EJson::Number || !FMath::IsFinite(V->AsNumber()) || FMath::Abs(V->AsNumber()) > 1000000 ||
			double(int32(V->AsNumber())) != V->AsNumber()) return false;
	Low = int32(Values[0]->AsNumber());
	High = int32(Values[1]->AsNumber());
	return Low <= High;
}
static bool AffixSpec(const FJsonObject& D)
{
	return Id(Str(D,TEXT("table"))) && OptionalIntegers(D,{TEXT("count")},1,32) && D.Values.Num() == 1 + int32(D.HasField(TEXT("count")));
}
static bool Embedded(const TSharedPtr<FJsonValue>& V, TArray<FString>& References, int32 Depth = 0)
{
	if (Depth > 12) return false;
	if (V->Type == EJson::Array)
	{
		for (const auto& Element : V->AsArray()) if (!Embedded(Element,References,Depth+1)) return false;
	}
	if (V->Type != EJson::Object) return true;
	const auto& Node = *V->AsObject();
	if (Node.HasField(TEXT("table")) && !Node.HasField(TEXT("do")))
	{
		if (!AffixSpec(Node)) return false;
		References.AddUnique(Str(Node,TEXT("table")));
		return true;
	}
	if (Node.HasField(TEXT("roll")) && !Node.HasField(TEXT("do")))
	{
		int32 Low, High;
		return TypedRange(Node,Low,High);
	}
	if (Node.HasField(TEXT("do")) && Str(Node,TEXT("do")).StartsWith(TEXT("loot_")) &&
		(Depth != 1 || Str(Node,TEXT("do")) != TEXT("loot_external"))) return false;
	for (const auto& Field : Node.Values) if (!Embedded(Field.Value,References,Depth+1)) return false;
	return true;
}
static bool References(const FJsonObject& Table, TArray<FString>& Keys)
{
	if (Table.HasField(TEXT("fallback"))) Keys.AddUnique(Str(Table,TEXT("fallback")));
	for (const auto& V : Arr(Table,TEXT("entries")))
	{
		const auto& E = *V->AsObject();
		if (E.HasField(TEXT("table"))) Keys.AddUnique(Str(E,TEXT("table")));
		if (E.HasField(TEXT("affixes")) && !Embedded(E.TryGetField(TEXT("affixes")),Keys)) return false;
		if (E.HasField(TEXT("actions")) && !Embedded(E.TryGetField(TEXT("actions")),Keys)) return false;
	}
	return true;
}

static bool GradeMap(const FJsonObject& D, const FString& Field, bool Price)
{
	if (!D.HasField(Field)) return true;
	const auto* Map = Obj(D,Field);
	if (!Map || Map->Values.Num() > 256) return false;
	for (const auto& Pair : Map->Values)
	{
		int32 Grade;
		if (!LexTryParseString(Grade,*Pair.Key) || Grade < 0 || Grade > 255 || LexToString(Grade) != Pair.Key ||
			Num(*Map,Pair.Key,-1) < 0 || (Price && (Int(*Map,Pair.Key,-1) < 0 || Int(*Map,Pair.Key) > 1000000000))) return false;
	}
	return true;
}
static void Bump(FJsonObject& Counter)
{
	Counter.SetNumberField(TEXT("revision"), Int(Counter,TEXT("revision")) + 1);
	if (!Counter.HasField(TEXT("generation"))) Counter.SetNumberField(TEXT("generation"),1);
}
static bool Condition(FESGContext& C, const FJsonObject& E, bool& Pass)
{
	Pass = true;
	if (!E.HasField(TEXT("only_when"))) return true;
	FESGContext Query;
	Query.Issuer = C.Issuer;
	Query.SqlAnswers = C.SqlAnswers;
	Query.VisibleQuestions = C.VisibleQuestions;
	Query.CallingFeature = TEXT("loot");
	Query.Root = C.Root;
	Query.Authority = C.Authority;
	Query.bResolvedIntent = C.bResolvedIntent;
	Query.Scope = C.Scope;
	Query.Now = C.Now;
	Query.Events = C.Events;
	FJsonObject Test;
	Test.SetField(TEXT("when"), E.TryGetField(TEXT("only_when")));
	const bool Answered = Query.Run(TEXT("rule_evaluate"),Test);
	C.bLiveQuestion |= Query.bLiveQuestion;
	if (!Answered || Str(*Query.Output,TEXT("answer")) == TEXT("unknown")) return C.Fail(TEXT("eligibility_unknown"));
	Pass = Str(*Query.Output,TEXT("answer")) == TEXT("true");
	return true;
}

static bool Trial(const FESGContext& Context, const FList& Steps, FString& Reason)
{
	FESGContext View;
	View.Issuer = Context.Issuer;
	View.SqlAnswers = Context.SqlAnswers;
	View.VisibleQuestions = Context.VisibleQuestions;
	View.CallingFeature = TEXT("loot");
	View.Request = Context.Request;
	View.Scope = Context.Scope;
	View.Authority = Context.Authority;
	View.bResolvedIntent = Context.bResolvedIntent;
	View.Root = Clone(*Context.Root);
	View.Now = Context.Now;
	View.Module = TEXT("loot");
	View.State(TEXT("loot")).SetBoolField(TEXT("checking"), true);
	for (const auto& V : Steps)
	{
		const auto& Action = *V->AsObject();
		if (!View.Run(Str(Action,TEXT("do")),Action)) { Reason = View.Error; return false; }
	}
	return true;
}
static int64 Minimum(const FJsonObject& E)
{
	const auto& Steps = Arr(E,TEXT("actions"));
	const bool Item = Steps.Num() == 1 && Steps[0]->Type == EJson::Object && Str(*Steps[0]->AsObject(),TEXT("do")) == TEXT("item_give");
	const int64 Default = Item ? Int(*Steps[0]->AsObject(),TEXT("count"),1) : 1;
	return Int(E,TEXT("min"),Int(E,TEXT("count"),Default));
}
static bool Legal(const FJsonObject& E, bool Effective = false)
{
	if (!OptionalIds(E, {TEXT("pity_scope"),TEXT("limit_by")}) || !OptionalIntegers(E,{TEXT("generation"),TEXT("pity_generation")},1) ||
		!OptionalIntegers(E,{TEXT("expected_revision"),TEXT("pity_revision")},0) || !OptionalIntegers(E,{TEXT("quality"),TEXT("quality_min"),TEXT("quality_max")},0,255) ||
		!OptionalFields(E,EJson::Object,{TEXT("affixes"),TEXT("by_level"),TEXT("only_when")}) || !OptionalFields(E,EJson::Boolean,{TEXT("mandatory")}) ||
		(E.HasField(TEXT("limit_by")) && Str(E,TEXT("limit_by")) != TEXT("units") && Str(E,TEXT("limit_by")) != TEXT("awards")) ||
		(E.HasField(TEXT("quality")) && (E.HasField(TEXT("quality_min")) || E.HasField(TEXT("quality_max")))) ||
		(E.HasField(TEXT("quality_max")) && (!E.HasField(TEXT("quality_min")) || Int(E,TEXT("quality_max")) < Int(E,TEXT("quality_min")))) ||
		(E.HasField(TEXT("affixes")) && !AffixSpec(*Obj(E,TEXT("affixes")))) || !GradeMap(E,TEXT("quality_values"),true) ||
		(Bool(E,TEXT("mandatory")) && (Num(E,TEXT("chance")) != 1. || Arr(E,TEXT("actions")).IsEmpty() || E.HasField(TEXT("table")))) ||
		!OptionalIntegers(E, {TEXT("min"), TEXT("max"), TEXT("count"), TEXT("count_rolls"), TEXT("most_times"), TEXT("help_after")}, 1, 1000000)
		|| !OptionalIntegers(E, {TEXT("value")}, 0, 1000000000) || !OptionalIntegers(E, {TEXT("sort")})
		|| !OptionalFields(E, EJson::Number, {TEXT("chance"), TEXT("weight"), TEXT("help_step"), TEXT("party_step")})
		|| !OptionalFields(E, EJson::Boolean, {TEXT("again"), TEXT("eligible"), TEXT("divisible")})
		|| !OptionalIds(E, {TEXT("scope"), TEXT("group"), TEXT("table")}) || (E.HasField(TEXT("table")) && E.HasField(TEXT("actions")))) return false;
	const double Chance = Num(E, TEXT("chance")), Weight = Num(E, TEXT("weight"));
	const int64 Low = Minimum(E), High = Int(E, TEXT("max"), Low);
	if (!Id(Str(E, TEXT("id"))) || E.HasField(TEXT("chance")) == E.HasField(TEXT("weight")) || !(E.HasField(TEXT("chance")) ? ((Effective ? Chance >= 0 : Chance > 0) && Chance <= 1) : (Effective ? Weight >= 0 : Weight > 0))
		|| Low < 1 || High < Low || High > 1000000 || Num(E, TEXT("help_step")) < 0 || Num(E, TEXT("party_step")) < 0
		|| Int(E, TEXT("count_rolls"), 1) < 1 || Int(E, TEXT("count_rolls"), 1) > 64
		|| Int(E, TEXT("value")) < 0 || Int(E, TEXT("value")) > 1000000000 || Int(E, TEXT("most_times"), 1) < 1) return false;
	if ((!E.HasField(TEXT("table")) && !E.HasTypedField<EJson::Array>(TEXT("actions"))) || Arr(E,TEXT("actions")).Num() > MaxActions) return false;
	if (E.HasField(TEXT("table")) && (High > 64 || E.HasField(TEXT("most_times")) || E.HasField(TEXT("affixes")) || E.HasField(TEXT("quality")) || E.HasField(TEXT("quality_min")))) return false;
	for (const auto& V : Arr(E, TEXT("actions")))
	{
		if (V->Type != EJson::Object) return false;
		const auto& Action = *V->AsObject();
		const FString Op = Str(Action, TEXT("do"));
		if (!Id(Op) || (Op.StartsWith(TEXT("loot_")) && (Op != TEXT("loot_external") || !Id(Str(Action, TEXT("grant")))))) return false;
	}
	return true;
}

static bool Validate(FESGContext& C, const FJsonObject& Table)
{
	if (Int(Table,TEXT("max_picks"),Int(Table,TEXT("picks"),1)) < Int(Table,TEXT("picks"),1) || Int(Table,TEXT("max_picks"),Int(Table,TEXT("picks"),1)) > 128 ||
		!OptionalIds(Table,{TEXT("fallback")}) || !OptionalFields(Table,EJson::Object,{TEXT("by_level")}) || !GradeMap(Table,TEXT("qualities"),false) ||
		!OptionalFields(Table, EJson::Number, {TEXT("gate"), TEXT("multiplier"),TEXT("quality_bias")}) || Num(Table,TEXT("quality_bias"),1) < 0 || !OptionalIntegers(Table, {TEXT("picks"), TEXT("max_picks"), TEXT("most_value")}, 0)
		|| Num(Table, TEXT("gate"), 1) < 0 || Num(Table, TEXT("gate"), 1) > 1 || Int(Table, TEXT("most_value")) < 0 ||
		Num(Table, TEXT("multiplier"), 1) < 0 || Arr(Table, TEXT("entries")).IsEmpty() || Arr(Table, TEXT("entries")).Num() > 256) return C.Fail(TEXT("invalid_table"));
	TSet<FString> IDs;
	for (const auto& V : Arr(Table, TEXT("entries")))
	{
		if (V->Type != EJson::Object || !Legal(*V->AsObject())) return C.Fail(TEXT("invalid_entry"));
		const auto& Row = *V->AsObject();
		if (const auto* Levels = Obj(Row,TEXT("by_level")))
		{
			for (const auto& Pair : Levels->Values)
			{
				int32 Level;
				if (!LexTryParseString(Level,*Pair.Key)) return C.Fail(TEXT("invalid_level"));
				auto Test = Clone(Row);
				if (!Tier(Row,Level,false,Test) || !Legal(*Test,true)) return C.Fail(TEXT("invalid_level"));
			}
		}
		const auto ID = Str(*V->AsObject(), TEXT("id"));
		if (IDs.Contains(ID)) return C.Fail(TEXT("duplicate_entry"));
		IDs.Add(ID);
	}
	if (const auto* Levels = Obj(Table,TEXT("by_level")))
	{
		for (const auto& Pair : Levels->Values)
		{
			int32 Level;
			if (!LexTryParseString(Level,*Pair.Key)) return C.Fail(TEXT("invalid_level"));
			auto Test = Clone(Table);
			if (!Tier(Table,Level,false,Test) || Num(*Test,TEXT("gate"),1) > 1 ||
				!OptionalIntegers(*Test,{TEXT("picks"),TEXT("max_picks")},0,128) || !OptionalIntegers(*Test,{TEXT("most_value")},0) ||
				Int(*Test,TEXT("max_picks"),Int(*Test,TEXT("picks"),1)) < Int(*Test,TEXT("picks"),1)) return C.Fail(TEXT("invalid_level"));
		}
	}
	TArray<FString> Keys;
	return References(Table,Keys) || C.Fail(TEXT("invalid_reward"));
}
static bool Define(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("denied"));
	const auto Table = Str(A, TEXT("table"));
	if (!Id(Table) || !Validate(C, A)) return C.Fail(TEXT("invalid_table"));
	auto& Catalog = Ensure(C.State(TEXT("loot")), TEXT("catalog"));
	Catalog.SetObjectField(Table, Clone(A));
	TSet<FString> Visiting;
	int32 Remaining = 512;
	TFunction<bool(const FString&)> Check = [&](const FString& Key)
	{
		const auto* Node = Obj(Catalog, Key);
		if (!Node || Visiting.Contains(Key) || Visiting.Num() >= 8 || --Remaining < 0) return C.Fail(TEXT("invalid_child"));
		Visiting.Add(Key);
		TArray<FString> Keys;
		if (!References(*Node,Keys)) return C.Fail(TEXT("invalid_reward"));
		for (const auto& KeyID : Keys) if (!Check(KeyID)) return false;
		Visiting.Remove(Key);
		return true;
	};
	if (!Check(Table)) return false;
	return true;
}

static bool HasCode(const FJsonObject& Row, const FString& Key, const FString& Expected)
{
	return Arr(Row,Key).ContainsByPredicate([&](const auto& V){ return V->Type == EJson::String && V->AsString() == Expected; });
}

static bool Source(FESGContext& C, const FJsonObject& A)
{
	auto& State = C.State(TEXT("loot"));
	if (C.bResolvedIntent) return C.Fail(TEXT("denied"));
	auto& Sources = Ensure(State,TEXT("sources"));
	const auto Name = Str(A,TEXT("source"));
	const bool Create = C.Operation == TEXT("loot_source");
	if (!Id(Name) || !A.HasField(TEXT("players")) || !IdList(A,TEXT("players")) || Arr(A,TEXT("players")).Num() > 128 ||
		!OptionalFields(A,EJson::Boolean,{TEXT("shared")}) || Create == Sources.HasField(Name)) return C.Fail(TEXT("invalid_source"));
	auto& Record = Ensure(Sources,Name);
	const int64 Generation = Int(Record,TEXT("generation"));
	if (!Create && (Int(A,TEXT("generation")) != Generation || Int(A,TEXT("revision")) != Int(Record,TEXT("revision")))) return C.Fail(TEXT("stale_source"));
	if (C.Operation != TEXT("loot_access"))
	{
		if (const auto* Slots = Obj(Record,TEXT("rolls")))
			for (const auto& Pair : Slots->Values)
			{
				const auto* R = Obj(Ensure(State,TEXT("rolls")),Pair.Value->AsString());
				if (!R || (Str(*R,TEXT("status")) != TEXT("paid") && Str(*R,TEXT("status")) != TEXT("expired")))
					return C.Fail(TEXT("source_busy"));
			}
		Record.SetBoolField(TEXT("shared"),Bool(A,TEXT("shared"),Bool(Record,TEXT("shared"))));
		Record.SetNumberField(TEXT("generation"),Generation+1);
		Record.RemoveField(TEXT("rolls"));
	}
	Record.SetNumberField(TEXT("revision"),Int(Record,TEXT("revision"))+1);
	Record.SetArrayField(TEXT("players"),Arr(A,TEXT("players")));
	C.Output->SetStringField(TEXT("source"),Name);
	C.Output->SetNumberField(TEXT("generation"),Int(Record,TEXT("generation")));
	C.Output->SetNumberField(TEXT("revision"),Int(Record,TEXT("revision")));
	C.Emit(TEXT("loot_source_changed"),*C.Output);
	return true;
}

bool Authorized(FESGContext& C, const FJsonObject& R, const FJsonObject& A)
{
	if (!Bool(R,TEXT("shared")) && Str(R,TEXT("owner")) != C.Issuer) return false;
	if (!R.HasField(TEXT("source"))) return true;
	const auto* S = Obj(Ensure(C.State(TEXT("loot")),TEXT("sources")),Str(R,TEXT("source")));
	return S && (!R.HasField(TEXT("roster")) || HasCode(R,TEXT("roster"),C.Issuer)) && HasCode(*S,TEXT("players"),C.Issuer) && Int(*S,TEXT("generation")) == Int(R,TEXT("generation")) &&
		Int(A,TEXT("generation")) == Int(R,TEXT("generation")) && (!A.HasField(TEXT("access_revision")) || Int(A,TEXT("access_revision")) == Int(*S,TEXT("revision")));
}

static bool Settings(const FJsonObject& A)
{
	return OptionalIntegers(A,{TEXT("level")},0,MAX_int32) && OptionalIntegers(A,{TEXT("stream_version")},1,2) &&
		OptionalIntegers(A,{TEXT("resolver_version")},1,1) && OptionalIntegers(A,{TEXT("catalog_version"),TEXT("policy_version")},1) &&
		OptionalIntegers(A,{TEXT("choose"),TEXT("offer_size")},0,128) && OptionalIntegers(A,{TEXT("party")},1,10000) &&
		OptionalFields(A,EJson::Boolean,{TEXT("exact_tier"),TEXT("preflight"),TEXT("allow_fewer")}) && IdList(A,TEXT("exclude_on")) &&
		OptionalFields(A,EJson::Number,{TEXT("fortune"),TEXT("amount_multiplier")}) && Num(A,TEXT("amount_multiplier"),1) >= 0 && Num(A,TEXT("fortune")) >= 0 &&
		(!Bool(A,TEXT("exact_tier")) || Int(A,TEXT("level")) <= 4) && (!A.HasField(TEXT("offer_size")) || Int(A,TEXT("offer_size")) >= Int(A,TEXT("choose")));
}

static int32 InitialSeed(const FJsonObject& A, const FString& Audience)
{
	if (Int(A,TEXT("stream_version"),1) == 1) return int32(Int(A,TEXT("seed")));
	const FString Key = TEXT("loot_v2|") + Str(A,TEXT("roll")) + TEXT("|") + Audience + TEXT("|") + LexToString(Int(A,TEXT("seed")));
	return int32(ESG::World::Draw(Key,MAX_uint32));
}

static bool Reset(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("denied"));
	const auto Scope = Str(A,TEXT("scope"),C.Issuer), Group = Str(A,TEXT("group"));
	if (!Id(Scope) || !Id(Group)) return C.Fail(TEXT("invalid_counter"));
	auto& Counters = Ensure(C.State(TEXT("loot")),TEXT("counters"));
	const auto Key = Scope + TEXT("/") + Group;
	const auto* Prior = Obj(Counters,Key);
	if (!Prior || Int(*Prior,TEXT("generation"),1) != Int(A,TEXT("generation")) || Int(*Prior,TEXT("revision")) != Int(A,TEXT("revision"),-1)) return C.Fail(TEXT("stale_counter"));
	if (Int(*Prior,TEXT("reserved")) || Int(*Prior,TEXT("open")) || Int(*Prior,TEXT("pending"))) return C.Fail(TEXT("counter_busy"));
	auto Next = MakeShared<FJsonObject>();
	Next->SetNumberField(TEXT("generation"),Int(*Prior,TEXT("generation"),1)+1);
	Next->SetNumberField(TEXT("revision"),Int(*Prior,TEXT("revision"))+1);
	Counters.SetObjectField(Key,Next);
	C.Output = Clone(*Next);
	C.Output->SetStringField(TEXT("scope"),Scope);
	C.Output->SetStringField(TEXT("group"),Group);
	C.Emit(TEXT("loot_counter_reset"),*C.Output);
	return true;
}

struct FResolver
{
	FESGContext& C;
	const FJsonObject& Args;
	FJsonObject& Counters;
	FRandomStream Stream;
	FList Options, Trace;
	TSet<FString> Selected;
	TMap<FString,int64> InitialRevisions;
	TArray<int64> Limits;
	int32 Visits = 0, Draws = 0, Actions = 0, Fields = 0;
	bool Choice, Forecast;
	const FJsonObject* Snapshot = nullptr;
	FString Path;

	FResolver(FESGContext& Context, const FJsonObject& Input, FJsonObject& Tally, int32 Seed)
		: C(Context), Args(Input), Counters(Tally), Stream(Seed), Choice(Int(Args, TEXT("choose")) > 0),
		Forecast(Context.Operation == TEXT("loot_forecast")) {}

	const FJsonObject* Named(const FString& Name) const
	{
		return Obj(Snapshot ? *Snapshot : Ensure(C.State(TEXT("loot")),TEXT("catalog")),Name);
	}
	void Skip(const FString& Key, const FString& Why)
	{
		if (Forecast || Trace.Num() >= 96) return;
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("entry"),Key);
		Row->SetStringField(TEXT("reason"),Why);
		Row->SetStringField(TEXT("path"),Path.Left(96));
		Trace.Add(MakeShared<FJsonValueObject>(Row));
	}
	double Draw(const FString& Key, const FString& Kind, double High = 1, double Low = 0)
	{
		if (++Draws > MaxDraws) { C.Fail(TEXT("loot_budget")); return 0; }
		const double U = Stream.GetFraction();
		if (!Forecast && Trace.Num() < 96)
		{
			auto Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("ordinal"), Draws);
			Row->SetStringField(TEXT("entry"), Key);
			Row->SetStringField(TEXT("kind"), Kind);
			Row->SetStringField(TEXT("path"), Path.Left(96));
			Row->SetNumberField(TEXT("draw"), U);
			Row->SetNumberField(TEXT("low"), Low);
			Row->SetNumberField(TEXT("high"), High);
			Trace.Add(MakeShared<FJsonValueObject>(Row));
		}
		return U;
	}
	int32 Range(int32 Low, int32 High, const FString& Key)
	{
		return Low == High ? Low : Low + int32(Draw(Key, TEXT("range"), High, Low) * (High - Low + 1));
	}
	FString Group(const FJsonObject& E, bool Pity = false) const
	{
		const auto Scope = Str(E,TEXT("scope"),Str(Args,TEXT("holder"),C.Issuer));
		return (Pity ? Str(E,TEXT("pity_scope"),Scope) : Scope) + TEXT("/") + Str(E, TEXT("group"), Str(E, TEXT("id")));
	}
	bool Check(const FJsonObject& E)
	{
		for (const bool Pity : {false,true})
		{
			const auto Key = Group(E,Pity);
			auto& D = Ensure(Counters,Key);
			if (!InitialRevisions.Contains(Key)) InitialRevisions.Add(Key,Int(D,TEXT("revision")));
			const auto Generation = Pity ? TEXT("pity_generation") : TEXT("generation");
			const auto Revision = Pity ? TEXT("pity_revision") : TEXT("expected_revision");
			if ((E.HasField(Generation) && Int(E,Generation) != Int(D,TEXT("generation"),1)) ||
				(E.HasField(Revision) && Int(E,Revision) != InitialRevisions.FindChecked(Key))) return C.Fail(TEXT("stale_counter"));
			if (!Pity && D.HasField(TEXT("limit_by")) && Str(D,TEXT("limit_by")) != Str(E,TEXT("limit_by"),TEXT("awards"))) return C.Fail(TEXT("counter_conflict"));
			if (!Pity && D.HasField(TEXT("maximum")) && E.HasField(TEXT("most_times")) && Int(D,TEXT("maximum")) != Int(E,TEXT("most_times"))) return C.Fail(TEXT("counter_conflict"));
		}
		return true;
	}
	void Miss(const FString& Key, int64 After)
	{
		auto& Counter = Ensure(Counters,Key);
		const int64 N = Int(Counter,TEXT("misses")) + 1;
		Counter.SetNumberField(TEXT("misses"),N);
		if (N >= After && !Counter.HasField(TEXT("due")))
		{
			auto& Clock = Ensure(Counters,TEXT("timeline"));
			Clock.SetNumberField(TEXT("order"),Int(Clock,TEXT("order")) + 1);
			Counter.SetNumberField(TEXT("due"),Int(Clock,TEXT("order")));
		}
		Bump(Counter);
	}
	int64 Room(const FJsonObject& E)
	{
		const auto& Counts = Ensure(Counters, Group(E));
		const int64 Max = Int(E,TEXT("most_times"),Int(Counts,TEXT("maximum"),Exact));
		return Max - Int(Counts,TEXT("issued")) - Int(Counts,TEXT("reserved"));
	}
	bool Allowed(const FJsonObject& E, double Scale)
	{
		if (Choice && Selected.Contains(Group(E))) return false;
		if (Room(E) <= 0 || !Bool(E,TEXT("eligible"),true)) return false;
		const auto& Pity = Ensure(Counters,Group(E,true));
		if (Int(Pity,TEXT("pending")) && E.HasField(TEXT("help_after"))) return false;
		if (E.HasField(TEXT("table")) || E.HasField(TEXT("quality_values"))) return true;
		const double Units = FMath::FloorToDouble(Scale * Minimum(E));
		const double Need = Bool(E,TEXT("divisible")) ? 1. : FMath::Max(1.,Units);
		if (Str(E,TEXT("limit_by")) == TEXT("units") && Need > Room(E)) return false;
		for (int64 Limit : Limits) if (Num(E,TEXT("value")) * Need > Limit) return false;
		return true;
	}
	bool Quality(const FJsonObject& Table, const FJsonObject& E, int32& Grade, bool Sample)
	{
		const int32 Low = Int(E,TEXT("quality_min"),Int(E,TEXT("quality"),-1)), High = Int(E,TEXT("quality_max"),Low);
		Grade = Low;
		if (High == Low) return true;
		const auto* Weights = Obj(Table,TEXT("qualities"));
		double Total = 0;
		TArray<double> Sum;
		for (int32 Q=Low; Q<=High; ++Q)
		{
			const double Base = Weights ? Num(*Weights,LexToString(Q)) : 1.;
			Total += Base * (Q == Low ? 1. : FMath::Pow(Num(Table,TEXT("quality_bias"),1),double(Q-Low)));
			Sum.Add(Total);
		}
		if (Total <= 0 || !FMath::IsFinite(Total)) return C.Fail(TEXT("invalid_quality"));
		if (Sample)
		{
			const double Pick = Draw(Str(E,TEXT("id")),TEXT("quality"),Total) * Total;
			const int32 I = Sum.IndexOfByPredicate([Pick](double X){ return Pick < X; });
			if (I == INDEX_NONE) return C.Fail(TEXT("invalid_quality"));
			Grade = Low + I;
		}
		return true;
	}
	bool Affixes(const FJsonObject& Spec, FList& Out, int64& Extra, FList& Checks)
	{
		const auto* T = Named(Str(Spec,TEXT("table")));
		if (!T) return C.Fail(TEXT("invalid_child"));
		FList Candidates;
		for (const auto& V : Arr(*T,TEXT("entries")))
		{
			if (++Visits > 2048) return C.Fail(TEXT("loot_budget"));
			auto Row = Clone(*V->AsObject());
			if (!Row->HasField(TEXT("weight")) || Row->HasField(TEXT("table")) || !Arr(*Row,TEXT("actions")).IsEmpty() ||
				!Tier(*V->AsObject(),Int(Args,TEXT("level")),Bool(Args,TEXT("exact_tier")),Row) || !Legal(*Row,true)) return C.Fail(TEXT("invalid_affix"));
			if (!Bool(*Row,TEXT("eligible"),true) || Num(*Row,TEXT("weight")) <= 0) continue;
			bool Pass;
			if (!Condition(C,*Row,Pass)) return false;
			if (Pass) Candidates.Add(MakeShared<FJsonValueObject>(Row));
		}
		Candidates.Sort([](const auto& A, const auto& B)
		{
			return Str(*A->AsObject(),TEXT("id")).Compare(Str(*B->AsObject(),TEXT("id")), ESearchCase::CaseSensitive) < 0;
		});
		const int32 Count = Int(Spec,TEXT("count"),1);
		if (Candidates.Num() < Count) return C.Fail(TEXT("short_affix_pool"));
		for (int32 I=0; I<Count; ++I)
		{
			double Total = 0;
			for (const auto& V : Candidates) Total += Num(*V->AsObject(),TEXT("weight"));
			if (!FMath::IsFinite(Total) || Total <= 0) return C.Fail(TEXT("invalid_weight"));
			const double Pick = Draw(Str(Spec,TEXT("table")),TEXT("affix"),Total)*Total;
			double Sum = 0;
			const int32 J = Candidates.IndexOfByPredicate([&](const auto& V){ Sum += Num(*V->AsObject(),TEXT("weight")); return Pick < Sum; });
			if (J == INDEX_NONE) return C.Fail(TEXT("invalid_weight"));
			const auto& Chosen = *Candidates[J]->AsObject();
			if (Chosen.HasField(TEXT("only_when"))) Checks.Add(Chosen.TryGetField(TEXT("only_when")));
			Out.Add(MakeShared<FJsonValueString>(Str(Chosen,TEXT("id"))));
			Extra += Int(Chosen,TEXT("value"));
			Candidates.RemoveAt(J);
		}
		return true;
	}
	bool Expand(TSharedPtr<FJsonValue>& V, const FString& ID, int64& Extra, FList& Checks, int32 Depth = 0)
	{
		if (++Fields > 8192 || Depth > 12) return C.Fail(TEXT("loot_budget"));
		if (V->Type == EJson::Array)
		{
			FList List = V->AsArray();
			for (auto& Child : List) if (!Expand(Child, ID, Extra, Checks, Depth+1)) return false;
			V = MakeShared<FJsonValueArray>(MoveTemp(List));
		}
		else if (V->Type == EJson::Object)
		{
			auto& Node = *V->AsObject();
			if (Node.HasField(TEXT("roll")) && !Node.HasField(TEXT("do")))
			{
				int32 Low,High;
				if (!TypedRange(Node,Low,High)) return C.Fail(TEXT("invalid_range"));
				V = MakeShared<FJsonValueNumber>(Range(Low,High,ID));
			}
			else if (Node.HasField(TEXT("table")) && !Node.HasField(TEXT("do")))
			{
				FList List;
				if (!AffixSpec(Node) || !Affixes(Node,List,Extra,Checks)) return C.Fail(TEXT("invalid_affix"));
				V = MakeShared<FJsonValueArray>(MoveTemp(List));
			}
			else for (const auto& Key : ESG::World::SortedKeys(Node))
				if (!Expand(Node.Values.FindChecked(Key),ID,Extra,Checks,Depth+1)) return false;
		}
		return true;
	}

	bool Award(const FJsonObject& Table, const FJsonObject& E, double Scale, int32 Depth)
	{
		const auto ID = Str(E,TEXT("id"));
		TGuardValue<FString> Nested(Path,Path + TEXT("/") + ID);
		const int32 Low = Minimum(E), High = Int(E,TEXT("max"),Low);
		const int32 Samples = Int(E,TEXT("count_rolls"),1);
		int32 Sum = 0;
		for (int32 I=0; I<Samples; ++I) Sum += Range(Low,High,ID);
		const int32 Units = (Sum + Samples/2) / Samples;
		if (E.HasField(TEXT("table")))
		{
			const auto* Child = Named(Str(E,TEXT("table")));
			if (!Child || Units > 64) return C.Fail(TEXT("invalid_child"));
			if (E.HasField(TEXT("only_when"))) Guards.Add(E.TryGetField(TEXT("only_when")));
			for (int32 I=0; I<Units; ++I) if (!Resolve(*Child,Scale,Depth+1)) return false;
			if (E.HasField(TEXT("only_when"))) Guards.Pop();
			return true;
		}
		const double Product = Units * Scale;
		if (!FMath::IsFinite(Product) || Product < 0 || Product > 1000000) return C.Fail(TEXT("invalid_count"));
		int32 Count = int32(Product);
		if (Product > Count && Draw(ID,TEXT("fraction"),Product-Count) < Product-Count) ++Count;
		if (!Count || Arr(E,TEXT("actions")).IsEmpty()) { Skip(ID,TEXT("empty")); return true; }
		int32 Grade;
		if (!Quality(Table,E,Grade,true)) return false;
		int64 Price = Int(E,TEXT("value"));
		if (const auto* Prices = Obj(E,TEXT("quality_values"))) Price = Int(*Prices,LexToString(Grade),Price);
		int64 Extra = 0;
		FList AffixIDs, Steps;
		FList Checks = Guards;
		if (E.HasField(TEXT("only_when"))) Checks.Add(E.TryGetField(TEXT("only_when")));
		if (const auto* Spec = Obj(E,TEXT("affixes")); Spec && !Affixes(*Spec,AffixIDs,Extra,Checks)) return false;
		if (Actions + Arr(E,TEXT("actions")).Num() > MaxActions || Options.Num() >= 128) return C.Fail(TEXT("loot_budget"));
		for (const auto& V : Arr(E,TEXT("actions")))
		{
			auto Step = Clone(*V->AsObject());
			for (const auto& Key : ESG::World::SortedKeys(*Step))
			{
				auto& Field = Step->Values.FindChecked(Key);
				if ((Field->Type == EJson::Array || Field->Type == EJson::Object) && !Expand(Field,ID,Extra,Checks)) return false;
			}
			if (Str(*Step,TEXT("do")) == TEXT("item_give"))
			{
				if (Grade >= 0) Step->SetNumberField(TEXT("quality"),Grade);
				if (!AffixIDs.IsEmpty())
				{
					if (!OptionalFields(*Step,EJson::Object,{TEXT("state")})) return C.Fail(TEXT("invalid_reward"));
					Ensure(*Step,TEXT("state")).SetArrayField(TEXT("affixes"),AffixIDs);
				}
			}
			Steps.Add(MakeShared<FJsonValueObject>(Step));
		}
		const bool UnitsLimit = Str(E,TEXT("limit_by")) == TEXT("units");
		int64 Fits = UnitsLimit ? Room(E) : Exact;
		for (const auto Limit : Limits)
		{
			if (Limit < Extra) Fits = 0;
			else if (Price > 0) Fits = FMath::Min(Fits,(Limit-Extra)/Price);
		}
		if (Count > Fits)
		{
			if (Fits <= 0 || !Bool(E,TEXT("divisible")) || Bool(E,TEXT("mandatory"))) { Skip(ID,TEXT("budget")); return true; }
			Count = int32(Fits);
		}
		for (const auto& V : Steps)
		{
			auto& Step = *V->AsObject();
			if (Bool(Step,TEXT("use_count")) || (Str(Step,TEXT("do")) == TEXT("item_give") && (Steps.Num() == 1 || !Step.HasField(TEXT("count")) || E.HasField(TEXT("count")) || E.HasField(TEXT("min")))))
				Step.SetNumberField(TEXT("count"),Count);
		}
		if (Bool(Args,TEXT("preflight")))
		{
			FString Reason;
			if (!Trial(C,Steps,Reason))
			{
				if (!HasCode(Args,TEXT("exclude_on"),Reason)) return C.Fail(TEXT("build_unknown"));
				Skip(ID,TEXT("build"));
				return true;
			}
		}
		const int64 Value = Price * Count + Extra;
		for (auto& Limit : Limits) Limit -= Value;
		Actions += Steps.Num();
		const auto Key = Group(E), PityKey = Group(E,true);
		auto& Counter = Ensure(Counters,Key);
		auto& Pity = Ensure(Counters,PityKey);
		const int64 Number = UnitsLimit ? Count : 1;
		if (Number > Room(E)) return C.Fail(TEXT("limit"));
		if (E.HasField(TEXT("most_times"))) Counter.SetNumberField(TEXT("maximum"),Int(E,TEXT("most_times")));
		Counter.SetStringField(TEXT("limit_by"),UnitsLimit ? TEXT("units") : TEXT("awards"));
		Counter.SetNumberField(TEXT("reserved"),Int(Counter,TEXT("reserved"))+Number);
		Bump(Counter);
		const bool Guaranteed = Int(Pity,TEXT("misses")) >= Int(E,TEXT("help_after"),MAX_int64);
		if (!Choice)
		{
			Pity.SetNumberField(TEXT("misses"),0);
			Pity.RemoveField(TEXT("due"));
		}
		else if (Guaranteed) Pity.SetNumberField(TEXT("pending"),Int(Pity,TEXT("pending"))+1);
		if (PityKey != Key)
		{
			Pity.SetNumberField(TEXT("open"), Int(Pity,TEXT("open"))+1);
			Bump(Pity);
		}
		auto Option = MakeShared<FJsonObject>();
		Option->SetStringField(TEXT("entry"),ID);
		Option->SetStringField(TEXT("counter"),Key);
		Option->SetStringField(TEXT("pity"),PityKey);
		Option->SetNumberField(TEXT("generation"),Int(Counter,TEXT("generation"),1));
		Option->SetNumberField(TEXT("pity_generation"),Int(Pity,TEXT("generation"),1));
		Option->SetBoolField(TEXT("guarantee"),Choice && Guaranteed);
		Option->SetNumberField(TEXT("hold"),Number);
		Option->SetStringField(TEXT("option"),FString::Printf(TEXT("option_%d"),Options.Num()+1));
		Option->SetNumberField(TEXT("count"),Count);
		Option->SetNumberField(TEXT("value"),Value);
		if (Grade >= 0) Option->SetNumberField(TEXT("quality"),Grade);
		if (!AffixIDs.IsEmpty()) Option->SetArrayField(TEXT("affixes"),AffixIDs);
		if (!Checks.IsEmpty()) Option->SetArrayField(TEXT("guards"),Checks);
		Option->SetArrayField(TEXT("actions"),Steps);
		Options.Add(MakeShared<FJsonValueObject>(Option));
		Selected.Add(Key);
		return C.Error.IsEmpty();
	}

	FList Guards;
	bool Resolve(const FJsonObject& Base, double Scale = 1, int32 Depth = 0)
	{
		if (Depth >= 8 || ++Visits > 2048 || Draws > MaxDraws) return C.Fail(TEXT("loot_budget"));
		const int32 Level = Int(Args,TEXT("level"));
		const bool ExactTier = Bool(Args,TEXT("exact_tier"));
		TSharedPtr<FJsonObject> AtLevel;
		if (Base.HasField(TEXT("by_level")))
		{
			auto Row = Clone(Base);
			if (!Tier(Base,Level,ExactTier,Row)) return C.Fail(TEXT("invalid_level"));
			AtLevel = Row;
		}
		const auto& Table = AtLevel ? *AtLevel : Base;
		const int64 Low = Int(Table,TEXT("picks"),1), High = Int(Table,TEXT("max_picks"),Low);
		if (Low < 0 || High < Low || High > 128) return C.Fail(TEXT("invalid_picks"));
		if (Depth == 0) Scale *= Num(Args,TEXT("amount_multiplier"),1);
		Scale *= Num(Table,TEXT("multiplier"),1);
		if (!FMath::IsFinite(Scale) || Scale < 0) return C.Fail(TEXT("invalid_count"));
		FList Entries;
		for (const auto& V : Arr(Table,TEXT("entries")))
		{
			if (++Visits > 2048) return C.Fail(TEXT("loot_budget"));
			auto Value = V;
			if (V->AsObject()->HasField(TEXT("by_level")))
			{
				auto Row = Clone(*V->AsObject());
				if (!Tier(*V->AsObject(),Level,ExactTier,Row) || !Legal(*Row,true)) return C.Fail(TEXT("invalid_level"));
				Value = MakeShared<FJsonValueObject>(Row);
			}
			const auto& E = *Value->AsObject();
			if (!Num(E,TEXT("chance"),Num(E,TEXT("weight")))) { Skip(Str(E,TEXT("id")),TEXT("disabled")); continue; }
			// A static exclusion must not query a live provider or rehearse a grant.
			if (!Bool(E,TEXT("eligible"),true))
			{
				if (Bool(E,TEXT("mandatory"))) return C.Fail(TEXT("impossible_guarantee"));
				Skip(Str(E,TEXT("id")),TEXT("ineligible"));
				continue;
			}
			int32 Grade;
			if (!Quality(Table,E,Grade,false)) return false;
			for (const auto& Step : Arr(E,TEXT("actions")))
			{
				// An outbox grant is a serialized instruction for the named service.
				// It never enters the local action registry or payment loop.
				const FString Op = Str(*Step->AsObject(),TEXT("do"));
				const bool External = Op == TEXT("loot_external");
				if (External != Id(Str(Args,TEXT("provider")))) return C.Fail(TEXT("mixed_delivery"));
				if (!External && ESG::OwnerOf(Op).IsEmpty() && !ESG::HasDefinedAction(C,*Step->AsObject()))
					return C.Fail(TEXT("missing_provider"));
			}
			bool Pass;
			if (!Condition(C,E,Pass)) return false;
			// Deterministic options can be screened before consuming a pool seat.
			// Rolled options must also pass the exact post-expansion check in Award.
			if (Pass && Choice && Bool(Args,TEXT("preflight")) && !E.HasField(TEXT("table")) && !E.HasField(TEXT("affixes")) &&
				!E.HasField(TEXT("quality_min")) && !E.HasField(TEXT("max")) && !Arr(E,TEXT("actions")).IsEmpty() &&
				!Arr(E,TEXT("actions")).ContainsByPredicate([](const auto& V)
				{
					const auto& Action = *V->AsObject();
					if (Str(Action,TEXT("do")) == TEXT("item_give") || Bool(Action,TEXT("use_count"))) return true;
					for (const auto& F : Action.Values) if (F.Value->Type == EJson::Object || F.Value->Type == EJson::Array) return true;
					return false;
				}))
			{
				FString Reason;
				if (!Trial(C,Arr(E,TEXT("actions")),Reason))
				{
					if (!HasCode(Args,TEXT("exclude_on"),Reason)) return C.Fail(TEXT("build_unknown"));
					Pass = false;
				}
			}
			if (!Pass)
			{
				if (Bool(E,TEXT("mandatory"))) return C.Fail(TEXT("impossible_guarantee"));
				Skip(Str(E,TEXT("id")),TEXT("ineligible"));
				continue;
			}
			Entries.Add(Value);
		}
		const double Gate = Num(Table,TEXT("gate"),1);
		if (Gate < 0 || Gate > 1) return C.Fail(TEXT("invalid_table"));
		if (!Gate || (Gate < 1 && Draw(TEXT("gate"),TEXT("gate"),Gate) >= Gate)) return C.Error.IsEmpty();
		Limits.Add(Int(Table,TEXT("most_value"),MAX_int64));
		Entries.Sort([](const auto& L, const auto& R)
		{
			const bool Required = Bool(*L->AsObject(),TEXT("mandatory"));
			if (Required != Bool(*R->AsObject(),TEXT("mandatory"))) return Required;
			const int64 A = Int(*L->AsObject(),TEXT("sort")), B = Int(*R->AsObject(),TEXT("sort"));
			return A != B ? A < B : Str(*L->AsObject(),TEXT("id")).Compare(Str(*R->AsObject(),TEXT("id")), ESearchCase::CaseSensitive) < 0;
		});
		FList Pool;
		for (const auto& V : Entries)
		{
			const auto& E = *V->AsObject();
			if (!Check(E)) return false;
			if (!Allowed(E,Scale))
			{
				if (Bool(E,TEXT("mandatory"))) return C.Fail(TEXT("impossible_guarantee"));
				Skip(Str(E,TEXT("id")),TEXT("unavailable"));
				continue;
			}
			if (E.HasField(TEXT("weight"))) { Pool.Add(V); continue; }
			const auto Key = Group(E,true);
			const int64 Misses = Int(Ensure(Counters,Key),TEXT("misses"));
			const double Chance = Num(E,TEXT("chance"));
			const double Raw = (Chance + Misses*Num(E,TEXT("help_step"))) * (1+Num(E,TEXT("party_step"))*(Int(Args,TEXT("party"),1)-1));
			if (!FMath::IsFinite(Raw)) return C.Fail(TEXT("invalid_weight"));
			const double Probability = 1-FMath::Pow(1-FMath::Clamp(Raw,0.,1.),1+Num(Args,TEXT("fortune"))/100);
			if (Chance >= 1 || Draw(Str(E,TEXT("id")),TEXT("chance"),Probability) < Probability || Misses >= Int(E,TEXT("help_after"),MAX_int64))
			{
				const auto Before = Options.Num();
				if (!Award(Table,E,Scale,Depth)) return false;
				if (Options.Num() == Before && Bool(E,TEXT("mandatory"))) return C.Fail(TEXT("impossible_guarantee"));
			}
			else if (!Choice && !Arr(E,TEXT("actions")).IsEmpty()) Miss(Key,Int(E,TEXT("help_after"),MAX_int64));
		}
		const int32 Picks = Pool.Num() ? Range(Low,High,TEXT("picks")) : 0;
		for (int32 I = 0; I<Picks; ++I)
		{
			double Total = 0;
			TArray<double> Weights;
			TMap<FString,int64> Groups;
			int32 Forced = INDEX_NONE;
			int64 First = MAX_int64;
			for (const auto& V : Pool)
			{
				const auto& E = *V->AsObject();
				const auto Key = Group(E,true);
				const auto& Tally = Ensure(Counters,Key);
				const int64 Misses = Int(Tally,TEXT("misses"));
				const double Weight = Allowed(E,Scale) ? Num(E,TEXT("weight"))*(1+Num(E,TEXT("help_step"))*Misses) : 0;
				if (Weight > 0 && !Arr(E,TEXT("actions")).IsEmpty() && (E.HasField(TEXT("help_step")) || E.HasField(TEXT("help_after"))))
				{
					const auto After = Int(E,TEXT("help_after"),MAX_int64);
					const auto Order = Int(Tally,TEXT("due"),MAX_int64-1);
					if (Misses >= After && Order < First) { Forced = Weights.Num(); First = Order; }
					Groups.Add(Key,After);
				}
				Total += Weight;
				Weights.Add(Total);
			}
			if (!FMath::IsFinite(Total)) return C.Fail(TEXT("invalid_weight"));
			if (Total <= 0) break;
			const double Pick = Draw(TEXT("pool"), Forced == INDEX_NONE ? TEXT("weight") : TEXT("forced"), Total)*Total;
			const int32 Index = Forced != INDEX_NONE ? Forced : Weights.IndexOfByPredicate([Pick](double N){ return N > Pick; });
			if (Index == INDEX_NONE) return C.Fail(TEXT("invalid_weight"));
			const auto& E = *Pool[Index]->AsObject();
			const auto Before = Options.Num();
			if (!Award(Table,E,Scale,Depth)) return false;
			if (!Choice && Options.Num() > Before)
			{
				Groups.Remove(Group(E,true));
				TArray<FString> Ordered;
				Groups.GetKeys(Ordered);
				Ordered.Sort();
				for (const auto& Key : Ordered)
				{
					const auto After = Groups.FindChecked(Key);
					if (Int(Ensure(Counters,Key),TEXT("misses")) < After) Miss(Key,After);
				}
			}
			if (!Bool(E,TEXT("again"))) Pool.RemoveAt(Index);
		}
		const int64 Needed = Int(Args,TEXT("offer_size"),Int(Args,TEXT("choose")));
		if (Choice && Options.Num() < Needed && Table.HasField(TEXT("fallback")))
		{
			const auto* Fallback = Named(Str(Table,TEXT("fallback")));
			if (!Fallback || !Resolve(*Fallback,Scale,Depth+1)) return C.Fail(TEXT("invalid_child"));
		}
		Limits.Pop();
		return C.Error.IsEmpty();
	}

	bool Complete()
	{
		const int32 Needed = Int(Args,TEXT("choose"));
		if (!Choice) return C.Error.IsEmpty();
		if (Options.Num() < Needed || (Options.Num() < Int(Args,TEXT("offer_size"),Needed) && !Bool(Args,TEXT("allow_fewer")))) return C.Fail(TEXT("short_offer"));
		if (!Bool(Args,TEXT("preflight")) || Needed <= 1) return C.Error.IsEmpty();
		int32 Trials = 0;
		FList Bundle;
		TFunction<bool(int32,int32)> Walk = [&](int32 Start,int32 Left)
		{
			if (!Left)
			{
				if (++Trials > 128) return C.Fail(TEXT("combination_budget"));
				FString Reason;
				return Trial(C,Bundle,Reason) || C.Fail(TEXT("incompatible_choices"));
			}
			for (int32 I = Start; I <= Options.Num() - Left; ++I)
			{
				const int32 Before = Bundle.Num();
				Bundle.Append(Arr(*Options[I]->AsObject(),TEXT("actions")));
				if (!Walk(I+1,Left-1)) return false;
				Bundle.SetNum(Before);
			}
			return true;
		};
		return Walk(0,Needed);
	}
};


// Save only the reachable tables. Catalog edits may affect new rolls but cannot
// replace the alternatives or prices of an existing offer.
static bool Freeze(const FJsonObject& Table, const FJsonObject& Catalog, FJsonObject& Frozen, int32 Depth = 0)
{
	if (Depth >= 8) return false;
	TArray<FString> Keys;
	if (!References(Table,Keys)) return false;
	for (const auto& Key : Keys)
	{
		if (Key.IsEmpty() || Frozen.HasField(Key)) continue;
		const auto* Child = Obj(Catalog, Key);
		if (!Child || Frozen.Values.Num() >= 512) return false;
		Frozen.SetObjectField(Key, Clone(*Child));
		if (!Freeze(*Child, Catalog, Frozen, Depth + 1)) return false;
	}
	return true;
}

static void Show(FESGContext& C, const FJsonObject& R)
{
	auto Output = MakeShared<FJsonObject>();
	for (const auto& K : {TEXT("roll"),TEXT("revision"),TEXT("status"),TEXT("choose"),TEXT("ends_at"),TEXT("stream"),TEXT("draws"),TEXT("trace"),TEXT("reroll"),TEXT("remaining"),TEXT("seed"),TEXT("start_stream"),
		TEXT("resolver_version"),TEXT("stream_version"),TEXT("policy_version"),TEXT("catalog_version"),TEXT("source"),TEXT("generation"),TEXT("shared")})
		if (R.HasField(K)) Output->SetField(K, R.TryGetField(K));
	FList View;
	for (const auto& V : Arr(R, TEXT("options")))
	{
		const auto& Option = *V->AsObject();
		auto Row = MakeShared<FJsonObject>();
		for (const auto& K : {TEXT("option"),TEXT("entry"),TEXT("count"),TEXT("value"),TEXT("quality"),TEXT("affixes")}) if (Option.HasField(K)) Row->SetField(K, Option.TryGetField(K));
		View.Add(MakeShared<FJsonValueObject>(Row));
	}
	Output->SetArrayField(TEXT("options"), View);
	if (Bool(R,TEXT("compacted"))) Output->SetBoolField(TEXT("compacted"),true);
	if (R.HasField(TEXT("provider"))) Output->SetBoolField(TEXT("external"),true);
	if (Str(R,TEXT("status")) == TEXT("quarantined") || Str(R,TEXT("status")) == TEXT("delivering"))
		Output->RemoveField(TEXT("options"));
	C.Output = Output;
}
static bool View(FESGContext& C, const FJsonObject& A)
{
	const auto* R = Obj(Ensure(C.State(TEXT("loot")),TEXT("rolls")),Str(A,TEXT("roll")));
	if (!R || !Authorized(C,*R,A)) return C.Fail(TEXT("denied"));
	Show(C,*R);
	for (const auto* K : {TEXT("seed"),TEXT("start_stream"),TEXT("stream"),TEXT("trace"),TEXT("draws"),TEXT("level"),TEXT("catalog_version"),TEXT("policy_version"),TEXT("resolver_version"),TEXT("stream_version")})
		C.Output->RemoveField(K);
	if (Str(*R,TEXT("status")) == TEXT("open") && C.Now >= Int(*R,TEXT("ends_at"),MAX_int64))
	{
		C.Output->SetStringField(TEXT("status"),TEXT("expired"));
		C.Output->RemoveField(TEXT("options"));
	}
	return true;
}

bool SettleHold(FESGContext& C, FJsonObject& Counters, const FJsonObject& Option, bool Issue, bool Choice)
{
	const auto CounterKey = Str(Option,TEXT("counter")), PityKey = Str(Option,TEXT("pity"),CounterKey);
	auto& Counter = Ensure(Counters,CounterKey);
	auto& Pity = Ensure(Counters,PityKey);
	const auto Number = Int(Option,TEXT("hold"),1);
	if (Number <= 0 || Int(Counter,TEXT("reserved")) < Number || Int(Counter,TEXT("generation"),1) != Int(Option,TEXT("generation"),1) ||
		Int(Pity,TEXT("generation"),1) != Int(Option,TEXT("pity_generation"),1)) return C.Fail(TEXT("lost_hold"));
	Counter.SetNumberField(TEXT("reserved"),Int(Counter,TEXT("reserved"))-Number);
	if (Issue)
	{
		if (Int(Counter,TEXT("issued")) > Int(Counter,TEXT("maximum"),Exact)-Number) return C.Fail(TEXT("limit"));
		Counter.SetNumberField(TEXT("issued"),Int(Counter,TEXT("issued"))+Number);
		if (Choice) { Pity.SetNumberField(TEXT("misses"),0); Pity.RemoveField(TEXT("due")); }
	}
	if (Bool(Option,TEXT("guarantee")))
	{
		if (Int(Pity,TEXT("pending")) <= 0) return C.Fail(TEXT("lost_hold"));
		Pity.SetNumberField(TEXT("pending"),Int(Pity,TEXT("pending"))-1);
	}
	Bump(Counter);
	if (PityKey != CounterKey)
	{
		if (Int(Pity,TEXT("open")) <= 0) return C.Fail(TEXT("lost_hold"));
		Pity.SetNumberField(TEXT("open"),Int(Pity,TEXT("open"))-1);
		Bump(Pity);
	}
	return true;
}

bool CheckGuards(FESGContext& C, const FJsonObject& Option)
{
	for (const auto& Check : Arr(Option,TEXT("guards")))
	{
		FJsonObject Rule;
		Rule.SetField(TEXT("only_when"),Check);
		bool Pass;
		if (!Condition(C,Rule,Pass)) return false;
		if (!Pass) return C.Fail(TEXT("stale_build"));
	}
	return true;
}

bool Pay(FESGContext& C, FJsonObject& R, const FJsonObject& A, bool Expiring, bool Delivered)
{
	if (!Expiring && R.HasField(TEXT("provider")) != Delivered) return C.Fail(TEXT("dispatch_required"));
	auto& Counters = Ensure(C.State(TEXT("loot")), TEXT("counters"));
	TSet<FString> Picked;
	if (!Expiring)
	{
		if (!IdList(A,TEXT("picked"))) return C.Fail(TEXT("bad_choice"));
		for (const auto& V : Arr(A,TEXT("picked"))) Picked.Add(V->AsString());
		if (Picked.Num() != Int(R,TEXT("choose"))) return C.Fail(TEXT("bad_choice"));
	}
	FList Work, Outcomes, Selected;
	for (const auto& V : Arr(R,TEXT("options")))
	{
		const auto& Option = *V->AsObject();
		const bool Choice = Int(R,TEXT("choose")) > 0;
		const bool Issue = !Expiring && (!Choice || Picked.Remove(Str(Option,TEXT("option"))) > 0);
		if (!SettleHold(C,Counters,Option,Issue,Choice)) return false;
		if (!Issue) continue;
		if (!Delivered && !CheckGuards(C,Option)) return false;
		if (!Delivered) Work.Append(Arr(Option,TEXT("actions")));
		if (Choice) Selected.Add(Option.TryGetField(TEXT("option")));
		auto Receipt = MakeShared<FJsonObject>();
		for (const auto* K : {TEXT("option"),TEXT("entry"),TEXT("count"),TEXT("value"),TEXT("quality"),TEXT("affixes")})
			if (Option.HasField(K)) Receipt->SetField(K,Option.TryGetField(K));
		Outcomes.Add(MakeShared<FJsonValueObject>(Receipt));
	}
	if (!Picked.IsEmpty()) return C.Fail(TEXT("bad_choice"));
	if (Work.Num() > MaxActions) return C.Fail(TEXT("loot_budget"));
	R.SetStringField(TEXT("status"),Expiring ? TEXT("expired") : TEXT("paid"));
	R.SetNumberField(TEXT("revision"),Int(R,TEXT("revision"))+1);
	for (const auto& V : Work)
	{
		const auto& Step = *V->AsObject();
		if (!C.Run(Str(Step,TEXT("do")),Step)) return false;
	}
	Show(C,R);
	FJsonObject Event;
	Event.SetStringField(TEXT("roll"),Str(R,TEXT("roll")));
	const FString Recipient = Bool(R,TEXT("shared")) ? C.Issuer : Str(R,TEXT("owner"));
	Event.SetStringField(TEXT("owner"),Recipient);
	if (R.HasField(TEXT("source"))) Event.SetStringField(TEXT("source"),Str(R,TEXT("source")));
	Event.SetArrayField(TEXT("picked"),Selected);
	Event.SetArrayField(TEXT("outcomes"),Outcomes);
	auto Saved = Clone(Event);
	Saved->SetStringField(TEXT("request"),C.Request);
	Saved->SetNumberField(TEXT("revision"),Int(R,TEXT("revision")));
	Saved->SetNumberField(TEXT("at"),C.Now);
	Saved->SetNumberField(TEXT("catalog_version"),Int(R,TEXT("catalog_version"),1));
	Saved->SetNumberField(TEXT("policy_version"),Int(R,TEXT("policy_version"),1));
	if (Delivered)
	{
		Saved->SetStringField(TEXT("dispatch"),Str(A,TEXT("dispatch")));
		Saved->SetStringField(TEXT("confirmation"),Str(A,TEXT("confirmation")));
	}
	R.SetObjectField(TEXT("receipt"),Saved);
	C.Emit(Expiring ? TEXT("loot_expired") : TEXT("loot_paid"),Event);
	return true;
}
static bool Roll(FESGContext& C, const FJsonObject& A)
{
	const auto ID = Str(A,TEXT("roll")), Owner = Str(A,TEXT("owner"),C.Issuer);
	auto& State = C.State(TEXT("loot"));
	auto& Rolls = Ensure(State,TEXT("rolls"));
	if (Bool(State,TEXT("checking"))) return C.Fail(TEXT("recursive_reward"));
	if (!Id(ID) || !Id(Owner) || !OptionalIds(A,{TEXT("table"),TEXT("holder"),TEXT("owner"),TEXT("source")}) ||
		!OptionalIntegers(A,{TEXT("generation"),TEXT("access_revision")},1) || !OptionalIntegers(A,{TEXT("ends_at")},0) || !OptionalFields(A,EJson::Boolean,{TEXT("defer")}) || !Settings(A) ||
		!OptionalIds(A,{TEXT("provider")}) || (A.HasField(TEXT("provider")) &&
		(C.bResolvedIntent || Bool(A,TEXT("preflight")) || (!Bool(A,TEXT("defer")) && !Int(A,TEXT("choose")))))) return C.Fail(TEXT("bad_roll"));
	if (const auto* Prior = Obj(Rolls,ID))
	{
		if (!Authorized(C,*Prior,A) || (A.HasField(TEXT("source")) && Str(*Prior,TEXT("source")) != Str(A,TEXT("source")))) return C.Fail(TEXT("denied"));
		Show(C,*Prior);
		return true;
	}
	bool Shared = false;
	if (A.HasField(TEXT("source")))
	{
		const auto* S = Obj(Ensure(State,TEXT("sources")),Str(A,TEXT("source")));
		if (!S || !HasCode(*S,TEXT("players"),C.Issuer) || Int(A,TEXT("generation")) != Int(*S,TEXT("generation")) || Owner != C.Issuer ||
			(A.HasField(TEXT("access_revision")) && Int(A,TEXT("access_revision")) != Int(*S,TEXT("revision")))) return C.Fail(TEXT("denied"));
		Shared = Bool(*S,TEXT("shared"));
		const auto* Slots = Obj(*S,TEXT("rolls"));
		const auto Slot = Shared ? FString(TEXT("*")) : C.Issuer;
		if (Slots && Slots->HasField(Slot))
		{
			const auto* Prior = Obj(Rolls, Str(*Slots,Slot));
			if (!Prior || !Authorized(C,*Prior,A)) return C.Fail(TEXT("denied"));
			Show(C,*Prior);
			return true;
		}
	}
	// Immediate grants run as the issuer. A later claimant can instead be named
	// when opening a deferred drop or choice, subject to the source ACL above.
	if (Owner != C.Issuer && !Bool(A,TEXT("defer")) && !Int(A,TEXT("choose"))) return C.Fail(TEXT("denied"));
	const auto* Table = A.HasField(TEXT("table")) ? Obj(Ensure(State,TEXT("catalog")),Str(A,TEXT("table"))) : &A;
	if (!Table || !Validate(C,*Table) || Int(A,TEXT("ends_at"),MAX_int64) <= C.Now ||
		!A.HasField(TEXT("seed")) || !OptionalIntegers(A,{TEXT("seed")},MIN_int32,MAX_int32)) return C.Fail(TEXT("bad_roll"));
	auto Frozen = MakeShared<FJsonObject>();
	if (!Freeze(*Table,Ensure(State,TEXT("catalog")),*Frozen)) return C.Fail(TEXT("invalid_child"));
	const int32 Seed = InitialSeed(A,Shared ? FString(TEXT("shared")) : Owner);
	FResolver Resolver(C,A,Ensure(State,TEXT("counters")),Seed);
	Resolver.Snapshot = &*Frozen;
	if (!Resolver.Resolve(*Table) || !Resolver.Complete()) return false;
	auto R = MakeShared<FJsonObject>();
	R->SetStringField(TEXT("roll"), ID);
	R->SetStringField(TEXT("owner"), Owner);
	R->SetStringField(TEXT("status"),TEXT("open"));
	R->SetNumberField(TEXT("revision"),1);
	R->SetNumberField(TEXT("choose"),Int(A,TEXT("choose")));
	R->SetNumberField(TEXT("seed"),Int(A,TEXT("seed")));
	R->SetNumberField(TEXT("start_stream"),Seed);
	R->SetNumberField(TEXT("stream"),Resolver.Stream.GetCurrentSeed());
	R->SetNumberField(TEXT("draws"),Resolver.Draws);
	for (const auto* K : {TEXT("resolver_version"),TEXT("stream_version"),TEXT("catalog_version"),TEXT("policy_version")}) R->SetNumberField(K,Int(A,K,1));
	R->SetArrayField(TEXT("options"),Resolver.Options);
	R->SetArrayField(TEXT("trace"),Resolver.Trace);
	if (A.HasField(TEXT("provider")) && !Resolver.Options.IsEmpty()) R->SetStringField(TEXT("provider"),Str(A,TEXT("provider")));
	if (!DeliveryShape(C,*R)) return false;
	if (A.HasField(TEXT("ends_at"))) R->SetNumberField(TEXT("ends_at"),Int(A,TEXT("ends_at")));
	if (A.HasField(TEXT("source")))
	{
		const auto Key = Str(A,TEXT("source"));
		R->SetStringField(TEXT("source"),Key);
		R->SetNumberField(TEXT("generation"),Int(A,TEXT("generation")));
		R->SetBoolField(TEXT("shared"),Shared);
		auto& SourceRow = Ensure(Ensure(State,TEXT("sources")),Key);
		R->SetArrayField(TEXT("roster"),Arr(SourceRow,TEXT("players")));
		R->SetNumberField(TEXT("access_revision"),Int(SourceRow,TEXT("revision")));
		Ensure(SourceRow,TEXT("rolls")).SetStringField(Shared ? FString(TEXT("*")) : C.Issuer,ID);
	}
	auto Inputs = MakeShared<FJsonObject>();
	for (const auto* K : {TEXT("choose"),TEXT("party"),TEXT("seed"),TEXT("fortune"),TEXT("amount_multiplier"),TEXT("level"),TEXT("exact_tier"),TEXT("resolver_version"),TEXT("stream_version"),
		TEXT("catalog_version"),TEXT("policy_version"),TEXT("offer_size"),TEXT("allow_fewer"),TEXT("preflight"),TEXT("exclude_on"),TEXT("provider")})
		if (A.HasField(K)) Inputs->SetField(K,A.TryGetField(K));
	Inputs->SetStringField(TEXT("holder"),Str(A,TEXT("holder"),C.Issuer));
	R->SetObjectField(TEXT("inputs"),Inputs);
	if (A.HasField(TEXT("reroll")))
	{
		const auto* Price = Obj(A,TEXT("reroll"));
		if (!Int(A,TEXT("choose")) || !Price || !Id(Str(*Price,TEXT("currency"))) || !Price->HasField(TEXT("fee"))
			|| !OptionalIntegers(*Price,{TEXT("fee")},1,MAX_int32) || !OptionalIntegers(*Price,{TEXT("limit")},1,16))
			return C.Fail(TEXT("invalid_reroll"));
		R->SetObjectField(TEXT("table"),Clone(*Table));
		R->SetObjectField(TEXT("catalog"),Frozen);
		R->SetObjectField(TEXT("reroll"),Clone(*Price));
		R->SetNumberField(TEXT("remaining"),Int(*Price,TEXT("limit"),1));
	}
	Rolls.SetObjectField(ID,R);
	if (Int(A,TEXT("choose")) || (Bool(A,TEXT("defer")) && !Resolver.Options.IsEmpty()))
	{
		Show(C,*R);
		C.Emit(TEXT("loot_opened"),*C.Output);
		return true;
	}
	return Pay(C,*R,A,false);
}
static bool Reroll(FESGContext& C, FJsonObject& R)
{
	const auto* Price = Obj(R, TEXT("reroll"));
	const auto* Inputs = Obj(R, TEXT("inputs"));
	const auto* Table = Obj(R, TEXT("table"));
	if (!Price || !Inputs || !Table || Int(R, TEXT("remaining")) <= 0) return C.Fail(TEXT("no_rerolls"));
	FJsonObject Debit;
	Debit.SetStringField(TEXT("key"), Str(*Price, TEXT("currency")));
	Debit.SetNumberField(TEXT("amount"), -Int(*Price, TEXT("fee")));
	if (!C.Run(TEXT("rule_change"), Debit)) return false;

	auto& Counters = Ensure(C.State(TEXT("loot")), TEXT("counters"));
	for (const auto& V : Arr(R, TEXT("options")))
	{
		if (!SettleHold(C,Counters,*V->AsObject(),false,true)) return false;
	}
	const int64 Next = Int(R, TEXT("revision")) + 1;
	const FString Prefix = Int(*Inputs,TEXT("stream_version"),1) == 1 ? FString(TEXT("loot_reroll_v1|")) : FString(TEXT("loot_reroll_v2|"));
	const FString Key = Prefix + Str(R, TEXT("roll")) + TEXT("|") + LexToString(Int(*Inputs, TEXT("seed"))) + TEXT("|") + LexToString(Next);
	const int32 Seed = int32(ESG::World::Draw(Key, MAX_uint32));
	FResolver Resolver(C,*Inputs,Counters,Seed);
	Resolver.Snapshot = Obj(R, TEXT("catalog"));
	if (!Resolver.Resolve(*Table) || !Resolver.Complete()) return false;
	Show(C, R);
	Ensure(R, TEXT("history")).SetObjectField(LexToString(Next - 1), C.Output);
	R.SetNumberField(TEXT("remaining"), Int(R, TEXT("remaining")) - 1);
	R.SetNumberField(TEXT("revision"), Next);
	R.SetNumberField(TEXT("start_stream"),Seed);
	R.SetNumberField(TEXT("stream"), Resolver.Stream.GetCurrentSeed());
	R.SetNumberField(TEXT("draws"), Resolver.Draws);
	R.SetArrayField(TEXT("options"), Resolver.Options);
	R.SetArrayField(TEXT("trace"), Resolver.Trace);
	if (!DeliveryShape(C,R)) return false;
	Show(C, R);
	C.Emit(TEXT("loot_rerolled"), *C.Output);
	return true;
}

static bool Close(FESGContext& C, const FJsonObject& A, bool Expiring)
{
	const auto ID = Str(A, TEXT("roll"));
	auto& Rolls = Ensure(C.State(TEXT("loot")), TEXT("rolls"));
	if (!Obj(Rolls, ID)) return C.Fail(TEXT("denied"));
	auto& R = Ensure(Rolls, ID);
	if (!Authorized(C,R,A) && !(Expiring && Str(R,TEXT("owner")) == C.Issuer)) return C.Fail(TEXT("denied"));
	if (Int(R, TEXT("revision")) != Int(A, TEXT("revision")) || Str(R, TEXT("status")) != TEXT("open")) return C.Fail(TEXT("stale_offer"));
	if (Expiring != (C.Now >= Int(R, TEXT("ends_at"), MAX_int64))) return C.Fail(Expiring ? TEXT("still_open") : TEXT("expired"));
	if (C.Operation == TEXT("loot_reroll")) return Reroll(C, R);
	if (!Expiring && (C.Operation == TEXT("loot_choose")) != (Int(R,TEXT("choose")) > 0)) return C.Fail(TEXT("bad_choice"));
	return Pay(C, R, A, Expiring);
}
static bool Choose(FESGContext& C, const FJsonObject& A) { return Close(C, A, false); }
static bool Expire(FESGContext& C, const FJsonObject& A) { return Close(C, A, true); }
static bool Times(FESGContext& C, const FJsonObject& A)
{
	if (!Id(Str(A,TEXT("group"))) || !OptionalIds(A,{TEXT("scope")})) return C.Fail(TEXT("invalid_counter"));
	const auto Key = Str(A, TEXT("scope"), C.Issuer) + TEXT("/") + Str(A, TEXT("group"));
	const auto* D = Obj(Ensure(C.State(TEXT("loot")), TEXT("counters")), Key);
	for (const auto& K : {TEXT("misses"),TEXT("reserved"),TEXT("issued"),TEXT("revision"),TEXT("pending")}) C.Output->SetNumberField(K, D ? Int(*D, K) : 0);
	C.Output->SetNumberField(TEXT("generation"),D ? Int(*D,TEXT("generation"),1) : 1);
	C.Output->SetNumberField(TEXT("value"), D ? Int(*D, TEXT("issued")) : 0);
	return true;
}

static bool Forecast(FESGContext& C, const FJsonObject& A)
{
	if (Bool(C.State(TEXT("loot")),TEXT("checking"))) return C.Fail(TEXT("recursive_reward"));
	if (!Settings(A) || !OptionalIds(A,{TEXT("table"),TEXT("holder"),TEXT("roll")}) || !OptionalFields(A,EJson::Boolean,{TEXT("carry")}) || !OptionalIntegers(A, {TEXT("seed")}, MIN_int32, MAX_int32) || !OptionalIntegers(A, {TEXT("offset")}, 0, MAX_int32)
		|| !OptionalIntegers(A, {TEXT("trials")}, 1, 4096)) return C.Fail(TEXT("invalid_forecast"));
	const int64 Trials = Int(A, TEXT("trials"), 100);
	const int64 Offset = Int(A, TEXT("offset"));
	const auto* Table = A.HasField(TEXT("table")) ? Obj(Ensure(C.State(TEXT("loot")), TEXT("catalog")), Str(A, TEXT("table"))) : &A;
	if (!Table || !Validate(C, *Table) || Trials < 1 || Trials > 4096 || !Id(Str(A, TEXT("entry")))) return C.Fail(TEXT("invalid_forecast"));
	const auto& Original = Ensure(C.State(TEXT("loot")), TEXT("counters"));
	auto Tally = Clone(Original);
	// Adjacent FRandomStream states would replay the preceding trial's draws one place earlier.
	const FString Prefix = Int(A,TEXT("stream_version"),1) == 1 ? FString(TEXT("loot_forecast|")) :
		TEXT("loot_forecast_v2|") + Str(A,TEXT("roll")) + TEXT("|") + Str(A,TEXT("holder"),C.Issuer) + TEXT("|");
	const FString Stream = Prefix + LexToString(Int(A, TEXT("seed"))) + TEXT("|");
	int32 Hits = 0;
	double Amount = 0, Value = 0;
	int32 Empty = 0;
	auto Grades = MakeShared<FJsonObject>();
	for (int32 I = 0; I < Trials; ++I)
	{
		if (!Bool(A, TEXT("carry"))) Tally = Clone(Original);
		const uint32 TrialSeed = ESG::World::Draw(Stream + LexToString(Offset + I), MAX_uint32);
		FResolver Resolver(C, A, *Tally, int32(TrialSeed));
		if (!Resolver.Resolve(*Table) || !Resolver.Complete()) return false;
		Empty += Resolver.Options.IsEmpty();
		bool Hit = false;
		for (const auto& V : Resolver.Options)
		{
			const auto& Option = *V->AsObject();
			if (Str(Option,TEXT("entry")) == Str(A,TEXT("entry")))
			{
				Hit = true;
				Amount += Int(Option,TEXT("count"));
				Value += Int(Option,TEXT("value"));
				if (Option.HasField(TEXT("quality")))
				{
					const auto Grade = LexToString(Int(Option,TEXT("quality")));
					Grades->SetNumberField(Grade, Int(*Grades,Grade)+1);
				}
			}
			if (Bool(A,TEXT("carry")) && !Resolver.Choice && !SettleHold(C,*Tally,Option,true,false)) return false;
		}
		Hits += int32(Hit);
	}
	const double P = double(Hits) / Trials;
	C.Output->SetNumberField(TEXT("chance"), P);
	C.Output->SetNumberField(TEXT("stream_version"), Int(A,TEXT("stream_version"),1));
	C.Output->SetNumberField(TEXT("hits"), Hits);
	C.Output->SetNumberField(TEXT("mean_value"),Value/Trials);
	C.Output->SetNumberField(TEXT("empty_rate"),double(Empty)/Trials);
	C.Output->SetObjectField(TEXT("grades"),Grades);
	C.Output->SetNumberField(TEXT("mean"), double(Amount) / Trials);
	if (!Bool(A, TEXT("carry")))
	{
		const double Z = 1.95996398454;
		const double Width = Z * FMath::Sqrt(Trials * P * (1 - P) + Z * Z / 4);
		const double Mid = Trials * P + Z * Z / 2;
		C.Output->SetNumberField(TEXT("low"), (Mid - Width) / (Trials + Z * Z));
		C.Output->SetNumberField(TEXT("high"), (Mid + Width) / (Trials + Z * Z));
	}
	return true;
}
}
void RegisterESGLoot()
{
	FESGContext::Register(TEXT("loot"), TEXT("loot_source"), &ESGLoot::Source);
	FESGContext::Register(TEXT("loot"), TEXT("loot_access"), &ESGLoot::Source);
	FESGContext::Register(TEXT("loot"), TEXT("loot_restock"), &ESGLoot::Source);
	FESGContext::Register(TEXT("loot"), TEXT("loot_reset"), &ESGLoot::Reset);
	FESGContext::Register(TEXT("loot"), TEXT("loot_view"), &ESGLoot::View);
	FESGContext::Register(TEXT("loot"), TEXT("loot_receipt"), &ESGLoot::Receipt);
	FESGContext::Register(TEXT("loot"), TEXT("loot_pending"), &ESGLoot::Pending);
	FESGContext::Register(TEXT("loot"), TEXT("loot_upgrade"), &ESGLoot::Upgrade);
	FESGContext::Register(TEXT("loot"), TEXT("loot_compact"), &ESGLoot::Compact);
	FESGContext::Register(TEXT("loot"), TEXT("loot_dispatch"), &ESGLoot::Dispatch);
	FESGContext::Register(TEXT("loot"), TEXT("loot_reconcile"), &ESGLoot::Reconcile);
	FESGContext::Register(TEXT("loot"), TEXT("loot_outbox"), &ESGLoot::Outbox);
	FESGContext::Register(TEXT("loot"), TEXT("loot_define"), &ESGLoot::Define);
	FESGContext::Register(TEXT("loot"), TEXT("loot_roll"), &ESGLoot::Roll);
	FESGContext::Register(TEXT("loot"), TEXT("loot_open"), &ESGLoot::Roll);
	FESGContext::Register(TEXT("loot"), TEXT("loot_take"), &ESGLoot::Choose);
	FESGContext::Register(TEXT("loot"), TEXT("loot_reroll"), &ESGLoot::Choose);
	FESGContext::Register(TEXT("loot"), TEXT("loot_choose"), &ESGLoot::Choose);
	FESGContext::Register(TEXT("loot"), TEXT("loot_expire"), &ESGLoot::Expire);
	FESGContext::Register(TEXT("loot"), TEXT("loot_times"), &ESGLoot::Times);
	FESGContext::Register(TEXT("loot"), TEXT("loot_forecast"), &ESGLoot::Forecast);
}
