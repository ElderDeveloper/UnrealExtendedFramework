// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"
#include "RHIGPUReadback.h"

// Single game view, deferred SM6. Read the actual GBuffer before postprocessing
// can change the silhouette. Copies are outside the timed crowd measurements.
class FTrialRaster final : public FSceneViewExtensionBase
{
public:
	explicit FTrialRaster(const FAutoRegister& Token) : FSceneViewExtensionBase(Token) {}
	void Request(int32 Frame);
	bool Save(const FString& Directory, const TCHAR* Name);

	virtual void SetupView(FSceneViewFamily& Family, FSceneView& View) override;
	virtual void PreRenderViewFamily_RenderThread(FRDGBuilder& Graph, FSceneViewFamily& Family) override;
	virtual void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View,
		FPostProcessingPassDelegateArray& Callbacks, bool bEnabled) override;
private:
	struct FSample
	{
		int32 Tick = INDEX_NONE;
		int32 Stride = 0;
		TUniquePtr<FRHIGPUTextureReadback> Models;
		TUniquePtr<FRHIGPUTextureReadback> Vectors;
		TArray<uint32> Words;
		bool Read();
	};

	FScreenPassTexture Capture(FRDGBuilder& Graph, const FSceneView& View, const FPostProcessMaterialInputs& Inputs);
	int32 Requested = INDEX_NONE;
	TArray<FSample> Samples;
};
