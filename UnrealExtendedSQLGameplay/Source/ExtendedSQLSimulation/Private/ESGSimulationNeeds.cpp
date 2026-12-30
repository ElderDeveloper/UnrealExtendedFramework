// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationNeeds.h"
#include "ESGSimulationAgents.h"
#include "ESGSimulationDefinitions.h"

namespace ESG::Simulation
{
static constexpr int64 MaxRate = 1000000, LongestPeriod = 86400000;

struct FLevel
{
	int64 Value = 0, Rest = 0;
};

static int64 Floored(int64 Number, int64 By) { return Number >= 0 ? Number / By : -((By - 1 - Number) / By); }

static FLevel LevelAt(const FRow& Need, int64 Tick)
{
	const int64 Per = FMath::Clamp<int64>(Int(Need, TEXT("per"), 1000), 1, LongestPeriod), Rate = FMath::Clamp(Int(Need, TEXT("rate")), -MaxRate, MaxRate);
	const int64 Low = Int(Need, TEXT("min")), High = FMath::Max(Low, Int(Need, TEXT("max"), 1000));
	int64 Total = FMath::Clamp(Int(Need, TEXT("value")), Low, High) * Per + FMath::Clamp<int64>(Int(Need, TEXT("rest")), 0, Per - 1);
	if (Rate)
	{
		// More time than this only holds the value at its end. The product stays far below the integer range.
		const int64 Longest = (High - Low) * Per / FMath::Abs(Rate) + 1;
		Total += Rate * FMath::Clamp<int64>(Tick - Int(Need, TEXT("at"), Tick), 0, Longest);
	}
	Total = FMath::Clamp(Total, Low * Per, High * Per);
	FLevel Out;
	Out.Value = Floored(Total, Per);
	Out.Rest = Total - Out.Value * Per;
	return Out;
}

int64 NeedAt(const FRow& Need, int64 Tick) { return LevelAt(Need, Tick).Value; }

static int64 DueOf(const FRow& Need)
{
	const int64 Per = FMath::Clamp<int64>(Int(Need, TEXT("per"), 1000), 1, LongestPeriod), Rate = FMath::Clamp(Int(Need, TEXT("rate")), -MaxRate, MaxRate);
	const int64 At = Int(Need, TEXT("at")), Total = Int(Need, TEXT("value")) * Per + Int(Need, TEXT("rest"));
	const FString Edge = Str(Need, TEXT("edge"));
	// Thresholds that overlap would report each other for ever.
	if (Need.HasField(TEXT("high")) && Need.HasField(TEXT("low")) && Int(Need, TEXT("high")) <= Int(Need, TEXT("low"))) return -1;
	int64 Wait = -1;
	if (Need.HasField(TEXT("high")) && Edge != TEXT("high"))
	{
		const int64 Missing = Int(Need, TEXT("high")) * Per - Total;
		if (Missing <= 0) Wait = 0;
		else if (Rate > 0 && Int(Need, TEXT("high")) <= Int(Need, TEXT("max"), 1000)) Wait = (Missing + Rate - 1) / Rate;
	}
	if (Need.HasField(TEXT("low")) && Edge != TEXT("low"))
	{
		// The value reads as low as soon as it falls below the next higher unit.
		const int64 Surplus = Total - ((Int(Need, TEXT("low")) + 1) * Per - 1);
		if (Surplus <= 0) Wait = 0;
		else if (Rate < 0 && Int(Need, TEXT("low")) >= Int(Need, TEXT("min"))) Wait = Wait == 0 ? 0 : (Surplus - Rate - 1) / -Rate;
	}
	return Wait < 0 || At > LastTick - Wait ? -1 : At + Wait;
}

int64 NeedDue(const FRow& Need) { return Int(Need, TEXT("due"), -1); }

/** Keep the tick of the next threshold with the need, so looking for due work reads one number. */
static void Stamp(FRow& Need) { Need.SetNumberField(TEXT("due"), DueOf(Need)); }

static void Evaluate(FRow& Need, int64 Tick)
{
	const FLevel Level = LevelAt(Need, Tick);
	Need.SetNumberField(TEXT("value"), Level.Value);
	Need.SetNumberField(TEXT("rest"), Level.Rest);
	Need.SetNumberField(TEXT("at"), FMath::Max(Tick, Int(Need, TEXT("at"))));
	// A threshold reports once until the value has been on its other side.
	const FString Edge = Str(Need, TEXT("edge"));
	if ((Edge == TEXT("high") && Level.Value < Int(Need, TEXT("high"), MAX_int64)) || (Edge == TEXT("low") && Level.Value > Int(Need, TEXT("low"), MIN_int64))) Need.RemoveField(TEXT("edge"));
}

void Retune(FContext& C, const FString& Agent, int64 Tick)
{
	const FRow* Known = Find(*C.Root, TEXT("agents"), Agent);
	const FRow* Before = Known ? Obj(*Known, TEXT("needs")) : nullptr;
	if (!Before || Before->Values.IsEmpty()) return;
	int64 Version = 0;
	const FRow* Activity = Defined(*C.Root, TEXT("activity"), Str(*Known, TEXT("duty")), Version);
	const FRow* Rates = Activity ? Obj(*Activity, TEXT("needs")) : nullptr;
	const auto Pinned = Rates ? Clone(*Rates) : MakeShared<FRow>();
	FRow& Needs = Ensure(Edit(C, TEXT("agents"), Agent), TEXT("needs"));
	for (const FString& Key : SortedKeys(Needs))
	{
		if (!Obj(Needs, Key)) continue;
		FRow& Need = Ensure(Needs, Key);
		Evaluate(Need, Tick);
		Need.SetNumberField(TEXT("rate"), Int(*Pinned, Key, Int(Need, TEXT("base"))));
		Stamp(Need);
	}
}

FString BadNeeds(const FRow& Row, bool bRates)
{
	const FRow* Needs = Obj(Row, TEXT("needs"));
	if (!Needs) return Row.HasField(TEXT("needs")) ? TEXT("bad_need") : TEXT("");
	if (Needs->Values.Num() > 16) return TEXT("bad_need");
	for (const auto& Pair : Needs->Values)
	{
		if (!Id(FString(*Pair.Key))) return TEXT("bad_need");
		if (bRates != (Pair.Value->Type == EJson::Number)) return TEXT("bad_need");
		if (bRates)
		{
			if (!OptionalIntegers(*Needs, {*Pair.Key}, -MaxRate, MaxRate)) return TEXT("bad_need");
			continue;
		}
		const FRow* Need = AsRow(Pair.Value);
		if (!Need || !OptionalIntegers(*Need, {TEXT("value"), TEXT("min"), TEXT("max"), TEXT("high"), TEXT("low")}, MIN_int32, MAX_int32) ||
			!OptionalIntegers(*Need, {TEXT("rate")}, -MaxRate, MaxRate) || !OptionalIntegers(*Need, {TEXT("per")}, 1, LongestPeriod) ||
			!OptionalFields(*Need, EJson::Boolean, {TEXT("interrupt"), TEXT("visible")}) || Int(*Need, TEXT("min")) >= Int(*Need, TEXT("max"), 1000) ||
			(Need->HasField(TEXT("high")) && Need->HasField(TEXT("low")) && Int(*Need, TEXT("high")) <= Int(*Need, TEXT("low"))) ||
			// A value never leaves its range, so nobody would ever hear of a threshold behind it.
			Int(*Need, TEXT("high"), MIN_int32) > Int(*Need, TEXT("max"), 1000) || Int(*Need, TEXT("low"), MAX_int32) < Int(*Need, TEXT("min")) ||
			!OnlyFields(*Need, {TEXT("value"), TEXT("min"), TEXT("max"), TEXT("high"), TEXT("low"), TEXT("rate"), TEXT("per"), TEXT("interrupt"), TEXT("visible")}))
			return TEXT("bad_need");
	}
	return {};
}

static void SetNeed(FContext& C, const FString& Agent, const FString& Key, const FRow& From, int64 Tick)
{
	FRow& Needs = Ensure(Edit(C, TEXT("agents"), Agent), TEXT("needs"));
	const bool bNew = !Obj(Needs, Key);
	FRow& Need = Ensure(Needs, Key);
	if (!bNew) Evaluate(Need, Tick);
	for (const TCHAR* Field : {TEXT("min"), TEXT("max"), TEXT("high"), TEXT("low"), TEXT("per"), TEXT("interrupt"), TEXT("visible")})
		if (const FValue V = From.TryGetField(Field))
		{
			// The rest counts in parts of the old period.
			if (!bNew && FCString::Strcmp(Field, TEXT("per")) == 0)
				Need.SetNumberField(TEXT("rest"), Int(Need, TEXT("rest")) * Int(From, TEXT("per")) / FMath::Max<int64>(1, Int(Need, TEXT("per"), 1000)));
			Need.SetField(Field, V);
		}
	if (From.HasField(TEXT("rate"))) Need.SetNumberField(TEXT("base"), Int(From, TEXT("rate")));
	if (From.HasField(TEXT("value")) || bNew)
	{
		Need.SetNumberField(TEXT("value"), FMath::Clamp(Int(From, TEXT("value"), Int(Need, TEXT("min"))), Int(Need, TEXT("min")), Int(Need, TEXT("max"), 1000)));
		Need.SetNumberField(TEXT("rest"), 0);
	}
	Need.SetNumberField(TEXT("at"), Tick);
	Evaluate(Need, Tick);
	if (bNew)
	{
		// Somebody who begins at a threshold has not reached it.
		const int64 Value = Int(Need, TEXT("value"));
		if (Value >= Int(Need, TEXT("high"), MAX_int64)) Need.SetStringField(TEXT("edge"), TEXT("high"));
		else if (Value <= Int(Need, TEXT("low"), MIN_int64)) Need.SetStringField(TEXT("edge"), TEXT("low"));
	}
	Stamp(Need);
}

void BeginNeeds(FContext& C, const FString& Agent, const FRow* Needs)
{
	if (!Needs) return;
	const auto Pinned = Clone(*Needs);
	for (const FString& Key : SortedKeys(*Pinned))
		if (const FRow* Need = Obj(*Pinned, Key)) SetNeed(C, Agent, Key, *Need, C.Now);
	Retune(C, Agent, C.Now);
}

void RenewNeeds(FContext& C, const FString& Agent, const FRow* Was, const FRow* Now)
{
	const FRow None;
	const auto Old = Clone(Was ? *Was : None), New = Clone(Now ? *Now : None);
	for (const FString& Key : SortedKeys(*New))
	{
		const FRow *Before = Obj(*Old, Key), *After = Obj(*New, Key);
		const FRow* Worker = Find(*C.Root, TEXT("agents"), Agent);
		const FRow* Own = Obj(*Worker, TEXT("needs")) ? Obj(*Obj(*Worker, TEXT("needs")), Key) : nullptr;
		if (!After || (!Own && Before)) continue;
		FRow Changed;
		for (const TCHAR* Field : {TEXT("min"), TEXT("max"), TEXT("high"), TEXT("low"), TEXT("per"), TEXT("interrupt"), TEXT("visible"), TEXT("rate")})
		{
			const FValue Next = After->TryGetField(Field), Last = Before ? Before->TryGetField(Field) : FValue();
			const FValue Has = Own ? Own->TryGetField(FCString::Strcmp(Field, TEXT("rate")) == 0 ? TEXT("base") : Field) : FValue();
			if (Next && (!Own || (Last ? Has && Same(*Has, *Last) && !Same(*Next, *Last) : !Has))) Changed.SetField(Field, Next);
		}
		if (!Own && After->HasField(TEXT("value"))) Changed.SetField(TEXT("value"), After->TryGetField(TEXT("value")));
		if (!Own || Changed.Values.Num()) SetNeed(C, Agent, Key, Changed, C.Now);
	}
	for (const FString& Key : SortedKeys(*Old))
		if (!New->HasField(Key) && Obj(*Find(*C.Root, TEXT("agents"), Agent), TEXT("needs"))) Ensure(Edit(C, TEXT("agents"), Agent), TEXT("needs")).RemoveField(Key);
}

bool SettleNeed(FContext& C, const FString& Agent, const FString& Key)
{
	FRow& Worker = Edit(C, TEXT("agents"), Agent);
	FRow& Need = Ensure(Ensure(Worker, TEXT("needs")), Key);
	Evaluate(Need, C.Now);
	const int64 Value = Int(Need, TEXT("value"));
	const FString Edge = Need.HasField(TEXT("high")) && Value >= Int(Need, TEXT("high")) ? TEXT("high") : TEXT("low");
	Need.SetStringField(TEXT("edge"), Edge);
	const int64 Count = Int(Need, TEXT("reached")) + 1;
	Need.SetNumberField(TEXT("reached"), Count);
	Stamp(Need);
	const bool bInterrupt = Bool(Need, TEXT("interrupt"));
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("agent"), Agent);
	Event->SetNumberField(TEXT("generation"), Int(Worker, TEXT("generation")));
	Event->SetStringField(TEXT("need"), Key);
	Event->SetStringField(TEXT("edge"), Edge);
	Event->SetNumberField(TEXT("value"), Value);
	Report(C, TEXT("simulation_need_reached"), Event, FString::Printf(TEXT("%s|%s|%s|%lld|%lld"), *Agent, *RunOf(Worker), *Key, C.Now, Count));
	WakeAgent(C, Agent, Key + TEXT("_") + Edge, bInterrupt);
	return C.Error.IsEmpty();
}

