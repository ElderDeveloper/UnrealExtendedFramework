// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorState.h"

// A source that fills its place by itself. How much may be there, who comes into question and where they arrive stands in
// "fill" of its definition, so nobody has to plan it. Every tick of its clock brings at most one.
namespace ESG::Director
{
static bool Only(const FRow& Row, std::initializer_list<const TCHAR*> Known)
{
	for (const auto& Pair : Row.Values)
	{
		bool bKnown = FString(*Pair.Key).StartsWith(TEXT("_"));
		for (const TCHAR* Name : Known) bKnown |= Pair.Key == Name;
		if (!bKnown) return false;
	}
	return true;
}

bool ValidFill(FContext& C, const FRow& D)
{
	if (!D.HasField(TEXT("fill"))) return true;
	const auto* F = Obj(D,TEXT("fill"));
	auto Bad = [&](const FString& Place) { return Refuse(C,TEXT("invalid_fill"),Place); };
	if (!F || !D.HasField(TEXT("interval"))) return Bad(F ? TEXT("interval") : TEXT("fill"));
	if (!Only(*F,{TEXT("target"),TEXT("each"),TEXT("group"),TEXT("load"),TEXT("heads"),TEXT("rest"),TEXT("safe"),TEXT("ahead"),TEXT("kind"),TEXT("mix"),TEXT("sites"),TEXT("difficulty")}) ||
		!OptionalFields(*F,EJson::Number,{TEXT("target"),TEXT("load"),TEXT("safe")}) || !F->HasField(TEXT("target")) || Num(*F,TEXT("target")) < 0 || Num(*F,TEXT("load"),1) <= 0 || Num(*F,TEXT("safe")) < 0 ||
		!OptionalIntegers(*F,{TEXT("each")},0,100000) || !OptionalIntegers(*F,{TEXT("heads")},1,10000) || !OptionalIntegers(*F,{TEXT("rest"),TEXT("ahead")},0,MAX_int32) ||
		!OptionalIds(*F,{TEXT("group"),TEXT("kind"),TEXT("difficulty")})) return Bad(TEXT("fill"));
	const auto* Mix = Obj(*F,TEXT("mix"));
	const auto* Sites = Obj(*F,TEXT("sites"));
	if (!Mix || Mix->Values.IsEmpty() || Mix->Values.Num() > 128) return Bad(TEXT("fill.mix"));
	if (!Sites || Sites->Values.IsEmpty() || Sites->Values.Num() > 128) return Bad(TEXT("fill.sites"));
	for (const FString& Name : SortedKeys(*Mix))
	{
		const auto* M = Obj(*Mix,Name);
		if (!Id(Name) || !M || !Only(*M,{TEXT("subject"),TEXT("weight"),TEXT("cost"),TEXT("cap"),TEXT("minimum"),TEXT("stays")}) || !Id(Str(*M,TEXT("subject"))) ||
			!OptionalFields(*M,EJson::Number,{TEXT("weight"),TEXT("cost")}) || Num(*M,TEXT("weight"),1) < 0 || Num(*M,TEXT("weight"),1) > 30000 || Num(*M,TEXT("cost"),1) <= 0 ||
			!OptionalIntegers(*M,{TEXT("cap"),TEXT("stays")},1,MAX_int32) || !OptionalIntegers(*M,{TEXT("minimum")},0,1000000)) return Bad(TEXT("fill.mix.") + Name);
	}
	for (const FString& Name : SortedKeys(*Sites))
	{
		const auto* Site = Obj(*Sites,Name);
		if (!Id(Name) || !Site || !Only(*Site,{TEXT("score"),TEXT("cells"),TEXT("kind")}) || !OptionalIntegers(*Site,{TEXT("score")}) || !IdList(*Site,TEXT("cells")) || !OptionalIds(*Site,{TEXT("kind")}))
			return Bad(TEXT("fill.sites.") + Name);
	}
	return true;
}

/** How hard the world is stands in one of its facts, in thousandths. It is read when a source starts, so a run stays as it is
 * until its end: so much more shall be there, and so much sooner does the next one come. */
bool Harden(FContext& C, FRow& D)
{
	const auto* F = Obj(D,TEXT("fill"));
	if (!F || !F->HasField(TEXT("difficulty"))) return true;
	FRow Ask;
	Ask.SetStringField(TEXT("key"),Str(*F,TEXT("difficulty")));
	Ask.SetStringField(TEXT("owner"),TEXT("world"));
	if (!C.Run(TEXT("rule_read"),Ask)) return false;
	const int64 Hard = Int(*C.Output,TEXT("value"));
	if (Hard <= 0 || Hard == 1000) return true;
	const double Target = Num(*F,TEXT("target")) * Hard / 1000.;
	Ensure(D,TEXT("fill")).SetNumberField(TEXT("target"),Target);
	D.SetNumberField(TEXT("interval"),FMath::Clamp<int64>(FMath::RoundToInt64(Int(D,TEXT("interval")) * 1000. / Hard),1,MAX_int32));
	return true;
}

/** Only the level knows how far away the next player is. It answers under this name of UESGWorldFacts. */
static bool IsClear(FContext& C, const FString& Site, double Safe, bool& bClear)
{
	bClear = true;
	if (Safe <= 0) return true;
	FRow Ask;
	Ask.SetStringField(TEXT("name"),TEXT("player_distance"));
	Ask.SetNumberField(TEXT("version"),1);
	Ask.SetStringField(TEXT("target"),Site);
	if (!C.Run(TEXT("rule_world"),Ask)) return false;
	// Without an answer the provider of the bodies decides, when it looks at the place.
	bClear = Num(*C.Output,TEXT("value"),Safe) >= Safe;
	return true;
}

bool FillSource(FContext& C, const FString& Source)
{
	const auto* Known = Find(*C.Root,TEXT("sources"),Source);
	const auto* Fill = Known ? Obj(DefinitionOf(*Known),TEXT("fill")) : nullptr;
	auto Nobody = [&](const TCHAR* Reason)
	{
		C.Output = MakeShared<FRow>();
		C.Output->SetBoolField(TEXT("value"),false);
		C.Output->SetStringField(TEXT("reason"),Reason);
		return true;
	};
	if (!Fill) return C.Fail(TEXT("invalid_fill"));
	if (!OpenAt(*Known,C.Now) || Resting(*Known) || Bool(*Known,TEXT("reconciling"))) return Nobody(TEXT("closed"));
	const auto S = Clone(*Known);
	const FRow& F = *Fill;
	double Load = 0;
	int64 Heads = 0;
	TMap<FString,int32> Copies;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
		if (const auto* E = AsRow(Pair.Value); E && Says(*E,TEXTVIEW("source"),Source) && !Is(*E,TEXTVIEW("retired")) && !Is(*E,TEXTVIEW("away")))
		{
			Load += Num(*E,TEXT("load"),1);
			++Heads;
			++Copies.FindOrAdd(Str(*E,TEXT("member")));
		}
	// More players want more. The pressure rises and falls with the curve.
	int64 Players = 1;
	if (F.HasField(TEXT("group")))
	{
		FRow Ask;
		Ask.SetStringField(TEXT("group"),Str(F,TEXT("group")));
		if (!C.Run(TEXT("rule_members"),Ask)) return false;
		Players = FMath::Max<int64>(1,Int(*C.Output,TEXT("count")));
	}
	const int64 Intensity = Pressure(*S,C.Now);
	const double Goal = Num(F,TEXT("target")) * (1000 + Int(F,TEXT("each")) * (Players-1)) / 1000. * Intensity / 1000.;
	if (Load >= Goal) return Nobody(TEXT("enough"));
	const auto& Mix = *Obj(F,TEXT("mix"));
	const double Most = Num(F,TEXT("load"),MAX_dbl);
	TMap<FString,int32> Weights;
	if (Heads < Int(F,TEXT("heads"),MAX_int32))
		for (const FString& Name : SortedKeys(Mix))
		{
			const auto& M = *Obj(Mix,Name);
			const int32 Count = Copies.FindRef(Name);
			if (Intensity < Int(M,TEXT("minimum")) || Count >= Int(M,TEXT("cap"),MAX_int32) || Load + Num(M,TEXT("cost"),1) > Most + 1.e-9) continue;
			// Whoever is there already comes less often.
			if (const double Weight = Num(M,TEXT("weight"),1) / FMath::Square(1. + Count); Weight > 0) Weights.Add(Name,FMath::Max(1,FMath::RoundToInt32(Weight * 1000)));
		}
	if (Weights.IsEmpty()) return Nobody(TEXT("full"));
	const int64 Number = NextNumber(C);
	const FString Stream = StreamOf(C,*S,Source) + TEXT("|fill|") + LexToString(Int(*S,TEXT("run"))) + TEXT("|") + LexToString(Number);
	const FString Name = PickOf(*S,Weights,Stream);
	const auto M = Clone(*Obj(Mix,Name));
	// A place rests after each arrival, and nobody appears beside a player.
	const auto* Used = Obj(*S,TEXT("arrived"));
	auto Open = MakeShared<FRow>();
	const auto& Sites = *Obj(F,TEXT("sites"));
	for (const FString& Site : SortedKeys(Sites))
	{
		if (Used && Used->HasField(Site) && C.Now - Int(*Used,Site) < Int(F,TEXT("rest"))) continue;
		bool bClear = false;
		if (!IsClear(C,Site,Num(F,TEXT("safe")),bClear)) return false;
		if (!bClear) continue;
		auto Facts = Clone(*Obj(Sites,Site));
		for (const TCHAR* Seen : {TEXT("safe"),TEXT("loaded"),TEXT("terrain"),TEXT("reachable"),TEXT("clear")}) Facts->SetBoolField(Seen,true);
		Open->SetObjectField(Site,Facts);
	}
	FRow Plan;
	Plan.SetStringField(TEXT("source"),Source);
	Plan.SetNumberField(TEXT("revision"),Int(*S,TEXT("revision")));
	if (S->HasField(TEXT("session"))) Plan.SetStringField(TEXT("session"),Str(*S,TEXT("session")));
	Plan.SetStringField(TEXT("entry"),Name + TEXT("_") + LexToString(Number));
	Plan.SetStringField(TEXT("member"),Name);
	Plan.SetStringField(TEXT("subject"),Str(*M,TEXT("subject")));
	Plan.SetNumberField(TEXT("load"),Num(*M,TEXT("cost"),1));
	Plan.SetObjectField(TEXT("sites"),Open);
	if (F.HasField(TEXT("kind"))) Plan.SetStringField(TEXT("kind"),Str(F,TEXT("kind")));
	if (Int(F,TEXT("ahead"))) Plan.SetNumberField(TEXT("ahead"),Int(F,TEXT("ahead")));
	// Three quarters to five quarters of what the author says, so a wave does not leave in one moment.
	if (M->HasField(TEXT("stays"))) Plan.SetNumberField(TEXT("stays"),FMath::Max<int64>(1,Int(*M,TEXT("stays")) * (750 + int64(DrawOf(*S,Stream + TEXT("|stays"),501))) / 1000));
	FString Refusal;
	if (!C.Attempt([&]{ return ReserveOne(C,Plan,{}); },Refusal))
	{
		if (Refusal == TEXT("no_safe_destination")) return Nobody(TEXT("no_place"));
		return C.Fail(Refusal);
	}
	const auto Entry = C.Output;
	Ensure(Edit(C,TEXT("sources"),Source),TEXT("arrived")).SetNumberField(Str(*Entry,TEXT("destination")),C.Now);
	C.Output = MakeShared<FRow>();
	C.Output->SetBoolField(TEXT("value"),true);
	for (const TCHAR* Field : {TEXT("entry"),TEXT("member"),TEXT("subject"),TEXT("destination")}) C.Output->SetStringField(Field,Str(*Entry,Field));
	return true;
}

static bool Fill(FContext& C, const FRow& A) { return HostOnly(C) && FillSource(C,Str(A,TEXT("source"))); }

// The encounter of a definition under its own name. Whatever calls for it, such as a trigger, need not know whether it
// is running already.
static bool Begin(FContext& C, const FRow& A)
{
	const FString Name = Str(A,TEXT("definition"));
	if (!HostOnly(C)) return false;
	if (!Find(*C.Root,TEXT("definitions"),Name)) return C.Fail(TEXT("missing_definition"));
	const auto* S = Find(*C.Root,TEXT("sources"),Name);
	const bool bStart = !S || Is(*S,TEXT("closed"));
	if (bStart)
	{
		FRow Plan;
		Plan.SetStringField(TEXT("source"),Name);
		Plan.SetStringField(TEXT("base"),Name);
		for (const TCHAR* Field : {TEXT("session"),TEXT("replace")}) if (const auto V = A.TryGetField(Field)) Plan.SetField(Field,V);
		if (S) Plan.SetNumberField(TEXT("revision"),Int(*S,TEXT("revision")));
		if (!C.Run(TEXT("director_start"),Plan)) return false;
		S = Find(*C.Root,TEXT("sources"),Name);
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetBoolField(TEXT("value"),bStart);
	C.Output->SetStringField(TEXT("source"),Name);
	C.Output->SetNumberField(TEXT("revision"),Int(*S,TEXT("revision")));
	return true;
}

void RegisterFill()
{
	FESGContext::Register(TEXT("director"),TEXT("director_fill"),&ESG::Director::Fill,TEXT("host source:id > value:bool reason:id? entry:id? member:id? subject:id? destination:id?"));
	FESGContext::Register(TEXT("director"),TEXT("director_begin"),&ESG::Director::Begin,TEXT("host definition:id session:id? replace:object? > value:bool source:id revision:int"));
}
}
