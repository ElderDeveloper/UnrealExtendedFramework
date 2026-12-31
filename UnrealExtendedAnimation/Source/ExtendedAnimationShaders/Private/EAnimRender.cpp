// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimRender.h"
#include "EAnimPose.h"
#include "Components/MeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "MeshDrawShaderBindings.h"
#include "MeshMaterialShader.h"
#include "MeshElementCollector.h"
#include "Misc/Crc.h"
#include "Misc/EngineVersionComparison.h"
#include "PrimitiveSceneProxy.h"
#include "RawIndexBuffer.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "GlobalRenderResources.h"
#include "InstanceDataSceneProxy.h"
#include "RenderUtils.h"
#include "RHIGPUReadback.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneViewExtension.h"
#include "VertexFactory.h"

class FEAnimVertexBuffer final : public FVertexBuffer
{
public:
	TArray<EAnimRender::FVertex> Vertices;

	virtual void InitRHI(FRHICommandListBase& RHICmdList) override
	{
		const uint32 Bytes = Vertices.Num() * sizeof(EAnimRender::FVertex);
		VertexBufferRHI = RHICmdList.CreateBuffer(FRHIBufferCreateDesc::CreateVertex(TEXT("EAnim.Surface"), Bytes)
			.AddUsage(EBufferUsageFlags::Static).SetInitialState(ERHIAccess::VertexOrIndexBuffer));
		void* Dest = RHICmdList.LockBuffer(VertexBufferRHI, 0, Bytes, RLM_WriteOnly);
		FMemory::Memcpy(Dest, Vertices.GetData(), Bytes);
		RHICmdList.UnlockBuffer(VertexBufferRHI);
	}
};

class FEAnimVertexFactory : public FVertexFactory
{
	DECLARE_VERTEX_FACTORY_TYPE(FEAnimVertexFactory);
public:
	FEAnimVertexFactory(ERHIFeatureLevel::Type Level, FEAnimVertexBuffer* InData)
		: FVertexFactory(Level), Data(InData) {}

	static bool ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& P)
	{
		return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5) &&
			(P.MaterialParameters.bIsSpecialEngineMaterial || P.MaterialParameters.bIsUsedWithSkeletalMesh);
	}

	// Keep the name of the palette SRV specific to the consuming pass. The VF binding
	// callback can then distinguish passes even when the cooked shader is frozen.
	static void ModifyCompilationEnvironment(const FVertexFactoryShaderPermutationParameters& P, FShaderCompilerEnvironment& Env)
	{
		const TCHAR* Path = P.ShaderType ? P.ShaderType->GetShaderFilename() : TEXT("");
		const int32 Pass = FCString::Stristr(Path, TEXT("BasePass")) ? 1 :
			FCString::Stristr(Path, TEXT("DepthOnly")) ? 2 :
			FCString::Stristr(Path, TEXT("Velocity")) ? 3 : 0;
		Env.SetDefine(TEXT("EANIM_RASTER_PASS"), Pass);
	}

	static void GetPSOPrecacheVertexFetchElements(EVertexInputStreamType, FVertexDeclarationElementList& Elements)
	{
		for (uint8 I = 0; I < 8; ++I)
			Elements.Emplace(0, I * sizeof(FVector4f), VET_Float4, I, sizeof(EAnimRender::FVertex), false);
	}

	virtual void InitRHI(FRHICommandListBase&) override
	{
		FVertexDeclarationElementList Elements;
		for (uint8 I = 0; I < 8; ++I)
		{
			Elements.Add(AccessStreamComponent(FVertexStreamComponent(
				Data, I * sizeof(FVector4f), sizeof(EAnimRender::FVertex), VET_Float4), I));
		}
#if UE_VERSION_OLDER_THAN(5, 9, 0)
		if (GetType()->SupportsPrimitiveIdStream())
			AddPrimitiveIdStreamElement(EVertexInputStreamType::Default, Elements, 13, 13);
#else
		if (GetType()->SupportsGPUScene(GetFeatureLevel()))
			AddPrimitiveIdStreamElement(EVertexInputStreamType::Default, Elements, 13);
#endif
		InitDeclaration(Elements);
	}

private:
	FEAnimVertexBuffer* Data;
};

// A separate factory keeps GPU Scene's primitive ID stream and shader contract
// out of explicit indirect and standard draws.
class FEAnimSceneFactory final : public FEAnimVertexFactory
{
	DECLARE_VERTEX_FACTORY_TYPE(FEAnimSceneFactory);
public:
	using FEAnimVertexFactory::FEAnimVertexFactory;
	static bool ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& P)
	{
#if UE_VERSION_OLDER_THAN(5, 9, 0)
		if (!UseGPUScene(P.Platform)) return false;
#endif
		return FEAnimVertexFactory::ShouldCompilePermutation(P);
	}
	static void ModifyCompilationEnvironment(const FVertexFactoryShaderPermutationParameters& P, FShaderCompilerEnvironment& Env)
	{
		FEAnimVertexFactory::ModifyCompilationEnvironment(P, Env);
		Env.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
	}
	static void GetPSOPrecacheVertexFetchElements(EVertexInputStreamType Type, FVertexDeclarationElementList& Elements)
	{
		FEAnimVertexFactory::GetPSOPrecacheVertexFetchElements(Type, Elements);
		Elements.Emplace(1, 0, VET_UInt, 13, sizeof(uint32), true);
	}
};

namespace EAnimRender
{
	using FBuffer = TRefCountPtr<FRDGPooledBuffer>;

