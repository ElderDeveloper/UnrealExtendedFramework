// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

namespace ESG::Scenarios
{
bool ProvidersMatch(const FRow& Definition, const FRow& A)
{
	const auto* Required = Obj(Definition,TEXT("providers"));
	const auto* Available = Obj(A,TEXT("providers"));
	if (!Required) return true;
	for (const auto& Pair : Required->Values)
		if (!Available || Int(*Available,Pair.Key)!=Int(*Required,Pair.Key)) return false;
	return true;
}

static bool Requote(FContext& C,const FRow& A)
{
	auto* Run = RunOf(C,A);
	if (!Run || C.bResolvedIntent || Str(*Run,TEXT("state"))!=TEXT("forming") ||
		Int(A,TEXT("quote"))!=Int(*Run,TEXT("quote")) || Int(A,TEXT("roster"))!=Int(*Run,TEXT("roster")) ||
		!Positive(A,TEXT("quote")) || !OptionalFields(A,EJson::Array,{TEXT("admission")})) return C.Fail(TEXT("stale_quote"));
	Run->SetNumberField(TEXT("quote"),Int(*Run,TEXT("quote"))+1);
	if (A.HasField(TEXT("admission"))) Ensure(*Run,TEXT("definition")).SetArrayField(TEXT("admission"),Arr(A,TEXT("admission")));
	C.Output->SetNumberField(TEXT("quote"),Int(*Run,TEXT("quote")));
	return true;
}

bool Prepare(FContext& C,FRow& Run,const FRow& A)
{
	if (Str(Run,TEXT("state"))!=TEXT("forming") || Int(Run,TEXT("roster"))!=Int(A,TEXT("roster")))
		return C.Fail(TEXT("roster_changed"));
	if (!OptionalIntegers(A,{TEXT("sequence")},0)) return C.Fail(TEXT("invalid_sequence"));
	if (Run.HasField(TEXT("quote")) && Int(A,TEXT("quote"))!=Int(Run,TEXT("quote"))) return C.Fail(TEXT("stale_quote"));
	auto& Party = Ensure(Run,TEXT("party"));
	int32 Members = 0;
	for (const auto& Pair : Party.Values)
	{
		auto& P = *Pair.Value->AsObject();
		if (Bool(P,TEXT("final"))) continue;
		if (Int(P,TEXT("ready"))!=Int(Run,TEXT("roster")) || Int(P,TEXT("quote"))!=Int(Run,TEXT("quote")))
			return C.Fail(TEXT("not_ready"));
		if (Standing(P)) ++Members;
		P.SetNumberField(TEXT("sequence"),Int(A,TEXT("sequence")));
	}
	if (Members<Int(Run,TEXT("quorum"))) return C.Fail(TEXT("no_quorum"));
	Run.SetNumberField(TEXT("sequence"),Int(A,TEXT("sequence")));
	return true;
}

static bool BeginTravel(FContext& C,const FRow& A)
{
	auto* Run = RunOf(C,A);
	if (!Run || C.bResolvedIntent || !Id(Str(A,TEXT("destination"))) || !OptionalIntegers(A,{TEXT("elapsed")},0))
		return C.Fail(TEXT("invalid_travel"));
	const auto& D = Ensure(*Run,TEXT("definition"));
	const int64 Elapsed = Int(A,TEXT("elapsed"),-1);
	const int64 Limit = Positive(D,TEXT("load_ms"),30000);
	if (Elapsed<0 || !Limit || Elapsed>9007199254740991LL-Limit ||
		(D.HasField(TEXT("destination")) && Str(A,TEXT("destination"))!=Str(D,TEXT("destination"))))
		return C.Fail(TEXT("invalid_travel"));
	if (!ProvidersMatch(D,A)) return C.Fail(TEXT("provider_unavailable"));
	if (!Prepare(C,*Run,A)) return false;
	auto& T = Ensure(*Run,TEXT("travel"));
	T.SetNumberField(TEXT("generation"),Int(T,TEXT("generation"))+1);
	T.SetNumberField(TEXT("elapsed"),Elapsed);
	T.SetNumberField(TEXT("due"),Elapsed+Limit);
	T.SetStringField(TEXT("destination"),Str(A,TEXT("destination")));
	Run->SetStringField(TEXT("state"),TEXT("preparing"));
	for (const auto& Pair : Ensure(*Run,TEXT("party")).Values)
		if (!Bool(*Pair.Value->AsObject(),TEXT("final"))) Pair.Value->AsObject()->SetBoolField(TEXT("arriving"),true);
	C.Output = Clone(T);
	C.Output->SetStringField(TEXT("run"),Str(A,TEXT("run")));
	C.Emit(TEXT("scenario_prepared"),*C.Output);
	return true;
}

static bool Arrive(FContext& C,const FRow& A)
{
	auto* Run = RunOf(C,A);
	if (!Run || (Str(*Run,TEXT("state"))!=TEXT("preparing") && Str(*Run,TEXT("state"))!=TEXT("active")) ||
		!Obj(*Run,TEXT("travel"))) return C.Fail(TEXT("stale_arrival"));
	auto& T = Ensure(*Run,TEXT("travel"));
	auto& Party = Ensure(*Run,TEXT("party"));
	const auto Key = Str(A,TEXT("participant"));
	const auto* Member = Obj(Party,Key);
	const int64 Elapsed = Int(A,TEXT("elapsed"),-1);
	const bool Waiting = Str(*Run,TEXT("state"))==TEXT("preparing");
	if (!Member || Str(*Member,TEXT("player"))!=C.Issuer || !Bool(*Member,TEXT("connected")) || Bool(*Member,TEXT("final")) ||
		!Bool(*Member,TEXT("arriving")) || Int(*Member,TEXT("connection"),1)!=Int(A,TEXT("connection")) ||
		Str(T,TEXT("destination"))!=Str(A,TEXT("destination")) || Int(T,TEXT("generation"))!=Int(A,TEXT("generation")) ||
		Elapsed<Int(T,TEXT("elapsed")) || (Waiting && Elapsed>=Int(T,TEXT("due"))) || (!Waiting && !Bool(A,TEXT("safe"))))
		return C.Fail(TEXT("stale_arrival"));
	auto& P = Ensure(Party,Key);
	P.SetBoolField(TEXT("arriving"),false);
	T.SetNumberField(TEXT("elapsed"),Elapsed);
	if (!Waiting)
	{
		if (Int(A,TEXT("sequence"),-1)<=Int(*Run,TEXT("sequence"))) return C.Fail(TEXT("unsafe_entry"));
		P.SetNumberField(TEXT("sequence"),Int(A,TEXT("sequence")));
		Run->SetNumberField(TEXT("roster"),Int(*Run,TEXT("roster"))+1);
		if (Str(*Run,TEXT("leader")).IsEmpty()) Elect(*Run);
	}
	else if (!T.HasField(TEXT("first")) && Str(P,TEXT("role"))!=TEXT("spectator"))
	{
		T.SetNumberField(TEXT("first"),Elapsed);
		const int64 Grace = Int(Ensure(*Run,TEXT("definition")),TEXT("first_ms"));
		if (Grace>0 && Grace<Int(T,TEXT("due"))-Elapsed) T.SetNumberField(TEXT("due"),Elapsed+Grace);
	}
	return true;
}

static bool ReleaseSeat(FContext& C,FRow& Run,const FString& Key)
{
	auto& Holds = Ensure(Run,TEXT("holds"));
	if (const auto* Hold = Obj(Holds,Key))
	{
		const auto Copy = Clone(*Hold);
		Holds.RemoveField(Key);
		if (!Steps(C,*Copy,TEXT("release"))) return false;
	}
	auto& P = Ensure(Ensure(Run,TEXT("party")),Key);
	P.SetBoolField(TEXT("final"),true);
	P.SetStringField(TEXT("state"),TEXT("cancelled"));
	Run.SetNumberField(TEXT("roster"),Int(Run,TEXT("roster"))+1);
	if (Str(Run,TEXT("leader"))==Key) Elect(Run);
	return true;
}

static bool Depart(FContext& C,const FRow& A)
{
	auto* R = RunOf(C,A);
	if (!R || (Str(*R,TEXT("state"))!=TEXT("forming") && Str(*R,TEXT("state"))!=TEXT("preparing")) ||
		Int(A,TEXT("roster"))!=Int(*R,TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	const auto Key = Str(A,TEXT("participant"));
	const auto* P = Obj(Ensure(*R,TEXT("party")),Key);
	if (!P || Bool(*P,TEXT("final")) || (C.bResolvedIntent && Str(*P,TEXT("player"))!=C.Issuer)) return C.Fail(TEXT("not_member"));
	return ReleaseSeat(C,*R,Key);
}

bool ReleaseTravel(FContext& C,FRow& Run,const FRow& A,bool& Aborted)
{
	auto& T = Ensure(Run,TEXT("travel"));
	const int64 Elapsed = Int(A,TEXT("elapsed"),-1);
	if (Elapsed<Int(T,TEXT("elapsed")) || Int(A,TEXT("generation"))!=Int(T,TEXT("generation")) ||
		Str(A,TEXT("destination"))!=Str(T,TEXT("destination"))) return C.Fail(TEXT("stale_arrival"));
	auto& Party = Ensure(Run,TEXT("party"));
	int32 Ready = 0, Waiting = 0;
	for (const auto& Pair : Party.Values)
	{
		const auto& P = *AsRow(Pair.Value);
		if (Bool(P,TEXT("final")) || Str(P,TEXT("role"))==TEXT("spectator")) continue;
		if (Standing(P)) ++Ready;
		else ++Waiting;
	}
	if (!Bool(A,TEXT("abort")) && Waiting && Elapsed<Int(T,TEXT("due"))) return C.Fail(TEXT("still_loading"));
	T.SetNumberField(TEXT("elapsed"),Elapsed);
	Aborted = Bool(A,TEXT("abort")) || Ready<Int(Run,TEXT("quorum"));
	if (Aborted)
	{
		Run.SetStringField(TEXT("state"),TEXT("cancelled"));
		for (const auto& Key : SortedKeys(Party))
			if (!Bool(*Obj(Party,Key),TEXT("final")) && !ReleaseSeat(C,Run,Key)) return false;
		if (!Steps(C,Ensure(Run,TEXT("definition")),TEXT("compensation"))) return false;
		C.Output->SetStringField(TEXT("run"),Str(Run,TEXT("run")));
		C.Output->SetStringField(TEXT("state"),TEXT("cancelled"));
		C.Emit(TEXT("scenario_cancelled"),*C.Output);
	}
	else Elect(Run);
	return true;
}

void RegisterTravel()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_requote"), &ESG::Scenarios::Requote);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_prepare"), &ESG::Scenarios::BeginTravel);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_arrive"), &ESG::Scenarios::Arrive);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_depart"), &ESG::Scenarios::Depart);
}
}

bool ESG::ScenarioViewCurrent(const FJsonObject& Captured,const FJsonObject& Current)
{
	const auto* Before = Obj(Captured,TEXT("participant"));
	const auto* After = Obj(Current,TEXT("participant"));
	if (!Before || !After || !Bool(*After,TEXT("connected")) || !Id(Str(Current,TEXT("state"))) ||
		!Id(Str(*After,TEXT("run"))) || !Id(Str(*After,TEXT("participant"))) || !Id(Str(*After,TEXT("player"))) ||
		Int(*After,TEXT("life"))<1 || Int(*After,TEXT("connection"),1)<1 || Current.Values.Num()!=Captured.Values.Num()) return false;
	for (auto Field : {TEXT("epoch"),TEXT("roster"),TEXT("inventory"),TEXT("objectives")})
		if (Int(Current,Field)<1) return false;
	// A teammate can fall without advancing the roster. Quote and travel data
	// can also change without changing this participant's revisions.
	for (const auto& Pair : Captured.Values)
	{
		const auto* Value = Current.Values.Find(Pair.Key);
		if (!Value || !*Value || !Pair.Value || !FJsonValue::CompareEqual(*Pair.Value,**Value)) return false;
	}
	return true;
}
