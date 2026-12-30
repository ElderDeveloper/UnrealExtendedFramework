// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EGTargetingSupport.h"
#include "EGTargetingTargetComponent.h"
#include "Components/ActorComponent.h"
#include "UnrealExtendedFramework/Data/EFTraceData.h"
#include "EGTargetingComponent.generated.h"


class UUserWidget;
class UWidgetComponent;
class AController;
class APlayerController;
class UEGTargetingWidget;
class UEGTargetingTargetComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FComponentOnTargetLockedOnOff, AActor*, TargetActor);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FComponentSetRotation, AActor*, TargetActor, FRotator, ControlRotation);

UCLASS(ClassGroup=(Extended), meta=(BlueprintSpawnableComponent))
class UNREALEXTENDEDGAMEPLAY_API UEGTargetingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	// Sets default values for this component's properties
	UEGTargetingComponent();

	
	// Maximum distance from the pawn to an eligible target.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System")
	float MaximumDistanceToEnable = 1200.0f;


	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System")
	float ControlRotationInterpSpeed = 5;
	

	UPROPERTY(EditDefaultsOnly , BlueprintReadWrite , Category= "Target System")
	FSphereTraceStruct TargetActorSearchSphere;
	
	UPROPERTY(EditDefaultsOnly , BlueprintReadWrite , Category= "Target System")
	FLineTraceStruct TargetObstacleLineTrace;

	

	// Whether or not the character rotation should be controlled when Target is locked on.
	//
	// If true, it'll set the value of bUseControllerRotationYaw and bOrientationToMovement variables on Target locked on / off.
	//
	// Set it to true if you want the character to rotate around the locked on target to enable you to setup strafe animations.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System")
	bool bShouldControlRotation = false;

	// Whether to accept pitch input when bAdjustPitchBasedOnDistanceToTarget is disabled
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System")
	bool bIgnoreLookInput = true;

	// The amount of time to break line of sight when actor gets behind an Object.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System")
	float BreakLineOfSightDelay = 2.0f;

	// Lower this value is, easier it will be to switch new target on right or left. Must be < 1.0f if controlling with gamepad stick
	//
	// When using Sticky Feeling feature, it has no effect (see StickyRotationThreshold)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System")
	float StartRotatingThreshold = 0.85f;

	

	// Whether or not the Target LockOn Widget indicator should be drawn and attached automatically.
	//
	// When set to false, this allow you to manually draw the widget for further control on where you'd like it to appear.
	//
	// OnTargetLockedOn and OnTargetLockedOff events can be used for this.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Widget")
	bool bShouldDrawLockedOnWidget = true;

	// No automatic indicator is created without a texture.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Widget")
	UTexture2D* LockedOnWidgetImage;

	//UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Widget")
	UEGTargetingWidget* LockedOnWidget;

	// The Widget Draw Size for the Widget class to use when locked on Target.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Widget")
	float LockedOnWidgetDrawSize = 32.0f;


	// The Socket name to attach the LockedOn Widget.
	//
	// You should use this to configure the Bone or Socket name the widget should be attached to, and allow
	// the widget to move with target character's animation (Ex: spine_03)
	//
	// Set it to None to attach the Widget Component to the Root Component instead of the Mesh.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Widget")
	FName LockedOnWidgetParentSocket = FName("spine_03");

	// The Relative Location to apply on Target LockedOn Widget when attached to a target.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Widget")
	FVector LockedOnWidgetRelativeLocation = FVector(0.0f, 0.0f, 0.0f);

	// Setting this to true will tell the Target System to adjust the Pitch Offset (the Y axis) when locked on,
	// depending on the distance to the target actor.
	//
	// It will ensure that the Camera will be moved up vertically the closer this Actor gets to its target.
	//
	// Formula:
	//
	//   (DistanceToTarget * PitchDistanceCoefficient + PitchDistanceOffset) * -1.0f
	//
	// Then Clamped by PitchMin / PitchMax
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Pitch Offset")
	bool bAdjustPitchBasedOnDistanceToTarget = true;

	
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Pitch Offset")
	float PitchDistanceCoefficient = -0.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Pitch Offset")
	float PitchDistanceOffset = 60.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Pitch Offset")
	float PitchMin = -50.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Pitch Offset")
	float PitchMax = -20.0f;


	
	
	// Set it to true / false whether you want a sticky feeling when switching target
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Sticky Feeling on Target Switch")
	bool bEnableStickyTarget = false;

	// This value gets multiplied to the AxisValue to check against StickyRotationThreshold.
	//
	// Only used when Sticky Target is enabled.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Sticky Feeling on Target Switch")
	float AxisMultiplier = 1.0f;

	// Lower this value is, easier it will be to switch new target on right or left.
	//
	// This is similar to StartRotatingThreshold, but you should set this to a much higher value.
	//
	// Only used when Sticky Target is enabled.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Target System|Sticky Feeling on Target Switch")
	float StickyRotationThreshold = 30.0f;

	

	
	/**
	* Switch to the nearest visible target on the requested side. Send the neutral axis value to rearm.
	*
	* @param AxisValue Pass in the float value of your Input Axis
	*/
	UFUNCTION(BlueprintCallable, Category = "Target System")
	void TargetActorWithAxisInput(float AxisValue);
	
	// Called when a target is locked off, either if it is out of reach (based on MinimumDistanceToEnable) or behind an Object.
	UPROPERTY(BlueprintAssignable, Category = "Target System")
	FComponentOnTargetLockedOnOff OnTargetLockedOff;

	// Called when a target is locked on
	UPROPERTY(BlueprintAssignable, Category = "Target System")
	FComponentOnTargetLockedOnOff OnTargetLockedOn;

	// Setup the control rotation on Tick when a target is locked on.
	//
	// If not implemented, will fallback to default implementation.
	// If this event is implemented, it lets you control the rotation of the character.
	UPROPERTY(BlueprintAssignable, Category = "Target System")
	FComponentSetRotation OnTargetSetRotation;



