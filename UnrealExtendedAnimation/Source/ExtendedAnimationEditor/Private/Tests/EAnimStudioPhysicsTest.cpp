// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPreview.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimPhysics.h"
#include "Studio/EAnimStudioPhysics.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioPhysicsTest, "UnrealExtendedAnimation.Editor.Studio.LocalPhysics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimStudioPhysicsTest::RunTest(const FString&)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	Program->Bank = NewObject<UEAnimMotionBank>();
	auto* Rig = NewObject<UEAnimRigBinding>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig,*Program->Bank,true,Error) || !Program->PopulateFromBank()) return false;
	Program->Bodies=EAnimStudio::FitBodies(*Rig);
	if (!TestTrue(TEXT("Proposed bodies compile"),!Program->Bodies.IsEmpty() && Program->Validate().bSuccess)) return false;
	for (const auto& Box : Program->Bodies)
		TestTrue(TEXT("Pivot is at the source joint"),Box.Offset.TransformPosition(Box.Pivot).IsNearlyZero(.001));
	Program->Bodies.Reset();
	auto& Base = Program->Bodies.AddDefaulted_GetRef();
	Base.Id = Base.Joint = TEXT("upper_arm_l");
	Base.bRoot = true;
	auto& Hand = Program->Bodies.AddDefaulted_GetRef();
	Hand.Id = Hand.Joint = TEXT("hand_l");
	Hand.Parent = TEXT("upper_arm_l");
	FEAnimPreview Preview;
	if (!TestTrue(TEXT("Compiled physical program"),Preview.Compile(Program.Get(),NAME_None))) return false;
	const auto Initial = Preview.Pose;
	const int32 Upper = Rig->FindJoint(TEXT("upper_arm_l"));
	TestFalse(TEXT("Unknown body is rejected"),Preview.StartImpact("missing",35,true));
	Preview.bBlockRecovery = true;
	if (!TestTrue(TEXT("Local full takeover"),Preview.StartImpact("upper_arm_l",3,true))) return false;
	if (!TestNotNull(TEXT("Local physics world owns the preview"),Preview.LocalPhysics())) return false;
	TestTrue(TEXT("Root is dynamic"),Preview.LocalPhysics()->OwnsRoot());
	for (int32 I=0; I<10; ++I) Preview.Step(1./60.);
	TestTrue(TEXT("Chaos actually moved the root"),!Preview.Pose[Upper].Equals(Initial[Upper],.01));
	TestTrue(TEXT("Simulation has its own clock"),Preview.LocalPhysicsSeconds()>0 && Preview.Seconds==0);
	for (int32 I=0; I<40; ++I) Preview.Step(1./60.);
	TestTrue(TEXT("Capsule obstruction prevents recovery"),Preview.RecoveryBlocked());
	Preview.bBlockRecovery = false;
	Preview.Step(1./60.);
	TestTrue(TEXT("Clear capsule starts a blend"),Preview.LocalPhysics() && Preview.LocalPhysics()->IsRecovering());
	for (int32 I=0; I<32; ++I) Preview.Step(1./60.);
	TestNull(TEXT("Finished takeover releases physics"),Preview.LocalPhysics());
	TestTrue(TEXT("Returns to authored pose"),Preview.Pose[Upper].Equals(Initial[Upper],.01));
	if (!TestTrue(TEXT("Partial takeover redirects a root hit to its child"),Preview.StartImpact("upper_arm_l",1,false))) return false;
	TestTrue(TEXT("Mover retains ownership"),Preview.LocalPhysics() && !Preview.LocalPhysics()->OwnsRoot());
	TestTrue(TEXT("Second impact accepted"),Preview.StartImpact("hand_l",2,false));
	FEAnimFallState State;
	TestTrue(TEXT("Serial advanced"),Preview.LocalPhysics() && Preview.LocalPhysics()->Capture(State) && State.LastImpact==2);
	Preview.Scrub(.25);
	TestNull(TEXT("Scrub clears the preview world"),Preview.LocalPhysics());
	TestTrue(TEXT("Can restart after scrub"),Preview.StartImpact("hand_l",2,true));
	Preview.Compile(Program.Get(),NAME_None);
	TestNull(TEXT("Recompile clears the preview world"),Preview.LocalPhysics());

	// Rounded bodies move and stay jointed like boxes of the same size.
	const int32 Lower = Rig->FindJoint(TEXT("hand_l"));
	const auto Travel = [&]() -> FVector
	{
		if (!Preview.Compile(Program.Get(),NAME_None) || !Preview.StartImpact("upper_arm_l",3,true)) return FVector::ZeroVector;
		const auto Poised = Preview.Pose;
		const double Reach = FVector::Distance(Poised[Upper].GetLocation(),Poised[Lower].GetLocation());
		for (int32 I=0; I<20; ++I)
		{
			Preview.Step(1./60.);
			TestTrue(TEXT("The joint holds"),FMath::Abs(FVector::Distance(Preview.Pose[Upper].GetLocation(),Preview.Pose[Lower].GetLocation())-Reach) < 1.);
		}
		return Preview.Pose[Upper].GetLocation()-Poised[Upper].GetLocation();
	};
	const FVector Boxes = Travel();
	Program->Bodies[0].Shape = EEAnimShape::Sphere;
	Program->Bodies[1].Shape = EEAnimShape::Capsule;
	Program->Bodies[1].Extent = FVector(4,9,4);
	const FVector Rounded = Travel();
	AddInfo(FString::Printf(TEXT("box travel %s · rounded travel %s"),*Boxes.ToString(),*Rounded.ToString()));
	// 20 steps at 60 Hz are a third of a second. A free body falls 54 cm in that time, and this one also swings.
	TestTrue(TEXT("Every step simulates"),Boxes.Z < -40. && Boxes.Z > -80. && Rounded.Z < -40. && Rounded.Z > -80.);
	TestTrue(TEXT("Rounded bodies travel like boxes"),Rounded.Size() > .1 && FVector::Distance(Rounded,Boxes) < Boxes.Size()*.5);
	Program->Bodies[0].Shape = Program->Bodies[1].Shape = EEAnimShape::Box;
	Program->Bodies[1].Extent = FVector(5);
	Preview.Compile(Program.Get(),NAME_None);

	Preview.bInspectBodies = true;
	Preview.RecordImpact("upper_arm_l",3,true);
	if (!TestTrue(TEXT("Recorded a local sequence"),Preview.HasImpactSequence())) return false;
	const auto First = Preview.ImpactSequence;
	Preview.Span = First->End;
	TestNull(TEXT("World released before scrubbing"),Preview.LocalPhysics());
	TestTrue(TEXT("Simulation reached the capsule sweep"),First->Sweep > First->Hit && First->Sweep < First->End);
	Preview.Scrub(0.);
	const auto Rest = Preview.Pose[Upper];
	Preview.Scrub(First->Hit+.2);
	const auto Moving = Preview.Pose[Upper];
	TestFalse(TEXT("A recorded rigid body moves at the playhead"),Rest.Equals(Moving,.01));
	TestTrue(TEXT("Recipient velocity was measured"),First->Frames[First->Sample(Preview.Seconds)].Speed.IsSet());
	Preview.Scrub(First->End);
	TestTrue(TEXT("Sweep and blend restore reference pose"),Preview.Pose[Upper].Equals(Rest,.01));
	Preview.Scrub(First->Hit+.2);
	TestTrue(TEXT("Rewind preserves exact pose"),Preview.Pose[Upper].Equals(Moving,1.e-5));
	Preview.RecordImpact("upper_arm_l",3,true);
	TestTrue(TEXT("Same settings reuse samples"),Preview.ImpactSequence == First);
	Preview.RecordImpact("upper_arm_l",8,true);
	Preview.Scrub(First->Hit+.2);
	TestFalse(TEXT("Changing the impulse changes the measured pose"),Preview.Pose[Upper].Equals(Moving,.001));
	Preview.bBlockRecovery = true;
	Preview.RecordImpact("upper_arm_l",1,false);
	if (!TestTrue(TEXT("Partial preview captured"),Preview.HasImpactSequence())) return false;
	TestEqual(TEXT("Partial sequence measures the child"),Preview.ImpactSequence->Recipient,FName("hand_l"));
	const auto Held = Preview.ImpactSequence;
	TestTrue(TEXT("Capsule obstruction was detected by the probe"),Held->bBlocked);
	Preview.Scrub(Held->Sweep);
	const auto AtSweep=Preview.Pose;
	Preview.Scrub(Held->End);
	const int32 Wrist = Rig->FindJoint("hand_l");
	TestTrue(TEXT("Blocked sweep retains the simulated position"),Preview.Pose.IsValidIndex(Wrist) &&
		AtSweep.IsValidIndex(Wrist) && Preview.Pose[Wrist].Equals(AtSweep[Wrist],.001));
	TestTrue(TEXT("A blocked sweep preserves the mover"),Preview.Pose[Upper].Equals(Rest,.01));
	Preview.bInspectBodies = false;
	Preview.RecordImpact(NAME_None,0,false);
	TestFalse(TEXT("Leaving the physics view releases the trace"),Preview.HasImpactSequence());
	Preview.Scrub(0.);
	TestTrue(TEXT("Program pose restored"),Preview.Pose[Upper].Equals(Initial[Upper],.01));
	return true;
}
#endif
