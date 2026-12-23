// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimProviders.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimPhysics.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimContactTest, "UnrealExtendedAnimation.Providers.ContactAndWarp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimContactTest::RunTest(const FString& Parameters)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	auto* Bank = NewObject<UEAnimMotionBank>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig,*Bank,true,Error)) return false;
	TArray<FTransform> Local, Ref;
	for (const auto& J : Rig->Joints) Local.Add(J.Rest);
	if (!FEAnimMotion::BuildComponentPose(*Rig,Local,Ref)) return false;
	TArray<FEAnimConstraint> Goals;
	auto& Hand = Goals.AddDefaulted_GetRef();
	Hand.Id = TEXT("reach");
	Hand.Joint = TEXT("hand_r");
	Hand.Target = FVector(47,23,115);
	auto Pose = Ref;
	TMap<FName,double> Errors;
	TestTrue(TEXT("Two-bone chain"), FEAnimContacts::Solve(*Rig,Goals,Pose,&Errors));
	TestTrue(TEXT("Reach within tolerance"), Errors.FindRef(Hand.Id) < .5);
	Hand.Target *= 20;
	TestTrue(TEXT("Unreachable target bounded"), FEAnimContacts::Solve(*Rig,Goals,Pose,&Errors));
	TestTrue(TEXT("Miss reported"), Errors.FindRef(Hand.Id) > 100);
	for (int32 I = 1; I < Pose.Num(); ++I)
		TestTrue(TEXT("Bone length preserved"), FMath::IsNearlyEqual((Pose[I].GetLocation() - Pose[Rig->Joints[I].Parent].GetLocation()).Size(),
			Local[I].GetLocation().Size(),1.e-5));
	for (int32 Hz : {1,30,60,120})
	{
		FEAnimWarp Warp;
		Warp.Allowed.Z = 0;
		int32 Calls = 0;
		const FTransform Goal(FVector(30,40,20));
		auto Move = [&](const FTransform& Requested) { ++Calls; return Requested; };
		for (int32 Frame = 1; Frame <= Hz; ++Frame)
			TestTrue(TEXT("Accepted once"), Warp.Step(double(Frame)/Hz,.2,.5,FTransform::Identity,FTransform::Identity,&Goal,Move));
		TestFalse(TEXT("Duplicate rejected"), Warp.Step(1,.2,.5,FTransform::Identity,FTransform::Identity,&Goal,Move));
		TestEqual(TEXT("Single mover"), Calls, Hz);
		TestTrue(TEXT("Frozen height, skipped window"), Warp.Accepted.GetLocation().Equals(FVector(30,40,0),1.e-5));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimBodyTest, "UnrealExtendedAnimation.Providers.PhysicsHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimBodyTest::RunTest(const FString& Parameters)
{
	FVector V,W;
	FTransform A(FVector(5,0,0));
	FTransform B(FQuat(FVector::UpVector, UE_DOUBLE_HALF_PI), FVector(10,0,0));
	TestTrue(TEXT("Valid history"), FEAnimDynamics::Velocity(A,B,.25,V,W));
	TestTrue(TEXT("World angular velocity"), W.Equals(FVector::UpVector * (2 * UE_DOUBLE_PI)));
	TestTrue(TEXT("Frame revolutions"), FEAnimDynamics::DriveRevolutions(FQuat::Identity,FVector::ZeroVector,W).Equals(FVector::UpVector));
	TestFalse(TEXT("Invalid history"),FEAnimDynamics::Velocity(A,B,0,V,W));
	TestTrue(TEXT("Reset"), V.IsZero() && W.IsZero());
	EFTest::FScopedGameInstance Game;
	auto* World = Game.GetWorld();
	auto* Actor = World->SpawnActor<AActor>();
	auto* Provider = NewObject<UEAnimPhysics>(Actor);
	Provider->RegisterComponent();
	auto* Program = NewObject<UEAnimMotionProgram>();
	auto* Rig = NewObject<UEAnimRigBinding>();
	Program->Bank = NewObject<UEAnimMotionBank>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig,*Program->Bank,true,Error) || !Program->PopulateFromBank()) return false;
	auto& Upper = Program->Bodies.AddDefaulted_GetRef();
	Upper.Id = Upper.Joint = TEXT("upper_arm_l");
	Upper.bRoot = true;
	auto& Lower = Program->Bodies.AddDefaulted_GetRef();
	Lower.Id = Lower.Joint = TEXT("hand_l");
	Lower.Parent = TEXT("upper_arm_l");
	Lower.Offset.SetLocation(FVector(0,4,0));
	TArray<FTransform> Locals,Pose;
	for (const auto& Joint : Rig->Joints) Locals.Add(Joint.Rest);
	if (!FEAnimMotion::BuildComponentPose(*Rig,Locals,Pose)) return false;
	const auto Result = Provider->TakeOver(Program,Pose,Pose,A,A,1./60,false);
	if (!TestTrue(*Result.ToString(),Result.bSuccess)) return false;
	TestTrue(TEXT("Recover hand"),Provider->ReadPose(A,Locals));
	TestTrue(TEXT("Body and mesh offsets removed"), Locals[3].Equals(Rig->Joints[3].Rest,.01));
	TestTrue(TEXT("First hit accepted"),Provider->Impact(3,Lower.Id,FVector(1,2,3),Pose[3].GetLocation()));
	TestFalse(TEXT("Duplicate hit"),Provider->Impact(3,Lower.Id,FVector(1,2,3),Pose[3].GetLocation()));
	TestTrue(TEXT("Unblocked recovery"),Provider->TryRecover(A,FVector(0,0,90),30,85,Locals));
	TestFalse(TEXT("No lingering bodies"),Provider->ReadPose(A,Locals));
	Actor->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimFabricTest, "UnrealExtendedAnimation.Providers.Garment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimFabricTest::RunTest(const FString& Parameters)
{
	auto* Rig = NewObject<UEAnimRigBinding>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig,*NewObject<UEAnimMotionBank>(),false,Error)) return false;
	TArray<FTransform> Pose;
	for (const auto& J : Rig->Joints) Pose.Add(J.Rest);
	FEAnimGarment G;
	G.Id = TEXT("cape");
	G.Driver = TEXT("root");
	G.Rest = {FVector(0,0,0),FVector(0,5,0),FVector(0,5,-5)};
	G.Seams = {FIntPoint(0,1),FIntPoint(1,2),FIntPoint(2,0)};
	G.Triangles = {FIntVector(0,1,2)};
	G.Pins.AddDefaulted_GetRef().Driver = TEXT("root");
	FEAnimFabric Fabric;
	for (int32 I = 0; I < 60; ++I)
		if (!Fabric.Simulate(G,*Rig,Pose,1./60,{})) return false;
	TestTrue(TEXT("Stable pin"),Fabric.Current[0].IsNearlyZero());
	TestTrue(TEXT("Conservative bounds"),Fabric.Bounds.IsInsideOrOn(Fabric.Current[2]));
	const auto Held = Fabric.Current;
	Fabric.Simulate(G,*Rig,Pose,0,{});
	TestTrue(TEXT("Pause held"), Held == Fabric.Current);
	Pose[0].AddToTranslation(FVector(1000,0,0));
	Fabric.Simulate(G,*Rig,Pose,1./60,{},true);
	TestTrue(TEXT("Velocity reset after teleport"),Fabric.Previous == Fabric.Current);
	TestTrue(TEXT("Rebased"),FEAnimFabric::Rebase(FVector(3,0,0),FVector(1000,0,0),2,FVector(999,0,0)).Equals(FVector(7,0,0)));
	return true;
}
#endif
