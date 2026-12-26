// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/MeshComponent.h"
#include "EAnimSurfaceComponent.generated.h"

class UEAnimMotionBank;
class UEAnimPageSet;
class UEAnimPart;

/** Diagnostic sample. Epoch is the engine frame, revision is the accepted surface packet. */
struct EXTENDEDANIMATION_API FEAnimPassTrace
{
	uint64 Serial = 0;
	uint64 Epoch = 0, PreviousEpoch = 0;
	uint64 Revision = 0, PreviousRevision = 0;
	uint32 ViewKey = 0;
	FName Shader;
	bool bCapture = false, bCameraCut = false, bReadsPrevious = false, bVerified = false;
	int32 Instances = 0, Poses = 0, UploadBytes = 0;
	uint32 Triangles = 0;
	uint32 Vertices = 0;
	bool bIndirect = false;
	bool bGPUScene = false;
	uint32 SurfaceBytes = 0, WorkingBytes = 0;
};

struct EXTENDEDANIMATION_API FEAnimSurfaceStats
{
	uint64 Revision = 0;
	int32 Instances = 0, Poses = 0, PrivatePoses = 0, UploadBytes = 0;
	int32 PaletteBytes = 0, Vertices = 0, Triangles = 0, Bins = 0;
	int64 TextureBytes = 0;
	bool bPaged = false, bFallback = false, bReused = false;
	double PackMilliseconds = 0;
};

/** Opt-in exact-cell storage measurements. CPU fields are current array capacities.
 * Renderer peaks and cumulative packet charges survive rebinds of the same cell. */
struct EXTENDEDANIMATION_API FEAnimStorageStats
{
	uint64 CacheBytes = 0, StreamBytes = 0, TraceBytes = 0;
	uint64 Published = 0, Revision = 0;
	uint64 PeakProxyBytes = 0, PeakImmutableBytes = 0, PeakRetainedBytes = 0, PeakTransientBytes = 0;
	uint64 IssuedGPUBytes = 0, IssuedUploadBytes = 0, IssuedPacketBytes = 0;
	bool bUnsupported = false;
};

/** Current counts and cumulative fence completions in the shared world/page-set pool. */
struct EXTENDEDANIMATION_API FEAnimPageStats
{
	int64 ReservedBytes = 0;
	int32 Requested = 0, Loaded = 0, Uploading = 0, Resident = 0, Retiring = 0, Failed = 0;
	int32 ActiveReads = 0;
	uint64 Issued = 0, Uploaded = 0, Discarded = 0, Reads = 0, Released = 0;
	uint64 TicketConflicts = 0, PrematureReads = 0;
};

/** Clocks are absolute source seconds. The optional joint correction is in rig space, before placement. */
USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimSurfaceFrame
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Base;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double BaseSeconds = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Overlay;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double OverlaySeconds = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Weight = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bAdditive = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TArray<float> Mask;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 ContactJoint = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FVector ContactTarget = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float ContactWeight = 0;
	/** Rotate this joint and its descendants about the joint pivot. Exclusive with active contact and ComponentPose. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 RotationJoint = INDEX_NONE;
	/** Unit quaternion premultiplied onto the animated rig-space orientation, after both tracks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FQuat RotationDelta = FQuat::Identity;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") float Morph = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName MorphId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bResetHistory = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FTransform Placement;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") int32 InstanceId = 0;
	/** Optional authoritative component-space transforms in binding order. Bypasses sampling and contact. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TArray<FTransform> ComponentPose;
	/** Optional post-skin garment correction for a contiguous range of split vertices. */
	FName GarmentId;
	uint32 GarmentSignature = 0;
	int32 GarmentFirst = 0;
	int32 GarmentLOD = 0;
	TArray<FVector4f> Garment;
	TArray<FVector3f> GarmentNormals;
};

/** One culling cell. Parts and a bank are held until a complete replacement passes validation. */
UCLASS(ClassGroup=(Animation), meta=(BlueprintSpawnableComponent))
class EXTENDEDANIMATION_API UEAnimSurfaceComponent : public UMeshComponent
{
	GENERATED_BODY()

public:
	UEAnimSurfaceComponent();

