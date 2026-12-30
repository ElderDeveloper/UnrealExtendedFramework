// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class APawn;
class APlayerController;
class UCharacterMovementComponent;
struct FLineTraceStruct;
struct FSphereTraceStruct;

/** Only undo the controller and movement changes made by this lock, even after a possession change. */
struct FEGTargetingLock
{
	bool Acquire(APawn* Pawn, bool bIgnoreLook, bool bControlRotation);
	void Release();
	bool IsCurrent(const APawn* Pawn) const;
	APlayerController* GetController() const;

private:
	TWeakObjectPtr<APlayerController> Controller;
	TWeakObjectPtr<APawn> RotationPawn;
	TWeakObjectPtr<UCharacterMovementComponent> Movement;
	bool bLookSuppressed = false;
	bool bPreviousYaw = false;
	bool bPreviousOrient = false;
};

namespace EGTargeting
{
	enum class ESelection : uint8 { Nearest, Center, Left, Right };

	APlayerController* LocalController(const APawn* Pawn);
	bool ScoreCandidate(ESelection Mode, const FVector2D& Screen, const FVector2D& Reference, double DistanceSquared, double& OutScore);
	AActor* FindTarget(APawn* Pawn, FSphereTraceStruct& Search, FLineTraceStruct& Sight, float Range,
		ESelection Mode, AActor* Current = nullptr);
	bool IsObstructed(APawn* Pawn, AActor* Target, const FVector& Location, FLineTraceStruct& Sight);
}
