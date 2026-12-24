// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialProviders.h"
#include "EAnimPhysics.h"
#include "EAnimPlayback.h"
#include "EAnimProviders.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"

bool RunTrialProviders(UEAnimMotionProgram& Program, const FString& Folder)
{
	if (!Program.Bank || !Program.Bank->Rig || !Program.Roles.IsEmpty()) return false;
	const auto& Rig = *Program.Bank->Rig;
	auto* OuterActor = Program.GetTypedOuter<AActor>();
	if (!OuterActor || !OuterActor->GetWorld()) return false;
	auto* Actor = OuterActor->GetWorld()->SpawnActor<AActor>();
	if (!Actor) return false;
	ON_SCOPE_EXIT { Actor->Destroy(); };
	auto* Physics = NewObject<UEAnimPhysics>(Actor);
	Physics->RegisterComponent();
	const FName From(TEXT("giver")), To(TEXT("receiver"));
	TMap<FName,FGuid> Members;
	for (FName Key : {From,To})
	{
		auto& Role = Program.Roles.AddDefaulted_GetRef();
		Role.Id = Role.Claim = Key;
		Role.Marker = TEXT("contact");
		Role.State = TEXT("reach");
		Role.Socket = TEXT("tool");
		Members.Add(Key,FGuid::NewGuid());
	}
	for (const auto& Joint : Rig.Joints)
	{
		auto& Body = Program.Bodies.AddDefaulted_GetRef();
		Body.Id = Body.Joint = Joint.Id;
		Body.bRoot = Joint.Parent < 0;
		if (!Body.bRoot) Body.Parent = Rig.Joints[Joint.Parent].Id;
		Body.Extent = FVector(2);
	}
	auto& Face = Program.Channels.AddDefaulted_GetRef();
	Face.Id = TEXT("vowel");
	Face.Head = TEXT("head");
	Face.Joint = TEXT("jaw");
	Face.Degrees = 22;
	Face.Type = EEAnimFaceType::Speech;
	FString Network;
	if (!FEAnimNetworkTrial::Run(Program,From,To,Network)) return false;
	FEAnimScene Host;
	if (!Host.Begin(Program,Members,FGuid::NewGuid(),1,1,From,To,.45).bSuccess) return false;
	FEAnimGarment G;
	G.Id = TEXT("cape");
	G.Driver = TEXT("spine");
	G.Rest = {FVector(-8,-9,0),FVector(-8,9,0),FVector(-8,0,-16)};
	G.Seams = {FIntPoint(0,1),FIntPoint(1,2),FIntPoint(2,0)};
	G.Triangles = {FIntVector(0,1,2)};
	G.Colliders.Emplace(0,0,-9,6);
	for (int32 I : {0,1})
	{
		auto& Pin = G.Pins.AddDefaulted_GetRef();
		Pin.Driver = G.Driver;
		Pin.Vertex = I;
		Pin.Offset = G.Rest[I];
	}
	FEAnimFabric Fabric;
	FEAnimBodyHistory History;
	FEAnimPlants Plants;
	FEAnimConstraint Handle;
	Handle.Id = TEXT("hold");
	Handle.Joint = TEXT("hand_r");
	Handle.bPlant = true;
	FEAnimPlayback Player;
	if (!Player.Bind(&Program).bSuccess || !Player.Start(TEXT("reach"))) return false;
	TArray<FTransform> Local;
	for (const auto& J : Rig.Joints) Local.Add(J.Rest);
	FString Rows(TEXT("frame,seconds,owner,terminal,miss_cm,stretch_cm,penetration_cm,speed_cm_s,provider_bytes,elapsed_us\n"));
	int32 Transfers = 0;
	for (int32 I = 0; I < 120; ++I)
	{
		const double Start = FPlatformTime::Seconds();
		const double Time = I/60.;
		const FTransform Platform(FVector(Time*10,0,500));
		if (I) Player.Advance(1./60);
		if (I < 26 && !Player.SubmitFace(Face.Head,1,Time,{{Face.Id,float(.5+.5*FMath::Sin(Time*15))}})) return false;
		if (I <= 27 && Host.AdvanceTo(Time,I==27)) ++Transfers;
		TArray<FTransform> Pose;
		if (!Player.Evaluate(Pose)) return false;
		const int32 Hand = Rig.FindJoint(Handle.Joint);
		FEAnimConstraint Resolved;
		if (!Plants.Resolve(Handle,Time,Platform.TransformPosition(Pose[Hand].GetLocation()),Platform,
			I < 27 ? &Platform : nullptr,Resolved)) return false;
		TMap<FName,double> Errors;
		if (!FEAnimContacts::Solve(Rig,MakeArrayView(&Resolved,1),Pose,&Errors)) return false;
		if (!History.Record(Rig,Time,Platform,Pose)) return false;
		if (I == 27)
		{
			if (!Physics->StartFromHistory(&Program,History,true).bSuccess ||
				!Physics->Impact(1,TEXT("root"),FVector(0,50,0),Platform.GetLocation())) return false;
			FEAnimFallState State;
			if (!Physics->Capture(State)) return false;
			Physics->Recycle();
			if (!Physics->Join(&Program,State)) return false;
		}
		if (I >= 27 && I < 40)
		{
			auto Sim = Local;
			if (!Physics->ReadPose(Platform,Sim) || !FEAnimMotion::BuildComponentPose(Rig,Sim,Pose)) return false;
		}
		if (I == 40)
		{
			auto Sim = Local;
			if (!Physics->TryRecover(Platform,Platform.GetLocation()+FVector(0,0,90),30,85,Sim)) return false;
		}
		if (I >= 40 && I <= 60)
		{
			auto Target = Local;
			if (!Physics->BlendRecovery(Rig,(I-40)/20.,Target) || !FEAnimMotion::BuildComponentPose(Rig,Target,Pose)) return false;
		}
		if (!Fabric.Simulate(G,Rig,Pose,1./60,{})) return false;
		const uint64 Bytes = Fabric.StateBytes() + (Player.GetFace() ? Player.GetFace()->HistoryBytes() : 0);
		Rows += FString::Printf(TEXT("%d,%.6f,%s,%d,%.5f,%.5f,%.5f,%.5f,%llu,%.3f\n"),I,Time,
			*Host.Snapshot.Owner.ToString(),int32(Host.Snapshot.bTerminal),Errors.FindRef(Handle.Id),Fabric.StretchCm,
			Fabric.PenetrationCm,Fabric.PeakSpeed,Bytes,(FPlatformTime::Seconds()-Start)*1.e6);
	}
	Physics->Recycle();
	IFileManager::Get().MakeDirectory(*Folder,true);
	return Transfers == 0 && Host.Snapshot.bTerminal && Host.Snapshot.Owner == From &&
		FFileHelper::SaveStringToFile(Network,*(Folder/TEXT("Network.txt"))) &&
		FFileHelper::SaveStringToFile(Rows,*(Folder/TEXT("Providers.csv")));
}
