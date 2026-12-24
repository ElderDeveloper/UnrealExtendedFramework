// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EAnimProgram.h"

struct EXTENDEDANIMATION_API FEAnimContactReport
{
	TMap<FName,double> ResidualCm;
	TMap<FName,int32> Passes;
	TSet<FName> OutsideReach;
	double MaxCorrectionDegrees = 0;
};

/** Compile once per stable rig and rule set. Target overrides use the authored driver's space. */
struct EXTENDEDANIMATION_API FEAnimContactPlan
{
	bool Compile(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimConstraint> Rules);
	const TBitArray<>& RequiredCPUJoints() const { return Required; }
	/** The solver never rotates the joints in Fence. They still follow their parents. */
	bool Solve(const UEAnimRigBinding& Rig, TArray<FTransform>& Pose, const TMap<FName,FVector>& Targets,
		FEAnimContactReport& Report, const TBitArray<>* Fence = nullptr) const;
private:
	TArray<FEAnimConstraint> Ordered;
	TBitArray<> Required;
	uint32 Signature = 0;
};

struct EXTENDEDANIMATION_API FEAnimContacts
{
	static FEFResult Validate(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimConstraint> Constraints);
	static bool Solve(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimConstraint> Constraints,
		TArray<FTransform>& Pose, TMap<FName,double>* Errors = nullptr, const TBitArray<>* Fence = nullptr);
};

/** Stateful support anchors. Resolve once per new simulation time, then solve in component space. */
struct EXTENDEDANIMATION_API FEAnimPlants
{
	struct FAnchor { FVector Point; FVector LastWorld; double LastSeen; };
	TMap<FName,FAnchor> Anchors;
	double LastTime = -1;
	bool Resolve(const FEAnimConstraint& Input, double Time, FVector EffectorWorld, const FTransform& MeshWorld,
		const FTransform* Support, FEAnimConstraint& Output);
};

// Absolute target in mover space. The movement owner returns the transform it
// actually accepted after collision. Corrections are always based on that result.
struct EXTENDEDANIMATION_API FEAnimWarp
{
	FTransform Accepted = FTransform::Identity;
	FTransform Requested = FTransform::Identity;
	FVector Allowed = FVector::OneVector;
	double MaxDistance = 150;
	double LastTime = 0;
	double RemainingDistance = -1;
	FVector Blocked = FVector::ZeroVector;
	FVector Residual = FVector::ZeroVector;
	bool bLostTarget = false;
	/** Move once per source-clock interval. WarpEnd is the source time of the protected socket contact. */
	bool Follow(const UEAnimRigBinding& Rig, const FEAnimTake& Take, const FEAnimConstraint& Contact,
		double Time, FName Socket, const FTransform& MeshInMover, const FTransform* Target,
		TFunctionRef<FTransform(const FTransform&)> Move);
	bool Align(const FEAnimConstraint& Contact, double Time, const FTransform& Travel,
		const FTransform& ContactInMover, const FTransform* Target, TFunctionRef<FTransform(const FTransform&)> Move);
	bool Step(double Time, double Start, double End, const FTransform& Travel,
		const FTransform& ContactInMover, const FTransform* Target,
		TFunctionRef<FTransform(const FTransform&)> Move);
};

struct EXTENDEDANIMATION_API FEAnimSnapshot
{
	static constexpr int32 Schema = 3;
	int32 Version = Schema;
	FGuid Entity;
	int64 Life = 0;
	int64 Serial = 0;
	int64 Revision = 0;
	double Time = 0;
	double Rate = 1;
	double Beat = .45;
	FName Giver, Recipient, Branch;
	// Absolute mover result for the scene's designated actor, in project space.
	TOptional<FTransform> Travel;
	int64 AcknowledgedInput = 0;
	TMap<FName,FGuid> Members;
	TMap<FName,FTransform> Targets;
	TSet<FName> Windows;
	FName Owner;
	bool bTerminal = false;
	bool bCommitted = false;
	bool Encode(TArray<uint8>& Out) const;
	static bool Decode(TConstArrayView<uint8> Data, FEAnimSnapshot& Out);
};

struct EXTENDEDANIMATION_API FEAnimNetworkTrial
{
	static bool Run(const UEAnimMotionProgram& Program, FName From, FName To, FString& Report);
};

enum class EEAnimDelivery : uint8 { Accepted, Stale, NeedBaseline, Invalid };

class EXTENDEDANIMATION_API FEAnimScene
{
public:
	#if WITH_EDITOR
	// A null endpoint denotes an authority update. Receivers report the delivery
	// decision, including rejected updates. Only observed on the game thread.
	DECLARE_MULTICAST_DELEGATE_FourParams(FObserved, const FEAnimSnapshot&, const void*, bool, EEAnimDelivery);
	static FObserved& OnObserved();
#endif
	FEAnimSnapshot Snapshot;
	FEFResult Begin(const UEAnimMotionProgram& Program, const TMap<FName, FGuid>& Members,
		FGuid Entity, int64 Life, int64 Serial, FName From, FName To, double Transfer = 0.45);
	bool AdvanceTo(double Seconds, bool bCancel = false);
	double SourceSeconds(const FEAnimSceneRole& Role, double Duration, double SceneEnd) const;
	bool ResolveActor(const FEAnimSceneRole& Role, FName Variant, const UEAnimRigBinding& Rig,
		TConstArrayView<FTransform> Components, const FTransform& SceneWorld, FTransform& Out) const;
	EEAnimDelivery Apply(const FEAnimSnapshot& Update, bool bBaseline);
private:
	bool bAuthority = false;
};

