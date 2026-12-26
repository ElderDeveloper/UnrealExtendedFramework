// Copyright Moon Punch Games. All Rights Reserved.

#include "Rendering/Tests/EAnimSurfaceTest.h"

#if WITH_DEV_AUTOMATION_TESTS && !UE_SERVER
#include "Motion/EAnimMotion.h"
#include "Misc/AutomationTest.h"
#include "ShaderCore.h"
#include "PSOPrecache.h"
#include "Engine/World.h"
#include "Rendering/EAnimSurfaceStream.h"
#include "Rendering/EAnimGarmentSurface.h"
#include "EAnimProviders.h"
#include "EAnimSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimSurfaceBatchTest, "UnrealExtendedAnimation.Render.SurfaceBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimSurfaceBatchTest::RunTest(const FString&)
{
	UEAnimRigBinding* Rig = NewObject<UEAnimRigBinding>();
	UEAnimMotionBank* Bank = NewObject<UEAnimMotionBank>();
	UEAnimPart* Part = NewObject<UEAnimPart>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) || !FEAnimMotion::MakeFixturePart(*Rig, *Part, Error))
	{
		AddError(Error);
		return false;
	}

	UEAnimSurfaceComponent* Surface = NewObject<UEAnimSurfaceComponent>();
	if (!Surface->Configure(Bank, {Part}, Error))
	{
		AddError(Error);
		return false;
	}
	FEAnimSurfaceFrame Frame;
	Frame.Base = TEXT("move");
	Frame.BaseSeconds = 0.5;
	TArray<FEAnimSurfaceFrame> Inputs;
	for (int32 I = 0; I < 10000; ++I)
	{
		Frame.InstanceId = I;
		Frame.Placement.SetTranslation(FVector((I % 100) * 150, I / 100 * 150, 0));
		Frame.Morph = I % 2;
		Frame.BaseSeconds = (I % 16) / 16.0;
		Inputs.Add(Frame);
	}
	EAnimRender::FMesh Mesh;
	EAnimRender::FFrame Packed;
	if (!EAnimSurfaceTest::Pack(*Bank, Part, Inputs, true, Mesh, Packed, Error))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("Shared clock count independent of placement and shape"), Packed.PoseCount, 16);
	TestEqual(TEXT("Distinct placements"), Packed.InstanceCount, 10000);
	TestTrue(TEXT("Direct pack"), EAnimSurfaceTest::Pack(*Bank, Part, Inputs, false, Mesh, Packed, Error));
	TestEqual(TEXT("Direct palette count"), Packed.PoseCount, 10000);
	TestTrue(TEXT("Batch accepted"), Surface->SubmitBatch(Inputs, true, Error));
	TestTrue(TEXT("Whole cell visible to culling"), Surface->CalcBounds(FTransform::Identity).GetBox().IsInside(Frame.Placement.GetLocation()));
	TestFalse(TEXT("Missing replacement refused"), Surface->Configure(Bank, {nullptr}, Error));
	TestEqual(TEXT("Original body and prop preserved"), Surface->GetNumMaterials(), 2);
	TestTrue(TEXT("Compatible part swap"), Surface->Configure(Bank, {Part, Part}, Error));
	TestEqual(TEXT("Both section sets"), Surface->GetNumMaterials(), 4);
	TestTrue(TEXT("Batch bounds preserved on part swap"), Surface->CalcBounds(FTransform::Identity).GetBox().IsInside(Frame.Placement.GetLocation()));
	TestFalse(TEXT("Ambiguous identity refused"), Surface->SubmitBatch({Frame, Frame}, true, Error));
	Frame.Mask.Add(1);
	TestFalse(TEXT("Partial mask rejected"), Surface->SubmitFrame(Frame, Error));
	Frame.Mask.Reset();
	Frame.Overlay = TEXT("missing");
	TestFalse(TEXT("Missing overlay rejected"), Surface->SubmitFrame(Frame, Error));
	Frame.Overlay = NAME_None;
	Frame.MorphId = TEXT("unbound");
	TestFalse(TEXT("Foreign face control rejected"), Surface->SubmitFrame(Frame, Error));
	Frame.MorphId = Part->Shape;
	Frame.Overlay = TEXT("missing");
	Frame.ComponentPose.Add(FTransform::Identity);
	TestFalse(TEXT("Incomplete component pose rejected"), Surface->SubmitFrame(Frame, Error));
	Frame.ComponentPose.Init(FTransform::Identity, Rig->Joints.Num());
	TestTrue(TEXT("Private component pose bypasses missing take"), Surface->SubmitFrame(Frame, Error));
	Frame.RotationJoint = 0;
	TestFalse(TEXT("A private pose cannot use a joint turn"), Surface->SubmitFrame(Frame, Error));
	Frame.ComponentPose.Reset();
	Frame.Overlay = NAME_None;
	Frame.RotationJoint = Rig->Joints.Num();
	TestFalse(TEXT("Out-of-rig rotation rejected"), Surface->SubmitFrame(Frame, Error));
	Frame.RotationJoint = -2;
	TestFalse(TEXT("Negative rotation index rejected"), Surface->SubmitFrame(Frame, Error));
	Frame.RotationJoint = 0;
	Frame.RotationDelta = FQuat(0, 0, 0, 0);
	TestFalse(TEXT("Invalid quaternion rejected"), Surface->SubmitFrame(Frame, Error));
	Frame.RotationDelta = FQuat(FVector::UpVector, 0.2);
	TestTrue(TEXT("Root joint can turn"), Surface->SubmitFrame(Frame, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimInfluenceSurfaceTest, "UnrealExtendedAnimation.Render.TwelveInfluences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimInfluenceSurfaceTest::RunTest(const FString&)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Part = NewObject<UEAnimPart>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) || !FEAnimMotion::MakeFixturePart(*Rig, *Part, Error))
	{
		AddError(Error);
		return false;
	}
	// Reuse joints of the small fixture to exercise all twelve lanes and both row offsets.
	FEAnimVertex& Vertex = Part->Vertices[0];
	Vertex.Joints = FIntVector4(0, 1, 2, 3);
	Vertex.Joints2 = FIntVector4(4, 5, 6, 0);
	Vertex.Joints3 = FIntVector4(1, 2, 3, 4);
	Vertex.Weights = FVector4f(0.125f, 0.125f, 0.125f, 0.125f);
	Vertex.Weights2 = FVector4f(0.0625f, 0.0625f, 0.0625f, 0.0625f);
	Vertex.Weights3 = FVector4f(0.03125f, 0.03125f, 0.0625f, 0.125f);
	FEAnimVertex& ShortVertex = Part->Vertices[1];
	ShortVertex.Weights = Vertex.Weights;
	ShortVertex.Joints = Vertex.Joints;
	ShortVertex.Weights2 = FVector4f(0.5f, 0, 0, 0);
	ShortVertex.Joints2 = FIntVector4(6, 0, 0, 0);
	// Use explicit bind transforms to verify that only exact rigid cases
	// repurpose the three unused indices, even for a tiny second weight.
	Part->InverseBinds[0] = FMatrix44f::Identity;
	Part->InverseBinds[0].M[3][1] = -17.f;
	Part->InverseBinds[1] = FMatrix44f::Identity;
	Part->InverseBinds[1].M[1][1] = 1.0001f;
	Part->Vertices[2].Joints.X = 0;
	Part->Vertices[3].Joints.X = 1;
	Part->Vertices[4].Weights.Y = 0.00001f;
	Part->Vertices[4].Joints.Y = 1;
	FEAnimSurfaceFrame Frame;
	Frame.Base = TEXT("move");
	EAnimRender::FMesh Mesh;
	EAnimRender::FFrame Packed;
	if (!EAnimSurfaceTest::Pack(*Bank, Part, {Frame}, true, Mesh, Packed, Error))
	{
		AddError(Error);
		return false;
	}
	const int32 First = Rig->Joints.Num() * 3;
	if (!TestEqual(TEXT("Two extra groups plus one"), Mesh.InverseBinds.Num(), First + 6)) return false;
	TestEqual(TEXT("First group offset"), Mesh.Vertices[0].NormalDelta.W, float(First));
	TestEqual(TEXT("Two extra groups"), Mesh.Vertices[0].TangentDelta.W, 2.f);
	TestEqual(TEXT("Second vertex offset"), Mesh.Vertices[1].NormalDelta.W, float(First + 4));
	TestEqual(TEXT("One extra group"), Mesh.Vertices[1].TangentDelta.W, 1.f);
	TestEqual(TEXT("Inline only"), Mesh.Vertices[2].TangentDelta.W, 0.f);
	TestEqual(TEXT("Rigid translation marker"), Mesh.Vertices[2].NormalDelta.W, -1.f);
	TestEqual(TEXT("Bind translation retained"), Mesh.Vertices[2].Joints.Z, -17.f);
	TestEqual(TEXT("Scaled bind keeps matrix"), Mesh.Vertices[3].NormalDelta.W, 0.f);
	TestEqual(TEXT("Small weight retains both joints"), Mesh.Vertices[4].NormalDelta.W, 0.f);
	TestEqual(TEXT("Small weight retained exactly"), Mesh.Vertices[4].Weights.Y, 0.00001f);
	TestEqual(TEXT("Fifth joint"), Mesh.InverseBinds[First + 4].X, 6.f);
	for (int32 I = 0; I < FEAnimVertex::MaxInfluences; ++I)
	{
		const int32 Row = First + 2 * (I / 4 - 1);
		const FVector4f& Indices = I < 4 ? Mesh.Vertices[0].Joints : Mesh.InverseBinds[Row];
		const FVector4f& Weights = I < 4 ? Mesh.Vertices[0].Weights : Mesh.InverseBinds[Row + 1];
		TestEqual(TEXT("Retain joint index"), Indices[I % 4], float(Vertex.GetJoint(I)));
		TestEqual(TEXT("Retain joint weight"), Weights[I % 4], Vertex.GetWeight(I));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimRebindTest, "UnrealExtendedAnimation.Render.ReplacementAndPipelines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimRebindTest::RunTest(const FString&)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Part = NewObject<UEAnimPart>();
	auto* Surface = NewObject<UEAnimSurfaceComponent>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) || !FEAnimMotion::MakeFixturePart(*Rig, *Part, Error) ||
		!Surface->Configure(Bank, {Part}, Error))
	{
		AddError(Error);
		return false;
	}
	FEAnimSurfaceFrame A;
	A.Base = TEXT("move");
	A.BaseSeconds = 0.71;
	A.Overlay = TEXT("reach");
	A.OverlaySeconds = 0.45;
	A.Weight = 0.8f;
	FEAnimSurfaceFrame B = A;
	B.InstanceId = 132;
	B.Placement.SetTranslation(FVector(1200, 0, 0));
	if (!Surface->SubmitBatch({A, B}, true, Error)) { AddError(Error); return false; }
	const auto Before = Surface->ReadSurfaceStats();
	TestEqual(TEXT("One exact pose before replacement"), Before.Poses, 1);
	TestTrue(TEXT("Repeat packet accepted"), Surface->SubmitBatch({A, B}, true, Error));
	TestTrue(TEXT("Identical packet uses existing surface"), Surface->ReadSurfaceStats().bReused &&
		Surface->ReadSurfaceStats().UploadBytes == 0 && Surface->ReadSurfaceStats().Revision == Before.Revision);
	auto* Changed = DuplicateObject<UEAnimPart>(Part, GetTransientPackage());
	Changed->RigSignature ^= 1;
	TestFalse(TEXT("Incompatible replacement rejected"), Surface->Configure(Bank, {Changed}, Error));
	Changed->RigSignature = Part->RigSignature;
	Changed->InverseBinds[0].M[0][0] = 0;
	TestFalse(TEXT("Singular replacement rejected"), Surface->Configure(Bank, {Changed}, Error));
	TestTrue(TEXT("No partial publication"), Surface->ReadSurfaceStats().Revision == Before.Revision);
	Changed->InverseBinds[0] = Part->InverseBinds[0];
	Changed->Sections.Last().bMirrored = true;
	for (auto& V : Changed->Vertices) if (V.Position.Z > 140 && V.Joints.X == 1) V.Position.Y *= 1.35f;
	if (!Surface->Configure(Bank, {Changed}, Error)) { AddError(Error); return false; }
	const auto After = Surface->ReadSurfaceStats();
	TestEqual(TEXT("Same actors"), After.Instances, Before.Instances);
	TestEqual(TEXT("Shared solution survives replacement"), After.Poses, Before.Poses);
	TestTrue(TEXT("One atomic replacement"), After.Revision == Before.Revision + 1);
	TestTrue(TEXT("Placement survives"), Surface->CalcBounds(FTransform::Identity).GetBox().IsInside(B.Placement.GetLocation()));
	TestTrue(TEXT("Switch to direct"), Surface->SubmitBatch({A, B}, false, Error));
	TestEqual(TEXT("Separate palettes"), Surface->ReadSurfaceStats().Poses, 2);
	TestTrue(TEXT("Rejoin at identical clocks"), Surface->SubmitBatch({A, B}, true, Error));
	TestEqual(TEXT("Regrouped"), Surface->ReadSurfaceStats().Poses, 1);
	B.ContactJoint = 5;
	B.ContactWeight = 0.25f;
	B.ContactTarget = FVector(30, 0, 100);
	TestTrue(TEXT("Private accent accepted"), Surface->SubmitBatch({A, B}, true, Error));
	TestEqual(TEXT("Private goal splits the group"), Surface->ReadSurfaceStats().Poses, 2);
	B.RotationJoint = Rig->FindJoint(TEXT("spine"));
	B.RotationDelta = FQuat(FVector::RightVector, 0.35);
	TestFalse(TEXT("Position and rotation cannot claim the same goal"), Surface->SubmitBatch({A, B}, true, Error));
	B.ContactWeight = 0;
	TestTrue(TEXT("A disabled contact leaves the turn available"), Surface->SubmitBatch({A, B}, true, Error));
	TestEqual(TEXT("Distinct turn splits the group"), Surface->ReadSurfaceStats().Poses, 2);
	A.RotationJoint = B.RotationJoint;
	A.RotationDelta = B.RotationDelta;
	TestTrue(TEXT("Matching turns accepted"), Surface->SubmitBatch({A, B}, true, Error));
	TestEqual(TEXT("Matching turns share a palette"), Surface->ReadSurfaceStats().Poses, 1);
	TestEqual(TEXT("Turn needs no extra rows"), Surface->ReadSurfaceStats().UploadBytes, Before.UploadBytes);
	FMaterialInterfacePSOPrecacheParamsList Requests;
	Surface->CollectPSOPrecacheData(FPSOPrecacheParams(), Requests);
	if (TestEqual(TEXT("Mirrored winding gets an independent pipeline request"), Requests.Num(), 2))
	{
		TestTrue(TEXT("Matched stream for both windings"), Requests[0].VertexFactoryDataList.Num() == 1 &&
			Requests[1].VertexFactoryDataList.Num() == 1 && Requests[0].PSOPrecacheParams.bSkinnedMesh &&
			Requests[1].PSOPrecacheParams.bSkinnedMesh &&
			Requests[0].PSOPrecacheParams.bReverseCulling != Requests[1].PSOPrecacheParams.bReverseCulling);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimTexturePlaybackTest, "UnrealExtendedAnimation.Render.TexturePlayback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimTexturePlaybackTest::RunTest(const FString&)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Part = NewObject<UEAnimPart>();
	auto* Surface = NewObject<UEAnimSurfaceComponent>();
	Surface->TexturePlaybackTake = TEXT("move");
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) ||
		!FEAnimMotion::MakeFixturePart(*Rig, *Part, Error) || !Surface->Configure(Bank, {Part}, Error))
	{
		AddError(Error);
		return false;
	}
	TArray<FEAnimSurfaceFrame> Actors;
	for (int32 I = 0; I < 1000; ++I)
	{
		auto& Actor = Actors.AddDefaulted_GetRef();
		Actor.InstanceId = I;
		Actor.Base = Surface->TexturePlaybackTake;
		Actor.BaseSeconds = I / 1000.;
		Actor.Placement.SetTranslation(FVector(I * 30., 0, 0));
	}
	if (!Surface->SubmitBatch(Actors, true, Error)) { AddError(Error); return false; }
	const auto S = Surface->ReadSurfaceStats();
	TestEqual(TEXT("No joint solve"), S.Poses, 0);
	TestEqual(TEXT("No palettes"), S.PaletteBytes, 0);
	TestEqual(TEXT("Only dynamic actor rows"), S.UploadBytes, int32(4000 * sizeof(FVector4f)));
	TestEqual(TEXT("One sample plane for positions and tangent frames"), S.TextureBytes,
		int64(3 * sizeof(FVector4f) * Part->Vertices.Num() * Bank->Takes[0].KeyCount));
	TestTrue(TEXT("Static actors reuse upload"), Surface->SubmitBatch(Actors, false, Error) && Surface->ReadSurfaceStats().bReused);
	Actors[3].Overlay = TEXT("reach");
	TestFalse(TEXT("No false claim of layered support"), Surface->SubmitBatch(Actors, true, Error));
	Actors[3].Overlay = NAME_None;
	Actors[3].RotationJoint = 1;
	TestFalse(TEXT("Texture playback cannot turn a joint"), Surface->SubmitBatch(Actors, true, Error));
	TestEqual(TEXT("Rejected batch preserves packet"), Surface->ReadSurfaceStats().Revision, S.Revision);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimGarmentSurfaceTest, "UnrealExtendedAnimation.Render.GarmentMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimGarmentSurfaceTest::RunTest(const FString&)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Part = NewObject<UEAnimPart>();
	FString Error;
	FEAnimGarment Garment;
	Garment.Id = TEXT("apron");
	Garment.Driver = TEXT("root");
	Garment.Rest = {{-5,-60,0}, {-5,60,0}, {-5,0,220}};
	Garment.Triangles = {{0,1,2}};
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) || !FEAnimMotion::MakeFixturePart(*Rig, *Part, Error) ||
		!FEAnimGarmentSurface::Bake(Garment, *Part, 0, Error))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("Every split vertex has a mapping"), Garment.RenderMap.Num(), Part->Vertices.Num());
	FEAnimFabric Fabric;
	Fabric.Current = Garment.Rest;
	Fabric.Normals.Init(FVector::ForwardVector, 3);
	FEAnimSurfaceFrame Frame;
	Frame.Base = TEXT("move");
	TestTrue(TEXT("Map in bind pose"), FEAnimGarmentSurface::Apply(Garment, Fabric, Frame, Error));
	if (Frame.Garment.Num() != Part->Vertices.Num()) return false;
	double MaxError = 0;
	for (int32 I = 0; I < Part->Vertices.Num(); ++I)
		MaxError = FMath::Max(MaxError, double(FVector3f::Distance(FVector3f(Frame.Garment[I]), Part->Vertices[I].Position)));
	TestTrue(TEXT("Bind-space offsets reconstruct seams"), MaxError < 0.001);
	for (auto& P : Fabric.Current) P += FVector(500,0,0);
	TestTrue(TEXT("Moved triangle"), FEAnimGarmentSurface::Apply(Garment, Fabric, Frame, Error));
	const FVector Point(FVector3f(Frame.Garment[0]));
	auto* Surface = NewObject<UEAnimSurfaceComponent>();
	TestTrue(TEXT("Bound"), Surface->Configure(Bank, {Part}, Error));
	TestTrue(TEXT("Submitted"), Surface->SubmitFrame(Frame, Error));
	TestTrue(TEXT("Moved surface inside expanded bounds"), Surface->CalcBounds(FTransform::Identity).GetBox().IsInsideOrOn(Point));
	Frame.GarmentLOD++;
	TestFalse(TEXT("Stale LOD rejected"), Surface->SubmitFrame(Frame, Error));
	Fabric.Current[2] = Fabric.Current[1];
	TestFalse(TEXT("Collapsed triangle rejected"), FEAnimGarmentSurface::Apply(Garment, Fabric, Frame, Error));
	Garment.RenderMap[0].Weights = FVector::ZeroVector;
	TestFalse(TEXT("Bad barycentrics rejected"), Garment.ValidateRenderMap());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimGarmentStepTest, "UnrealExtendedAnimation.Render.GarmentSolverSteps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimGarmentStepTest::RunTest(const FString&)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Part = NewObject<UEAnimPart>();
	auto* Surface = NewObject<UEAnimSurfaceComponent>();
	FString Error;
	FEAnimGarment G;
	G.Id = TEXT("cape");
	G.Rest = {{0,-40,0}, {0,40,0}, {0,0,100}};
	G.Triangles = {{0,1,2}};
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) ||
		!FEAnimMotion::MakeFixturePart(*Rig, *Part, Error) ||
		!FEAnimGarmentSurface::Bake(G, *Part, 0, Error) || !Surface->Configure(Bank, {Part}, Error))
	{
		AddError(Error);
		return false;
	}

	FEAnimGarmentStep Current, Prior;
	Current.Origin = FVector(1.e12, -2.e12, 9.e11);
	Prior.Origin = FVector(-2.e12, 1.e12, -9.e11);
	Current.Scale = 2.5;
	Prior.Scale = .25;
	Current.RigToWorld = FTransform(FQuat(FVector::UpVector, .43),
		Current.Origin + FVector(5,11,7), FVector(.75,1.5,2));
	Prior.RigToWorld = FTransform(FQuat(FVector::RightVector, -.68),
		Prior.Origin + FVector(21,3,19), FVector(1.25,.5,1.75));
	TArray<FVector> A, B;
	const auto Encode = [](const FEAnimGarmentStep& Step, FVector P)
	{
		return (Step.RigToWorld.TransformVector(P) + (Step.RigToWorld.GetTranslation() - Step.Origin)) / Step.Scale;
	};
	const FVector Shift(12.5, 0, -2);
	for (const auto& P : G.Rest)
	{
		A.Add(Encode(Current, P + Shift));
		B.Add(Encode(Prior, P));
	}
	Current.Positions = MakeArrayView(A);
	Prior.Positions = MakeArrayView(B);
	FEAnimFabric Fabric;
	if (!FEAnimGarmentSurface::ImportSolverSteps(G, Current, &Prior, Fabric, Error)) { AddError(Error); return false; }
	for (int32 I = 0; I < G.Rest.Num(); ++I)
	{
		TestTrue(TEXT("Previous chart"), Fabric.Previous[I].Equals(G.Rest[I], 1.e-6));
		TestTrue(TEXT("World rebase creates no displacement"), (Fabric.Current[I] - Fabric.Previous[I]).Equals(Shift, 1.e-6));
		TestTrue(TEXT("Area normal rebuilt in rig space"), Fabric.Normals[I].Equals(FVector::ForwardVector, 1.e-6));
		TestTrue(TEXT("Swept solver bounds"), Fabric.Bounds.IsInsideOrOn(Fabric.Previous[I]) &&
			Fabric.Bounds.IsInsideOrOn(Fabric.Current[I]));
	}
	const auto Intact = Fabric.Current;
	Prior.Scale = -1;
	TestFalse(TEXT("Invalid prior scale"), FEAnimGarmentSurface::ImportSolverSteps(G, Current, &Prior, Fabric, Error));
	Prior.Scale = .25;
	B[2] = B[1];
	TestFalse(TEXT("Collapsed prior step"), FEAnimGarmentSurface::ImportSolverSteps(G, Current, &Prior, Fabric, Error));
	TestTrue(TEXT("Last valid snapshot survives rejection"), Intact == Fabric.Current);

	FEAnimSurfaceFrame Frame;
	Frame.Base = TEXT("move");
	Frame.Placement.SetTranslation(FVector(100000, 0, 0));
	if (!FEAnimGarmentSurface::Apply(G, Fabric, Frame, Error) || !Surface->SubmitFrame(Frame, Error))
	{
		AddError(Error);
		return false;
	}
	const FVector PriorVertex = Frame.Placement.TransformPosition(FVector(FVector3f(Frame.Garment[0])));
	Frame.Placement = FTransform::Identity;
	TestTrue(TEXT("Placement changes"), Surface->SubmitFrame(Frame, Error));
	TestTrue(TEXT("Swept bounds include previous split vertex"), Surface->CalcBounds(FTransform::Identity).GetBox().IsInsideOrOn(PriorVertex));
	TestTrue(TEXT("Paused garment is reusable"), Surface->SubmitFrame(Frame, Error) && Surface->ReadSurfaceStats().bReused);
	TestFalse(TEXT("Bounds contract after hold"), Surface->CalcBounds(FTransform::Identity).GetBox().IsInsideOrOn(PriorVertex));
	G.Triangles.Add(FIntVector(0,1,2));
	G.RenderMap[0].Triangle = 1;
	TestTrue(TEXT("Equivalent positions with changed topology invalidate history"),
		FEAnimGarmentSurface::Apply(G, Fabric, Frame, Error) && Surface->SubmitFrame(Frame, Error) && !Surface->ReadSurfaceStats().bReused);
	TestTrue(TEXT("No prior step reseeds"), FEAnimGarmentSurface::ImportSolverSteps(G, Current, nullptr, Fabric, Error) &&
		Fabric.Current == Fabric.Previous && FEAnimGarmentSurface::Apply(G, Fabric, Frame, Error) && Frame.bResetHistory);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimFabricParityTest, "UnrealExtendedAnimation.Render.GarmentSurfaceParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimFabricParityTest::RunTest(const FString&)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Part = NewObject<UEAnimPart>();
	FString Error;
	FEAnimGarment G;
	G.Id = TEXT("cape");
	G.Driver = TEXT("root");
	G.Rest = {{-40,-70,0}, {10,70,0}, {-20,0,180}};
	G.Triangles = {{0,1,2}};
	TArray<FTransform> Local, Components;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) || !FEAnimMotion::MakeFixturePart(*Rig, *Part, Error) ||
		!FEAnimGarmentSurface::Bake(G, *Part, 0, Error) || !Bank->Takes[0].Sample(*Rig, .23, Local) ||
		!FEAnimMotion::BuildComponentPose(*Rig, Local, Components))
	{
		AddError(Error);
		return false;
	}
	for (int32 I = 0; I < G.RenderMap.Num(); ++I) G.RenderMap[I].Blend = (I % 3) * .5f;
	TArray<FEAnimSurfaceFrame> Actors;
	TArray<FVector4f> Expected;
	for (int32 Actor = 0; Actor < 2; ++Actor)
	{
		auto& Input = Actors.AddDefaulted_GetRef();
		Input.InstanceId = Actor;
		Input.Base = TEXT("move");
		Input.BaseSeconds = .23;
		Input.Placement = FTransform(FQuat(FVector::UpVector, Actor * .65), FVector(Actor * 40,0,0), FVector(1.7,.65,1.25));
		TArray<FVector> Points = G.Rest;
		const FVector Delta(Actor * 11, 8, Actor * -19);
		for (auto& P : Points) P += Delta;
		FEAnimGarmentStep Step;
		Step.Positions = MakeArrayView(Points);
		FEAnimFabric State;
		if (!FEAnimGarmentSurface::ImportSolverSteps(G, Step, nullptr, State, Error) ||
			!FEAnimGarmentSurface::Apply(G, State, Input, Error)) { AddError(Error); return false; }
		const FMatrix Placement = Input.Placement.ToMatrixWithScale();
		const FMatrix NormalPlacement = Placement.Inverse().GetTransposed();
		for (int32 I = 0; I < Part->Vertices.Num(); ++I)
		{
			const auto& V = Part->Vertices[I];
			FMatrix Weighted(ForceInit);
			for (int32 K = 0; K < FEAnimVertex::MaxInfluences; ++K)
			{
				if (V.GetWeight(K) <= 0) continue;
				const int32 J = V.GetJoint(K);
				const FMatrix Skin = FMatrix(Part->InverseBinds[J]) * Components[J].ToMatrixWithScale();
				for (int32 R = 0; R < 4; ++R)
					for (int32 C = 0; C < 4; ++C) Weighted.M[R][C] += Skin.M[R][C] * V.GetWeight(K);
			}
			Weighted = Weighted * Placement;
			const double Alpha = G.RenderMap[I].Blend;
			const FVector SkinP(Weighted.TransformPosition(FVector(V.Position)));
			const FVector ClothP = Input.Placement.TransformPosition(FVector(V.Position) + Delta);
			const FVector P = FMath::Lerp(SkinP, ClothP, Alpha);
			const FVector SkinN = FVector(Weighted.Inverse().GetTransposed().TransformVector(FVector(V.Normal))).GetSafeNormal();
			const FVector ClothN = FVector(NormalPlacement.TransformVector(FVector(Input.GarmentNormals[I]))).GetSafeNormal();
			const FVector N = FMath::Lerp(SkinN, ClothN, Alpha).GetSafeNormal();
			FVector T(Weighted.TransformVector(FVector(V.Tangent)));
			T = (T - N * (T | N)).GetSafeNormal();
			Expected.Emplace(FVector3f(P), V.TangentSign);
			Expected.Emplace(FVector3f(T), 17);
			Expected.Emplace(FVector3f(N), 31);
		}
	}
	EAnimRender::FMesh Mesh;
	EAnimRender::FFrame Packed;
	if (!EAnimSurfaceTest::Pack(*Bank, Part, Actors, true, Mesh, Packed, Error)) { AddError(Error); return false; }
	TestEqual(TEXT("One shared skeleton"), Packed.PoseCount, 1);
	TestTrue(TEXT("Private simulation ranges"), Packed.Instances[3].X != Packed.Instances[7].X);
	Packed.Revision = 31;
	EAnimRender::EnqueueSurfaceCheck(*this, MoveTemp(Mesh), MoveTemp(Packed), MoveTemp(Expected));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimAutoFabricTest, "UnrealExtendedAnimation.Render.ComponentGarment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimAutoFabricTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance World;
	auto* Owner = World.GetWorld()->SpawnActor<AActor>();
	auto* Surface = NewObject<UEAnimSurfaceComponent>(Owner);
	auto* Driver = NewObject<UEAnimPlaybackComponent>(Owner);
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Part = NewObject<UEAnimPart>();
	auto* Program = NewObject<UEAnimMotionProgram>();
	Program->Bank = Bank;
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) || !FEAnimMotion::MakeFixturePart(*Rig, *Part, Error) ||
		!Surface->Configure(Bank, {Part}, Error) || !Program->PopulateFromBank())
	{
		AddError(Error);
		return false;
	}
	auto& G = Program->Garments.AddDefaulted_GetRef();
	G.Id = TEXT("cape");
	G.Driver = TEXT("root");
	G.Rest = {{0,-25,0}, {0,25,0}, {0,0,100}};
	G.Triangles = {{0,1,2}};
	if (!FEAnimGarmentSurface::Bake(G, *Part, 0, Error)) { AddError(Error); return false; }
	Driver->bAutoPlay = false;
	Driver->Program = Program;
	Driver->Surface = Surface;
	Driver->RegisterComponent();
	if (!TestTrue(TEXT("Starts"), Driver->Play(TEXT("move"))) ||
		!TestNotNull(TEXT("Allocated private solver"), Driver->GetGarmentState())) return false;
	Driver->TickComponent(1.f/60.f, LEVELTICK_All, &Driver->PrimaryComponentTick);
	const auto Moved = Driver->GetGarmentState()->Current;
	TestTrue(TEXT("Falling"), Moved.Num() == 3 && Moved[0].Z < 0);
	TestTrue(TEXT("Pause"), Driver->Pause(true));
	Driver->TickComponent(1.f/60.f, LEVELTICK_All, &Driver->PrimaryComponentTick);
	TestTrue(TEXT("Paused fabric holds"), Driver->GetGarmentState()->Current == Moved);
	TestTrue(TEXT("Seek"), Driver->Seek(0.3));
	TestTrue(TEXT("Seek reseeds the simulated surface"), Driver->GetGarmentState()->Current == G.Rest);
	TestTrue(TEXT("No surface errors"), Driver->SurfaceError.IsEmpty());
	Driver->Stop();
	Driver->UnregisterComponent();
	return true;
}

