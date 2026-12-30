// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/EFInputPreferencesSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Curves/CurveFloat.h"
#include "ModularSettings/Settings/Examples/EFInputSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputPreferencesTest, "UnrealExtendedFramework.Input.Preferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFInputPreferencesTest::RunTest(const FString&)
{
	FEFInputPreferences Local, Other;
	auto* Row = NewObject<UEFControllerSensitivityXSetting>();
	Row->SaveCurrentValue();
	Row->SetValue(2.0f);
	TestTrue(TEXT("New player ignores a draft"), Local.Set(*Row, true) && Local.ControllerSensitivityX == 1.f);
	TestTrue(TEXT("Commit X"), Local.Set(*Row, false) && Local.ControllerSensitivityX == 2.f);
	TestTrue(TEXT("Independent axes and players"), Other.ControllerSensitivityX == 1.f && Local.ControllerSensitivityY == 1.f);
	Local.ControllerCurve = EEFInputResponseCurve::Custom;
	TestFalse(TEXT("Require a custom curve"), Local.IsValid());
	Local.CustomCurve = NewObject<UCurveFloat>();
	TestTrue(TEXT("Valid curve"), Local.IsValid());
	Local.StickPositiveRange = FVector2D(1.6, 1.0);
	TestFalse(TEXT("Reject a device profile with impossible travel"), Local.IsValid());
	Local.StickPositiveRange = FVector2D(1, 1);
	Local.StickCenter = FVector2D(0.7, 0);
	TestFalse(TEXT("The saved center must also pass calibration start checks"), Local.IsValid());
	Local.StickCenter = FVector2D::ZeroVector;
	Local.ControllerOuterDeadzone = 0.1f;
	TestFalse(TEXT("Invalid outer threshold"), Local.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFStickCalibrationTest, "UnrealExtendedFramework.Input.Calibration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFStickCalibrationTest::RunTest(const FString&)
{
	FEFInputPreferences P;
	FEFStickCalibration C;
	TestFalse(TEXT("Reject off-center start"), C.Start(FVector2D(1, 0)));
	TestTrue(TEXT("Start"), C.Start(FVector2D(.1, 0)));
	TestFalse(TEXT("Out of range sample"), C.Sample(FVector2D(1.1, 0)));
	C.Sample(FVector2D(1, 1));
	TestFalse(TEXT("Incomplete"), C.Finish(P, true));
	TestTrue(TEXT("No partial writes"), P.StickCenter.IsZero());
	C.Start(FVector2D(.1, 0));
	C.Sample(FVector2D(-.7, -1));
	C.Sample(FVector2D(1, .9));
	TestTrue(TEXT("Commit"), C.Finish(P, true) && P.IsValid());
	TestTrue(TEXT("Asymmetric extents"), P.StickNegativeRange.Equals(FVector2D(.8, 1)) &&
		P.StickPositiveRange.Equals(FVector2D(.9, .9)));
	TestFalse(TEXT("Stop sampling after commit"), C.Sample(FVector2D::ZeroVector));
	C.Start(FVector2D::ZeroVector);
	C.Sample(FVector2D(-1, -1));
	C.Sample(FVector2D(1, 1));
	TestFalse(TEXT("Discard"), C.Finish(P, false));
	TestTrue(TEXT("Previous center retained"), P.StickCenter.Equals(FVector2D(.1, 0)));
	return true;
}
#endif
