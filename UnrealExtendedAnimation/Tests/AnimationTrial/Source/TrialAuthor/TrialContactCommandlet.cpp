// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialContactCommandlet.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimPlayback.h"
#include "EAnimProviders.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "RenderingThread.h"
#include "Testing/EFTestHelpers.h"
#include "TextureResource.h"
#include "TwoBoneIK.h"

DEFINE_LOG_CATEGORY_STATIC(LogTrialContact,Log,All);

namespace TrialContact
{
	struct FRun
	{
		TStrongObjectPtr<UEAnimMotionProgram> Program{NewObject<UEAnimMotionProgram>()};
		FTransform MeshInCapsule{FVector(4,-8,-10)};
		FTransform Witness, Hand;
		FEAnimConstraint Grip;
		FEAnimContactPlan Plan;
		FString Travel = TEXT("hz,step,time_s,root_cm,requested_x,accepted_x,applied_cm,remaining_cm,open,close,impact,calls,travel_hash\n");
		FString Summary = TEXT("hz,moves,root_cm,accepted_cm,trajectory_drift_cm,socket_cm,socket_degrees,hand_cm,max_joint_degrees,passes,travel_hash\n");
		FString Timings = TEXT("case,solves,total_us,passes,residual_cm,limit_used_deg,unreachable\n");
		FString ReferenceCSV = TEXT("case,goal_x,goal_y,goal_z,mid_deviation_cm,end_deviation_cm,goal_error_cm,passes\n");
		TArray<FEAnimSurfaceFrame> Draw;
		uint32 Combined = 0;
		FString Error;

		bool Build()
		{
			auto* Bank = NewObject<UEAnimMotionBank>(Program.Get());
			auto* Rig = NewObject<UEAnimRigBinding>(Bank);
			Program->Bank = Bank;
			TArray<TArray<FTransform>> Samples;
			if (!FEAnimMotion::MakeFixture(*Rig,*Bank,true,Error,&Samples)) return false;
			auto& Take = Bank->Takes[1];
			Take.RootPolicy = EEAnimRootPolicy::Extract;
			auto Channels = Take.Presence;
			Channels[0] |= FEAnimTake::Translation;
			const int32 N = Rig->Joints.Num();
			if (Samples[1].Num()!=61*N) return false;
			for (int32 I=0; I<=60; ++I)
				Samples[1][I*N].SetTranslation(FVector(40.*I/60.,0,0));
			// The oracle uses the original, unquantized key at exactly 450 ms.
			TArray<FTransform> Source;
			if (!FEAnimMotion::BuildComponentPose(*Rig,MakeArrayView(Samples[1].GetData()+27*N,N),Source) ||
				!Rig->SocketTransform(TEXT("tool"),Source,Witness)) return false;
			const FTransform Destination(FVector(12,0,0));
			Witness = Witness * MeshInCapsule * Destination;
			Hand = Source[5] * MeshInCapsule * Destination;
			if (!FEAnimMotion::Bake(*Rig,Samples[1],Channels,1.,Take,Error) || !Program->PopulateFromBank()) return false;
			auto& Cue = Program->Cues.AddDefaulted_GetRef();
			Cue.Id = TEXT("grip_window");
			Cue.State = TEXT("reach");
			Cue.Time = .30;
			Cue.End = .60;
			Cue.bWindow = true;
			Cue.Claim = TEXT("tool");
			Cue.bMandatory = true;
			Grip.Id = TEXT("grip");
			Grip.Joint = TEXT("hand_r");
			Grip.Allowed = FVector(1,0,0);
			Grip.LimitDegrees = 120;
			Grip.WarpStart = .20;
			Grip.WarpEnd = .45;
			Grip.MaxDistance = 20;
			Grip.Iterations = 6;
			const auto Status = Program->Validate();
			if (!Status.bSuccess) { Error = Status.ToString(); return false; }
			return Plan.Compile(*Rig,MakeArrayView(&Grip,1)) && Plan.RequiredCPUJoints()[5] &&
				Plan.RequiredCPUJoints()[4] && Plan.RequiredCPUJoints()[1] && Plan.RequiredCPUJoints()[0];
		}

