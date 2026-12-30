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

	/**
	 * Widens (above 1) or narrows (below 1) what the player's cameras show. A factor for the tangent of half the field of
	 * view, that is for the width of the picture, so a camera that zooms in still does.
	 */
	float ViewWidth = 1.f;

	/** Whether that goes for cameras placed in the level, and those of a sequence, too. */
	bool bAffectsPlacedCameras = false;

	bool ChangesPicture() const { return Brightness != 1.f || Contrast != 1.f || Saturation != 1.f; }
	bool ChangesAnything() const { return ChangesPicture() || ViewWidth != 1.f; }

	/** Makes a camera that has CameraDegrees show Degrees. */
	void SetFieldOfView(float Degrees, float CameraDegrees)
	{
		ViewWidth = Degrees == CameraDegrees ? 1.f : GetWidth(Degrees) / GetWidth(CameraDegrees);
	}

	/** A camera's field of view with the player's choice, or with a share of it (0 to 1). */
	float AdjustFieldOfView(float Degrees, float Share) const
	{
		const float Factor = FMath::Lerp(1.f, ViewWidth, Share);
		return Factor == 1.f ? Degrees : 2.f * FMath::RadiansToDegrees(FMath::Atan(GetWidth(Degrees) * Factor));
	}

private:
	static float GetWidth(float Degrees) { return FMath::Tan(FMath::DegreesToRadians(Degrees) * 0.5f); }
};
