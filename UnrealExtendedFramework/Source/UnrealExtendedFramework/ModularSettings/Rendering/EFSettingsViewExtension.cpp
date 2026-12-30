// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsViewExtension.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraTypes.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "SceneInterface.h"
#include "SceneView.h"

FEFSettingsViewExtension::FEFSettingsViewExtension(const FAutoRegister& AutoRegister, UGameInstance* InGameInstance)
	: FSceneViewExtensionBase(AutoRegister)
	, GameInstance(InGameInstance)
{
}

bool FEFSettingsViewExtension::IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const
{
	return Adjustments.ChangesAnything();
}

bool FEFSettingsViewExtension::IsOfThisGame(const UWorld* World) const
{
	return World && GameInstance.IsValid() && World->GetGameInstance() == GameInstance.Get();
}

float FEFSettingsViewExtension::GetFieldOfViewShare(const APlayerCameraManager* CameraManager) const
{
	if (Adjustments.bAffectsPlacedCameras || !CameraManager)
	{
		return 1.f;
	}

	auto GetShare = [](const AActor* ViewTarget) { return ViewTarget && ViewTarget->IsA<ACameraActor>() ? 0.f : 1.f; };
	const float Current = GetShare(CameraManager->ViewTarget.Target);
	const float BlendTime = CameraManager->BlendParams.BlendTime;
	if (!CameraManager->PendingViewTarget.Target || BlendTime <= 0.f)
	{
		return Current;
	}

	// As the camera manager blends the two views.
	const float Blend = CameraManager->BlendParams.GetBlendAlpha((BlendTime - CameraManager->BlendTimeToGo) / BlendTime);
	return FMath::Lerp(Current, GetShare(CameraManager->PendingViewTarget.Target), Blend);
}

void FEFSettingsViewExtension::SetupViewPoint(APlayerController* Player, FMinimalViewInfo& InViewInfo)
{
	if (Player && IsOfThisGame(Player->GetWorld()) && InViewInfo.ProjectionMode == ECameraProjectionMode::Perspective)
	{
		InViewInfo.FOV = Adjustments.AdjustFieldOfView(InViewInfo.FOV, GetFieldOfViewShare(Player->PlayerCameraManager));
	}
}

void FEFSettingsViewExtension::SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView)
{
	if (!Adjustments.ChangesPicture() || InView.bIsSceneCapture
		|| !IsOfThisGame(InViewFamily.Scene ? InViewFamily.Scene->GetWorld() : nullptr))
	{
		return;
	}

	// W applies to all three colour channels.
	InView.FinalPostProcessSettings.ColorGamma.W *= Adjustments.Brightness;
	InView.FinalPostProcessSettings.ColorContrast.W *= Adjustments.Contrast;
	InView.FinalPostProcessSettings.ColorSaturation.W *= Adjustments.Saturation;
}