		bool Marker(int32 Hz,const FEAnimWarp& Warp,double Time,double& SocketCm,double& Degrees,
			FEAnimContactReport& Report,bool bObstructed)
		{
			const auto& Rig = *Program->Bank->Rig;
			const auto& Take = Program->Bank->Takes[1];
			FTransform Current, Contact;
			TArray<FTransform> Local, Pose;
			if (!Take.SampleRoot(Rig,Time,Current) || !Take.SampleRoot(Rig,.45,Contact) ||
				!Take.Sample(Rig,.45,Local) || !FEAnimMotion::BuildComponentPose(Rig,Local,Pose)) return false;
			// Rewind only the baked travel to observe the crossed marker. Never move the owner again.
			const FTransform Placement = Contact.GetRelativeTransform(Current) * MeshInCapsule * Warp.Accepted;
			const FVector Target = Placement.InverseTransformPosition(Hand.GetLocation());
			const double Start = FPlatformTime::Seconds();
			if (!Plan.Solve(Rig,Pose,{{Grip.Id,Target}},Report)) return false;
			const double Cost = (FPlatformTime::Seconds()-Start)*1.e6;
			FTransform Tool;
			if (!Rig.SocketTransform(TEXT("tool"),Pose,Tool)) return false;
			const FTransform Actual = Tool * Placement;
			SocketCm = FVector::Distance(Actual.GetLocation(),Witness.GetLocation());
			Degrees = FMath::RadiansToDegrees(Actual.GetRotation().AngularDistance(Witness.GetRotation()));
			const double Miss = Report.ResidualCm.FindChecked(Grip.Id);
			Timings += FString::Printf(TEXT("%s_%d,1,%.5f,%d,%.6f,%.5f,%d\n"),bObstructed?TEXT("blocked"):TEXT("marker"),
				Hz,Cost,Report.Passes[Grip.Id],Miss,Report.MaxCorrectionDegrees,Report.OutsideReach.Num());
			if (!bObstructed)
			{
				auto& Packet = Draw.AddDefaulted_GetRef();
				Packet.InstanceId = Draw.Num();
				Packet.Base = Take.Id;
				Packet.BaseSeconds = .45;
				Packet.ComponentPose = Pose;
				Packet.Placement = Placement;
				Packet.Placement.AddToTranslation(FVector(0,(Packet.InstanceId-2.5)*175,0));
			}
			return Miss<=.5 && Report.MaxCorrectionDegrees<=Grip.LimitDegrees+.0001 &&
				Report.Passes[Grip.Id]<=Grip.Iterations && (bObstructed || (SocketCm<=.5 && Degrees<=1));
		}

