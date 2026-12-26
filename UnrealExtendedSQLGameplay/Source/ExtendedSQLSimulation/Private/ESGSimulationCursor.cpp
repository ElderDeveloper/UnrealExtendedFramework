// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationCursor.h"
#include "ESGContext.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"

void FESGSimulationCursor::Reset()
{
	check(IsInGameThread());
	Identity.Reset();
	Pending.Reset();
	Subject.Reset();
	Duty.Reset();
	Life=Grant=Token=Segment=End=0;
	Sampled=Placed=-1;
	Position=Goal=FVector::ZeroVector;
	bPoint=bGoal=false;
	Body.Reset();
	++Binding;
}

bool FESGSimulationCursor::Begin(const FString& Scope, const FString& Viewer, int64 ViewerGeneration,
	const FString& Agent, int64 Generation, int64 Revision, FJsonObject& Query)
{
	check(IsInGameThread());
	using namespace ESG;
	Query.Values.Reset();
	if (!Id(Scope) || !Id(Viewer) || !Id(Agent) || FMath::Min3(ViewerGeneration,Generation,Revision)<1 ||
		FMath::Max3(ViewerGeneration,Generation,Revision)>9007199254740991LL)
	{
		Reset();
		return false;
	}
	const FString Boundary=Scope+TEXT("/")+Viewer+TEXT("/")+LexToString(ViewerGeneration);
	if (Identity!=Boundary || Subject!=Agent || Life!=Generation || Grant!=Revision) Reset();
	Identity=Boundary;
	Subject=Agent;
	Life=Generation;
	Grant=Revision;
	Pending=TEXT("view_")+FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	Query.SetStringField(TEXT("do"),TEXT("simulation_work_state"));
	Query.SetStringField(TEXT("agent"),Agent);
	Query.SetNumberField(TEXT("generation"),Generation);
	Query.SetNumberField(TEXT("revision"),Revision);
	Query.SetStringField(TEXT("view_ticket"),Pending);
	return true;
}

bool FESGSimulationCursor::Accept(const FJsonObject& View)
{
	check(IsInGameThread());
	using namespace ESG;
	if (Pending.IsEmpty() || !Pending.Equals(Str(View,TEXT("view_ticket")),ESearchCase::CaseSensitive)) return false;
	Pending.Reset();
	auto Invalid=[this](){ Reset(); return false; };
	const auto At=Int(View,TEXT("sample_ms"),-1), Start=Int(View,TEXT("start"),-1), Until=Int(View,TEXT("end"),-1);
	const auto Next=Int(View,TEXT("token")), Route=Int(View,TEXT("segment"),View.HasField(TEXT("segment")) ? -1 : 0);
	if (!Subject.Equals(Str(View,TEXT("agent")),ESearchCase::CaseSensitive) || Life!=Int(View,TEXT("generation")) ||
		Grant!=Int(View,TEXT("revision")) || Next<1 || Route<0 || At<0 || Start<0 || Until<Start || !Id(Str(View,TEXT("value"))))
		return Invalid();
	if (At<Sampled || Next<Token || (Route && Route<Segment)) return false;
	auto Point=[](const FJsonObject* Row,FVector& Result)
	{
		if (!Row || Row->Values.Num()!=3) return false;
		const auto X=Int(*Row,TEXT("x"),MAX_int64), Y=Int(*Row,TEXT("y"),MAX_int64), Z=Int(*Row,TEXT("z"),MAX_int64);
		if (FMath::Min3(X,Y,Z)<-10000000 || FMath::Max3(X,Y,Z)>10000000) return false;
		Result=FVector(double(X),double(Y),double(Z));
		return true;
	};
	bPoint=View.HasField(TEXT("position"));
	bGoal=View.HasField(TEXT("goal"));
	Position=Goal=FVector::ZeroVector;
	if ((bPoint && !Point(Obj(View,TEXT("position")),Position)) || (Route && !bPoint) ||
		(bGoal && (!Route || !Point(Obj(View,TEXT("goal")),Goal)))) return Invalid();
	Token=Next;
	if (Route) Segment=Route;
	Sampled=At;
	End=Until;
	Duty=Str(View,TEXT("value"));
	return true;
}

bool FESGSimulationCursor::Sample(int64 WorldMs, FVector& Out) const
{
	check(IsInGameThread());
	Out=FVector::ZeroVector;
	if (!bPoint || WorldMs<Sampled) return false;
	Out=Position;
	if (bGoal && End>Sampled)
		Out=FMath::Lerp(Position,Goal,double(FMath::Min(WorldMs,End)-Sampled)/double(End-Sampled));
	return true;
}

uint64 FESGSimulationCursor::Attach(AActor* Actor)
{
	check(IsInGameThread());
	++Binding;
	Body.Reset();
	Placed=-1;
	if (Identity.IsEmpty() || !IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetIsReplicated() ||
		!Actor->GetRootComponent() || Actor->GetRootComponent()->GetMobility()!=EComponentMobility::Movable) return 0;
	Body=Actor;
	return Binding;
}

bool FESGSimulationCursor::Place(uint64 Handle, int64 WorldMs)
{
	check(IsInGameThread());
	auto* Actor=Body.Get();
	FVector Point;
	if (!Handle || Handle!=Binding || !Actor || Actor->IsActorBeingDestroyed() || Actor->GetIsReplicated() ||
		WorldMs<Placed || !Sample(WorldMs,Point)) return false;
	Placed=WorldMs;
	return Actor->SetActorLocation(Point,false,nullptr,ETeleportType::TeleportPhysics);
}

bool FESGSimulationCursor::Detach(uint64 Handle)
{
	check(IsInGameThread());
	if (!Handle || Handle!=Binding) return false;
	++Binding;
	Body.Reset();
	return true;
}
