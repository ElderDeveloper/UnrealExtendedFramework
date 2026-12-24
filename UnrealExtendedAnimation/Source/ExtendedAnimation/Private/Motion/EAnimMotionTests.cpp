// Copyright Moon Punch Games. All Rights Reserved.

#include "Motion/EAnimMotion.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimBankTests, "UnrealExtendedAnimation.Motion.Bank",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimBankTests::RunTest(const FString& Parameters)
{
	UEAnimRigBinding* Rig = NewObject<UEAnimRigBinding>();
	UEAnimMotionBank* Bank = NewObject<UEAnimMotionBank>();
	UEAnimPart* Part = NewObject<UEAnimPart>();
	FString Error;
	TArray<TArray<FTransform>> Originals;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error, &Originals) || !FEAnimMotion::MakeFixturePart(*Rig, *Part, Error))
	{
		AddError(Error);
		return false;
	}
	FEAnimTake& Move = Bank->Takes[0];
	TestTrue(TEXT("Distinct loop intervals"), Move.KeyCount == 60 && Move.Intervals == 60 && Move.bDuplicateEnd);
	TestTrue(TEXT("Optional plane omitted"), Move.Scales.IsEmpty());
	TestTrue(TEXT("Unkeyed private jaw"), !Move.Presence.Last() && Rig->Joints.Last().bPrivate);
	FEAnimKeyAddress A, B;
	float Fraction;
	TestTrue(TEXT("Split pages"), Move.Addresses(15.5 / 60, A, B, Fraction) && A.Page == 0 && A.Row == 15 &&
		B.Page == 1 && B.Row == 0 && Fraction == 0.5f);
	TestTrue(TEXT("Loop seam"), Move.Addresses(59.5 / 60, A, B, Fraction) && A.Page == 3 && B.Page == 0 && B.Row == 0);
	const FEAnimTake& Reach = Bank->Takes[1];
	TestTrue(TEXT("One-shot clamps to inclusive end"), Reach.Addresses(2.0, A, B, Fraction) && A.Row == 12 && B.Row == 12);
	TArray<FTransform> Locals, Components;
	if (!TestTrue(TEXT("Sample contact"), Reach.Sample(*Rig, 0.45, Locals) && FEAnimMotion::BuildComponentPose(*Rig, Locals, Components))) return false;
	TestTrue(TEXT("Reached socket joint at 450 ms"), Components[5].GetTranslation().Equals(FVector(47, 23, 115), 0.05));
	FTransform Tool;
	TestTrue(TEXT("Socket offset"), Rig->SocketTransform(TEXT("tool"), Components, Tool) &&
		Tool.Equals(Rig->Sockets[0].Offset * Components[5], 1.e-6));

	const FString Key = Move.DerivedKey;
	for (int32 T = 0; T < Originals.Num(); ++T)
	{
		const FEAnimTake& Standard = Bank->Takes[T];
		FEAnimTake Precise = Standard;
		auto Rebake = [&]()
		{
			return FEAnimMotion::Bake(*Rig, Originals[T], Standard.Presence, Standard.Duration, Precise, Error,
				TEXT("RGBA16F"), EEAnimRotationPacking::MinimizeAngularError);
		};
		if (!TestTrue(TEXT("Precise rotation bake"), Rebake() && Precise.Validate(*Rig, Error))) return false;
		TestNotEqual(TEXT("Packing changes derived key"), Standard.DerivedKey, Precise.DerivedKey);
		TestEqual(TEXT("Identical rotation payload size"), Precise.Rotations.Num(), Standard.Rotations.Num());
		const FEAnimTake First = Precise;
		if (!TestTrue(TEXT("Reproducible precise bake"), Rebake() && First.DerivedKey == Precise.DerivedKey &&
			First.Rotations == Precise.Rotations && Standard.Translations == Precise.Translations)) return false;
		TArray<FTransform> ALocal, BLocal;
		double Before = 0, After = 0;
		for (int32 K = 0; K < Standard.KeyCount; ++K)
		{
			const double Seconds = K * Standard.Duration / Standard.Intervals;
			if (!Standard.Sample(*Rig, Seconds, ALocal) || !Precise.Sample(*Rig, Seconds, BLocal)) return false;
			for (int32 J = 0; J < Rig->Joints.Num(); ++J)
			{
				const FQuat Ref = Originals[T][K * Rig->Joints.Num() + J].GetRotation();
				Before += ALocal[J].GetRotation().AngularDistance(Ref);
				After += BLocal[J].GetRotation().AngularDistance(Ref);
			}
		}
		TestTrue(TEXT("Lower total source-key angular error"), After < Before);
	}
	TArray<uint8> Serialized;
	FMemoryWriter Writer(Serialized);
	Move.Rotations.Serialize(Writer);
	FEAnimPlane Read;
	FMemoryReader Reader(Serialized);
	Read.Serialize(Reader);
	TestTrue(TEXT("Raw plane round trip"), Read == Move.Rotations);
	UEAnimMotionBank* Clone = DuplicateObject(Bank, GetTransientPackage());
	TestTrue(TEXT("Duplicated bank preserves planes"), Clone && Clone->Validate(*Rig, Error));
	TArray<float> Mask;
	Mask.Init(0, Locals.Num());
	Mask[4] = 1;
	TArray<FTransform> Base;
	if (!TestTrue(TEXT("Sample loop"), Move.Sample(*Rig, -0.1, Base))) return false;
	const FTransform Left = Base[2];
	TestTrue(TEXT("Masked override"), FEAnimMotion::Compose(*Rig, Reach, Locals, Mask, 1, false, Base) &&
		Base[2].Equals(Left) && Base[4].Equals(Locals[4]));
	TestTrue(TEXT("Mask edit does not touch the bank"), Move.DerivedKey == Key && Move.Validate(*Rig, Error));
	Move.RequiredRoles.Add(TEXT("jaw"));
	TestFalse(TEXT("Reject missing required channel"), Move.Validate(*Rig, Error));
	Move.RequiredRoles.Reset();
	Move.RowsPerPage++;
	TestFalse(TEXT("Stale layout"), Move.Validate(*Rig, Error));
	Move.RowsPerPage--;
	Rig->Roles[0].Joint = NAME_None;
	TestFalse(TEXT("Unbound required role"), Bank->Validate(*Rig, Error));
	Rig->Roles[0].bRequired = false;
	TestTrue(TEXT("Missing optional role"), Bank->Validate(*Rig, Error));
	Rig->Joints[4].Parent = 0;
	TestFalse(TEXT("Valid topology still invalidates stale take"), Bank->Validate(*Rig, Error));
	Rig->Joints[4].Parent = 1;
	Part->Vertices[0].Weights.X = 0.f;
	TestFalse(TEXT("Part rejects missing weights"), Part->Validate(*Rig, Error));
	if (!TestTrue(TEXT("Rebake"), FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error))) return false;
	TestEqual(TEXT("Deterministic manifest"), Bank->Takes[0].DerivedKey, Key);
	TestTrue(TEXT("Identical texels"), Bank->Takes[0].Rotations == Read);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimSkinWeightTests, "UnrealExtendedAnimation.Motion.SkinWeights",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimSkinWeightTests::RunTest(const FString& Parameters)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Part = NewObject<UEAnimPart>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error)) return false;
	for (int32 I = Rig->Joints.Num(); I < 12; ++I)
	{
		FEAnimJoint& Joint = Rig->Joints.AddDefaulted_GetRef();
		Joint.Id = *FString::Printf(TEXT("extra_%d"), I);
		Joint.Parent = 0;
	}
	if (!FEAnimMotion::MakeFixturePart(*Rig, *Part, Error)) return false;
	FEAnimVertex& V = Part->Vertices[0];
	for (int32 I = 4; I < 12; ++I)
		TestTrue(TEXT("Unassigned influence defaults to zero"), V.GetWeight(I) == 0 && V.GetJoint(I) == 0);
	const int32 Bones[] = {11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 11};
	const uint16 Raw[] = {32768, 16384, 8192, 4096, 2048, 1024, 512, 256, 128, 64, 62, 1, 1};
	for (const int32 Count : {4, 5, 8, 9, 12})
	{
		if (!TestTrue(TEXT("Keep every supported influence"),
			V.SetSkinWeights(MakeArrayView(Bones, Count), MakeArrayView(Raw, Count)))) return false;
		int32 Sum = 0;
		for (int32 I = 0; I < Count; ++I) Sum += Raw[I];
		for (int32 I = 0; I < Count; ++I)
		{
			TestEqual(TEXT("Preserve section remap order"), V.GetJoint(I), Bones[I]);
			TestTrue(TEXT("Normalize across all groups"), FMath::IsNearlyEqual(V.GetWeight(I), float(Raw[I]) / Sum, 1.e-7f));
		}
		TestTrue(TEXT("Whole vertex validates"), Part->Validate(*Rig, Error));
	}
	const FEAnimVertex Original = V;
	TestFalse(TEXT("No truncation at thirteen"), V.SetSkinWeights(Bones, Raw));
	TestTrue(TEXT("Overflow leaves twelfth weight intact"), V.Weights3.W == Original.Weights3.W && V.Weights3.W > 0);
	V.Joints3.W = 12;
	TestFalse(TEXT("Validate final joint"), Part->Validate(*Rig, Error));
	V = Original;
	V.Weights2.Y = -0.1f;
	TestFalse(TEXT("Validate middle group"), Part->Validate(*Rig, Error));
	const uint16 Sparse[] = {0, 0, 100, 0, 50, 0, 0, 0, 0, 0, 0, 0, 1};
	TestTrue(TEXT("Skip zero-weight slots without dropping the final influence"), V.SetSkinWeights(Bones, Sparse)
		&& V.GetJoint(2) == 11 && V.GetWeight(2) > 0 && V.GetWeight(4) == 0 && V.GetWeight(11) == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimPoseTests, "UnrealExtendedAnimation.Motion.Transforms",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimPoseTests::RunTest(const FString& Parameters)
{
	UEAnimRigBinding* Rig = NewObject<UEAnimRigBinding>();
	UEAnimMotionBank* Bank = NewObject<UEAnimMotionBank>();
	FString Error;
	if (!TestTrue(TEXT("Mechanism"), FEAnimMotion::MakeFixture(*Rig, *Bank, false, Error))) return false;
	TArray<FTransform> Local, Components;
	FTransform Tool;
	if (!TestTrue(TEXT("Mechanism open"), Bank->Takes[0].Sample(*Rig, 1, Local) &&
		FEAnimMotion::BuildComponentPose(*Rig, Local, Components) && Rig->SocketTransform(TEXT("tool"), Components, Tool))) return false;
	TestTrue(TEXT("Mechanism endpoint"), Tool.GetTranslation().Equals(FVector(42, 0, 12), 0.05));

	const FQuat X(FVector::ForwardVector, 0.7);
	const FQuat Y(FVector::RightVector, 0.9);
	const FQuat Z(FVector::UpVector, 0.3);
	const FTransform Parent(Z, FVector(3, 5, 7), FVector(2, 3, 4));
	const FTransform Child(Y, FVector(1, 2, 3), FVector(0.5, 2, 1));
	TArray<FTransform> Samples = {Parent, Child};
	const TArray<uint8> Channels = {7, 7};
	FEAnimTake Take;
	Take.Id = TEXT("one");
	Take.RootPolicy = EEAnimRootPolicy::Visual;
	if (!TestTrue(TEXT("Single key"), FEAnimMotion::Bake(*Rig, Samples, Channels, 1, Take, Error) &&
		Take.Sample(*Rig, 0.67, Local) && FEAnimMotion::BuildComponentPose(*Rig, Local, Components))) return false;
	TestTrue(TEXT("Animated scale stored"), Take.Scales.Num() == 2);
	TestTrue(TEXT("Rotated child under nonuniform scale"), Components[1].Equals(Child * Parent, 0.001));
	Take.AdditiveBase = {Parent, FTransform(Z, FVector::ZeroVector, FVector(1, 2, 2))};
	const FTransform Current(X, FVector(6, 7, 8), FVector(2, 3, 4));
	TArray<FTransform> Mixed = {Parent, Current};
	const FQuat Delta = FQuat::Slerp(FQuat::Identity, Z.Inverse() * Y, 0.5);
	TestTrue(TEXT("Compose additive"), FEAnimMotion::Compose(*Rig, Take, Samples, {}, 0.5f, true, Mixed));
	TestTrue(TEXT("Local v1 postmultiplies a partial delta"), Mixed[1].GetRotation().Equals(X * Delta, 1.e-6) &&
		!Mixed[1].GetRotation().Equals(Delta * X, 1.e-4));
	TestTrue(TEXT("Positive scale ratio"), Mixed[1].GetScale3D().Equals(FVector(1.5, 3, 3)));
	// UE's native operation uses a pre-multiplied delta and an additive scale offset.
	FTransform Native = Current;
	FTransform Offset(Z.Inverse() * Y, Child.GetTranslation(), FVector(-0.5, 0, -0.5));
	FTransform::BlendFromIdentityAndAccumulate(Native, Offset, ScalarRegister(0.5f));
	TestTrue(TEXT("Native result distinguishes the two conventions"), Native.GetRotation().Equals(Delta * X, 1.e-5) &&
		Native.GetScale3D().Equals(Mixed[1].GetScale3D(), 1.e-5));
	const FString Key = Take.DerivedKey;
	Samples[0].SetScale3D(FVector(-1, 1, 1));
	TestFalse(TEXT("Reflected scale rejected"), FEAnimMotion::Bake(*Rig, Samples, Channels, 1, Take, Error));
	TestTrue(TEXT("Failure kept previous bake"), Take.DerivedKey == Key && Take.Validate(*Rig, Error));
	Samples[0].SetScale3D(FVector(1, 0, 1));
	TestFalse(TEXT("Zero scale rejected"), FEAnimMotion::Bake(*Rig, Samples, Channels, 1, Take, Error));

	Take.RootPolicy = EEAnimRootPolicy::Extract;
	Take.bLoop = true;
	Samples = { FTransform::Identity, Child, FTransform(FVector(10, 0, 0)), Child };
	Samples[3].SetRotation(Y * -1.0);
	if (!TestTrue(TEXT("Extracted loop"), FEAnimMotion::Bake(*Rig, Samples, Channels, 1, Take, Error))) return false;
	FTransform Travel;
	TestTrue(TEXT("Travel across cycles"), Take.SampleRoot(*Rig, 2.5, Travel) && Travel.GetTranslation().Equals(FVector(25, 0, 0)));
	TestTrue(TEXT("Negative travel"), Take.SampleRoot(*Rig, -0.25, Travel) && Travel.GetTranslation().Equals(FVector(-2.5, 0, 0)));
	TestTrue(TEXT("No double application"), Take.Sample(*Rig, 0.5, Local) && Local[0].Equals(Rig->Joints[0].Rest));
	Samples[3].SetRotation(X);
	TestFalse(TEXT("Bad seam rejected"), FEAnimMotion::Bake(*Rig, Samples, Channels, 1, Take, Error));
	Take.bLoop = false;
	Samples[3].SetRotation(Y * -1.0);
	TestTrue(TEXT("Hemisphere correction"), FEAnimMotion::Bake(*Rig, Samples, Channels, 1, Take, Error) &&
		Take.Sample(*Rig, 0.5, Local) && Local[1].GetRotation().Equals(Y, 0.001));
	return true;
}

#endif