		bool Sweep(int32 Hz)
		{
			const auto& Rig = *Program->Bank->Rig;
			const auto& Take = Program->Bank->Takes[1];
			FEAnimPlayback Player;
			if (!Player.Bind(Program.Get()).bSuccess || !Player.Start(TEXT("reach"))) return false;
			FEAnimWarp Warp;
			int32 Calls=0, Open=0, Close=0, Hits=0;
			double Accumulated=0, SumRoot=0, PeakDrift=0, SocketCm=0, Angle=0;
			FEAnimContactReport Report;
			uint32 Hash=0;
			TArray<double> Clock;
			if (!Hz) Clock = {.10,.70,1.};
			else for (int32 I=1; I<=Hz; ++I) Clock.Add(double(I)/Hz);
			for (int32 I=0; I<Clock.Num(); ++I)
			{
				const double Time = Clock[I];
				const double Delta = Time-Warp.LastTime;
				Player.Advance(Delta);
				SumRoot += Player.RootDelta.GetTranslation().X;
				const int32 Before = Hits;
				for (const auto& Event : Player.Events)
				{
					if (Event.Id==TEXT("grip_window"))
					{
						Open += int32(Event.Kind==EEAnimBoundary::Open);
						Close += int32(Event.Kind==EEAnimBoundary::Close);
					}
					if (Event.Id==TEXT("contact") && Event.Kind==EEAnimBoundary::Impulse)
					{
						if (Open!=1 || Close!=0 || !FMath::IsNearlyEqual(Event.Seconds,.45,1.e-6)) return false;
						++Hits;
					}
				}
				auto Mover = [&](const FTransform& Requested)
				{
					++Calls;
					Accumulated += Requested.GetTranslation().X-Warp.Accepted.GetTranslation().X;
					return Requested;
				};
				if (!Warp.Follow(Rig,Take,Grip,Time,TEXT("tool"),MeshInCapsule,&Witness,Mover) ||
					Warp.Follow(Rig,Take,Grip,Time,TEXT("tool"),MeshInCapsule,&Witness,Mover)) return false;
				const FVector Position = Warp.Accepted.GetTranslation();
				const double Expected = 40*Time+12*FMath::Clamp((Time-.20)/.25,0.,1.);
				PeakDrift = FMath::Max(PeakDrift,FMath::Abs(Expected-Position.X));
				if (Calls!=I+1 || !FMath::IsNearlyZero(Position.Y,1.e-6) || !FMath::IsNearlyZero(Position.Z,1.e-6) ||
					!FMath::IsNearlyEqual(SumRoot,40.*Time,.001) || !FMath::IsNearlyEqual(Position.X,Accumulated,.001)) return false;
				if (Hits!=Before && !Marker(Hz,Warp,Time,SocketCm,Angle,Report,false)) return false;
				Hash = HashCombineFast(Hash,uint32(FMath::RoundToInt(Position.X*10000.)));
				Hash = HashCombineFast(Hash,uint32((Open<<2)|(Close<<1)|Hits));
				Travel += FString::Printf(TEXT("%d,%d,%.9f,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%d,%d,%d,%08X\n"),
					Hz,I,Time,SumRoot,Warp.Requested.GetTranslation().X,Position.X,Accumulated,Warp.RemainingDistance,Open,Close,Hits,Calls,Hash);
			}
			if (Open!=1 || Close!=1 || Hits!=1 || !Player.Claims.IsEmpty() || PeakDrift>.5 ||
				!FMath::IsNearlyEqual(Accumulated,52.,.5)) return false;
			Combined = HashCombineFast(Combined,Hash);
			Summary += FString::Printf(TEXT("%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%08X\n"),Hz,Calls,SumRoot,Accumulated,
				PeakDrift,SocketCm,Angle,Report.ResidualCm[Grip.Id],Report.MaxCorrectionDegrees,Report.Passes[Grip.Id],Hash);
			return true;
		}

		bool Failures()
		{
			const auto& Rig = *Program->Bank->Rig;
			const auto& Take = Program->Bank->Takes[1];
			FEAnimWarp Blocked;
			int32 Calls = 0;
			auto Move = [&](const FTransform& Request)
			{
				++Calls;
				return FTransform(FVector(FMath::Min(25.,Request.GetLocation().X),0,0));
			};
			if (!Blocked.Follow(Rig,Take,Grip,.25,TEXT("tool"),MeshInCapsule,nullptr,Move) || !Blocked.bLostTarget ||
				!Blocked.Follow(Rig,Take,Grip,.45,TEXT("tool"),MeshInCapsule,&Witness,Move) || Calls!=2 ||
				Blocked.Blocked.X<4.9 || !FMath::IsNearlyEqual(Blocked.Residual.X,5.,.1)) return false;
			double Cm=0,Degrees=0;
			FEAnimContactReport Report;
			if (!Marker(60,Blocked,.45,Cm,Degrees,Report,true)) return false;
			FEAnimPlants Plants;
			FEAnimConstraint Plant = Grip, Result;
			Plant.bPlant = true;
			FTransform Support = FTransform::Identity;
			const FVector Position(5,10,20);
			if (!Plants.Resolve(Plant,.2,Position,FTransform::Identity,&Support,Result)) return false;
			Support=FTransform(FQuat(FVector::UpVector,.25),FVector(30,15,0));
			if (!Plants.Resolve(Plant,.3,Position,FTransform::Identity,&Support,Result) ||
				!Result.Target.Equals(Support.TransformPosition(Position),1.e-5) ||
				!Plants.Resolve(Plant,.35,Position,FTransform::Identity,nullptr,Result) || !FMath::IsNearlyEqual(Result.Weight,.5f) ||
				!Plants.Resolve(Plant,.5,Position,FTransform::Identity,nullptr,Result) || Result.Weight!=0) return false;
			return true;
		}

