// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EGTargetingComponent.h"

#include "Components/WidgetComponent.h"
#include "EGTargetingWidget.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

UEGTargetingComponent::UEGTargetingComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	TargetActorSearchSphere.Radius = MaximumDistanceToEnable;
}

void UEGTargetingComponent::BeginPlay()
{
	Super::BeginPlay();
	OwnerPawn = Cast<APawn>(GetOwner());
	if (IsValid(OwnerPawn))
	{
		OwnerPawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &UEGTargetingComponent::HandleOwnerControllerChanged);
	}
	TargetActorSearchSphere.Radius = MaximumDistanceToEnable;
}

void UEGTargetingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(OwnerPawn))
	{
		OwnerPawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UEGTargetingComponent::HandleOwnerControllerChanged);
	}
	OwnerPawn = nullptr;
	TargetLockOff();
	Super::EndPlay(EndPlayReason);
}

void UEGTargetingComponent::HandleOwnerControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	if (OldController != NewController)
	{
		TargetLockOff();
	}
}

void UEGTargetingComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bIsTargetingEnabled)
	{
		return;
	}

	if (!Lock.IsCurrent(OwnerPawn) || !IsValid(TargetedActor) || !IsValid(TargetedActorComponent) ||
		OwnerPawn->GetDistanceTo(TargetedActor) > MaximumDistanceToEnable)
	{
		TargetLockOff();
		return;
	}

	// Accumulate only continuous obstruction. Releasing or switching cannot leave a timer behind.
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

	SetControlRotationOnTarget(TargetedActor);
}

AActor* UEGTargetingComponent::FindTarget(EGTargeting::ESelection Mode)
{
	if (!EGTargeting::LocalController(OwnerPawn))
	{
		return nullptr;
	}
	TargetActorSearchSphere.Start = OwnerPawn->GetActorLocation();
	TargetActorSearchSphere.End = TargetActorSearchSphere.Start;
	return EGTargeting::FindTarget(OwnerPawn, TargetActorSearchSphere, TargetObstacleLineTrace,
		MaximumDistanceToEnable, Mode, TargetedActor);
}

void UEGTargetingComponent::EnableDisableTargeting()
{
	if (bIsTargetingEnabled)
	{
		TargetLockOff();
	}
	else if (AActor* Target = FindTarget(EGTargeting::ESelection::Nearest))
	{
		TargetLockOn(Target);
	}
}

void UEGTargetingComponent::TargetLockOn(AActor* TargetToLockOn)
{
	if (bIsTargetingEnabled || !IsValid(TargetToLockOn))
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
	bIsTargetingEnabled = true;
	if (bShouldDrawLockedOnWidget && IsValid(LockedOnWidgetImage))
	{
		CreateAndAttachTargetLockedOnWidgetComponent(TargetToLockOn);
	}
	OnTargetLockedOn.Broadcast(TargetToLockOn);
}

void UEGTargetingComponent::TargetLockOff()
{
	const bool bWasEnabled = bIsTargetingEnabled;
	AActor* Previous = TargetedActor;
	bIsTargetingEnabled = false;
	TargetedActor = nullptr;
	TargetedActorComponent = nullptr;
	ObstructedTime = 0.f;
	StartRotatingStack = 0.f;
	ConsumedDirection = 0.f;
	Lock.Release();

	UWidgetComponent* Indicator = TargetLockedOnWidgetComponent;
	TargetLockedOnWidgetComponent = nullptr;
	if (IsValid(Indicator))
	{
		Indicator->DestroyComponent();
	}
	if (bWasEnabled)
	{
		OnTargetLockedOff.Broadcast(IsValid(Previous) ? Previous : nullptr);
	}
}

void UEGTargetingComponent::TargetActorWithAxisInput(float AxisValue)
{
	if (!bIsTargetingEnabled)
	{
		return;
	}
	if (!Lock.IsCurrent(OwnerPawn) || !IsValid(TargetedActor) || !IsValid(TargetedActorComponent))
	{
		TargetLockOff();
		return;
	}
	if (!ShouldSwitchTargetActor(AxisValue))
	{
		return;
	}

	const auto Mode = AxisValue < 0.f ? EGTargeting::ESelection::Left : EGTargeting::ESelection::Right;
	if (AActor* Next = FindTarget(Mode))
	{
		APlayerController* Player = Lock.GetController();
		TargetLockOff();
		// An unlock listener may already have chosen a target or changed possession.
		if (!bIsTargetingEnabled && IsValid(Player) && Player == EGTargeting::LocalController(OwnerPawn))
		{
			ConsumedDirection = FMath::Sign(AxisValue);
			TargetLockOn(Next);
		}
	}
}

