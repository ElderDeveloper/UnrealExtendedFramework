// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationCursor.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGSimulationProjectTown,TEXT("UnrealExtendedSQLGameplay.Simulation.ProjectTown"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)
bool FESGSimulationProjectTown::RunTest(const FString&)
{
	using namespace ESG;
	FString File, Text;
	if (!FParse::Value(FCommandLine::Get(),TEXT("ESGWorldFixture="),File))
	{
		AddInfo(TEXT("Skipped private town. Supply -ESGWorldFixture=<file>."));
		return true;
	}
	TSharedPtr<FJsonObject> Root;
	if (!TestTrue(TEXT("Private town fixture"),FFileHelper::LoadFileToString(Text,*File) && Decode(Text,Root) &&
		Int(*Root,TEXT("version"))==1 && Obj(*Root,TEXT("town")))) return false;
	const auto& Town=*Obj(*Root,TEXT("town"));
	const auto& Pair=Arr(Town,TEXT("seats"));
	const auto* Rename=Obj(Town,TEXT("rename"));
	const auto Role=Str(Town,TEXT("role"));
	const auto Cut=Int(Town,TEXT("commission"));
	if (!TestTrue(TEXT("Hire, reciprocal seats and duties"),Id(Role) && Pair.Num()==2 && Id(Pair[0]->AsString()) &&
		Id(Pair[1]->AsString()) && Pair[0]->AsString()!=Pair[1]->AsString() && Cut>0 && Cut<=100 &&
		Rename && Rename->Values.Num()==Int(Town,TEXT("rows")) && Arr(Town,TEXT("routine")).Num()==4)) return false;
	auto* World=ESG::Simulation::Bodies::CreateWorld();
	if (!TestNotNull(TEXT("Private presentation world"),World)) return false;
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	const auto Seat=Pair[0]->AsString(), Partner=Pair[1]->AsString();
	const auto Setup=FString::Printf(TEXT(R"({"do":[
		{"do":"rule_fact","key":"stock","value":1},
		{"do":"simulation_register","agent":"hire","generation":1,"role":"%s","hired":true,"seed":812},
		{"do":"simulation_assign_duty","agent":"hire","generation":1,"token":1,"duration":1,
		 "routine":[{"closed":{"eligible":false}}]},
		{"do":"simulation_census","role":"%s","target":0}
	]})"),*Role,*Role);
	auto Shift=Parse(TEXT(R"({"do":"simulation_schedule","agent":"hire","generation":1,"token":2,
		"line":"private_shift","duration":100,"due":0,"until":300,"step_ids":["a","b","c","d"]})"));
	Shift->SetArrayField(TEXT("routine"),Arr(Town,TEXT("routine")));
	Shift->SetStringField(TEXT("post"),Str(Town,TEXT("post")));
	const auto Costs=FString::Printf(TEXT(R"({"%s":1,"%s":1})"),*Seat,*Partner);
	const auto Place=FString::Printf(TEXT(R"({"do":[
		{"do":"simulation_register","agent":"visitor","role":"patron","generation":1},
		{"do":"simulation_publish","agent":"visitor","generation":1,"revision":0,"viewers":{"bob":"member"}},
		{"do":"simulation_resource","resource":"%s","generation":1,"capacity":1},
		{"do":"simulation_resource","resource":"%s","generation":1,"capacity":1},
		{"do":"simulation_ticket","ticket":"visit","holder":"visitor","wait":100,"ttl":2000,
		 "costs":%s,"generations":%s,"route_revision":1},
		{"do":"simulation_advance"},
		{"do":"simulation_travel","agent":"visitor","generation":1,"token":1,"duration":100,"ticket":"visit","fence":1,
		 "route_revision":1,"origin":{"x":0,"y":0,"z":0},"goal":{"x":100,"y":0,"z":0},"complete":true,"verified":true}
	]})"),*Seat,*Partner,*Costs,*Costs);
	const auto Arrive=FString::Printf(TEXT(R"({"do":"simulation_arrive","agent":"visitor","generation":1,"token":2,
		"segment":1,"ticket":"visit","fence":1,"route_revision":1,"complete":true,"verified":true,"generations":%s})"),*Costs);
	auto Upgrade=Parse(TEXT(R"({"do":"simulation_upgrade","agent":"hire","generation":1,"token":5,"version":1,"to_version":2})"));
	TArray<TSharedPtr<FJsonValue>> Available;
	for (const auto& P : Rename->Values) Available.Add(P.Value);
	Upgrade->SetObjectField(TEXT("rename"),Clone(*Rename));
	Upgrade->SetArrayField(TEXT("available"),Available);
	const auto Timeline=FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"work","from":0,"to":100,"limit":1,"version":2,
		"timeline":[
		 {"to":100,"day":1,"due":%lld,"sale":{"when":{"ask":"rule_read","key":"stock","at_least":1},
		  "gross":100,"actions":[{"do":"rule_change","key":"stock","amount":-1}]}},
		 {"to":200,"day":2,"gross":5,"due":12},
		 {"to":300,"day":2,"actions":[{"do":"simulation_lease","ticket":"visit","holder":"visitor","fence":1,"action":"release"}],
		  "sale":{"when":{"ask":"rule_read","key":"stock","at_least":1},"gross":100,"actions":[{"do":"rule_change","key":"stock","amount":-1}]}}
		]})"),Cut);

	TArray<FString> Reference;
	for (int32 Rate : {0,15,30,60,120})
	{
		ESG::Tests::FSQLFixture T(*this);
		if (!T.Open()) return false;
		TArray<FString> Trace;
		int64 Steps=0, Bytes=0, Late=0, Views=0;
		double Elapsed=0.;
		auto Send=[&](const FString& Key,const FString& Plan,int64 At=0)
		{
			FESGRequest R;
			R.Scope=TEXT("market"); R.Issuer=TEXT("alice"); R.Input=Plan; R.Request=Key; R.Now=At; R.bTrace=true;
			const auto Answer=T.Run(R);
			TestTrue(Key+TEXT(" ")+Answer.Reason,Answer.bAccepted && Answer.bTerminal);
			Steps+=Answer.Cost.ReadSteps+Answer.Cost.WriteSteps;
			Bytes+=Answer.Cost.BoundBytes;
			Elapsed+=Answer.Cost.ElapsedMs;
			for (const auto& Value : Answer.Events)
			{
				auto Event=Clone(*Value->AsObject());
				Event->RemoveField(TEXT("at"));
				Trace.Add(Json(*Event));
			}
			return Parse(Answer.Output);
		};
		const auto Pinned=Send(TEXT("hire"),Setup);
		if (!TestTrue(TEXT("One hire retained at zero target"),Int(*Pinned,TEXT("pinned"))==1 && Int(*Pinned,TEXT("count"))==1)) return false;
		Send(TEXT("shift"),Json(*Shift));
		Send(TEXT("walk"),Place);
		FESGSimulationCursor Cursor;
		auto Show=[&](int64 Now,int64 Life)
		{
			FJsonObject Query;
			if (!Cursor.Begin(TEXT("market"),TEXT("bob"),Life,TEXT("visitor"),1,1,Query)) return false;
			FESGRequest R;
			R.Scope=TEXT("market"); R.Issuer=TEXT("bob"); R.Input=Json(Query); R.Request=TEXT("visitor_")+LexToString(Life);
			R.Now=Now; R.bPreview=true;
			const auto View=T.Run(R);
			Views+=FTCHARToUTF8(*View.Output).Length();
			if (!View.bAccepted || !Cursor.Accept(*Parse(View.Output))) return false;
			auto* Actor=ESG::Simulation::Bodies::Spawn(World);
			const auto Handle=Cursor.Attach(Actor);
			if (!Handle || !Cursor.Place(Handle,Now) || Actor->GetActorLocation().X!=Now) return false;
			World->DestroyActor(Actor);
			if (Cursor.Place(Handle,Now+1)) return false;
			Cursor.Reset();
			return true;
		};
		int32 Stage=0;
		int64 Now=0;
		for (int32 Frame=0;Frame<100 && Stage<4;++Frame)
		{
			Now=Rate ? Frame*1000/Rate : Frame*100;
			if ((Rate && Now>=70 && Now<185) || Now<Stage*100) continue;
			Late=FMath::Max(Late,Now-Stage*100);
			if (Stage==1) Send(TEXT("arrival"),Arrive,100);
			FESGRequest R;
			R.Scope=TEXT("market"); R.Issuer=TEXT("alice"); R.Request=TEXT("step_")+LexToString(Stage);
			R.Input=TEXT(R"({"do":"simulation_dispatch","limit":1})");
			R.Now=Now; R.bTrace=true;
			if (Stage)
			{
				const auto Span=Stage==1 ? Timeline : FString::Printf(TEXT(R"({"do":"simulation_interval","interval":"work",
					"from":%d,"to":%d,"limit":1,"version":2})"),(Stage-1)*100,Stage*100);
				R.Input=FString::Printf(TEXT(R"({"do":[%s,%s]})"),*R.Input,*Span);
			}
			const auto Reply=T.Run(R);
			if (!TestTrue(R.Request+TEXT(" ")+Reply.Reason,Reply.bAccepted && Reply.bTerminal)) return false;
			Steps+=Reply.Cost.ReadSteps+Reply.Cost.WriteSteps;
			Bytes+=Reply.Cost.BoundBytes;
			Elapsed+=Reply.Cost.ElapsedMs;
			int32 Count=0;
			for (const auto& V : Reply.Events)
			{
				auto Event=Clone(*V->AsObject());
				if (Str(*Event,TEXT("event"))==TEXT("activity_changed"))
				{
					++Count;
					const auto Duty=Str(*Event,TEXT("duty"));
					TestTrue(TEXT("Current duty from active catalog"),Stage==3 ? Duty==TEXT("idle") : Stage<2 ? Rename->HasField(Duty) :
						Available.ContainsByPredicate([&](const auto& Item){return Item->AsString()==Duty;}));
				}
				Event->RemoveField(TEXT("at"));
				Trace.Add(Json(*Event));
			}
			if (!TestEqual(TEXT("One hire decision per update"),Count,1)) return false;
			if (!Stage && !Show(0,1)) return false;
			if (Rate && Stage<3)
			{
				if (!T.Reopen()) return false;
				const auto Saved=T.Run(R);
				if (!TestTrue(TEXT("Exact commit replay after a lost reply"),Saved.bReplay && Saved.Output==Reply.Output && Saved.Events.IsEmpty())) return false;
			}
			if (Stage==1) Send(TEXT("upgrade"),Json(*Upgrade),Now);
			for (const auto& Slot : Pair)
			{
				const auto Key=Slot->AsString();
				const auto Check=Send(Key+TEXT("_")+LexToString(Stage),
					FString::Printf(TEXT(R"({"do":"simulation_capacity","resource":"%s"})"),*Key),Now);
				TestTrue(TEXT("Paired seat occupancy"),Int(*Check,TEXT("reserved"))==int64(Stage==0) &&
					Int(*Check,TEXT("occupied"))==int64(Stage==1 || Stage==2) && Int(*Check,TEXT("value"))==int64(Stage==3));
				Trace.Add(Json(*Check));
			}
			if (!Stage && !TestTrue(TEXT("Reconnect to unloaded approach"),Show(50,2))) return false;
			++Stage;
		}
		if (!TestTrue(TEXT("Bounded work and lateness"),Stage==4 && Late<170)) return false;
		auto Summary=Send(TEXT("summary"),TEXT(R"({"do":"simulation_read","interval":"work"})"),Now);
		auto Stock=Send(TEXT("stock"),TEXT(R"({"do":"rule_read","key":"stock"})"),Now);
		if (!TestTrue(TEXT("Single sale, commission and outstanding debt"),Int(*Summary,TEXT("paid"))==Cut+5 &&
			Int(*Summary,TEXT("sales"))==1 && Int(*Summary,TEXT("debt"))==7 && Int(*Summary,TEXT("income"))==100-Cut &&
			Int(*Stock,TEXT("value"),-1)==0)) return false;
		Trace.Add(Json(*Summary));
		Trace.Add(Json(*Stock));
		if (!Rate) Reference=Trace;
		else if (!TestTrue(TEXT("Equal duty order, event IDs, seats and totals"),Trace==Reference)) return false;
		AddInfo(FString::Printf(TEXT("ProjectTown fps=%d alternatives=%d decisions=%d paid=%lld debt=7 stock=0 late_ms=%lld steps=%lld bound_bytes=%lld view_bytes=%lld elapsed_ms=%.3f"),
			Rate,Rename->Values.Num(),Stage,Cut+5,Late,Steps,Bytes,Views,Elapsed));
	}
	FString TracePath;
	if (FParse::Value(FCommandLine::Get(),TEXT("ESGWorldTrace="),TracePath))
	{
		const auto Data=TEXT("[")+FString::Join(Reference,TEXT(","))+TEXT("]");
		return TestTrue(TEXT("Private shift trace"),FFileHelper::SaveStringToFile(Data,*(TracePath+TEXT(".town.json")),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	}
	return true;
}
#endif
