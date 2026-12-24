// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPhysics.h"
#include "EAnimProviders.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"

namespace EAnimBodyShape
{
	/** Turns a component's own frame into the authored body frame's local axes. */
	static FTransform Stand(const FEAnimBody& B)
	{
		if (B.Shape != EEAnimShape::Capsule) return FTransform::Identity;
		FVector Axis = FVector::ZeroVector;
		Axis[B.LongAxis()] = 1;
		return FTransform(FQuat::FindBetweenNormals(FVector::UpVector,Axis));
	}

	static UShapeComponent* Make(const FEAnimBody& B,AActor* Owner)
	{
		if (B.Shape == EEAnimShape::Sphere)
		{
			auto* Sphere = NewObject<USphereComponent>(Owner);
			Sphere->InitSphereRadius(B.Radius());
			return Sphere;
		}
		if (B.Shape == EEAnimShape::Capsule)
		{
			auto* Capsule = NewObject<UCapsuleComponent>(Owner);
			Capsule->InitCapsuleSize(B.Radius(),B.Extent[B.LongAxis()]);
			return Capsule;
		}
		auto* Box = NewObject<UBoxComponent>(Owner);
		Box->InitBoxExtent(B.Extent);
		return Box;
	}
}

bool FEAnimBodyHistory::Record(const UEAnimRigBinding& Rig, double Seconds, const FTransform& MeshWorld,
	TConstArrayView<FTransform> Components, bool bDiscontinuity)
{
	if (!FMath::IsFinite(Seconds) || Seconds < 0 || !MeshWorld.IsValid() ||
		Components.Num() != Rig.Joints.Num() || Components.IsEmpty() ||
		Components.ContainsByPredicate([](const auto& T){ return !T.IsValid(); }))
	{
		*this = {};
		return false;
	}
	const uint32 NewSignature = Rig.Signature();
	const bool bSeed = !bDiscontinuity && Time >= 0 && Seconds > Time && Signature == NewSignature;
	Delta = bSeed ? Seconds-Time : 0;
	Signature = NewSignature;
	PriorWorld = bSeed ? World : MeshWorld;
	World = MeshWorld;
	if (bSeed) Swap(Prior,Current);
	else Prior.Reset();
	Current.Reset(Components.Num());
	Current.Append(Components.GetData(),Components.Num());
	Time = Seconds;
	return true;
}

FEFResult UEAnimPhysics::StartFromHistory(UEAnimMotionProgram* Program, const FEAnimBodyHistory& History, bool bSimulateRoot)
{
	if (!Program || !Program->Bank || !Program->Bank->Rig || Program->Bank->Rig->Signature() != History.Signature)
		return FEFResult::InvalidArgument(TEXT("Animation"),TEXT("Incompatible pose history"));
	return TakeOver(Program,History.Prior,History.Current,History.PriorWorld,History.World,History.Delta,bSimulateRoot);
}

bool UEAnimPhysics::Frames(TMap<FName,FTransform>& Out) const
{
	Out.Reset();
	if (!Active || !Active->Bank || !Active->Bank->Rig || Active->Bodies.Num() != Bodies.Num()) return false;
	for (const auto& Binding : Active->Bodies)
	{
		const auto* Body = Bodies.FindRef(Binding.Id).Get();
		if (!IsValid(Body)) return false;
		Out.Add(Binding.Id,EAnimBodyShape::Stand(Binding).Inverse() * Body->GetComponentTransform());
	}
	return true;
}

bool UEAnimPhysics::Capture(FEAnimFallState& State) const
{
	TMap<FName,FTransform> World;
	if (!Frames(World)) return false;
	FEAnimFallState Next;
	Next.Signature = Active->Bank->Rig->Signature();
	Next.LastImpact = LastImpact;
	Next.bSimulateRoot = bRootDynamic;
	for (const auto& Pair : Bodies)
	{
		auto* Body = Pair.Value.Get();
		Next.Bodies.Add(Pair.Key,FEAnimFallState::FBody{World.FindChecked(Pair.Key),Body->GetPhysicsLinearVelocity(),
			Body->GetPhysicsAngularVelocityInRadians()});
	}
	State = MoveTemp(Next);
	return true;
}

