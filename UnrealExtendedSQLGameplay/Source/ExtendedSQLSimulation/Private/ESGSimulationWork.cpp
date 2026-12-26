// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationWork.h"

namespace ESG::Simulation
{
bool CanRelease(FContext& C,const FRow& Worker)
{
	const auto Agent = Str(Worker,TEXT("agent"));
	if (Bool(Worker,TEXT("hired")) || Worker.HasField(TEXT("job")) || Worker.HasField(TEXT("paused")) ||
		Worker.HasField(TEXT("route")) || Int(Worker,TEXT("due"))>C.Now ||
		Table(C,TEXT("wakes")).HasField(Agent) || Table(C,TEXT("committed")).HasField(Agent)) return false;
	for (const auto& Pair : Table(C,TEXT("tickets")).Values)
	{
		const auto& T = *AsRow(Pair.Value);
		if (Str(T,TEXT("holder"))!=Agent) continue;
		const auto State = Str(T,TEXT("state"));
		if (State==TEXT("waiting") || State==TEXT("reserved") || State==TEXT("occupied")) return false;
	}
	return true;
}

static bool Census(FContext& C,const FRow& A)
{
	const auto Role = Str(A,TEXT("role"));
	const int64 Target = Int(A,TEXT("target"),-1);
	const auto* Candidates = Obj(A,TEXT("pool"));
	if (C.bResolvedIntent || !Id(Role) || Target<0 || Target>512 ||
		(A.HasField(TEXT("pool")) && (!Candidates || Candidates->Values.Num()>512))) return C.Fail(TEXT("invalid_target"));
	auto& Agents = Table(C,TEXT("agents"));
	auto& Posts = Table(C,TEXT("posts"));
	int32 Count = 0, Pinned = 0, Removed = 0, Added = 0;
	TArray<FString> Free;
	for (const auto& Key : SortedKeys(Agents))
	{
		const auto& W = *Obj(Agents,Key);
		if (Str(W,TEXT("role"))!=Role || Bool(W,TEXT("retired"))) continue;
		++Count;
		if (CanRelease(C,W)) Free.Add(Key);
		else ++Pinned;
	}
	while (Count>Target && !Free.IsEmpty())
	{
		const auto Agent = Free.Pop(EAllowShrinking::No);
		auto& W = Ensure(Agents,Agent);
		const auto Post = Str(W,TEXT("post"));
		if (!Post.IsEmpty() && Str(Posts,Post)==Agent) Posts.RemoveField(Post);
		W.RemoveField(TEXT("post"));
		W.SetBoolField(TEXT("retired"),true);
		W.SetNumberField(TEXT("token"),Int(W,TEXT("token"))+1);
		++Removed;
		--Count;
	}
	if (Candidates)
	{
		for (const auto& Key : SortedKeys(*Candidates))
		{
			if (Count>=Target) break;
			const auto* Person = Obj(*Candidates,Key);
			if (!Person || !Id(Key) || !OptionalFields(*Person,EJson::Boolean,{TEXT("eligible")})) return C.Fail(TEXT("invalid_agent"));
			const auto* Existing = Obj(Agents,Key);
			if ((Existing && !Bool(*Existing,TEXT("retired"))) || !Bool(*Person,TEXT("eligible"),true)) continue;
			bool Eligible;
			if (!Condition(C,*Person,Eligible)) return false;
			if (!Eligible) continue;
			auto Input = Clone(*Person);
			Input->SetStringField(TEXT("role"),Role);
			Input->SetStringField(TEXT("agent"),Key);
			if (!C.Run(TEXT("simulation_register"),*Input)) return false;
			++Count;
			++Added;
			if (Added>=64) break;
		}
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("count"),Count);
	C.Output->SetNumberField(TEXT("pinned"),Pinned);
	C.Output->SetNumberField(TEXT("removed"),Removed);
	C.Output->SetNumberField(TEXT("added"),Added);
	C.Output->SetNumberField(TEXT("shortfall"),FMath::Max<int64>(0,Target-Count));
	C.Output->SetBoolField(TEXT("more"),Added>=64 && Count<Target);
	return true;
}

static bool Upgrade(FContext& C,const FRow& A)
{
	const auto Agent = Str(A,TEXT("agent"));
	auto& Agents = Table(C,TEXT("agents"));
	const auto* Mapping = Obj(A,TEXT("rename"));
	const int64 Version = Positive(A,TEXT("to_version"));
	if (C.bResolvedIntent || !Obj(Agents,Agent) || !Mapping || !IdList(A,TEXT("available")) ||
		Arr(A,TEXT("available")).IsEmpty() || Arr(A,TEXT("available")).Num()>256 || Mapping->Values.Num()>256)
		return C.Fail(TEXT("invalid_upgrade"));
	auto& W = Ensure(Agents,Agent);
	if (Int(W,TEXT("generation"))!=Int(A,TEXT("generation")) || Int(W,TEXT("token"))!=Int(A,TEXT("token")) ||
		Int(W,TEXT("version"),1)!=Int(A,TEXT("version")) || Version<=Int(W,TEXT("version"),1) ||
		Bool(W,TEXT("retired")) || W.HasField(TEXT("job")) || W.HasField(TEXT("paused")) || W.HasField(TEXT("route")))
		return C.Fail(TEXT("stale_profile"));
	TSet<FString> Available;
	for (const auto& Value : Arr(A,TEXT("available"))) Available.Add(Value->AsString());
	for (const auto& Pair : Mapping->Values)
		if (!Id(Pair.Key) || !Available.Contains(Str(*Mapping,Pair.Key))) return C.Fail(TEXT("invalid_upgrade"));
	auto Change = [&](FRow& Data)
	{
		if (!Data.HasField(TEXT("duty"))) return true;
		const auto Duty = Str(Data,TEXT("duty"));
		if (Duty==TEXT("waiting") || Duty==TEXT("idle") || Duty==TEXT("arrived")) return true;
		const auto To = Str(*Mapping,Duty,Duty);
		if (!Available.Contains(To)) return false;
		Data.SetStringField(TEXT("duty"),To);
		return true;
	};
	if (!Change(W)) return C.Fail(TEXT("missing_step"));
	auto& Wakes = Table(C,TEXT("wakes"));
	if (Obj(Wakes,Agent))
	{
		auto& Wake = Ensure(Wakes,Agent);
		if (!Change(Wake)) return C.Fail(TEXT("missing_step"));
		for (const auto& Shift : Arr(Wake,TEXT("shifts")))
			if (!AsRow(Shift) || !Change(*Shift->AsObject())) return C.Fail(TEXT("missing_step"));
		for (const auto& Group : Arr(Wake,TEXT("routine")))
		{
			if (!AsRow(Group)) return C.Fail(TEXT("missing_step"));
			FRow Updated;
			for (const auto& Pair : Group->AsObject()->Values)
			{
				const auto Name = Str(*Mapping,Pair.Key,Pair.Key);
				if (!Available.Contains(Name) || Updated.HasField(Name)) return C.Fail(TEXT("missing_step"));
				Updated.SetField(Name,Pair.Value);
			}
			Group->AsObject()->Values = MoveTemp(Updated.Values);
		}
		Wake.SetNumberField(TEXT("token"),Int(W,TEXT("token"))+1);
	}
	W.SetNumberField(TEXT("version"),Version);
	W.SetNumberField(TEXT("token"),Int(W,TEXT("token"))+1);
	C.Output = Clone(W);
	C.Output->RemoveField(TEXT("seed"));
	return true;
}

static bool Offer(FContext& C,const FRow& A)
{
	auto& Jobs = Table(C,TEXT("jobs"));
	const auto Key = Str(A,TEXT("job"));
	if (C.bResolvedIntent || !Id(Key) || Jobs.HasField(Key) || !Id(Str(A,TEXT("duty"))) || !Positive(A,TEXT("duration")) ||
		!OptionalIntegers(A,{TEXT("priority")},0,1000) || !OptionalIntegers(A,{TEXT("skill")},0,1000) ||
		!OptionalIntegers(A,{TEXT("deadline")},C.Now+1) || !OptionalIds(A,{TEXT("role")}) || !Positive(A,TEXT("version"),1) ||
		!OptionalFields(A,EJson::Boolean,{TEXT("interruptible")}) || !OptionalFields(A,EJson::Array,{TEXT("actions"),TEXT("compensate")}) ||
		!IdList(A,TEXT("requires")) || Arr(A,TEXT("requires")).Num()>32) return C.Fail(TEXT("invalid_offer"));
	for (const auto& ID : Arr(A,TEXT("requires"))) if (!Jobs.HasField(ID->AsString())) return C.Fail(TEXT("unknown_dependency"));
	auto Job = Clone(A);
	Job->SetStringField(TEXT("issuer"),C.Issuer);
	Job->SetStringField(TEXT("state"),TEXT("offered"));
	Job->SetNumberField(TEXT("revision"),1);
	Job->SetNumberField(TEXT("remaining"),Int(A,TEXT("duration")));
	Job->SetNumberField(TEXT("version"),Int(A,TEXT("version"),1));
	Job->RemoveField(TEXT("agent"));
	Jobs.SetObjectField(Key,Job);
	C.Output->SetStringField(TEXT("job"),Key);
	C.Output->SetNumberField(TEXT("revision"),1);
	return true;
}

static FString Ineligible(FContext& C,const FRow& W,const FRow& J)
{
	if (J.HasField(TEXT("role")) && Str(J,TEXT("role"))!=Str(W,TEXT("role"))) return TEXT("wrong_role");
	if (Int(W,TEXT("skill"))<Int(J,TEXT("skill"))) return TEXT("unqualified");
	if (C.Now>9007199254740991LL-Int(J,TEXT("remaining")) ||
		C.Now+Int(J,TEXT("remaining"))>Int(J,TEXT("deadline"),MAX_int64)) return TEXT("too_late");
	for (const auto& Key : Arr(J,TEXT("requires")))
	{
		const auto* Dependency = Obj(Table(C,TEXT("jobs")),Key->AsString());
		if (!Dependency || Str(*Dependency,TEXT("state"))!=TEXT("completed")) return TEXT("dependency");
	}
	bool Pass = false;
	TGuardValue<FString> Origin(C.Issuer,Str(J,TEXT("issuer")));
	if (!Condition(C,J,Pass) || !Pass) return TEXT("blocked");
	return {};
}

static void SetDuty(FContext& C,FRow& W,FRow& J,bool Begin)
{
	const auto Key = Str(J,TEXT("job"));
	if (Begin)
	{
		J.SetStringField(TEXT("state"),TEXT("running"));
		J.SetStringField(TEXT("agent"),Str(W,TEXT("agent")));
		J.SetNumberField(TEXT("generation"),Int(W,TEXT("generation")));
		J.SetNumberField(TEXT("start"),C.Now);
		W.SetStringField(TEXT("job"),Key);
		W.SetStringField(TEXT("duty"),Str(J,TEXT("duty")));
	}
	else
	{
		W.RemoveField(TEXT("job"));
		W.SetStringField(TEXT("duty"),TEXT("idle"));
	}
	W.SetNumberField(TEXT("logical_at"),C.Now);
	W.SetNumberField(TEXT("due"),Begin ? C.Now+Int(J,TEXT("remaining")) : C.Now);
	W.SetNumberField(TEXT("token"),Int(W,TEXT("token"))+1);
	J.SetNumberField(TEXT("revision"),Int(J,TEXT("revision"))+1);
	C.Emit(TEXT("activity_changed"),W);
}

static bool Pause(FContext& C,FRow& W,FRow& J,const FRow& A)
{
	if (W.HasField(TEXT("paused")) || !Bool(J,TEXT("interruptible")) || !Bool(A,TEXT("safe")) ||
		C.Now>=Int(W,TEXT("due"))) return C.Fail(TEXT("unsafe_interrupt"));
	J.SetNumberField(TEXT("remaining"),Int(W,TEXT("due"))-C.Now);
	J.SetStringField(TEXT("state"),TEXT("paused"));
	W.SetStringField(TEXT("paused"),Str(J,TEXT("job")));
	SetDuty(C,W,J,false);
	return true;
}

static bool AcceptJob(FContext& C,const FRow& A)
{
	const auto Agent = Str(A,TEXT("agent"));
	auto& Agents = Table(C,TEXT("agents"));
	const auto* Candidates = Obj(A,TEXT("offers"));
	if (C.bResolvedIntent || !Candidates || Candidates->Values.IsEmpty() || Candidates->Values.Num()>128 || !Obj(Agents,Agent))
		return C.Fail(TEXT("invalid_assignment"));
	auto& W = Ensure(Agents,Agent);
	if (Int(W,TEXT("generation"))!=Int(A,TEXT("generation")) || Int(W,TEXT("token"))!=Int(A,TEXT("token")) ||
		Bool(W,TEXT("retired"))) return C.Fail(TEXT("stale_wake"));
	auto& Jobs = Table(C,TEXT("jobs"));
	const auto CurrentKey = Str(W,TEXT("job"));
	const auto* Working = Obj(Jobs,CurrentKey);
	if (W.HasField(TEXT("route")) || !Str(W,TEXT("post")).IsEmpty() || Table(C,TEXT("wakes")).HasField(Agent) ||
		(!Working && Int(W,TEXT("due"))>C.Now)) return C.Fail(TEXT("agent_committed"));
	int64 Best = MIN_int64, Rejected = MIN_int64;
	FString Selected, Other, Reason;
	auto Reject = [&](const FString& Name,int64 Score,const FString& Why)
	{
		if (Score>Rejected || (Score==Rejected && Name<Other)) { Other=Name; Rejected=Score; Reason=Why; }
	};
	for (const auto& Key : SortedKeys(*Candidates))
	{
		const auto* Input = Obj(*Candidates,Key);
		const auto* Job = Obj(Jobs,Key);
		if (!Input || !Job || !OptionalIntegers(*Input,{TEXT("cost")},0,999999) ||
			!Input->HasTypedField<EJson::Boolean>(TEXT("reachable"))) return C.Fail(TEXT("invalid_assignment"));
		const int64 Score = Int(*Job,TEXT("priority"))*1000000-Int(*Input,TEXT("cost"));
		FString Why;
		if (Int(*Job,TEXT("revision"))!=Int(*Input,TEXT("revision")) || Str(*Job,TEXT("state"))!=TEXT("offered")) Why=TEXT("stale_offer");
		else if (!Bool(*Input,TEXT("reachable"))) Why=TEXT("unreachable");
		else if (Working && Int(*Working,TEXT("priority"))>=Int(*Job,TEXT("priority"))) Why=TEXT("lower_priority");
		else Why=Ineligible(C,W,*Job);
		if (!C.Error.IsEmpty()) return false;
		if (!Why.IsEmpty()) { Reject(Key,Score,Why); continue; }
		if (Score<=Best) { Reject(Key,Score,TEXT("lower_score")); continue; }
		if (!Selected.IsEmpty()) Reject(Selected,Best,TEXT("lower_score"));
		Selected=Key;
		Best=Score;
	}
	if (Selected.IsEmpty()) return C.Fail(Reason);
	if (Working && !Pause(C,W,Ensure(Jobs,CurrentKey),A)) return false;
	auto& Job = Ensure(Jobs,Selected);
	SetDuty(C,W,Job,true);
	FRow Decision;
	Decision.SetStringField(TEXT("job"),Selected);
	Decision.SetNumberField(TEXT("score"),Best);
	Decision.SetNumberField(TEXT("revision"),Int(Job,TEXT("revision")));
	Decision.SetNumberField(TEXT("token"),Int(W,TEXT("token")));
	if (!Other.IsEmpty())
	{
		Decision.SetStringField(TEXT("alternative"),Other);
		Decision.SetStringField(TEXT("reason"),Reason);
		Decision.SetNumberField(TEXT("alternative_score"),Rejected);
	}
	W.SetObjectField(TEXT("decision"),Clone(Decision));
	C.Output = Clone(Decision);
	return true;
}

static bool Work(FContext& C,const FRow& A)
{
	const auto Key = Str(A,TEXT("job")), Op = Str(A,TEXT("action"));
	auto& Jobs = Table(C,TEXT("jobs"));
	if (C.bResolvedIntent || !Obj(Jobs,Key)) return C.Fail(TEXT("unknown_job"));
	auto& J = Ensure(Jobs,Key);
	const auto State = Str(J,TEXT("state"));
	if (Int(J,TEXT("revision"))!=Int(A,TEXT("revision")) || State==TEXT("completed") || State==TEXT("cancelled"))
		return C.Fail(TEXT("stale_offer"));
	const bool Cancel = Op==TEXT("cancel");
	if (State==TEXT("offered"))
	{
		if (!Cancel) return C.Fail(TEXT("unassigned"));
		J.SetNumberField(TEXT("revision"),Int(J,TEXT("revision"))+1);
	}
	else
	{
		const auto Agent = Str(A,TEXT("agent"));
		auto& Agents = Table(C,TEXT("agents"));
		if (Str(J,TEXT("agent"))!=Agent || !Obj(Agents,Agent)) return C.Fail(TEXT("stale_assignment"));
		auto& W = Ensure(Agents,Agent);
		const bool Paused = State==TEXT("paused");
		if (Int(A,TEXT("generation"))!=Int(J,TEXT("generation")) || Int(W,TEXT("generation"))!=Int(J,TEXT("generation")) ||
			Int(A,TEXT("token"))!=Int(W,TEXT("token")) || Str(W,Paused ? TEXT("paused") : TEXT("job"))!=Key)
			return C.Fail(TEXT("stale_assignment"));
		if (Paused && Cancel)
		{
			W.RemoveField(TEXT("paused"));
			J.SetNumberField(TEXT("revision"),Int(J,TEXT("revision"))+1);
		}
		else if (Paused)
		{
			if (Op!=TEXT("resume") || W.HasField(TEXT("job")) || W.HasField(TEXT("route")) || Table(C,TEXT("wakes")).HasField(Agent) ||
				Int(W,TEXT("due"))>C.Now || !Bool(A,TEXT("verified")) || !Ineligible(C,W,J).IsEmpty()) return C.Fail(TEXT("cannot_resume"));
			W.RemoveField(TEXT("paused"));
			SetDuty(C,W,J,true);
		}
		else if (Op==TEXT("pause"))
		{
			if (!Pause(C,W,J,A)) return false;
		}
		else
		{
			if (!Cancel && (Op!=TEXT("complete") || C.Now<Int(W,TEXT("due")) || !Bool(A,TEXT("verified"))))
				return C.Fail(TEXT("unfinished"));
			if (!Cancel)
			{
				bool Pass = false;
				TGuardValue<FString> Source(C.Issuer,Str(J,TEXT("issuer")));
				if (!Condition(C,J,Pass) || !Pass) return C.Fail(TEXT("blocked"));
				J.SetStringField(TEXT("state"),TEXT("completed"));
				J.SetNumberField(TEXT("remaining"),0);
			}
			SetDuty(C,W,J,false);
		}
	}
	if (Cancel) J.SetStringField(TEXT("state"),TEXT("cancelled"));
	if (Cancel || Op==TEXT("complete"))
	{
		TGuardValue<FString> Source(C.Issuer,Str(J,TEXT("issuer")));
		if (!Steps(C,J,Cancel ? TEXT("compensate") : TEXT("actions"))) return false;
		C.Emit(TEXT("simulation_job_resolved"),J);
	}
	C.Output = Clone(J);
	return true;
}

void RegisterWork()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_census"), &ESG::Simulation::Census);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_upgrade"), &ESG::Simulation::Upgrade);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_offer"), &ESG::Simulation::Offer);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_assign_job"), &ESG::Simulation::AcceptJob);
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_work"), &ESG::Simulation::Work);
}
}
