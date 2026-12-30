// Copyright Moon Punch Games. All Rights Reserved.

#include "ModularSettings/Rendering/EFRenderProbe.h"

#if !UE_SERVER
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Misc/ScopeLock.h"
#include "RHI.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "SceneViewExtensionContext.h"
#include "StereoRendering.h"
#include "ScreenPass.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include <atomic>
#endif

namespace EFRenderProbe
{
#if !UE_SERVER
	// The render callback only keeps this buffer alive. It never accesses the world, game viewport or subsystem.
	struct FSampleBuffer
	{
		std::atomic<bool> Requested{false};
		FCriticalSection Lock;
		double CapturedAt = 0.0;
		FIntPoint Render = FIntPoint::ZeroValue;
		FIntPoint Output = FIntPoint::ZeroValue;

		void Publish(FIntPoint InRender, FIntPoint InOutput)
		{
			if (InRender.X <= 0 || InRender.Y <= 0 || InOutput.X <= 0 || InOutput.Y <= 0) return;
			if (!Lock.TryLock()) return; // Do not stall a render thread to update diagnostics.
			Render = InRender;
			Output = InOutput;
			CapturedAt = FPlatformTime::Seconds();
			Requested.store(false);
			Lock.Unlock();
		}
	};

	class FHandle final : public FSceneViewExtensionBase
	{
	public:
		FHandle(const FAutoRegister& AutoRegister, UWorld* InWorld)
			: FSceneViewExtensionBase(AutoRegister), World(InWorld)
		{
			RequestSample(FPlatformTime::Seconds());
		}

		bool Poll(FIntPoint& OutRender, FIntPoint& OutOutput)
		{
			if (!World.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Now >= NextRequestAt) RequestSample(Now);
			FScopeLock Guard(&Buffer->Lock);
			if (Buffer->CapturedAt == 0.0 || Now - Buffer->CapturedAt > 0.5) return false;
			OutRender = Buffer->Render;
			OutOutput = Buffer->Output;
			return true;
		}

		virtual void SetupViewFamily(FSceneViewFamily&) override {}
		virtual void SetupView(FSceneViewFamily&, FSceneView&) override {}
		virtual void BeginRenderViewFamily(FSceneViewFamily&) override {}

		virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override
		{
			if (!IsInGameThread() || !Buffer->Requested.load() ||
				!Context.Viewport || FPlatformTime::Seconds() > RequestExpiresAt) return false;
			UWorld* Owner = World.Get();
			const UGameViewportClient* Client = Owner ? Owner->GetGameViewport() : nullptr;
			return Client && Client->Viewport == Context.Viewport && Client->GetWorld() == Owner;
		}

		virtual void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View,
			FPostProcessingPassDelegateArray& Callbacks, bool /*bIsPassEnabled*/) override
		{
			// BeforeDOF runs before temporal or spatial upscaling and never owns the final override output.
			// A scene-color allocation may include alignment padding and other players. Measure its view rect.
			if (Pass != EPostProcessingPass::BeforeDOF || !Buffer->Requested.load() ||
				View.StereoPass != EStereoscopicPass::eSSP_FULL || !View.bIsGameView ||
				View.bIsSceneCapture || View.bIsPlanarReflection || View.bIsReflectionCapture ||
				View.bIsOfflineRender || !View.Family || !View.Family->bIsMainViewFamily ||
				View.Family->Views.IsEmpty() || View.Family->Views[0] != &View) return;

			Callbacks.Add(FPostProcessingPassDelegateArray::ElementType::CreateLambda(
				[Samples = Buffer](FRDGBuilder& GraphBuilder, const FSceneView& InView, const FPostProcessMaterialInputs& Inputs)
				{
					const FScreenPassTextureSlice Color = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
					if (Color.IsValid()) Samples->Publish(Color.ViewRect.Size(), InView.UnscaledViewRect.Size());
					return Inputs.ReturnUntouchedSceneColorForPostProcessing(GraphBuilder);
				}));
		}

	private:
		void RequestSample(double Now)
		{
			NextRequestAt = Now + 0.1;
			RequestExpiresAt = Now + 0.5;
			Buffer->Requested.store(true);
		}

		TWeakObjectPtr<UWorld> World;
		const TSharedRef<FSampleBuffer, ESPMode::ThreadSafe> Buffer = MakeShared<FSampleBuffer, ESPMode::ThreadSafe>();
		double NextRequestAt = 0.0;
		double RequestExpiresAt = 0.0;
	};
#endif

	TSharedPtr<FHandle, ESPMode::ThreadSafe> Start(UWorld* World)
	{
#if !UE_SERVER
		if (IsInGameThread() && IsValid(World) && World->IsGameWorld() && World->GetNetMode() != NM_DedicatedServer &&
			!IsRunningCommandlet() && FApp::CanEverRender() && !GUsingNullRHI)
			return FSceneViewExtensions::NewExtension<FHandle>(World);
#endif
		return nullptr;
	}

	bool Read(const TSharedPtr<FHandle, ESPMode::ThreadSafe>& Handle, FIntPoint& OutRenderSize, FIntPoint& OutOutputSize)
	{
		OutRenderSize = OutOutputSize = FIntPoint::ZeroValue;
#if !UE_SERVER
		return IsInGameThread() && Handle && Handle->Poll(OutRenderSize, OutOutputSize);
#else
		return false;
#endif
	}
}