	struct FSurface
	{
		FBuffer Palette;
		FBuffer Instances;
		int32 Count = 0;
		uint64 Epoch = MAX_uint64;
		uint64 Revision = 0;
		int32 Poses = 0, UploadBytes = 0;
		uint32 SurfaceBytes = 0, WorkingBytes = 0;
		TSharedPtr<const TArray<FVector4f>> ActorRows;
	};

	struct FViewRemap
	{
		FBuffer Current, Previous;
		int32 Count = 0;
	};

	struct FDrawData : public FOneFrameResource
	{
		FBuffer Binds;
		FBuffer Arguments;
		FTextureRHIRef Playback;
		uint32 Vertices = 0, Triangles = 0;
		bool bGPUScene = false;
		FSurface Current;
		FSurface Previous;
		FObserver Observe;
		uint32 ViewKey = 0;
		bool bCapture = false, bCameraCut = false;
	};

	static constexpr const TCHAR* PaletteNames[] =
	{
		TEXT("EAnimCurrent"), TEXT("EAnimBasePass"), TEXT("EAnimDepth"), TEXT("EAnimVelocity"),
		TEXT("EAnimShadow"), TEXT("EAnimVirtualShadow"), TEXT("EAnimPointShadow")
	};

	// Only observed draws need names. Reuse the shader binding order without
	// looking up each pass in the global name table on parallel draw workers.
	struct FTraceNames
	{
		FName Palette[UE_ARRAY_COUNT(PaletteNames)];
		FName GPU{TEXT("EAnimGPU")};
		FName View{TEXT("EAnimView")};

		FTraceNames()
		{
			for (SIZE_T I = 0; I < UE_ARRAY_COUNT(PaletteNames); ++I)
				Palette[I] = FName(PaletteNames[I]);
		}
	};

	static const FTraceNames& TraceNames()
	{
		static const FTraceNames Names;
		return Names;
	}
}

class FEAnimVFParameters final : public FVertexFactoryShaderParameters
{
	DECLARE_TYPE_LAYOUT(FEAnimVFParameters, NonVirtual);
public:
	void Bind(const FShaderParameterMap& Map)
	{
		Binds.Bind(Map, TEXT("EAnimBind"));
		Playback.Bind(Map, TEXT("EAnimPlayback"));
		PassIndex = 0;
		for (uint8 I = 1; I < UE_ARRAY_COUNT(EAnimRender::PaletteNames); ++I)
			if (Map.ContainsParameterAllocation(EAnimRender::PaletteNames[I])) PassIndex = I;
		Current.Bind(Map, EAnimRender::PaletteNames[PassIndex]);
		Previous.Bind(Map, TEXT("EAnimPrevious"));
		Actors.Bind(Map, TEXT("EAnimActors"));
		PreviousActors.Bind(Map, TEXT("EAnimPreviousActors"));
	}

	void GetElementShaderBindings(const FSceneInterface*, const FSceneView*, const FMeshMaterialShader*,
		EVertexInputStreamType, ERHIFeatureLevel::Type, const FVertexFactory*, const FMeshBatchElement& Element,
		FMeshDrawSingleShaderBindings& Bindings, FVertexInputStreamArray&) const
	{
		const auto& Draw = *static_cast<const EAnimRender::FDrawData*>(Element.UserData);
		Bindings.Add(Binds, Draw.Binds->GetSRV());
		Bindings.Add(Playback, Draw.Playback ? Draw.Playback.GetReference() : GBlackTexture->TextureRHI.GetReference());
		Bindings.Add(Current, Draw.Current.Palette->GetSRV());
		Bindings.Add(Previous, Draw.Previous.Palette->GetSRV());
		Bindings.Add(Actors, Draw.Current.Instances->GetSRV());
		Bindings.Add(PreviousActors, Draw.Previous.Instances->GetSRV());
		if (Draw.Observe && Current.IsBound())
		{
			EAnimRender::FPassEvent Event;
			Event.Shader = EAnimRender::TraceNames().Palette[PassIndex];
			Event.ViewKey = Draw.ViewKey;
			Event.bCapture = Draw.bCapture;
			Event.bCameraCut = Draw.bCameraCut;
			Event.bReadsPrevious = Previous.IsBound() && PreviousActors.IsBound();
			Event.Epoch = Draw.Current.Epoch;
			Event.PreviousEpoch = Draw.Previous.Epoch;
			Event.Revision = Draw.Current.Revision;
			Event.PreviousRevision = Draw.Previous.Revision;
			Event.Instances = Draw.Current.Count;
			Event.Poses = Draw.Current.Poses;
			Event.Triangles = Draw.Triangles * Draw.Current.Count;
			Event.Vertices = Draw.Vertices * Draw.Current.Count;
			Event.bIndirect = Element.IndirectArgsBuffer != nullptr;
			Event.bGPUScene = Draw.bGPUScene;
			Event.UploadBytes = Draw.Current.UploadBytes;
			Event.SurfaceBytes = Draw.Current.SurfaceBytes;
			Event.WorkingBytes = Draw.Current.WorkingBytes;
			(*Draw.Observe)(Event);
		}
	}

private:
	LAYOUT_FIELD(uint8, PassIndex);
	LAYOUT_FIELD(FShaderResourceParameter, Binds);
	LAYOUT_FIELD(FShaderResourceParameter, Playback);
	LAYOUT_FIELD(FShaderResourceParameter, Current);
	LAYOUT_FIELD(FShaderResourceParameter, Previous);
	LAYOUT_FIELD(FShaderResourceParameter, Actors);
	LAYOUT_FIELD(FShaderResourceParameter, PreviousActors);
};