bool UEAnimPhysics::Join(UEAnimMotionProgram* Program, const FEAnimFallState& State)
{
	if (!Program || !Program->Validate().bSuccess || Program->Bank->Rig->Signature() != State.Signature ||
		State.Bodies.Num() != Program->Bodies.Num() || State.LastImpact < LastImpact) return false;
	const auto& Rig = *Program->Bank->Rig;
	TArray<FTransform> Pose;
	Pose.Init(FTransform::Identity,Rig.Joints.Num());
	for (const auto& Binding : Program->Bodies)
	{
		const auto* Source = State.Bodies.Find(Binding.Id);
		if (!Source || !Source->World.IsValid() || Source->Linear.ContainsNaN() || Source->AngularRadians.ContainsNaN()) return false;
		Pose[Rig.FindJoint(Binding.Joint)] = Binding.Offset.Inverse() * Source->World;
	}
	if (!TakeOver(Program,{},Pose,FTransform::Identity,FTransform::Identity,0,State.bSimulateRoot).bSuccess) return false;
	for (const auto& Pair : Bodies)
	{
		if (!Pair.Value->IsSimulatingPhysics()) continue;
		const auto& Source = State.Bodies.FindChecked(Pair.Key);
		Pair.Value->SetPhysicsLinearVelocity(Source.Linear);
		Pair.Value->SetPhysicsAngularVelocityInRadians(Source.AngularRadians);
	}
	LastImpact = State.LastImpact;
	return true;
}

FEFResult UEAnimPhysics::TakeOver(UEAnimMotionProgram* Program, const TArray<FTransform>& Prior, const TArray<FTransform>& Pose,
	FTransform PreviousWorld, FTransform MeshWorld, double DeltaSeconds, bool bSimulateRoot)
{
	if (!Program || !GetOwner() || !GetWorld() || Program->Bodies.IsEmpty() || MeshWorld.ContainsNaN())
		return FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Physics requires a world, valid pose and body bindings"));
	const auto Result = Program->Validate();
	if (!Result.bSuccess) return Result;
	const auto& Rig = *Program->Bank->Rig;
	if (Pose.Num() != Rig.Joints.Num()) return FEFResult::InvalidArgument(TEXT("Animation"),TEXT("Incomplete current pose"));
	for (const auto& Joint : Pose)
		if (Joint.ContainsNaN()) return FEFResult::InvalidArgument(TEXT("Animation"),TEXT("Invalid joint transform"));
	ClearBodies();
	Active = Program;
	bRootDynamic = bSimulateRoot;
	TMap<FName,FVector> Angular;
	for (const auto& B : Program->Bodies)
	{
		const int32 J = Rig.FindJoint(B.Joint);
		const FTransform Current = B.Offset * Pose[J] * MeshWorld;
		auto* Shape = EAnimBodyShape::Make(B,GetOwner());
		Bodies.Add(B.Id, Shape);
		Shape->SetMobility(EComponentMobility::Movable);
		Shape->SetHiddenInGame(true);
		Shape->SetCollisionProfileName(B.CollisionProfile);
		Shape->SetWorldTransform(EAnimBodyShape::Stand(B) * Current);
		Shape->RegisterComponent();
		Shape->SetMassOverrideInKg(NAME_None, B.Mass, true);
		const bool bDynamic = !B.bRoot || bSimulateRoot;
		Shape->SetSimulatePhysics(bDynamic);
		if (bDynamic && !Shape->IsSimulatingPhysics())
		{
			ClearBodies();
			return FEFResult::Failure(TEXT("Animation"),TEXT("Physics"),TEXT("Body creation failed: ") + B.Id.ToString());
		}
		FVector Linear = FVector::ZeroVector;
		FVector Omega = FVector::ZeroVector;
		if (Prior.Num() == Pose.Num()) FEAnimDynamics::Velocity(B.Offset * Prior[J] * PreviousWorld, Current, DeltaSeconds, Linear, Omega);
		Angular.Add(B.Id,Omega);
		if (bDynamic)
		{
			Shape->SetPhysicsLinearVelocity(Linear);
			Shape->SetPhysicsAngularVelocityInRadians(Omega);
		}
		if (B.bRoot) continue;
		auto* Link = NewObject<UPhysicsConstraintComponent>(GetOwner());
		Constraints.Add(Link);
		Link->SetWorldLocationAndRotation(Current.TransformPosition(B.Pivot), Current.GetRotation());
		Link->SetDisableCollision(true);
		Link->SetAngularSwing1Limit(ACM_Limited,B.LimitDegrees);
		Link->SetAngularSwing2Limit(ACM_Limited,B.LimitDegrees);
		Link->SetAngularTwistLimit(ACM_Limited,B.LimitDegrees);
		Link->RegisterComponent();
		Link->SetConstrainedComponents(Bodies.FindChecked(B.Parent),NAME_None,Shape,NAME_None);
		Link->SetAngularVelocityTarget(FEAnimDynamics::DriveRevolutions(Current.GetRotation(),Angular.FindChecked(B.Parent),Omega));
	}
	return Result;
}

