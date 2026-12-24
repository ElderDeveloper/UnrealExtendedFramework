// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimProviders.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimPhysics.h"
#include "EAnimPlayback.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"

namespace EAnimTrialTests
{
	static UEAnimMotionProgram* Make(TArray<FTransform>& Locals, TArray<FTransform>& Pose)
	{
		auto* Program = NewObject<UEAnimMotionProgram>();
		Program->Bank = NewObject<UEAnimMotionBank>();
		auto* Rig = NewObject<UEAnimRigBinding>();
		FString Error;
		if (!FEAnimMotion::MakeFixture(*Rig,*Program->Bank,true,Error) || !Program->PopulateFromBank()) return nullptr;
		for (const auto& Joint : Rig->Joints) Locals.Add(Joint.Rest);
		return FEAnimMotion::BuildComponentPose(*Rig,Locals,Pose) ? Program : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimAdmissionTrial,"UnrealExtendedAnimation.Providers.SceneWireFaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimAdmissionTrial::RunTest(const FString&)
{
	TArray<FTransform> Local, Pose;
	auto* Program = EAnimTrialTests::Make(Local,Pose);
	if (!Program) return false;
	const auto& Rig = *Program->Bank->Rig;
	const FName From(TEXT("giver")), To(TEXT("receiver"));
	TMap<FName,FGuid> Members;
	TMap<FName,FName> Variants;
	for (FName Key : {From,To})
	{
		auto& R = Program->Roles.AddDefaulted_GetRef();
		R.Id = R.Claim = Key;
		R.State = TEXT("reach");
		R.Socket = TEXT("tool");
		R.Marker = TEXT("contact");
		R.Variant = TEXT("tall");
		R.Anchor.SetLocation(FVector(15,20,25));
		Members.Add(Key,FGuid::NewGuid());
		Variants.Add(Key,R.Variant);
	}
	const FGuid Entity = FGuid::NewGuid();
	FEAnimStage Stage;
	TestFalse(TEXT("Missing variant refuses all claims"),Stage.Admit(*Program,Members,{},Entity,1,1,From,To,.45).bSuccess);
	if (!TestTrue(TEXT("All claims available"),Stage.Admit(*Program,Members,Variants,Entity,1,1,From,To,.45).bSuccess)) return false;
	TestFalse(TEXT("Concurrent reservation refused"),Stage.Admit(*Program,Members,Variants,FGuid::NewGuid(),1,1,From,To,.45).bSuccess);
	FEAnimSnapshot S;
	if (!Stage.AdvanceTo(Entity,.3,false,S)) return false;
	S.Windows.Add(From);
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Encode"),S.Encode(Bytes))) return false;
	FEAnimSnapshot Decoded;
	if (!TestTrue(TEXT("Decode"),FEAnimSnapshot::Decode(Bytes,Decoded))) return false;
	TestTrue(TEXT("Late window reconstructed"),Decoded.Windows.Contains(From));
	TArray<uint8> Second;
	TestTrue(TEXT("Deterministic re-encode"),Decoded.Encode(Second) && Second == Bytes);
	for (int32 N = 0; N < Bytes.Num(); ++N)
		if (FEAnimSnapshot::Decode(MakeArrayView(Bytes.GetData(),N),Decoded)) return false;
	Bytes.Add(0);
	TestFalse(TEXT("Trailing bytes"),FEAnimSnapshot::Decode(Bytes,Decoded));
	TestTrue(TEXT("Bad packet left state unchanged"),Decoded.Windows.Contains(From));
	FEAnimScene Viewer;
	if (Viewer.Apply(Decoded,true) != EEAnimDelivery::Accepted) return false;
	FTransform Actor, Socket;
	const auto& Role = Program->Roles[0];
	if (!Viewer.ResolveActor(Role,Role.Variant,Rig,Pose,FTransform::Identity,Actor) ||
		!Rig.SocketTransform(Role.Socket,Pose,Socket)) return false;
	TestTrue(TEXT("Anchor alignment"),(Socket*Actor).Equals(Role.Anchor,1.e-5));
	TestTrue(TEXT("Shared clock"),FMath::IsNearlyEqual(Viewer.SourceSeconds(Role,1,1),.3,1.e-6));
	TestTrue(TEXT("Missing member aborts and frees all"),Stage.RemoveMember(Members[To],S) && S.bTerminal && !S.bCommitted);
	TestTrue(TEXT("Recycled roles admitted"),Stage.Admit(*Program,Members,Variants,Entity,2,1,From,To,.45).bSuccess);
	TestTrue(TEXT("A role lost on the beat wins over the transfer"),Stage.RemoveMember(Members[From],S,.45) && S.bTerminal &&
		!S.bCommitted && S.Time == .45 && S.Owner == From);
	TestTrue(TEXT("A role lost later keeps the transfer"),Stage.Admit(*Program,Members,Variants,Entity,3,1,From,To,.45).bSuccess &&
		Stage.RemoveMember(Members[From],S,.46) && S.bTerminal && S.bCommitted && S.Owner == To);
	FString Report;
	const bool Passed = FEAnimNetworkTrial::Run(*Program,From,To,Report);
	AddInfo(Report);
	return TestTrue(TEXT("Three replicas converge after wire faults"),Passed);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimContactFaultTrial,"UnrealExtendedAnimation.Providers.SupportAndCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimContactFaultTrial::RunTest(const FString&)
{
	TArray<FTransform> Local, Pose;
	auto* Program = EAnimTrialTests::Make(Local,Pose);
	if (!Program) return false;
	const auto& Rig = *Program->Bank->Rig;
	const int32 End = Rig.FindJoint(TEXT("hand_r"));
	const int32 Elbow = Rig.Joints[End].Parent;
	FEAnimConstraint C;
	C.Id = TEXT("grip");
	C.Joint = TEXT("hand_r");
	C.bPlant = true;
	C.ReleaseSeconds = .2f;
	FEAnimPlants Plants;
	FTransform Support = FTransform::Identity;
	const FVector Hand = Pose[End].GetLocation();
	FEAnimConstraint Resolved;
	TestTrue(TEXT("Capture support"),Plants.Resolve(C,0,Hand,FTransform::Identity,&Support,Resolved));
	Support.AddToTranslation(FVector(10,2,0));
	Plants.Resolve(C,.1,Hand,FTransform::Identity,&Support,Resolved);
	TestTrue(TEXT("Anchor follows platform"),Resolved.Target.Equals(Hand+Support.GetLocation()));
	Plants.Resolve(C,.2,Hand,FTransform::Identity,nullptr,Resolved);
	TestTrue(TEXT("Lost support fades"),FMath::IsNearlyEqual(Resolved.Weight,.5f));
	Plants.Resolve(C,.4,Hand,FTransform::Identity,nullptr,Resolved);
	TestTrue(TEXT("Plant released"),Resolved.Weight == 0 && Plants.Anchors.IsEmpty());
	C.Driver = TEXT("hand_l");
	FEAnimConstraint Other;
	Other.Id = TEXT("link");
	Other.Joint = TEXT("hand_l");
	Other.Driver = C.Joint;
	TArray<FEAnimConstraint> Pair = {C,Other};
	TestFalse(TEXT("Cycle rejected"),FEAnimContacts::Validate(Rig,Pair).bSuccess);
	Pair[0].Driver = NAME_None;
	Pair[0].Target = FVector(47,23,115);
	Pair[1].Priority = 99;
	Pair[1].Iterations = 6;
	TMap<FName,double> Errors;
	auto Working = Pose;
	TestTrue(TEXT("Coupled priority solve"),FEAnimContacts::Solve(Rig,Pair,Working,&Errors));
	TestTrue(TEXT("Protected contact"),Errors.Contains(C.Id) && Errors[C.Id] < .5);
	C.Driver = NAME_None;
	C.HingeAxis = FVector::UpVector;
	C.LimitDegrees = 15;
	C.Target = Pose[Elbow].GetLocation()+FVector(47,0,0);
	Working = Pose;
	Pair = {C};
	if (!FEAnimContacts::Solve(Rig,Pair,Working)) return false;
	const double Degrees = FMath::RadiansToDegrees(Pose[Elbow].GetRotation().AngularDistance(Working[Elbow].GetRotation()));
	TestTrue(TEXT("Hinge limit"),FMath::IsNearlyEqual(Degrees,15.,.001));
	for (int32 Hz : {1,30,60,120})
	{
		FEAnimWarp Warp;
		C.MaxDistance = 30;
		C.WarpStart = .1;
		C.WarpEnd = .8;
		C.Allowed.Z = 0;
		const FTransform Target(FVector(200,0,50));
		int32 Applications = 0;
		const double Begin = FPlatformTime::Seconds();
		for (int32 I = 1; I <= Hz; ++I)
		{
			if (!Warp.Align(C,double(I)/Hz,FTransform(FVector(2./Hz,0,0)),FTransform(FVector(0,0,5)),&Target,
				[&](const FTransform& Request)
				{
					++Applications;
					return FTransform(FVector(FMath::Min(Request.GetLocation().X,20.),0,0));
				})) return false;
		}
		TestTrue(TEXT("Solver sees accepted mover rather than requested travel"),
			FMath::IsNearlyEqual(Warp.Residual.X,180.,.001) && Warp.Residual.Z == 45 && Warp.Accepted.GetLocation().Z == 0);
		TestTrue(TEXT("Bounded budget and owner calls"),Warp.RemainingDistance <= .001 && Applications == Hz);
		AddInfo(FString::Printf(TEXT("contact Hz=%d calls=%d residual_cm=%.2f total_us=%.2f"),Hz,Applications,
			Warp.Residual.Size(),(FPlatformTime::Seconds()-Begin)*1.e6));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimFallTrial,"UnrealExtendedAnimation.Providers.FallObserverRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimFallTrial::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	TArray<FTransform> Local, Pose;
	auto* Program = EAnimTrialTests::Make(Local,Pose);
	if (!Program) return false;
	const auto& Rig = *Program->Bank->Rig;
	for (const auto& Joint : Rig.Joints)
	{
		auto& Body = Program->Bodies.AddDefaulted_GetRef();
		Body.Id = Body.Joint = Joint.Id;
		Body.bRoot = Joint.Parent < 0;
		if (!Body.bRoot) Body.Parent = Rig.Joints[Joint.Parent].Id;
		Body.Extent = FVector(2);
	}
	auto* Actor = Game.GetWorld()->SpawnActor<AActor>();
	auto* Provider = NewObject<UEAnimPhysics>(Actor);
	Provider->RegisterComponent();
	FEAnimBodyHistory History;
	History.Record(Rig,.1,FTransform::Identity,Pose);
	History.Record(Rig,.2,FTransform(FVector(10,0,0)),Pose);
	if (!TestTrue(TEXT("Full takeover"),Provider->StartFromHistory(Program,History,true).bSuccess && Provider->OwnsRoot())) return false;
	const FName Root = Rig.Joints[0].Id;
	FEAnimFallState Snapshot;
	if (!Provider->Capture(Snapshot)) return false;
	TestTrue(TEXT("Two culled poses seed world velocity"),Snapshot.Bodies[Root].Linear.Equals(FVector(100,0,0),.01));
	if (!Provider->Impact(10,Root,FVector(0,1,0),FVector(10,0,0)) || !Provider->Capture(Snapshot)) return false;
	Provider->Recycle();
	TestFalse(TEXT("Recycled body owner released"),Provider->OwnsRoot());
	if (!TestTrue(TEXT("Observer restored mid-fall"),Provider->Join(Program,Snapshot))) return false;
	TestFalse(TEXT("Observer deduplicates impact"),Provider->Impact(10,Root,FVector(1,0,0),FVector::ZeroVector));
	auto Recovered = Local;
	if (!TestTrue(TEXT("Free capsule starts get-up"),Provider->TryRecover(FTransform::Identity,FVector(0,0,90),30,85,Recovered))) return false;
	auto Target = Local;
	TestTrue(TEXT("Half blend"),Provider->BlendRecovery(Rig,.5,Target) && Provider->IsRecovering());
	TestFalse(TEXT("Stale blend step"),Provider->BlendRecovery(Rig,.3,Target));
	TArray<FTransform> Interrupted;
	if (!FEAnimMotion::BuildComponentPose(Rig,Target,Interrupted)) return false;
	History.Record(Rig,.3,FTransform::Identity,Interrupted,true);
	TestTrue(TEXT("Invalid history has zero seed"),History.Delta == 0 && History.Prior.IsEmpty());
	if (!Provider->StartFromHistory(Program,History,true).bSuccess) return false;
	TestTrue(TEXT("New hit interrupts recovery"),!Provider->IsRecovering() &&
		Provider->Impact(11,Root,FVector(0,1,0),FVector(5,0,0)));
	TestFalse(TEXT("Stale recovery cannot resume"),Provider->BlendRecovery(Rig,1,Target));
	Provider->Recycle();
	Actor->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimFabricTransitionTrial,"UnrealExtendedAnimation.Providers.GarmentTransitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimFabricTransitionTrial::RunTest(const FString&)
{
	TArray<FTransform> Local, Pose;
	auto* Program = EAnimTrialTests::Make(Local,Pose);
	if (!Program) return false;
	const auto& Rig = *Program->Bank->Rig;
	FEAnimGarment Cape;
	Cape.Id = TEXT("cape");
	Cape.Driver = TEXT("root");
	Cape.Rest = {FVector(0,-5,0),FVector(0,5,0),FVector(0,-5,-10),FVector(0,5,-10)};
	Cape.Seams = {FIntPoint(0,1),FIntPoint(0,2),FIntPoint(1,3),FIntPoint(2,3),FIntPoint(1,2)};
	Cape.Triangles = {FIntVector(0,2,1),FIntVector(1,2,3)};
	Cape.Colliders.Emplace(-2,0,-7,3);
	for (int32 I : {0,1})
	{
		auto& Pin = Cape.Pins.AddDefaulted_GetRef();
		Pin.Driver = Cape.Driver;
		Pin.Vertex = I;
		Pin.Offset = Cape.Rest[I];
	}
	FEAnimFabric Cloth, Other;
	Pose[0].SetScale3D(FVector(2));
	if (!Cloth.Simulate(Cape,Rig,Pose,0,{})) return false;
	if (!TestTrue(TEXT("Pins and seam rest lengths scaled"),Cloth.Current[0].Equals(FVector(0,-10,0)) && Cloth.StretchCm < .001)) return false;
	const auto Bind = Cloth.Current;
	if (!Other.Simulate(Cape,Rig,Pose,0,{})) return false;
	const double Start = FPlatformTime::Seconds();
	double Stretch = 0, Penetration = 0, Speed = 0;
	for (int32 I = 0; I < 90; ++I)
	{
		Pose[0].SetRotation(FQuat(FVector::UpVector,I*.05));
		if (!Cloth.Simulate(Cape,Rig,Pose,1./60,{})) return false;
		Stretch = FMath::Max(Stretch,Cloth.StretchCm);
		Penetration = FMath::Max(Penetration,Cloth.PenetrationCm);
		Speed = FMath::Max(Speed,Cloth.PeakSpeed);
		for (const auto& Point : Cloth.Current)
			if (Point.ContainsNaN() || !Cloth.Bounds.IsInsideOrOn(Point)) return false;
	}
	AddInfo(FString::Printf(TEXT("cape frames=90 us/frame=%.3f state_bytes=%llu stretch_cm=%.5f penetration_cm=%.5f peak_cm_s=%.3f"),
		(FPlatformTime::Seconds()-Start)*1.e6/90,uint64(Cloth.StateBytes()),Stretch,Penetration,Speed));
	TestTrue(TEXT("Private state and bounded seam error"),Other.Current == Bind && Stretch < 2 && Penetration < .01);
	const auto Held = Cloth.Current;
	if (!Cloth.Simulate(Cape,Rig,Pose,0,{})) return false;
	TestTrue(TEXT("Held history"),Held == Cloth.Current && Held == Cloth.Previous);
	const TArray<int32> Map = {0,1,2,3};
	const TArray<int32> Repeated = {0,0,2,3};
	Cape.Id = TEXT("alternate");
	TestFalse(TEXT("Overlapping mappings rejected"),Cloth.Transfer(Cape,Rig,Pose,Repeated,8192));
	TestFalse(TEXT("No simultaneous memory available"),Cloth.Transfer(Cape,Rig,Pose,Map,Cloth.StateBytes()));
	TestTrue(TEXT("Validated transfer"),Cloth.Transfer(Cape,Rig,Pose,Map,8192) && Cloth.Current == Held);
	Cape.Rest[3].Z = -12;
	TestTrue(TEXT("Same-size changed topology reseeds"),Cloth.Simulate(Cape,Rig,Pose,0,{}) && Cloth.bReseeded && Cloth.Previous == Cloth.Current);
	Cloth.Reset();
	TestTrue(TEXT("Hidden actor releases history"),Cloth.StateBytes() == 0);
	Pose[0].AddToTranslation(FVector(2000,0,0));
	TestTrue(TEXT("Return after teleport"),Cloth.Simulate(Cape,Rig,Pose,1./30,{},true) && Cloth.Current == Cloth.Previous);
	TArray<FVector> A = {FVector(5,0,0)}, B = {FVector(4,0,0)};
	TestTrue(TEXT("Independent step origins and scales"),FEAnimFabric::RebaseHistory(A,B,FVector(1000,0,0),2,FVector(998,0,0),3,
		FVector(999,0,0)) && A[0].Equals(FVector(11,0,0)) && A == B);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimLandmarkTrial,"UnrealExtendedAnimation.Providers.SyntheticLandmarks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimLandmarkTrial::RunTest(const FString&)
{
	TArray<FTransform> Local, Pose;
	auto* Program = EAnimTrialTests::Make(Local,Pose);
	if (!Program) return false;
	const auto& Rig = *Program->Bank->Rig;
	FEAnimPlayback EmptyPlayer;
	if (!EmptyPlayer.Bind(Program).bSuccess || !EmptyPlayer.Start(NAME_None)) return false;
	TestNull(TEXT("No mappings allocate no history"),EmptyPlayer.GetFace());
	FEAnimFace Face;
	const int32 Jaw = Rig.FindJoint(TEXT("jaw"));
	for (int32 H : {1,2})
	{
		const FName Head = H == 1 ? TEXT("first") : TEXT("second");
		auto& Channel = Program->Channels.AddDefaulted_GetRef();
		Channel.Id = Channel.Head = Head;
		Channel.Joint = TEXT("jaw");
		Channel.Shape = TEXT("open");
		Channel.Parameter = TEXT("wrinkle");
		Channel.Semantic = TEXT("speech");
		Channel.Degrees = 15.f*H;
		Channel.Type = EEAnimFaceType::Speech;
		Channel.Curve.GetRichCurve()->AddKey(0.f,0.f);
		Channel.Curve.GetRichCurve()->AddKey(.5f,1.f);
		Channel.Curve.GetRichCurve()->AddKey(1.f,0.f);
		if (!Face.Submit(Rig,Program->Channels,Head,H,0,{},1)) return false;
		double PeakError = 0, PeakValue = -1;
		int32 PeakFrame = -1;
		SIZE_T Bytes = 0;
		for (int32 I = 0; I <= 120; ++I)
		{
			const double Time = I/120.;
			Face.Sample(Rig,Program->Channels,Time,I==37);
			auto Bones = Local;
			Face.Pose(Bones);
			const FVector Measured = Bones[Jaw].GetRotation().RotateVector(FVector(7,0,0));
			const double Target = 1-FMath::Abs(2*Time-1);
			const double Radians = FMath::DegreesToRadians(15.*H*Target);
			const FVector Expected(7*FMath::Cos(Radians),0,-7*FMath::Sin(Radians));
			PeakError = FMath::Max(PeakError,FVector::Distance(Measured,Expected));
			const float Signal = Face.Parameters.FindRef(Channel.Parameter);
			if (Signal > PeakValue) { PeakFrame = I; PeakValue = Signal; }
			Bytes = FMath::Max(Bytes,Face.HistoryBytes());
			if (I==37 && Face.PreviousShapes.FindRef(Channel.Shape) != Signal) return false;
		}
		AddInfo(FString::Printf(TEXT("head=%s jaw_landmark_cm=%.7f peak_offset_ms=%.3f history_bytes=%llu"),
			*Head.ToString(),PeakError,(PeakFrame-60)*1000./120,uint64(Bytes)));
		TestTrue(TEXT("Analytic jaw and timed parameter"),PeakError < .001 && PeakFrame == 60);
	}
	return true;
}
#endif