IMPLEMENT_TYPE_LAYOUT(FEAnimVFParameters);
IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FEAnimVertexFactory, SF_Vertex, FEAnimVFParameters);
IMPLEMENT_VERTEX_FACTORY_TYPE(FEAnimVertexFactory, "/Plugin/UnrealExtendedAnimation/Private/EAnimVertexFactory.ush",
	EVertexFactoryFlags::UsedWithMaterials | EVertexFactoryFlags::SupportsDynamicLighting |
	EVertexFactoryFlags::SupportsPrecisePrevWorldPos | EVertexFactoryFlags::SupportsPSOPrecaching);
IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FEAnimSceneFactory, SF_Vertex, FEAnimVFParameters);
#if UE_VERSION_OLDER_THAN(5, 9, 0)
static constexpr auto EAnimSceneFlag = EVertexFactoryFlags::SupportsPrimitiveIdStream;
#else
static constexpr auto EAnimSceneFlag = EVertexFactoryFlags::SupportsGPUScene;
#endif
IMPLEMENT_VERTEX_FACTORY_TYPE(FEAnimSceneFactory, "/Plugin/UnrealExtendedAnimation/Private/EAnimVertexFactory.ush",
	EVertexFactoryFlags::UsedWithMaterials | EVertexFactoryFlags::SupportsDynamicLighting |
	EVertexFactoryFlags::SupportsPrecisePrevWorldPos | EVertexFactoryFlags::SupportsPSOPrecaching |
	EAnimSceneFlag);

namespace EAnimRender
{
	class FProxy;

	class FViewExtension final : public FSceneViewExtensionBase
	{
	public:
		explicit FViewExtension(const FAutoRegister& Auto) : FSceneViewExtensionBase(Auto) {}
		virtual void PreRenderViewFamily_RenderThread(FRDGBuilder& Graph, FSceneViewFamily& Family) override;

		// Only the render thread adds, reads and removes live proxies.
		TSet<FProxy*> Proxies;
	};

	static TSharedRef<FViewExtension, ESPMode::ThreadSafe> AcquireExtension()
	{
		check(IsInGameThread());
		static TWeakPtr<FViewExtension, ESPMode::ThreadSafe> Weak;
		auto Extension = Weak.Pin();
		if (!Extension)
		{
			Extension = FSceneViewExtensions::NewExtension<FViewExtension>();
			Weak = Extension;
		}
		return Extension.ToSharedRef();
	}

	struct FViewHistory
	{
		FSurface Last;
		FSurface Previous;
	};

	struct FPaletteProbe
	{
		FRHIGPUBufferReadback Copy{TEXT("EAnim.PaletteEpoch")};
		TAtomic<bool> bSubmitted{false};
		FPassEvent Event;
	};
	using FPaletteProbeRef = TSharedPtr<FPaletteProbe, ESPMode::ThreadSafe>;

	// A compatible rebind swaps the proxy but keeps each view's surface references.
	// The game thread holds only an opaque owner and cannot touch the map or buffers.
	struct FViewStore
	{
		TMap<uint32, FViewHistory> Views;
		// Material PSO completion and compatible part replacements can both rebuild
		// the proxy before its copies are ready. Keep those fences with the cell.
		TArray<FPaletteProbeRef> Probes;
		FPaletteProbeRef SpareProbe;
	};

	FViewStoreRef MakeViewStore()
	{
		return MakeShareable(new FViewStore(), [](FViewStore* Store)
		{
			if (IsInRenderingThread()) delete Store;
			else
			{
				ENQUEUE_RENDER_COMMAND(EAnimReleaseViews)([Store](FRHICommandListImmediate&) { delete Store; });
			}
		});
	}

	static void Expose(FRDGBuilder& Graph, const FBuffer& Buffer)
	{
		Graph.UseExternalAccessMode(Graph.RegisterExternalBuffer(Buffer), ERHIAccess::SRVGraphics);
	}

	int32 AssignSurfaceRows(FFrame& Frame, int32 Vertices, int64 Budget, int64 Retained)
	{
		if (!FitsCache(Budget, Retained, Vertices, 1)) return 0;
		const int32 Count = Frame.InstanceCount;
		TArray<int32> Representatives, Slots;
		// Garments append instance-owned rows. Private component overrides
		// reference another buffer. Keep the per-instance path for both.
		if (Count > 1 && Frame.Instances.Num() == 4 * Count && Frame.Overrides.IsEmpty())
		{
			const int32 Stride = Frame.Poses.Num() / Frame.PoseCount;
			const int32 Bytes = Stride * sizeof(FVector4f);
			auto Pose = [&](int32 I)
			{
				const int32 Index = int32(Frame.Instances[4 * I + 1].W) / (3 * Frame.JointCount);
				return Frame.Poses.GetData() + Index * Stride;
			};
			TMultiMap<uint32, int32> Buckets;
			Slots.Reserve(Count);
			for (int32 I = 0; I < Count; ++I)
			{
				const auto* Actor = Frame.Instances.GetData() + I * 4;
				const auto* Rows = Pose(I);
				// Include rotation, scale and morph. Only placement translation is
				// deferred to the draw. Hash collisions never establish equivalence.
				uint32 Key = FCrc::MemCrc32(Rows, Bytes);
				Key = FCrc::MemCrc32(Actor, sizeof(FVector4f), Key);
				Key = FCrc::MemCrc32(Actor + 2, sizeof(FVector4f), Key);
				int32 Slot = INDEX_NONE;
				for (auto It = Buckets.CreateConstKeyIterator(Key); It; ++It)
				{
					const int32 Other = Representatives[It.Value()];
					const auto* Prior = Frame.Instances.GetData() + Other * 4;
					if (!FMemory::Memcmp(Actor, Prior, sizeof(FVector4f)) &&
						!FMemory::Memcmp(Actor + 2, Prior + 2, sizeof(FVector4f)) &&
						!FMemory::Memcmp(Rows, Pose(Other), Bytes))
					{
						Slot = It.Value();
						break;
					}
				}
				if (Slot == INDEX_NONE)
				{
					Slot = Representatives.Add(I);
					Buckets.Add(Key, Slot);
				}
				Slots.Add(Slot);
			}
		}
		const bool bRelative = !Representatives.IsEmpty() && Representatives.Num() < Count;
		const int32 Surfaces = bRelative ? Representatives.Num() : Count;
		if (!FitsCache(Budget, Retained, Vertices, Surfaces)) return 0;
		for (int32 I = 0; I < Count; ++I)
		{
			auto& Range = Frame.Instances[4 * I + 3];
			// Empty garment ranges have X=Z=0. A positive X with Z=0 marks
			// relative positions. The first Surfaces rows map dispatch to actor.
			if (bRelative) Range.X = float(Representatives.IsValidIndex(I) ? Representatives[I] + 1 : 1);
			Range.W = float((bRelative ? Slots[I] : I) * Vertices + 1);
		}
		return Surfaces;
	}

