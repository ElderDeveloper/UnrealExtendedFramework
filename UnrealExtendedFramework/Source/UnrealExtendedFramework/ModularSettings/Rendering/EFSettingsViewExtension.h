// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"
#include "UnrealExtendedFramework/ModularSettings/Rendering/EFViewAdjustments.h"

class UGameInstance;

/**
 * Puts the player's picture and field of view settings into the views of one game.
 *
 * The final colour grading of a view is multiplied rather than set, so the look the game's cameras and volumes have
 * blended stays and a value of 1 leaves it as it is. Widgets are drawn later and scene captures are left out, so only
 * the scene itself changes. A project that replaces the tonemapper with a material of its own has to read the settings there.
 *
 * The field of view changes on the way from the camera manager to the view, so what the game reads from its cameras is
 * still what it has set, while projecting to and from the screen matches the picture.
 */
class FEFSettingsViewExtension final : public FSceneViewExtensionBase
{
public:
	FEFSettingsViewExtension(const FAutoRegister& AutoRegister, UGameInstance* InGameInstance);

	/** Set and read on the game thread. */
	FEFViewAdjustments Adjustments;

	//~ ISceneViewExtension
	virtual void SetupViewPoint(APlayerController* Player, FMinimalViewInfo& InViewInfo) override;
	virtual void SetupViewFamily(FSceneViewFamily& InViewFamily) override {}
	virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override;
	virtual void BeginRenderViewFamily(FSceneViewFamily& InViewFamily) override {}

protected:
	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override;

private:
	/** Every view of the process comes through here: other play-in-editor games' and the editor's too. */
	bool IsOfThisGame(const UWorld* World) const;

	/**
	 * How much of the player's field of view a view gets: none on a camera placed in the level or driven by a sequence,
	 * whose framing somebody chose, and a part of it while the view blends to or from one.
	 */
	float GetFieldOfViewShare(const APlayerCameraManager* CameraManager) const;

	TWeakObjectPtr<UGameInstance> GameInstance;
};