	UFUNCTION(BlueprintCallable, Category="Extended Animation|Surface")
	bool Configure(UEAnimMotionBank* Bank, const TArray<UEAnimPart*>& Parts, FString& Error);

	/** Share a GPU page pool with other cells using this page set in the same world. */
	UFUNCTION(BlueprintCallable, Category="Extended Animation|Surface")
	bool ConfigurePaged(UEAnimPageSet* Pages, const TArray<UEAnimPart*>& Parts, int64 PageBudgetBytes, FString& Error);

	UFUNCTION(BlueprintPure, Category="Extended Animation|Surface")
	int32 ResidentPageCount() const;
	uint64 GetTeleportSerial() const { return TeleportSerial; }

	/** Set before proxy creation. Adds asynchronous diagnostic copies. Off during normal playback. */
	bool bTracePasses = false;
	/** Trace memory in addition to passes. Set together before registration. */
	bool bTraceResidency = false;
	FEAnimStorageStats ReadStorageStats() const;
	/** Opt into a single baked vertex animation texture. Set before Configure. */
	FName TexturePlaybackTake;
	/** Submit draw arguments using a per-view GPU indirect buffer. */
	bool bIndirect = false;
	/** Use UE GPU Scene instance culling for non-shadow cells without garments. */
	bool bGPUScene = false;
	/** Optional finished-vertex storage limit per component. Applied at proxy creation. Zero selects direct skinning. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation|Rendering", meta=(ClampMin="0", ClampMax="536870912"))
	int64 SurfaceCacheBudgetBytes = 0;
	/** Compact individual instances for each view in non-shadow cells without garments. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation|Rendering")
	bool bCullPerView = false;
	/** Return the retained suffix after the caller's cursor. A serial gap signals trace overflow. */
	void ReadPasses(TArray<FEAnimPassTrace>& Out, uint64 AfterSerial = 0) const;
	FEAnimSurfaceStats ReadSurfaceStats() const;
	FEAnimPageStats ReadPageStats() const;
	/** After the last submission, poll once a tick until the shared pool has retired its leases. */
	bool DrainPageReads(FString& Error);

	UFUNCTION(BlueprintCallable, Category="Extended Animation|Surface")
	bool SubmitFrame(const FEAnimSurfaceFrame& Frame, FString& Error);

	/** Each instance ID must be unique in the cell. Changing order or membership resets history. */
	UFUNCTION(BlueprintCallable, Category="Extended Animation|Surface")
	bool SubmitBatch(const TArray<FEAnimSurfaceFrame>& Frames, bool bShareExactPoses, FString& Error);

	UFUNCTION(BlueprintCallable, Category="Extended Animation|Surface")
	bool ConfigureExample(FString& Error);

	UFUNCTION(BlueprintCallable, Category="Extended Animation|Surface")
	void PlayExample(double TimeSeconds);

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual void OnUpdateTransform(EUpdateTransformFlags Flags, ETeleportType Teleport) override;
	virtual void SendRenderDynamicData_Concurrent() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	virtual int32 GetNumMaterials() const override;
	virtual void CollectPSOPrecacheData(const FPSOPrecacheParams& Params, FMaterialInterfacePSOPrecacheParamsList& OutParams) override;
	virtual UMaterialInterface* GetMaterial(int32 ElementIndex) const override;

private:
	bool ConfigureInternal(UEAnimMotionBank* Bank, const TArray<UEAnimPart*>& Parts, UEAnimPageSet* Pages, int64 Budget, FString& Error);
	UPROPERTY(Transient) TObjectPtr<UEAnimMotionBank> ActiveBank;
	UPROPERTY(Transient) TArray<TObjectPtr<UEAnimPart>> ActiveParts;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInterface>> SectionMaterials;
	TSharedPtr<struct FEAnimSurfaceCache> Cache;
	TSharedPtr<struct FEAnimTraceChannel, ESPMode::ThreadSafe> TraceChannel;
	uint64 Revision = 0;
	FBox CellBounds = FBox(FVector(-1), FVector(1));
	bool bPendingReset = true;
	uint64 TeleportSerial = 0;
};
