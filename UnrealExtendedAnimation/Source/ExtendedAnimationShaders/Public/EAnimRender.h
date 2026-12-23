// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/Float16Color.h"
#include "EAnimPagesGPU.h"

class UMeshComponent;
class FPrimitiveSceneProxy;
class FAutomationTestBase;
class FVertexFactoryType;

// Immutable snapshots. Nothing on the render thread references a bank, asset or gameplay handle.
namespace EAnimRender
{
	struct FVertex
	{
		FVector4f PositionAndBindOffset;
		FVector4f TangentAndSign;
		FVector4f NormalAndU;
		FVector4f DeltaAndV;
		FVector4f NormalDelta;
		FVector4f TangentDelta;
		FVector4f Joints;
		FVector4f Weights;
	};
	static_assert(sizeof(FVertex) == sizeof(FVector4f) * 8);

	// The cache owns an auxiliary bind stream and three rows per finished vertex.
	// Addresses in the packet are exact one-based floats. Admission is all or nothing.
	inline int64 SurfaceBytes(int32 Vertices, int32 Instances)
	{
		return 3LL * sizeof(FVector4f) * Vertices * Instances;
	}

	inline bool FitsCache(int64 Budget, int64 Retained, int32 Vertices, int32 Instances)
	{
		return Budget > 0 && Vertices > 0 && Instances > 0 && int64(Vertices) * Instances <= (1 << 24) &&
			Retained + int64(sizeof(FVertex)) * Vertices + SurfaceBytes(Vertices, Instances) <= Budget;
	}

	struct FSection
	{
		uint32 FirstIndex;
		uint32 NumTriangles;
		bool bMirrored;
		uint64 HistorySince = 0;
		uint32 NumVertices = 0;
	};

	struct FPassEvent
	{
		uint64 Epoch = 0, PreviousEpoch = 0, Revision = 0, PreviousRevision = 0;
		uint32 ViewKey = 0, Triangles = 0;
		uint32 Vertices = 0;
		bool bIndirect = false;
		bool bGPUScene = false;
		FName Shader;
		bool bCapture = false, bCameraCut = false, bReadsPrevious = false, bVerified = false;
		int32 Instances = 0, Poses = 0, UploadBytes = 0;
		uint32 SurfaceBytes = 0, WorkingBytes = 0;
	};
	using FObserver = TSharedPtr<TFunction<void(const FPassEvent&)>, ESPMode::ThreadSafe>;
	struct FViewStore;
	using FViewStoreRef = TSharedPtr<FViewStore, ESPMode::ThreadSafe>;
	EXTENDEDANIMATIONSHADERS_API FViewStoreRef MakeViewStore();
	// A caller with a loading phase can queue the pipelines before any scene proxy exists.
	// bDuringLoad also requests individual compute PSOs on supported editor RHIs.
	EXTENDEDANIMATIONSHADERS_API void RequestComputePipelines(bool bCache, bool bDuringLoad = false);

	// Single-cell diagnostic. Published once per packet, including initial/rebound proxies.
	// GPU bytes count buffer capacities, excluding shared renderer infrastructure.
	struct FStorageSample
	{
		uint64 Revision = 0;
		uint64 ProxyBytes = 0, PacketBytes = 0, UploadBytes = 0;
		uint64 ImmutableBytes = 0, RetainedBytes = 0, IssuedBytes = 0;
		uint64 TransientBytes = 0;
		bool bSupported = false;
	};
	using FStorageObserver = TSharedPtr<TFunction<void(const FStorageSample&)>, ESPMode::ThreadSafe>;

	struct FMesh
	{
		FObserver Observe;
		FViewStoreRef ViewStore;
		FStorageObserver ObserveStorage;
		bool bIndirect = false;
		bool bGPUScene = false;
		TArray<FVector4f> Texture;
		int32 TextureHeight = 0;
		int64 SurfaceCacheBudgetBytes = 0;
		TArray<FVertex> Vertices;
		TArray<uint32> Indices;
		TArray<FSection> Sections;
		// Each part stores three columns per joint then optional joint/weight row pairs.
		// NormalDelta.W addresses the first pair, TangentDelta.W counts pairs (0..2).
		TArray<FVector4f> InverseBinds;
		TArray<FVector4f> Rest; // (rotation, translation + parent index, scale)
		TArray<FFloat16Color> Keys; // samples in joint order, (rotation, offset + channel bits, scale)
	};

	struct FFrame
	{
		// A unique pose holds two (key A, key B, fraction, weight) rows, a contact target
		// and a joint mask. Key addresses refer to texels in Keys, not physical pages.
		TArray<FVector4f> Poses;
		TArray<FVector4f> Instances; // rotation, translation + palette row, scale + morph, garment range
		TArray<FBox> InstanceBounds; // optional, only for cells without casters
		int32 InstanceCount = 0;
		TArray<FVector4f> Overrides; // solved private component transforms
		FGroupRef Pages;
		int32 PoseCount = 0;
		uint32 JointCount = 0;
		bool bResetHistory = false;
		uint64 Revision = 0;

		int32 UploadBytes() const
		{
			return sizeof(FVector4f) * (Poses.Num() + Instances.Num() + Overrides.Num());
		}
	};

	// Assign cache rows in the render packet only, after solving every requested pose.
	// Return zero without changing the packet when the complete result cannot fit.
	EXTENDEDANIMATIONSHADERS_API int32 AssignSurfaceRows(FFrame& Frame, int32 Vertices, int64 Budget, int64 Retained);
	EXTENDEDANIMATIONSHADERS_API FPrimitiveSceneProxy* CreateProxy(UMeshComponent* Component, FMesh&& Mesh, FFrame&& Initial);
	EXTENDEDANIMATIONSHADERS_API const FVertexFactoryType* GetSurfaceFactoryType(bool bGPUScene = false);
	EXTENDEDANIMATIONSHADERS_API void QueueFrame(FPrimitiveSceneProxy* Proxy, FFrame&& Frame);
#if WITH_DEV_AUTOMATION_TESTS
	EXTENDEDANIMATIONSHADERS_API void EnqueuePoseCheck(FAutomationTestBase& Test, FMesh&& Mesh, FFrame&& Frame,
		TArray<FTransform>&& Expected);
	EXTENDEDANIMATIONSHADERS_API void EnqueueSurfaceCheck(FAutomationTestBase& Test, FMesh&& Mesh, FFrame&& Frame,
		TArray<FVector4f>&& Expected);
#endif
}
