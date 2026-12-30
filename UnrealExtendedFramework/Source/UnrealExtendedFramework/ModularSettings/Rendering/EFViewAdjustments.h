// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * What the player's settings change in the game's views, on top of the cameras and post-process volumes. The defaults
 * change nothing. See UEFModularSettingsSubsystem::AdjustViews.
 */
struct FEFViewAdjustments
{
	/** Lifts (above 1) or deepens (below 1) the picture's midtones and shadows. */
	float Brightness = 1.f;
	float Contrast = 1.f;
	float Saturation = 1.f;

	bool ChangesPicture() const { return Brightness != 1.f || Contrast != 1.f || Saturation != 1.f; }
	bool ChangesAnything() const { return ChangesPicture(); }
};