static bool ChangeNeed(FContext& C, const FRow& A)
{
	const FString Agent = Str(A, TEXT("agent")), Key = Str(A, TEXT("need"));
	const FRow* Worker = Find(*C.Root, TEXT("agents"), Agent);
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Worker || Bool(*Worker, TEXT("retired"))) return C.Fail(TEXT("unknown_agent"));
	if (Int(A, TEXT("generation"), Int(*Worker, TEXT("generation"))) != Int(*Worker, TEXT("generation"))) return C.Fail(TEXT("stale_wake"));
	const FRow* Needs = Obj(*Worker, TEXT("needs"));
	const FRow* Need = Needs ? Obj(*Needs, Key) : nullptr;
	if (!Id(Key) || (!Need && Needs && Needs->Values.Num() >= 16) || (A.HasField(TEXT("add")) && (!Need || A.HasField(TEXT("value")))) ||
		!OptionalIntegers(A, {TEXT("add")}, MIN_int32, MAX_int32)) return C.Fail(TEXT("bad_need"));
	auto Input = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("value"), TEXT("min"), TEXT("max"), TEXT("high"), TEXT("low"), TEXT("rate"), TEXT("per"), TEXT("interrupt"), TEXT("visible")})
		if (const FValue V = A.TryGetField(Field)) Input->SetField(Field, V);
	if (A.HasField(TEXT("add"))) Input->SetNumberField(TEXT("value"), NeedAt(*Need, C.Now) + Int(A, TEXT("add")));
	// Check the need as it will be, not only the fields that change.
	auto Whole = Need ? Clone(*Need) : MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("rest"), TEXT("at"), TEXT("base"), TEXT("edge"), TEXT("rate"), TEXT("due"), TEXT("reached")}) Whole->RemoveField(Field);
	for (const auto& Pair : Input->Values) Whole->SetField(Pair.Key, Pair.Value);
	FRow Check;
	Ensure(Check, TEXT("needs")).SetObjectField(Key, Whole);
	if (const FString Why = BadNeeds(Check, false); !Why.IsEmpty()) return C.Fail(Why);
	if (Bool(A, TEXT("remove"))) Ensure(Edit(C, TEXT("agents"), Agent), TEXT("needs")).RemoveField(Key);
	else
	{
		SetNeed(C, Agent, Key, *Input, C.Now);
		Retune(C, Agent, C.Now);
	}
	const FRow* After = Obj(*Obj(*Find(*C.Root, TEXT("agents"), Agent), TEXT("needs")), Key);
	C.Output->SetNumberField(TEXT("value"), After ? Int(*After, TEXT("value")) : 0);
	C.Output->SetNumberField(TEXT("due"), After ? NeedDue(*After) : -1);
	return true;
}

