// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "SceneViewExtension.h"
#include "UnrealExtendedFramework/ModularSettings/Rendering/EFViewAdjustments.h"

class UGameInstance;

/**
 * Puts the player's picture settings into the views of one game.
 *
 * The final colour grading of a view is multiplied rather than set, so the look the game's cameras and volumes have
 * blended stays and a value of 1 leaves it as it is. Widgets are drawn later and scene captures are left out, so only
 * the scene itself changes. A project that replaces the tonemapper with a material of its own has to read the settings there.
 */
class FEFSettingsViewExtension final : public FSceneViewExtensionBase
{
public:
	FEFSettingsViewExtension(const FAutoRegister& AutoRegister, UGameInstance* InGameInstance);

	/** Set and read on the game thread. */
	FEFViewAdjustments Adjustments;

	//~ ISceneViewExtension
	virtual void SetupViewFamily(FSceneViewFamily& InViewFamily) override {}
	virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override;
	virtual void BeginRenderViewFamily(FSceneViewFamily& InViewFamily) override {}

protected:
	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override;

private:
	/** Every view of the process comes through here: other play-in-editor games' and the editor's too. */
	bool IsOfThisGame(const UWorld* World) const;

	TWeakObjectPtr<UGameInstance> GameInstance;
};
