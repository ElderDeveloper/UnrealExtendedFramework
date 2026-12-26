// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorState.h"

namespace ESG::Director
{
bool InitializeTiming(FContext& C,FRow& S,const FRow& A)
{
	if (!OptionalFields(A,EJson::Array,{TEXT("curve")}) || Arr(A,TEXT("curve")).Num()>64 ||
		!OptionalIntegers(A,{TEXT("catalog"),TEXT("interval"),TEXT("duration"),TEXT("timer_amount")},1,MAX_int32) ||
		!OptionalIntegers(A,{TEXT("first")},0,MAX_int32) || !OptionalIds(A,{TEXT("marker"),TEXT("timer_child")}) ||
		!OptionalIntegers(A,{TEXT("intensity")},0,1000000) || (A.HasField(TEXT("first")) && !A.HasField(TEXT("interval"))))
		return C.Fail(TEXT("invalid_timing"));
	int64 Last = -1;
	for (const auto& Item : Arr(A,TEXT("curve")))
	{
		const auto* Point = AsRow(Item);
		if (!Point || Int(*Point,TEXT("at"),-1)<=Last || Int(*Point,TEXT("at"))>MAX_int32 ||
			Int(*Point,TEXT("value"),-1)<0 || Int(*Point,TEXT("value"))>1000000) return C.Fail(TEXT("invalid_curve"));
		Last=Int(*Point,TEXT("at"));
	}
	if (A.HasField(TEXT("interval")))
	{
		const int64 Due = C.Now+Int(A,TEXT("first"),Int(A,TEXT("interval")));
		if (Due>9007199254740991LL) return C.Fail(TEXT("clock_overflow"));
		S.SetNumberField(TEXT("timer"),Due);
	}
	if (A.HasField(TEXT("duration")))
	{
		if (C.Now>9007199254740991LL-Int(A,TEXT("duration"))) return C.Fail(TEXT("clock_overflow"));
		S.SetNumberField(TEXT("stop_at"),C.Now+Int(A,TEXT("duration")));
	}
	return true;
}

int64 Pressure(const FRow& S,int64 Now)
{
	const int64 Elapsed = Now-Int(S,TEXT("started"));
	int64 PriorAt=0, Prior=1000;
	bool First=true;
	for (const auto& Item : Arr(*Obj(S,TEXT("definition")),TEXT("curve")))
	{
		const auto& Point = *AsRow(Item);
		const auto At=Int(Point,TEXT("at")), Value=Int(Point,TEXT("value"));
		if (Elapsed<At)
		{
			if (First) return (Int(S,TEXT("intensity"))*Value+500)/1000;
			const auto Span=At-PriorAt;
			const int64 Interpolated = (Prior*(At-Elapsed)+Value*(Elapsed-PriorAt)+Span/2)/Span;
			return (Int(S,TEXT("intensity"))*Interpolated+500)/1000;
		}
		PriorAt=At;
		Prior=Value;
		First=false;
	}
	return (Int(S,TEXT("intensity"))*Prior+500)/1000;
}

// Verify both directions. A surviving reservation without a charge is as
// unsafe as a surviving charge with no reservation to release it.
bool Audit(FContext& C)
{
	const auto& Bank = Table(C,TEXT("population"));
	const auto* Leases = Obj(Bank,TEXT("leases"));
	const auto& Destinations = Table(C,TEXT("destinations"));
	const auto& Entries = Table(C,TEXT("entries"));
	const auto& Bindings = Table(C,TEXT("bindings"));
	TMap<FString,int64> Used;
	TSet<FString> Claims;
	int32 Active=0;
	for (const auto& Pair : Entries.Values)
	{
		const auto* E = AsRow(Pair.Value);
		if (!E || !Obj(Table(C,TEXT("sources")),Str(*E,TEXT("source"))) || Str(*E,TEXT("entry"))!=Pair.Key)
			return C.Fail(TEXT("orphaned_entry"));
		const auto State=Str(*E,TEXT("state"));
		if (State==TEXT("retired") || State==TEXT("away")) continue;
		if (State!=TEXT("pending") && State!=TEXT("dispatching") && State!=TEXT("unresolved") && State!=TEXT("live"))
			return C.Fail(TEXT("invalid_entry_state"));
		++Active;
		const auto* Lease = Allocation::Lease(Bank,Pair.Key);
		const auto* Costs = Obj(*E,TEXT("costs"));
		if (!Allocation::Matches(Lease,Str(*E,TEXT("source")),Int(*E,TEXT("fence"))) || !Costs || !Obj(*Lease,TEXT("costs")) ||
			Json(*Costs)!=Json(*Obj(*Lease,TEXT("costs")))) return C.Fail(TEXT("orphaned_charge"));
		for (const auto& Charge : Costs->Values)
		{
			const int64 Units=Positive(*Costs,Charge.Key);
			if (!Units || !Allocation::BucketOf(Bank,Charge.Key)) return C.Fail(TEXT("orphaned_charge"));
			Used.FindOrAdd(Charge.Key)+=Units;
		}
		const auto Site=Str(*E,TEXT("destination"));
		if (Str(Destinations,Site)!=Pair.Key) return C.Fail(TEXT("lost_destination"));
		Claims.Add(Site);
		for (const auto& Cell : Arr(*E,TEXT("cells")))
		{
			if (Str(Destinations,Cell->AsString())!=Pair.Key) return C.Fail(TEXT("lost_destination"));
			Claims.Add(Cell->AsString());
		}
		if (State==TEXT("live") || Bool(*E,TEXT("cleanup_required")))
		{
			const auto* Life=Obj(Bindings,Str(*E,TEXT("binding")));
			if (!Life || Str(*Life,TEXT("entry"))!=Pair.Key ||
				Int(*Life,TEXT("generation"))!=Int(*E,TEXT("binding_generation"))) return C.Fail(TEXT("orphaned_binding"));
		}
	}
	if (Active!=(Leases ? Leases->Values.Num() : 0) || Claims.Num()!=Destinations.Values.Num()) return C.Fail(TEXT("orphaned_charge"));
	if (const auto* Buckets=Obj(Bank,TEXT("buckets")))
		for (const auto& Pair : Buckets->Values)
			if (Allocation::Load(Bank,Pair.Key)!=Used.FindRef(Pair.Key)) return C.Fail(TEXT("orphaned_charge"));
	return true;
}

bool ReconcileState(FContext& C,FRow& S,const FString& Owner)
{
	int32 Outstanding=0;
	for (const auto& Pair : Table(C,TEXT("entries")).Values)
	{
		const auto& E=*AsRow(Pair.Value);
		if (Str(E,TEXT("source"))==Owner && Str(E,TEXT("state"))==TEXT("unresolved")) ++Outstanding;
	}
	S.SetBoolField(TEXT("reconciling"),Outstanding!=0);
	S.SetNumberField(TEXT("outstanding"),Outstanding);
	return true;
}

bool Recover(FContext& C,FRow& S,const FRow& A)
{
	const auto Key=Str(A,TEXT("source"));
	auto& Entries=Table(C,TEXT("entries"));
	if (Str(S,TEXT("state"))==TEXT("open") && !OpenAt(S,C.Now) && !Shut(C,S,Key,false)) return false;
	for (const auto& ID : SortedKeys(Entries))
	{
		const auto& E=*Obj(Entries,ID);
		if (Str(E,TEXT("source"))!=Key || Str(E,TEXT("state"))!=TEXT("pending") || Int(E,TEXT("until"),MAX_int64)>C.Now) continue;
		auto Input=Clone(E);
		Input->SetStringField(TEXT("session"),Str(S,TEXT("session")));
		if (!Expire(C,*Input)) return false;
	}
	return ReconcileState(C,S,Key);
}

static bool Advance(FContext& C,const FRow& A)
{
	const auto Source=Str(A,TEXT("source"));
	const auto Limit=Positive(A,TEXT("limit"),16,64);
	auto& Sources=Table(C,TEXT("sources"));
	if (C.bResolvedIntent || !Obj(Sources,Source) || !Limit) return C.Fail(TEXT("invalid_source"));
	auto& S=Ensure(Sources,Source);
	if (!Current(C,S,A) || Str(S,TEXT("state"))!=TEXT("open") || Int(S,TEXT("revision"))!=Int(A,TEXT("revision")))
		return C.Fail(TEXT("stale_source"));
	if (!Recover(C,S,A)) return false;
	const auto& D=*Obj(S,TEXT("definition"));
	int64 Done=0, Oldest=-1;
	while (Done<Limit && OpenAt(S,C.Now) && !Bool(S,TEXT("reconciling")) && Int(S,TEXT("timer"),MAX_int64)<=C.Now)
	{
		const int64 Due=Int(S,TEXT("timer")), Ordinal=Int(S,TEXT("boundary"))+1;
		const int64 Gap=Int(D,TEXT("interval"));
		if (Gap<1 || Due>9007199254740991LL-Gap) return C.Fail(TEXT("clock_overflow"));
		if (Oldest<0) Oldest=Due;
		FRow Input;
		Input.SetStringField(TEXT("source"),Source);
		Input.SetStringField(TEXT("session"),Str(S,TEXT("session")));
		Input.SetStringField(TEXT("occurrence"),TEXT("timer_")+LexToString(Ordinal));
		Input.SetStringField(TEXT("child"),Str(D,TEXT("timer_child")));
		Input.SetNumberField(TEXT("logical_at"),Due);
		Input.SetNumberField(TEXT("amount"),Int(D,TEXT("timer_amount"),1));
		TGuardValue<int64> LogicalClock(C.Now,Due);
		if (!RecordTrigger(C,Input,true)) return false;
		S.SetNumberField(TEXT("boundary"),Ordinal);
		S.SetNumberField(TEXT("timer"),Due+Gap);
		++Done;
	}
	C.Output=MakeShared<FRow>();
	C.Output->SetStringField(TEXT("state"),Str(S,TEXT("state")));
	C.Output->SetNumberField(TEXT("count"),Done);
	C.Output->SetNumberField(TEXT("overdue"),Oldest<0 ? 0 : C.Now-Oldest);
	C.Output->SetNumberField(TEXT("fires"),Int(S,TEXT("fires")));
	C.Output->SetNumberField(TEXT("attempts"),Int(S,TEXT("attempts")));
	C.Output->SetNumberField(TEXT("next"),OpenAt(S,C.Now) ? Int(S,TEXT("timer"),-1) : -1);
	C.Output->SetBoolField(TEXT("more"),OpenAt(S,C.Now) && Int(S,TEXT("timer"),MAX_int64)<=C.Now);
	return true;
}

static bool Migrate(FContext& C,const FRow& A)
{
	const auto Owner=Str(A,TEXT("source"));
	auto& Sources=Table(C,TEXT("sources"));
	const auto* Map=Obj(A,TEXT("rename"));
	if (C.bResolvedIntent || !Obj(Sources,Owner) || !Map || Map->Values.Num()>128 || !IdList(A,TEXT("available")) ||
		Arr(A,TEXT("available")).IsEmpty() || Arr(A,TEXT("available")).Num()>256) return C.Fail(TEXT("invalid_migration"));
	auto& S=Ensure(Sources,Owner);
	auto& D=Ensure(S,TEXT("definition"));
	const int64 Catalog=Positive(A,TEXT("to_catalog"));
	if (Str(S,TEXT("session"))!=Str(A,TEXT("session")) || Int(S,TEXT("revision"))!=Int(A,TEXT("revision")) ||
		Int(D,TEXT("catalog"),1)!=Int(A,TEXT("catalog")) || Catalog<=Int(D,TEXT("catalog"),1) ||
		Str(S,TEXT("state"))==TEXT("closed")) return C.Fail(TEXT("stale_source"));
	if (D.HasField(TEXT("provider")) && (Str(A,TEXT("provider"))!=Str(D,TEXT("provider")) ||
		Int(A,TEXT("version"))!=Int(D,TEXT("version")) || Positive(A,TEXT("to_version"))<Int(D,TEXT("version"))))
		return C.Fail(TEXT("provider_missing"));
	if (!Audit(C)) return false;
	TSet<FString> Available;
	for (const auto& Key : Arr(A,TEXT("available"))) Available.Add(Key->AsString());
	for (const auto& Pair : Map->Values)
		if (!Id(Pair.Key) || !Available.Contains(Str(*Map,Pair.Key))) return C.Fail(TEXT("invalid_migration"));
	for (const auto& Pair : Table(C,TEXT("entries")).Values)
	{
		auto& E=*Pair.Value->AsObject();
		if (Str(E,TEXT("source"))!=Owner || Str(E,TEXT("state"))==TEXT("retired")) continue;
		const auto Name=Str(E,TEXT("subject")), To=Str(*Map,Name,Name);
		if (!Available.Contains(To)) return C.Fail(TEXT("missing_subject"));
		if (To!=Name && (Str(E,TEXT("state"))==TEXT("dispatching") || Str(E,TEXT("state"))==TEXT("unresolved")))
			return C.Fail(TEXT("unresolved"));
		E.SetStringField(TEXT("subject"),To);
		if (To!=Name && Str(E,TEXT("state"))==TEXT("pending")) E.SetNumberField(TEXT("delivery"),Int(E,TEXT("delivery"))+1);
		E.SetNumberField(TEXT("revision"),Int(S,TEXT("revision"))+1);
	}
	D.SetNumberField(TEXT("catalog"),Catalog);
	if (D.HasField(TEXT("provider"))) D.SetNumberField(TEXT("version"),Int(A,TEXT("to_version")));
	S.SetNumberField(TEXT("revision"),Int(S,TEXT("revision"))+1);
	S.SetBoolField(TEXT("suspended"),false);
	if (!Recover(C,S,A)) return false;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("revision"),Int(S,TEXT("revision")));
	C.Output->SetNumberField(TEXT("catalog"),Catalog);
	return true;
}

