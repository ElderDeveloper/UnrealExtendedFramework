// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGTargetingSupport.h"

#include "EGTargetingTargetComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "SceneView.h"
#include "UnrealExtendedFramework/Data/EFTraceData.h"
#include "UnrealExtendedFramework/Libraries/Trace/EFTraceLibrary.h"

APlayerController* EGTargeting::LocalController(const APawn* Pawn)
{
	APlayerController* Player = IsValid(Pawn) ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	return IsValid(Player) && Player->IsLocalController() ? Player : nullptr;
}

bool FEGTargetingLock::Acquire(APawn* Pawn, bool bIgnoreLook, bool bControlRotation)
{
	APlayerController* Player = EGTargeting::LocalController(Pawn);
	if (!Player || Controller.IsValid())
	{
		return false;
	}

	Controller = Player;
	bLookSuppressed = bIgnoreLook;
	if (bLookSuppressed)
	{
		Player->SetIgnoreLookInput(true);
	}
	if (bControlRotation)
	{
		RotationPawn = Pawn;
		bPreviousYaw = Pawn->bUseControllerRotationYaw;
		Pawn->bUseControllerRotationYaw = true;
		if (UCharacterMovementComponent* Component = Pawn->FindComponentByClass<UCharacterMovementComponent>())
		{
			Movement = Component;
			bPreviousOrient = Component->bOrientRotationToMovement;
			Component->bOrientRotationToMovement = false;
		}
	}
	return true;
}

APlayerController* FEGTargetingLock::GetController() const
{
	return Controller.Get();
}

bool FEGTargetingLock::IsCurrent(const APawn* Pawn) const
{
	return Controller.IsValid() && Controller.Get() == EGTargeting::LocalController(Pawn);
}

void FEGTargetingLock::Release()
{
	if (bLookSuppressed && Controller.IsValid())
	{
		Controller->SetIgnoreLookInput(false);
	}
	if (RotationPawn.IsValid())
	{
		RotationPawn->bUseControllerRotationYaw = bPreviousYaw;
	}
	if (Movement.IsValid())
	{
		Movement->bOrientRotationToMovement = bPreviousOrient;
	}
	*this = FEGTargetingLock();
}

bool EGTargeting::ScoreCandidate(ESelection Mode, const FVector2D& Screen, const FVector2D& Reference,
	double DistanceSquared, double& OutScore)
{
	if ((Mode == ESelection::Left && Screen.X >= Reference.X) ||
		(Mode == ESelection::Right && Screen.X <= Reference.X))
	{
		return false;
	}

	OutScore = Mode == ESelection::Nearest ? DistanceSquared : (Screen - Reference).SizeSquared();
	return true;
}

static bool TraceTargetSight(APawn* Pawn, const FVector& Location, FLineTraceStruct& Sight)
{
	// Extended traces forward the world as the Kismet context, so explicitly ignore the source pawn.
	if (Sight.bIgnoreSelf)
	{
		Sight.ActorsToIgnore.AddUnique(Pawn);
	}
	Sight.Start = Pawn->GetActorLocation() + FVector(0, 0, 30);
	Sight.End = Location;
	return UEFTraceLibrary::ExtendedLineTraceSingle(Pawn, Sight);
}

bool EGTargeting::IsObstructed(APawn* Pawn, AActor* Target, const FVector& Location, FLineTraceStruct& Sight)
{
	return TraceTargetSight(Pawn, Location, Sight) && Sight.GetHitActor() != Target;
}

AActor* EGTargeting::FindTarget(APawn* Pawn, FSphereTraceStruct& Search, FLineTraceStruct& Sight, float Range,
	ESelection Mode, AActor* Current)
{
	APlayerController* Player = LocalController(Pawn);
	ULocalPlayer* Local = Player ? Player->GetLocalPlayer() : nullptr;
	UGameViewportClient* Viewport = IsValid(Local) ? Local->ViewportClient.Get() : nullptr;
	FSceneViewProjectionData Projection;
	if (!IsValid(Viewport) || !Viewport->Viewport || Range <= 0.f ||
		!Local->GetProjectionData(Viewport->Viewport, Projection))
	{
		return nullptr;
	}

	// Use the same player's constrained view for every candidate, including in split screen.
	const FIntRect Rect = Projection.GetConstrainedViewRect();
	const FMatrix Matrix = Projection.ComputeViewProjectionMatrix();
	FVector2D Reference(Rect.Min.X + Rect.Width() * 0.5, Rect.Min.Y + Rect.Height() * 0.5);
	if (Current)
	{
		const UEGTargetingTargetComponent* Marker = Current->FindComponentByClass<UEGTargetingTargetComponent>();
		if (!IsValid(Marker) || !FSceneView::ProjectWorldToScreen(Marker->GetComponentLocation(), Rect, Matrix, Reference))
		{
			return nullptr;
		}
	}

	if (Search.bIgnoreSelf)
	{
		Search.ActorsToIgnore.AddUnique(Pawn);
	}
	Search.HitResults.Reset();
	UEFTraceLibrary::ExtendedSphereTraceMulti(Pawn, Search);

	AActor* Best = nullptr;
	double BestScore = TNumericLimits<double>::Max();
	TSet<AActor*> Seen;
	for (const FHitResult& Hit : Search.HitResults)
	{
		AActor* Actor = Hit.GetActor();
		if (!IsValid(Actor) || Actor == Pawn || Actor == Current || Seen.Contains(Actor))
		{
			continue;
		}
		Seen.Add(Actor);
		const double DistanceSquared = FVector::DistSquared(Actor->GetActorLocation(), Pawn->GetActorLocation());
		const UEGTargetingTargetComponent* Marker = Actor->FindComponentByClass<UEGTargetingTargetComponent>();
		if (!IsValid(Marker) || DistanceSquared > FMath::Square(Range))
		{
			continue;
		}

		const FVector Location = Marker->GetComponentLocation();
		FVector2D Screen;
		double Score = 0;
		if (!FSceneView::ProjectWorldToScreen(Location, Rect, Matrix, Screen) ||
			Screen.X < Rect.Min.X || Screen.X >= Rect.Max.X || Screen.Y < Rect.Min.Y || Screen.Y >= Rect.Max.Y ||
			!ScoreCandidate(Mode, Screen, Reference, DistanceSquared, Score) || Score >= BestScore)
		{
			continue;
		}

		if (TraceTargetSight(Pawn, Location, Sight) && Sight.GetHitActor() == Actor)
		{
			Best = Actor;
			BestScore = Score;
		}
	}
	return Best;
}
