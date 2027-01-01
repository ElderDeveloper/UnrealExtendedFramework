// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EAnimProgram.h"
#include "EAnimProviders.h"
#include "UObject/StrongObjectPtr.h"
#include "EAnimPlayback.generated.h"

UENUM(BlueprintType)
enum class EEAnimBoundary : uint8 { Close, Open, Impulse };

/** Marker or cue window boundary in playback order. */
USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Animation") FName Id;
	UPROPERTY(BlueprintReadOnly, Category = "Animation") FName State;
	UPROPERTY(BlueprintReadOnly, Category = "Animation") double Seconds = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Animation") int64 Cycle = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Animation") EEAnimBoundary Kind = EEAnimBoundary::Impulse;
};

struct EXTENDEDANIMATION_API FEAnimTrack
{
	FName State;
	double Seconds = 0;
	bool bFinished = false;
	/** Plays once over its group's own track, then leaves. Overlay tracks always follow the group tracks. */
	bool bOverlay = false;
	/** World seconds since the state began. */
	double Age = 0;
	/** The rule that started an overlay. */
	FName Rule;
};

/** Why a rule can or cannot apply to the tracks as they stand. */
enum class EEAnimGate : uint8 { Open, Inactive, Guard, Hold, Early, Late };

// Scope the cache to one immutable batch. Only the sample before masking,
// actor-specific corrections and constraints can be shared.
struct EXTENDEDANIMATION_API FEAnimSampleKey
{
	const FEAnimTake* Take;
	const UEAnimRigBinding* Rig;
	double Seconds;
	bool operator==(const FEAnimSampleKey&) const = default;
	friend uint32 GetTypeHash(const FEAnimSampleKey& Key)
	{
		return HashCombine(HashCombine(PointerHash(Key.Take), PointerHash(Key.Rig)), GetTypeHash(Key.Seconds));
	}
};
/** Job-local cache. A rig has one immutable seed, with later poses rebuilding
 * only differing branches. Never retain this object across a source revision. */
struct EXTENDEDANIMATION_API FEAnimPoseCache
{
	TMap<FEAnimSampleKey,TArray<FTransform>> Samples;
	bool Resolve(const UEAnimRigBinding& Rig, TConstArrayView<FTransform> Local, TArray<FTransform>& Out);
	int32 Rebuilt = 0, Reused = 0;
private:
	struct FSeed { TArray<FTransform> Local, Component; };
	TMap<const UEAnimRigBinding*,FSeed> Seeds;
};

enum class EEAnimOperator : uint8 { Sample, Layer, Residual, Face, Hierarchy, Contact, Socket, Body, Cloth };
enum class EEAnimSpace : uint8 { Local, Component, World };
struct EXTENDEDANIMATION_API FEAnimDependency
{
	EEAnimOperator Op;
	FName Id;
	EEAnimSpace Space;
	EEAnimDeadline Deadline;
	bool bPure = true;
	bool bHistory = false;
	double ToleranceCm = 0;
	TBitArray<> Reads, Writes;
};

/** A project selector supplies a stable state and an absolute position. No pose or page address crosses this boundary. */
struct EXTENDEDANIMATION_API FEAnimSelection
{
	FName State;
	double Seconds = 0;
	uint32 RigSignature = 0;
	FString DerivedKey;
};

struct EXTENDEDANIMATION_API FEAnimQuery
{
	FName Socket;
	EEAnimDeadline Deadline = EEAnimDeadline::SameStep;
	int32 Schema = UEAnimMotionProgram::DeadlineVersion;
};

