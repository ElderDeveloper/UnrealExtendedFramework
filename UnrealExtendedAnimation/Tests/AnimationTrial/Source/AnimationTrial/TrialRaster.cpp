// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialRaster.h"
#include "Algo/Find.h"
#include "Misc/FileHelper.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphUtils.h"
#include "SceneView.h"

namespace TrialRaster
{
	static constexpr int32 Width = 1920;
	static constexpr int32 Height = 1080;
	static constexpr int32 Ticks[] = {27,87,121,176,177,180,181};
}

void FTrialRaster::Request(int32 Frame)
{
	if (Algo::Find(TrialRaster::Ticks, Frame))
	{
		// Queue the label in the same stream as this tick's view-family command.
		ENQUEUE_RENDER_COMMAND(TrialLabel)([Self = SharedThis(this), Frame](FRHICommandListImmediate&)
		{
			Self->Requested = Frame;
		});
	}
}

void FTrialRaster::SetupView(FSceneViewFamily& Family, FSceneView& View)
{
	// Shader preparation can take different numbers of frames in each process.
	// Do not offset one geometric sample lattice relative to the other.
	View.bAllowTemporalJitter = false;
}

void FTrialRaster::SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View,
	FPostProcessingPassDelegateArray& Callbacks, bool bEnabled)
{
	if (Pass == EPostProcessingPass::Tonemap && !View.bIsSceneCapture && Requested != INDEX_NONE)
		Callbacks.Add(FPostProcessingPassDelegate::CreateRaw(this, &FTrialRaster::Capture));
}

FScreenPassTexture FTrialRaster::Capture(FRDGBuilder& Graph, const FSceneView& View, const FPostProcessMaterialInputs& Inputs)
{
	const int32 Frame = Requested;
	Requested = INDEX_NONE;
	const auto& Textures = Inputs.SceneTextures.SceneTextures;
	if (Textures && Frame != INDEX_NONE)
	{
		const auto* Data = Textures->GetContents();
		FRDGTextureRef B = Data->GBufferBTexture;
		FRDGTextureRef V = Data->GBufferVelocityTexture;
		const FIntPoint Output(TrialRaster::Width,TrialRaster::Height);
		// A separate velocity pass can leave the scene uniform pointing to
		// a one-texel dummy. Prefer the original GBuffer when it is present.
		const auto Velocity = Inputs.GetInput(EPostProcessMaterialInput::Velocity);
		if ((!V || V->Desc.Extent.X<Output.X || V->Desc.Extent.Y<Output.Y) && Velocity.TextureSRV)
			V = Velocity.TextureSRV->Desc.Texture;
		const FVector2D Jitter = View.ViewMatrices.GetTemporalAAJitter();
		if (B && V && B->Desc.Extent == Output && V->Desc.Extent == Output &&
			View.UnscaledViewRect == FIntRect(FIntPoint::ZeroValue,Output) && Jitter.IsNearlyZero() &&
			(B->Desc.Format == PF_B8G8R8A8 || B->Desc.Format == PF_R8G8B8A8) &&
			(V->Desc.Format == PF_G16R16 || V->Desc.Format == PF_A16B16G16R16))
		{
			FSample& Sample = Samples.AddDefaulted_GetRef();
			Sample.Tick = Frame;
			Sample.Stride = GPixelFormats[V->Desc.Format].BlockBytes;
			Sample.Models = MakeUnique<FRHIGPUTextureReadback>(TEXT("Trial.Models"));
			Sample.Vectors = MakeUnique<FRHIGPUTextureReadback>(TEXT("Trial.Velocity"));
			AddEnqueueCopyPass(Graph,Sample.Models.Get(),B);
			AddEnqueueCopyPass(Graph,Sample.Vectors.Get(),V);
		}
		else
		{
			UE_LOG(LogTemp,Error,TEXT("Raster tick %d requires a 1080p SM6 GBuffer. B=%s %dx%d V=%s %dx%d jitter=%s"),
				Frame,B ? GPixelFormats[B->Desc.Format].Name : TEXT("none"),B ? B->Desc.Extent.X : 0,B ? B->Desc.Extent.Y : 0,
				V ? GPixelFormats[V->Desc.Format].Name : TEXT("none"),V ? V->Desc.Extent.X : 0,V ? V->Desc.Extent.Y : 0,*Jitter.ToString());
		}
	}
	return Inputs.ReturnUntouchedSceneColorForPostProcessing(Graph);
}

bool FTrialRaster::FSample::Read()
{
	if (!Models || !Models->IsReady() || !Vectors->IsReady()) return false;
	int32 MPitch=0, VPitch=0;
	const auto* M = static_cast<const uint8*>(Models->Lock(MPitch));
	const auto* V = static_cast<const uint8*>(Vectors->Lock(VPitch));
	const bool bValid = M && V && MPitch >= TrialRaster::Width && VPitch >= TrialRaster::Width;
	if (bValid)
	{
		// File header (little endian uint32), then {linear pixel index, raw RG16}.
		// The two materials are lit. In the otherwise empty view the background
		// has shading model zero. Include uncovered velocity pixels as raw zero.
		Words = {0x31415245u,TrialRaster::Width,TrialRaster::Height,uint32(Tick)};
		for (int32 Y=0; Y<TrialRaster::Height; ++Y)
		for (int32 X=0; X<TrialRaster::Width; ++X)
		{
			if (!(M[4*(Y*MPitch+X)+3] & 15)) continue;
			uint32 Packed;
			FMemory::Memcpy(&Packed,V+Stride*(Y*VPitch+X),sizeof(Packed));
			Words.Add(Y*TrialRaster::Width+X);
			Words.Add(Packed);
		}
	}
	if (V) Vectors->Unlock();
	if (M) Models->Unlock();
	Vectors.Reset();
	Models.Reset();
	return bValid && Words.Num()>4;
}

void FTrialRaster::PreRenderViewFamily_RenderThread(FRDGBuilder& Graph, FSceneViewFamily& Family)
{
	for (auto& Sample : Samples)
		if (Sample.Models) Sample.Read();
}

bool FTrialRaster::Save(const FString& Directory, const TCHAR* Name)
{
	// The last readback has had 58 ticks to retire. Do not accept a missing or
	// partially written frame, even when the game is running without logging.
	FlushRenderingCommands();
	if (Samples.Num() != int32(UE_ARRAY_COUNT(TrialRaster::Ticks)))
	{
		UE_LOG(LogTemp, Error, TEXT("Raster capture count %d"), Samples.Num());
		return false;
	}
	for (int32 I=0; I<Samples.Num(); ++I)
	{
		const auto& Sample = Samples[I];
		if (Sample.Tick != TrialRaster::Ticks[I] || Sample.Words.Num()<=4 || Sample.Models) return false;
		const auto Bytes = MakeArrayView(reinterpret_cast<const uint8*>(Sample.Words.GetData()),Sample.Words.Num()*4);
		const FString Path = Directory / FString::Printf(TEXT("%s-%03d.raster"),Name,Sample.Tick);
		if (!FFileHelper::SaveArrayToFile(Bytes,*Path)) return false;
	}
	return true;
}