	class FProxy final : public FPrimitiveSceneProxy
	{
	public:
		FProxy(UMeshComponent* Component, FMesh&& Mesh, FFrame&& Initial)
			: FPrimitiveSceneProxy(Component)
			, Extension(AcquireExtension())
			, Factory(GetScene().GetFeatureLevel(), &VertexBuffer)
#if UE_VERSION_OLDER_THAN(5, 8, 0)
			, Relevance(Component->GetMaterialRelevance(GetScene().GetFeatureLevel()))
#else
			, Relevance(Component->GetMaterialRelevance(GetScene().GetShaderPlatform()))
#endif
			, Sections(MoveTemp(Mesh.Sections))
			, Rest(MoveTemp(Mesh.Rest))
			, Keys(MoveTemp(Mesh.Keys))
			, BindColumns(MoveTemp(Mesh.InverseBinds))
			, Pending(MoveTemp(Initial))
			, Observe(MoveTemp(Mesh.Observe))
			, ObserveStorage(MoveTemp(Mesh.ObserveStorage))
			, ViewStore(MoveTemp(Mesh.ViewStore))
			, CacheBudget(Mesh.SurfaceCacheBudgetBytes)
			, TextureData(MoveTemp(Mesh.Texture))
			, TextureHeight(Mesh.TextureHeight)
			, bIndirect(Mesh.bIndirect)
		{
			VertexBuffer.Vertices = MoveTemp(Mesh.Vertices);
			if (!TextureHeight) RequestComputePipelines(CacheBudget > 0);
			IndexBuffer.SetIndices(Mesh.Indices, EIndexBufferStride::AutoDetect);
			for (int32 I = 0; I < Sections.Num(); ++I)
				Materials.Add(Component->GetMaterial(I)->GetRenderProxy());
			bAlwaysHasVelocity = true;
			bHasDeformableMesh = true;
			bSinglePassGDME = false;
			if (Mesh.bGPUScene && Pending.InstanceBounds.Num() == Pending.InstanceCount)
			{
				SceneFactory = MakeUnique<FEAnimSceneFactory>(GetScene().GetFeatureLevel(), &VertexBuffer);
				SceneInstances = MakeUnique<FInstanceSceneDataBuffers>();
				const FInstanceSceneDataBuffers::FAccessTag Tag(1);
				auto Write = SceneInstances->BeginWriteAccess(Tag);
				SceneInstances->SetPrimitiveLocalToWorld(Component->GetComponentTransform().ToMatrixWithScale(), Tag);
				Write.Flags.bHasPerInstanceLocalBounds = true;
				const FRenderTransform Transform = SceneInstances->ComputeInstanceToPrimitiveRelative(FMatrix44f::Identity, Tag);
				for (const FBox& Box : Pending.InstanceBounds)
				{
					Write.InstanceLocalBounds.Emplace(Box);
					Write.InstanceToPrimitiveRelative.Add(Transform);
				}
				SceneInstances->EndWriteAccess(Tag);
				SceneInstances->ValidateData();
				SetupInstanceSceneDataBuffers(SceneInstances.Get());
				EnableGPUSceneSupportFlags();
				bDoesMeshBatchesUseSceneInstanceCount = true;
			}
		}

		virtual void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override
		{
			VertexBuffer.InitResource(RHICmdList);
			IndexBuffer.InitResource(RHICmdList);
			if (SceneFactory) SceneFactory->InitResource(RHICmdList);
			else Factory.InitResource(RHICmdList);
			Extension->Proxies.Add(this);
		}

		virtual void DestroyRenderThreadResources() override
		{
			Extension->Proxies.Remove(this);
			if (SceneFactory) SceneFactory->ReleaseResource();
			else Factory.ReleaseResource();
			IndexBuffer.ReleaseResource();
			VertexBuffer.ReleaseResource();
		}

		void Stage(FFrame&& Frame)
		{
			Frame.bResetHistory |= Pending.bResetHistory;
			Pending = MoveTemp(Frame);
		}

		int64 RetainedBytes() const
		{
			int64 Bytes = 0;
			TSet<const FRDGPooledBuffer*> Seen;
			auto Count = [&](const FSurface& S)
			{
				if (!S.SurfaceBytes || !S.Palette || Seen.Contains(S.Palette.GetReference())) return;
				Seen.Add(S.Palette.GetReference());
				Bytes += S.SurfaceBytes;
			};
			Count(Current);
			for (const auto& Pair : ViewStore->Views)
			{
				Count(Pair.Value.Last);
				Count(Pair.Value.Previous);
			}
			return Bytes;
		}

