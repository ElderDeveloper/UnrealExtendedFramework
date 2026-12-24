// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPlayback.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "EAnimPhysics.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"

namespace EAnimCompositionTests
{
	// "move" loops for one second. "reach" plays once for one second and writes the same joints.
	static UEAnimMotionProgram* Make()
	{
		auto* Program = NewObject<UEAnimMotionProgram>();
		Program->Bank = NewObject<UEAnimMotionBank>();
		FString Error;
		return FEAnimMotion::MakeFixture(*NewObject<UEAnimRigBinding>(),*Program->Bank,true,Error) && Program->PopulateFromBank() ? Program : nullptr;
	}

	static FEAnimRule Rule(FName Trigger, FName From, FName To, EEAnimInterrupt Policy = EEAnimInterrupt::Replace)
	{
		FEAnimRule R;
		R.Id = R.Trigger = Trigger;
		R.From = From;
		R.To = To;
		R.Policy = Policy;
		return R;
	}

	static FEAnimLayer Layer(UEAnimMotionProgram& Program, FName Id, EEAnimLayerMode Mode, TArray<FName> Joints, int32 Priority = 0)
	{
		FEAnimLayer L;
		L.Id = Id;
		L.Mode = Mode;
		L.Priority = Priority;
		if (Joints.Num())
		{
			auto& Mask = Program.Masks.AddDefaulted_GetRef();
			Mask.Id = L.Mask = Id;
			for (FName Joint : Joints) Mask.Weights.Add(Joint,1.f);
		}
		return L;
	}