bool UEAnimPhysics::Impact(int64 Serial, FName Body, FVector Impulse, FVector WorldPoint)
{
	auto* Shape = Bodies.FindRef(Body).Get();
	if (!Shape || !Shape->IsSimulatingPhysics() || Serial <= LastImpact || Impulse.ContainsNaN() || WorldPoint.ContainsNaN()) return false;
	LastImpact = Serial;
	Shape->AddImpulseAtLocation(Impulse,WorldPoint);
	return true;
}

bool UEAnimPhysics::ReadPose(FTransform MeshWorld, TArray<FTransform>& Locals) const
{
	TMap<FName,FTransform> Simulated;
	return Frames(Simulated) && FEAnimDynamics::Recover(*Active->Bank->Rig,Active->Bodies,Simulated,MeshWorld,Locals);
}

bool UEAnimPhysics::TryRecover(FTransform MeshWorld, FVector CapsuleCenter, float Radius, float HalfHeight, TArray<FTransform>& Locals)
{
	if (!GetWorld() || !Active || !(Radius > 0) || !(HalfHeight >= Radius) || CapsuleCenter.ContainsNaN()) return false;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EAnimRecovery),false,GetOwner());
	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit,MeshWorld.GetLocation(),CapsuleCenter,FQuat::Identity,
		ECC_Pawn,FCollisionShape::MakeCapsule(Radius,HalfHeight),Params)) return false;
	if (GetWorld()->OverlapBlockingTestByChannel(CapsuleCenter,FQuat::Identity,ECC_Pawn,
		FCollisionShape::MakeCapsule(Radius,HalfHeight),Params) || !ReadPose(MeshWorld,Locals)) return false;
	const auto& Rig = *Active->Bank->Rig;
	TMap<int32,FTransform> Frozen;
	for (const auto& Binding : Active->Bodies)
	{
		if (Binding.bRoot && !bRootDynamic) continue;
		const int32 Joint = Rig.FindJoint(Binding.Joint);
		Frozen.Add(Joint,Locals[Joint]);
	}
	ClearBodies();
	RecoverySignature = Rig.Signature();
	Recovery = MoveTemp(Frozen);
	return true;
}

bool UEAnimPhysics::BlendRecovery(const UEAnimRigBinding& Rig, double Alpha, TArray<FTransform>& TargetLocals)
{
	if (Recovery.IsEmpty() || Active || RecoverySignature != Rig.Signature() || TargetLocals.Num() != Rig.Joints.Num() ||
		!(Alpha >= LastAlpha && Alpha <= 1)) return false;
	for (const auto& Pair : Recovery)
	{
		const FTransform Destination = TargetLocals[Pair.Key];
		TargetLocals[Pair.Key].Blend(Pair.Value,Destination,Alpha);
	}
	LastAlpha = Alpha;
	if (Alpha >= 1) Recovery.Reset();
	return true;
}

void UEAnimPhysics::ClearBodies()
{
	for (auto& Link : Constraints) if (IsValid(Link)) Link->DestroyComponent();
	for (auto& Pair : Bodies) if (IsValid(Pair.Value)) Pair.Value->DestroyComponent();
	Bodies.Reset();
	Constraints.Reset();
	Active = nullptr;
	Recovery.Reset();
	LastAlpha = 0;
	bRootDynamic = false;
}

void UEAnimPhysics::Recycle()
{
	ClearBodies();
	LastImpact = 0;
}

void UEAnimPhysics::EndPlay(const EEndPlayReason::Type Reason)
{
	Recycle();
	Super::EndPlay(Reason);
}