bool UEGTargetingComponent::ShouldSwitchTargetActor(float AxisValue)
{
	const float Threshold = bEnableStickyTarget ? KINDA_SMALL_NUMBER : FMath::Max(0.f, StartRotatingThreshold);
	if (!FMath::IsFinite(AxisValue) || FMath::Abs(AxisValue) <= Threshold)
	{
		ConsumedDirection = 0.f;
		StartRotatingStack = 0.f;
		return false;
	}

	const float Direction = FMath::Sign(AxisValue);
	if (ConsumedDirection == Direction)
	{
		return false;
	}
	if (bEnableStickyTarget)
	{
		if (StartRotatingStack * AxisValue < 0.f)
		{
			StartRotatingStack = 0.f;
		}
		StartRotatingStack += AxisValue * FMath::Abs(AxisMultiplier);
		if (FMath::Abs(StartRotatingStack) < StickyRotationThreshold)
		{
			return false;
		}
	}
	StartRotatingStack = 0.f;
	ConsumedDirection = Direction;
	return true;
}

void UEGTargetingComponent::CreateAndAttachTargetLockedOnWidgetComponent(AActor* TargetActor)
{
	TargetLockedOnWidgetComponent = NewObject<UWidgetComponent>(TargetActor);
	TargetLockedOnWidgetComponent->SetWidgetClass(UEGTargetingWidget::StaticClass());
	TargetLockedOnWidgetComponent->SetOwnerPlayer(Lock.GetController()->GetLocalPlayer());
	TargetLockedOnWidgetComponent->ComponentTags.Add(FName("TargetSystem.LockOnWidget"));
	TargetLockedOnWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	TargetLockedOnWidgetComponent->SetupAttachment(TargetedActorComponent);
	TargetLockedOnWidgetComponent->SetRelativeLocation(LockedOnWidgetRelativeLocation);
	TargetLockedOnWidgetComponent->SetDrawSize(FVector2D(LockedOnWidgetDrawSize, LockedOnWidgetDrawSize));
	TargetLockedOnWidgetComponent->RegisterComponent();

	if (UEGTargetingWidget* Widget = Cast<UEGTargetingWidget>(TargetLockedOnWidgetComponent->GetWidget()))
	{
		Widget->InitializeTargetWidget(LockedOnWidgetImage, FVector2D(LockedOnWidgetDrawSize, LockedOnWidgetDrawSize));
	}
}

FRotator UEGTargetingComponent::GetControlRotationOnTarget(const AActor* OtherActor) const
{
	const FRotator ControlRotation = Lock.GetController()->GetControlRotation();
	const FVector Offset = OtherActor->GetActorLocation() - OwnerPawn->GetActorLocation();
	const FRotator LookRotation = FRotationMatrix::MakeFromX(Offset).Rotator();
	float Pitch = LookRotation.Pitch;
	if (bAdjustPitchBasedOnDistanceToTarget)
	{
		const float PitchInRange = -(Offset.Size() * PitchDistanceCoefficient + PitchDistanceOffset);
		Pitch += FMath::Clamp(PitchInRange, PitchMin, PitchMax);
	}
	else if (!bIgnoreLookInput)
	{
		Pitch = ControlRotation.Pitch;
	}
	const FRotator TargetRotation(Pitch, LookRotation.Yaw, ControlRotation.Roll);
	return FMath::RInterpTo(ControlRotation, TargetRotation, GetWorld()->GetDeltaSeconds(), 9.f);
}

void UEGTargetingComponent::SetControlRotationOnTarget(AActor* TargetActor) const
{
	const FRotator ControlRotation = GetControlRotationOnTarget(TargetActor);
	if (OnTargetSetRotation.IsBound())
	{
		OnTargetSetRotation.Broadcast(TargetActor, ControlRotation);
	}
	else
	{
		APlayerController* Player = Lock.GetController();
		Player->SetControlRotation(FMath::RInterpTo(Player->GetControlRotation(), ControlRotation,
			GetWorld()->GetDeltaSeconds(), ControlRotationInterpSpeed));
	}
}
