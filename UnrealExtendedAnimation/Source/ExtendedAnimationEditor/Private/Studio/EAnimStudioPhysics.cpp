// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/EAnimStudioPhysics.h"
#include "EAnimPreview.h"
#include "EAnimPhysics.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PreviewScene.h"

// Keep editor-only rigid bodies out of both the level and the rendering scene.
// The animation clock stays parked at the pose to which recovery will blend.
struct FEAnimPreviewFall
{
	FPreviewScene Scene{FPreviewScene::ConstructionValues().SetCreatePhysicsScene(true)
		.ShouldSimulatePhysics(true).SetTransactional(false).AllowAudioPlayback(false)};
	TWeakObjectPtr<UEAnimPhysics> Component;
	TWeakObjectPtr<UBoxComponent> Obstruction;
	TArray<FTransform> Target;
	FName Recipient;
	double Elapsed = 0., Hit = 0., Recovery = -1.;
	float HalfHeight = 88.f;
	bool bWaiting = false;

	// Step the physics scene itself. A world tick runs its physics once per engine frame, and a
	// recording takes all its steps in one frame, so only the first of them would simulate.
	void Simulate(double Seconds)
	{
		auto* World = Scene.GetWorld();
		auto* Physics = World->GetPhysicsScene();
		const FVector Gravity(0.,0.,World->GetGravityZ());
		Physics->SetUpForFrame(&Gravity,float(Seconds),0.f,0.f,0.f,1,false);
		World->StartPhysicsSim();
		Physics->WaitPhysScenes();
		World->FinishPhysicsSim();
	}

	bool Start(FEAnimPreview& Preview,bool bFull)
	{
		auto* World = Scene.GetWorld();
		if (!World || !World->GetPhysicsScene()) return false;
		auto* Owner = World->SpawnActor<AActor>();
		auto* Environment = World->SpawnActor<AActor>();
		if (!Owner || !Environment) return false;
		// Keep the simulation floor out of the mover query. MeshWorld is at
		// foot level, where the swept capsule would start inside the floor.
		auto* Ground = NewObject<UBoxComponent>(Environment);
		Ground->InitBoxExtent(FVector(10000.,10000.,10.));
		Ground->SetWorldLocation(FVector(0.,0.,-10.));
		Ground->SetCollisionProfileName(TEXT("BlockAll"));
		Ground->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
		Ground->RegisterComponent();
		auto* Block = NewObject<UBoxComponent>(Environment);
		Block->InitBoxExtent(FVector(30.,30.,8.));
		Block->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Block->SetCollisionResponseToAllChannels(ECR_Ignore);
		Block->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
		Block->RegisterComponent();
		Obstruction = Block;
		const auto& Rig = *Preview.Rig;
		const auto& Pose = Preview.Pose;
		FBox Bounds(ForceInit);
		for (int32 Index=0; Index<Pose.Num(); ++Index)
		{
			const int32 Parent = Rig.Joints[Index].Parent;
			Target.Add(Parent < 0 ? Pose[Index] : Pose[Index].GetRelativeTransform(Pose[Parent]));
			Bounds += Pose[Index].GetLocation();
		}
		HalfHeight = FMath::Max(5.f,float(Bounds.GetExtent().Z));
		Block->SetWorldLocation(FVector(0.,0.,HalfHeight));
		auto* Physics = NewObject<UEAnimPhysics>(Owner);
		Physics->RegisterComponent();
		Component = Physics;
		const auto Result = Physics->TakeOver(Preview.Program.Get(),{},Pose,FTransform::Identity,FTransform::Identity,0.,bFull);
		if (!Result.bSuccess) Preview.Status=Result.ToString();
		return Result.bSuccess;
	}