static bool AskNeed(FContext& C, const FRow& A)
{
	const FString Agent = Str(A, TEXT("agent")), Key = Str(A, TEXT("need"));
	const FRow* Worker = Find(*C.Root, TEXT("agents"), Agent);
	const FRow* Needs = Worker ? Obj(*Worker, TEXT("needs")) : nullptr;
	const FRow* Need = Needs ? Obj(*Needs, Key) : nullptr;
	if (C.bResolvedIntent || C.VisibleQuestions)
		if (!Need || !Bool(*Need, TEXT("visible")) || AudienceRole(*C.Root, Agent, C.Issuer) != TEXT("member")) return C.Fail(TEXT("private"));
	if (!Need) return C.Fail(TEXT("unknown_need"));
	C.Output->SetNumberField(TEXT("value"), NeedAt(*Need, C.Now));
	C.Output->SetNumberField(TEXT("rate"), Int(*Need, TEXT("rate")));
	C.Output->SetNumberField(TEXT("per"), Int(*Need, TEXT("per"), 1000));
	C.Output->SetNumberField(TEXT("due"), NeedDue(*Need));
	return true;
}

void RegisterNeeds()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_need"), &ESG::Simulation::ChangeNeed, TEXT("host agent:id need:id generation:count? value:int? add:int? rate:int? per:count? min:int? max:int? high:int? low:int? interrupt:bool? visible:bool? remove:bool? > value:int due:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_need_value"), &ESG::Simulation::AskNeed, TEXT("live agent:id need:id > value:int rate:int per:int due:int"));
}
}
