// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimScheduler.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimCadence.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"

namespace EAnimQualification
{
	static UEAnimMotionProgram* Make(TArray<TArray<FTransform>>* Raw=nullptr)
	{
		auto* P=NewObject<UEAnimMotionProgram>();
		P->Bank=NewObject<UEAnimMotionBank>(P);
		FString Error;
		if (!FEAnimMotion::MakeFixture(*NewObject<UEAnimRigBinding>(P),*P->Bank,true,Error,Raw)) return nullptr;
		return P;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimCostTrial,"UnrealExtendedAnimation.Runtime.WorkloadPlans",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimCostTrial::RunTest(const FString&)
{
	auto* Q=NewObject<UEAnimQualityProfile>();
	Q->GpuMs=Q->RenderThreadMs=Q->GameThreadMs=10.;
	FEAnimMeasurements M;
	TArray<FEAnimCost> A,B;
	for (double Factor : {.98,1.,1.02,1.01,.99,1.01,1.})
	{
		A.Add({4.*Factor,2,1,100,200});
		B.Add({1.*Factor,1,1,40,60});
	}
	if (!TestTrue(TEXT("Calibrated"),M.Calibrate(TEXT("A"),32,A,B))) return false;
	TestTrue(TEXT("Noise uses measured spread"),M.Noise>.018 && M.Noise<.021 && M.Confirmations==2);
	FEAnimScheduler S;
	for (int32 I=0; I<8; ++I)
	{
		const auto P=S.Select(M,M.Revision,32,*Q,true);
		TestTrue(TEXT("Observe never applies the candidate"),P.bPredictedShared && !P.bShared);
	}
	TestFalse(TEXT("Observation did not credit a streak"),S.Select(M,M.Revision,32,*Q).bShared);
	TestTrue(TEXT("Confirmed"),S.Select(M,M.Revision,32,*Q).bShared);
	Q->SilhouettePx=.75;
	TestFalse(TEXT("Quality change invalidates immediately"),S.Select(M,M.Revision,32,*Q).bShared);
	TestTrue(TEXT("Rejoin"),S.Select(M,M.Revision,32,*Q).bShared);
	TestFalse(TEXT("Group split"),S.Select(M,M.Revision,16,*Q).bMeasured);
	TestFalse(TEXT("Dependency changed"),S.Select(M,TEXT("B"),32,*Q).bMeasured);
	M.Direct.bQualified=false;
	TestFalse(TEXT("Unqualified stale fallback rejected"),S.Select(M,TEXT("C"),32,*Q).bFeasible);
	M.Direct.bQualified=true;
	M.Shared.Shared=TEXT("same_immutable_base");
	M.Shared.Common={2.,.5,.25,100,100};
	TArray<FEAnimCell> Cells;
	for (int32 I=0; I<3; ++I)
	{
		auto& C=Cells.AddDefaulted_GetRef();
		C.Profile=M;
		C.Count=32;
		C.Revision=M.Revision;
		C.bPrivate=I==2;
	}
	const auto Plan=FEAnimScheduler::SelectCells(Cells,*Q,64);
	TestTrue(TEXT("Shared paid once and private reserved"),Plan.Indices==TArray<int32>({1,1,0}) &&
		Plan.Total.Upload==280 && Plan.Total.Resident==420);
	TestEqual(TEXT("Limited search"),FEAnimScheduler::SelectCells(Cells,*Q,1).Status(),FName("SearchExhausted"));
	Cells[1].Profile.Shared.Common.Resident++;
	const auto Bad=FEAnimScheduler::SelectCells(Cells,*Q,64);
	TestTrue(TEXT("Conflicting shared dependency price"),Bad.Rejected.Contains(TEXT("SharedCostMismatch")) &&
		Bad.Status()==TEXT("Deficit"));
	Cells[1].Revision=TEXT("stale");
	Cells[1].Baseline=FEAnimCandidate{TEXT("conservative"),{1,1,1,10,10}};
	TestTrue(TEXT("Qualified direct when profile stale"),FEAnimScheduler::SelectCells(Cells,*Q,64).Indices.Num()==3);
	A[0].GPU=0;
	TestFalse(TEXT("Missing timing disables measurement"),M.Calibrate(TEXT("B"),32,A,B));
	TestTrue(TEXT("No prior revision retained"),M.Revision.IsEmpty());
	TArray<TArray<FEAnimCandidate>> Groups;
	Groups.Add({{TEXT("gt"),{11}}, {TEXT("gpu"),{0,11}}, {TEXT("rt"),{0,0,11}},
		{TEXT("up"),{0,0,0,11}}, {TEXT("mem"),{0,0,0,0,11}}});
	const auto Reject=FEAnimBudget::Select(Groups,{10,10,10,10,10},8);
	TestTrue(TEXT("Rejected candidate and exact limiting resource"),Reject.Limits.Num()==5 &&
		Reject.Rejected.Num()==5 && Reject.Limits[4].Resource==TEXT("Resident") && Reject.Limits[4].Candidate==4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimCacheTrial,"UnrealExtendedAnimation.Runtime.CollidingPoseKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimCacheTrial::RunTest(const FString&)
{
	TStrongObjectPtr<UEAnimMotionProgram> P(EAnimQualification::Make());
	if (!P || !P->PopulateFromBank()) return false;
	const auto& Take=P->Bank->Takes[0];
	auto& Rig=*P->Bank->Rig;
	const double A=.5;
	double B=.25;
	uint64 Bits=0;
	FMemory::Memcpy(&Bits,&B,sizeof(B));
	Bits+=uint32(GetTypeHash(A)-GetTypeHash(B));
	FMemory::Memcpy(&B,&Bits,sizeof(B));
	const FEAnimSampleKey First{&Take,&Rig,A},Second{&Take,&Rig,B};
	if (!TestTrue(TEXT("Same bucket, distinct full phase keys"),GetTypeHash(First)==GetTypeHash(Second) && First!=Second)) return false;
	FEAnimPlayback Left,Right;
	for (auto* Player : {&Left,&Right}) if (!Player->Bind(P.Get()).bSuccess || !Player->Start(NAME_None)) return false;
	Left.Advance(A);
	Right.Advance(B);
	FEAnimPoseCache Cache;
	TArray<FTransform> X,Y,Z;
	if (!Left.Evaluate(X,&Cache) || !Right.Evaluate(Y,&Cache) || !Right.Evaluate(Z)) return false;
	TestTrue(TEXT("Collision preserves both poses and separate clocks"),Cache.Samples.Num()==2 && !X[5].Equals(Y[5],.001) &&
		Y[5].Equals(Z[5],1.e-7) && Left.Time()!=Right.Time());
	Right.Seek(A);
	if (!Right.Evaluate(Y,&Cache)) return false;
	TestTrue(TEXT("Rejoin without private joint reuse"),Y[5].Equals(X[5],1.e-7) && Cache.Reused>0);
	TArray<FTransform> Local;
	if (!Take.Sample(Rig,A,Local)) return false;
	Rig.Joints[0].bPrivate=true;
	FEAnimPoseCache Private;
	if (!Private.Resolve(Rig,Local,X) || !Private.Resolve(Rig,Local,Y)) return false;
	TestTrue(TEXT("Private root forces every descendant"),Private.Reused==0 && Private.Rebuilt==2*Rig.Joints.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimVisualTrial,"UnrealExtendedAnimation.Runtime.ApproximationEnvelope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimVisualTrial::RunTest(const FString&)
{
	TArray<TArray<FTransform>> Raw;
	TStrongObjectPtr<UEAnimMotionProgram> P(EAnimQualification::Make(&Raw));
	if (!P) return false;
	auto& Rig=*P->Bank->Rig;
	auto& Foot=Rig.Joints.AddDefaulted_GetRef();
	Foot.Id=TEXT("foot_l");
	Foot.Parent=0;
	Foot.Rest.SetTranslation(FVector(4,-11,5));
	P->Bank->Takes.SetNum(1);
	auto& Take=P->Bank->Takes[0];
	auto Channels=Take.Presence;
	Channels.Add(FEAnimTake::Translation);
	TArray<FTransform> Keys;
	for (int32 I=0; I<=60; ++I)
	{
		Keys.Append(Raw[0].GetData()+I*7,7);
		FTransform Step=Foot.Rest;
		const double Swing=FMath::Max(0.,FMath::Sin(I*UE_DOUBLE_PI/30.));
		Step.AddToTranslation(FVector(6*Swing,0,3*Swing));
		Keys.Add(Step);
	}
	FString Error;
	auto* Part=NewObject<UEAnimPart>();
	if (!FEAnimMotion::Bake(Rig,Keys,Channels,1.,Take,Error) ||
		!FEAnimMotion::MakeFixturePart(Rig,*Part,Error) || !P->PopulateFromBank()) { AddError(Error); return false; }
	for (auto& V : Part->Vertices)
		if (V.Position.Y<0 && V.Position.Z<=10 && V.Joints.X==0) V.Joints.X=7;
	FEAnimPlayback Player,Follower;
	for (auto* Actor : {&Player,&Follower})
		if (!Actor->Bind(P.Get()).bSuccess || !Actor->Start(NAME_None)) return false;
	Follower.Advance(.004);
	FEAnimDemand R;
	R.Id=1; R.Playback=&Player; R.bVisible=R.bApprovedLoop=true;
	R.Period=2; R.PhaseQuantum=1./60.; R.MaxAge=.05;
	TArray<FEAnimDue> Due;
	FEAnimVisualError Errors;
	FString CSV=TEXT("frame,source_s,sample_s,age_s,peak_vertex_px,peak_foot_cm,grouped,detached\n");
	double Last=0;
	int32 Shared=0,Held=0,Common=0;
	for (int32 I=0; I<240; ++I)
	{
		Player.Advance(1./60.);
		Follower.Advance(1./60.);
		const double Now=Player.Time();
		R.PhaseOrigin=Now-.005;
		R.bSteering=I==12;
		R.bContact=I==14;
		R.PreviousRate=I==16?.5:1.;
		R.PreviousState=I==18?FName("other"):Player.CurrentState();
		FEAnimDemand Requests[2]={R,R};
		Requests[1].Playback=&Follower;
		Requests[1].Id=3;
		if (!FEAnimCadence::Schedule(Requests,I,Now,1./60.,2,Due)) return false;
		const auto& D=Due[0];
		if (D.bGroupedPhase && Due[1].bGroupedPhase)
		{
			if (D.SampleAt!=Due[1].SampleAt || Follower.Time()==Player.Time()) return false;
			++Common;
		}
		if (I==12 || I==14 || I==16 || I==18)
			TestTrue(TEXT("Exact before change"),D.bRequired && D.SampleAt==Now && !D.bGroupedPhase && !D.Detached.IsNone());
		if (D.bPose) R.LastPoseTime=Last=D.SampleAt;
		else ++Held;
		if (D.bGroupedPhase) ++Shared;
		if (!Errors.Measure(*Part,Take,Now,Last,1.,.125,Foot.Id)) return false;
		CSV+=FString::Printf(TEXT("%d,%.9f,%.9f,%.9f,%.6f,%.6f,%d,%s\n"),I,Now,Last,Now-Last,
			Errors.PeakPx,Errors.FootCm,D.bGroupedPhase,*D.Detached.ToString());
	}
	auto* Q=NewObject<UEAnimQualityProfile>();
	Q->MaxAgeMs=50; Q->ContactCm=1.1;
	TestTrue(TEXT("Bounded moving phase and held frames"),Shared>50 && Held>50 && Common>50 && Errors.PeakPx>0 &&
		Errors.FootCm>0 && Errors.Fits(*Q));
	AddInfo(FString::Printf(TEXT("Samples=%d grouped=%d held=%d coincident=%d silhouette_bound_px=%.6f foot_cm=%.6f age_ms=%.6f"),
		Errors.Samples,Shared,Held,Common,Errors.PeakPx,Errors.FootCm,Errors.AgeSeconds*1000.));
	const FString Folder=FPaths::ProjectSavedDir()/TEXT("Trial");
	IFileManager::Get().MakeDirectory(*Folder,true);
	if (!FFileHelper::SaveStringToFile(CSV,*(Folder/TEXT("Approximation.csv")))) return false;
	Q->ContactCm=.001;
	R.Quality=Q;
	R.Error=&Errors;
	Player.Advance(.10);
	return FEAnimCadence::Schedule(MakeArrayView(&R,1),241,Player.Time(),1./60.,0,Due) &&
		TestTrue(TEXT("Tightened tolerance detaches"),Due[0].Detached==TEXT("Tolerance") && Due[0].bRequired);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimPanelTrial,"UnrealExtendedAnimation.Providers.PanelRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimPanelTrial::RunTest(const FString&)
{
	TStrongObjectPtr<UEAnimMotionProgram> P(EAnimQualification::Make());
	if (!P) return false;
	auto& Rig=*P->Bank->Rig;
	TArray<FTransform> Local,Pose;
	for (const auto& J : Rig.Joints) Local.Add(J.Rest);
	if (!FEAnimMotion::BuildComponentPose(Rig,Local,Pose)) return false;
	FEAnimGarment G;
	G.Id=TEXT("back_panel");
	G.Driver=TEXT("spine");
	G.Rest={FVector(-12,-19,44),FVector(-12,19,44),FVector(-12,-19,-8),FVector(-12,19,-8)};
	G.Seams={FIntPoint(0,1),FIntPoint(0,2),FIntPoint(1,3),FIntPoint(2,3),FIntPoint(1,2),FIntPoint(0,3)};
	G.Triangles={FIntVector(0,1,2),FIntVector(1,3,2)};
	G.Colliders.Emplace(0,0,8,14);
	for (int32 I=0; I<2; ++I)
	{
		auto& Pin=G.Pins.AddDefaulted_GetRef();
		Pin.Vertex=I;
		Pin.Driver=G.Driver;
		Pin.Offset=G.Rest[I];
	}
	FEAnimFabric Fabric;
	double Stretch=0, Penetration=0, PeakVelocity=0;
	int32 Transports=0;
	const double Begin=FPlatformTime::Seconds();
	for (int32 I=0; I<240; ++I)
	{
		auto& Spine=Pose[1];
		const double Turn=(I>=70 && I<155 ? 1.35 : 0.)+.13*FMath::Sin(I*.09);
		Spine.SetRotation(FQuat(FVector::UpVector,Turn));
		Spine.SetTranslation(FVector(I>=70 && I<155 ? 140.:0.,0,78.));
		const auto Last=Fabric.Current;
		if (!Fabric.Simulate(G,Rig,Pose,I==110?.24:1./60.,{},I==205)) return false;
		if (Fabric.bTransported) ++Transports;
		if (I>0 && I!=205 && Fabric.Previous!=Last) return false;
		if (I==205 && (!Fabric.bReseeded || Fabric.Previous!=Fabric.Current)) return false;
		for (int32 J=0; J<4; ++J)
		{
			if (J<2 && !Fabric.Current[J].Equals(Spine.TransformPosition(G.Rest[J]),.001)) return false;
			if (!Fabric.Bounds.IsInsideOrOn(Fabric.Current[J]) || !Fabric.Bounds.IsInsideOrOn(Fabric.Previous[J]) ||
				!Fabric.Normals[J].IsNormalized()) return false;
		}
		Stretch=FMath::Max(Stretch,Fabric.StretchCm);
		Penetration=FMath::Max(Penetration,Fabric.PenetrationCm);
		PeakVelocity=FMath::Max(PeakVelocity,Fabric.PeakSpeed);
	}
	AddInfo(FString::Printf(TEXT("Panel 240 steps transports=%d stretch_cm=%.5f penetration_cm=%.5f peak_cm_s=%.5f mean_us=%.5f"),
		Transports,Stretch,Penetration,PeakVelocity,(FPlatformTime::Seconds()-Begin)*1.e6/240.));
	TestTrue(TEXT("Driver transport with bounded constraints"),Transports==2 && Stretch<.5 && Penetration<.001 && FMath::IsFinite(PeakVelocity));
	const auto Before=Fabric.Current;
	G.Pins[1].Vertex=0;
	TestFalse(TEXT("Ambiguous pin ownership rejected"),Fabric.Simulate(G,Rig,Pose,.01,{}));
	TestTrue(TEXT("Diagnostic and history"),Fabric.Failure==TEXT("DuplicatePin") && Before==Fabric.Current);
	G.Pins[1].Vertex=1;
	G.Pins[1].Offset.X+=10.;
	TestFalse(TEXT("Impossible hard seam rejected"),Fabric.Simulate(G,Rig,Pose,.01,{}));
	TestTrue(TEXT("Constraint diagnostic"),Fabric.Failure==TEXT("ConflictingPinnedSeam") && Before==Fabric.Current);
	G.Pins[1].Offset=G.Rest[1];
	G.Triangles[0].Z=0;
	TestFalse(TEXT("Degenerate panel rejected"),Fabric.Simulate(G,Rig,Pose,.01,{}));
	TestTrue(TEXT("Topology diagnostic"),Fabric.Failure==TEXT("InvalidTriangle") && Before==Fabric.Current);
	return true;
}
#endif
