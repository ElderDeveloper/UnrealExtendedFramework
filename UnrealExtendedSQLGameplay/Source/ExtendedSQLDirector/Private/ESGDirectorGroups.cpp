// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorState.h"

namespace ESG::Director
{
// Free units of a limit. A plan without a bucket belongs to a dimension that has none.
static bool RoomOf(FContext& C, const FRow& A, int64& Room, int64& Used)
{
	Room = MAX_int32;
	Used = 0;
	if (!A.HasField(TEXT("bucket"))) return true;
	const auto& All = Bank(*C.Root,TEXT("population"));
	const auto* B = Allocation::BucketOf(All,Str(A,TEXT("bucket")));
	if (!B) return C.Fail(TEXT("missing_capacity"));
	Used = Int(*B,TEXT("used"));
	Room = Int(*B,TEXT("capacity"))-Used;
	return true;
}

static bool ValidMix(const FRow& M)
{
	return Id(Str(M,TEXT("subject"))) && Positive(M,TEXT("cost")) && OptionalIntegers(M,{TEXT("cap"),TEXT("minimum")},0) &&
		OptionalIntegers(M,{TEXT("chance"),TEXT("subject_chance")},0,1000000) && OptionalIntegers(M,{TEXT("min"),TEXT("max")},1,10000) &&
		OptionalFields(M,EJson::Number,{TEXT("weight"),TEXT("scale")}) && OptionalFields(M,EJson::Boolean,{TEXT("eligible")}) &&
		Num(M,TEXT("weight")) >= 0 && Num(M,TEXT("weight")) <= 30000 && Num(M,TEXT("scale"),1) >= 0 && Num(M,TEXT("scale"),1) <= 1000 &&
		Int(M,TEXT("max"),Int(M,TEXT("min"),1)) >= Int(M,TEXT("min"),1);
}

// Plan one provisional group. A host can reserve each pick in the same Rules plan.
static bool Plan(FContext& C, const FRow& A)
{
	const FString Owner = Str(A,TEXT("source")), Participant = Str(A,TEXT("participant"));
	const auto* S = Find(*C.Root,TEXT("sources"),Owner);
	const auto* Mix = Obj(A,TEXT("mix"));
	if (S && IsGuest(C) && Str(DefinitionOf(*S),TEXT("visible")) == TEXT("host")) return C.Fail(TEXT("private"));
	if (!S || Resting(*S) || Bool(*S,TEXT("reconciling")) || !OpenAt(*S,C.Now) ||
		(!A.HasField(TEXT("composition")) && (!Mix || Mix->Values.Num() > 128))) return C.Fail(TEXT("bad_mix"));
	int64 Room, Used;
	if (!RoomOf(C,A,Room,Used)) return false;
	if (A.HasField(TEXT("composition"))) return Compose(C,A,*S,Room,false);
	TMap<FString,int32> Copies;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
	{
		const auto* E = AsRow(Pair.Value);
		if (E && !Is(*E,TEXT("retired")) && !Is(*E,TEXT("away")) && Says(*E,TEXTVIEW("participant"),Participant)) ++Copies.FindOrAdd(Str(*E,TEXT("subject")));
	}
	const int64 Intensity = Pressure(*S,C.Now);
	const double Target = Num(A,TEXT("target")) * Intensity / 1000.0;
	if (!OptionalFields(A,EJson::Number,{TEXT("target")}) || !FMath::IsFinite(Target) || Target < 0 || Target > MAX_int32) return C.Fail(TEXT("invalid_target"));
	C.Output->SetNumberField(TEXT("intensity"),Intensity);
	C.Output->SetNumberField(TEXT("vacancies"),FMath::Max<int64>(0,FMath::Min<int64>(FMath::CeilToInt(Target)-Used,Room)));
	C.Output->SetNumberField(TEXT("target"),Target);
	C.Output->SetNumberField(TEXT("used"),Used);
	TMap<FString,int32> Weights;
	for (const auto& Pair : Mix->Values)
	{
		const auto* M = AsRow(Pair.Value);
		if (!Id(FString(*Pair.Key)) || !M || !ValidMix(*M)) return C.Fail(TEXT("invalid_member"));
		const int32 Count = Copies.FindRef(Str(*M,TEXT("subject")));
		if (Int(*M,TEXT("cost")) > Room || Int(*M,TEXT("minimum")) > Intensity || !Bool(*M,TEXT("eligible"),true) || Count >= Int(*M,TEXT("cap"),MAX_int32)) continue;
		const double Weight = Num(*M,TEXT("weight")) / FMath::Square(1.0+Count);
		if (Weight > 0) Weights.Add(FString(*Pair.Key),FMath::Max(1,FMath::RoundToInt(Weight*1000)));
	}
	if (Used >= Target) return true;
	const FString Stream = C.Scope + TEXT("|") + Owner + TEXT("|") + Participant + TEXT("|") + LexToString(SeedOf(*S)) + TEXT("|") + Str(A,TEXT("occurrence"));
	const FString Winner = PickOf(*S,Weights,Stream + TEXT("|mix"));
	const auto* M = Obj(*Mix,Winner);
	if (!M || DrawOf(*S,Stream + TEXT("|chance")) >= Int(*M,TEXT("chance"),1000000) || DrawOf(*S,Stream + TEXT("|subject")) >= Int(*M,TEXT("subject_chance"),1000000)) return true;
	const int64 Low = Int(*M,TEXT("min"),1), High = Int(*M,TEXT("max"),Low);
	const int64 Rolled = Low + DrawOf(*S,Stream + TEXT("|count"),static_cast<uint32>(High-Low+1));
	const int64 Count = FMath::Max<int64>(Low,FMath::RoundToInt(Rolled*Num(*M,TEXT("scale"),1.0)));
	if (Count*Int(*M,TEXT("cost")) > Room || Count+Copies.FindRef(Str(*M,TEXT("subject"))) > Int(*M,TEXT("cap"),MAX_int32)) return true;
	C.Output->SetStringField(TEXT("member"),Winner);
	C.Output->SetStringField(TEXT("subject"),Str(*M,TEXT("subject")));
	C.Output->SetNumberField(TEXT("count"),Count);
	C.Output->SetNumberField(TEXT("cost"),Int(*M,TEXT("cost")));
	return true;
}

bool Compose(FContext& C, const FRow& A, const FRow& S, int64 Room, bool bCommit)
{
	const FString Group = Str(A,TEXT("group")), Dimension = Str(A,TEXT("bucket"));
	const auto* Members = Obj(A,TEXT("composition"));
	const int64 Difficulty = Positive(A,TEXT("difficulty"),1000,10000), Party = Positive(A,TEXT("party"),1000,10000), Minimum = Positive(A,TEXT("minimum"),1,32);
	const auto& Slots = Arr(A,TEXT("slots"));
	if (!Id(Group) || !Members || Members->Values.IsEmpty() || Members->Values.Num() > 32 || !Difficulty || !Party || !Minimum ||
		!IdList(A,TEXT("participants")) || Arr(A,TEXT("participants")).Num() > 32 || !OptionalFields(A,EJson::Array,{TEXT("slots")})) return C.Fail(TEXT("invalid_group"));
	TArray<FString> Players, Keys;
	for (const auto& P : Arr(A,TEXT("participants"))) Players.Add(P->AsString());
	Players.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	for (const FString& Key : SortedKeys(*Members))
	{
		const auto* M = Obj(*Members,Key);
		const FString Mode = M ? Str(*M,TEXT("mode"),TEXT("fixed")) : FString();
		if (!Id(Key) || !M || !Id(Str(*M,TEXT("subject"))) || !Positive(*M,TEXT("cost")) || !Positive(*M,TEXT("quantity"),1) || !OptionalIntegers(*M,{TEXT("order")}) ||
			!OptionalFields(*M,EJson::Boolean,{TEXT("optional")}) || !Positive(*M,TEXT("min"),1,32) || Int(*M,TEXT("max"),Int(*M,TEXT("min"),1)) < Int(*M,TEXT("min"),1) || Int(*M,TEXT("max"),1) > 32 ||
			(Mode != TEXT("fixed") && Mode != TEXT("scaled") && Mode != TEXT("each")) || (Mode == TEXT("each") && (Players.IsEmpty() || Int(*M,TEXT("max"),1) != 1))) return C.Fail(TEXT("invalid_member"));
		Keys.Add(Key);
	}
	// The authored order decides who has to stay behind when the place gets tight.
	Keys.StableSort([&](const FString& L, const FString& R){ return Int(*Obj(*Members,L),TEXT("order")) < Int(*Obj(*Members,R),TEXT("order")); });
	const FString Stream = C.Scope + TEXT("|") + Str(A,TEXT("source")) + TEXT("|") + Group + TEXT("|") + LexToString(SeedOf(S));
	auto Counts = MakeShared<FRow>();
	TArray<FValue> Plans;
	TArray<TPair<int64,bool>> Prices;
	for (const FString& Key : Keys)
	{
		const auto& M = *Obj(*Members,Key);
		const FString Mode = Str(M,TEXT("mode"),TEXT("fixed"));
		const int64 Low = Int(M,TEXT("min"),1), High = Int(M,TEXT("max"),Low), Cost = Int(M,TEXT("cost"));
		const int64 Roll = Low + DrawOf(S,Stream + TEXT("|") + Key + TEXT("|count"),static_cast<uint32>(High-Low+1));
		const int64 Count = Mode == TEXT("each") ? Players.Num() : Mode == TEXT("scaled") ? FMath::Max<int64>(Low,(Roll*Difficulty*Party+500000)/1000000) : Roll;
		if (Plans.Num()+Count > 32) return C.Fail(TEXT("group_limit"));
		Counts->SetNumberField(Key,Count);
		for (int32 Index=0; Index<Count; ++Index)
		{
			auto Plan = MakeShared<FRow>();
			const FString Entry = Group + TEXT("_m") + LexToString(Plans.Num()+1);
			if (!Id(Entry)) return C.Fail(TEXT("invalid_group"));
			Plan->SetStringField(TEXT("entry"),Entry);
			Plan->SetStringField(TEXT("subject"),Str(M,TEXT("subject")));
			Plan->SetNumberField(TEXT("quantity"),Int(M,TEXT("quantity"),1));
			auto& Costs = Ensure(*Plan,TEXT("costs"));
			if (!Dimension.IsEmpty()) Costs.SetNumberField(Dimension,Cost);
			if (Mode == TEXT("each")) Plan->SetStringField(TEXT("participant"),Players[Index]);
			if (Bool(M,TEXT("optional"))) Plan->SetBoolField(TEXT("optional"),true);
			if (bCommit)
			{
				const auto* Slot = Slots.IsValidIndex(Plans.Num()) ? AsRow(Slots[Plans.Num()]) : nullptr;
				if (!Slot) return C.Fail(TEXT("missing_placement"));
				for (const TCHAR* Field : {TEXT("sites"),TEXT("kind"),TEXT("checks"),TEXT("fallback"),TEXT("hold_ms")})
					if (Slot->HasField(Field)) Plan->SetField(Field,Slot->TryGetField(Field));
			}
			Prices.Add({Dimension.IsEmpty() ? 0 : Cost,Bool(M,TEXT("optional"))});
			Plans.Add(MakeShared<FJsonValueObject>(Plan));
		}
	}
	int64 Total = 0;
	int32 Joining = 0;
	for (const auto& Price : Prices) if (!Price.Value) { Total += Price.Key; ++Joining; }
	const bool bFits = Total <= Room;
	for (const auto& Price : Prices) if (Price.Value && Total+Price.Key <= Room) { Total += Price.Key; ++Joining; }
	TSharedPtr<FRow> Reserved;
	if (bCommit)
	{
		if (!bFits) return Refuse(C,TEXT("capacity_exceeded"),Dimension);
		if (Plans.Num() != Slots.Num()) return C.Fail(TEXT("invalid_group"));
		FRow Action;
		for (const TCHAR* Field : {TEXT("source"),TEXT("session"),TEXT("revision"),TEXT("fire"),TEXT("group"),TEXT("minimum")})
			if (A.HasField(Field)) Action.SetField(Field,A.TryGetField(Field));
		Action.SetArrayField(TEXT("members"),Plans);
		if (!C.Run(TEXT("director_reserve_group"),Action)) return false;
		Reserved = C.Output;
		auto& Record = Edit(C,TEXT("rosters"),Group);
		Record.SetArrayField(TEXT("participants"),Arr(A,TEXT("participants")));
		Record.SetObjectField(TEXT("counts"),Clone(*Counts));
		Record.SetNumberField(TEXT("revision"),Int(A,TEXT("revision")));
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetObjectField(TEXT("counts"),Counts);
	C.Output->SetArrayField(TEXT("members"),Plans);
	C.Output->SetNumberField(TEXT("cost"),Total);
	C.Output->SetNumberField(TEXT("trimmed"),Plans.Num()-Joining);
	C.Output->SetBoolField(TEXT("value"),bFits && Joining >= Minimum);
	if (Reserved)
	{
		C.Output->SetField(TEXT("reserved"),Reserved->TryGetField(TEXT("members")));
		if (Reserved->HasField(TEXT("left_out"))) C.Output->SetField(TEXT("left_out"),Reserved->TryGetField(TEXT("left_out")));
	}
	return true;
}

static bool Wave(FContext& C, const FRow& A)
{
	const auto* S = Find(*C.Root,TEXT("sources"),Str(A,TEXT("source")));
	if (!HostOnly(C)) return false;
	if (!S) return C.Fail(TEXT("stale_source"));
	if (!Current(C,*S,A)) return false;
	if (!OpenAt(*S,C.Now) || Int(*S,TEXT("revision")) != Int(A,TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	int64 Room, Used;
	const auto Pinned = Clone(*S);
	return RoomOf(C,A,Room,Used) && Compose(C,A,*Pinned,Room,true);
}

// All contenders are observed at one host boundary. A failed physical check
// does not debit its buckets or advance that participant's fairness cursor.
static bool Admit(FContext& C, const FRow& A)
{
	const FString Owner = Str(A,TEXT("source"));
	const auto* S = Find(*C.Root,TEXT("sources"),Owner);
	const auto* Contenders = Obj(A,TEXT("contenders"));
	if (!HostOnly(C)) return false;
	if (!S || !Contenders || Contenders->Values.Num() > 64 || Contenders->Values.IsEmpty()) return C.Fail(TEXT("invalid_contenders"));
	if (!Current(C,*S,A)) return false;
	if (!OpenAt(*S,C.Now) || Int(*S,TEXT("revision")) != Int(A,TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	const auto* Rotation = Obj(*S,TEXT("rotation"));
	struct FTurn
	{
		FString Name;
		int64 Tick, Priority;
		bool bWrap;
	};
	TArray<FTurn> Turns;
	int32 Candidates = 0;
	for (const auto& Pair : Contenders->Values)
	{
		const auto* Entry = AsRow(Pair.Value);
		if (!Id(FString(*Pair.Key)) || !Entry || !Id(Str(*Entry,TEXT("entry"))) || !Id(Str(*Entry,TEXT("subject"))) ||
			(Entry->HasField(TEXT("costs")) && !Obj(*Entry,TEXT("costs"))) || !Obj(*Entry,TEXT("sites")) ||
			!OptionalIntegers(*Entry,{TEXT("priority")},0,100) || !OptionalFields(*Entry,EJson::Boolean,{TEXT("eligible")}) ||
			!OptionalIntegers(*Entry,{TEXT("due")},0)) return C.Fail(TEXT("invalid_contenders"));
		const int64 Due = Int(*Entry,TEXT("due")), Priority = Int(*Entry,TEXT("priority"));
		if (Due > C.Now || !Bool(*Entry,TEXT("eligible"),true)) continue;
		Candidates += Obj(*Entry,TEXT("sites"))->Values.Num();
		for (const auto& Fallback : Arr(*Entry,TEXT("fallback"))) if (AsRow(Fallback)) Candidates += AsRow(Fallback)->Values.Num();
		if (Candidates > 512) return C.Fail(TEXT("candidate_limit"));
		const FString Last = Rotation ? Str(*Rotation,LexToString(Priority)) : FString();
		Turns.Add(FTurn{FString(*Pair.Key),Due,Priority,FString(*Pair.Key).Compare(Last,ESearchCase::CaseSensitive) <= 0});
	}
	Turns.Sort([](const FTurn& L, const FTurn& R)
	{
		if (L.Tick != R.Tick) return L.Tick < R.Tick;
		if (L.Priority != R.Priority) return L.Priority > R.Priority;
		if (L.bWrap != R.bWrap) return !L.bWrap;
		return L.Name.Compare(R.Name,ESearchCase::CaseSensitive) < 0;
	});
	auto Skipped = MakeShared<FRow>();
	for (const auto& Turn : Turns)
	{
		auto Plan = Clone(*Obj(*Contenders,Turn.Name));
		for (const TCHAR* Field : {TEXT("source"),TEXT("revision"),TEXT("session")})
			if (A.HasField(Field)) Plan->SetField(Field,A.TryGetField(Field));
		Plan->SetStringField(TEXT("participant"),Turn.Name);
		// A contender whose plan is out of date loses this turn. It does not take the turn of the next one.
		FString Refusal;
		if (!C.Attempt([&]{ return ReserveOne(C,*Plan,{}); },Refusal)) { Skipped->SetStringField(Turn.Name,Refusal); continue; }
		const auto Entry = C.Output;
		Ensure(Edit(C,TEXT("sources"),Owner),TEXT("rotation")).SetStringField(LexToString(Turn.Priority),Turn.Name);
		C.Output = Entry;
		C.Output->SetNumberField(TEXT("wait"),C.Now-Turn.Tick);
		if (Skipped->Values.Num()) C.Output->SetObjectField(TEXT("skipped"),Skipped);
		return true;
	}
	return Refuse(C,TEXT("no_admission"),Skipped->Values.Num() ? TEXT("contenders.") + SortedKeys(*Skipped)[0] : FString());
}

void RegisterGroups()
{
	FESGContext::Register(TEXT("director"), TEXT("director_plan"), &ESG::Director::Plan, TEXT("live source:id bucket:id? target:number? mix:object? participant:id? occurrence:id? group:id? composition:object? participants:ids? difficulty:count? party:count? minimum:count? revision:int? session:id? > intensity:int? target:number? used:int? vacancies:int? member:id? subject:id? count:int? cost:int? counts:object? members:array? trimmed:int? value:bool?"));
	FESGContext::Register(TEXT("director"), TEXT("director_wave"), &ESG::Director::Wave, TEXT("host source:id revision:int group:id composition:object slots:array bucket:id? session:id? fire:id? participants:ids? difficulty:count? party:count? minimum:count? > counts:object members:array cost:int trimmed:int value:bool reserved:object? left_out:object?"));
	FESGContext::Register(TEXT("director"), TEXT("director_admit"), &ESG::Director::Admit, TEXT("host source:id revision:int contenders:object session:id? > entry:id life:id? source:id subject:id state:id generation:int delivery:int revision:int quantity:int destination:id participant:text? group:id? space:id? kind:id? costs:object? cells:array? until:int? fence:int? at:int? since:int? fire:id? cause:id? warning:object? member:id? load:number? ready:int? stays:int? leaves:int? binding:id? binding_generation:int? evidence:id? home:id? cleanup_required:bool? released:bool? exhausted:bool? outcome:id? by:id? ended:int? rewarded:bool? owed:text? wait:int skipped:object?"));
}
}
