// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"
#include "Engine/World.h"
#include "UnrealExtendedGameplay/Systems/Placement/Core/EGPlacementEvaluator.h"
#include "UnrealExtendedGameplay/Systems/Placement/Core/EGPlacementMath.h"
#include "UnrealExtendedGameplay/Systems/Placement/Profile/EGPlacementProfile.h"
#include "UnrealExtendedGameplay/Systems/Placement/Rules/EGPlacementRules_Authority.h"
#include "UnrealExtendedGameplay/Systems/Placement/Rules/EGPlacementRules_Region.h"
#include "UnrealExtendedGameplay/Systems/Placement/Solvers/EGPlacementSolvers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGPlacementGeometryTest, "UnrealExtendedGameplay.Placement.Geometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGPlacementGeometryTest::RunTest(const FString& Parameters)
{
	using namespace EGPlacementMath;
	const FQuat Frame(FVector::UpVector, 0.8);
	for (const FVector& Up : { FVector::UpVector, FVector::ForwardVector, -FVector::UpVector })
	{
		const FQuat Pose = MakeRotation(Frame, Up, 37.f);
		TestTrue(TEXT("Surface normal is retained"), Pose.GetUpVector().Equals(Up, 1.e-5));
		TestTrue(TEXT("Spin round trip"), FMath::IsNearlyEqual(ExtractSpin(Pose, Frame, Up), 37.f, 0.01f));
	}
	const FTransform Grid(Frame, FVector(21, 7, 9));
	const FVector Snapped = SnapToGrid(Grid.TransformPosition(FVector(9, -12, 2)), Grid, FVector(10), FVector::ZeroVector, 2);
	TestTrue(TEXT("Grid skips the support axis"), Grid.InverseTransformPosition(Snapped).Equals(FVector(10,-10,2), 0.001));

	const FEGPlacementOrientedBox A(FVector::ZeroVector, Frame, FVector(10, 1, 1));
	FEGPlacementOrientedBox B(Frame.RotateVector(FVector(0, 2, 0)), Frame, A.Extent);
	TestTrue(TEXT("Oriented faces touching count"), BoxesIntersect(A, B));
	B.Center += Frame.RotateVector(FVector(0, 0.1, 0));
	TestFalse(TEXT("Separation despite overlapping world bounds"), BoxesIntersect(A, B));
	TestTrue(TEXT("Margin bridges a small gap"), BoxesIntersect(A, B, 0.2));
	TestFalse(TEXT("Protruding corner prevents containment"), BoxContainsBox(A, B));
	TestTrue(TEXT("A box contains itself"), BoxContainsBox(A, A));

	const auto Rect = [](double Left, double Right)
	{
		return FPolygon2D{ FVector2D(Left, 0), FVector2D(Right, 0), FVector2D(Right, 10), FVector2D(Left, 10) };
	};
	const FPolygon2D Footprint = Rect(0, 10);
	TestTrue(TEXT("Two regions meet on a seam"), IsCoveredByUnion(Footprint, {Rect(0, 5), Rect(5, 10)}));
	TestTrue(TEXT("Overlapping regions cover once"), IsCoveredByUnion(Footprint, {Rect(0, 7), Rect(4, 10)}));
	TestFalse(TEXT("Thin hole between covered corners"), IsCoveredByUnion(Footprint, {Rect(0, 4.99), Rect(5.01, 10)}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGPlacementDecisionTest, "UnrealExtendedGameplay.Placement.Decision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGPlacementDecisionTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	FEGPlacementContext Context;
	Context.World = Game.GetWorld();
	if (!TestNotNull(TEXT("Test world"), Game.GetWorld())) return false;
	auto* Profile = NewObject<UEGPlacementProfile>();
	auto* Solver = NewObject<UEGPlacementSolver_ExactPose>(Profile);
	Solver->bMeasureSupport = false;
	Profile->Solver = Solver;
	Profile->Rules.Add(NewObject<UEGPlacementRule_RegionExclusion>(Profile));
	Profile->Rules.Add(NewObject<UEGPlacementRule_ClaimMatch>(Profile));
	FEGPlacementSpec Spec;
	Spec.Shape.Footprint.AddDefaulted();
	FEGPlacementIntent Intent;
	Intent.Pose = FTransform(FRotator(0, 37, 0), FVector(10, 5, 2));
	const FEGPlacementState First = EGPlacement::SolvePose(Profile, Spec, Intent, Context);
	Intent.Pose = First.Pose;
	FEGPlacementState State = EGPlacement::SolvePose(Profile, Spec, Intent, Context);
	TestTrue(TEXT("Solving an exact pose twice preserves it"), First.SolveStatus == EEGPlacementStatus::Valid
		&& State.SolveStatus == EEGPlacementStatus::Valid && State.Pose.Equals(First.Pose));
	auto Validate = [&]() { return EGPlacement::ValidatePose(Profile, Spec, Intent, State, Context); };
	State.bAreaAvailable = false;
	Intent.Claims.bHasClaims = true;
	Intent.Claims.Orientation = EEGPlacementOrientation::Wall;
	Intent.Pose.AddToTranslation(FVector(5, 0, 0));
	TestTrue(TEXT("Preview waits for regions without enforcing claims"), Validate().Status == EEGPlacementStatus::Pending);
	Context.Scope = EEGPlacementScope::Authority;
	const FEGPlacementEvaluation Refused = Validate();
	TestTrue(TEXT("A failed claim wins over a pending region"), Refused.Status == EEGPlacementStatus::Invalid);
	TestEqual(TEXT("Report both mismatches"), Refused.ClaimMismatches,
		static_cast<int32>(EEGPlacementClaimMismatch::Orientation | EEGPlacementClaimMismatch::Pose));
	Intent.Pose = State.Pose;
	Intent.Claims.Orientation = State.Orientation;
	TestTrue(TEXT("Matching claim still waits for regions"), Validate().Status == EEGPlacementStatus::Pending);
	State.bAreaAvailable = true;
	TestTrue(TEXT("No exclusion and matching claims"), Validate().Status == EEGPlacementStatus::Valid);
	return true;
}

#endif