		bool NativeReference()
		{
			const auto& Rig = *Program->Bank->Rig;
			TArray<FTransform> Local, Bind;
			for (const auto& J : Rig.Joints) Local.Add(J.Rest);
			if (!FEAnimMotion::BuildComponentPose(Rig,Local,Bind)) return false;
			FEAnimConstraint Rule=Grip;
			Rule.Iterations=1;
			Rule.LimitDegrees=180;
			Rule.Pole=FVector::UpVector;
			FEAnimContactPlan Compiled;
			if (!Compiled.Compile(Rig,MakeArrayView(&Rule,1))) return false;
			const FVector Root=Bind[1].GetLocation();
			const FVector JointTarget=Root+Rule.Pole*100.;
			// Both links exceed 43 cm. Stay away from full extension, folding and pole alignment.
			TArray<FVector> Goals;
			for (double Distance : {20.,47.,75.})
				for (double Pitch : {-30.,0.,30.})
					for (int32 K=0; K<8; ++K)
						Goals.Add(Root+Distance*FRotator(Pitch,13.+45.*K,0.).Vector());
			struct FPair { FVector Middle,End; };
			TArray<FPair> Native, Actual;
			Native.SetNum(Goals.Num());
			Actual.SetNum(Goals.Num());
			constexpr int32 Repeats=100;
			const double Begin=FPlatformTime::Seconds();
			for (int32 Pass=0; Pass<Repeats; ++Pass)
				for (int32 I=0; I<Goals.Num(); ++I)
				{
					FTransform A=Bind[1], B=Bind[4], C=Bind[5];
					AnimationCore::SolveTwoBoneIK(A,B,C,JointTarget,Goals[I],false,1.,1.);
					Native[I]={B.GetLocation(),C.GetLocation()};
				}
			const double Split=FPlatformTime::Seconds();
			FEAnimContactReport Report;
			TMap<FName,FVector> Override;
			FVector& Goal=Override.Add(Rule.Id);
			TArray<FTransform> Pose;
			for (int32 Pass=0; Pass<Repeats; ++Pass)
				for (int32 I=0; I<Goals.Num(); ++I)
				{
					Pose=Bind;
					Goal=Goals[I];
					if (!Compiled.Solve(Rig,Pose,Override,Report) || Report.Passes.FindRef(Rule.Id)!=1 ||
						!Report.OutsideReach.IsEmpty()) return false;
					Actual[I]={Pose[4].GetLocation(),Pose[5].GetLocation()};
				}
			const double End=FPlatformTime::Seconds();
			double MidPeak=0, EndPeak=0, GoalPeak=0;
			for (int32 I=0; I<Goals.Num(); ++I)
			{
				const double MidCm=FVector::Distance(Native[I].Middle,Actual[I].Middle);
				const double EndCm=FVector::Distance(Native[I].End,Actual[I].End);
				const double GoalCm=FVector::Distance(Goals[I],Actual[I].End);
				if (!FMath::IsFinite(MidCm+EndCm+GoalCm)) return false;
				MidPeak=FMath::Max(MidPeak,MidCm);
				EndPeak=FMath::Max(EndPeak,EndCm);
				GoalPeak=FMath::Max(GoalPeak,GoalCm);
				ReferenceCSV+=FString::Printf(TEXT("%d,%.9f,%.9f,%.9f,%.12g,%.12g,%.12g,1\n"),
					I,Goals[I].X,Goals[I].Y,Goals[I].Z,MidCm,EndCm,GoalCm);
			}
			const int32 Count=Goals.Num()*Repeats;
			Timings+=FString::Printf(TEXT("native_ik,%d,%.4f,1,,,\ncompiled_ik,%d,%.4f,1,%.12g,,0\n"),
				Count,1.e6*(Split-Begin),Count,1.e6*(End-Split),GoalPeak);
			UE_LOG(LogTrialContact,Display,TEXT("AnimationCore n=%d samples=%d peak_mid_cm=%.12g peak_end_cm=%.12g peak_goal_cm=%.12g native_us=%.4f compiled_us=%.4f"),
				Count,Goals.Num(),MidPeak,EndPeak,GoalPeak,1.e6*(Split-Begin),1.e6*(End-Split));
			return MidPeak<=.001 && EndPeak<=.001 && GoalPeak<=.001;
		}

