// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationCursor.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"
#include "ESGSQLFixture.h"

namespace ESG::Simulation::Bodies
{
static UWorld* CreateWorld()
{
	if (!GEngine) return nullptr;
	const auto Options=UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
	auto* World=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&Options);
	if (World) GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	return World;
}

static AActor* Spawn(UWorld* World)
{
	auto* Actor=World->SpawnActor<AActor>();
	if (!Actor) return nullptr;
	auto* Root=NewObject<USceneComponent>(Actor);
	Actor->SetRootComponent(Root);
	Actor->AddInstanceComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);
	Root->RegisterComponent();
	return Actor;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationBodies,TEXT("UnrealExtendedSQLGameplay.Simulation.StreamedBodiesSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationBodies::RunTest(const FString&)
{
	using namespace ESG;
	auto* World=Simulation::Bodies::CreateWorld();
	if (!TestNotNull(TEXT("Presentation world"),World)) return false;
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	TArray<FString> Reference;
	for (int32 Rate : {15,30,60,120})
	{
		Tests::FSQLFixture T(*this);
		if (!T.Open()) return false;
		TArray<FString> Trace;
		auto Record=[&](const FESGResult& Result)
		{
			for (const auto& Entry : Result.Events) Trace.Add(Json(*Entry->AsObject()));
			return Result.bAccepted;
		};
		if (!Record(T.Send(TEXT("launch"),TEXT(R"({"do":[
			{"do":"simulation_register","agent":"train","generation":1,"role":"freight","seed":712},
			{"do":"simulation_publish","agent":"train","generation":1,"revision":0,"viewers":{"bob":"spectator"}},
			{"do":"simulation_resource","resource":"bay","generation":1,"capacity":1},
			{"do":"simulation_resource","resource":"lane","generation":1,"capacity":1},
			{"do":"simulation_ticket","ticket":"inbound","holder":"train","wait":50,"ttl":2000,
			 "costs":{"bay":1,"lane":1},"generations":{"bay":1,"lane":1},"route_revision":1},
			{"do":"simulation_advance"},
			{"do":"simulation_travel","agent":"train","generation":1,"token":1,"duration":1200,"ticket":"inbound","fence":1,
			 "route_revision":1,"origin":{"x":0,"y":0,"z":0},"goal":{"x":1200,"y":0,"z":0},"complete":true,"verified":true}
		]})")))) return false;
		FESGSimulationCursor Cursor;
		int64 Bytes=0, ReadSteps=0;
		auto Request=[&](const TCHAR* Key,int64 ViewerLife,int64 Revision,int64 Now)
		{
			FJsonObject Query;
			TestTrue(TEXT("Bind host view"),Cursor.Begin(TEXT("test_world"),TEXT("bob"),ViewerLife,TEXT("train"),1,Revision,Query));
			FESGRequest R;
			R.Scope=TEXT("test_world"); R.Issuer=TEXT("bob"); R.Now=Now; R.Request=Key;
			R.bPreview=true; R.bTrace=true;
			R.Input=Json(Query);
			const auto Answer=T.Run(R);
			TestTrue(TEXT("Filtered preview ")+Answer.Reason,Answer.bAccepted && !Answer.bTerminal &&
				!Answer.Output.Contains(TEXT("seed")) && !Answer.Output.Contains(TEXT("route_revision")) &&
				!Answer.Output.Contains(TEXT("inbound")));
			Bytes+=FTCHARToUTF8(*Answer.Output).Length();
			ReadSteps+=Answer.Cost.ReadSteps;
			return Parse(Answer.Output);
		};
		FVector Point;
		auto Observer=Request(TEXT("observe"),1,1,0);
		TestTrue(TEXT("Spectator cannot infer future positions"),!Observer->HasField(TEXT("goal")) && Cursor.Accept(*Observer) &&
			Cursor.Sample(100,Point) && Point.IsZero());
		const auto Old=Request(TEXT("pending"),1,1,20);
		T.Send(TEXT("promote"),TEXT(R"({"do":"simulation_publish","agent":"train","generation":1,"revision":1,"viewers":{"bob":"member"}})"),100);
		const auto Active=Request(TEXT("crew"),1,2,100);
		if (!TestTrue(TEXT("Promotion invalidates pending reply"),!Cursor.Accept(*Old) && Cursor.Accept(*Active) &&
			!Cursor.Accept(*Active) && Cursor.Activity()==TEXT("travelling"))) return false;
		auto* Body=Simulation::Bodies::Spawn(World);
		const uint64 First=Cursor.Attach(Body);
		if (!TestTrue(TEXT("Live body"),First!=0 && Cursor.Place(First,100))) return false;
		double Error=0., NearUs=0., FarUs=0.;
		int32 Near=0, Far=0;
		auto Move=[&](int64 From,int64 To,uint64 Binding)
		{
			for (int32 Frame=1;;++Frame)
			{
				const int64 At=From+Frame*1000/Rate;
				if (At>To) break;
				const double Start=FPlatformTime::Seconds();
				if (Binding)
				{
					if (!Cursor.Place(Binding,At)) return false;
					Point=Body->GetActorLocation();
					NearUs+=(FPlatformTime::Seconds()-Start)*1.e6;
					++Near;
				}
				else
				{
					if (!Cursor.Sample(At,Point)) return false;
					FarUs+=(FPlatformTime::Seconds()-Start)*1.e6;
					++Far;
				}
				const FVector Expected=At<=700 ? FVector(double(At),0.,0.) : FVector(700.,double(At-700),0.);
				Error=FMath::Max(Error,FVector::Dist(Expected,Point));
			}
			return true;
		};
		if (!TestTrue(TEXT("Approach"),Move(100,400,First))) return false;
		if (!TestTrue(TEXT("Unloaded body cannot receive updates"),World->DestroyActor(Body) &&
			!Cursor.Place(First,420) && Move(400,600,0))) return false;
		const auto Pending=Request(TEXT("old_session"),1,2,600);
		Cursor.Reset();
		if (!T.Reopen()) return false;
		T.Send(TEXT("retained"),TEXT(R"({"when":[{"ask":"simulation_capacity","resource":"bay","field":"reserved","is":1},
			{"ask":"simulation_capacity","resource":"lane","field":"reserved","is":1}],"do":"rule_count","event":"activity_changed"})"),600);
		const auto Rejoined=Request(TEXT("rejoined"),2,2,600);
		Body=Simulation::Bodies::Spawn(World);
		const auto New=Cursor.Attach(Body);
		if (!TestTrue(TEXT("Reconnection samples the active segment"),New && New!=First && !Cursor.Accept(*Pending) &&
			Cursor.Accept(*Rejoined) && Cursor.Place(New,600) && Body->GetActorLocation().X==600 &&
			!Cursor.Place(First,650) && !Cursor.Place(New,599))) return false;
		const auto Prior=Request(TEXT("prior_segment"),2,2,650);
		if (!Record(T.Send(TEXT("divert"),TEXT(R"({"do":"simulation_travel","agent":"train","generation":1,"token":2,
			"segment":1,"ticket":"inbound","fence":1,"duration":500,"goal":{"x":700,"y":500,"z":0},
			"route_revision":2,"verified":true,"complete":true})"),700))) return false;
		const auto Diverted=Request(TEXT("diverted"),2,2,700);
		if (!TestTrue(TEXT("Replan fences stale callback and binding"),Cursor.Accept(*Diverted) && !Cursor.Accept(*Prior) &&
			Cursor.Detach(New) && !Cursor.Place(New,710))) return false;
		const uint64 Reused=Cursor.Attach(Body);
		if (!TestTrue(TEXT("Pooled body runs the replacement route"),Reused && !Cursor.Detach(New) && Move(700,1200,Reused))) return false;
		const auto Late=Request(TEXT("late"),2,2,1190);
		T.Send(TEXT("leave"),TEXT(R"({"do":"simulation_publish","agent":"train","generation":1,"revision":2,"viewers":{}})"),1190);
		Cursor.Reset();
		TestTrue(TEXT("No delayed body update after revocation"),!Cursor.Accept(*Late) && !Cursor.Sample(1200,Point) &&
			Cursor.Activity().IsEmpty() && !Cursor.Place(Reused,1200));
		T.Send(TEXT("denied"),TEXT(R"({"do":"simulation_work_state","agent":"train"})"),1190,TEXT("not_visible"),TEXT("bob"));
		World->DestroyActor(Body);
		if (!Record(T.Send(TEXT("arrival"),TEXT(R"({"do":"simulation_arrive","agent":"train","generation":1,"token":3,
			"segment":2,"ticket":"inbound","fence":1,"route_revision":2,"complete":true,"verified":true,
			"generations":{"bay":1,"lane":1}})"),1200))) return false;
		T.Send(TEXT("release"),TEXT(R"({"when":[{"ask":"simulation_capacity","resource":"bay","field":"occupied","is":1},
			{"ask":"simulation_capacity","resource":"lane","field":"occupied","is":1}],
			"do":"simulation_lease","action":"release","holder":"train","ticket":"inbound","fence":1})"),1200);
		if (Reference.IsEmpty()) Reference=Trace;
		TestTrue(TEXT("Same decisions with no body, at a distance and nearby"),Trace==Reference && !Trace.IsEmpty() && Error<.001);
		AddInfo(FString::Printf(TEXT("StreamedBodies fps=%d local_actors=2 near=%d near_us=%.3f far=%d far_us=%.3f max_error=%.6f view_bytes=%lld read_steps=%lld"),
			Rate,Near,NearUs,Far,FarUs,Error,Bytes,ReadSteps));
	}
	return true;
}
#endif