	static FQuat Local(const TArray<FTransform>& Pose, int32 Joint, int32 Parent)
	{
		return Pose[Joint].GetRelativeTransform(Pose[Parent]).GetRotation();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimWindowTest, "UnrealExtendedAnimation.Runtime.TransitionWindows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimWindowTest::RunTest(const FString&)
{
	using namespace EAnimCompositionTests;
	TStrongObjectPtr<UEAnimMotionProgram> P(Make());
	if (!P) return false;
	P->Rules.Add(Rule("hit","move","reach"));
	auto& Hit = P->Rules[0];
	Hit.Open = .3;
	Hit.Close = .6;
	FEAnimPlayback B;
	if (!TestTrue(TEXT("A window binds"),B.Bind(P.Get()).bSuccess && B.Start("move"))) return false;
	TestFalse(TEXT("Too early"),B.Trigger("hit"));
	TestTrue(TEXT("The reason names the window"),B.Check(Hit) == EEAnimGate::Early && B.Explanation.Contains(TEXT("too early")));
	B.Advance(.3);
	TestTrue(TEXT("Open on its first instant"),B.Trigger("hit") && B.CurrentState() == "reach");
	TestTrue(TEXT("A rule of another state is inactive"),B.Check(Hit) == EEAnimGate::Inactive);
	B.Start("move");
	B.Advance(.6);
	TestFalse(TEXT("The end is excluded"),B.Trigger("hit"));
	TestTrue(TEXT("The reason says expired"),B.Check(Hit) == EEAnimGate::Late && B.Explanation.Contains(TEXT("expired")));
	B.Advance(.75);
	TestTrue(TEXT("A loop opens it again"),B.Trigger("hit"));

	Hit.Policy = EEAnimInterrupt::Queue;
	Hit.QueueSeconds = .5;
	B.Start("move");
	B.Advance(.1);
	TestTrue(TEXT("An early request waits"),B.Trigger("hit") && B.CurrentState() == "move" && B.Explanation.Contains(TEXT("Queued")));
	TestTrue(TEXT("The opening schedules a wake"),FMath::IsNearlyEqual(B.NextWake(),.2,1.e-8));
	B.Advance(.25);
	TestTrue(TEXT("It starts when the window opens"),B.CurrentState() == "reach" && FMath::IsNearlyEqual(B.Time(),.05,1.e-7));
	Hit.QueueSeconds = .1;
	B.Start("move");
	B.Advance(.1);
	B.Trigger("hit");
	B.Advance(.4);
	TestEqual(TEXT("A request that expires first is dropped"),B.CurrentState(),FName("move"));
	TestTrue(TEXT("The rule itself is open"),B.Check(Hit) == EEAnimGate::Open);

	Hit.Close = .3;
	TestFalse(TEXT("An empty window is refused"),P->Validate().bSuccess);
	Hit.Close = 0;
	TestTrue(TEXT("A window may stay open"),P->Validate().bSuccess);
	Hit.Open = 1;
	TestFalse(TEXT("A loop never reaches its own end"),P->Validate().bSuccess);
	Hit.Open = 0;
	Hit.Close = 1.5;
	TestFalse(TEXT("The window stays inside the take"),P->Validate().bSuccess);

	P->Rules.Add(Rule("again","reach","reach"));
	auto& Cue = P->Cues.AddDefaulted_GetRef();
	Cue.Id = Cue.Trigger = "again";
	Cue.State = "reach";
	P->Rules[0].Close = 0;
	TestFalse(TEXT("An entry cue cannot restart its state at once"),P->Validate().bSuccess);
	P->Rules[1].Open = .2;
	TestTrue(TEXT("A later window breaks that cycle"),P->Validate().bSuccess);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimOverlayTest, "UnrealExtendedAnimation.Runtime.Overlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimOverlayTest::RunTest(const FString&)
{
	using namespace EAnimCompositionTests;
	TStrongObjectPtr<UEAnimMotionProgram> P(Make());
	if (!P) return false;
	P->Layers.Add(Layer(*P,"push",EEAnimLayerMode::Additive,{}));
	auto Shove = P->States[1];
	Shove.Id = "shove";
	Shove.Layer = "push";
	P->States.Add(Shove);
	P->Rules = {Rule("hit","move","reach"),Rule("bump","move","shove",EEAnimInterrupt::Overlay),Rule("dodge","reach","move",EEAnimInterrupt::ForceStop)};
	auto Late = Rule("late","reach","shove",EEAnimInterrupt::Overlay);
	P->Rules.Add(Late);
	P->Rules[1].BlendSeconds = P->Rules[3].BlendSeconds = .1;
	FEAnimPlayback B, Alone;
	const auto Bound = B.Bind(P.Get());
	if (!TestTrue(*Bound.ToString(),Bound.bSuccess && B.Start("move") && Alone.Bind(P.Get()).bSuccess && Alone.Start("move"))) return false;
	TArray<FTransform> Before, After;
	B.Advance(.2);
	if (!B.Evaluate(Before) || !TestTrue(TEXT("The overlay starts"),B.Trigger("bump")) || !B.Evaluate(After)) return false;
	TestTrue(TEXT("The source keeps its place"),B.CurrentState() == "move" && FMath::IsNearlyEqual(B.Time(),.2,1.e-9) && B.GetTracks().Num() == 2);
	for (int32 J = 0; J < Before.Num(); ++J) TestTrue(TEXT("It blends in"),Before[J].Equals(After[J],1.e-6));
	B.Advance(.5);
	Alone.Advance(.7);
	if (!B.Evaluate(After) || !Alone.Evaluate(Before)) return false;
	TestTrue(TEXT("The source clock ran on"),FMath::IsNearlyEqual(B.Time(),.7,1.e-9));
	TestFalse(TEXT("The overlay adds its motion"),Before[5].Equals(After[5],1.));
	TestTrue(TEXT("The source can still change"),B.Trigger("hit") && B.CurrentState() == "reach" && B.GetTracks().Num() == 2);
	TestTrue(TEXT("A second request restarts it"),B.Trigger("late") && B.GetTracks().Num() == 2 && B.GetTracks()[1].Seconds == 0);
	int32 Contacts = 0;
	bool bFaded = false;
	for (int32 I = 0; I < 22; ++I)
	{
		B.Advance(.05);
		bFaded |= B.GetTracks().Num() == 1 && B.ActiveResiduals() > 0;
		for (const auto& Event : B.Events) Contacts += Event.State == "shove" && Event.Id == "contact";
	}
	TestEqual(TEXT("Its events fire once"),Contacts,1);
	TestTrue(TEXT("It blends out like its rule"),bFaded);
	TestTrue(TEXT("It leaves when it ends"),B.GetTracks().Num() == 1 && B.CurrentState() == "reach");

	B.Start("reach");
	B.Trigger("late");
	TestTrue(TEXT("A force stop clears the group's overlays"),B.Trigger("dodge") && B.GetTracks().Num() == 1);
	B.Trigger("bump");
	B.Seek(.4);
	TestEqual(TEXT("A seek drops overlays"),B.GetTracks().Num(),1);

	// A suspended state returns when its interruption ends, never when an overlay does.
	P->Rules[0].Policy = EEAnimInterrupt::Suspend;
	P->States[2].Rate = 4;
	if (!B.Bind(P.Get()).bSuccess || !B.Start("move")) return false;
	B.Advance(.2);
	B.Trigger("hit");
	B.Trigger("late");
	B.Advance(.5);
	TestTrue(TEXT("The interruption outlives the overlay"),B.CurrentState() == "reach" && B.GetTracks().Num() == 1);
	B.Advance(.6);
	TestTrue(TEXT("Then the suspended state resumes"),B.CurrentState() == "move" && FMath::IsNearlyEqual(B.Time(),.3,1.e-6));

	auto& Cue = P->Cues.AddDefaulted_GetRef();
	Cue.Id = Cue.Trigger = "bump";
	Cue.State = "shove";
	TestFalse(TEXT("An overlay cannot start itself at once"),P->Validate().bSuccess);
	P->Cues.Reset();
	P->States[2].bLoop = true;
	TestFalse(TEXT("An overlay plays once"),P->Validate().bSuccess);
	P->States[2].bLoop = false;
	P->Layers[0].Mode = EEAnimLayerMode::Override;
	TestFalse(TEXT("Two writers of one joint are refused"),P->Validate().bSuccess);
	P->Rules.Pop();
	P->Layers = {Layer(*P,"legs",EEAnimLayerMode::Override,{"spine","upper_arm_l"}),Layer(*P,"arm",EEAnimLayerMode::Override,{"hand_r"})};
	P->States[0].Layer = "legs";
	P->States[2].Layer = "arm";
	TestTrue(TEXT("Separate masks may run together"),P->Validate().bSuccess);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimHoldTest, "UnrealExtendedAnimation.Runtime.HoldAndBlend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimHoldTest::RunTest(const FString&)
{
	using namespace EAnimCompositionTests;
	TStrongObjectPtr<UEAnimMotionProgram> P(Make());
	if (!P) return false;
	P->Rules = {Rule("hit","move","reach"),Rule("back","reach","move",EEAnimInterrupt::Queue)};
	auto& Hit = P->Rules[0];
	auto& Back = P->Rules[1];
	P->States[0].HoldSeconds = .25;
	// The hold counts world time, so the play rate does not shorten it.
	P->States[0].Rate = 2;
	FEAnimPlayback B;
	if (!TestTrue(TEXT("A hold binds"),B.Bind(P.Get()).bSuccess && B.Start("move"))) return false;
	B.Advance(.2);
	TestFalse(TEXT("The state is held"),B.Trigger("hit"));
	TestTrue(TEXT("The reason names the state"),B.Check(Hit) == EEAnimGate::Hold && B.Explanation.Contains(TEXT("held by move")));
	B.Advance(.05);
	TestTrue(TEXT("It leaves once the hold ends"),B.Trigger("hit") && B.CurrentState() == "reach" && B.GetTracks()[0].Age == 0);
	for (const auto Policy : {EEAnimInterrupt::ForceStop,EEAnimInterrupt::Suspend})
	{
		Hit.Policy = Policy;
		B.Start("move");
		TestEqual(TEXT("Only a force stop breaks the hold"),B.Trigger("hit"),Policy == EEAnimInterrupt::ForceStop);
	}
	Hit.Policy = EEAnimInterrupt::Queue;
	Hit.QueueSeconds = .5;
	B.Start("move");
	B.Advance(.1);
	TestTrue(TEXT("A request waits for the hold"),B.Trigger("hit") && B.CurrentState() == "move");
	TestTrue(TEXT("The end of the hold schedules a wake"),FMath::IsNearlyEqual(B.NextWake(),.15,1.e-8));
	B.Advance(.2);
	TestTrue(TEXT("It starts on that exact time"),B.CurrentState() == "reach" && FMath::IsNearlyEqual(B.Time(),.05,1.e-7));

	P->States[1].HoldSeconds = 1.3;
	Back.QueueSeconds = 1;
	B.Start("reach");
	B.Advance(1.1);
	TestTrue(TEXT("A finished take can still be held"),B.Finished() && B.Trigger("back") && FMath::IsNearlyEqual(B.NextWake(),.2,1.e-8));
	B.Advance(.3);
	TestTrue(TEXT("The waiting request ends it"),B.CurrentState() == "move" && FMath::IsNearlyEqual(B.Time(),.2,1.e-7));
	B.Start("move");
	B.Seek(.6);
	TestTrue(TEXT("A seek past the hold satisfies it"),B.Check(Hit) == EEAnimGate::Open);

	P->States[0].HoldSeconds = P->States[1].HoldSeconds = 0;
	P->States[0].Rate = 1;
	Hit.Policy = EEAnimInterrupt::Replace;
	Hit.BlendSeconds = .2;
	double Height[3];
	for (const auto Curve : {EEAnimBlend::Inertial,EEAnimBlend::Linear,EEAnimBlend::SmoothStep})
	{
		Hit.Curve = Curve;
		TArray<FTransform> Old, New;
		if (!B.Bind(P.Get()).bSuccess || !B.Start("move")) return false;
		B.Advance(.15);
		B.Advance(.05);
		if (!B.Evaluate(Old) || !B.Trigger("hit") || !B.Evaluate(New)) return false;
		for (int32 J = 0; J < Old.Num(); ++J) TestTrue(TEXT("Every curve starts on the old pose"),Old[J].Equals(New[J],1.e-6));
		// "reach" keeps the spine at 78 cm, and "move" lifts it.
		const double Offset = Old[1].GetLocation().Z - 78.;
		B.Advance(.05);
		if (!B.Evaluate(New) || !TestTrue(TEXT("The poses differ"),Offset > 1.)) return false;
		Height[int32(Curve)] = (New[1].GetLocation().Z - 78.) / Offset;
		B.Advance(.151);
		TestEqual(TEXT("The blend lasts as long as its rule says"),B.ActiveResiduals(),0);
	}
	TestTrue(TEXT("A linear blend is at three quarters after a quarter"),FMath::IsNearlyEqual(Height[int32(EEAnimBlend::Linear)],.75,.01));
	TestTrue(TEXT("A smooth step starts slowly"),FMath::IsNearlyEqual(Height[int32(EEAnimBlend::SmoothStep)],.84375,.01));
	TestTrue(TEXT("An inertial blend keeps the rising speed"),Height[int32(EEAnimBlend::Inertial)] > Height[int32(EEAnimBlend::SmoothStep)] + .02);

	Hit.BlendSeconds = -1;
	TestFalse(TEXT("A negative blend is refused"),P->Validate().bSuccess);
	Hit.BlendSeconds = 0;
	P->States[1].HoldSeconds = -1;
	TestFalse(TEXT("A negative hold is refused"),P->Validate().bSuccess);
	P->States[1].HoldSeconds = 0;
	Back.To = "reach";
	Back.Policy = EEAnimInterrupt::Replace;
	auto& Cue = P->Cues.AddDefaulted_GetRef();
	Cue.Id = Cue.Trigger = "back";
	Cue.State = "reach";
	TestFalse(TEXT("An entry cue cannot restart its state at once"),P->Validate().bSuccess);
	P->States[1].HoldSeconds = .1;
	TestTrue(TEXT("A hold breaks that cycle"),P->Validate().bSuccess);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimLayerModeTest, "UnrealExtendedAnimation.Runtime.LayerModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimLayerModeTest::RunTest(const FString&)
{
	using namespace EAnimCompositionTests;
	TStrongObjectPtr<UEAnimMotionProgram> P(Make());
	if (!P) return false;
	const auto& Rig = *P->Bank->Rig;
	const int32 Spine = Rig.FindJoint("spine"), Upper = Rig.FindJoint("upper_arm_l"), Hand = Rig.FindJoint("hand_r"), Arm = Rig.FindJoint("upper_arm_r");
	// Priorities run against the mode order on purpose.
	P->Layers = {Layer(*P,"lock",EEAnimLayerMode::Protect,{"upper_arm_l"},-50),Layer(*P,"grip",EEAnimLayerMode::Correction,{"hand_r"},-20),
		Layer(*P,"aim",EEAnimLayerMode::Additive,{},0),Layer(*P,"ground",EEAnimLayerMode::Base,{},90)};
	P->States[0].Layer = "ground";
	for (int32 I = 0; I < 3; ++I)
	{
		const FName Id = P->Layers[I].Id;
		auto& Group = P->Groups.AddDefaulted_GetRef();
		Group.Id = Group.Entry = Id;
		auto S = P->States[1];
		S.Id = S.Group = S.Layer = Id;
		P->States.Add(S);
	}
	FEAnimPlayback B;
	const auto Bound = B.Bind(P.Get());
	if (!TestTrue(*Bound.ToString(),Bound.bSuccess && B.Start("move"))) return false;
	B.Advance(.2);
	TArray<FTransform> Walk, Reach, Pose;
	if (!P->Bank->Takes[0].Sample(Rig,.2,Walk) || !P->Bank->Takes[1].Sample(Rig,.2,Reach) || !B.Evaluate(Pose)) return false;
	const FQuat Added = Walk[Arm].GetRotation() * Reach[Arm].GetRotation();
	TestTrue(TEXT("The base comes first whatever its priority"),Local(Pose,Arm,Spine).Equals(Added,1.e-6));
	TestTrue(TEXT("A correction replaces the additive result"),Local(Pose,Hand,Arm).Equals(Reach[Hand].GetRotation(),1.e-6));
	TestTrue(TEXT("A protect layer writes last"),Local(Pose,Upper,Spine).Equals(Reach[Upper].GetRotation(),1.e-6));
	const auto Fence = B.Fenced();
	TestTrue(TEXT("Only its own joints are fenced"),Fence.Num() == Rig.Joints.Num() && Fence.CountSetBits() == 1 && Fence[Upper]);

	auto& Pull = P->Constraints.AddDefaulted_GetRef();
	Pull.Id = "pull";
	Pull.Joint = "hand_l";
	Pull.Target = FVector(60,-30,60);
	auto& Lift = P->Channels.AddDefaulted_GetRef();
	Lift.Id = "lift";
	Lift.Head = "a";
	Lift.Joint = "upper_arm_l";
	Lift.Degrees = 40;
	Lift.Fallback = 1;
	if (!TestTrue(TEXT("Later writers bind"),B.Bind(P.Get()).bSuccess && B.Start("move"))) return false;
	B.Advance(.2);
	if (!B.Evaluate(Pose)) return false;
	TestTrue(TEXT("Faces and contacts cannot rotate a protected joint"),Local(Pose,Upper,Spine).Equals(Reach[Upper].GetRotation(),1.e-5));
	TestTrue(TEXT("A correction stays open to contacts"),B.Fenced().CountSetBits() == 1);
	P->Layers[0].bMuted = true;
	if (!B.Evaluate(Pose)) return false;
	TestFalse(TEXT("Without the fence they do"),Local(Pose,Upper,Spine).Equals(Reach[Upper].GetRotation(),1.e-2));

	P->Layers.Add(Layer(*P,"lock two",EEAnimLayerMode::Protect,{"upper_arm_l","spine"}));
	TestTrue(TEXT("A muted owner reserves nothing"),P->Validate().bSuccess);
	P->Layers[0].bMuted = false;
	TestFalse(TEXT("One protected joint has one owner"),P->Validate().bSuccess);
	P->Layers.Pop();
	P->Layers[1].PeerSet = "set";
	TestFalse(TEXT("A correction is not a peer"),P->Validate().bSuccess);
	P->Layers[1].Mode = EEAnimLayerMode::Override;
	P->Layers[3].PeerSet = "set";
	P->Layers[1].Priority = P->Layers[3].Priority;
	TestFalse(TEXT("Peers share one mode"),P->Validate().bSuccess);
	P->Layers[1].Mode = EEAnimLayerMode::Base;
	TestTrue(TEXT("Base layers can be peers"),P->Validate().bSuccess);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimBodyShapeTest, "UnrealExtendedAnimation.Providers.BodyShapes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimBodyShapeTest::RunTest(const FString&)
{
	TStrongObjectPtr<UEAnimMotionProgram> P(EAnimCompositionTests::Make());
	if (!P) return false;
	const auto& Rig = *P->Bank->Rig;
	TArray<FTransform> Rest, Pose;
	for (const auto& Joint : Rig.Joints) Rest.Add(Joint.Rest);
	if (!FEAnimMotion::BuildComponentPose(Rig,Rest,Pose)) return false;
	auto& Root = P->Bodies.AddDefaulted_GetRef();
	Root.Id = Root.Joint = "spine";
	Root.bRoot = true;
	Root.Shape = EEAnimShape::Sphere;
	Root.Extent = FVector(12);
	auto& Arm = P->Bodies.AddDefaulted_GetRef();
	Arm.Id = Arm.Joint = "upper_arm_l";
	Arm.Parent = "spine";
	Arm.Shape = EEAnimShape::Capsule;
	Arm.Offset = FTransform(FQuat(FVector::ForwardVector,.4),FVector(0,-20,0));
	EFTest::FScopedGameInstance Game;
	auto* Actor = Game.GetWorld()->SpawnActor<AActor>();
	auto* Physics = NewObject<UEAnimPhysics>(Actor);
	Physics->RegisterComponent();
	const FTransform Mesh(FQuat(FVector::UpVector,.7),FVector(300,40,10));
	const FTransform Expected = P->Bodies[1].Offset * Pose[Rig.FindJoint("upper_arm_l")] * Mesh;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		auto& Limb = P->Bodies[1];
		Limb.Extent = FVector(4);
		Limb.Extent[Axis] = 18;
		TestTrue(TEXT("The longest axis carries the capsule"),Limb.LongAxis() == Axis && Limb.Radius() == 4);
		const auto Taken = Physics->TakeOver(P.Get(),{},Pose,Mesh,Mesh,0,true);
		if (!TestTrue(*Taken.ToString(),Taken.bSuccess)) return false;
		TInlineComponentArray<UCapsuleComponent*> Capsules(Actor);
		TInlineComponentArray<USphereComponent*> Spheres(Actor);
		if (!TestTrue(TEXT("Each body has its own primitive"),Capsules.Num() == 1 && Spheres.Num() == 1)) return false;
		TestTrue(TEXT("Sizes match"),Capsules[0]->GetUnscaledCapsuleRadius() == 4 && Capsules[0]->GetUnscaledCapsuleHalfHeight() == 18 &&
			Spheres[0]->GetUnscaledSphereRadius() == 12);
		FVector Along = FVector::ZeroVector;
		Along[Axis] = 1;
		TestTrue(TEXT("It lies along the body's own axis"),
			FMath::IsNearlyEqual(FMath::Abs(Capsules[0]->GetUpVector() | Expected.TransformVectorNoScale(Along)),1.,1.e-5));
		FEAnimFallState State;
		TestTrue(TEXT("The body frame hides the primitive's axis"),Physics->Capture(State) && State.Bodies.FindChecked("upper_arm_l").World.Equals(Expected,1.e-3));
		auto Read = Rest;
		TestTrue(TEXT("The pose survives the takeover"),Physics->ReadPose(Mesh,Read) && Read[2].Equals(Rest[2],1.e-3));
		TestTrue(TEXT("An observer joins the same frame"),Physics->Join(P.Get(),State) && Physics->Capture(State) &&
			State.Bodies.FindChecked("upper_arm_l").World.Equals(Expected,1.e-3));
		Physics->Recycle();
	}
	Actor->Destroy();
	return true;
}
#endif
