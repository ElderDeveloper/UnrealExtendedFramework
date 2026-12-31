// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimStudioFloor.h"

#if WITH_EDITOR
#include "GlobalShader.h"
#include "Misc/EngineVersionComparison.h"
#include "RenderGraphBuilder.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "ScreenPass.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "ShaderParameterStruct.h"

class FEAnimStudioFloorPS final : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FEAnimStudioFloorPS);
	SHADER_USE_PARAMETER_STRUCT(FEAnimStudioFloorPS, FGlobalShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, StageColor)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, StageDepth)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, StageNormals)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, StageSurface)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, StageAlbedo)
		SHADER_PARAMETER(uint32, StageStylized)
		SHADER_PARAMETER(uint32, StageNumLights)
		SHADER_PARAMETER_ARRAY(FVector4f, StageLights, [8])
		SHADER_PARAMETER(FVector4f, StageRect)
		SHADER_PARAMETER(FVector4f, StageOffsets)
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER(FMatrix44f, StageClipToWorld)
		SHADER_PARAMETER(FVector3f, StageEye)
		SHADER_PARAMETER(uint32, StageShowFloor)
		SHADER_PARAMETER(uint32, StageNumContacts)
		SHADER_PARAMETER_ARRAY(FVector4f, StageContacts, [8])
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform,ERHIFeatureLevel::SM5);
	}
};

IMPLEMENT_GLOBAL_SHADER(FEAnimStudioFloorPS, "/Plugin/UnrealExtendedAnimation/Private/EAnimStudioFloor.usf", "MainPS", SF_Pixel);

namespace EAnimStudioFloor
{
	// The renderer owns the extension through the preview family. Keep only a
	// snapshot here. Never access preview UObjects or Slate on the render thread.
	class FStageView final : public ISceneViewExtension
	{
	public:
		explicit FStageView(const FEAnimStudioFloor& InFloor) : Floor(InFloor) {}

		virtual void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& InView,
			FPostProcessingPassDelegateArray& Callbacks, bool bEnabled) override
		{
			if (Pass==EPostProcessingPass::Tonemap && bEnabled)
				Callbacks.Add(FPostProcessingPassDelegate::CreateRaw(this,&FStageView::Draw));
		}

	private:
		const FEAnimStudioFloor Floor;

		FScreenPassTexture Draw(FRDGBuilder& Graph, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
		{
			const auto* Textures=Inputs.SceneTextures.SceneTextures.GetUniformBuffer();
			const auto Scene=Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
			if (!Textures || !Textures->GetContents()->SceneDepthTexture || !Scene.IsValid())
				return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
			const auto Depth=Textures->GetContents()->SceneDepthTexture;
			// Upscaling can put the color and depth buffers at different resolutions.
			if (Depth->Desc.NumSamples!=1 || !View.ViewUniformBuffer.IsValid())
				return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
			const FScreenPassTexture Source=FScreenPassTexture::CopyFromSlice(Graph,Scene);
			FScreenPassRenderTarget Dest=Inputs.OverrideOutput;
			if (!Dest.IsValid())
				Dest=FScreenPassRenderTarget::CreateFromInput(Graph,Source,ERenderTargetLoadAction::ENoAction,TEXT("EAnimStageOutput"));
			if (Dest.Texture==Source.Texture || Dest.ViewRect.IsEmpty())
				return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);

			auto* P=Graph.AllocParameters<FEAnimStudioFloorPS::FParameters>();
			P->StageColor=Source.Texture;
			P->StageDepth=Depth;
			const FIntRect Out=Dest.ViewRect,In=Source.ViewRect;
			P->StageRect=FVector4f(Out.Min.X,Out.Min.Y,Out.Width(),Out.Height());
			P->StageOffsets=FVector4f(In.Min.X,In.Min.Y,In.Width(),In.Height());
			P->View=View.ViewUniformBuffer;
#if UE_VERSION_OLDER_THAN(5, 8, 0)
			P->StageClipToWorld=FMatrix44f(View.ViewMatrices.GetInvViewProjectionMatrix());
			const FMatrix& Projection=View.ViewMatrices.GetProjectionMatrix();
#else
			P->StageClipToWorld=FMatrix44f(View.ViewMatrices.GetClipToWorld());
			const FMatrix& Projection=View.ViewMatrices.GetViewToClip();
#endif
			P->StageEye=FVector3f(View.ViewMatrices.GetViewOrigin());
			P->StageShowFloor=Floor.bFloor;
			// Forward shading and unsupported buffer layouts retain normal lit mode.
			const auto* G=Textures->GetContents();
			const auto Available=[Depth](FRDGTextureRef Buffer)
			{
				return Buffer && Buffer->Desc.Extent==Depth->Desc.Extent && Buffer->Desc.NumSamples==1;
			};
			const bool bStylized=Floor.bStudioLight && Available(G->GBufferATexture) &&
				Available(G->GBufferBTexture) && Available(G->GBufferCTexture);
			P->StageStylized=bStylized;
			P->StageNormals=bStylized ? G->GBufferATexture : Source.Texture;
			P->StageSurface=bStylized ? G->GBufferBTexture : Source.Texture;
			P->StageAlbedo=bStylized ? G->GBufferCTexture : Source.Texture;
			P->StageNumLights=0;
			if (bStylized) for (const auto& E : Floor.Emitters)
			{
				if (P->StageNumLights>=8) break;
				const auto Clip=View.WorldToScreen(FVector(E.X,E.Y,E.Z));
				if (Clip.W<=1. || FMath::Abs(Clip.X)>=Clip.W || FMath::Abs(Clip.Y)>=Clip.W) continue;
				P->StageLights[P->StageNumLights++]=FVector4f((.5+.5*Clip.X/Clip.W)*Out.Width(),
					(.5-.5*Clip.Y/Clip.W)*Out.Height(),E.W*Out.Width()*.5*Projection.M[0][0]/Clip.W,Clip.W);
			}
			P->StageNumContacts=0;
			for (const auto& Contact : Floor.Contacts)
			{
				if (P->StageNumContacts>=8) break;
				const auto Clip=View.WorldToScreen(FVector(Contact.X,Contact.Y,0.));
				if (Clip.W<1.) continue;
				const FVector4f Bounds((.5+.5*Clip.X/Clip.W)*Out.Width(),(.5-.5*Clip.Y/Clip.W)*Out.Height(),
					Contact.Z*Out.Width()*.5*Projection.M[0][0]/Clip.W,
					Contact.W*Out.Height()*.5*Projection.M[1][1]/Clip.W);
				P->StageContacts[P->StageNumContacts++]=Bounds;
			}
			P->RenderTargets[0]=Dest.GetRenderTargetBinding();
			TShaderMapRef<FEAnimStudioFloorPS> Shader(GetGlobalShaderMap(View.GetFeatureLevel()));
			AddDrawScreenPass(Graph,RDG_EVENT_NAME("Extended Animation studio floor"),View,
				FScreenPassTextureViewport(Dest),FScreenPassTextureViewport(Source),Shader,P);
			return Dest;
		}
	};
}

bool FEAnimStudioFloor::Attach(FSceneViewFamily& Family) const
{
	if (Family.GetFeatureLevel()<ERHIFeatureLevel::SM5 || !Family.EngineShowFlags.PostProcessing ||
		!Family.EngineShowFlags.Tonemapper || Family.EngineShowFlags.HitProxies) return false;
	Family.ViewExtensions.Add(MakeShared<EAnimStudioFloor::FStageView,ESPMode::ThreadSafe>(*this));
	return true;
}
#endif
