// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsViewExtension.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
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
