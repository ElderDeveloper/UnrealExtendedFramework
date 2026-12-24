// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EAnimProgram.h"
#include "EAnimPhysics.generated.h"

class UShapeComponent;
class UPhysicsConstraintComponent;

/** Authoritative samples live outside view-dependent pose history. */
struct EXTENDEDANIMATION_API FEAnimBodyHistory
{
	TArray<FTransform> Prior, Current;
	FTransform PriorWorld = FTransform::Identity, World = FTransform::Identity;
	double Time = -1, Delta = 0;
	uint32 Signature = 0;
	bool Record(const UEAnimRigBinding& Rig, double Seconds, const FTransform& MeshWorld,
		TConstArrayView<FTransform> Components, bool bDiscontinuity = false);
};

struct EXTENDEDANIMATION_API FEAnimFallState
{
	struct FBody
	{
		FTransform World;
		FVector Linear;
		FVector AngularRadians;
	};
	uint32 Signature = 0;
	int64 LastImpact = 0;
	bool bSimulateRoot = false;
	TMap<FName,FBody> Bodies;
};

/** Collision bodies are owned by the host actor. All inputs are in rig component space except MeshWorld. */
UCLASS(ClassGroup=(Animation), meta=(BlueprintSpawnableComponent))
class EXTENDEDANIMATION_API UEAnimPhysics : public UActorComponent
{
	GENERATED_BODY()
public:
	FEFResult StartFromHistory(UEAnimMotionProgram* Program, const FEAnimBodyHistory& History, bool bSimulateRoot);
	bool Capture(FEAnimFallState& State) const;
	bool Join(UEAnimMotionProgram* Program, const FEAnimFallState& State);
	/** Blend only the previously simulated joints. Pass fresh target locals on every invocation. */
	bool BlendRecovery(const UEAnimRigBinding& Rig, double Alpha, TArray<FTransform>& TargetLocals);
	void Recycle();
	bool IsRecovering() const { return !Recovery.IsEmpty(); }
	bool OwnsRoot() const { return Active && bRootDynamic; }
	UFUNCTION(BlueprintCallable, Category="Extended Animation|Physics")
	FEFResult TakeOver(UEAnimMotionProgram* Program, const TArray<FTransform>& Prior, const TArray<FTransform>& Pose,
		FTransform PreviousWorld, FTransform MeshWorld, double DeltaSeconds, bool bSimulateRoot);
	UFUNCTION(BlueprintCallable, Category="Extended Animation|Physics")
	bool Impact(int64 Serial, FName Body, FVector Impulse, FVector WorldPoint);
	UFUNCTION(BlueprintCallable, Category="Extended Animation|Physics")
	bool ReadPose(FTransform MeshWorld, UPARAM(ref) TArray<FTransform>& Locals) const;
	UFUNCTION(BlueprintCallable, Category="Extended Animation|Physics")
	bool TryRecover(FTransform MeshWorld, FVector CapsuleCenter, float Radius, float HalfHeight, UPARAM(ref) TArray<FTransform>& Locals);
	UFUNCTION(BlueprintCallable, Category="Extended Animation|Physics")
	void ClearBodies();
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
	UPROPERTY(Transient) TObjectPtr<UEAnimMotionProgram> Active;
	UPROPERTY(Transient) TMap<FName,TObjectPtr<UShapeComponent>> Bodies;
	UPROPERTY(Transient) TArray<TObjectPtr<UPhysicsConstraintComponent>> Constraints;
	/** World frames of the bodies as authored. A capsule component stands on its own Z, whatever axis its body uses. */
	bool Frames(TMap<FName,FTransform>& Out) const;
	int64 LastImpact = 0;
	bool bRootDynamic = false;
	TMap<int32,FTransform> Recovery;
	uint32 RecoverySignature = 0;
	double LastAlpha = 0;
};