class EXTENDEDANIMATION_API FEAnimPlayback
{
public:
	FEFResult Bind(UEAnimMotionProgram* InProgram);
	FEFResult Select(const FEAnimSelection& Choice);
	FEFResult Query(const FEAnimQuery& Request, FTransform& Out) const;
	double NextWake() const;
	/** Exclusive dynamic array/map capacity. Shared programs and assets are counted once by their owner. */
	SIZE_T GetAllocatedSize() const;
	const TArray<FEAnimDependency>& Dependencies() const { return Operators; }
	int32 ActiveResiduals() const { return Outgoing.Num(); }
	bool Start(FName StateId);
	bool Trigger(FName Name);
	EEAnimGate Check(const FEAnimRule& Rule) const;
	/** A queued rule may still open when these reasons pass. */
	static bool Waits(const FEAnimRule& Rule, EEAnimGate Gate)
	{
		return Rule.Policy == EEAnimInterrupt::Queue && (Gate == EEAnimGate::Hold || Gate == EEAnimGate::Early);
	}
	bool Submit(const TMap<FName,float>& Values);
	bool SubmitFace(FName Head, int64 Serial, double PresentationSeconds, const TMap<FName,float>& Values, float Confidence = 1.f);
	const FEAnimFace* GetFace() const { return Face.Get(); }
	void Advance(double DeltaSeconds);
	void AdvanceClocks(double DeltaSeconds, double PresentationDelta, double Distance, double ExternalTime);
	void Seek(double Seconds);
	bool Evaluate(TArray<FTransform>& OutComponentSpace, FEAnimPoseCache* Cache = nullptr) const;
	bool Socket(FName SocketId, FTransform& Out) const;
	bool BuildSurfaceFrame(struct FEAnimSurfaceFrame& Frame) const;
	UEAnimMotionProgram* GetProgram() const { return Program.Get(); }
	FName CurrentState() const;
	double Time() const;
	bool Finished() const;
	const TArray<FEAnimTrack>& GetTracks() const { return Tracks; }
	const FEAnimState* State(FName Id) const;
	const FEAnimLayer* Layer(FName Id) const;
	TArray<float> Weights(FName Mask) const;
	/** Joints that an active Protect layer owns. Empty when there are none. */
	TBitArray<> Fenced() const;
	TArray<FString> Trace;
	TMap<FName,float> Inputs;
	FString Explanation;
	TSet<FName> Windows, Claims;
	TArray<FEAnimEvent> Events;
	FTransform RootDelta = FTransform::Identity;

private:
	struct FRequest { FName Rule; double Expiry; int32 Priority; };
	TStrongObjectPtr<UEAnimMotionProgram> Program;
	TUniquePtr<FEAnimFace> Face;
	TArray<FEAnimTrack> Tracks;
	TMap<FName,FEAnimTrack> Suspended;
	TMap<FName,FRequest> Queued;
	TMap<FName,int32> States, Layers;
	TMap<FName,TArray<float>> Masks;
	struct FCompiledState
	{
		TMap<FName,TArray<int32>> Transitions;
		TArray<int32> Cues;
		TArray<double> Boundaries;
	};
	TMap<FName,FCompiledState> Compiled;
	TArray<FEAnimDependency> Operators;
	void CompileDependencies();
	float Influence(const FEAnimLayer* L) const;
	struct FResidual
	{
		int32 Joint;
		FVector Position, Rotation, Scale, Velocity, Angular;
		double Start, Duration;
		EEAnimBlend Curve;
	};
	TArray<FResidual> Outgoing;
	TArray<FTransform> Previous, Latest;
	double PreviousTime = 0, LatestTime = 0, Now = 0;
	bool bKeepHistory = false;
	void Remember();
	void Enter(FName Id);
	int32 EntryDepth = 0;
	int32 TraceCapacity = 0;
	void Record(FString Message);
	TBitArray<> Affected(const FEAnimState* Source, const FEAnimState* Target) const;
	bool Change(const FEAnimRule& Rule);
	/** Swap tracks and carry the old pose of the changed joints into the new one. */
	void Carry(const TBitArray<>& Changed, double Seconds, EEAnimBlend Curve, TFunctionRef<void()> Swap);
	const FEAnimRule* Rule(FName Id) const;
	void RebuildWindows();
	void Emit(FEAnimEvent Event);
	bool Locals(TArray<FTransform>& Out, FEAnimPoseCache* Cache) const;
};
