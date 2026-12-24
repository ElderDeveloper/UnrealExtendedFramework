// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Math/Float16Color.h"
#include "EAnimMotion.generated.h"

class UAnimSequence;
class UMaterialInterface;
class USkeletalMesh;

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimJoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Joint") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Joint") int32 Parent = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Joint") FTransform Rest = FTransform::Identity;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Joint") int32 Mirror = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Joint") bool bPrivate = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimRole
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Role") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Role") FName Joint;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Role") bool bRequired = true;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimSocket
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Socket") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Socket") FName Joint;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Socket") FTransform Offset = FTransform::Identity;
};

UCLASS(BlueprintType)
class EXTENDEDANIMATION_API UEAnimRigBinding : public UDataAsset
{
	GENERATED_BODY()
public:
#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category="Import") TSoftObjectPtr<USkeletalMesh> SourceMesh;
#endif
	UPROPERTY(VisibleAnywhere, Category="Rig") int32 SchemaVersion = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Rig", meta=(TitleProperty="Id")) TArray<FEAnimJoint> Joints;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Rig", meta=(TitleProperty="Id")) TArray<FEAnimRole> Roles;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Rig", meta=(TitleProperty="Id")) TArray<FEAnimSocket> Sockets;

	int32 FindJoint(FName Id) const;
	FName ResolveRole(FName Id) const;
	uint32 Signature() const;
	bool Validate(FString& Error) const;
	bool SocketTransform(FName Id, TConstArrayView<FTransform> Components, FTransform& Out) const;
};

UENUM(BlueprintType)
enum class EEAnimRootPolicy : uint8 { InPlace, Visual, Extract };

UENUM(BlueprintType)
enum class EEAnimMarkerKind : uint8 { Event, Sync, Contact };

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimMarker
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Marker") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Marker") double Time = 0.0;
	/** A negative end time denotes an impulse. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Marker") double End = -1.0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Marker") EEAnimMarkerKind Kind = EEAnimMarkerKind::Event;
};

/** Raw RGBA16F, one row per key. FFloat16Color is not a reflected type in 5.6. */
USTRUCT()
struct EXTENDEDANIMATION_API FEAnimPlane
{
	GENERATED_BODY()

	TArray<FFloat16Color> Texels;
	bool Serialize(FArchive& Ar);
	bool operator==(const FEAnimPlane& Other) const { return Texels == Other.Texels; }
	int32 Num() const { return Texels.Num(); }
	bool IsEmpty() const { return Texels.IsEmpty(); }
	const FFloat16Color& operator[](int32 Index) const { return Texels[Index]; }
	const FFloat16Color* GetData() const { return Texels.GetData(); }
};

template<> struct TStructOpsTypeTraits<FEAnimPlane> : TStructOpsTypeTraitsBase2<FEAnimPlane>
{
	enum { WithSerializer = true, WithIdenticalViaEquality = true };
};