namespace EAnimSurfaceTest
{
	class FSplitKeys final : public IAutomationLatentCommand
	{
	public:
		explicit FSplitKeys(FAutomationTestBase& InTest) : Test(InTest) {}

		bool Init()
		{
			const auto CreatePage = [this](FName, int32)
			{
				Assets.Emplace(NewObject<UEAnimMotionPage>());
				return Assets.Last().Get();
			};
			auto* Rig = NewObject<UEAnimRigBinding>();
			auto* Bank = NewObject<UEAnimMotionBank>();
			auto* Part = NewObject<UEAnimPart>();
			auto* Set = NewObject<UEAnimPageSet>();
			FEAnimSurfaceFrame& Sample = Inputs.AddDefaulted_GetRef();
			Sample.Base = TEXT("move");
			Sample.BaseSeconds = 15.5 / 60.;
			Sample.Overlay = TEXT("reach");
			Sample.OverlaySeconds = 31.5 / 60.;
			Sample.Weight = 0.7f;
			Sample.RotationJoint = 1; // The spine's parent is the identity in this fixture.
			Sample.RotationDelta = FQuat(FVector::RightVector, 0.25);
			TArray<FTransform> Local, Overlay;
			if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) ||
				!FEAnimMotion::MakeFixturePart(*Rig, *Part, Error) ||
				!Set->Build(Bank, CreatePage, Error) ||
				!Stream.Open(GWorld, Set, 1024 * 1024, Error) ||
				!Pack(*Bank, Part, Inputs, true, Mesh, Template, Error) ||
				!Bank->Takes[0].Sample(*Rig, Sample.BaseSeconds, Local) ||
				!Bank->Takes[1].Sample(*Rig, Sample.OverlaySeconds, Overlay) ||
				!FEAnimMotion::Compose(*Rig, Bank->Takes[1], Overlay, {}, Sample.Weight, false, Local))
			{
				Test.AddError(FString::Printf(TEXT("Page fixture setup failed. %s"), *Error));
				return false;
			}
			FTransform& Spine = Local[Sample.RotationJoint];
			Spine.SetRotation(Sample.RotationDelta * Spine.GetRotation());
			if (!FEAnimMotion::BuildComponentPose(*Rig, Local, Expected))
			{
				Test.AddError(TEXT("Cannot construct the rotated page reference pose."));
				return false;
			}
			Mesh.Keys.Reset();
			// Cancel an unrelated action with uploads outstanding, then return to the exact
			// requested two-track clocks. Repacking must leave the submitted packet intact.
			TArray<FEAnimSurfaceFrame> Interrupted = Inputs;
			Interrupted[0].BaseSeconds = 0.85;
			Interrupted[0].OverlaySeconds = 0.85;
			EAnimRender::FMesh TempMesh;
			EAnimRender::FFrame TempFrame;
			if (!Pack(*Bank, Part, Interrupted, false, TempMesh, TempFrame, Error) ||
				!Stream.Prepare(Interrupted, TempFrame, Error)) { Test.AddError(Error); return false; }
			Test.TestFalse(TEXT("No immediate read before upload"), TempFrame.Pages.IsValid());
			const FString Key = Bank->Takes[0].DerivedKey;
			Bank->Takes[0].DerivedKey += TEXT("_interrupted");
			Test.TestFalse(TEXT("Repacked source cannot publish into the active stream"), Stream.Prepare(Inputs, TempFrame, Error));
			Bank->Takes[0].DerivedKey = Key;
			Error.Reset();
			return true;
		}

		virtual bool Update() override
		{
			EAnimRender::FFrame Frame = Template;
			if (!Stream.Prepare(Inputs, Frame, Error) || GetCurrentRunTime() > 30)
			{
				Test.AddError(FString::Printf(TEXT("Could not publish page group. %s"), *Error));
				return true;
			}
			if (!Frame.Pages)
			{
				if (!Test.TestEqual(TEXT("Cold read has a complete fallback"), Frame.Overrides.Num(), Expected.Num() * 3)) return true;
				for (int32 J = 0; J < Expected.Num(); ++J)
				{
					const auto Q = Frame.Overrides[J * 3];
					const FTransform Sample(FQuat(Q.X, Q.Y, Q.Z, Q.W), FVector(FVector3f(Frame.Overrides[J * 3 + 1])),
						FVector(FVector3f(Frame.Overrides[J * 3 + 2])));
					Test.TestTrue(TEXT("Fallback follows both original clocks"), Expected[J].Equals(Sample, 0.0001));
				}
				bSawFallback = true;
				return false;
			}
			Test.TestTrue(TEXT("Unpublished pages never reach the solve"), bSawFallback);
			Test.TestEqual(TEXT("Both sides of both tracks uploaded"), Stream.Resident(), 4);
			EAnimRender::EnqueuePoseCheck(Test, MoveTemp(Mesh), MoveTemp(Frame), MoveTemp(Expected));
			return true;
		}

	private:
		FAutomationTestBase& Test;
		FEAnimSurfaceStream Stream;
		TArray<TStrongObjectPtr<UEAnimMotionPage>> Assets;
		TArray<FEAnimSurfaceFrame> Inputs;
		EAnimRender::FMesh Mesh;
		EAnimRender::FFrame Template;
		TArray<FTransform> Expected;
		bool bSawFallback = false;
		FString Error;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimPagedParityTest, "UnrealExtendedAnimation.Render.PagedParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimPagedParityTest::RunTest(const FString&)
{
	const auto Command = MakeShared<EAnimSurfaceTest::FSplitKeys>(*this);
	if (!Command->Init()) return false;
	FAutomationTestFramework::Get().EnqueueLatentCommand(Command);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimSurfaceParityTest, "UnrealExtendedAnimation.Render.PaletteParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimSurfaceParityTest::RunTest(const FString&)
{
	TestTrue(TEXT("Shader mount"), AllShaderSourceDirectoryMappings().Contains(TEXT("/Plugin/UnrealExtendedAnimation")));
	for (const bool bCharacter : {false, true})
	{
		UEAnimRigBinding* Rig = NewObject<UEAnimRigBinding>();
		UEAnimMotionBank* Bank = NewObject<UEAnimMotionBank>();
		UEAnimPart* Part = NewObject<UEAnimPart>();
		FString Error;
		if (!FEAnimMotion::MakeFixture(*Rig, *Bank, bCharacter, Error) || !FEAnimMotion::MakeFixturePart(*Rig, *Part, Error))
		{
			AddError(Error);
			return false;
		}

		TArray<FEAnimSurfaceFrame> Samples;
		TArray<FTransform> Expected;
		for (int32 I = 0; I < 67; ++I)
		{
			FEAnimSurfaceFrame& Input = Samples.AddDefaulted_GetRef();
			Input.InstanceId = I;
			Input.Base = Bank->Takes[0].Id;
			Input.BaseSeconds = (I + 0.5) / 60;
			TArray<FTransform> Base, Layer, Components;
			if (!Bank->Takes[0].Sample(*Rig, Input.BaseSeconds, Base)) return false;
			if (bCharacter)
			{
				Input.Overlay = Bank->Takes[1].Id;
				Input.OverlaySeconds = I / 67.0;
				Input.Weight = 0.83f;
				Input.bAdditive = I % 2 != 0;
				Input.Mask = {0, 0.25f, 0, 0, 1.0f, 0.5f, 0};
				Input.ContactJoint = Rig->FindJoint(TEXT("hand_r"));
				Input.ContactTarget = FVector(40, 30, 100);
				Input.ContactWeight = float(I % 5) / 4;
				if (!Bank->Takes[1].Sample(*Rig, Input.OverlaySeconds, Layer) ||
					!FEAnimMotion::Compose(*Rig, Bank->Takes[1], Layer, Input.Mask, Input.Weight, Input.bAdditive, Base))
					return false;
			}
			if (!FEAnimMotion::BuildComponentPose(*Rig, Base, Components)) return false;
			if (bCharacter && I % 5 == 0 && I % 9 != 0)
			{
				// Rotate an animated arm in rig space. Its hand orbits the shoulder while the other arm stays put.
				Input.RotationJoint = Rig->FindJoint(TEXT("upper_arm_r"));
				Input.RotationDelta = FQuat(FVector::RightVector, 0.4);
				FTransform& Arm = Components[Input.RotationJoint];
				FTransform& Hand = Components[Input.ContactJoint];
				const FVector Pivot = Arm.GetTranslation();
				Arm.SetRotation(Input.RotationDelta * Arm.GetRotation());
				Hand.SetRotation(Input.RotationDelta * Hand.GetRotation());
				Hand.SetTranslation(Pivot + Input.RotationDelta.RotateVector(Hand.GetTranslation() - Pivot));
			}
			else if (bCharacter)
			{
				FTransform& Hand = Components[Input.ContactJoint];
				Hand.SetTranslation(FMath::Lerp(Hand.GetTranslation(), Input.ContactTarget, double(Input.ContactWeight)));
			}
			if (I % 9 == 0)
			{
				Components.Last().SetScale3D(FVector(1.2, 0.8, 1.7));
				Input.ComponentPose = Components;
			}
			Expected.Append(Components);
		}
		EAnimRender::FMesh Mesh;
		EAnimRender::FFrame Packed;
		if (!EAnimSurfaceTest::Pack(*Bank, Part, Samples, false, Mesh, Packed, Error))
		{
			AddError(Error);
			return false;
		}
		EAnimRender::EnqueuePoseCheck(*this, MoveTemp(Mesh), MoveTemp(Packed), MoveTemp(Expected));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimFinishedTest, "UnrealExtendedAnimation.Render.SurfaceCacheParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimFinishedTest::RunTest(const FString&)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Part = NewObject<UEAnimPart>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) || !FEAnimMotion::MakeFixturePart(*Rig, *Part, Error))
	{
		AddError(Error);
		return false;
	}
	auto& Blend = Part->Vertices[0];
	Blend.Joints = FIntVector4(0, 1, 2, 3);
	Blend.Joints2 = FIntVector4(4, 5, 6, 0);
	Blend.Joints3 = FIntVector4(1, 2, 3, 4);
	Blend.Weights = FVector4f(.125f, .125f, .125f, .125f);
	Blend.Weights2 = Blend.Weights3 = FVector4f(.0625f, .0625f, .0625f, .0625f);
	Blend.TangentSign = -1;
	Blend.Delta = FVector3f(0, 1, 2);
	Blend.NormalDelta = FVector3f(0, 0, .1f);
	Blend.TangentDelta = FVector3f(.03f, .1f, 0);
	const int32 Vertices = Part->Vertices.Num();
	const int64 Held = EAnimRender::SurfaceBytes(Vertices, 3);
	const int64 Budget = 2 * Held + Vertices * sizeof(EAnimRender::FVertex);
	TestTrue(TEXT("Exact cache admission"), EAnimRender::FitsCache(Budget, Held, Vertices, 3));
	TestFalse(TEXT("History cannot exceed the limit"), EAnimRender::FitsCache(Budget - 1, Held, Vertices, 3));
	TestFalse(TEXT("Reject inexact float address"), EAnimRender::FitsCache(MAX_int64, 0, 1000000, 17));
	TArray<FEAnimSurfaceFrame> Actors;
	TArray<FVector4f> Expected;
	for (int32 I = 0; I < 3; ++I)
	{
		auto& Input = Actors.AddDefaulted_GetRef();
		Input.Base = TEXT("move");
		Input.BaseSeconds = I * .25;
		Input.InstanceId = I;
		Input.Morph = I * .5f;
		Input.Placement = FTransform(FQuat(FVector::UpVector, I * 0.7), FVector(100 * I, 0, 0), FVector(1, 0.8, 1.3));
		TArray<FTransform> Locals, Components;
		if (!Bank->Takes[0].Sample(*Rig, Input.BaseSeconds, Locals) ||
			!FEAnimMotion::BuildComponentPose(*Rig, Locals, Components)) return false;
		if (I == 2)
		{
			Components[1].SetScale3D(FVector(1.2, .9, 1.1));
			Input.ComponentPose = Components;
		}
		for (const auto& V : Part->Vertices)
		{
			FMatrix Weighted(ForceInit);
			for (int32 K = 0; K < FEAnimVertex::MaxInfluences; ++K)
			{
				if (V.GetWeight(K) <= 0) continue;
				const int32 J = V.GetJoint(K);
				const FMatrix Skin = FMatrix(Part->InverseBinds[J]) * Components[J].ToMatrixWithScale();
				for (int32 R = 0; R < 4; ++R)
					for (int32 C = 0; C < 4; ++C) Weighted.M[R][C] += Skin.M[R][C] * V.GetWeight(K);
			}
			Weighted = Weighted * Input.Placement.ToMatrixWithScale();
			const FVector P(Weighted.TransformPosition(FVector(V.Position + V.Delta * Input.Morph)));
			const FVector N = FVector(Weighted.Inverse().GetTransposed().TransformVector(
				FVector(V.Normal + V.NormalDelta * Input.Morph))).GetSafeNormal();
			FVector T(Weighted.TransformVector(FVector(V.Tangent + V.TangentDelta * Input.Morph)));
			T = (T - N * (T | N)).GetSafeNormal();
			Expected.Emplace(FVector3f(P), V.TangentSign);
			Expected.Emplace(FVector3f(T), 17);
			Expected.Emplace(FVector3f(N), 31);
		}
	}
	EAnimRender::FMesh Mesh;
	EAnimRender::FFrame Packed;
	if (!EAnimSurfaceTest::Pack(*Bank, Part, Actors, false, Mesh, Packed, Error)) { AddError(Error); return false; }
	Packed.Revision = 31;
	// The first two actors differ only in translation. The last actor
	// supplies the second surface from a non-adjacent palette address.
	TArray<FVector4f> Relative;
	Relative.Append(Expected.GetData(), 6 * Vertices);
	for (int32 I = 3 * Vertices; I < Relative.Num(); I += 3) Relative[I].X -= 100.f;
	EAnimRender::EnqueueSurfaceCheck(*this, MoveTemp(Mesh), MoveTemp(Packed), MoveTemp(Expected));
	Actors[2] = Actors[1];
	Actors[1] = Actors[0];
	for (int32 I = 0; I < Actors.Num(); ++I)
	{
		Actors[I].InstanceId = I;
		Actors[I].Placement.SetTranslation(FVector(200 * I - 37, 14, 2));
	}
	if (!EAnimSurfaceTest::Pack(*Bank, Part, Actors, false, Mesh, Packed, Error)) { AddError(Error); return false; }
	Packed.Revision = 31;
	const int64 Limit = Held + Vertices * sizeof(EAnimRender::FVertex) + EAnimRender::SurfaceBytes(Vertices, 2);
	auto CheckSeparate = [&](const TCHAR* Label, int32 Row, int32 Lane)
	{
		auto Different = Packed;
		Different.Instances[Row][Lane] += 0.01f;
		TestEqual(Label, EAnimRender::AssignSurfaceRows(Different, Vertices, Limit, Held), 0);
		TestEqual(TEXT("No partial addresses on rejection"), Different.Instances[3].W, 0.f);
	};
	CheckSeparate(TEXT("Rotation participates in equality"), 4, 0);
	CheckSeparate(TEXT("Scale participates in equality"), 6, 0);
	CheckSeparate(TEXT("Morph participates in equality"), 6, 3);
	auto Prior = Packed;
	TestEqual(TEXT("Retained surfaces charge against the budget"), EAnimRender::AssignSurfaceRows(Prior, Vertices, Limit, Held + 1), 0);
	TestEqual(TEXT("Two exact surfaces"), EAnimRender::AssignSurfaceRows(Prior, Vertices, Limit, Held), 2);
	TestEqual(TEXT("Every direct pose remains"), Prior.PoseCount, 3);
	TestEqual(TEXT("Original palette index retained"), Prior.Instances[5].W, Packed.Instances[5].W);
	TestEqual(TEXT("Second surface uses third actor"), Prior.Instances[7].X, 3.f);
	TestEqual(TEXT("Translations share a surface"), Prior.Instances[7].W, Prior.Instances[3].W);
	EAnimRender::EnqueueSurfaceCheck(*this, MoveTemp(Mesh), MoveTemp(Packed), MoveTemp(Relative));

	Actors[1].BaseSeconds = .375;
	if (!EAnimSurfaceTest::Pack(*Bank, Part, Actors, false, Mesh, Packed, Error)) { AddError(Error); return false; }
	TestEqual(TEXT("Changed clock uses distinct surface"), EAnimRender::AssignSurfaceRows(Packed, Vertices, Budget, Held), 3);
	TestEqual(TEXT("Current packet uses new address"), Packed.Instances[7].W, float(Vertices + 1));
	TestEqual(TEXT("Prior packet retains relative address"), Prior.Instances[7].W, 1.f);
	return true;
}
#endif
