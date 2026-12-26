// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorState.h"

namespace ESG::Director
{
bool Compose(FContext& C,const FRow& A,const FRow& S,const FRow& Bucket,int64 Used,bool Commit)
{
	const auto Group=Str(A,TEXT("group")), Dimension=Str(A,TEXT("bucket"));
	const auto* Members=Obj(A,TEXT("composition"));
	const auto Difficulty=Positive(A,TEXT("difficulty"),1000,10000), Party=Positive(A,TEXT("party"),1000,10000);
	const auto& Slots=Arr(A,TEXT("slots"));
	if (!Id(Group) || !Members || Members->Values.IsEmpty() || Members->Values.Num()>32 ||
		!Difficulty || !Party || !IdList(A,TEXT("participants")) || Arr(A,TEXT("participants")).Num()>32 ||
		!OptionalFields(A,EJson::Array,{TEXT("slots")})) return C.Fail(TEXT("invalid_group"));
	TArray<FString> Ordered;
	for (const auto& P : Arr(A,TEXT("participants"))) Ordered.Add(P->AsString());
	Ordered.Sort();
	const auto Stream=C.Scope+TEXT("|")+Str(A,TEXT("source"))+TEXT("|")+Group+TEXT("|")+
		LexToString(Int(*Obj(S,TEXT("definition")),TEXT("seed")));
	auto Counts=MakeShared<FRow>();
	TArray<FValue> Plans;
	int64 Total=0;
	for (const auto& Key : SortedKeys(*Members))
	{
		const auto* M=Obj(*Members,Key);
		if (!Id(Key) || !M || !Id(Str(*M,TEXT("subject"))) || !Positive(*M,TEXT("cost")) ||
			!Positive(*M,TEXT("quantity"),1) || !OptionalIds(*M,{TEXT("mode")})) return C.Fail(TEXT("invalid_member"));
		const auto Mode=Str(*M,TEXT("mode"),TEXT("fixed"));
		const auto Low=Positive(*M,TEXT("min"),1,32), High=Positive(*M,TEXT("max"),Low,32);
		if (!Low || High<Low || (Mode!=TEXT("fixed") && Mode!=TEXT("scaled") && Mode!=TEXT("each")) ||
			(Mode==TEXT("each") && (Ordered.IsEmpty() || High!=1))) return C.Fail(TEXT("invalid_member"));
		const auto Roll=Low+Draw(Stream+TEXT("|")+Key+TEXT("|count"),static_cast<uint32>(High-Low+1));
		const int64 Count=Mode==TEXT("each") ? Ordered.Num() : Mode==TEXT("scaled") ?
			FMath::Max<int64>(Low,(Roll*Difficulty*Party+500000)/1000000) : Roll;
		if (Plans.Num()+Count>32) return C.Fail(TEXT("group_limit"));
		Counts->SetNumberField(Key,Count);
		Total+=Count*Int(*M,TEXT("cost"));
		for (int32 Index=0; Index<Count; ++Index)
		{
			auto Plan=MakeShared<FRow>();
			const auto ID=Group+TEXT("_m")+LexToString(Plans.Num()+1);
			if (!Id(ID)) return C.Fail(TEXT("invalid_group"));
			Plan->SetStringField(TEXT("entry"),ID);
			Plan->SetStringField(TEXT("subject"),Str(*M,TEXT("subject")));
			Plan->SetNumberField(TEXT("quantity"),Int(*M,TEXT("quantity"),1));
			Ensure(*Plan,TEXT("costs")).SetNumberField(Dimension,Int(*M,TEXT("cost")));
			if (Mode==TEXT("each")) Plan->SetStringField(TEXT("participant"),Ordered[Index]);
			if (Commit)
			{
				const auto* Slot=Slots.IsValidIndex(Plans.Num()) ? AsRow(Slots[Plans.Num()]) : nullptr;
				if (!Slot) return C.Fail(TEXT("missing_placement"));
				for (auto Field : {TEXT("sites"),TEXT("kind"),TEXT("checks"),TEXT("fallback"),TEXT("hold_ms")})
					if (Slot->HasField(Field)) Plan->SetField(Field,Slot->TryGetField(Field));
			}
			Plans.Add(MakeShared<FJsonValueObject>(Plan));
		}
	}
	const bool Fits=Total<=Int(Bucket,TEXT("capacity"))-Used;
	if (Commit)
	{
		if (!Fits) return C.Fail(TEXT("capacity_exceeded"));
		if (Plans.Num()!=Slots.Num()) return C.Fail(TEXT("invalid_group"));
		FRow Action;
		for (auto Field : {TEXT("source"),TEXT("session"),TEXT("revision"),TEXT("fire"),TEXT("group")})
			if (A.HasField(Field)) Action.SetField(Field,A.TryGetField(Field));
		Action.SetArrayField(TEXT("members"),Plans);
		if (!C.Run(TEXT("director_reserve_group"),Action)) return false;
		auto& Record=Ensure(Table(C,TEXT("rosters")),Group);
		Record.SetArrayField(TEXT("participants"),Arr(A,TEXT("participants")));
		Record.SetObjectField(TEXT("counts"),Clone(*Counts));
		Record.SetNumberField(TEXT("revision"),Int(A,TEXT("revision")));
	}
	C.Output=MakeShared<FRow>();
	C.Output->SetObjectField(TEXT("counts"),Counts);
	C.Output->SetArrayField(TEXT("members"),Plans);
	C.Output->SetNumberField(TEXT("cost"),Total);
	C.Output->SetBoolField(TEXT("value"),Fits);
	return true;
}

static bool Wave(FContext& C,const FRow& A)
{
	const auto Owner=Str(A,TEXT("source")), Dimension=Str(A,TEXT("bucket"));
	const auto* S=Obj(Table(C,TEXT("sources")),Owner);
	const auto& Bank=Table(C,TEXT("population"));
	const auto* B=Allocation::BucketOf(Bank,Dimension);
	if (C.bResolvedIntent || !S || !B || !Current(C,*S,A) || !OpenAt(*S,C.Now) || Int(*S,TEXT("revision"))!=Int(A,TEXT("revision")))
		return C.Fail(TEXT("stale_source"));
	return Compose(C,A,*S,*B,Allocation::Load(Bank,Dimension),true);
}

// All contenders are observed at one host boundary. A failed physical check
// does not debit its buckets or advance that participant's fairness cursor.
static bool Admit(FContext& C,const FRow& A)
{
	const auto Owner=Str(A,TEXT("source"));
	auto& Sources=Table(C,TEXT("sources"));
	const auto* Contenders=Obj(A,TEXT("contenders"));
	if (C.bResolvedIntent || !Obj(Sources,Owner) || !Contenders || Contenders->Values.Num()>64 ||
		Contenders->Values.IsEmpty()) return C.Fail(TEXT("invalid_contenders"));
	auto& S=Ensure(Sources,Owner);
	if (!Current(C,S,A) || !OpenAt(S,C.Now) || Int(S,TEXT("revision"))!=Int(A,TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	auto& Rotation=Ensure(S,TEXT("rotation"));
	struct FTurn
	{
		FString Name;
		int64 Tick,Priority;
		bool Wrap;
	};
	TArray<FTurn> Turns;
	int32 Candidates=0;
	for (const auto& Pair : Contenders->Values)
	{
		const auto* Entry=AsRow(Pair.Value);
		if (!Id(Pair.Key) || !Entry || !Id(Str(*Entry,TEXT("entry"))) || !Id(Str(*Entry,TEXT("subject"))) ||
			!Obj(*Entry,TEXT("costs")) || !Obj(*Entry,TEXT("sites")) ||
			!OptionalIntegers(*Entry,{TEXT("priority")},0,100) || !OptionalFields(*Entry,EJson::Boolean,{TEXT("eligible")}) ||
			!OptionalIntegers(*Entry,{TEXT("due")},0)) return C.Fail(TEXT("invalid_contenders"));
		const auto Due=Int(*Entry,TEXT("due")), Priority=Int(*Entry,TEXT("priority"));
		if (Due>C.Now || !Bool(*Entry,TEXT("eligible"),true)) continue;
		Candidates+=Obj(*Entry,TEXT("sites"))->Values.Num();
		for (const auto& Fallback : Arr(*Entry,TEXT("fallback"))) if (AsRow(Fallback)) Candidates+=AsRow(Fallback)->Values.Num();
		if (Candidates>512) return C.Fail(TEXT("candidate_limit"));
		const auto Last=Str(Rotation,LexToString(Priority));
		Turns.Add(FTurn{Pair.Key,Due,Priority,Pair.Key.Compare(Last,ESearchCase::CaseSensitive)<=0});
	}
	Turns.Sort([](const FTurn& L,const FTurn& R)
	{
		if (L.Tick!=R.Tick) return L.Tick<R.Tick;
		if (L.Priority!=R.Priority) return L.Priority>R.Priority;
		if (L.Wrap!=R.Wrap) return !L.Wrap;
		return L.Name<R.Name;
	});
	for (const auto& Turn : Turns)
	{
		auto Plan=Clone(*Obj(*Contenders,Turn.Name));
		if (!Allocation::Fits(Table(C,TEXT("population")),*Obj(*Plan,TEXT("costs")))) continue;
		for (auto Field : {TEXT("source"),TEXT("revision"),TEXT("session")})
			if (A.HasField(Field)) Plan->SetField(Field,A.TryGetField(Field));
		Plan->SetStringField(TEXT("participant"),Turn.Name);
		FRow Chosen;
		if (!Candidate(C,*Plan,{},Chosen)) return false;
		if (!Chosen.HasField(TEXT("destination"))) continue;
		if (!ReserveOne(C,*Plan,{})) return false;
		Rotation.SetStringField(LexToString(Turn.Priority),Turn.Name);
		C.Output->SetNumberField(TEXT("wait"),C.Now-Turn.Tick);
		return true;
	}
	return C.Fail(TEXT("no_admission"));
}

void RegisterDirectorGroup()
{
	FESGContext::Register(TEXT("director"), TEXT("director_wave"), &ESG::Director::Wave);
	FESGContext::Register(TEXT("director"), TEXT("director_admit"), &ESG::Director::Admit);
}
}