struct FEAnimKeyAddress
{
	int32 Page = INDEX_NONE;
	int32 Row = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimTake
{
	GENERATED_BODY()

	static constexpr int32 LayoutVersion = 1;
	static constexpr uint8 Rotation = 1;
	static constexpr uint8 Translation = 2;
	static constexpr uint8 Scale = 4;
	static constexpr uint8 AllChannels = 7;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Take") FName Id;
#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category="Import") TSoftObjectPtr<UAnimSequence> Source;
	/** The source of the current payload. It differs from Source until the take is imported again. */
	UPROPERTY(VisibleAnywhere, Category="Import") FString BakedSource;
#endif
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Take") bool bLoop = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Take") EEAnimRootPolicy RootPolicy = EEAnimRootPolicy::InPlace;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Take", meta=(ClampMin="0")) double CropStart = 0.0;
	/** A negative end uses the full source. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Take") double CropEnd = -1.0;
	UPROPERTY(EditAnywhere, Category="Take", meta=(ClampMin="1", ClampMax="16384")) int32 RowsPerPage = 256;
	UPROPERTY(EditAnywhere, Category="Take") TArray<FName> RequiredRoles;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Take", meta=(TitleProperty="Id")) TArray<FEAnimMarker> Markers;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") double Duration = 0.0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") int32 KeyCount = 0;
	UPROPERTY(VisibleAnywhere, Category="Bake") int32 Intervals = 0;
	UPROPERTY(VisibleAnywhere, Category="Bake") bool bDuplicateEnd = false;
	UPROPERTY(VisibleAnywhere, Category="Bake") int32 Version = 0;
	UPROPERTY(VisibleAnywhere, Category="Bake") uint32 RigSignature = 0;
	UPROPERTY(VisibleAnywhere, Category="Bake") FString DerivedKey;
	UPROPERTY(VisibleAnywhere, Category="Bake") TArray<uint8> Presence;
	/** Local additive v1. An empty basis uses the binding rest pose. */
	UPROPERTY(EditAnywhere, Category="Take") TArray<FTransform> AdditiveBase;
	UPROPERTY() FEAnimPlane Rotations;
	UPROPERTY() FEAnimPlane Translations;
	UPROPERTY() FEAnimPlane Scales;
	UPROPERTY() TArray<FTransform> RootTravel;
	UPROPERTY() uint32 PayloadHash = 0;

	bool Keys(double Seconds, int32& A, int32& B, float& Alpha) const;
	bool Addresses(double Seconds, FEAnimKeyAddress& A, FEAnimKeyAddress& B, float& Alpha) const;
	bool Sample(const UEAnimRigBinding& Rig, double Seconds, TArray<FTransform>& Locals) const;
	bool SampleRoot(const UEAnimRigBinding& Rig, double Seconds, FTransform& Travel) const;
	bool Validate(const UEAnimRigBinding& Rig, FString& Error) const;
};

USTRUCT()
struct EXTENDEDANIMATION_API FEAnimVertex
{
	GENERATED_BODY()

	UPROPERTY() FVector3f Position = FVector3f::ZeroVector;
	UPROPERTY() FVector3f Normal = FVector3f::UpVector;
	UPROPERTY() FVector3f Tangent = FVector3f::ForwardVector;
	UPROPERTY() float TangentSign = 1.f;
	UPROPERTY() FVector2f UV = FVector2f::ZeroVector;
	UPROPERTY() FIntVector4 Joints = FIntVector4(0, 0, 0, 0);
	UPROPERTY() FVector4f Weights = FVector4f(1, 0, 0, 0);
	UPROPERTY() FIntVector4 Joints2 = FIntVector4(0, 0, 0, 0);
	UPROPERTY() FVector4f Weights2 = FVector4f(0, 0, 0, 0);
	UPROPERTY() FIntVector4 Joints3 = FIntVector4(0, 0, 0, 0);
	UPROPERTY() FVector4f Weights3 = FVector4f(0, 0, 0, 0);
	UPROPERTY() FVector3f Delta = FVector3f::ZeroVector;
	UPROPERTY() FVector3f NormalDelta = FVector3f::ZeroVector;
	UPROPERTY() FVector3f TangentDelta = FVector3f::ZeroVector;
	UPROPERTY() int32 SourceVertex = INDEX_NONE;

	static constexpr int32 MaxInfluences = 12;
	int32 GetJoint(int32 Index) const
	{
		checkSlow(Index >= 0 && Index < MaxInfluences);
		return (Index < 4 ? Joints : Index < 8 ? Joints2 : Joints3)[Index % 4];
	}
	float GetWeight(int32 Index) const
	{
		checkSlow(Index >= 0 && Index < MaxInfluences);
		return (Index < 4 ? Weights : Index < 8 ? Weights2 : Weights3)[Index % 4];
	}
	/** Normalize the complete nonzero set together. Reject overflow without changing the vertex. */
	bool SetSkinWeights(TConstArrayView<int32> MappedJoints, TConstArrayView<uint16> RawWeights);
};