/** One instance per local admission domain. Finish via AdvanceTo(...,true) or RemoveMember. */
class EXTENDEDANIMATION_API FEAnimStage
{
public:
	FEFResult Admit(const UEAnimMotionProgram& Program, const TMap<FName, FGuid>& Members,
		const TMap<FName,FName>& Variants, FGuid Entity, int64 Life, int64 Serial, FName From, FName To, double Beat);
	bool AdvanceTo(FGuid Entity, double Time, bool bTerminate, FEAnimSnapshot& Out);
	/** Time is when the host lost the member. The cancellation wins over a transfer at that same time. */
	bool RemoveMember(FGuid Member, FEAnimSnapshot& Out, double Time = -1);
private:
	TMap<FGuid,FEAnimScene> Playing;
	TMap<FName,FGuid> Claims;
	TMap<FGuid,FGuid> Occupants;
};

/** Only the caller owns movement. The latest speculative input can be
 * acknowledged or corrected, without applying its travel a second time. */
class EXTENDEDANIMATION_API FEAnimReplica
{
public:
	const FEAnimSnapshot& Get() const { return Scene.Snapshot; }
	bool Predict(int64 Input, const FTransform& AlreadyAccepted);
	EEAnimDelivery Receive(const FEAnimSnapshot& Update, bool bBaseline, const FTransform& Current,
		TFunctionRef<void(const FTransform&)> Correct);
	int64 Pending() const { return PredictedInput; }
private:
	FEAnimScene Scene;
	int64 PredictedInput = 0;
	FTransform Predicted = FTransform::Identity;
};

// State is private per head and instance. Empty mappings allocate no history.
struct EXTENDEDANIMATION_API FEAnimFace
{
	struct FControl { float Value; float Confidence; double Time; };
	FName Head;
	int64 Serial = 0;
	double Clock = 0;
	TMap<FName,FControl> Controls;
	TMap<FName,float> Shapes, PreviousShapes, Parameters;
	TMap<int32,FQuat> Rotations;
	bool Submit(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimChannel> Channels, FName InHead,
		int64 InSerial, double Seconds, const TMap<FName,float>& Values, float Confidence);
	void Sample(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimChannel> Channels, double Seconds, bool bReset = false);
	void Pose(TArray<FTransform>& Local) const;
	void Apply(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimChannel> Channels, FName InHead,
		double Now, TArray<FTransform>& Local);
	SIZE_T HistoryBytes() const;
private:
	double LastInput = -1;
};

struct EXTENDEDANIMATION_API FEAnimFabric
{
	TArray<FVector> Previous, Current, Normals;
	FBox Bounds = FBox(ForceInit);
	double StretchCm = 0, PenetrationCm = 0, PeakSpeed = 0;
	bool bReseeded = false;
	/** Nonempty on rejection. Consume no new surface when Simulate returns false. */
	FName Failure;
	bool bTransported = false;
	SIZE_T StateBytes() const;
	bool Transfer(const FEAnimGarment& NewGarment, const UEAnimRigBinding& Rig, TConstArrayView<FTransform> Pose,
		TConstArrayView<int32> NewToOld, SIZE_T ByteLimit);
	static bool RebaseHistory(TArray<FVector>& CurrentPositions, TArray<FVector>& PriorPositions,
		FVector Origin, double Scale, FVector PriorOrigin, double PriorScale, FVector ReferenceOrigin);
	void Reset();
	bool Simulate(const FEAnimGarment& Garment, const UEAnimRigBinding& Rig, TConstArrayView<FTransform> Pose,
		double Seconds, TConstArrayView<FSphere> Colliders, bool bTeleport = false);
	/** Additional acceleration in component space (cm/s²), integrated before constraints and pins. */
	bool SimulateWithAcceleration(const FEAnimGarment& Garment, const UEAnimRigBinding& Rig,
		TConstArrayView<FTransform> Pose, double Seconds, TConstArrayView<FSphere> Colliders,
		const FVector& Acceleration, bool bTeleport = false);
	static FVector Rebase(FVector Position, FVector Origin, double Scale, FVector ReferenceOrigin);
private:
	FName Topology;
	uint32 Signature = 0;
	FTransform LastDriver = FTransform::Identity;
	TArray<FVector> Velocity;
};

struct EXTENDEDANIMATION_API FEAnimDynamics
{
	static bool Velocity(const FTransform& First, const FTransform& Second, double Delta,
		FVector& Linear, FVector& AngularRadians);
	static FVector DriveRevolutions(const FQuat& ConstraintWorld, FVector ParentRad, FVector ChildRad);
	static bool Recover(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimBody> Bindings,
		const TMap<FName,FTransform>& WorldBodies, const FTransform& MeshWorld, TArray<FTransform>& Locals);
};
