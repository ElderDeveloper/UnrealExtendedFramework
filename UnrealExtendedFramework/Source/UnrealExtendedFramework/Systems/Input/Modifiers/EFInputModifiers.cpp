// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/Modifiers/EFInputModifiers.h"

#include "Curves/CurveFloat.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/PlayerController.h"
#include "Systems/Input/EFInputPreferencesSubsystem.h"

namespace EFInputModifiers
{
	static ULocalPlayer* FindPlayer(const UEnhancedPlayerInput* Input)
	{
		const auto* Controller = Input ? Cast<APlayerController>(Input->GetOuter()) : nullptr;
		return Controller ? Controller->GetLocalPlayer() : nullptr;
	}

#if !UE_BUILD_SHIPPING
	FOnSample& OnSample()
	{
		static FOnSample Delegate;
		return Delegate;
	}
#endif

	/** Shape either the stick length or two independent scalar magnitudes. */
	template<typename FResponse>
	static FVector2D Shape(FVector2D Input, bool bRadial, FResponse Response)
	{
		if (bRadial)
		{
			const double Length = Input.Size();
			return Length > UE_SMALL_NUMBER ? Input * (Response(Length) / Length) : FVector2D::ZeroVector;
		}

		auto Axis = [&](double Value)
		{
			return Value == 0.0 ? 0.0 : FMath::Sign(Value) * Response(FMath::Abs(Value));
		};
		return FVector2D(Axis(Input.X), Axis(Input.Y));
	}
}

FInputActionValue UEFInputModifierBase::ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput,
	FInputActionValue CurrentValue, float DeltaTime)
{
	const auto* Player = EFInputModifiers::FindPlayer(PlayerInput);
	const auto* Service = Player ? Player->GetSubsystem<UEFInputPreferencesSubsystem>() : nullptr;
	if (!Service) return CurrentValue;

	const auto Output = Evaluate(Service->GetPreferences(), CurrentValue, PlayerInput, DeltaTime);
#if !UE_BUILD_SHIPPING
	if (EFInputModifiers::OnSample().IsBound())
		EFInputModifiers::OnSample().Broadcast(Player, this, CurrentValue, Output);
#endif
	return Output;
}

FInputActionValue UEFInputModifierBase::Evaluate(const FEFInputPreferences& Settings, FInputActionValue Value,
	const UEnhancedPlayerInput* Player, float DeltaTime)
{
	const EInputActionValueType Type = Value.GetValueType();
	if (Type == EInputActionValueType::Boolean) return Value;

	// Enhanced Input zero-fills absent axes. Preserve the original type even when all axes are zero.
	const FVector Raw = Value.Get<FVector>();
	const bool bYOnly = Type == EInputActionValueType::Axis1D && bVerticalAxis1D;
	const FVector2D XY = bYOnly ? FVector2D(0, Raw.X) : FVector2D(Raw.X, Raw.Y);
	const FVector2D Output = Transform(Settings, XY, Player, DeltaTime);
	if (Output.ContainsNaN()) return Value;
	if (Type == EInputActionValueType::Axis1D) return FInputActionValue(float(bYOnly ? Output.Y : Output.X));
	if (Type == EInputActionValueType::Axis2D) return FInputActionValue(Output);
	return FInputActionValue(FVector(Output.X, Output.Y, Raw.Z));
}

FVector2D UEFInputModifierSensitivity::Transform(const FEFInputPreferences& P, FVector2D Input,
	const UEnhancedPlayerInput*, float)
{
	switch (Source)
	{
	case EEFInputSensitivitySource::Controller:
		return Input * FVector2D(P.ControllerSensitivityX, P.ControllerSensitivityY) * P.ControllerSensitivity;
	case EEFInputSensitivitySource::Wheel:
		return Input * P.MouseWheelSensitivity;
	default:
		return Input * FVector2D(P.MouseSensitivityX, P.MouseSensitivityY) * P.MouseSensitivity;
	}
}

FVector2D UEFInputModifierInvertAxis::Transform(const FEFInputPreferences& P, FVector2D Input,
	const UEnhancedPlayerInput*, float)
{
	if (Source == EEFInputSensitivitySource::Controller)
	{
		if (P.bInvertControllerX) Input.X = -Input.X;
		if (P.bInvertControllerY) Input.Y = -Input.Y;
	}
	else if (Source == EEFInputSensitivitySource::Mouse && P.bReverseMouseY) Input.Y = -Input.Y;
	return Input;
}

FVector2D UEFInputModifierCalibration::Transform(const FEFInputPreferences& P, FVector2D Input,
	const UEnhancedPlayerInput*, float)
{
	// UE flushes inactive or disconnected mappings to zero. An offset must not wake them back up.
	if (Input.IsZero()) return Input;
	auto Calibrate = [](double Value, double Center, double Negative, double Positive)
	{
		const double Range = Value < Center ? Negative : Positive;
		return Range > UE_SMALL_NUMBER ? FMath::Clamp((Value - Center) / Range, -1.0, 1.0) : Value;
	};
	return FVector2D(Calibrate(Input.X, P.StickCenter.X, P.StickNegativeRange.X, P.StickPositiveRange.X),
		Calibrate(Input.Y, P.StickCenter.Y, P.StickNegativeRange.Y, P.StickPositiveRange.Y));
}