USTRUCT()
struct EXTENDEDANIMATION_API FEAnimSection
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="Section") FName Id;
	UPROPERTY(VisibleAnywhere, Category="Section") int32 FirstIndex = 0;
	UPROPERTY(VisibleAnywhere, Category="Section") int32 NumTriangles = 0;
	UPROPERTY(EditAnywhere, Category="Section") bool bMirrored = false;
	UPROPERTY(EditAnywhere, Category="Section") TObjectPtr<UMaterialInterface> Material;
	UPROPERTY(VisibleAnywhere, Category="Section") TArray<int32> JointMap;
};

/** One client-side part per LOD. Never reference the source mesh from a cooked binding. */
UCLASS(BlueprintType)
class EXTENDEDANIMATION_API UEAnimPart : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category="Part") TObjectPtr<UEAnimRigBinding> Rig;
#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category="Import") TSoftObjectPtr<USkeletalMesh> SourceMesh;
#endif
	UPROPERTY(EditAnywhere, Category="Part", meta=(ClampMin="0")) int32 LOD = 0;
	UPROPERTY(EditAnywhere, Category="Part") FName Shape;
	UPROPERTY(VisibleAnywhere, Category="Part") uint32 RigSignature = 0;
	UPROPERTY(EditAnywhere, Category="Part", meta=(TitleProperty="Id")) TArray<FEAnimSection> Sections;
	UPROPERTY() TArray<FEAnimVertex> Vertices;
	UPROPERTY() TArray<int32> Indices;
	UPROPERTY() TArray<FMatrix44f> InverseBinds;

	virtual bool NeedsLoadForServer() const override { return false; }
	bool Validate(const UEAnimRigBinding& Binding, FString& Error) const;
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimPartSlot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Part") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Part") TSoftObjectPtr<UEAnimPart> Part;
};

UCLASS(BlueprintType)
class EXTENDEDANIMATION_API UEAnimMotionBank : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Bank") TObjectPtr<UEAnimRigBinding> Rig;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Bank", meta=(TitleProperty="Id")) TArray<FEAnimTake> Takes;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Bank", meta=(TitleProperty="Id")) TArray<FEAnimPartSlot> Parts;

	const FEAnimTake* FindTake(FName Id) const;
	bool Validate(const UEAnimRigBinding& Binding, FString& Error) const;
};

/** Bake-time choice only. Both modes use the same RGBA16F payload and decoder. */
enum class EEAnimRotationPacking : uint8
{
	Nearest,
	MinimizeAngularError
};

/** Stateless CPU reference, also used to produce authoritative queries without a renderer. */
struct EXTENDEDANIMATION_API FEAnimMotion
{
	/** Bake one parent-local key stream in key-major order. Every loop includes a matching endpoint. */
	static bool Bake(const UEAnimRigBinding& Rig, TConstArrayView<FTransform> Samples, TConstArrayView<uint8> Presence,
		double Duration, FEAnimTake& Take, FString& Error, const FString& Target = TEXT("RGBA16F"),
		EEAnimRotationPacking Packing = EEAnimRotationPacking::Nearest);
	static bool BuildComponentPose(const UEAnimRigBinding& Rig, TConstArrayView<FTransform> Locals, TArray<FTransform>& Components);
	static bool Compose(const UEAnimRigBinding& Rig, const FEAnimTake& Take, TConstArrayView<FTransform> Locals,
		TConstArrayView<float> Weights, float Weight, bool bAdditive, TArray<FTransform>& InOut);
	static bool MakeFixture(UEAnimRigBinding& Rig, UEAnimMotionBank& Bank, bool bCharacter, FString& Error,
		TArray<TArray<FTransform>>* OriginalSamples = nullptr);
	static bool MakeFixturePart(const UEAnimRigBinding& Rig, UEAnimPart& Part, FString& Error);
};
