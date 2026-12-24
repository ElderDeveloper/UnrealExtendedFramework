// Copyright Moon Punch Games. All Rights Reserved.

#include "AnimationTrialMode.h"
#include "EAnimPhysics.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "Rendering/EAnimSurfaceComponent.h"

bool AAnimationTrialMode::StartElbow(UEAnimMotionBank* Bank)
{
	PhysicsProgram = NewObject<UEAnimMotionProgram>(this);
	PhysicsProgram->Bank = Bank;
	if (!PhysicsProgram->PopulateFromBank()) return false;
	if (FParse::Param(FCommandLine::Get(),TEXT("Stairs"))) return StartStairs();
	auto& Upper = PhysicsProgram->Bodies.AddDefaulted_GetRef();
	Upper.Id = Upper.Joint = TEXT("upper_arm_l");
	Upper.bRoot = true;
	Upper.Extent = FVector(5,12,5);
	Upper.Offset.SetTranslation(FVector(0,-12,0));
	auto& Lower = PhysicsProgram->Bodies.AddDefaulted_GetRef();
	Lower.Id = Lower.Joint = TEXT("hand_l");
	Lower.Parent = TEXT("upper_arm_l");
	Lower.Extent = FVector(5,12,5);
	Lower.Offset.SetTranslation(FVector(0,11,0));
	Lower.Pivot = FVector(0,12,0);
	Physics = NewObject<UEAnimPhysics>(Surface->GetOwner());
	Physics->RegisterComponent();
	TArray<FTransform> Locals, Pose;
	for (const auto& Joint : Bank->Rig->Joints) Locals.Add(Joint.Rest);
	if (!FEAnimMotion::BuildComponentPose(*Bank->Rig,Locals,Pose)) return false;
	const FTransform World = Surface->GetComponentTransform();
	if (!Physics->TakeOver(PhysicsProgram,Pose,Pose,World,World,1./60,true).bSuccess) return false;
	const FVector Hit = Pose[3].GetLocation();
	const FVector Impulse(30,0,-5);
	CollisionTrace = TEXT("time,upperZ,handZ,bodyCount,blocked,recovered\n");
	return Physics->Impact(1,Lower.Id,Impulse,Hit) && !Physics->Impact(1,Lower.Id,Impulse,Hit);
}

void AAnimationTrialMode::StepElbow(double Delta)
{
	if (StairTrial) { StepStairs(Delta); return; }
	Elapsed += Delta;
	const FTransform World = Surface->GetComponentTransform();
	TArray<FTransform> Local;
	for (const auto& Joint : PhysicsProgram->Bank->Rig->Joints) Local.Add(Joint.Rest);
	FEAnimSurfaceFrame FrameData;
	FrameData.Base = TEXT("move");
	FString Error;
	bool bValid = Physics->ReadPose(World, Local) &&
		FEAnimMotion::BuildComponentPose(*PhysicsProgram->Bank->Rig, Local, FrameData.ComponentPose) &&
		Surface->SubmitFrame(FrameData, Error);
	const double Upper = bValid ? FrameData.ComponentPose[2].GetTranslation().Z : -1000.;
	const double Hand = bValid ? FrameData.ComponentPose[3].GetTranslation().Z : -1000.;
	const bool bDone = Elapsed > 1.5 || !bValid;
	bool bBlocked = false, bRecovered = false;
	if (bDone)
	{
		const FTransform Start(FVector(0,0,90));
		bBlocked = !Physics->TryRecover(Start,FVector(0,0,-40),20,40,Local);
		bRecovered = Physics->TryRecover(Start,FVector(0,0,100),20,40,Local);
		bValid &= Upper >= -10 && Hand >= -10 && Upper < 35 && Hand < 35 &&
			bBlocked && bRecovered && !Physics->ReadPose(World,Local);
	}
	TInlineComponentArray<UBoxComponent*> Bodies(Surface->GetOwner());
	CollisionTrace += FString::Printf(TEXT("%.6f,%.5f,%.5f,%d,%d,%d\n"),Elapsed,Upper,Hand,Bodies.Num(),int32(bBlocked),int32(bRecovered));
	if (bDone)
	{
		bValid &= Bodies.IsEmpty();
		FFileHelper::SaveStringToFile(CollisionTrace, *(FPaths::ProjectSavedDir() / TEXT("Elbow.csv")));
		UE_LOG(LogTemp, Display, TEXT("AnimationTrial elbow %s (%.3f, %.3f) %s"), bValid ? TEXT("PASS") : TEXT("FAIL"), Upper, Hand, *Error);
		FPlatformMisc::RequestExit(false);
	}
}