		// Compact the two instance streams with the same indices. The palette or finished
		// surface address inside each row still identifies the original actor slot.
		void Compact(FRDGBuilder& Graph, const FSceneView& View, const FSurface& Previous)
		{
			if (SceneFactory || !Current.ActorRows || !Previous.ActorRows || Current.Count != Previous.Count ||
				Current.Count != Boxes.Num() || CastsDynamicShadow() || CastsStaticShadow()) return;
			TRACE_CPUPROFILER_EVENT_SCOPE(EAnim_Compact);
			Remaps.Remove(&View);
			TArray<int32> Visible;
			Visible.Reserve(Boxes.Num());
			for (int32 I = 0; I < Boxes.Num(); ++I)
			{
				const FBox World = Boxes[I].TransformBy(GetLocalToWorld());
				if (View.GetCullingFrustum().IntersectBox(World.GetCenter(), World.GetExtent())) Visible.Add(I);
			}
			if (Visible.Num() == Current.Count) return;
			auto& Map = Remaps.Add(&View);
			Map.Count = Visible.Num();
			if (Visible.IsEmpty()) return;
			auto Gather = [&](const FSurface& S)
			{
				TArray<FVector4f> Rows;
				Rows.Reserve(Visible.Num() * 4);
				for (int32 I : Visible) Rows.Append(S.ActorRows->GetData() + I * 4, 4);
				return ConvertToExternalAccessBuffer(Graph,
					CreateStructuredBuffer(Graph, TEXT("EAnim.ViewInstances"), MoveTemp(Rows)), ERHIAccess::SRVGraphics);
			};
			Map.Current = Gather(Current);
			Map.Previous = Current.ActorRows == Previous.ActorRows ? Map.Current : Gather(Previous);
		}

		void ReportStorage(FStorageSample& Sample, bool bNewProxy) const
		{
			Sample.Revision = Current.Revision;
			Sample.bSupported = !SceneFactory && !bIndirect && !Playback && !CacheBudget &&
				!Current.ActorRows && Boxes.IsEmpty() && RestBuffer && KeyBuffer && BindBuffer &&
				VertexBuffer.VertexBufferRHI && IndexBuffer.IndexBufferRHI;
			if (Sample.bSupported)
			{
				// Count aligned capacities, with the old view histories still retained. The
				// same surface may be referenced by many views (and by both epochs of a cut).
				TSet<const FRDGPooledBuffer*> Seen;
				auto Count = [&](const FBuffer& Buffer)
				{
					if (!Buffer || Seen.Contains(Buffer.GetReference())) return;
					Seen.Add(Buffer.GetReference());
					Sample.RetainedBytes += Buffer->GetAlignedSize();
				};
				Count(Current.Palette);
				Count(Current.Instances);
				Sample.IssuedBytes = Sample.RetainedBytes;
				for (const auto& Pair : ViewStore->Views)
				{
					Count(Pair.Value.Last.Palette);
					Count(Pair.Value.Last.Instances);
					Count(Pair.Value.Previous.Palette);
					Count(Pair.Value.Previous.Instances);
				}
				Sample.ImmutableBytes = uint64(VertexBuffer.VertexBufferRHI->GetSize()) + IndexBuffer.IndexBufferRHI->GetSize() +
					RestBuffer->GetAlignedSize() + KeyBuffer->GetAlignedSize() + BindBuffer->GetAlignedSize();
				if (bNewProxy)
				{
					Sample.IssuedBytes += Sample.ImmutableBytes;
					Sample.UploadBytes += Sample.ImmutableBytes;
				}
				Sample.ProxyBytes = GetMemoryFootprint() + IndexBuffer.GetAllocatedSize() +
					sizeof(FViewStore) + ViewStore->Probes.GetAllocatedSize() +
					(ViewStore->Probes.Num() + int32(ViewStore->SpareProbe.IsValid())) * sizeof(FPaletteProbe);
			}
			(*ObserveStorage)(Sample);
		}

		void Publish(FRDGBuilder& Graph, const FSceneViewFamily& Family)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(EAnim_Publish);
			auto& History = ViewStore->Views;
			auto& Probes = ViewStore->Probes;
			const uint64 Epoch = Family.FrameCounter;
			if (Current.Epoch != Epoch)
			{
				Remaps.Reset();
				DrawArguments.Reset();
			}
			if (Observe)
			{
				for (int32 I = Probes.Num() - 1; I >= 0; --I)
				{
					auto& Probe = *Probes[I];
					// A recycled readback can still report its previous fence before the
					// deferred pass has actually enqueued this epoch's copy.
					if (!Probe.bSubmitted.Load() || !Probe.Copy.IsReady()) continue;
					const auto* Rows = static_cast<const FVector4f*>(Probe.Copy.Lock(3 * sizeof(FVector4f)));
					Probe.Event.bVerified = Rows && Rows[1].W == float(Probe.Event.Epoch & 0xffffffu) &&
						Rows[2].W == float(Probe.Event.Revision & 0xffffffu);
					Probe.Copy.Unlock();
					(*Observe)(Probe.Event);
					if (!ViewStore->SpareProbe) ViewStore->SpareProbe = MoveTemp(Probes[I]);
					Probes.RemoveAtSwap(I, EAllowShrinking::No);
				}
			}
			const bool bNewProxy = !BindBuffer;
			if (bNewProxy)
			{
				BindBuffer = Graph.ConvertToExternalBuffer(
					CreateStructuredBuffer(Graph, TEXT("EAnim.InverseBinds"), MoveTemp(BindColumns)));
			}

