// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "Motion/EAnimMotion.h"
#include "Result/EFResult.h"
#include "Settings/EFDeveloperSettings.h"
#include "EAnimProgram.generated.h"

UENUM(BlueprintType)
enum class EEAnimClock : uint8 { Source, Distance, Presentation, External };

UENUM(BlueprintType)
enum class EEAnimInterrupt : uint8
{
	Replace,
	/** Wait for the source's hold, the rule's window and active claims, up to QueueSeconds. */
	Queue,
	Suspend,
	ForceStop,
	Reject,
	/** Play the target once on top. The source keeps its place and time. */
	Overlay
};

/** How a transition carries the old pose into the new one. */
UENUM(BlueprintType)
enum class EEAnimBlend : uint8
{
	/** Keeps the old pose's speed, then eases it out. */
	Inertial,
	Linear,
	SmoothStep
};

/** Composition order. Priority sorts the layers inside one mode. */
UENUM(BlueprintType)
enum class EEAnimLayerMode : uint8
{
	/** The pose that every other mode builds on. */
	Base,
	Override,
	/** Adds the take's delta from its reference pose. */
	Additive,
	/** Replaces after the additive passes, before faces and contacts. */
	Correction,
	/** Replaces last. Faces and contacts cannot rotate its joints. */
	Protect
};

UENUM(BlueprintType)
enum class EEAnimShape : uint8 { Box, Capsule, Sphere };

UENUM(BlueprintType)
enum class EEAnimDeadline : uint8 { Visual, SameStep };

UENUM(BlueprintType)
enum class EEAnimInputType : uint8 { Scalar, Boolean, Integer };

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimInput
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") EEAnimInputType Type = EEAnimInputType::Scalar;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float DefaultValue = 0;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimGroup
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Entry;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimState
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Group;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Clip;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Layer;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bLoop = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Rate = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") EEAnimClock Clock = EEAnimClock::Source;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float DistancePerCycle = 100;
	/** The state plays at least this long, in world seconds, before a rule may leave it. A force stop ignores it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double HoldSeconds = 0;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimRule
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName From;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName To;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Trigger;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Guard;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Threshold = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 Priority = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") EEAnimInterrupt Policy = EEAnimInterrupt::Replace;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double QueueSeconds = 0.25;
	/** The rule applies in [Open, Close) of the source take, in seconds. A looping source repeats it every cycle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double Open = 0;
	/** 0 leaves the window open. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double Close = 0;
	/** World seconds. An overlay uses the same blend when it ends. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double BlendSeconds = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") EEAnimBlend Curve = EEAnimBlend::Inertial;
	/** An overlay never leaves its source, and a force stop must always get through. */
	bool WaitsForHold() const { return Policy != EEAnimInterrupt::Overlay && Policy != EEAnimInterrupt::ForceStop; }
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimLayer
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Mask;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Weight = 1;
	/** Normalize the enabled layers in this cohort per authored channel. Peers share one mode, Base or Override. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName PeerSet;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName ConfidenceInput;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bMuted = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") EEAnimLayerMode Mode = EEAnimLayerMode::Override;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 Priority = 0;
	/** Ascending composition order across modes and priorities. */
	int64 Rank() const { return (int64(Mode) << 33) + Priority; }
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimMask
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TMap<FName, float> Weights;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimCue
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName State;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double Time = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double End = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bWindow = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Trigger;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Claim;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bMandatory = false;
	/** Disabled cues remain editable, with no events, transitions or active claims. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bEnabled = true;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimConstraint
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Joint;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Driver;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector Target = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector Pole = FVector::UpVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float LimitDegrees = 180;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 Priority = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double WarpStart = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double WarpEnd = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector Allowed = FVector::OneVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float MaxDistance = 150;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector HingeAxis = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 Iterations = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bPlant = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float ReleaseSeconds = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Weight = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") EEAnimDeadline Deadline = EEAnimDeadline::SameStep;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimSceneRole
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Socket;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Variant;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Marker;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bAlignSocket = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Claim;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName State;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FTransform Anchor;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bRequired = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double Beat = 0.45;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimBody
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Joint;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Parent;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FTransform Offset;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector Pivot = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") EEAnimShape Shape = EEAnimShape::Box;
	/** Half-size on each local axis. A capsule lies along the longest axis. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector Extent = FVector(5);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName CollisionProfile = TEXT("PhysicsActor");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Mass = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float LimitDegrees = 90;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bRoot = false;
	/** The local axis that a capsule lies along. */
	int32 LongAxis() const { return Extent.X >= Extent.Y && Extent.X >= Extent.Z ? 0 : Extent.Y >= Extent.Z ? 1 : 2; }
	/** Radius of a capsule or sphere. A sphere encloses the longest half-size. */
	double Radius() const
	{
		const int32 Axis = LongAxis();
		return Shape == EEAnimShape::Sphere ? Extent[Axis] : FMath::Max(Extent[(Axis+1)%3],Extent[(Axis+2)%3]);
	}
};

