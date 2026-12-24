// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UEAnimPart;
struct FEAnimFabric;
struct FEAnimGarment;
struct FEAnimSurfaceFrame;

/** One completed solver step. Positions are world-aligned and relative to Origin.
 * RigToWorld and Origin must be sampled in the same world coordinate frame. */
struct EXTENDEDANIMATION_API FEAnimGarmentStep
{
	TConstArrayView<FVector> Positions;
	FVector Origin = FVector::ZeroVector;
	double Scale = 1;
	FTransform RigToWorld = FTransform::Identity;
};

/** A map belongs to one part and render LOD. Bake offline and reuse for every actor wearing that part. */
struct EXTENDEDANIMATION_API FEAnimGarmentSurface
{
	static bool Bake(FEAnimGarment& Garment, const UEAnimPart& Part, int32 FirstVertex, FString& Error);
	/** Import independent UE 5.6 solver snapshots into a presentation-only fabric.
	 * An absent previous step reseeds history. The caller owns one result per actor. */
	static bool ImportSolverSteps(const FEAnimGarment& Garment, const FEAnimGarmentStep& Current,
		const FEAnimGarmentStep* Previous, FEAnimFabric& Result, FString& Error);
	static bool Apply(const FEAnimGarment& Garment, const FEAnimFabric& Fabric, FEAnimSurfaceFrame& Frame, FString& Error);
};