			if (TextureHeight && !Playback)
			{
				const int32 Width = TextureData.Num() / TextureHeight;
				auto& Cmd = FRHICommandListExecutor::GetImmediateCommandList();
				Playback = Cmd.CreateTexture(FRHITextureCreateDesc::Create2D(TEXT("EAnim.VertexPlayback"),
					Width, TextureHeight, PF_A32B32G32R32F).SetFlags(TexCreate_ShaderResource)
					.SetInitialState(ERHIAccess::CopyDest));
				Cmd.UpdateTexture2D(Playback, 0, FUpdateTextureRegion2D(0, 0, 0, 0, Width, TextureHeight),
					Width * sizeof(FVector4f), reinterpret_cast<const uint8*>(TextureData.GetData()));
				Cmd.Transition(FRHITransitionInfo(Playback, ERHIAccess::CopyDest, ERHIAccess::SRVGraphics));
				TextureData.Empty();
			}
			if ((!Current.Palette || Current.Epoch != Epoch) && Pending.InstanceCount)
			{
				if (!Playback && !RestBuffer)
				{
					if (Observe) ReportComputePipelines(CacheBudget > 0);
					RestBuffer = Graph.ConvertToExternalBuffer(CreateStructuredBuffer(Graph, TEXT("EAnim.Rest"), MoveTemp(Rest)));
					KeyBuffer = Graph.ConvertToExternalBuffer(CreateStructuredBuffer(Graph, TEXT("EAnim.Keys"), MoveTemp(Keys)));
				}
				FStorageSample Storage;
				if (ObserveStorage)
				{
					Storage.PacketBytes = sizeof(FFrame) + Pending.Poses.GetAllocatedSize() +
						Pending.Instances.GetAllocatedSize() + Pending.Overrides.GetAllocatedSize();
					Storage.UploadBytes = Pending.UploadBytes();
					// Pose and override input buffers are graph-local. Charge their full
					// payloads plus readback, even if the graph aliases their storage.
					Storage.TransientBytes = (Pending.Poses.Num() + Pending.Overrides.Num() + 3ull) * sizeof(FVector4f);
				}
				const uint32 Joints = Pending.JointCount;
				FRDGBufferRef Palette = nullptr;
				if (!Playback)
				{
					FRDGBufferRef ActiveKeys = Pending.Pages ? AssembleAtlas(Graph, Pending.Pages) : Graph.RegisterExternalBuffer(KeyBuffer);
					if (ObserveStorage && Pending.Pages) Storage.TransientBytes += ActiveKeys->GetSize();
					Palette = Solve(Graph, Graph.RegisterExternalBuffer(RestBuffer), ActiveKeys, Pending, Joints, Epoch);
				}
				Current.Revision = Pending.Revision;
				Current.Poses = Pending.PoseCount;
				Current.UploadBytes = Pending.UploadBytes();
				const int32 Vertices = VertexBuffer.Vertices.Num();
				const int64 Held = CacheBudget > 0 ? RetainedBytes() : 0;
				const int32 SurfaceCount = Playback ? 0 : AssignSurfaceRows(Pending, Vertices, CacheBudget, Held);
				const bool bFinish = SurfaceCount > 0;
				if (bFinish)
				{
					if (!GeometryBuffer)
					{
						const auto& Stream = VertexBuffer.Vertices;
						GeometryBuffer = Graph.ConvertToExternalBuffer(CreateStructuredBuffer(Graph, TEXT("EAnim.CacheGeometry"),
							sizeof(FVector4f), Stream.Num() * 8u, Stream.GetData(), Stream.Num() * sizeof(FVertex)));
					}
				}
				Current.SurfaceBytes = uint32(SurfaceBytes(Vertices, SurfaceCount));
				Current.WorkingBytes = uint32(Held + Current.SurfaceBytes + (GeometryBuffer ? Vertices * sizeof(FVertex) : 0));
				Boxes = MoveTemp(Pending.InstanceBounds);
				Current.ActorRows.Reset();
				FRDGBufferRef Actors;
				if (!Boxes.IsEmpty() && !SceneFactory)
				{
					Current.ActorRows = MakeShared<TArray<FVector4f>>(MoveTemp(Pending.Instances));
					Actors = CreateStructuredBuffer(Graph, TEXT("EAnim.Instances"), *Current.ActorRows);
				}
				else Actors = CreateStructuredBuffer(Graph, TEXT("EAnim.Instances"), MoveTemp(Pending.Instances));
				if (bFinish)
				{
					Palette = FinishSurface(Graph, Graph.RegisterExternalBuffer(GeometryBuffer),
						Graph.RegisterExternalBuffer(BindBuffer), Palette, Actors, Vertices, SurfaceCount);
				}
				if (Observe && !Playback && Probes.Num() < 12)
				{
					auto Probe = MoveTemp(ViewStore->SpareProbe);
					if (!Probe) Probe = MakeShared<FPaletteProbe, ESPMode::ThreadSafe>();
					Probe->bSubmitted.Store(false);
					Probe->Event = FPassEvent();
					Probe->Event.Shader = TraceNames().GPU;
					Probe->Event.Epoch = Epoch;
					Probe->Event.Revision = Current.Revision;
					Probe->Event.Poses = Current.Poses;
					Probe->Event.Instances = Pending.InstanceCount;
					Probes.Add(Probe);
					AddReadbackBufferPass(Graph, RDG_EVENT_NAME("EAnim.PaletteEpoch"), Palette,
						[Probe, Palette](FRHICommandList& Cmd)
					{
						Probe->Copy.EnqueueCopy(Cmd, Palette->GetRHI(), 3 * sizeof(FVector4f));
						Probe->bSubmitted.Store(true);
					});
				}
				Current.Palette = Playback ? BindBuffer : ConvertToExternalAccessBuffer(Graph, Palette, ERHIAccess::SRVGraphics);
				Current.Count = Pending.InstanceCount;
				Current.Instances = ConvertToExternalAccessBuffer(Graph, Actors, ERHIAccess::SRVGraphics);
				if (ObserveStorage) ReportStorage(Storage, bNewProxy);
				if (Pending.bResetHistory) History.Reset();
				Pending = FFrame();
			}
			else
			{
				Expose(Graph, Current.Palette);
				Expose(Graph, Current.Instances);
			}
			Expose(Graph, BindBuffer);
			Current.Epoch = Epoch;