struct FTrialStairs
{
	enum class EStage { Cull, Drop, Blocked, Rise, Interrupted, Stand, Reused, Done };
	EStage Stage = EStage::Cull;
	double StartTime = FPlatformTime::Seconds();
	double PhaseTime = 0;
	double LowestHead = DBL_MAX, PeakSpeed = 0, PeakRadians = 0, PeakImpulse = 0;
	double SeedSpeed = 0, SeedRadians = 0, JoinError = 0;
	int32 Culled = 0, Steps = 0, Hits = 0, DuplicateRejections = 0, Impacts = 0;
	int32 PeakSkeletal = 0;
	bool bJoined = false, bBlocked = false, bInterrupted = false, bStood = false, bReused = false;
	FEAnimBodyHistory History;
	FVector LastContact = FVector::ZeroVector;
	FTransform From, Target = FTransform(FVector(-24,0,131));
	TWeakObjectPtr<AStaticMeshActor> Blocker;

	void Enter(EStage Next)
	{
		Stage = Next;
		PhaseTime = 0;
	}

	static AStaticMeshActor* Box(UWorld* World,UStaticMesh* Mesh,FVector Center,FVector Size)
	{
		auto* Prop = World->SpawnActor<AStaticMeshActor>(Center,FRotator::ZeroRotator);
		if (!Prop) return nullptr;
		auto* Cube = Prop->GetStaticMeshComponent();
		Cube->SetMobility(EComponentMobility::Movable);
		Cube->SetStaticMesh(Mesh);
		Cube->SetCollisionProfileName(TEXT("BlockAll"));
		Prop->SetActorScale3D(Size / 100.);
		return Prop;
	}
};

bool AAnimationTrialMode::StartStairs()
{
	if (!FloorMesh || !PhysicsProgram->Bank->Rig || PhysicsProgram->Bank->Rig->Joints.Num() != 7) return false;
	StairTrial = MakeShared<FTrialStairs>();
	for (int32 i=0; i<3; ++i)
	{
		const double Height = 54 - i*18;
		auto* Step = FTrialStairs::Box(GetWorld(),FloorMesh,FVector(-22+96*i,0,Height*.5),FVector(96,320,Height));
		if (!Step) return false;
		Step->Tags.Add(TEXT("RecoveryStep"));
	}
	// Rigid boxes are in joint space. The parent hinge lies at each child's joint.
	auto Body = [&](FName Joint,FName Parent,FVector Offset,FVector Extent,float Mass,float Limit)
	{
		auto& B = PhysicsProgram->Bodies.AddDefaulted_GetRef();
		B.Id = B.Joint = Joint;
		B.Parent = Parent;
		B.bRoot = Parent.IsNone();
		B.Offset.SetTranslation(Offset);
		B.Pivot = -Offset;
		B.Extent = Extent;
		B.Mass = Mass;
		B.LimitDegrees = Limit;
	};
	Body("root",NAME_None,{0,0,36},{8,18,35},5,0);
	Body("spine","root",{0,0,18},{11,17,23},4,42);
	Body("upper_arm_l","spine",{0,-20,0},{5,20,5},1,70);
	Body("hand_l","upper_arm_l",{0,0,0},{6,6,6},.5f,65);
	Body("upper_arm_r","spine",{0,20,0},{5,20,5},1,70);
	Body("hand_r","upper_arm_r",{0,0,0},{6,6,6},.5f,65);
	Body("jaw","spine",{0,0,9},{10,11,12},1,25);
	if (!PhysicsProgram->Validate().bSuccess) return false;
	Physics = NewObject<UEAnimPhysics>(Surface->GetOwner());
	Physics->RegisterComponent();
	Surface->SetCullDistance(1);
	Surface->SetCastShadow(false);
	CollisionTrace = TEXT("time,phase,body,x,y,z,vx,vy,vz,radX,radY,radZ,stepContacts,contactX,contactY,contactZ,peakImpulse,rootOwner,impactSerial,recoveryAlpha,blocked,joined,interrupted,reused,skeletal\n");
	return true;
}

void AAnimationTrialMode::StairContact(UPrimitiveComponent* Body,AActor* Other,UPrimitiveComponent* OtherBody,
	FVector NormalImpulse,const FHitResult& Hit)
{
	if (!StairTrial || !Other || !Other->ActorHasTag(TEXT("RecoveryStep"))) return;
	auto& S = *StairTrial;
	++S.Hits;
	S.LastContact = Hit.ImpactPoint;
	S.PeakImpulse = FMath::Max(S.PeakImpulse,NormalImpulse.Size());
}

