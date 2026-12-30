// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "InputActionValue.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "EFInputModifiers.generated.h"

class UEnhancedPlayerInput;
class ULocalPlayer;
struct FEFInputPreferences;

#if !UE_BUILD_SHIPPING
namespace EFInputModifiers
{
	/** Synchronous observations of a single stage. Listeners must copy values and never keep owners alive. */
	DECLARE_MULTICAST_DELEGATE_FourParams(FOnSample, const ULocalPlayer*, const UInputModifier*, const FInputActionValue&, const FInputActionValue&);
	UNREALEXTENDEDFRAMEWORK_API FOnSample& OnSample();
}
#endif

UENUM(BlueprintType)
enum class EEFInputSensitivitySource : uint8
{
	Mouse,
	Wheel,
	Controller
};

/**
 * Add to an Enhanced Input mapping to read the owning local player's applied preferences.
 * Use a mapping rather than an action when the same action mixes mouse and controller inputs.
 * Boolean values and the third component of Axis3D pass through unchanged.
 */
UCLASS(Abstract, EditInlineNew, DefaultToInstanced)
class UNREALEXTENDEDFRAMEWORK_API UEFInputModifierBase : public UInputModifier
{
	GENERATED_BODY()

public:
	/** For a vertical scalar mapping before a swizzle. Ignored on 2D and 3D actions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extended Input")
	bool bVerticalAxis1D = false;

	/** Optional name for the Input Inspector. This need not match an action or key name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extended Input")
	FName TraceLabel;

protected:
	virtual FInputActionValue ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput,
		FInputActionValue CurrentValue, float DeltaTime) override final;

	virtual FVector2D Transform(const FEFInputPreferences& Settings, FVector2D Input,
		const UEnhancedPlayerInput* Player, float DeltaTime) { return Input; }

private:
	friend struct FEFInputModifierTestAccess;
	FInputActionValue Evaluate(const FEFInputPreferences& Settings, FInputActionValue Value,
		const UEnhancedPlayerInput* Player, float DeltaTime);
};

/** Mouse and controller use the global sensitivity multiplied by each axis scale. */
UCLASS(meta = (DisplayName = "Extended Sensitivity"))
class UNREALEXTENDEDFRAMEWORK_API UEFInputModifierSensitivity : public UEFInputModifierBase
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extended Input")
	EEFInputSensitivitySource Source = EEFInputSensitivitySource::Mouse;

protected:
	virtual FVector2D Transform(const FEFInputPreferences& Settings, FVector2D Input,
		const UEnhancedPlayerInput* Player, float DeltaTime) override;
};

UCLASS(meta = (DisplayName = "Extended Invert Axis"))
class UNREALEXTENDEDFRAMEWORK_API UEFInputModifierInvertAxis : public UEFInputModifierBase
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extended Input")
	EEFInputSensitivitySource Source = EEFInputSensitivitySource::Mouse;

protected:
	virtual FVector2D Transform(const FEFInputPreferences& Settings, FVector2D Input,
		const UEnhancedPlayerInput* Player, float DeltaTime) override;
};

/** Map asymmetric stick travel around the measured center to [-1,1]. Apply before dead zones. */
UCLASS(meta = (DisplayName = "Extended Stick Calibration"))
class UNREALEXTENDEDFRAMEWORK_API UEFInputModifierCalibration : public UEFInputModifierBase
{
	GENERATED_BODY()
protected:
	virtual FVector2D Transform(const FEFInputPreferences& Settings, FVector2D Input,
		const UEnhancedPlayerInput* Player, float DeltaTime) override;
};

/** Rescale the interval between inner and outer stick thresholds. Radial mode preserves direction. */
UCLASS(meta = (DisplayName = "Extended Dead Zone"))
class UNREALEXTENDEDFRAMEWORK_API UEFInputModifierDeadZone : public UEFInputModifierBase
{
	GENERATED_BODY()
protected:
	virtual FVector2D Transform(const FEFInputPreferences& Settings, FVector2D Input,
		const UEnhancedPlayerInput* Player, float DeltaTime) override;
};

/** Use a signed exponential or CurveFloat response. A custom curve maps normalized magnitude to magnitude. */
UCLASS(meta = (DisplayName = "Extended Response Curve"))
class UNREALEXTENDEDFRAMEWORK_API UEFInputModifierResponseCurve : public UEFInputModifierBase
{
	GENERATED_BODY()
protected:
	virtual FVector2D Transform(const FEFInputPreferences& Settings, FVector2D Input,
		const UEnhancedPlayerInput* Player, float DeltaTime) override;
};

/** Accelerate relative mouse deltas according to movement per second. */
UCLASS(meta = (DisplayName = "Extended Mouse Acceleration"))
class UNREALEXTENDEDFRAMEWORK_API UEFInputModifierAcceleration : public UEFInputModifierBase
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extended Input", meta = (ClampMin = "1"))
	float UnitsPerSecondAtMaxGain = 800.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extended Input", meta = (ClampMin = "1", ClampMax = "10"))
	float MaxGain = 2.f;

protected:
	virtual FVector2D Transform(const FEFInputPreferences& Settings, FVector2D Input,
		const UEnhancedPlayerInput* Player, float DeltaTime) override;
};

/** Exponential filter on mouse velocity. Returning to rest clears the filter immediately. */
UCLASS(meta = (DisplayName = "Extended Mouse Smoothing"))
class UNREALEXTENDEDFRAMEWORK_API UEFInputModifierSmoothing : public UEFInputModifierBase
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Extended Input", meta = (ClampMin = "0", ClampMax = "1", Units = "s"))
	float TimeConstant = 0.04f;

protected:
	virtual FVector2D Transform(const FEFInputPreferences& Settings, FVector2D Input,
		const UEnhancedPlayerInput* Player, float DeltaTime) override;

private:
	TWeakObjectPtr<const UEnhancedPlayerInput> PreviousPlayer;
	FVector2D Velocity = FVector2D::ZeroVector;
	uint64 PreviousFrame = 0;
	bool bFiltering = false;
};

/**
 * Place on a Boolean action. Bind Started and Completed for activation and deactivation.
 * The trigger controls action state only. The raw key value still reflects the physical key.
 */
UCLASS(meta = (DisplayName = "Extended Hold or Toggle"))
class UNREALEXTENDEDFRAMEWORK_API UEFInputTriggerHoldOrToggle : public UInputTrigger
{
	GENERATED_BODY()
public:
	UEFInputTriggerHoldOrToggle();

protected:
	virtual ETriggerState UpdateState_Implementation(const UEnhancedPlayerInput* PlayerInput,
		FInputActionValue ModifiedValue, float DeltaTime) override;

private:
	friend struct FEFInputModifierTestAccess;
	ETriggerState Advance(bool bPressed, bool bToggle);
	TWeakObjectPtr<const UEnhancedPlayerInput> PreviousPlayer;
	bool bPreviousToggle = false;
	bool bWasPressed = false;
	bool bLatched = false;
};