	bool Tick(FEAnimPreview& Preview,double Delta)
	{
		auto* Physics = Component.Get();
		if (!Physics || !Preview.Rig || !Obstruction.IsValid()) return false;
		// Bound catch-up after a stalled UI frame. Never tick the user's game.
		const double Step = FMath::Clamp(Delta,0.,.1);
		Elapsed += Step;
		auto Locals = Target;
		if (Recovery < 0.)
		{
			if (!bWaiting)
			{
				const int32 Substeps = FMath::Max(1,FMath::CeilToInt(Step * 60.));
				for (int32 I=0; I<Substeps; ++I) Simulate(Step / Substeps);
			}
			if (Elapsed - Hit >= .7 && (!bWaiting || !Preview.bBlockRecovery))
			{
				Obstruction->SetCollisionEnabled(Preview.bBlockRecovery ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
				if (Physics->TryRecover(FTransform::Identity,FVector(0.,0.,HalfHeight),HalfHeight*.38f,HalfHeight,Locals))
				{
					Recovery = Elapsed;
					bWaiting = false;
					Preview.Status = TEXT("Blending to the selected pose");
				}
				else
				{
					bWaiting = true;
					Preview.Status = TEXT("Capsule blocked · Clear Blocked sweep to retry");
				}
			}
			if (Recovery < 0. && !Physics->ReadPose(FTransform::Identity,Locals)) return false;
		}
		else
		{
			const double Alpha = FMath::Min(1.,(Elapsed-Recovery)/.5);
			if (!Physics->BlendRecovery(*Preview.Rig,Alpha,Locals) || Alpha >= 1.) return false;
		}
		++Preview.Serial;
		return FEAnimMotion::BuildComponentPose(*Preview.Rig,Locals,Preview.Pose);
	}
};

UEAnimPhysics* FEAnimPreview::LocalPhysics() const
{
	return Fall ? Fall->Component.Get() : nullptr;
}

double FEAnimPreview::LocalPhysicsSeconds() const
{
	return Fall ? Fall->Elapsed : 0.;
}

bool FEAnimPreview::RecoveryBlocked() const
{
	return Fall && Fall->bWaiting;
}

void FEAnimPreview::EndFall()
{
	if (!Fall) return;
	if (auto* Physics = LocalPhysics()) Physics->Recycle();
	Fall.Reset();
	Evaluate();
}

void FEAnimPreview::StepFall(double Delta)
{
	if (Delta > 0. && Fall && !Fall->Tick(*this,Delta))
	{
		Status = LocalPhysics() && !LocalPhysics()->IsRecovering() && Fall->Recovery >= 0.
			? TEXT("Recovery complete") : TEXT("Preview stopped · Check physics bindings");
		EndFall();
	}
}

bool FEAnimPreview::StartImpact(FName Selected,float NewtonSeconds,bool bFull)
{
	if (Pinned.IsSet() || bPageMiss || !Program || !Rig || Pose.Num()!=Rig->Joints.Num() ||
		!FMath::IsFinite(NewtonSeconds) || NewtonSeconds < 0.f)
	{
		Status = TEXT("Compile a local program with a complete pose first");
		return false;
	}
	const auto* Body = Program->Bodies.FindByPredicate([Selected](const auto& Row){ return Row.Id==Selected; });
	if (!Body) { Status = TEXT("Select a collision body"); return false; }
	// A partial takeover leaves the root kinematic. Route a hit on the
	// mover to its first constrained child and identify the recipient.
	if (Body->bRoot && !bFull)
	{
		Body = Program->Bodies.FindByPredicate([Selected](const auto& Row){ return Row.Parent==Selected && !Row.bRoot; });
		if (!Body) { Status = TEXT("Select Full body to move the root"); return false; }
	}
	if (Fall && (!LocalPhysics() || LocalPhysics()->IsRecovering() || LocalPhysics()->OwnsRoot()!=bFull)) EndFall();
	if (!Fall)
	{
		Fall = MakeShared<FEAnimPreviewFall>();
		Status = TEXT("Could not start the preview physics scene");
		if (!Fall->Start(*this,bFull)) { EndFall(); return false; }
	}
	auto* Physics = LocalPhysics();
	FEAnimFallState State;
	const auto* Snapshot = Physics && Physics->Capture(State) ? State.Bodies.Find(Body->Id) : nullptr;
	if (!Snapshot || State.LastImpact == MAX_int64 || !Physics->Impact(State.LastImpact+1,Body->Id,
		FVector(NewtonSeconds*100.,0.,0.),Snapshot->World.GetLocation()))
	{
		Status = TEXT("Impact rejected · Check the selected body and collision profile");
		EndFall();
		return false;
	}
	Fall->Recipient = Body->Id;
	Fall->Hit = Fall->Elapsed;
	Fall->bWaiting = false;
	bPlaying = false;
	Status = FString::Printf(TEXT("Local impact · %s · %.1f N·s"),*Body->Id.ToString(),NewtonSeconds);
	return true;
}

const FEAnimTake* FEAnimPreview::ImpactSource(double& OutTime) const
{
	OutTime = 0.;
	if (Bank)
		for (const auto& Clip : Bank->Takes)
			for (const auto& Marker : Clip.Markers)
				if (Marker.Id == "Impact stance" && Marker.Time >= 0. && Marker.Time <= Clip.Duration)
				{
					OutTime = Marker.Time;
					return &Clip;
				}
	return nullptr;
}

void FEAnimPreview::RecordImpact(FName Selected,float Strength,bool bFull)
{
	if (!bInspectBodies || !Rig || !Program || Pinned.IsSet() || Selected.IsNone() ||
		!Program->Bodies.ContainsByPredicate([Selected](const auto& B){ return B.Id == Selected; }))
	{
		ImpactSequence.Reset();
		return;
	}
	double StanceTime = 0.;
	const auto* Stance = bUseImpactMarker ? ImpactSource(StanceTime) : nullptr;
	const FName StanceTake = Stance ? Stance->Id : NAME_None;
	if (ImpactSequence && ImpactSequence->StanceTake == StanceTake && ImpactSequence->StanceTime == StanceTime &&
		ImpactSequence->Body == Selected && ImpactSequence->Strength == Strength &&
		ImpactSequence->bFull == bFull && ImpactSequence->bBlocked == bBlockRecovery) return;
	ImpactSequence.Reset();

	// Start each pass from the selected stance, independent of the
	// playhead and any active combat masks. Replay through the same component
	// as the interactive Impact control, including its actual capsule sweep.
	FEAnimPreview Probe;
	Probe.Program.Reset(Program.Get());
	Probe.Rig.Reset(Rig.Get());
	Probe.bBindPose = true;
	Probe.bBlockRecovery = bBlockRecovery;
	if (Stance)
	{
		TArray<FTransform> Locals;
		if (!Stance->Sample(*Rig,StanceTime,Locals) || !FEAnimMotion::BuildComponentPose(*Rig,Locals,Probe.Pose))
		{
			Status = TEXT("Cannot sample the Impact stance marker. Check the source take or select Bind pose.");
			return;
		}
	}
	else Probe.Evaluate();
	if (!Probe.StartImpact(Selected,Strength,bFull))
	{
		Status = Probe.Status;
		return;
	}
	auto Track = MakeShared<FImpactSequence>();
	Track->Body = Selected;
	Track->StanceTake = StanceTake;
	Track->StanceTime = StanceTime;
	Track->Recipient = Probe.Fall->Recipient;
	Track->Strength = Strength;
	Track->bFull = bFull;
	Track->bBlocked = false;
	constexpr int32 Rate = FImpactSequence::Rate;
	constexpr int32 Steps = 12 * Rate / 10;
	Track->Frames.Reserve(Steps + 1);
	for (int32 Frame=0; Frame<=Steps; ++Frame)
	{
		if (Frame > 0) Probe.Step(1./Rate);
		auto& Sample = Track->Frames.AddDefaulted_GetRef();
		Sample.Bones = Probe.Pose;
		if (auto* Runtime = Probe.LocalPhysics())
		{
			if (!Track->Sweep && (Probe.RecoveryBlocked() || Runtime->IsRecovering()))
			{
				Track->Sweep = Track->Hit + double(Frame)/Rate;
				Track->bBlocked = Probe.RecoveryBlocked();
			}
			FEAnimFallState State;
			if (Runtime->Capture(State))
				if (const auto* B = State.Bodies.Find(Track->Recipient))
					Sample.Speed = FVector2D(B->Linear.Size(), B->AngularRadians.Size());
		}
		else if (!Track->Sweep)
		{
			Status = Probe.Status;
			return;
		}
	}
	if (!Track->Sweep)
	{
		Status = TEXT("No capsule sweep completed in the preview interval");
		return;
	}
	Track->End = Track->Hit + double(Steps)/Rate;
	ImpactSequence = MoveTemp(Track);
}

TArray<FEAnimBody> EAnimStudio::FitBodies(const UEAnimRigBinding& Rig)
{
	FString Error;
	TArray<FEAnimBody> Rows;
	if (!Rig.Validate(Error) || Rig.Joints.IsEmpty()) return Rows;
	TArray<FVector> Segments;
	Segments.Init(FVector::ZeroVector,Rig.Joints.Num());
	for (const auto& Joint : Rig.Joints)
	{
		if (!Segments.IsValidIndex(Joint.Parent)) continue;
		auto& Longest = Segments[Joint.Parent];
		if (Joint.Rest.GetLocation().SizeSquared() > Longest.SizeSquared()) Longest=Joint.Rest.GetLocation();
	}
	TArray<FName> Ancestors;
	for (int32 Index=0; Index<Rig.Joints.Num(); ++Index)
	{
		const auto& Joint=Rig.Joints[Index];
		const auto& Segment=Segments[Index];
		const double Length=Segment.Length();
		const FName Parent=Ancestors.IsValidIndex(Joint.Parent) ? Ancestors[Joint.Parent] : NAME_None;
		if (Length < 1.)
		{
			Ancestors.Add(Parent);
			continue;
		}
		auto& Body=Rows.AddDefaulted_GetRef();
		Body.Id=Body.Joint=Joint.Id;
		Body.bRoot=Rows.Num()==1;
		Body.Parent=Body.bRoot ? NAME_None : Parent.IsNone() ? Rows[0].Id : Parent;
		const double Radius=FMath::Max(.25,Length*.14);
		Body.Extent=FVector(Length*.44,Radius,Radius);
		Body.Offset=FTransform(FQuat::FindBetweenNormals(FVector::ForwardVector,Segment/Length),Segment*.5);
		Body.Pivot=FVector(-Length*.5,0,0);
		// 1000 kg/m³, with a minimum mass for short segments.
		Body.Mass=FMath::Max(.05f,float(Body.Extent.X*Radius*Radius*.008));
		Ancestors.Add(Body.Id);
	}
	return Rows;
}