void AAnimationTrialMode::StepStairs(double Delta)
{
	using EStage = FTrialStairs::EStage;
	auto& S = *StairTrial;
	if (S.Stage == EStage::Done) return;
	auto* Actor = Surface->GetOwner();
	const auto& Rig = *PhysicsProgram->Bank->Rig;
	Elapsed += Delta;
	S.PhaseTime += Delta;
	auto Finish = [&](const FString& Problem)
	{
		Physics->Recycle();
		if (S.Blocker.IsValid()) S.Blocker->Destroy();
		S.Enter(EStage::Done);
		TInlineComponentArray<UBoxComponent*> Boxes(Actor);
		TInlineComponentArray<UPhysicsConstraintComponent*> Links(Actor);
		const bool bClean = Boxes.IsEmpty() && Links.IsEmpty() && !Physics->IsRecovering() && !Physics->OwnsRoot();
		bool bPass = Problem.IsEmpty() && S.Culled >= 2 && S.SeedSpeed > 0 && S.SeedRadians > 0 &&
			S.Hits > 0 && S.LowestHead < 165 && S.bJoined && S.bBlocked && S.bInterrupted && S.bStood &&
			S.bReused && S.Impacts == 3 && S.DuplicateRejections == 3 && !S.PeakSkeletal && bClean;
		bPass &= FFileHelper::SaveStringToFile(CollisionTrace,*(FPaths::ProjectSavedDir() / TEXT("Stairs.csv")));
		const FString Summary = FString::Printf(TEXT("pass,steps,seconds,culled,seedCmSec,seedRadSec,peakCmSec,peakRadSec,contacts,peakImpulse,minHeadZ,joined,joinCm,blocked,interrupted,stood,reused,impacts,duplicatesRejected,skeletal,remainingBodies,remainingLinks\n")
			TEXT("%d,%d,%.6f,%d,%.5f,%.5f,%.5f,%.5f,%d,%.5f,%.5f,%d,%.6f,%d,%d,%d,%d,%d,%d,%d,%d,%d\n"),
			int32(bPass),S.Steps,Elapsed,S.Culled,S.SeedSpeed,S.SeedRadians,S.PeakSpeed,S.PeakRadians,S.Hits,S.PeakImpulse,
			S.LowestHead,int32(S.bJoined),S.JoinError,int32(S.bBlocked),int32(S.bInterrupted),int32(S.bStood),
			int32(S.bReused),S.Impacts,S.DuplicateRejections,S.PeakSkeletal,Boxes.Num(),Links.Num());
		bPass &= FFileHelper::SaveStringToFile(Summary,*(FPaths::ProjectSavedDir() / TEXT("StairsSummary.csv")));
		UE_LOG(LogTemp,Display,TEXT("AnimationTrial stairs %s  contacts=%d  head=%.2f  %s"),
			bPass ? TEXT("PASS") : TEXT("FAIL"),S.Hits,S.LowestHead,*Problem);
		FPlatformMisc::RequestExit(false);
	};
	if (++S.Steps > 4096 || Elapsed > 10 || FPlatformTime::Seconds()-S.StartTime > 45)
		return Finish(TEXT("Timed out"));
	TInlineComponentArray<USkeletalMeshComponent*> Skeletons(Actor);
	S.PeakSkeletal = FMath::Max(S.PeakSkeletal,Skeletons.Num());
	auto Listen = [&]()
	{
		TInlineComponentArray<UBoxComponent*> Bodies(Actor);
		for (auto* Box : Bodies)
		{
			Box->SetNotifyRigidBodyCollision(true);
			Box->OnComponentHit.AddUniqueDynamic(this,&AAnimationTrialMode::StairContact);
		}
		return Bodies.Num() == PhysicsProgram->Bodies.Num();
	};
	auto Impulse = [&](int64 Serial,FName Id,const FVector& Kick)
	{
		FEAnimFallState Current;
		if (!Physics->Capture(Current) || !Current.Bodies.Contains(Id)) return false;
		const FVector At = Current.Bodies.FindChecked(Id).World.GetLocation();
		if (!Physics->Impact(Serial,Id,Kick,At)) return false;
		++S.Impacts;
		if (Physics->Impact(Serial,Id,Kick,At)) return false;
		++S.DuplicateRejections;
		return true;
	};
	FTransform World = Surface->GetComponentTransform();
	TArray<FTransform> Locals;
	for (const auto& Joint : Rig.Joints) Locals.Add(Joint.Rest);
	// The visual origin is 76 cm below the capsule centre, including during recovery.
	Locals[0].SetTranslation(FVector(0,0,-76));
	const TArray<FTransform> GetUp = Locals;
	double Alpha = 0;
	const TCHAR* Phase = TEXT("cull");
	const auto Stage = S.Stage;
	FEAnimFallState Current;
	if (Stage == EStage::Cull)
	{
		World = FTransform(FQuat(FVector::UpVector,Elapsed*.2),FVector(-14+40*Elapsed,0,138));
		if (!Surface->WasRecentlyRendered(.05f)) ++S.Culled;
	}
	else if (Stage == EStage::Rise || Stage == EStage::Stand)
	{
		Phase = Stage == EStage::Rise ? TEXT("blend") : TEXT("stand");
		Alpha = FMath::Min(S.PhaseTime/.8,Stage == EStage::Rise ? .4 : 1.);
		World.Blend(S.From,S.Target,Alpha);
		if (!Physics->BlendRecovery(Rig,Alpha,Locals)) return Finish(TEXT("Invalid recovery"));
	}
	else
	{
		Phase = Stage == EStage::Drop ? TEXT("drop") : Stage == EStage::Blocked ? TEXT("blocked") :
			Stage == EStage::Interrupted ? TEXT("secondHit") : TEXT("reused");
		if (!Physics->Capture(Current) || !Physics->ReadPose(World,Locals) ||
			Physics->OwnsRoot() != (Stage != EStage::Reused)) return Finish(TEXT("Body owner or pose"));
		if (Stage == EStage::Drop)
			S.LowestHead = FMath::Min(S.LowestHead,Current.Bodies.FindChecked(TEXT("jaw")).World.GetLocation().Z);
	}
	FEAnimSurfaceFrame Packet;
	Packet.Base = TEXT("move");
	Packet.bResetHistory = Stage == EStage::Cull || Stage == EStage::Reused;
	if (!FEAnimMotion::BuildComponentPose(Rig,Locals,Packet.ComponentPose)) return Finish(TEXT("Invalid hierarchy"));
	Surface->SetWorldTransform(World);
	FString Error;
	if (Stage != EStage::Cull && !Surface->SubmitFrame(Packet,Error)) return Finish(Error);
	auto Trace = [&](FName Id,const FEAnimFallState::FBody& State)
	{
		const auto P = State.World.GetTranslation(), V = State.Linear, W = State.AngularRadians;
		S.PeakSpeed = FMath::Max(S.PeakSpeed,V.Size());
		S.PeakRadians = FMath::Max(S.PeakRadians,W.Size());
		CollisionTrace += FString::Printf(TEXT("%.6f,%s,%s,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%d,%.4f,%.4f,%.4f,%.5f,%d,%lld,%.5f,%d,%d,%d,%d,%d\n"),
			Elapsed,Phase,*Id.ToString(),P.X,P.Y,P.Z,V.X,V.Y,V.Z,W.X,W.Y,W.Z,S.Hits,
			S.LastContact.X,S.LastContact.Y,S.LastContact.Z,S.PeakImpulse,int32(Physics->OwnsRoot()),Current.LastImpact,Alpha,
			int32(S.bBlocked),int32(S.bJoined),int32(S.bInterrupted),int32(S.bReused),Skeletons.Num());
	};
	if (Current.Bodies.IsEmpty()) Trace(TEXT("animatedRoot"),{Packet.ComponentPose[0]*World,FVector::ZeroVector,FVector::ZeroVector});
	for (const auto& B : PhysicsProgram->Bodies)
	{
		const auto* Sample = Current.Bodies.Find(B.Id);
		if (!Sample) continue;
		const auto Built = B.Offset * Packet.ComponentPose[Rig.FindJoint(B.Joint)] * World;
		if (!Built.Equals(Sample->World,.001)) return Finish(TEXT("Body publication mismatch"));
		Trace(B.Id,*Sample);
	}
	if (Stage == EStage::Cull || Stage == EStage::Rise)
	{
		if (!S.History.Record(Rig,Elapsed,World,Packet.ComponentPose)) return Finish(TEXT("Pose history"));
		if (Stage == EStage::Cull && (Elapsed < .25 || S.Culled < 2 || !S.History.Delta)) return;
		if (Stage == EStage::Rise && Alpha < .4) return;
		if (!Physics->StartFromHistory(PhysicsProgram,S.History,true).bSuccess || !Listen() ||
			!Physics->OwnsRoot() || Physics->IsRecovering()) return Finish(TEXT("Full takeover"));
		if (Stage == EStage::Cull)
		{
			if (!Physics->Capture(Current)) return Finish(TEXT("Seed sample"));
			S.SeedSpeed = Current.Bodies.FindChecked(TEXT("root")).Linear.Size();
			S.SeedRadians = Current.Bodies.FindChecked(TEXT("root")).AngularRadians.Size();
			if (!Impulse(1,"spine",{740,0,-220})) return Finish(TEXT("First impact"));
			Surface->SetCullDistance(0);
			Surface->SetCastShadow(true);
			S.Enter(EStage::Drop);
		}
		else
		{
			if (!Impulse(2,"spine",{-250,0,20}) || Physics->BlendRecovery(Rig,.5,Locals))
				return Finish(TEXT("Stale recovery after interrupt"));
			S.bInterrupted = true;
			S.Enter(EStage::Interrupted);
		}
		return;
	}
	if (Stage == EStage::Drop && !S.bJoined && S.PhaseTime >= .085)
	{
		// Simulate an observer loading the stream mid-fall. Retire the sender before creating a new body set.
		Physics->DestroyComponent();
		Physics = NewObject<UEAnimPhysics>(Actor);
		Physics->RegisterComponent();
		FEAnimFallState Restored;
		if (!Physics->Join(PhysicsProgram,Current) || !Listen() || !Physics->Capture(Restored) ||
			Physics->Impact(1,"spine",FVector::ZeroVector,FVector::ZeroVector)) return Finish(TEXT("Join failed"));
		for (const auto& Item : Current.Bodies)
		{
			const auto& Copy = Restored.Bodies.FindChecked(Item.Key);
			S.JoinError = FMath::Max(S.JoinError,FVector::Distance(Copy.World.GetLocation(),Item.Value.World.GetLocation()));
			if (!Copy.World.Equals(Item.Value.World,.001) || !Copy.Linear.Equals(Item.Value.Linear,.01) ||
				!Copy.AngularRadians.Equals(Item.Value.AngularRadians,.01)) return Finish(TEXT("Observer state mismatch"));
		}
		S.bJoined = true;
	}
	if (Stage == EStage::Drop && S.PhaseTime >= 1.6)
	{
		S.Blocker = FTrialStairs::Box(GetWorld(),FloorMesh,{0,0,205},{50,80,22});
		if (!S.Blocker.IsValid() || Physics->TryRecover(World,S.Target.GetLocation(),16,76,Locals) ||
			!Physics->OwnsRoot()) return Finish(TEXT("Blocked capsule did not retain physics"));
		S.bBlocked = true;
		S.Blocker->Destroy();
		S.Enter(EStage::Blocked);
	}
	if ((Stage == EStage::Blocked && S.PhaseTime >= .15) || (Stage == EStage::Interrupted && S.PhaseTime >= 1.5))
	{
		if (!Physics->TryRecover(World,S.Target.GetLocation(),16,76,Locals) || !Physics->IsRecovering() ||
			Physics->OwnsRoot()) return Finish(TEXT("Unblocked recovery failed"));
		S.From = World;
		if (!S.History.Record(Rig,Elapsed,World,Packet.ComponentPose,true)) return Finish(TEXT("Recovery history"));
		S.Enter(Stage == EStage::Blocked ? EStage::Rise : EStage::Stand);
	}
	if (Stage == EStage::Stand && Alpha >= 1.)
	{
		for (int32 i = 0; i < GetUp.Num(); ++i)
			if (!Locals[i].Equals(GetUp[i],.0001)) return Finish(TEXT("Incomplete get-up"));
		if (Physics->IsRecovering()) return Finish(TEXT("Stale recovery"));
		S.bStood = true;
		Physics->Recycle();
		if (!S.History.Record(Rig,Elapsed,World,Packet.ComponentPose,true) || S.History.Delta != 0 ||
			!Physics->StartFromHistory(PhysicsProgram,S.History,false).bSuccess || Physics->OwnsRoot() ||
			!Impulse(1,"hand_l",{0,-20,0})) return Finish(TEXT("Recycled actor failed a new partial takeover"));
		S.bReused = true;
		S.Enter(EStage::Reused);
	}
	if (Stage == EStage::Reused && S.PhaseTime >= .25)
	{
		if (!Locals[0].Equals(GetUp[0],.001)) return Finish(TEXT("Partial takeover moved animated root"));
		Finish(FString());
	}
}
