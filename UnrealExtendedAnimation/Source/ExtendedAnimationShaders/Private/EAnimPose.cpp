// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPose.h"
#include "DynamicRHI.h"
#include "GlobalShader.h"
#include "Misc/EngineVersionComparison.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "ShaderParameterStruct.h"
#include "PipelineStateCache.h"
#include "RenderingThread.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"

DECLARE_GPU_STAT(EAnimPoseSolve);
DECLARE_GPU_STAT(EAnimFinishSurface);

class FEAnimPoseCS final : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FEAnimPoseCS);
	SHADER_USE_PARAMETER_STRUCT(FEAnimPoseCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, EAnimJointCount)
		SHADER_PARAMETER(uint32, EAnimPoseCount)
		SHADER_PARAMETER(uint32, EAnimEpoch)
		SHADER_PARAMETER(uint32, EAnimRevision)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint2>, EAnimKeys)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, EAnimRest)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, EAnimInputs)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, EAnimOverrides)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, EAnimOut)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P)
	{
		return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5);
	}
};

IMPLEMENT_GLOBAL_SHADER(FEAnimPoseCS, "/Plugin/UnrealExtendedAnimation/Private/EAnimPose.usf", "MainCS", SF_Compute);

FRDGBufferRef EAnimRender::Solve(FRDGBuilder& Graph, FRDGBufferRef Rest, FRDGBufferRef Keys,
	const FFrame& Frame, uint32 Joints, uint64 Epoch)
{
	static_assert(sizeof(FFloat16Color) == sizeof(uint32) * 2);
	auto* Params = Graph.AllocParameters<FEAnimPoseCS::FParameters>();
	const uint32 Rows = Joints * Frame.PoseCount * 3;
	auto* Palette = Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FVector4f), Rows), TEXT("EAnim.Palette"));
	Params->EAnimJointCount = Joints;
	Params->EAnimPoseCount = Frame.PoseCount;
	Params->EAnimEpoch = uint32(Epoch & 0xffffffu);
	Params->EAnimRevision = uint32(Frame.Revision & 0xffffffu);
	Params->EAnimKeys = Graph.CreateSRV(Keys);
	Params->EAnimRest = Graph.CreateSRV(Rest);
	Params->EAnimInputs = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("EAnim.Poses"), Frame.Poses));
	Params->EAnimOverrides = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("EAnim.Private"), Frame.Overrides));
	Params->EAnimOut = Graph.CreateUAV(Palette);
	TShaderMapRef<FEAnimPoseCS> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
	RDG_EVENT_SCOPE_STAT(Graph, EAnimPoseSolve, "EAnim.Solve");
	FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("EAnim.SolveDispatch %llu (%d poses, %u joints)", Epoch, Frame.PoseCount, Joints),
		Shader, Params, FIntVector(FMath::DivideAndRoundUp(Frame.PoseCount, 64), 1, 1));
	return Palette;
}

class FEAnimFinishCS final : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FEAnimFinishCS);
	SHADER_USE_PARAMETER_STRUCT(FEAnimFinishCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, EAnimVertexCount)
		SHADER_PARAMETER(uint32, EAnimTotalVertices)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, EAnimGeometry)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, EAnimBind)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, EAnimCurrent)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, EAnimActors)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, EAnimFinished)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P)
	{
		return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5);
	}
};

IMPLEMENT_GLOBAL_SHADER(FEAnimFinishCS, "/Plugin/UnrealExtendedAnimation/Private/EAnimSurface.usf", "MainCS", SF_Compute);