		bool Graph()
		{
			const auto& Rig = *Program->Bank->Rig;
			TArray<FTransform> Local, Bind;
			for (const auto& J : Rig.Joints) Local.Add(J.Rest);
			if (!FEAnimMotion::BuildComponentPose(Rig,Local,Bind)) return false;
			FEAnimConstraint Right = Grip, Left = Grip;
			Right.Driver = TEXT("hand_l");
			Left.Id = TEXT("support");
			Left.Joint = TEXT("hand_l");
			Left.Driver = Right.Joint;
			Left.Priority = 100;
			FEAnimContactPlan Compiled;
			TArray<FEAnimConstraint> Rules{Left,Right};
			if (Compiled.Compile(Rig,Rules)) return false;
			Right.Driver=NAME_None;
			Right.Target = FVector(47,23,115);
			Right.Iterations=1;
			Right.LimitDegrees=180;
			TArray<FTransform> Reference = Bind;
			if (!FEAnimContacts::Solve(Rig,MakeArrayView(&Right,1),Reference)) return false;
			const FVector LeftPivot=Reference[2].GetLocation();
			const FVector LeftGoal=LeftPivot+FQuat(FVector::UpVector,.25).RotateVector(Reference[3].GetLocation()-LeftPivot);
			Left.Target=Reference[5].InverseTransformPosition(LeftGoal);
			Rules={Left,Right};
			if (!Compiled.Compile(Rig,Rules) || Compiled.RequiredCPUJoints()[6]) return false;
			FEAnimContactReport Report;
			auto Benchmark = [&](const TCHAR* Label)
			{
				const double Begin = FPlatformTime::Seconds();
				for (int32 I=0; I<100; ++I)
				{
					auto Pose=Bind;
					if (!Compiled.Solve(Rig,Pose,{},Report)) return false;
					for (int32 J=1; J<Pose.Num(); ++J)
					{
						const double Length = FVector::Distance(Pose[J].GetLocation(),Pose[Rig.Joints[J].Parent].GetLocation());
						if (!FMath::IsNearlyEqual(Length,Local[J].GetLocation().Size(),1.e-4)) return false;
					}
				}
				Timings += FString::Printf(TEXT("%s,100,%.4f,%d,%.6f,%.6f,%d\n"),Label,(FPlatformTime::Seconds()-Begin)*1.e6,
					Report.Passes[Grip.Id],Report.ResidualCm[Grip.Id],Report.MaxCorrectionDegrees,Report.OutsideReach.Num());
				return true;
			};
			if (!Benchmark(TEXT("coupled")) || Report.ResidualCm[Right.Id]>.5 || Report.ResidualCm[Left.Id]>.5) return false;
			Right.HingeAxis=FVector::UpVector;
			Right.LimitDegrees=15;
			if (!Compiled.Compile(Rig,MakeArrayView(&Right,1)) || !Benchmark(TEXT("hinge")) ||
				!FMath::IsNearlyEqual(Report.MaxCorrectionDegrees,15.,1.e-5)) return false;
			Right.HingeAxis=FVector::ZeroVector;
			Right.LimitDegrees=180;
			Right.Target=FVector(115,0,0);
			if (!Compiled.Compile(Rig,MakeArrayView(&Right,1)) || !Benchmark(TEXT("two_links")) ||
				!Report.OutsideReach.Contains(Right.Id)) return false;
			const double Initial=Report.ResidualCm[Right.Id];
			Right.Iterations=12;
			if (!Compiled.Compile(Rig,MakeArrayView(&Right,1)) || !Benchmark(TEXT("torso")) ||
				Report.ResidualCm[Right.Id]>=Initial || Report.Passes[Right.Id]>12) return false;
			Right.Target=FVector(2000,0,0);
			return Compiled.Compile(Rig,MakeArrayView(&Right,1)) && Benchmark(TEXT("overreach")) &&
				Report.OutsideReach.Contains(Right.Id) && Report.ResidualCm[Right.Id]>1800;
		}

