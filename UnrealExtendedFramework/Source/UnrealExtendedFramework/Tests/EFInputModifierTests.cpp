// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/Modifiers/EFInputModifiers.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Curves/CurveFloat.h"
#include "Misc/AutomationTest.h"
#include "Systems/Input/EFInputPreferencesSubsystem.h"

/** Run each real modifier with a deterministic settings snapshot, without requiring a physical device. */
struct FEFInputModifierTestAccess
{
	static FInputActionValue Apply(UEFInputModifierBase* Modifier, const FEFInputPreferences& P,
		FInputActionValue Raw, float Seconds = 1.f / 60.f)
	{
		return Modifier->Evaluate(P, Raw, nullptr, Seconds);
	}

	static ETriggerState Step(UEFInputTriggerHoldOrToggle* Trigger, bool bDown, bool bToggle)
	{
		return Trigger->Advance(bDown, bToggle);
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputModifierAxesTest, "UnrealExtendedFramework.Input.ModifierAxes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFInputModifierAxesTest::RunTest(const FString&)
{
	using FAccess = FEFInputModifierTestAccess;
	auto* Scale = NewObject<UEFInputModifierSensitivity>();
	auto* Invert = NewObject<UEFInputModifierInvertAxis>();
	FEFInputPreferences P;
	P.MouseSensitivity = 2.f;
	P.MouseSensitivityX = 0.5f;
	P.MouseSensitivityY = 3.f;
	P.bReverseMouseY = true;
	const auto Boolean = FAccess::Apply(Scale, P, FInputActionValue(true));
	TestTrue(TEXT("Boolean values stay digital"), Boolean.GetValueType() == EInputActionValueType::Boolean && Boolean.Get<bool>());
	Scale->bVerticalAxis1D = Invert->bVerticalAxis1D = true;
	const auto Vertical = FAccess::Apply(Invert, P, FAccess::Apply(Scale, P, FInputActionValue(0.25f)));
	TestTrue(TEXT("Scalar vertical axis before swizzle"), Vertical.GetValueType() == EInputActionValueType::Axis1D &&
		FMath::IsNearlyEqual(Vertical.Get<float>(), -1.5f));

	const auto Vector = FAccess::Apply(Scale, P, FInputActionValue(FVector(1, 2, 3)));
	TestTrue(TEXT("3D keeps Z"), Vector.GetValueType() == EInputActionValueType::Axis3D &&
		Vector.Get<FVector>().Equals(FVector(1, 12, 3)));
	P.MouseWheelSensitivity = 0.25f;
	Scale->Source = EEFInputSensitivitySource::Wheel;
	TestEqual(TEXT("Wheel scale is independent"), FAccess::Apply(Scale, P, FInputActionValue(-2.f)).Get<float>(), -0.5f);

	P.ControllerSensitivity = 2.f;
	P.ControllerSensitivityX = 3.f;
	P.ControllerSensitivityY = 0.5f;
	P.bInvertControllerX = true;
	Scale->Source = Invert->Source = EEFInputSensitivitySource::Controller;
	const auto Pad = FAccess::Apply(Invert, P, FAccess::Apply(Scale, P, FInputActionValue(FVector2D(1, 1))));
	TestTrue(TEXT("Independent gamepad XY and inversion"), Pad.GetValueType() == EInputActionValueType::Axis2D &&
		Pad.Get<FVector2D>().Equals(FVector2D(-6, 1)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputModifierShapeTest, "UnrealExtendedFramework.Input.ModifierShape",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFInputModifierShapeTest::RunTest(const FString&)
{
	FEFInputPreferences P;
	auto Apply = [&](UEFInputModifierBase* Modifier, FVector2D XY)
	{
		return FEFInputModifierTestAccess::Apply(Modifier, P, FInputActionValue(XY)).Get<FVector2D>();
	};
	auto* Zone = NewObject<UEFInputModifierDeadZone>();
	auto* Curve = NewObject<UEFInputModifierResponseCurve>();
	auto* Calibration = NewObject<UEFInputModifierCalibration>();
	TestTrue(TEXT("No dead zone leaves even the diagonal untouched"), Apply(Zone, FVector2D(1, 1)).Equals(FVector2D(1, 1)));
	P.StickCenter = FVector2D(0.1, -0.1);
	P.StickNegativeRange = FVector2D(0.8, 0.6);
	P.StickPositiveRange = FVector2D(0.5, 0.9);
	TestTrue(TEXT("Measured resting position"), Apply(Calibration, P.StickCenter).IsZero());
	TestTrue(TEXT("Asymmetric travel"), Apply(Calibration, FVector2D(-0.3, 0.8)).Equals(FVector2D(-0.5, 1), 0.0001));

	P.ControllerDeadzone = 0.25f;
	P.ControllerOuterDeadzone = 0.75f;
	TestTrue(TEXT("Inner boundary is silent"), Apply(Zone, FVector2D(0.25, 0)).IsZero());
	TestTrue(TEXT("Radial saturation preserves direction"), Apply(Zone, FVector2D(0.6, -0.8)).Equals(FVector2D(0.6, -0.8), 0.0001));
	P.bRadialDeadzone = false;
	TestTrue(TEXT("Axial remapping preserves signs"), Apply(Zone, FVector2D(-0.5, 0.8)).Equals(FVector2D(-0.5, 1), 0.0001));
	P.ControllerOuterDeadzone = P.ControllerDeadzone;
	TestTrue(TEXT("Degenerate range bypassed"), Apply(Zone, FVector2D(0.1, 0.5)).Equals(FVector2D(0.1, 0.5)));

	P.ControllerCurve = EEFInputResponseCurve::Exponential;
	P.ControllerExponent = 2.f;
	TestTrue(TEXT("Signed exponential"), Apply(Curve, FVector2D(-0.5, 0.25)).Equals(FVector2D(-0.25, 0.0625), 0.0001));
	P.ControllerCurve = EEFInputResponseCurve::Custom;
	TestTrue(TEXT("Missing curve preserves input"), Apply(Curve, FVector2D(0.8, -0.4)).Equals(FVector2D(0.8, -0.4)));
	P.CustomCurve = NewObject<UCurveFloat>();
	P.CustomCurve->FloatCurve.AddKey(0.f, 0.2f);
	P.CustomCurve->FloatCurve.AddKey(0.5f, 0.8f);
	TestTrue(TEXT("Curve never invents motion at zero"), Apply(Curve, FVector2D(0, -0.5)).Equals(FVector2D(0, -0.8), 0.0001));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputModifierTimeTest, "UnrealExtendedFramework.Input.ModifierTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFInputModifierTimeTest::RunTest(const FString&)
{
	FEFInputPreferences P;
	auto Apply = [&](UEFInputModifierBase* Modifier, float Raw, float Seconds)
	{
		return FEFInputModifierTestAccess::Apply(Modifier, P, FInputActionValue(Raw), Seconds).Get<float>();
	};
	auto* Acceleration = NewObject<UEFInputModifierAcceleration>();
	auto* Filter = NewObject<UEFInputModifierSmoothing>();
	TestEqual(TEXT("Acceleration off by default"), Apply(Acceleration, 4.f, 0.01f), 4.f);
	P.bMouseAcceleration = true;
	TestTrue(TEXT("Same speed gives same acceleration"), FMath::IsNearlyEqual(Apply(Acceleration, 4.f, 0.01f) * 2.f,
		Apply(Acceleration, 8.f, 0.02f)));
	TestEqual(TEXT("Pause never divides by zero"), Apply(Acceleration, 1.f, 0.f), 1.f);
	P.bMouseSmoothing = true;
	Apply(Filter, 1.f, 0.01f);
	const float Filtered = Apply(Filter, 3.f, 0.01f);
	TestTrue(TEXT("Velocity blends"), Filtered > 1.f && Filtered < 3.f);
	TestEqual(TEXT("Rest clears filter"), Apply(Filter, 0.f, 0.01f), 0.f);
	TestTrue(TEXT("No previous motion after rest"), FMath::IsNearlyEqual(Apply(Filter, -2.f, 0.01f), -2.f));

	auto* Trigger = NewObject<UEFInputTriggerHoldOrToggle>();
	auto Active = [&](bool bPressed, bool bToggle)
	{
		return FEFInputModifierTestAccess::Step(Trigger, bPressed, bToggle) == ETriggerState::Triggered;
	};
	TestTrue(TEXT("Hold follows key"), Active(true, false) && !Active(false, false));
	TestTrue(TEXT("Toggle persists once per press"), Active(true, true) && Active(true, true) && Active(false, true));
	TestTrue(TEXT("Next press turns off"), !Active(true, true) && !Active(false, true));
	TestTrue(TEXT("Switching to hold drops latch"), Active(true, true) && !Active(false, false) && !Active(false, true));
	return true;
}
#endif
