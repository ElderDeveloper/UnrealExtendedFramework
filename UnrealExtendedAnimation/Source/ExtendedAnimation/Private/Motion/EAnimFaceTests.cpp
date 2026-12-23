// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPlayback.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Rendering/EAnimSurfaceComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimFacialTests, "UnrealExtendedAnimation.Motion.FacePlayback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimFacialTests::RunTest(const FString& Parameters)
{
	auto* Program = NewObject<UEAnimMotionProgram>();
	Program->Bank = NewObject<UEAnimMotionBank>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*NewObject<UEAnimRigBinding>(), *Program->Bank, true, Error) || !Program->PopulateFromBank()) return false;
	FEAnimPlayback Player;
	if (!Player.Bind(Program).bSuccess || !Player.Start(NAME_None)) return false;
	TestNull(TEXT("No per-instance state without face mappings"), Player.GetFace());

	const FName HeadA(TEXT("first")), HeadB(TEXT("second")), Shape(TEXT("jaw_open")), Talk(TEXT("vowel"));
	auto& Speech = Program->Channels.AddDefaulted_GetRef();
	Speech.Id = TEXT("first_line");
	Speech.Semantic = Talk;
	Speech.Type = EEAnimFaceType::Speech;
	Speech.Head = HeadA;
	Speech.Shape = Shape;
	Speech.Joint = TEXT("jaw");
	Speech.Degrees = 30;
	Speech.MaxAge = 0.10f;
	Speech.FadeSeconds = 0.1f;
	Speech.Curve.GetRichCurve()->AddKey(0.f, 0.2f);
	Speech.Curve.GetRichCurve()->AddKey(1.f, 0.2f);
	FEAnimChannel Other = Speech;
	Other.Id = TEXT("second_line");
	Other.Head = HeadB;
	Other.Degrees = 15;
	Program->Channels.Add(Other);
	auto& Blink = Program->Channels.AddDefaulted_GetRef();
	Blink.Id = TEXT("blink");
	Blink.Type = EEAnimFaceType::Blink;
	Blink.Head = HeadB;
	Blink.Parameter = TEXT("lid");
	Blink.Fallback = 0.7f;
	auto& Rule = Program->Rules.AddDefaulted_GetRef();
	Rule.Id = TEXT("reach_on_hit");
	Rule.Trigger = TEXT("hit");
	Rule.From = Program->Entry;
	Rule.To = TEXT("reach");
	Program->States[1].BlendSeconds = 0.25;
	if (!TestTrue(TEXT("Face program"), Player.Bind(Program).bSuccess && Player.Start(NAME_None))) return false;
	auto Weight = [&](){ return Player.GetFace()->Shapes.FindRef(Shape); };
	TestTrue(TEXT("Baked fallback"), FMath::IsNearlyEqual(Weight(), 0.2f));
	const TMap<FName,float> Line = {{Talk, 1.f}};
	TestTrue(TEXT("Live confidence"), Player.SubmitFace(HeadA, 1, 0.1, Line, 0.5f) && FMath::IsNearlyEqual(Weight(), 0.6f));
	FEAnimSurfaceFrame Frame;
	if (!TestTrue(TEXT("Build surface with face"), Player.BuildSurfaceFrame(Frame))) return false;
	TestTrue(TEXT("Named shape"), Frame.MorphId == Shape && FMath::IsNearlyEqual(Frame.Morph, Weight()));
	TestTrue(TEXT("Jaw rotates by 18 degrees"), Frame.ComponentPose.Num() == 7 &&
		Frame.ComponentPose[6].GetRotation().Equals(FQuat(FVector::RightVector, FMath::DegreesToRadians(18.0)), 1.e-5));
	TestTrue(TEXT("Gesture interruption"), Player.Trigger(TEXT("hit")));
	Player.AdvanceClocks(.05, 0., 0., 0.);
	TestTrue(TEXT("Independent presentation hold"), Player.GetFace()->Clock == .1 && FMath::IsNearlyEqual(Weight(), 0.6f));
	TestTrue(TEXT("Head swap preserves signal"), Player.SubmitFace(HeadB, 1, .1, {}) && FMath::IsNearlyEqual(Weight(), .6f));
	TestTrue(TEXT("Per-head parameter"), FMath::IsNearlyEqual(Player.GetFace()->Parameters.FindRef(TEXT("lid")), .7f));
	if (!Player.BuildSurfaceFrame(Frame)) return false;
	TestTrue(TEXT("New reference, no double application through blend"),
		Frame.ComponentPose[6].GetRotation().Equals(FQuat(FVector::RightVector, FMath::DegreesToRadians(9.0)), 1.e-5));
	Player.Advance(.15);
	TestTrue(TEXT("Fade stale channel only"), FMath::IsNearlyEqual(Weight(), .4f, 1.e-5f) &&
		FMath::IsNearlyEqual(Player.GetFace()->PreviousShapes.FindRef(Shape), .6f));
	Player.Advance(.15);
	TestTrue(TEXT("Dropped input recovers"), FMath::IsNearlyEqual(Weight(), .2f));
	TestTrue(TEXT("Replace the line"), Player.SubmitFace(HeadB, 2, 0., Line));
	TestFalse(TEXT("Expired callback rejected"), Player.SubmitFace(HeadA, 1, .5, Line));
	TestFalse(TEXT("Invalid head rejected"), Player.SubmitFace(TEXT("missing"), 3, 0., Line));
	Player.Seek(0.5);
	TestTrue(TEXT("Seek uses curve without replaying inputs"), Player.GetFace()->Clock == .5 && FMath::IsNearlyEqual(Weight(), .2f));
	Other.Id = TEXT("duplicate_writer");
	Program->Channels.Add(Other);
	TestFalse(TEXT("Multiple shape writers unsupported on a head"), Program->Validate().bSuccess);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimMorphLayoutTest, "UnrealExtendedAnimation.Motion.MorphLayouts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimMorphLayoutTest::RunTest(const FString& Parameters)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Bank = NewObject<UEAnimMotionBank>();
	auto* Part = NewObject<UEAnimPart>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) || !FEAnimMotion::MakeFixturePart(*Rig, *Part, Error)) return false;
	struct FDelta
	{
		FVector3f Position, Normal, Tangent;
	};
	struct FSparse
	{
		int32 Vertex;
		FDelta Delta;
	};
	TArray<FDelta> Dense;
	TArray<FSparse> Sparse;
	TArray<FDelta> Bind;
	for (const FEAnimVertex& V : Part->Vertices)
	{
		const int32 Index = Bind.Add({V.Position, V.Normal, V.Tangent});
		FDelta D{V.Delta, V.NormalDelta, V.TangentDelta};
		Dense.Add(D);
		if (!D.Position.IsZero() || !D.Normal.IsZero() || !D.Tangent.IsZero()) Sparse.Add({Index, D});
	}
	if (!TestTrue(TEXT("Fixture has split-vertex deltas"), Sparse.Num() == 24 && Sparse.Num() < Dense.Num())) return false;
	TArray<FDelta> Full, Indexed;
	auto Add = [](FDelta& Out, const FDelta& D, float Weight)
	{
		Out.Position += Weight * D.Position;
		Out.Normal += Weight * D.Normal;
		Out.Tangent += Weight * D.Tangent;
	};
	constexpr int32 Iterations = 256;
	// A synthetic work sweep over the same authored shape. Only the single-shape case is a renderer profile.
	for (int32 Active : {1, 4, 8})
	{
		const float Weight = 0.5f / Active;
		const double Start = FPlatformTime::Seconds();
		for (int32 Step = 0; Step < Iterations; ++Step)
		{
			Full = Bind;
			for (int32 Shape = 0; Shape < Active; ++Shape)
				for (int32 V = 0; V < Dense.Num(); ++V) Add(Full[V], Dense[V], Weight);
		}
		const double Mid = FPlatformTime::Seconds();
		for (int32 Step = 0; Step < Iterations; ++Step)
		{
			Indexed = Bind;
			for (int32 Shape = 0; Shape < Active; ++Shape)
				for (const FSparse& Entry : Sparse) Add(Indexed[Entry.Vertex], Entry.Delta, Weight);
		}
		const double End = FPlatformTime::Seconds();
		TestTrue(TEXT("Dense and sparse bind-space outputs match"),
			FMemory::Memcmp(Full.GetData(), Indexed.GetData(), Full.Num() * sizeof(FDelta)) == 0);
		for (const FSparse& Entry : Sparse)
			TestTrue(TEXT("Shared edge remains closed"), Full[Entry.Vertex].Position.Equals(Bind[Entry.Vertex].Position + FVector3f(0, 0, -2.5f)));
		AddInfo(FString::Printf(TEXT("CPU synthetic %d shapes, %d/%d affected, dense %d bytes %.3f us, sparse %d bytes %.3f us"),
			Active, Sparse.Num(), Dense.Num(), int32(sizeof(FDelta)) * Dense.Num() * Active, (Mid - Start) * 1.e6 / Iterations,
			int32(sizeof(FSparse)) * Sparse.Num() * Active, (End - Mid) * 1.e6 / Iterations));
	}
	return true;
}

#endif