			// A capture can precede the main view. Never rotate the palette twice or borrow
			// another camera's previous pose. Expire idle views to bound retained storage.
			for (auto It = History.CreateIterator(); It; ++It)
			{
				if (Epoch - It.Value().Last.Epoch > 8) It.RemoveCurrent();
			}
			for (const FSceneView* View : Family.Views)
			{
				if (Observe)
				{
					FPassEvent Event;
					Event.Shader = TraceNames().View;
					Event.ViewKey = View->State ? View->GetViewKey() : 0;
					Event.bCapture = View->bIsSceneCapture;
					Event.bCameraCut = View->bCameraCut;
					Event.Epoch = Epoch;
					Event.Revision = Current.Revision;
					Event.Instances = Current.Count;
					Event.Poses = Current.Poses;
					Event.SurfaceBytes = Current.SurfaceBytes;
					Event.WorkingBytes = Current.WorkingBytes;
					(*Observe)(Event);
				}
				if (!View->State)
				{
					Compact(Graph, *View, Current);
					continue;
				}
				FViewHistory& H = History.FindOrAdd(View->GetViewKey());
				if (H.Last.Epoch != Epoch)
				{
					H.Previous = !View->bCameraCut && H.Last.Palette ? H.Last : Current;
					H.Last = Current;
				}
				if (H.Previous.Palette != Current.Palette)
				{
					Expose(Graph, H.Previous.Palette);
					Expose(Graph, H.Previous.Instances);
				}
				Compact(Graph, *View, View->bCameraCut ? Current : H.Previous);
			}
			if (bIndirect)
			{
				for (const FSceneView* View : Family.Views)
				{
					const auto* Map = Remaps.Find(View);
					const int32 N = Map ? Map->Count : Current.Count;
					if (!N) continue;
					TArray<FRHIDrawIndexedIndirectParameters> Args;
					for (const auto& Section : Sections)
						Args.Add({Section.NumTriangles * 3, uint32(N), Section.FirstIndex, 0, 0});
					auto* Buffer = Graph.CreateBuffer(FRDGBufferDesc::CreateIndirectDesc<FRHIDrawIndexedIndirectParameters>(Args.Num()),
						TEXT("EAnim.ViewArguments"));
					Graph.QueueBufferUpload(Buffer, Args.GetData(), Args.Num() * sizeof(FRHIDrawIndexedIndirectParameters),
						ERDGInitialDataFlags::None);
					DrawArguments.Add(View, ConvertToExternalAccessBuffer(Graph, Buffer, ERHIAccess::IndirectArgs));
				}
			}
		}

		virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			FPrimitiveViewRelevance R;
			R.bDrawRelevance = IsShown(View);
			R.bShadowRelevance = IsShadowCast(View);
			R.bDynamicRelevance = true;
			R.bRenderInMainPass = ShouldRenderInMainPass();
			R.bRenderInDepthPass = ShouldRenderInDepthPass();
			R.bRenderCustomDepth = ShouldRenderCustomDepth();
			R.bEditorPrimitiveRelevance = UseEditorCompositing(View);
			Relevance.SetPrimitiveViewRelevance(R);
			R.bVelocityRelevance = DrawsVelocity() && R.bRenderInMainPass && (R.bOpaque || R.bMasked);
			return R;
		}

		virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& Family,
			uint32 VisibilityMask, FMeshElementCollector& Collector) const override
		{
			if (!Current.Palette || Current.Epoch != Family.FrameCounter) return;
			for (int32 V = 0; V < Views.Num(); ++V)
			{
				if ((VisibilityMask & (1u << V)) == 0) continue;
				const FViewHistory* H = Views[V]->State ? ViewStore->Views.Find(Views[V]->GetViewKey()) : nullptr;
				FDrawData& Draw = Collector.AllocateOneFrameResource<FDrawData>();
				Draw.Binds = BindBuffer;
				Draw.Current = Current;
				Draw.Previous = H && !Views[V]->bCameraCut ? H->Previous : Current;
				if (const auto* Map = Remaps.Find(Views[V]))
				{
					if (Map->Count == 0) continue;
					Draw.Current.Instances = Map->Current;
					Draw.Previous.Instances = Map->Previous;
					Draw.Current.Count = Draw.Previous.Count = Map->Count;
					Draw.Current.UploadBytes += Map->Count * 4 * sizeof(FVector4f) *
						(Map->Current == Map->Previous ? 1 : 2);
				}
				Draw.Observe = Observe;
				Draw.ViewKey = Views[V]->State ? Views[V]->GetViewKey() : 0;
				Draw.bCapture = Views[V]->bIsSceneCapture;
				Draw.bCameraCut = Views[V]->bCameraCut;
				for (int32 I = 0; I < Sections.Num(); ++I)
				{
					const FSection& Section = Sections[I];
					FMeshBatch& Batch = Collector.AllocateMesh();
					Batch.VertexFactory = SceneFactory ? SceneFactory.Get() : &Factory;
					Batch.MaterialRenderProxy = Materials[I];
					Batch.ReverseCulling = IsLocalToWorldDeterminantNegative() != Section.bMirrored;
					Batch.Type = PT_TriangleList;
					Batch.DepthPriorityGroup = SDPG_World;
					Batch.CastShadow = true;
					Batch.bCanApplyViewModeOverrides = true;
					FMeshBatchElement& Element = Batch.Elements[0];
					Element.IndexBuffer = &IndexBuffer;
					Element.FirstIndex = Section.FirstIndex;
					Element.NumPrimitives = Section.NumTriangles;
					Element.MinVertexIndex = 0;
					Element.MaxVertexIndex = VertexBuffer.Vertices.Num() - 1;
					Element.NumInstances = Draw.Current.Count;
					if (SceneFactory)
					{
						Element.bForceInstanceCulling = true;
						Element.bFetchInstanceCountFromScene = true;
					}
					else Element.PrimitiveUniformBuffer = GetUniformBuffer();
					auto& Binding = Collector.AllocateOneFrameResource<FDrawData>();
					Binding.Current = Draw.Current;
					Binding.Previous = Draw.Previous.Revision < Section.HistorySince ? Draw.Current : Draw.Previous;
					Binding.Binds = BindBuffer;
					Binding.Playback = Playback;
					Binding.Vertices = Section.NumVertices;
					Binding.bGPUScene = SceneFactory.IsValid();
					Binding.Triangles = Section.NumTriangles;
					Binding.Observe = Observe;
					Binding.ViewKey = Draw.ViewKey;
					Binding.bCapture = Draw.bCapture;
					Binding.bCameraCut = Draw.bCameraCut;
					Element.UserData = &Binding;
					if (const auto* Arguments = DrawArguments.Find(Views[V]))
					{
						Binding.Arguments = *Arguments;
						Element.NumPrimitives = 0;
						Element.IndirectArgsBuffer = Binding.Arguments->GetRHI();
						Element.IndirectArgsOffset = I * sizeof(FRHIDrawIndexedIndirectParameters);
					}
					Collector.AddMesh(V, Batch);
				}
			}
		}

		virtual SIZE_T GetTypeHash() const override
		{
			static uint8 TypeId;
			return reinterpret_cast<SIZE_T>(&TypeId);
		}

		virtual uint32 GetMemoryFootprint() const override
		{
			return sizeof(*this) + GetAllocatedSize() + VertexBuffer.Vertices.GetAllocatedSize() +
				Sections.GetAllocatedSize() + Materials.GetAllocatedSize() + ViewStore->Views.GetAllocatedSize() +
				Rest.GetAllocatedSize() + Keys.GetAllocatedSize() + BindColumns.GetAllocatedSize() +
				Pending.Instances.GetAllocatedSize() + Pending.Poses.GetAllocatedSize() + Pending.Overrides.GetAllocatedSize();
		}

	private:
		TSharedRef<FViewExtension, ESPMode::ThreadSafe> Extension;
		FEAnimVertexBuffer VertexBuffer;
		FRawStaticIndexBuffer IndexBuffer;
		FEAnimVertexFactory Factory;
		TUniquePtr<FEAnimSceneFactory> SceneFactory;
		TUniquePtr<FInstanceSceneDataBuffers> SceneInstances;
		FMaterialRelevance Relevance;
		TArray<const FMaterialRenderProxy*> Materials;
		TArray<FSection> Sections;
		TArray<FVector4f> Rest;
		TArray<FFloat16Color> Keys;
		TArray<FVector4f> BindColumns;
		FBuffer RestBuffer, KeyBuffer, BindBuffer;
		FFrame Pending;
		FObserver Observe;
		FStorageObserver ObserveStorage;
		FSurface Current;
		FViewStoreRef ViewStore;
		int64 CacheBudget;
		TArray<FVector4f> TextureData;
		int32 TextureHeight;
		FTextureRHIRef Playback;
		bool bIndirect;
		TMap<const FSceneView*, FBuffer> DrawArguments;
		FBuffer GeometryBuffer;
		TArray<FBox> Boxes;
		TMap<const FSceneView*, FViewRemap> Remaps;
	};

	void FViewExtension::PreRenderViewFamily_RenderThread(FRDGBuilder& Graph, FSceneViewFamily& Family)
	{
		for (FProxy* Proxy : Proxies)
		{
			if (&Proxy->GetScene() != Family.Scene) continue;
			// Every caster remains eligible even when its cell lies outside all camera frusta.
			// A later family in this epoch can still request an untouched non-caster.
			if (!Proxy->CastsDynamicShadow() && !Proxy->CastsStaticShadow())
			{
				const FBoxSphereBounds& Bounds = Proxy->GetBounds();
				bool bDemand = false;
				for (const FSceneView* View : Family.Views)
				{
					if (View->GetCullingFrustum().IntersectBox(Bounds.Origin, Bounds.BoxExtent))
					{
						bDemand = true;
						break;
					}
				}
				if (!bDemand) continue;
			}
			Proxy->Publish(Graph, Family);
		}
	}

	const FVertexFactoryType* GetSurfaceFactoryType(bool bGPUScene)
	{
		return bGPUScene ? &FEAnimSceneFactory::StaticType : &FEAnimVertexFactory::StaticType;
	}

	FPrimitiveSceneProxy* CreateProxy(UMeshComponent* Component, FMesh&& Mesh, FFrame&& Initial)
	{
		return new FProxy(Component, MoveTemp(Mesh), MoveTemp(Initial));
	}

	void QueueFrame(FPrimitiveSceneProxy* Proxy, FFrame&& Frame)
	{
		ENQUEUE_RENDER_COMMAND(EAnimFrame)([Proxy, Snapshot = MoveTemp(Frame)](FRHICommandListImmediate&) mutable
		{
			static_cast<FProxy*>(Proxy)->Stage(MoveTemp(Snapshot));
		});
	}
}
