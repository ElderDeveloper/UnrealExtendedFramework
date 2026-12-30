// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "UnrealExtendedGameplayEditor/Placement/EGPlacementEditorLibrary.h"
#include "Engine/StaticMesh.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEGPlacementFitTest, "UnrealExtendedGameplay.Placement.EditorFit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGPlacementFitTest::RunTest(const FString& Parameters)
{
	auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Engine cube"), Cube)) return false;
	const FTransform Relative(FRotator(0, 90, 0), FVector(10, 20, 30), FVector(-2, 1, 3));
	const FBox Expected = Cube->GetBoundingBox().TransformBy(Relative).ExpandBy(2.);
	FEGPlacementShape Shape;
	float Offset = 0.f;
	for (const auto Source : { EEGPlacementFitSource::Bounds, EEGPlacementFitSource::SimpleCollision })
	{
		if (!TestTrue(TEXT("Mesh fitted"), UEGPlacementEditorLibrary::FitShapeFromStaticMesh(
			Cube, Relative, Source, 2.f, Shape, Offset))) return false;
		const FBox Bounds = Shape.GetLocalBounds();
		TestTrue(TEXT("Rotated mirrored bounds and padding"),
			Bounds.Min.Equals(Expected.Min, 0.01) && Bounds.Max.Equals(Expected.Max, 0.01));
		TestTrue(TEXT("Bottom at contact"), FMath::Abs(Offset + Expected.Min.Z) < 0.01);
	}
	FEGPlacementSpec Spec;
	Spec.Shape.Clearance.AddDefaulted();
	FEGPlacementVisual Visual;
	auto& Part = Visual.Meshes.AddDefaulted_GetRef();
	Part.StaticMesh = Cube;
	Part.RelativeTransform = Relative;
	TestTrue(TEXT("Fit visual"), UEGPlacementEditorLibrary::FitSpecFromVisual(Spec, Visual, EEGPlacementFitSource::Bounds, 2.f));
	TestEqual(TEXT("One box"), Spec.Shape.Footprint.Num(), 1);
	TestTrue(TEXT("Discard stale clearance"), Spec.Shape.Clearance.IsEmpty());
	TestTrue(TEXT("Visual offset agrees with mesh"), FMath::Abs(Spec.ContactOffset + Expected.Min.Z) < 0.01);
	TestFalse(TEXT("Missing mesh rejected"), UEGPlacementEditorLibrary::FitShapeFromStaticMesh(
		nullptr, Relative, EEGPlacementFitSource::Bounds, 2.f, Shape, Offset));
	TestTrue(TEXT("Missing mesh clears prior fit"), Shape.IsEmpty() && Offset == 0.f);
	return true;
}

#endif
