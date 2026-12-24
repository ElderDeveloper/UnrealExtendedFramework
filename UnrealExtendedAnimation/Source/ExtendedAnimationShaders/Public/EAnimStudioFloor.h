// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class FSceneViewFamily;

/** Inputs for a single editor view, captured on the game thread. */
struct FEAnimStudioFloor
{
	// Rig-space centre projected onto the stage, horizontal and vertical radii in cm.
	TArray<FVector4, TInlineAllocator<8>> Contacts;
	bool bFloor = true;
	bool bStudioLight = false;
	// World-space emitter centres. W is the light radius in centimetres.
	TArray<FVector4, TInlineAllocator<8>> Emitters;

	/** Install on this preview family only. No registration on gameplay views. */
	EXTENDEDANIMATIONSHADERS_API bool Attach(FSceneViewFamily& Family) const;
};
#endif