UENUM(BlueprintType)
enum class EEAnimFaceType : uint8 { Expression, Gaze, Blink, Speech, Jaw };

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimChannel
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Head;
	/** Shared input name across heads. Defaults to this row's unique ID. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Semantic;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") EEAnimFaceType Type = EEAnimFaceType::Expression;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Joint;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Shape;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Parameter;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector Axis = FVector::RightVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Degrees = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float MaxAge = 0.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float FadeSeconds = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Fallback = 0;
	/** Baked fallback in seconds from the start of the current line. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FRuntimeFloatCurve Curve;
	FName InputName() const { return Semantic.IsNone() ? Id : Semantic; }
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimPin
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 Vertex = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Driver;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector Offset = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Weight = 1;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimGarmentVertex
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 Triangle = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector Weights = FVector(1,0,0);
	/** Signed residual in the triangle's tangent, bitangent and normal frame, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector Offset = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Blend = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bFlipNormal = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimGarment
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Driver;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TArray<FEAnimPin> Pins;
	/** Sphere centres and radii in driver space. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TArray<FVector4> Colliders;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TArray<FVector> Rest;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TArray<FIntPoint> Seams;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TArray<FIntVector> Triangles;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 RenderOffset = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 RenderLOD = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TArray<FEAnimGarmentVertex> RenderMap;
	bool ValidateRenderMap() const;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Stiffness = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bResetOnTeleport = true;
};

UCLASS(BlueprintType)
class EXTENDEDANIMATION_API UEAnimQualityProfile : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category="Budget") double GameThreadMs = 2;
	UPROPERTY(EditAnywhere, Category="Budget") double RenderThreadMs = 2;
	UPROPERTY(EditAnywhere, Category="Budget") double GpuMs = 4;
	UPROPERTY(EditAnywhere, Category="Budget") int32 UploadMiB = 8;
	UPROPERTY(EditAnywhere, Category="Budget") int32 ResidentMiB = 512;
	UPROPERTY(EditAnywhere, Category="Tolerance") double MaxAgeMs = 16.67;
	UPROPERTY(EditAnywhere, Category="Tolerance") double ContactCm = 0.5;
	UPROPERTY(EditAnywhere, Category="Tolerance") double ContactDegrees = 1;
	UPROPERTY(EditAnywhere, Category="Tolerance") double SilhouettePx = 1;
	UPROPERTY(EditAnywhere, Category="Tolerance") double VelocityPx = 1;

	FEFResult Validate() const;
};

UCLASS(BlueprintType)
class EXTENDEDANIMATION_API UEAnimMotionProgram : public UDataAsset
{
	GENERATED_BODY()
public:
	static constexpr int32 CurrentVersion = 1;
	static constexpr int32 CapabilityVersion = 1;
	static constexpr int32 DeadlineVersion = 1;
	static constexpr int32 DeltaVersion = 1;
	UPROPERTY(VisibleAnywhere, Category="Compatibility") int32 Capabilities = CapabilityVersion;
	UPROPERTY(VisibleAnywhere, Category="Compatibility") int32 Deadlines = DeadlineVersion;
	UPROPERTY(VisibleAnywhere, Category="Compatibility") int32 LocalDelta = DeltaVersion;
	UPROPERTY(VisibleAnywhere, Category="Compatibility") int32 Version = CurrentVersion;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Binding") TObjectPtr<UEAnimMotionBank> Bank;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Binding") TObjectPtr<UEAnimQualityProfile> Quality;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Program") FName Entry;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Program", meta=(TitleProperty="Id")) TArray<FEAnimInput> Inputs;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Program", meta=(TitleProperty="Id")) TArray<FEAnimGroup> Groups;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Program", meta=(TitleProperty="Id")) TArray<FEAnimState> States;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Program", meta=(TitleProperty="Id")) TArray<FEAnimRule> Rules;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Program", meta=(TitleProperty="Id")) TArray<FEAnimLayer> Layers;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Program", meta=(TitleProperty="Id")) TArray<FEAnimMask> Masks;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Program", meta=(TitleProperty="Id")) TArray<FEAnimCue> Cues;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Providers", meta=(TitleProperty="Id")) TArray<FEAnimConstraint> Constraints;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Providers", meta=(TitleProperty="Id")) TArray<FEAnimSceneRole> Roles;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Providers", meta=(TitleProperty="Id")) TArray<FEAnimBody> Bodies;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Providers", meta=(TitleProperty="Id")) TArray<FEAnimChannel> Channels;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Providers", meta=(TitleProperty="Id")) TArray<FEAnimGarment> Garments;

	UFUNCTION(BlueprintPure, Category="Extended Animation") FEFResult Validate() const;
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool PopulateFromBank();
};

UENUM()
enum class EEAnimStudioTarget : uint8 { Current, Win64DX12, Win64Vulkan, Server };

UENUM()
enum class EEAnimStudioIntegration : uint8 { Foundation, PoseSearch, LiveLink, Sequencer };

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Extended Animation"))
class EXTENDEDANIMATION_API UEAnimSettings : public UEFDeveloperSettings
{
	GENERATED_BODY()
public:
	UPROPERTY(Config, EditAnywhere, Category="Playback", meta=(ClampMin="1")) int32 MaxQueuedRequests = 8;
	UPROPERTY(Config, EditAnywhere, Category="Playback", meta=(ClampMin="1")) int32 MaxInstances = 16384;
	UPROPERTY(Config, EditAnywhere, Category="Diagnostics", meta=(ClampMin="0")) int32 TraceCapacity = 128;
#if WITH_EDITORONLY_DATA
	/** Select the target for validation evidence without changing the running RHI. */
	UPROPERTY(Config, EditAnywhere, Category="Studio") EEAnimStudioTarget StudioTarget = EEAnimStudioTarget::Current;
	/** Dependency to inspect in the Studio. This does not enable optional plugins. */
	UPROPERTY(Config, EditAnywhere, Category="Studio") EEAnimStudioIntegration StudioIntegration = EEAnimStudioIntegration::Foundation;
	/** Assigned when the Studio creates a new program without its own profile. */
	UPROPERTY(Config, EditAnywhere, Category="Studio", meta=(Untracked)) TSoftObjectPtr<UEAnimQualityProfile> DefaultQualityProfile;
	UPROPERTY(Config, EditAnywhere, Category="Studio") bool bOpenDiagnosticsOnFailure = true;
#endif
};