FVector2D UEFInputModifierDeadZone::Transform(const FEFInputPreferences& P, FVector2D Input,
	const UEnhancedPlayerInput*, float)
{
	const double Lower = P.ControllerDeadzone;
	const double Upper = P.ControllerOuterDeadzone;
	if (Upper <= Lower || (Lower == 0.0 && Upper == 1.0)) return Input;
	return EFInputModifiers::Shape(Input, P.bRadialDeadzone, [Lower, Upper](double Magnitude)
	{
		return FMath::Clamp((Magnitude - Lower) / (Upper - Lower), 0.0, 1.0);
	});
}

FVector2D UEFInputModifierResponseCurve::Transform(const FEFInputPreferences& P, FVector2D Input,
	const UEnhancedPlayerInput*, float)
{
	if (P.ControllerCurve == EEFInputResponseCurve::Linear) return Input;
	const UCurveFloat* Curve = P.ControllerCurve == EEFInputResponseCurve::Custom ? P.CustomCurve.Get() : nullptr;
	if (P.ControllerCurve == EEFInputResponseCurve::Custom && !IsValid(Curve)) return Input;
	return EFInputModifiers::Shape(Input, P.bRadialDeadzone, [&P, Curve](double Magnitude)
	{
		const float Normalized = float(FMath::Min(Magnitude, 1.0));
		const float Mapped = Curve ? Curve->GetFloatValue(Normalized) : FMath::Pow(Normalized, P.ControllerExponent);
		return FMath::IsFinite(Mapped) ? double(FMath::Clamp(Mapped, 0.f, 1.f)) : Magnitude;
	});
}

FVector2D UEFInputModifierAcceleration::Transform(const FEFInputPreferences& P, FVector2D Input,
	const UEnhancedPlayerInput*, float DeltaTime)
{
	if (!P.bMouseAcceleration || !FMath::IsFinite(DeltaTime) || DeltaTime <= UE_SMALL_NUMBER) return Input;
	const double Speed = Input.Size() / DeltaTime;
	const double Alpha = FMath::Min(1.0, Speed / FMath::Max(1.f, UnitsPerSecondAtMaxGain));
	return Input * (1.0 + Alpha * (FMath::Clamp(MaxGain, 1.f, 10.f) - 1.f));
}

FVector2D UEFInputModifierSmoothing::Transform(const FEFInputPreferences& P, FVector2D Input,
	const UEnhancedPlayerInput* Player, float DeltaTime)
{
	if (!P.bMouseSmoothing || TimeConstant <= 0.f || !FMath::IsFinite(DeltaTime) || DeltaTime <= UE_SMALL_NUMBER || Input.IsZero())
	{
		bFiltering = false;
		return Input;
	}

	const FVector2D CurrentVelocity = Input / DeltaTime;
	if (bFiltering && PreviousPlayer.Get() == Player && GFrameCounter <= PreviousFrame + 1)
	{
		const double Weight = 1.0 - FMath::Exp(-DeltaTime / TimeConstant);
		Velocity += (CurrentVelocity - Velocity) * Weight;
	}
	else Velocity = CurrentVelocity;
	bFiltering = true;
	PreviousPlayer = Player;
	PreviousFrame = GFrameCounter;
	return Velocity * DeltaTime;
}

UEFInputTriggerHoldOrToggle::UEFInputTriggerHoldOrToggle()
{
	// Continue evaluating while a toggled-on action's physical key is up.
	bShouldAlwaysTick = true;
}

ETriggerState UEFInputTriggerHoldOrToggle::UpdateState_Implementation(const UEnhancedPlayerInput* PlayerInput,
	FInputActionValue ModifiedValue, float)
{
	if (PreviousPlayer.Get() != PlayerInput)
	{
		PreviousPlayer = PlayerInput;
		bLatched = bWasPressed = bPreviousToggle = false;
	}
	const auto* Player = EFInputModifiers::FindPlayer(PlayerInput);
	const auto* Service = Player ? Player->GetSubsystem<UEFInputPreferencesSubsystem>() : nullptr;
	return Advance(IsActuated(ModifiedValue), Service && Service->GetPreferences().bToggleInsteadOfHold);
}

ETriggerState UEFInputTriggerHoldOrToggle::Advance(bool bPressed, bool bToggle)
{
	if (!bToggle || !bPreviousToggle) bLatched = false;
	if (bToggle && bPressed && !bWasPressed) bLatched = !bLatched;
	bPreviousToggle = bToggle;
	bWasPressed = bPressed;
	return (bToggle ? bLatched : bPressed) ? ETriggerState::Triggered : ETriggerState::None;
}
