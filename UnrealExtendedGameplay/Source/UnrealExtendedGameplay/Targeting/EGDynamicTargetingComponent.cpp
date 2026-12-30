// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGDynamicTargetingComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "EGTargetingTargetComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

DEFINE_LOG_CATEGORY(LogTargeting);

UEGDynamicTargetingComponent::UEGDynamicTargetingComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	TargetActorSearchSphere.Radius = MaximumDistanceToEnable;
}

void UEGDynamicTargetingComponent::BeginPlay()
{
	Super::BeginPlay();
	OwnerPawn = Cast<APawn>(GetOwner());
	if (IsValid(OwnerPawn))
	{
		OwnerPawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &UEGDynamicTargetingComponent::HandleOwnerControllerChanged);
	}
	TargetActorSearchSphere.Radius = MaximumDistanceToEnable;
}

void UEGDynamicTargetingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(OwnerPawn))
	{
		OwnerPawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UEGDynamicTargetingComponent::HandleOwnerControllerChanged);
	}
	OwnerPawn = nullptr;
	TargetLockOff();
	Super::EndPlay(EndPlayReason);
}

void UEGDynamicTargetingComponent::HandleOwnerControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	if (OldController != NewController)
	{
		TargetLockOff();
	}
}

void UEGDynamicTargetingComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bHasLock)
	{
		CheckActorInFocus(DeltaTime);
		return;
	}
	if (!Lock.IsCurrent(OwnerPawn) || !IsValid(TargetedActor) || !IsValid(TargetedActorComponent) ||
		OwnerPawn->GetDistanceTo(TargetedActor) > MaximumDistanceToEnable)
	{
		TargetLockOff();
		return;
	}

	APlayerCameraManager* Camera = Lock.GetController()->PlayerCameraManager;
	if (!IsValid(Camera))
	{
		TargetLockOff();
		return;
	}

	if (EGTargeting::IsObstructed(OwnerPawn, TargetedActor, TargetedActorComponent->GetComponentLocation(), TargetObstacleLineTrace))
	{
		ObstructedTime += DeltaTime;
		if (ObstructedTime >= BreakLineOfSightDelay)
		{
			TargetLockOff();
			return;
		}
	}
	else
	{
		ObstructedTime = 0.f;
	}

	const FRotator Desired = (TargetedActor->GetActorLocation() - Camera->GetCameraLocation()).Rotation();
	Camera->SetActorRotation(FMath::RInterpTo(Camera->GetCameraRotation(), Desired, DeltaTime, ControlRotationInterpSpeed));
}

void UEGDynamicTargetingComponent::CheckActorInFocus(float DeltaTime)
{
	APlayerController* Player = EGTargeting::LocalController(OwnerPawn);
	APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager.Get() : nullptr;
	AActor* Candidate = nullptr;
	if (IsValid(Camera))
	{
		TargetActorSearchSphere.Start = Camera->GetCameraLocation();
		TargetActorSearchSphere.End = TargetActorSearchSphere.Start + Camera->GetCameraRotation().Vector() * 9000;
		Candidate = EGTargeting::FindTarget(OwnerPawn, TargetActorSearchSphere, TargetObstacleLineTrace,
			MaximumDistanceToEnable, EGTargeting::ESelection::Center);
	}

	if (!Candidate || LocalTargetedActor.Get() != Candidate)
	{
		LocalTargetedActor = Candidate;
		FocusTime = 0.f;
	}
	if (Candidate)
	{
		FocusTime += DeltaTime;
		if (FocusTime >= ActorTargetingDelay)
		{
			TargetLockOn(Candidate);
		}
	}
}

void UEGDynamicTargetingComponent::TargetLockOn(AActor* TargetToLockOn)
{
	if (bHasLock || !IsValid(TargetToLockOn))
	{
		return;
	}
	UEGTargetingTargetComponent* Marker = TargetToLockOn->FindComponentByClass<UEGTargetingTargetComponent>();
	if (!IsValid(Marker) || !Lock.Acquire(OwnerPawn, bAdjustPitchBasedOnDistanceToTarget || bIgnoreLookInput, bShouldControlRotation))
	{
		return;
	}

	TargetedActor = TargetToLockOn;
	TargetedActorComponent = Marker;
	bHasLock = true;
	LocalTargetedActor.Reset();
	FocusTime = 0.f;
	OnTargetLockedOn.Broadcast(TargetToLockOn);
}

void UEGDynamicTargetingComponent::TargetLockOff()
{
	const bool bWasLocked = bHasLock;
	AActor* Previous = TargetedActor;
	bHasLock = false;
	TargetedActor = nullptr;
	TargetedActorComponent = nullptr;
	LocalTargetedActor.Reset();
	FocusTime = 0.f;
	ObstructedTime = 0.f;
	Lock.Release();
	if (bWasLocked)
	{
		OnTargetLockedOff.Broadcast(IsValid(Previous) ? Previous : nullptr);
	}
}