private:
	UPROPERTY(Transient)
	APawn* OwnerPawn = nullptr;

	UPROPERTY(Transient)
	AActor* TargetedActor = nullptr;

	UPROPERTY(Transient)
	UEGTargetingTargetComponent* TargetedActorComponent = nullptr;

	FEGTargetingLock Lock;
	float ObstructedTime = 0.f;

	UFUNCTION()
	void HandleOwnerControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
	void TargetLockOn(AActor* TargetToLockOn);


	friend class FEGTargetingRegressionTest;

	UPROPERTY(Transient)
	UWidgetComponent* TargetLockedOnWidgetComponent = nullptr;

	bool bIsTargetingEnabled = false;
	float StartRotatingStack = 0.f;
	float ConsumedDirection = 0.f;

	AActor* FindTarget(EGTargeting::ESelection Mode);
	bool ShouldSwitchTargetActor(float AxisValue);
	void CreateAndAttachTargetLockedOnWidgetComponent(AActor* TargetActor);
	FRotator GetControlRotationOnTarget(const AActor* OtherActor) const;
	void SetControlRotationOnTarget(AActor* TargetActor) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

public:


	// Function To Call For Start Targeting Or Stop Targeting  
	UFUNCTION(BlueprintCallable, Category = "Target System")
	void EnableDisableTargeting();

	// Function to call to manually untarget.
	UFUNCTION(BlueprintCallable, Category = "Target System")
	void TargetLockOff();
	

	// Function to get TargetLocked private variable status
	UFUNCTION(BlueprintCallable, Category = "Target System")
	FORCEINLINE bool GetTargetLockedStatus() {	return bIsTargetingEnabled; }

	
	// Returns the reference to currently targeted Actor if any
	UFUNCTION(BlueprintCallable, Category = "Target System")
	FORCEINLINE AActor* GetLockedOnTargetActor() const { return TargetedActor; }

	
	// Returns true / false whether the system is targeting an actor
	UFUNCTION(BlueprintCallable, Category = "Target System")
	FORCEINLINE bool GetIsTargetingEnabled() const { return bIsTargetingEnabled; }
	

};