static bool Publish(FContext& C,const FRow& A)
{
	const auto Source=Str(A,TEXT("source"));
	auto& Sources=Table(C,TEXT("sources"));
	const auto* Audience=Obj(A,TEXT("viewers"));
	if (C.bResolvedIntent || !Audience || !Obj(Sources,Source) || Audience->Values.Num()>128) return C.Fail(TEXT("invalid_view"));
	auto& S=Ensure(Sources,Source);
	if (!Current(C,S,A) || Int(S,TEXT("visibility"))!=Int(A,TEXT("visibility"),-1)) return C.Fail(TEXT("stale_view"));
	for (const auto& Pair : Audience->Values)
		if (!Id(Pair.Key) || (Str(*Audience,Pair.Key)!=TEXT("spectator") && Str(*Audience,Pair.Key)!=TEXT("participant")))
			return C.Fail(TEXT("invalid_view"));
	S.SetObjectField(TEXT("audience"),Clone(*Audience));
	S.SetNumberField(TEXT("visibility"),Int(S,TEXT("visibility"))+1);
	C.Output->SetNumberField(TEXT("visibility"),Int(S,TEXT("visibility")));
	return true;
}

bool View(FContext& C,const FRow& A)
{
	C.bLiveQuestion=true;
	const auto Source=Str(A,TEXT("source"));
	const auto* S=Obj(Table(C,TEXT("sources")),Source);
	const auto* Audience=S ? Obj(*S,TEXT("audience")) : nullptr;
	const auto Role=Audience ? Str(*Audience,C.Issuer) : FString();
	if (Role.IsEmpty() || Bool(*S,TEXT("suspended"))) return C.Fail(TEXT("not_visible"));
	if (A.HasField(TEXT("visibility")) && Int(*S,TEXT("visibility"))!=Int(A,TEXT("visibility"))) return C.Fail(TEXT("stale_view"));
	C.Output->SetStringField(TEXT("source"),Source);
	C.Output->SetStringField(TEXT("value"),Str(*S,TEXT("state")));
	C.Output->SetNumberField(TEXT("revision"),Int(*S,TEXT("revision")));
	C.Output->SetNumberField(TEXT("visibility"),Int(*S,TEXT("visibility")));
	int32 Live=0;
	for (const auto& Pair : Table(C,TEXT("entries")).Values)
	{
		const auto& E=*AsRow(Pair.Value);
		if (Str(E,TEXT("source"))==Source && Str(E,TEXT("state"))==TEXT("live")) ++Live;
	}
	C.Output->SetNumberField(TEXT("live"),Live);
	const auto* Warnings=Obj(*S,TEXT("warnings"));
	const auto Marker=Str(*Obj(*S,TEXT("definition")),TEXT("marker"));
	if (Role==TEXT("participant") && OpenAt(*S,C.Now) && Warnings && !Marker.IsEmpty())
	{
		int64 Due=MAX_int64;
		for (const auto& Pair : Warnings->Values) Due=FMath::Min(Due,Int(*AsRow(Pair.Value),TEXT("due")));
		if (Due!=MAX_int64)
		{
			C.Output->SetStringField(TEXT("marker"),Marker);
			C.Output->SetNumberField(TEXT("due"),Due);
		}
	}
	return true;
}

void RegisterDirectorState()
{
	FESGContext::Register(TEXT("director"), TEXT("director_advance"), &ESG::Director::Advance);
	FESGContext::Register(TEXT("director"), TEXT("director_migrate"), &ESG::Director::Migrate);
	FESGContext::Register(TEXT("director"), TEXT("director_publish"), &ESG::Director::Publish);
	FESGContext::Register(TEXT("director"), TEXT("director_view"), &ESG::Director::View);
}
}