void EAnimRender::RequestComputePipelines(bool bCache, bool bDuringLoad)
{
	// Uncooked editor sessions may skip automatic PSO precaching. Request only the
	// known global shaders during explicit loading. Leave ordinary proxy requests
	// and packaged games under the engine's configured policy.
	if (!GDynamicRHI || GUsingNullRHI || GMaxRHIFeatureLevel < ERHIFeatureLevel::SM5) return;
	const bool bAutomatic = PipelineStateCache::IsPSOPrecachingEnabled();
	const bool bExplicit = WITH_EDITOR && bDuringLoad && GRHISupportsPSOPrecaching && !bAutomatic;
	if (!bAutomatic && !bExplicit) return;
	ENQUEUE_RENDER_COMMAND(EAnimPrepareCompute)([bCache, bExplicit, bDuringLoad](FRHICommandListImmediate&)
	{
		auto* Shaders = GetGlobalShaderMap(GMaxRHIFeatureLevel);
		const auto Precache = [bExplicit](FRHIComputeShader* Shader, const TCHAR* Name)
		{
#if UE_VERSION_OLDER_THAN(5, 8, 0)
			PipelineStateCache::PrecacheComputePipelineState(Shader, Name, bExplicit);
#else
			FPSOPrecacheRequestParams Params;
			Params.ResourceName = Name;
			Params.bForcePrecache = bExplicit;
			PipelineStateCache::PrecacheComputePipelineState(FComputePipelineStateInitializer(Shader), Params);
#endif
		};
		TShaderMapRef<FEAnimPoseCS> PoseShader(Shaders);
		Precache(PoseShader.GetComputeShader(), TEXT("EAnim.Solve"));
		if (bCache)
		{
			TShaderMapRef<FEAnimFinishCS> SurfaceShader(Shaders);
			Precache(SurfaceShader.GetComputeShader(), TEXT("EAnim.FinishSurface"));
		}
		if (bDuringLoad)
		{
			UE_LOG(LogTemp, Display, TEXT("EAnim load requested solve=1 finish=%d explicit=%d"), int32(bCache), int32(bExplicit));
		}
	});
}

void EAnimRender::ReportComputePipelines(bool bCache)
{
	auto* Shaders = GetGlobalShaderMap(GMaxRHIFeatureLevel);
	TShaderMapRef<FEAnimPoseCS> PoseShader(Shaders);
	TShaderMapRef<FEAnimFinishCS> SurfaceShader(Shaders);
	const auto PoseState = PipelineStateCache::CheckPipelineStateInCache(PoseShader.GetComputeShader());
	const auto FinishState = bCache ? PipelineStateCache::CheckPipelineStateInCache(SurfaceShader.GetComputeShader())
		: EPSOPrecacheResult::Unknown;
	UE_LOG(LogTemp, Display, TEXT("EAnim first use solve=%s finish=%s"), LexToString(PoseState),
		bCache ? LexToString(FinishState) : TEXT("unused"));
}

FRDGBufferRef EAnimRender::FinishSurface(FRDGBuilder& Graph, FRDGBufferRef Geometry, FRDGBufferRef Bind,
	FRDGBufferRef Palette, FRDGBufferRef Actors, uint32 Vertices, uint32 Instances)
{
	const uint32 Total = Vertices * Instances;
	auto* Output = Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FVector4f), Total * 3u),
		TEXT("EAnim.FinishedSurface"));
	auto* Params = Graph.AllocParameters<FEAnimFinishCS::FParameters>();
	Params->EAnimVertexCount = Vertices;
	Params->EAnimTotalVertices = Total;
	Params->EAnimGeometry = Graph.CreateSRV(Geometry);
	Params->EAnimBind = Graph.CreateSRV(Bind);
	Params->EAnimCurrent = Graph.CreateSRV(Palette);
	Params->EAnimActors = Graph.CreateSRV(Actors);
	Params->EAnimFinished = Graph.CreateUAV(Output);
	TShaderMapRef<FEAnimFinishCS> Shader(GetGlobalShaderMap(GMaxRHIFeatureLevel));
	const uint32 Groups = FMath::DivideAndRoundUp(Total, 64u);
	RDG_EVENT_SCOPE_STAT(Graph, EAnimFinishSurface, "EAnim.FinishSurface");
	FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("EAnim.FinishDispatch (%u vertices)", Total), Shader, Params,
		FIntVector(FMath::Min(Groups, 65535u), FMath::DivideAndRoundUp(Groups, 65535u), 1));
	return Output;
}
