// Copyright Moon Punch Games. All Rights Reserved.

#include "Motion/EAnimImporter.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/AnimSequence.h"
#include "Animation/MorphTarget.h"
#include "Assets/EFAssetLoading.h"
#include "EAnimPlayback.h"
#include "EAnimProviders.h"
#include "Motion/EAnimPages.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "SkinnedAssetCompiler.h"
#include "Sound/SoundWave.h"
#include "Tests/EAnimNativePose.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "IPAddress.h"
#include "Tests/EAnimStudyView.h"
#include "EAnimScheduler.h"

namespace EAnimConsumerStudy
{
	static FString Argument(const TCHAR* Name)
	{
		FString Value;
		FParse::Value(FCommandLine::Get(),Name,Value,false);
		return Value;
	}

	static bool Save(const TCHAR* File, const FString& Contents)
	{
		const FString Folder = FPaths::ProjectSavedDir()/TEXT("ExtendedAnimationStudy");
		IFileManager::Get().MakeDirectory(*Folder,true);
		return FFileHelper::SaveStringToFile(Contents,*(Folder/File),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	static bool Images()
	{
		return IsRunningCommandlet() && FParse::Param(FCommandLine::Get(),TEXT("ExtendedAnimationImages"));
	}

	// The only source objects are the paths supplied by the consumer. Bakes are transient.
	struct FLook
	{
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TStrongObjectPtr<UEAnimRigBinding> Rig{NewObject<UEAnimRigBinding>()};
		TStrongObjectPtr<UEAnimMotionBank> Bank{NewObject<UEAnimMotionBank>()};
		TStrongObjectPtr<UEAnimMotionProgram> Program{NewObject<UEAnimMotionProgram>()};

		bool Init(const FString& Path,UAnimSequence* Clip,FAutomationTestBase& Test,bool bProjectTerminalTracks=false)
		{
			Mesh.Reset(LoadObject<USkeletalMesh>(nullptr,*Path));
			if (!Mesh.IsValid() || !Clip) return false;
			USkinnedAsset* Wait[] = {Mesh.Get()};
			FSkinnedAssetCompilingManager::Get().FinishCompilation(Wait);
			Rig->SourceMesh = Mesh.Get();
			Bank->Rig = Rig.Get();
			auto& Take = Bank->Takes.AddDefaulted_GetRef();
			Take.Id = TEXT("action");
			Take.Source = Clip;
			Take.RootPolicy = EEAnimRootPolicy::Visual;
			FString Error;
			TArray<FName> Omitted;
			if (!FEAnimImporter::Reimport(*Rig,Error) || !(bProjectTerminalTracks ?
				FEAnimImporter::ProjectTrialTake(*Bank,Omitted,Error) : FEAnimImporter::Reimport(*Bank,Error)))
			{
				Test.AddError(Error);
				return false;
			}
			for (FName Track : Omitted)
				Test.AddInfo(FString::Printf(TEXT("Explicit trial projection of %s excludes terminal track %s with no joint or descendant on %s"),
					*Clip->GetName(),*Track.ToString(),*Mesh->GetName()));
			Program->Bank = Bank.Get();
			return Program->PopulateFromBank();
		}
	};

	static FVector ViewOffset(const UEAnimRigBinding& Rig,const TArray<FTransform>& Pose,FVector Mouth)
	{
		const int32 Head = Rig.FindJoint(TEXT("head"));
		FVector Front = Pose.IsValidIndex(Head) ? (Mouth-Pose[Head].GetLocation()).GetSafeNormal2D() : FVector::RightVector;
		if (Front.IsNearlyZero()) Front = FVector::RightVector;
		return Front;
	}

	struct FHistoryStudy
	{
		FString Timeline = TEXT("look,probe,shape,sample,phase,line_ms,face_ms,offset_ms,expected,applied,previous,landmarks,max_cm,rms_cm,normal_error,history_bytes,upload_bytes,revision,native_gpu_ms,direct_gpu_ms,mean_rgb_delta\n");
		FString Summary = TEXT("look,mesh,lod,probe,shape,peak_history_bytes,vertex_allocation_bytes,morph_payload_bytes,peak_palette_bytes,peak_upload_bytes,peak_working_bytes,max_clock_ms,max_landmark_cm,max_normal_error,previous_errors,verified_packets,velocity_pairs,changed_pixels,native_release,direct_release,native_settled,direct_settled,settled_excess,peak_native_gpu_ms,peak_direct_gpu_ms,observations,native_changed,direct_changed\n");
		FString PassRows = TEXT("look,probe,sample,shader,view,revision,previous_revision,epoch,previous_epoch,cut,reads_previous,verified\n");

		bool Sample(FAutomationTestBase& Test,int32 LookIndex,FLook& Look,FStudyView& View,USkeletalMeshComponent& Native,
			UEAnimSurfaceComponent& Surface,const FString& Probe,UEAnimPart& Part,FEAnimPlayback& Voice,
			const TArray<FTransform>& NativePose,double At)
		{
			// Freeze the body and lens. A single input changes over eight samples.
			// Separate uninterrupted passes keep each renderer's own history intact.
			const float Desired[] = {0,0,.35f,.85f,.85f,0,0,0};
			const TCHAR* Phase[] = {TEXT("reset"),TEXT("neutral"),TEXT("opening"),TEXT("peak"),
				TEXT("hold"),TEXT("release"),TEXT("recover"),TEXT("settled")};
			constexpr int32 Count = UE_ARRAY_COUNT(Desired);
			FProbeImage Shots[2][Count];
			uint64 PeakHistory = 0, LastSerial = 0;
			int32 PeakPalette = 0, PeakUpload = 0, WeightErrors = 0, Velocity = 0;
			uint32 Working = 0;
			double MaxClock = 0, MaxCm = 0, MaxNormal = 0, PeakGpu[2] = {-1,-1};
			TSet<uint64> Verified, Submitted;
			uint64 PriorPacket = 0;
			TArray<FEAnimPassTrace> Traces;
			Surface.ReadPasses(Traces);
			if (!Traces.IsEmpty()) LastSerial = Traces.Last().Serial;
			Voice.Seek(At);
			FString Error;
			for (int32 Path=0; Path<2; ++Path)
			{
				View.Temporal(true);
				Native.SetVisibility(!Path);
				Surface.SetVisibility(!!Path);
				for (int32 I=0; I<Count; ++I)
				{
					const double Line = I/60.;
					FEAnimSurfaceFrame Packet;
					if (Path)
					{
						if (!Voice.SubmitFace(Look.Mesh->GetFName(),2,Line,{{Part.Shape,Desired[I]}}) ||
							!Voice.BuildSurfaceFrame(Packet)) return false;
						Packet.bResetHistory = !I;
						if (!Surface.SubmitFrame(Packet,Error)) { Test.AddError(Error); return false; }
					}
					else View.Position(&Native,At,Part.Shape,Desired[I]);
					auto& Shot = Shots[Path][I];
					const FString Label = FString::Printf(TEXT("History_%d_%s_%d_%s_%s"),LookIndex,*Probe,I,Phase[I],Path?TEXT("Direct"):TEXT("Native"));
					if (!View.Capture(I==1 || I==3 || I==5 || I==7 ? Label : FString(),Shot))
						{ Test.AddError(Label + TEXT(" empty history capture")); return false; }
					PeakGpu[Path] = FMath::Max(PeakGpu[Path],Shot.GpuMs);
					if (!Path) continue;
					const auto* Face = Voice.GetFace();
					const auto Stats = Surface.ReadSurfaceStats();
					const double Offset = FMath::Abs(Face->Clock-Line)*1000.;
					const float Previous = Face->PreviousShapes.FindRef(Part.Shape);
					if (!FMath::IsNearlyEqual(Previous,Desired[FMath::Max(0,I-1)],1.e-5f) ||
						!FMath::IsNearlyEqual(Desired[I],Packet.Morph,1.e-5f)) ++WeightErrors;
					FLandmarks Points;
					if (!Points.Compare(*Look.Mesh,Part,NativePose,Packet.ComponentPose,Desired[I],Packet.Morph)) return false;
					MaxClock = FMath::Max(MaxClock,Offset);
					MaxCm = FMath::Max(MaxCm,Points.Peak);
					MaxNormal = FMath::Max(MaxNormal,Points.PeakNormal);
					PeakPalette = FMath::Max(PeakPalette,Stats.PaletteBytes);
					PeakUpload = FMath::Max(PeakUpload,Stats.UploadBytes);
					PeakHistory = FMath::Max(PeakHistory,uint64(Face->HistoryBytes()));
					Timeline += FString::Printf(TEXT("%d,%s,%s,%d,%s,%.6f,%.6f,%.6f,%.3f,%.3f,%.3f,%d,%.7f,%.7f,%.7f,%llu,%d,%llu,%.6f,%.6f,%.6f\n"),
						LookIndex,*Probe,*Part.Shape.ToString(),I,Phase[I],Line*1000.,Face->Clock*1000.,Offset,Desired[I],Packet.Morph,Previous,
						Points.Count,Points.Peak,FMath::Sqrt(Points.SumSquared/Points.Count),Points.PeakNormal,uint64(Face->HistoryBytes()),
						Stats.UploadBytes,Stats.Revision,Shots[0][I].GpuMs,Shot.GpuMs,Shots[0][I].Difference(Shot));
					Surface.ReadPasses(Traces);
					Submitted.Add(Stats.Revision);
					for (const auto& Trace : Traces)
					{
						if (Trace.Serial<=LastSerial) continue;
						LastSerial=Trace.Serial;
						// Readbacks of static comparison shots can arrive during this run.
						if (!Submitted.Contains(Trace.Revision)) continue;
						if (Trace.bVerified) Verified.Add(Trace.Revision);
						if (Trace.bReadsPrevious && !Trace.bCameraCut && PriorPacket && Trace.Revision==Stats.Revision &&
							Trace.PreviousRevision==PriorPacket &&
							Trace.PreviousRevision!=Trace.Revision && Trace.PreviousEpoch<Trace.Epoch) ++Velocity;
						Working = FMath::Max(Working,Trace.WorkingBytes);
						PassRows += FString::Printf(TEXT("%d,%s,%d,%s,%u,%llu,%llu,%llu,%llu,%d,%d,%d\n"),
							LookIndex,*Probe,I,*Trace.Shader.ToString(),Trace.ViewKey,Trace.Revision,Trace.PreviousRevision,
							Trace.Epoch,Trace.PreviousEpoch,int32(Trace.bCameraCut),int32(Trace.bReadsPrevious),int32(Trace.bVerified));
					}
					PriorPacket = Stats.Revision;
				}
			}
			View.Temporal(false);
			// Use the union of visibly moving pixels from both peak images as
			// a fixed mask. This excludes the clear color and static materials.
			int32 Moving=0, Changed[2]={};
			double Release[2] = {}, Settled[2] = {};
			for (int32 Pixel=0; Pixel<Shots[0][1].Pixels.Num(); ++Pixel)
			{
				auto Delta = [&](int32 Path,int32 I)
				{
					const auto& A = Shots[Path][1].Pixels[Pixel];
					const auto& B = Shots[Path][I].Pixels[Pixel];
					return (FMath::Abs(int32(A.R)-B.R)+FMath::Abs(int32(A.G)-B.G)+FMath::Abs(int32(A.B)-B.B))/3.;
				};
				const bool AffectedNative = Delta(0,3)>=12, AffectedDirect = Delta(1,3)>=12;
				Changed[0] += int32(AffectedNative);
				Changed[1] += int32(AffectedDirect);
				if (!AffectedNative && !AffectedDirect) continue;
				++Moving;
				for (int32 Path=0; Path<2; ++Path)
				{
					Release[Path]+=Delta(Path,5);
					Settled[Path]+=Delta(Path,7);
				}
			}
			for (int32 Path=0; Path<2; ++Path)
			{
				Release[Path] = Moving ? Release[Path]/Moving : -1.;
				Settled[Path] = Moving ? Settled[Path]/Moving : -1.;
			}
			const double Excess = Settled[1]-Settled[0];
			const bool bInputs = WeightErrors==0 && MaxCm<=.5 && MaxNormal<=1.e-4 && MaxClock<=.1;
			const bool bObserved = Changed[0]>=8 && Changed[1]>=8 && Excess<=4 && PeakGpu[0]>0 && PeakGpu[1]>0 && Verified.Num()>=2 && Velocity>0;
			Summary += FString::Printf(TEXT("%d,%s,0,%s,%s,%llu,%llu,%lld,%d,%d,%u,%.6f,%.7f,%.7f,%d,%d,%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%s,%d,%d\n"),
				LookIndex,*Look.Mesh->GetName(),*Probe,*Part.Shape.ToString(),PeakHistory,uint64(Part.Vertices.GetAllocatedSize()),
				int64(Part.Vertices.Num())*24,PeakPalette,PeakUpload,Working,MaxClock,MaxCm,MaxNormal,WeightErrors,
				Verified.Num(),Velocity,Moving,Release[0],Release[1],Settled[0],Settled[1],Excess,PeakGpu[0],PeakGpu[1],
				!bInputs?TEXT("mismatch"):bObserved?TEXT("observed"):TEXT("review"),Changed[0],Changed[1]);
			if (!bInputs) Test.AddError(TEXT("Shape history or source landmark mismatch on ")+Part.Shape.ToString());
			return Save(TEXT("FaceHistory.csv"),Timeline) && Save(TEXT("FaceQuality.csv"),Summary) &&
				Save(TEXT("FacePasses.csv"),PassRows) && bInputs;
		}
	};

	static bool CloseUps(FAutomationTestBase& Test,FLook* Looks,UAnimSequence* Clip)
	{
		FHistoryStudy History;
		FString Rows(TEXT("look,mesh,lod,probe,shape,time_s,weight,landmarks,max_cm,rms_cm,max_bind_normal_error,timing_error_ms,history_bytes,morph_bytes,packet_bytes,native_capture_gpu_ms,direct_capture_gpu_ms,mean_rgb_delta,native_lit,direct_lit\n"));
		for (int32 I=0; I<4; ++I)
		{
			auto& Look = Looks[I];
			FEAnimNativePose Ref(*Look.Mesh);
			FEAnimPlayback NoFace;
			if (!NoFace.Bind(Look.Program.Get()).bSuccess || !NoFace.Start(NAME_None) || NoFace.GetFace()) return false;
			FStudyView View(512);
			auto* Native = View.Native(Look.Mesh.Get(),Clip,FTransform::Identity);
			FVector Front = FVector::RightVector;
			for (const FString& Probe : TArray<FString>{TEXT("jaw"),TEXT("blink"),TEXT("brow"),TEXT("wrinkle")})
			{
				FName Shape;
				for (const auto& Morph : Look.Mesh->GetMorphTargets())
				{
					if (!Morph || !Morph->GetName().Contains(Probe)) continue;
					int32 N = 0;
					if (!Morph->GetMorphTargetDelta(0,N) || !N) continue;
					Shape = Morph->GetFName();
					if (Probe != TEXT("jaw") || Morph->GetName().Contains(TEXT("open"))) break;
				}
				if (Shape.IsNone())
				{
					Test.AddInfo(FString::Printf(TEXT("No standalone %s probe on %s"),*Probe,*Look.Mesh->GetName()));
					if (Probe == TEXT("jaw")) return false;
					continue;
				}
				TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
				Part->SourceMesh = Look.Mesh.Get();
				Part->Shape = Shape;
				Part->Rig = Look.Rig.Get();
				// The surface preserves its last packet across compatible part swaps.
				// An independent shape probe must not inherit the previous morph ID.
				TStrongObjectPtr<UEAnimSurfaceComponent> Surface(NewObject<UEAnimSurfaceComponent>());
				Surface->bTracePasses = true;
				FString Error;
				if (!FEAnimImporter::Reimport(*Part,Error) || !Surface->Configure(Look.Bank.Get(),{Part.Get()},Error))
					{ Test.AddError(Error); return false; }
				View.AddSurface(Surface.Get());
				TStrongObjectPtr<UEAnimMotionProgram> Program(DuplicateObject(Look.Program.Get(),GetTransientPackage()));
				auto& Channel = Program->Channels.AddDefaulted_GetRef();
				Channel.Id = Channel.Semantic = Channel.Shape = Shape;
				Channel.Head = Look.Mesh->GetFName();
				Channel.Type = Probe == TEXT("jaw") ? EEAnimFaceType::Jaw : Probe == TEXT("blink") ? EEAnimFaceType::Blink : EEAnimFaceType::Expression;
				FEAnimPlayback Voice;
				if (!Voice.Bind(Program.Get()).bSuccess || !Voice.Start(NAME_None)) return false;
				Native->ClearMorphTargets();
				int32 Sample = 0;
				const double At = Clip->GetPlayLength()*.37;
				TArray<FTransform> NativePose;
				Ref.Sample(*Clip,At,NativePose);
				FVector Focus = FVector::ZeroVector;
				for (const float Weight : {0.f,.85f})
				{
					Voice.Seek(At);
					if (!Voice.SubmitFace(Channel.Head,1,At,{{Shape,Weight}})) return false;
					FEAnimSurfaceFrame Packet;
					if (!Voice.BuildSurfaceFrame(Packet) || !Surface->SubmitFrame(Packet,Error)) { Test.AddError(Error); return false; }
					FLandmarks Points;
					if (!Points.Compare(*Look.Mesh,*Part,NativePose,Packet.ComponentPose,Weight,Packet.Morph))
						{ Test.AddError(TEXT("Empty or invalid face landmarks on ")+Shape.ToString()); return false; }
					if (Sample==0)
					{
						Focus = Points.Center;
						if (Probe == TEXT("jaw")) Front = ViewOffset(*Look.Rig,NativePose,Focus);
						View.Aim(Focus,Front*64.+FVector(0,0,3));
					}
					FProbeImage A,B;
					const FString Prefix = FString::Printf(TEXT("Face_%d_%s_%d"),I,*Probe,Sample++);
					Surface->SetVisibility(false);
					Native->SetVisibility(true);
					View.Position(Native,At,Shape,Weight);
					if (!View.Capture(Prefix+TEXT("_Native"),A)) { Test.AddError(Prefix+TEXT(" blank native image")); return false; }
					Native->SetVisibility(false);
					Surface->SetVisibility(true);
					if (!View.Capture(Prefix+TEXT("_Direct"),B)) { Test.AddError(Prefix+TEXT(" blank direct image")); return false; }
					const auto Stats = Surface->ReadSurfaceStats();
					const double Timing = FMath::Abs(Voice.GetFace()->Clock - At)*1000.;
					Rows += FString::Printf(TEXT("%d,%s,0,%s,%s,%.6f,%.3f,%d,%.7f,%.7f,%.7f,%.6f,%llu,%lld,%d,%.6f,%.6f,%.6f,%d,%d\n"),
						I,*Look.Mesh->GetName(),*Probe,*Shape.ToString(),At,Weight,Points.Count,Points.Peak,
						FMath::Sqrt(Points.SumSquared/Points.Count),Points.PeakNormal,Timing,uint64(Voice.GetFace()->HistoryBytes()),
						int64(Part->Vertices.Num())*24,Stats.UploadBytes,A.GpuMs,B.GpuMs,A.Difference(B),A.Lit,B.Lit);
					if (Timing>.1 || Points.Peak>.5 || Points.PeakNormal>1.e-4 || !FMath::IsNearlyEqual(Packet.Morph,Weight,1.e-5f))
					{
						Save(TEXT("FaceComparison.csv"),Rows);
						Test.AddError(FString::Printf(TEXT("Facial comparison %s peak %.6f cm timing %.6f ms"),*Prefix,Points.Peak,Timing));
						return false;
					}
				}
				if (!History.Sample(Test,I,Look,View,*Native,*Surface,Probe,*Part,Voice,NativePose,At)) return false;
				View.Scene.RemoveComponent(Surface.Get());
			}
		}
		return Save(TEXT("FaceComparison.csv"),Rows);
	}

	static bool RenderRoute(FAutomationTestBase& Test,FLook* Looks,UAnimSequence* Clip)
	{
		// This benchmark is a playback-only camera path in a private preview world.
		// Fixed floor positions are independent of the project's town simulation.
		int32 Frames = 4;
		FParse::Value(FCommandLine::Get(),TEXT("ExtendedAnimationRouteFrames="),Frames);
		Frames = FMath::Clamp(Frames,4,32);
		FString Error;
		TStrongObjectPtr<UEAnimPart> Bodies[4];
		for (int32 I=0; I<4; ++I)
		{
			Bodies[I].Reset(NewObject<UEAnimPart>());
			Bodies[I]->SourceMesh = Looks[I].Mesh.Get();
			Bodies[I]->Rig = Looks[I].Rig.Get();
			if (!FEAnimImporter::Reimport(*Bodies[I],Error)) { Test.AddError(Error); return false; }
		}
		const TCHAR* Names[] = {TEXT("native"),TEXT("direct"),TEXT("exact_shared"),TEXT("adaptive"),TEXT("rollback")};
		FString Rows(TEXT("actors,looks,frame,path,eye_x,eye_y,eye_z,pose_submit_ms,upload_bytes,submitted_poses,shared,plan,deficit,capture_gpu_ms,lit_pixels,mean_delta_native,mean_delta_direct\n"));
		for (const int32 Count : {1,32,64,244})
		for (const int32 K : {1,4})
		{
			if (K>Count) continue;
			const int32 Width = FMath::CeilToInt(FMath::Sqrt(double(Count)));
			const double Radius = FMath::Max(210.,Width*117.);
			FStudyView View(512);
			// A fixed albedo view tests geometry parity without postprocess
			// quantization noise. Lit images are captured by the close-up study.
			View.Camera->CaptureSource = SCS_BaseColor;
			TArray<USkeletalMeshComponent*> Native;
			TArray<FTransform> Placements;
			TArray<FEAnimPlayback> Players;
			Players.SetNum(Count);
			for (int32 I=0; I<Count; ++I)
			{
				const FVector Spot(((I%Width)-(Width-1)*.5)*105.,((I/Width)-(Width-1)*.5)*105.,0.);
				Placements.Emplace(Spot);
				Native.Add(View.Native(Looks[I%K].Mesh.Get(),Clip,Placements.Last()));
				if (!Players[I].Bind(Looks[I%K].Program.Get()).bSuccess || !Players[I].Start(NAME_None)) return false;
			}
			TArray<UEAnimSurfaceComponent*> Cells;
			for (int32 L=0; L<K; ++L)
			{
				auto* Cell = NewObject<UEAnimSurfaceComponent>();
				if (!Cell->Configure(Looks[L].Bank.Get(),{Bodies[L].Get()},Error)) { Test.AddError(Error); return false; }
				Cell->SetVisibility(false);
				View.AddSurface(Cell);
				Cells.Add(Cell);
			}
			TArray<FProbeImage> References,Direct;
			References.SetNum(Frames);
			Direct.SetNum(Frames);
			TArray<FEAnimMeasurements> Costs;
			Costs.SetNum(Frames);
			FEAnimScheduler Scheduler;
			const FString Revision = FString::Printf(TEXT("editor_route_%d_%d"),Count,K);
			for (int32 Path=0; Path<5; ++Path)
			{
				const bool bNative = Path==0 || Path==4;
				for (auto* Component : Native) Component->SetVisibility(bNative);
				for (auto* Cell : Cells)
				{
					Cell->SetVisibility(!bNative);
					if (Path==4) View.Scene.RemoveComponent(Cell);
				}
				if (Path==4) { Cells.Reset(); Players.Reset(); }
				View.bDirty = true;
				for (int32 Frame=0; Frame<Frames; ++Frame)
				{
					const double Alpha = double(Frame)/(Frames-1);
					const double Theta = (Alpha-.5)*1.8;
					const FVector Eye = FVector(FMath::Sin(Theta)*Radius,FMath::Cos(Theta)*Radius,Radius*(.17+.33*Alpha));
					View.Aim(FVector(0,0,105),Eye);
					FEAnimPlan Plan;
					auto& Model = Costs[Frame];
					if (Path==3) Plan = Scheduler.Select(Model,Revision,Count,*GetDefault<UEAnimQualityProfile>());
					const bool bShared = Path==2 || (Path==3 && Plan.bShared && Plan.bFeasible);
					int32 Upload=0, Poses=0;
					const double Start = FPlatformTime::Seconds();
					TArray<FEAnimSurfaceFrame> Packets[4];
					for (int32 I=0; I<Count; ++I)
					{
						const double Phase = FMath::Frac(.08+.74*Alpha+((I/K)%8)/8.);
						const double At = Phase*Clip->GetPlayLength();
						if (bNative) { View.Position(Native[I],At); ++Poses; continue; }
						auto& Packet = Packets[I%K].AddDefaulted_GetRef();
						Players[I].Seek(At);
						if (!Players[I].BuildSurfaceFrame(Packet)) return false;
						Packet.Placement = Placements[I];
						Packet.InstanceId = I+1;
						Packet.bResetHistory = Frame==0;
					}
					for (int32 L=0; !bNative && L<K; ++L)
					{
						if (!Cells[L]->SubmitBatch(Packets[L],bShared,Error)) { Test.AddError(Error); return false; }
						const auto Stats = Cells[L]->ReadSurfaceStats();
						Upload += Stats.UploadBytes;
						Poses += Stats.Poses;
					}
					const double Cpu = 1000.*(FPlatformTime::Seconds()-Start);
					FProbeImage Image;
					const FString Label = FString::Printf(TEXT("Route_%d_%d_%s_%d"),Count,K,Names[Path],Frame);
					if (!View.Capture(Frame==0 || Frame==Frames-1 ? Label : FString(),Image))
						{ Test.AddError(Label+TEXT(" blank route image")); return false; }
					if (Path==0) References[Frame] = Image;
					if (Path==1) Direct[Frame] = Image;
					if (Path==1 || Path==2)
					{
						Model.Revision=Revision;
						Model.Population=Count;
						auto& Candidate = Path==1 ? Model.Direct : Model.Shared;
						Candidate.Name = FName(Names[Path]);
						Candidate.Cost.Game=Cpu;
						Candidate.Cost.GPU=FMath::Max(0.,Image.GpuMs);
						Candidate.Cost.Upload=Upload;
						Candidate.bAccurate=Image.Difference(Direct[Frame])<1.;
					}
					const double NativeDelta = Image.Difference(References[Frame]);
					const double DirectDelta = Image.Difference(Direct[Frame]);
					const FVector EyePoint = Eye + FVector(0,0,105);
					Rows += FString::Printf(TEXT("%d,%d,%d,%s,%.3f,%.3f,%.3f,%.6f,%d,%d,%d,%s,%d,%.6f,%d,%.6f,%.6f\n"),
						Count,K,Frame,Names[Path],EyePoint.X,EyePoint.Y,EyePoint.Z,Cpu,Upload,Poses,int32(bShared),*Plan.Reason.ToString(),
						int32(!Plan.bFeasible),Image.GpuMs,Image.Lit,NativeDelta,DirectDelta);
					if ((Path==4 && NativeDelta>1.) || (Path==3 && DirectDelta>1.))
					{
						Save(TEXT("RenderRoute.csv"),Rows);
						Test.AddError(FString::Printf(TEXT("%s rollback or adaptive mean error %.4f exceeds 1 RGB level"),*Label,Path==4?NativeDelta:DirectDelta));
						return false;
					}
				}
			}
			Test.AddInfo(FString::Printf(TEXT("Preview route %d actors %d looks %d samples per path, detached and restored native components"),Count,K,Frames));
			if (!Save(TEXT("RenderRoute.csv"),Rows)) return false;
		}
		return true;
	}

	static bool Matrix(FAutomationTestBase& Test, const TArray<FString>& Paths, UAnimSequence* Clip)
	{
		FLook Looks[4];
		for (int32 I=0; I<4; ++I) if (!Looks[I].Init(Paths[I],Clip,Test)) return false;

		// Each native sampler owns an FMemMark. Their lifetime must nest in stack order.
		FEAnimNativePose A(*Looks[0].Mesh), B(*Looks[1].Mesh), C(*Looks[2].Mesh), D(*Looks[3].Mesh);
		FEAnimNativePose* Native[] = {&A,&B,&C,&D};
		const TCHAR* Backends[] = {TEXT("native_ue_cpu"),TEXT("direct_cpu"),TEXT("shared_cpu")};
		const TCHAR* Patterns[] = {TEXT("same_clock"),TEXT("eight_clocks"),TEXT("independent_clocks")};
		int32 Frames = 32;
		FParse::Value(FCommandLine::Get(),TEXT("ExtendedAnimationFrames="),Frames);
		Frames = FMath::Clamp(Frames,8,240);
		FString Rows(TEXT("actors,looks,pattern,frame,path,pose_ms,unique_samples,joints_reused,joints_rebuilt,max_error_cm\n"));
		FString Summary(TEXT("actors,looks,pattern,path,frames,p50_ms,p95_ms,p99_ms,max_ms,peak_position_cm,peak_angle_deg\n"));
		const double Duration = Clip->GetPlayLength();
		for (int32 Count : {1,32,64,244})
		for (int32 LookCount : {1,4})
		{
			if (Count < LookCount) continue;
			TArray<FEAnimPlayback> Players;
			Players.SetNum(Count);
			for (int32 I=0; I<Count; ++I)
			{
				if (!Players[I].Bind(Looks[I%LookCount].Program.Get()).bSuccess || !Players[I].Start(NAME_None)) return false;
			}
			TArray<TArray<FTransform>> Poses[3];
			for (auto& Batch : Poses) Batch.SetNum(Count);
			for (int32 Pattern=0; Pattern<3; ++Pattern)
			{
				if (Count == 1 && Pattern) continue;
				double PeakPosition=0, PeakAngle=0;
				TArray<double> Times[3];
				TArray<double> SourceTimes;
				SourceTimes.SetNum(Count);
				for (int32 Frame=-3; Frame<Frames; ++Frame)
				{
					for (int32 I=0; I<Count; ++I)
					{
						const double Offset = Pattern==0 ? 0. : Pattern==1 ? ((I/LookCount)%8)/8. : double(I)/Count;
						SourceTimes[I] = FMath::Frac((Frame+3.)/(Frames+3.)+Offset)*Duration;
						Players[I].Seek(SourceTimes[I]);
					}
					double Elapsed[3] = {};
					int32 Samples = 0, Reused = 0, Rebuilt = 0;
					// Interleave execution order. External clocks, imports and comparison are untimed.
					for (int32 Pass=0; Pass<3; ++Pass)
					{
						const int32 Method = (Frame+3+Pass)%3;
						const double Start = FPlatformTime::Seconds();
						{
							FEAnimPoseCache Cache;
							for (int32 I=0; I<Count; ++I)
							{
								auto& Out = Poses[Method][I];
								if (!Method) Native[I%LookCount]->Sample(*Clip,SourceTimes[I],Out);
								else if (!Players[I].Evaluate(Out,Method==2 ? &Cache : nullptr)) return false;
							}
							if (Method==2) { Samples=Cache.Samples.Num(); Reused=Cache.Reused; Rebuilt=Cache.Rebuilt; }
						}
						Elapsed[Method] = (FPlatformTime::Seconds()-Start)*1000.;
					}
					double Error=0;
					for (int32 I=0; I<Count; ++I)
					{
						const auto& Ref = Poses[0][I];
						if (Ref.Num()!=Poses[1][I].Num() || Ref.Num()!=Poses[2][I].Num()) return false;
						for (int32 J=0; J<Ref.Num(); ++J)
						{
							const FTransform& Result = Poses[1][I][J];
							if (!Result.IsValid() || !Result.Equals(Poses[2][I][J],1.e-6)) return false;
							Error = FMath::Max(Error,FVector::Dist(Ref[J].GetTranslation(),Result.GetTranslation()));
							PeakAngle = FMath::Max(PeakAngle,FMath::RadiansToDegrees(
								Ref[J].GetRotation().GetNormalized().AngularDistance(Result.GetRotation().GetNormalized())));
						}
					}
					PeakPosition = FMath::Max(PeakPosition,Error);
					if (Frame<0) continue;
					for (int32 M=0; M<3; ++M)
					{
						Times[M].Add(Elapsed[M]);
						Rows += FString::Printf(TEXT("%d,%d,%s,%d,%s,%.6f,%d,%d,%d,%.6f\n"),
							Count,LookCount,Patterns[Pattern],Frame,Backends[M],Elapsed[M],M==2?Samples:Count,
							M==2?Reused:0,M==2?Rebuilt:0,M==0?0.:Error);
					}
				}
				for (int32 M=0; M<3; ++M)
				{
					auto& Sorted = Times[M];
					Sorted.Sort();
					auto P = [&](double Quantile){return Sorted[FMath::CeilToInt(Quantile*Frames)-1];};
					const FString Row = FString::Printf(TEXT("%d,%d,%s,%s,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f"),
						Count,LookCount,Patterns[Pattern],Backends[M],Frames,P(.5),P(.95),P(.99),Sorted.Last(),
						M==0?0.:PeakPosition,M==0?0.:PeakAngle);
					Summary += Row + TEXT("\n");
					if (Count==244) Test.AddInfo(Row);
				}
				if (PeakPosition > .5 || PeakAngle > 1)
				{
					Test.AddError(FString::Printf(TEXT("CPU matrix exceeds tolerance %.6f cm, %.6f degrees"),PeakPosition,PeakAngle));
					return false;
				}
			}
		}
		if (!Save(TEXT("PoseFrames.csv"),Rows) || !Save(TEXT("PoseSummary.csv"),Summary)) return false;
		return !Images() || (CloseUps(Test,Looks,Clip) && RenderRoute(Test,Looks,Clip));
	}

	static bool Conversation(FAutomationTestBase& Test, const FString& Body, UAnimSequence* Clip)
	{
		FLook Look;
		if (!Look.Init(Body,Clip,Test)) return false;
		const int32 Hand = Look.Rig->FindJoint(*Argument(Images() ? TEXT("ExtendedAnimationSaleHand=") : TEXT("ExtendedAnimationGrip=")));
		const int32 Finger = Images() ? Look.Rig->FindJoint(*Argument(TEXT("ExtendedAnimationSaleFinger="))) : INDEX_NONE;
		if (Images() && Finger==INDEX_NONE) { Test.AddError(TEXT("Missing sale palm reference")); return false; }
		TStrongObjectPtr<UStaticMesh> Prop(LoadObject<UStaticMesh>(nullptr,*Argument(TEXT("ExtendedAnimationProp="))));
		if (Hand < 0 || !Prop.IsValid()) return false;
		TArray<FString> Modules;
		Argument(TEXT("ExtendedAnimationParts=")).ParseIntoArray(Modules,TEXT(","),true);
		if (Modules.Num() < 4) return false;
		TArray<TStrongObjectPtr<UEAnimPart>> Parts;
		TArray<TStrongObjectPtr<USkeletalMesh>> Sources;
		FString Error;
		const FName Mouth(TEXT("spoken"));
		for (int32 I=0; I<Modules.Num(); ++I)
		{
			USkeletalMesh* Source = LoadObject<USkeletalMesh>(nullptr,*Modules[I]);
			if (!Source) return false;
			Sources.Emplace(Source);
			USkinnedAsset* Pending[] = {Source};
			FSkinnedAssetCompilingManager::Get().FinishCompilation(Pending);
			auto* Part = NewObject<UEAnimPart>();
			Parts.Emplace(Part);
			Part->Rig = Look.Rig.Get();
			Part->SourceMesh = Source;
			if (I<2)
			{
				for (const auto& Morph : Source->GetMorphTargets())
				{
					if (!Morph || !Morph->GetName().Contains(TEXT("jaw"))) continue;
					Part->Shape = Morph->GetFName();
					if (Morph->GetName().Contains(TEXT("open"))) break;
				}
				if (Part->Shape.IsNone()) { Test.AddError(TEXT("Head has no jaw shape")); return false; }
				auto& Channel = Look.Program->Channels.AddDefaulted_GetRef();
				Channel.Head = Channel.Id = Source->GetFName();
				Channel.Type = EEAnimFaceType::Speech;
				Channel.Semantic = Mouth;
				Channel.Shape = Part->Shape;
			}
			if (!FEAnimImporter::Reimport(*Part,Error)) { Test.AddError(Error); return false; }
			Test.AddInfo(FString::Printf(TEXT("Module %s vertices=%d shape=%s"),*Source->GetName(),Part->Vertices.Num(),*Part->Shape.ToString()));
		}

		auto Interrupt = Look.Program->States[0];
		Interrupt.Id = TEXT("replace");
		Interrupt.BlendSeconds = .12;
		Look.Program->States.Add(Interrupt);
		auto& Rule = Look.Program->Rules.AddDefaulted_GetRef();
		Rule.Id = Rule.Trigger = TEXT("interrupt");
		Rule.From = Look.Program->Entry;
		Rule.To = Interrupt.Id;
		FEAnimPlayback Player;
		const FEFResult Bound = Player.Bind(Look.Program.Get());
		if (!Bound.bSuccess || !Player.Start(NAME_None)) { Test.AddError(Bound.ToString()); return false; }

		// Delay consumption of the real async result until a replacement has taken ownership.
		const FSoftObjectPath WavePath(Argument(TEXT("ExtendedAnimationVoice=")));
		const FName First = Sources[0]->GetFName();
		if (!Player.SubmitFace(First,1,0,{})) return false;
		auto PendingLine = EFAssets::Preload({WavePath});
		if (!PendingLine || !Player.SubmitFace(First,2,0,{{Mouth,0.f}})) return false;
		const double TextSeconds = 1.25;
		Player.AdvanceClocks(.05,TextSeconds,0,0);
		if (!Player.GetFace() || !FMath::IsNearlyEqual(Player.GetFace()->Clock,TextSeconds,1.e-5)) return false;
		PendingLine->WaitUntilComplete(30.f);
		auto* Wave = Cast<USoundWave>(WavePath.ResolveObject());
		if (!Wave || !PendingLine->HasLoadCompleted()) return false;
		if (Player.SubmitFace(First,1,TextSeconds,{{Mouth,1.f}}) || Player.GetFace()->Serial!=2 ||
			Player.GetFace()->Shapes.FindRef(Parts[0]->Shape)!=0) return false;
		TArray<uint8> PCM;
		uint32 Rate = 0;
		uint16 Channels = 0;
		if (!Wave->GetImportedSoundWaveData(PCM,Rate,Channels) || Rate<1000 || !Channels) return false;
		const int32 Samples = PCM.Num()/sizeof(int16);
		const int32 Window = FMath::Max(1,int32(Rate)/50)*Channels;
		if (Samples < 8*Window) return false;
		const auto* Audio = reinterpret_cast<const int16*>(PCM.GetData());
		TArray<float> Envelope;
		double Peak = 0;
		for (int32 A=0; A<Samples; A+=Window)
		{
			const int32 End = FMath::Min(Samples,A+Window);
			double Energy = 0;
			for (int32 I=A; I<End; ++I) Energy += double(Audio[I])*Audio[I];
			const double RMS = FMath::Sqrt(Energy/(End-A));
			Peak = FMath::Max(Peak,RMS);
			Envelope.Add(float(RMS));
		}
		if (Peak<=0) return false;
		TStrongObjectPtr<UEAnimSurfaceComponent> Surface(NewObject<UEAnimSurfaceComponent>());
		FString Rows(TEXT("line,time_s,head,sleeve,envelope,morph,prop_x_cm,prop_y_cm,prop_z_cm,max_bind_delta_cm\n"));
		TUniquePtr<FStudyView> View;
		UStaticMeshComponent* Item = nullptr;
		FString ImageRows(TEXT("sample,phase,head,sleeve,time_s,source_s,face_clock_s,weight,previous_weight,history_bytes,packet_bytes,pack_ms,capture_gpu_ms,lit_pixels\n"));
		if (Images())
		{
			View = MakeUnique<FStudyView>(512);
			Item = NewObject<UStaticMeshComponent>();
			Item->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Item->SetCastShadow(false);
			Item->SetVisibleInRayTracing(false);
			Item->SetStaticMesh(Prop.Get());
			View->Scene.AddComponent(Item,FTransform::Identity);
		}
		int32 Head = INDEX_NONE, Sleeve = INDEX_NONE, Changes = 0;
		double MaxOffset = 0;
		for (int32 I=0; I<Envelope.Num(); ++I)
		{
			const int32 H = I >= Envelope.Num()/3 ? 1 : 0;
			const int32 S = I >= Envelope.Num()/2 ? 3 : 2;
			const double Time = double(I*Window)/(Rate*Channels);
			const float Value = float(Envelope[I]/Peak);
			if (I) Player.AdvanceClocks(double(Window)/(Rate*Channels),0,0,0);
			if (I==Envelope.Num()/2 && !Player.Trigger(Rule.Trigger)) return false;
			if (Head!=H || Sleeve!=S)
			{
				Head=H; Sleeve=S;
				TArray<UEAnimPart*> Active = {Parts[H].Get(),Parts[S].Get()};
				for (int32 P=4; P<Parts.Num(); ++P) Active.Add(Parts[P].Get());
				if (!Surface->Configure(Look.Bank.Get(),Active,Error)) { Test.AddError(Error); return false; }
				if (View && Changes == 0) View->AddSurface(Surface.Get());
				++Changes;
			}
			if (!Player.SubmitFace(Sources[H]->GetFName(),3,Time,{{Mouth,Value}})) return false;
			FEAnimSurfaceFrame Frame;
			if (!Player.BuildSurfaceFrame(Frame) || !Frame.ComponentPose.IsValidIndex(Hand) ||
				!Surface->SubmitFrame(Frame,Error)) { Test.AddError(Error); return false; }
			if (Frame.MorphId != Parts[H]->Shape || !FMath::IsNearlyEqual(Frame.Morph,Value,1.e-5f)) return false;
			// The offer is on an upturned palm. Keep the anvil upright with its
			// bottom resting between the wrist and the middle knuckle.
			auto Offered = [&](const FEAnimSurfaceFrame& Current)
			{
				if (!View) return Current.ComponentPose[Hand];
				const FVector Palm = FMath::Lerp(Current.ComponentPose[Hand].GetLocation(),Current.ComponentPose[Finger].GetLocation(),.65);
				const auto Bounds = Prop->GetBounds();
				const FVector Bottom = Bounds.Origin-FVector(0,0,Bounds.BoxExtent.Z);
				const FQuat Upright(FVector::UpVector,UE_DOUBLE_HALF_PI);
				return FTransform(Upright,Palm+FVector(0,0,4.25)-Upright.RotateVector(Bottom*.25),FVector(.25));
			};
			const FVector Point = Offered(Frame).TransformPosition(Prop->GetBounds().Origin);
			if (Point.ContainsNaN()) return false;
			if (View)
			{
				auto Shot = [&](const TCHAR* Phase,const FEAnimSurfaceFrame& Current,bool Wide)
				{
					const int32 Neck = Look.Rig->FindJoint(TEXT("head"));
					const FVector Pivot = Current.ComponentPose.IsValidIndex(Neck) ? Current.ComponentPose[Neck].GetLocation() : FVector(0,0,165);
					FVector Mouth = FVector::ZeroVector;
					int32 Count = 0;
					for (const auto& V : Parts[H]->Vertices)
					{
						if (V.Delta.IsNearlyZero()) continue;
						for (int32 K=0;K<FEAnimVertex::MaxInfluences;++K)
						{
							const float W = V.GetWeight(K);
							if (W<=0) continue;
							const int32 J = V.GetJoint(K);
							const auto M = Parts[H]->InverseBinds[J]*FMatrix44f(Current.ComponentPose[J].ToMatrixWithScale());
							Mouth += FVector(FVector3f(M.TransformPosition(V.Position)))*W;
						}
						++Count;
					}
					if (!Count) return false;
					Mouth /= Count;
					const FVector Front = ViewOffset(*Look.Rig,Current.ComponentPose,Mouth);
					const FTransform Grip = Offered(Current);
					Item->SetWorldTransform(Grip);
					View->Aim(Wide ? FMath::Lerp(Pivot,Grip.GetLocation(),.32)-FVector(0,0,16) : Mouth,
						Front*(Wide ? 205. : 58.)+FVector(0,0,Wide?36.:4.));
					FProbeImage Image;
					const FString Name = FString::Printf(TEXT("Sale_%03d_%s"),I,Phase);
					if (!View->Capture(Name,Image)) { Test.AddError(Name+TEXT(" blank sale image")); return false; }
					const auto* Face = Player.GetFace();
					const auto Stats = Surface->ReadSurfaceStats();
					ImageRows += FString::Printf(TEXT("%d,%s,%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%llu,%d,%.6f,%.6f,%d\n"),
						I,Phase,H,S,Time,Player.Time(),Face->Clock,Current.Morph,Face->PreviousShapes.FindRef(Parts[H]->Shape),
						uint64(Face->HistoryBytes()),Stats.UploadBytes,Stats.PackMilliseconds,Image.GpuMs,Image.Lit);
					return true;
				};
				if (I==0 && !Shot(TEXT("wide"),Frame,true)) return false;
				if (I==2 && !Shot(TEXT("promotion"),Frame,false)) return false;
				if (I==Envelope.Num()/4)
				{
					const double At = Player.Time();
					Player.AdvanceClocks(0,0,0,0);
					if (Player.Time()!=At || !Shot(TEXT("paused"),Frame,false)) return false;
					Player.Seek(.15);
					if (!Player.SubmitFace(Sources[H]->GetFName(),3,Time,{{Mouth,Value}})) return false;
					FEAnimSurfaceFrame Seek;
					if (!Player.BuildSurfaceFrame(Seek) || !Surface->SubmitFrame(Seek,Error) || !Shot(TEXT("seek"),Seek,false)) return false;
				}
				if (I==Envelope.Num()/3-1 && !Shot(TEXT("before_head"),Frame,false)) return false;
				if (I==Envelope.Num()/3 && !Shot(TEXT("head_swap"),Frame,false)) return false;
				if (I==Envelope.Num()/2-1 && !Shot(TEXT("before_gesture"),Frame,true)) return false;
				if (I==Envelope.Num()/2 && !Shot(TEXT("sleeve_interrupt"),Frame,true)) return false;
				if (I==Envelope.Num()/2+4 && !Shot(TEXT("blend"),Frame,true)) return false;
				if (I==Envelope.Num()-1)
				{
					if (!Shot(TEXT("end"),Frame,false)) return false;
					Player.AdvanceClocks(.32,.32,0,0);
					FEAnimSurfaceFrame Fallback;
					if (!Player.BuildSurfaceFrame(Fallback) || Fallback.Morph>1.e-4 ||
						!Surface->SubmitFrame(Fallback,Error) || !Shot(TEXT("dropped_input"),Fallback,false)) return false;
				}
			}
			double Offset = 0;
			for (const auto& V : Parts[H]->Vertices) Offset = FMath::Max(Offset,double(V.Delta.Size()*Frame.Morph));
			MaxOffset = FMath::Max(MaxOffset,Offset);
			Rows += FString::Printf(TEXT("3,%.6f,%d,%d,%.6f,%.6f,%.5f,%.5f,%.5f,%.5f\n"),
				Time,H,S,Value,Frame.Morph,Point.X,Point.Y,Point.Z,Offset);
		}
		Test.AddInfo(FString::Printf(TEXT("Voice=%s rate=%u frames=%d unvoiced_s=%.2f stale_serial_rejected=1 part_configurations=%d peak_bind_delta_cm=%.5f prop=%s"),
			*Wave->GetName(),Rate,Envelope.Num(),TextSeconds,Changes,MaxOffset,*Prop->GetName()));
		return Changes==3 && MaxOffset>0 && Player.CurrentState()==Interrupt.Id && Save(TEXT("CustomerLine.csv"),Rows) &&
			(!View || Save(TEXT("RenderedSale.csv"),ImageRows));
	}

	static bool Attack(FAutomationTestBase& Test)
	{
		TStrongObjectPtr<UAnimSequence> Strike(LoadObject<UAnimSequence>(nullptr,*Argument(TEXT("ExtendedAnimationAttack="))));
		FLook Guard;
		if (!Guard.Init(Argument(TEXT("ExtendedAnimationGuard=")),Strike.Get(),Test,true)) return false;
		double Impact = 0, Length = 0;
		if (!FParse::Value(FCommandLine::Get(),TEXT("ExtendedAnimationImpact="),Impact) ||
			!FParse::Value(FCommandLine::Get(),TEXT("ExtendedAnimationStrikeLength="),Length) ||
			!(Length > Impact && Impact > 0)) return false;
		const int32 Grip = Guard.Rig->FindJoint(*Argument(TEXT("ExtendedAnimationGrip=")));
		if (Grip < 0) return false;
		const double Duration = Strike->GetPlayLength();
		FEAnimNativePose Ref(*Guard.Mesh);
		const FEAnimTake& Take = Guard.Bank->Takes[0];
		double PeakCm = 0, PeakDegrees = 0;
		for (int32 Key = 0; Key < Take.KeyCount; ++Key)
		{
			const double Time = Duration * Key / FMath::Max(1,Take.KeyCount-1);
			TArray<FTransform> Reference, Local, Actual;
			Ref.Sample(*Strike,Time,Reference);
			if (!Take.Sample(*Guard.Rig,Time,Local) || !FEAnimMotion::BuildComponentPose(*Guard.Rig,Local,Actual) ||
				Actual.Num()!=Reference.Num()) return false;
			for (int32 J=0; J<Actual.Num(); ++J)
			{
				PeakCm = FMath::Max(PeakCm,FVector::Distance(Actual[J].GetLocation(),Reference[J].GetLocation()));
				PeakDegrees = FMath::Max(PeakDegrees,FMath::RadiansToDegrees(
					Actual[J].GetRotation().GetNormalized().AngularDistance(Reference[J].GetRotation().GetNormalized())));
			}
		}
		Test.AddInfo(FString::Printf(TEXT("Guard native comparison %d keys, %d retained joints, peak %.6f cm, %.6f degrees"),
			Take.KeyCount,Guard.Rig->Joints.Num(),PeakCm,PeakDegrees));
		if (!Test.TestTrue(TEXT("All retained guard joints match Unreal"),PeakCm<=.5 && PeakDegrees<=1.)) return false;
		const double AttackRate = Duration/Length;
		auto& State = Guard.Program->States[0];
		State.Rate = float(AttackRate);
		auto& Cue = Guard.Program->Cues.AddDefaulted_GetRef();
		Cue.Id = TEXT("contact");
		Cue.State = State.Id;
		Cue.bWindow = true;
		Cue.Time = Impact*AttackRate;
		Cue.End = FMath::Min(Duration,Cue.Time+.05*AttackRate);
		TMap<FName,FGuid> Members;
		const FName A(TEXT("source")), B(TEXT("recipient"));
		for (FName Key : {A,B})
		{
			auto& Role = Guard.Program->Roles.AddDefaulted_GetRef();
			Role.Id = Role.Claim = Key;
			Role.State = State.Id;
			Role.Beat = Cue.Time;
			Members.Add(Key,FGuid::NewGuid());
		}

		// Reserve a visual read without publishing a GPU upload. Gameplay pose must remain available.
		TStrongObjectPtr<UEAnimPageSet> Set(NewObject<UEAnimPageSet>());
		TArray<TStrongObjectPtr<UEAnimMotionPage>> Pages;
		FString Error;
		if (!Set->Build(Guard.Bank.Get(),[&](FName,int32)
		{
			Pages.Emplace(NewObject<UEAnimMotionPage>());
			return Pages.Last().Get();
		},Error)) { Test.AddError(Error); return false; }
		auto Pool = MakeShared<FEAnimPagePool>(Set.Get(),1,64LL*1024*1024);
		const TArray<FEAnimPageRead> Reads = {{State.Clip,Cue.Time}};
		const uint64 Lease = Pool->Reserve(Reads,Error);
		TArray<uint64> Tickets;
		if (!Lease || Pool->Resolve(Lease,Tickets)) return false;
		FEAnimPlayback Player;
		if (!Player.Bind(Guard.Program.Get()).bSuccess || !Player.Start(NAME_None)) return false;
		Player.Advance(Impact*.8);
		Player.Advance(.15+Impact*.2);
		int32 Open = 0, Close = 0;
		for (const auto& Event : Player.Events)
		{
			if (Event.Id!=Cue.Id) continue;
			Open += int32(Event.Kind==EEAnimBoundary::Open);
			Close += int32(Event.Kind==EEAnimBoundary::Close);
		}
		if (Open!=1 || Close!=1 || Player.Windows.Contains(Cue.Id)) return false;
		Player.Seek(Cue.Time+.001);
		if (!Player.Windows.Contains(Cue.Id)) return false;
		TArray<FTransform> Native, Direct;
		Ref.Sample(*Strike,Cue.Time+.001,Native);
		if (!Player.Evaluate(Direct)) return false;
		Pool->Release(Lease);
		if (Pool->BytesInUse()!=0) return false;
		const FTransform Corner(FQuat(FVector::UpVector,UE_DOUBLE_HALF_PI),FVector(0,90,120));
		const FVector NativeGrip = Corner.TransformPosition(Native[Grip].GetTranslation());
		const FVector ActualGrip = Corner.TransformPosition(Direct[Grip].GetTranslation());
		const double Distance = FVector::Distance(NativeGrip,ActualGrip);
		if (Distance>.5) return false;
		const FGuid Entity = FGuid::NewGuid();
		// Two local UDP endpoints, ephemeral ports. Never bind a wildcard address
		// or join the project's active platform service.
		auto* Network = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		if (!Network) return false;
		auto ServerSocket = Network->CreateUniqueSocket(NAME_DGram,TEXT("Animation host"),FNetworkProtocolTypes::IPv4);
		auto ClientSocket = Network->CreateUniqueSocket(NAME_DGram,TEXT("Animation guest"),FNetworkProtocolTypes::IPv4);
		auto Bind = [&](FSocket& Socket,FInternetAddr& Address)
		{
			bool bValid = false;
			Address.SetIp(TEXT("127.0.0.1"),bValid);
			Address.SetPort(0);
			if (!bValid || !Socket.Bind(Address) || !Socket.SetNonBlocking(true)) return false;
			Socket.GetAddress(Address);
			return Address.GetPort() > 0 && Address.ToString(false) == TEXT("127.0.0.1");
		};
		auto HostAddress = Network->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		auto GuestAddress = Network->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
		if (!ServerSocket || !ClientSocket || !Bind(*ServerSocket,*HostAddress) || !Bind(*ClientSocket,*GuestAddress))
		{
			Test.AddError(TEXT("Could not bind isolated IPv4 loopback endpoints"));
			return false;
		}
		FString HostLog(TEXT("port,guest_port,cut_ms,life,revision,time_s,bytes,carry_owner,attack,travel_x,travel_y,travel_z,grip_x,grip_y,grip_z\n"));
		FString GuestLog(TEXT("port,host_port,cut_ms,life,revision,bytes,owner,attack,corrections,correction_cm,grip_error_cm,stale,return_us\n"));
		double Reach = 0, Vertical = 0;
		FParse::Value(FCommandLine::Get(),TEXT("ExtendedAnimationReach="),Reach);
		FParse::Value(FCommandLine::Get(),TEXT("ExtendedAnimationVertical="),Vertical);
		auto InRange = [&](const FVector& Feet)
		{
			return FVector::Dist2D(Corner.GetLocation(),Feet)<=Reach && FMath::Abs(Corner.GetLocation().Z-Feet.Z)<=Vertical;
		};
		if (Reach > 0 && Vertical > 0)
		{
			if (!InRange(Corner.TransformPosition(FVector(Reach-.01,0,Vertical-.01))) ||
				InRange(Corner.TransformPosition(FVector(Reach+.01,0,0))) ||
				InRange(Corner.TransformPosition(FVector(0,0,Vertical+.01)))) return false;
			Test.AddInfo(FString::Printf(TEXT("Study reach cylinder %.2f x +/-%.2f cm accepts just inside, rejects radial and vertical misses"),Reach,Vertical));
		}
		FEAnimReplica Guest;
		int32 Life = 0;
		FString Rows(TEXT("cancel_ms,visual_grabs,owner,corrections,attack_open,attack_close,grip_error_cm\n"));
		for (int32 Cut : {449,450,451,-1})
		{
			FEAnimScene Host;
			if (!Host.Begin(*Guard.Program,Members,Entity,++Life,1,A,B,.45).bSuccess) return false;
			Host.Snapshot.Travel = FTransform::Identity;
			int32 Corrections=0;
			FTransform Accepted = FTransform::Identity;
			auto Apply = [&]()
			{
				const double Start = FPlatformTime::Seconds();
				TArray<uint8> Wire,Buffer;
				Buffer.SetNumUninitialized(65536);
				if (!Host.Snapshot.Encode(Wire)) return EEAnimDelivery::Invalid;
				auto Transfer = [&](FSocket& Send,FSocket& Recv,const FInternetAddr& From,const FInternetAddr& To)
				{
					auto Origin = Network->CreateInternetAddr(FNetworkProtocolTypes::IPv4);
					int32 Written = 0, Read = 0;
					return Send.SendTo(Wire.GetData(),Wire.Num(),Written,To) && Written == Wire.Num() &&
						Recv.Wait(ESocketWaitConditions::WaitForRead,FTimespan::FromSeconds(1)) &&
						Recv.RecvFrom(Buffer.GetData(),Buffer.Num(),Read,*Origin) && Read == Written &&
						Origin->ToString(true) == From.ToString(true) && !FMemory::Memcmp(Buffer.GetData(),Wire.GetData(),Written);
				};
				if (!Transfer(*ServerSocket,*ClientSocket,*HostAddress,*GuestAddress)) return EEAnimDelivery::Invalid;
				FEAnimSnapshot Received;
				if (!FEAnimSnapshot::Decode(MakeArrayView(Buffer.GetData(),Wire.Num()),Received)) return EEAnimDelivery::Invalid;
				double Correction = 0;
				const auto Status = Guest.Receive(Received,true,Accepted,[&](const FTransform& Corrected)
				{
					Correction = FVector::Distance(Accepted.GetLocation(),Corrected.GetLocation());
					Accepted=Corrected;
					++Corrections;
				});
				if (!Guest.Get().Encode(Wire) || !Transfer(*ClientSocket,*ServerSocket,*GuestAddress,*HostAddress)) return EEAnimDelivery::Invalid;
				FEAnimSnapshot Receipt;
				if (!FEAnimSnapshot::Decode(MakeArrayView(Buffer.GetData(),Wire.Num()),Receipt) ||
					Receipt.Life != Life || Receipt.Revision != Host.Snapshot.Revision || Receipt.Owner != Host.Snapshot.Owner ||
					Receipt.Windows.Contains(Cue.Id) != Host.Snapshot.Windows.Contains(Cue.Id)) return EEAnimDelivery::Invalid;
				const FVector Root = Host.Snapshot.Travel->GetLocation();
				const FVector HostGrip = Host.Snapshot.Travel->TransformPosition(Native[Grip].GetLocation());
				const FVector GuestGrip = Accepted.TransformPosition(Direct[Grip].GetLocation());
				const double ErrorCm = FVector::Distance(GuestGrip,HostGrip);
				if (ErrorCm > .5) return EEAnimDelivery::Invalid;
				HostLog += FString::Printf(TEXT("%d,%d,%d,%d,%lld,%.6f,%d,%s,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n"),
					HostAddress->GetPort(),GuestAddress->GetPort(),Cut,Life,Receipt.Revision,Receipt.Time,Wire.Num(),*Receipt.Owner.ToString(),
					int32(Receipt.Windows.Contains(Cue.Id)),Root.X,Root.Y,Root.Z,HostGrip.X,HostGrip.Y,HostGrip.Z);
				GuestLog += FString::Printf(TEXT("%d,%d,%d,%d,%lld,%d,%s,%d,%d,%.6f,%.6f,%d,%.3f\n"),
					GuestAddress->GetPort(),HostAddress->GetPort(),Cut,Life,Receipt.Revision,Wire.Num(),*Receipt.Owner.ToString(),
					int32(Receipt.Windows.Contains(Cue.Id)),Corrections,Correction,ErrorCm,int32(Status==EEAnimDelivery::Stale),
					(FPlatformTime::Seconds()-Start)*1.e6);
				return Status;
			};
			if (Apply()!=EEAnimDelivery::Accepted) return false;
			Accepted = FTransform(FVector(80,0,100));
			if (!Guest.Predict(1,Accepted)) return false;
			Host.Snapshot.Travel = Corner;
			Host.Snapshot.AcknowledgedInput = 1;
			Host.AdvanceTo(Impact);
			Host.Snapshot.Windows = Player.Windows;
			if (Apply()!=EEAnimDelivery::Accepted || !Guest.Get().Windows.Contains(Cue.Id) || Corrections!=1) return false;
			Host.Snapshot.Windows.Reset();
			const int32 Grabs = int32(Host.AdvanceTo(Cut<0 ? .45 : Cut/1000.,Cut>=0));
			if (Grabs != int32(Cut<0 || Cut>450) || Apply()!=EEAnimDelivery::Accepted ||
				Apply()!=EEAnimDelivery::Stale || Corrections!=1 || !Accepted.Equals(Corner) ||
				Guest.Get().Owner!=(Grabs ? B : A) || Host.AdvanceTo(.7,true)) return false;
			Rows += FString::Printf(TEXT("%d,%d,%s,%d,%d,%d,%.6f\n"),Cut,Grabs,*Guest.Get().Owner.ToString(),Corrections,Open,Close,Distance);
		}
		Test.AddInfo(FString::Printf(TEXT("Guard %s strike=%s impact=%.3f s one open/close with staged visual pages, raised grip error %.6f cm"),
			*Guard.Mesh->GetName(),*Strike->GetName(),Impact,Distance));
		return Save(TEXT("GuardAndHandoff.csv"),Rows) && Save(TEXT("GuardHost.csv"),HostLog) && Save(TEXT("GuardGuest.csv"),GuestLog);
	}
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FEAnimConsumerStudy,"UnrealExtendedAnimation.Trial.Study",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

void FEAnimConsumerStudy::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	if (!FParse::Param(FCommandLine::Get(),TEXT("ExtendedAnimationStudy"))) return;
	for (const TCHAR* Item : {TEXT("PoseCosts"),TEXT("CustomerLine"),TEXT("GuardAndHandoff")})
	{
		Names.Add(Item);
		Commands.Add(Item);
	}
}

bool FEAnimConsumerStudy::RunTest(const FString& Mode)
{
	if (Mode == TEXT("GuardAndHandoff")) return EAnimConsumerStudy::Attack(*this);
	TArray<FString> Paths;
	EAnimConsumerStudy::Argument(TEXT("ExtendedAnimationMeshes=")).ParseIntoArray(Paths,TEXT(","),true);
	if (Paths.Num()!=4) return false;
	TStrongObjectPtr<UAnimSequence> Clip(LoadObject<UAnimSequence>(nullptr,*EAnimConsumerStudy::Argument(TEXT("ExtendedAnimationSequence="))));
	if (!Clip.IsValid()) return false;
	if (Mode==TEXT("PoseCosts")) return EAnimConsumerStudy::Matrix(*this,Paths,Clip.Get());
	return EAnimConsumerStudy::Conversation(*this,Paths[0],Clip.Get());
}
#endif