		bool Render(const FString& Folder)
		{
			EFTest::FScopedGameInstance Game;
			auto* World = Game.GetWorld();
			if (!World || !World->Scene || !FApp::CanEverRender()) return false;
			auto* Actor=World->SpawnActor<AActor>();
			auto* Surface=NewObject<UEAnimSurfaceComponent>(Actor);
			Actor->SetRootComponent(Surface);
			Surface->RegisterComponent();
			auto* Part=NewObject<UEAnimPart>(Actor);
			if (!FEAnimMotion::MakeFixturePart(*Program->Bank->Rig,*Part,Error) ||
				!Surface->Configure(Program->Bank,{Part},Error) || !Surface->SubmitBatch(Draw,false,Error)) return false;
			auto* Camera=World->SpawnActor<AActor>();
			auto* Capture=NewObject<USceneCaptureComponent2D>(Camera);
			Camera->SetRootComponent(Capture);
			Capture->bCaptureEveryFrame=false;
			Capture->bCaptureOnMovement=false;
			Capture->CaptureSource=ESceneCaptureSource::SCS_SceneDepth;
			Capture->FOVAngle=69;
			auto* Target=NewObject<UTextureRenderTarget2D>(Capture);
			Target->InitCustomFormat(1024,384,PF_A32B32G32R32F,true);
			Target->UpdateResourceImmediate(true);
			Capture->TextureTarget=Target;
			Capture->RegisterComponent();
			Camera->SetActorLocationAndRotation(FVector(600,0,74),FRotator(0,180,0));
			World->SendAllEndOfFrameUpdates();
			Capture->CaptureScene();
			FlushRenderingCommands();
			TArray<FLinearColor> Depth;
			if (!Target->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Depth,FReadSurfaceDataFlags(RCM_MinMax)) ||
				Depth.Num()!=1024*384) return false;
			TArray<uint8> Mask;
			int32 Counts[4] = {};
			for (int32 I=0; I<Depth.Num(); ++I)
			{
				const bool Visible=Depth[I].R>400 && Depth[I].R<700;
				Mask.Add(Visible?255:0);
				Counts[(I%1024)/256]+=int32(Visible);
			}
			UE_LOG(LogTrialContact,Display,TEXT("Depth coverage %d %d %d %d"),Counts[0],Counts[1],Counts[2],Counts[3]);
			for (int32 N : Counts) if (N<80) return false;
			return FFileHelper::SaveArrayToFile(Mask,*(Folder/TEXT("Contact-1024x384.gray")));
		}
	};
}
#endif

int32 UTrialContactCommandlet::Main(const FString& Params)
{
#if WITH_DEV_AUTOMATION_TESTS
	TrialContact::FRun Run;
	const bool bDraw = FParse::Param(FCommandLine::Get(),TEXT("AllowCommandletRendering")) &&
		!FParse::Param(FCommandLine::Get(),TEXT("NullRHI"));
	const FString Folder = FPaths::ProjectSavedDir()/TEXT("Trial");
	IFileManager::Get().MakeDirectory(*Folder,true);
	const FString Suffix=bDraw ? TEXT("Rendered") : TEXT("CPU");
	auto Require=[&](bool bOk,const TCHAR* Stage)
	{
		if (!bOk)
		{
			UE_LOG(LogTrialContact,Error,TEXT("Contact failure at %s. %s"),Stage,*Run.Error);
		}
		return bOk;
	};
	if (!Require(Run.Build(),TEXT("bake")) || !Require(Run.Graph(),TEXT("graph")) ||
		!Require(Run.NativeReference(),TEXT("AnimationCore reference")) ||
		!Require(Run.Failures(),TEXT("collision and support"))) return 1;
	for (int32 Hz : {30,60,120,0})
		if (!Require(Run.Sweep(Hz),*FString::Printf(TEXT("sweep %d"),Hz))) return 2;
	auto Save = [&](const TCHAR* Stem,const FString& CSV)
	{
		const FString Path = Folder/(FString(Stem)+TEXT("-")+Suffix+TEXT(".csv"));
		return FFileHelper::SaveStringToFile(CSV,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	if (!Save(TEXT("Contact"),Run.Summary) || !Save(TEXT("ContactTravel"),Run.Travel) ||
		!Save(TEXT("ContactReference"),Run.ReferenceCSV) ||
		!Save(TEXT("ContactTiming"),Run.Timings)) return 3;
	if (bDraw && !Require(Run.Render(Folder),TEXT("rendered depth"))) return 4;
	UE_LOG(LogTrialContact,Display,TEXT("Contact PASS mode=%s travel_hash=%08X marker_poses=%d"),*Suffix,Run.Combined,Run.Draw.Num());
	return 0;
#else
	return 1;
#endif
}
