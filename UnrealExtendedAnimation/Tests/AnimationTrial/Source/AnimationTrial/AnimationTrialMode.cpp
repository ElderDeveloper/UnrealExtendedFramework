// Copyright Moon Punch Games. All Rights Reserved.

#include "AnimationTrialMode.h"
#include "TrialViews.h"
#include "TrialProviders.h"
#include "TrialCrowd.h"
#include "TrialStress.h"
#include "TrialSelector.h"
#include "TrialViewsTrace.h"
#include "EAnimProgram.h"
#include "Materials/MaterialInterface.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/LightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "UObject/ConstructorHelpers.h"
#include "RenderTimer.h"
#include "DynamicRHI.h"
#include "Engine/DirectionalLight.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "UnrealClient.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Motion/EAnimMotion.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, AnimationTrial, "AnimationTrial");

AAnimationTrialMode::AAnimationTrialMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = nullptr;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Floor(TEXT("/Engine/BasicShapes/Cube.Cube"));
	FloorMesh = Floor.Object;
}

void AAnimationTrialMode::BeginPlay()
{
	Super::BeginPlay();
	FParse::Value(FCommandLine::Get(), TEXT("Population="), Population);
	Population = FMath::Clamp(Population, 1, 10000);
	FParse::Value(FCommandLine::Get(), TEXT("Attacks="), AttackPercent);
	AttackPercent = FMath::Clamp(AttackPercent, -1, 100);
	bUnique = FParse::Param(FCommandLine::Get(), TEXT("Unique"));
	bDirect = Population == 1 || FParse::Param(FCommandLine::Get(), TEXT("Direct"));
	bMeasure = FParse::Param(FCommandLine::Get(), TEXT("Measure"));
	bSmoke = FParse::Param(FCommandLine::Get(), TEXT("TrialSmoke"));
	if (bSmoke)
	{
		FrameCSV.Reserve(65536);
		FrameCSV = TEXT("frame,sourceSeconds,instances,layered,shapeActors,contactActors,expectedPalettes,estimatedUploadBytes,estimatedPaletteBytes,sectionBins,trianglesPerPass,submitMs,frameMs,gameMs,renderMs,gpuMs,commandHash,poses,privatePoses,uploadBytes,paletteBytes,packMs,reused,pageFallback\n");
	}
	AActor* Actor = GetWorld()->SpawnActor<AActor>();
	Surface = NewObject<UEAnimSurfaceComponent>(Actor);
	bTrialViews = FParse::Param(FCommandLine::Get(),TEXT("TrialViews"));
	bForceMiss = FParse::Param(FCommandLine::Get(),TEXT("ForceMiss"));
	bTexture = FParse::Param(FCommandLine::Get(),TEXT("TexturePlayback"));
	bTiming = !UE_BUILD_SHIPPING && !bTrialViews && FParse::Param(FCommandLine::Get(),TEXT("TrialGPUTimings"));
	if (bTiming) StartTrialGPUTimings();
	if (FParse::Param(FCommandLine::Get(),TEXT("TrialSelector"))) Selector = MakeShared<FTrialSelector>();
	Surface->bIndirect = FParse::Param(FCommandLine::Get(),TEXT("TrialIndirect"));
	if (bTexture)
	{
		Surface->TexturePlaybackTake = TEXT("move");
		AttackPercent = 0;
	}
	const bool bBench = FParse::Param(FCommandLine::Get(),TEXT("TrialStress")) || bTexture || bForceMiss;
	if ((Selector || bBench) && (Population<=1 || (bTexture && (bForceMiss || Selector || FParse::Param(FCommandLine::Get(),TEXT("ProviderCrowd"))))))
	{
		UE_LOG(LogTemp,Error,TEXT("Select a crowd and a compatible playback mode."));
		FPlatformMisc::RequestExitWithStatus(false,1);
		return;
	}
	if (bBench)
	{
		if (AttackPercent<0) AttackPercent = bForceMiss ? 100 : 0;
		Stress = MakeShared<FTrialStress>();
	}
	Surface->bTracePasses = Selector || Stress || bTiming;
	Surface->bTraceResidency = FParse::Param(FCommandLine::Get(), TEXT("TrialResidency"));
	if (Surface->bTraceResidency && (!Stress || !bSmoke || Population != 1000 || bTexture || bTrialViews ||
		Surface->bIndirect || FParse::Param(FCommandLine::Get(), TEXT("ProviderCrowd"))))
	{
		UE_LOG(LogTemp,Error,TEXT("Residency capture requires the 1000-actor exact trial stress cell in smoke mode."));
		FPlatformMisc::RequestExitWithStatus(false,1);
		return;
	}
	if (bTrialViews && FParse::Param(FCommandLine::Get(),TEXT("SurfaceCache"))) Surface->SurfaceCacheBudgetBytes=64LL*1024*1024;
	Actor->SetRootComponent(Surface);
	Surface->RegisterComponent();
	FString Error;
	// Use the same fixture as ConfigureExample and count the actual baked geometry.
	auto* Rig = NewObject<UEAnimRigBinding>(Surface);
	auto* Bank = NewObject<UEAnimMotionBank>(Surface);
	auto* Part = NewObject<UEAnimPart>(Surface);
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) ||
		!FEAnimMotion::MakeFixturePart(*Rig, *Part, Error))
	{
		UE_LOG(LogTemp, Error, TEXT("AnimationTrial: %s"), *Error);
		FPlatformMisc::RequestExit(false);
		return;
	}
	const bool bNative = FParse::Param(FCommandLine::Get(), TEXT("NativeTake"));
	const bool bCompare = FParse::Param(FCommandLine::Get(), TEXT("DirectTake"));
	if (bNative || bCompare || FParse::Param(FCommandLine::Get(), TEXT("TrialViews")))
	{
		Part->Sections[1].Material = LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Trial/ToolMask.ToolMask"));
		if (!Part->Sections[1].Material || ((bNative || bCompare) && !StartTake(Bank,bNative)))
		{
			UE_LOG(LogTemp,Error,TEXT("Generate the native trial assets before running this capture"));
			FPlatformMisc::RequestExit(false);
			return;
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("TrialTrace")))
	{
		const FString Folder = FPaths::ProjectSavedDir() / TEXT("Trial");
		IFileManager::Get().MakeDirectory(*Folder,true);
		if (!RunTrialTrace(Folder,GetWorld())) UE_LOG(LogTemp,Error,TEXT("Standalone trace failed"));
		FPlatformMisc::RequestExit(false);
		return;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("TrialProviders")))
	{
		const FString Folder = FPaths::ProjectSavedDir() / TEXT("Trial");
		IFileManager::Get().MakeDirectory(*Folder,true);
		auto* Program = NewObject<UEAnimMotionProgram>(this);
		Program->Bank = Bank;
		if (!Program->PopulateFromBank() || !RunTrialProviders(*Program,Folder))
			UE_LOG(LogTemp,Error,TEXT("Combined provider trial failed"));
		FPlatformMisc::RequestExit(false);
		return;
	}
	if ((!bNative && !Surface->Configure(Bank, {Part}, Error)) || (Stress && !Stress->Begin(*Bank,*Part,bForceMiss,Error)))
	{
		UE_LOG(LogTemp, Error, TEXT("AnimationTrial: %s"), *Error);
		Surface = nullptr;
		FPlatformMisc::RequestExitWithStatus(false,1);
		return;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ProviderCrowd")))
	{
		ProviderCrowd = MakeShared<FTrialCrowd>();
		if (Population < 500 || !ProviderCrowd->Start(*this,*Bank,*Part,Population,Error))
		{
			UE_LOG(LogTemp,Error,TEXT("Provider crowd setup failed %s"),*Error);
			FPlatformMisc::RequestExit(false);
			return;
		}
	}
	JointCount = Rig->Joints.Num();
	VertexCount = Part->Vertices.Num();
	TriangleCount = Part->Indices.Num() / 3;
	if (FParse::Param(FCommandLine::Get(), TEXT("Elbow")) && !StartElbow(Bank))
	{
		UE_LOG(LogTemp, Error, TEXT("AnimationTrial elbow initialization failed"));
		FPlatformMisc::RequestExit(false);
		return;
	}
	auto Light = [&](FRotator Rotation, float Intensity, FLinearColor Color, bool bShadow)
	{
		auto* Sun = GetWorld()->SpawnActor<ADirectionalLight>(FVector(0,0,300), Rotation);
		auto* Component = Sun->GetLightComponent();
		Component->SetMobility(EComponentMobility::Movable);
		Sun->SetActorRotation(Rotation);
		Component->SetIntensity(Intensity);
		Component->SetLightColor(Color);
		Component->SetCastShadows(bShadow);
	};
	Light(FRotator(-40,35,0), 14.f, FLinearColor(.76f,.86f,1.f),true);
	Light(FRotator(-28,-150,0), 10.f, FLinearColor(1.f,.82f,.6f),false);
	if (!Raster)
	{
		auto* Platform = GetWorld()->SpawnActor<AStaticMeshActor>(FVector(0,0,-5), FRotator::ZeroRotator);
		Platform->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Platform->GetStaticMeshComponent()->SetStaticMesh(FloorMesh);
		const float Width = 3.f * FMath::Sqrt(float(Population)) + 2.f;
		Platform->SetActorScale3D(FVector(Width, Width, .1f));
	}
	Camera = GetWorld()->SpawnActor<ACameraActor>();
	Camera->GetCameraComponent()->bConstrainAspectRatio = false;
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->bAutoManageActiveCameraTarget = false;
		PC->SetViewTarget(Camera);
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("TrialViews")))
	{
		ViewProbe = GetWorld()->SpawnActor<ATrialViews>();
		ViewProbe->Start(this, Surface, Bank, Part);
	}
}

void AAnimationTrialMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Surface || !Camera) return;
	if (ViewProbe && Frame==0 && !ViewProbe->ReadyForTake()) return;
	if (Stress && bSmoke && Frame>=240)
	{
		Stress->Retire(Frame++,*Surface,FPaths::ProjectSavedDir() / TEXT("Trial"));
		return;
	}
	const double Time = Frame / 60.0;
	const int32 Side = FMath::CeilToInt(FMath::Sqrt(static_cast<double>(Population)));
	const FVector Look(0, 0, 76);
	const FVector Eye = Look + FVector((Frame < 120 ? 1 : -1) * (Side == 1 ? 207 : 135 * Side), -41, Side > 1 ? 140 * Side : 20);
	if (Frame == 120) Camera->GetCameraComponent()->NotifyCameraCut();
	Camera->SetActorLocationAndRotation(Eye, (Look - Eye).Rotation());
	if (Stress && bSmoke && !bTexture && !Frame && !Stress->ReadyForTake(*Surface)) return;
	if (TakeBank)
	{
		if (!StepTake(Eye))
		{
			UE_LOG(LogTemp, Error, TEXT("Take failed on frame %d"), Frame);
			FPlatformMisc::RequestExit(false);
		}
		return;
	}
	if (Physics)
	{
		StepElbow(DeltaSeconds);
		return;
	}
	int32 Layered = 0, Shapes = 0, Contacts = 0, Distinct = 0;
	double SubmitMs;
	// A stable command fingerprint excludes the choice of evaluator and measured costs.
	uint32 Hash = HashCombine(CommandHash, uint32(Frame));
	Hash = HashCombine(Hash, uint32(Population));
	Hash = HashCombine(Hash, uint32(AttackPercent + 1));
	Hash = HashCombine(Hash, bUnique ? 1u : 0u);
	if (Population == 1)
	{
		Distinct = Layered = 1;
		const double Reach = 0.5 - 0.5 * FMath::Cos(Time * UE_DOUBLE_PI);
		Shapes = Reach > 0 ? 1 : 0;
		Contacts = Reach > 0.35 && Reach < 0.75 ? 1 : 0;
		const double SubmitStart = FPlatformTime::Seconds();
		if (!bTrialViews || Frame < 230) Surface->PlayExample(Time);
		SubmitMs = (FPlatformTime::Seconds() - SubmitStart) * 1000.;
		if (Frame == 180) Surface->SetWorldLocation(FVector(0, 50, 0), false, nullptr, ETeleportType::TeleportPhysics);
	}
	else
	{
		TArray<FEAnimSurfaceFrame> Frames;
		Frames.Reserve(Population);
		uint32 Bins = 0;
		for (int32 I = 0; I < Population; ++I)
		{
			FEAnimSurfaceFrame& Sample = Frames.AddDefaulted_GetRef();
			Sample.InstanceId = I;
			Sample.Base = TEXT("move");
			// The mixed case uses 16 repeated phases on 70% of the population.
			// Offset independent phases so they never coincide with a shared bucket.
			const bool bIndependent = bUnique || I % 100 >= 70;
			Sample.BaseSeconds = Time + (bIndependent ? (I + 0.314159) / Population : I % 16 / 16.0);
			Sample.Placement.SetTranslation(FVector(I / Side - Side * 0.5, I % Side - Side * 0.5, 0) * 140);
			const bool bAttack = AttackPercent < 0 ? I % 100 >= 90 :
				(I % 100 < AttackPercent && Frame >= 93 && (Frame < 120 || (I + I / 100) % 2 == 0));
			if (bAttack)
			{
				++Layered;
				Sample.Overlay = TEXT("reach");
				Sample.OverlaySeconds = AttackPercent < 0 ? FMath::Fmod(Time, 1.) : FMath::Min(1., (Frame - 93) / 60.);
				Sample.Weight = 1;
				if (I % 100 >= 98) { Sample.Morph = 0.5f; ++Shapes; }
				// Two of each 500 are in the layered face group and have private goals.
				if (I % 500 >= 498)
				{
					++Contacts;
					Sample.ContactJoint = 5;
					Sample.ContactWeight = .75f;
					Sample.ContactTarget = FVector(47 + 4.0 * I / Population,23,115);
				}
			}
			if (bIndependent) ++Distinct;
			else
			{
				const uint32 Bit = 1u << ((I % 16) + (bAttack ? 16 : 0));
				if (!(Bins & Bit)) ++Distinct;
				Bins |= Bit;
			}
			if (bSmoke)
			{
				Hash = HashCombineFast(Hash, GetTypeHash(Sample.BaseSeconds));
				const uint32 Flags = (bAttack ? 1u : 0u) | (Sample.Morph > 0 ? 2u : 0u) |
					(Sample.ContactWeight > 0 ? 4u : 0u);
				Hash = HashCombineFast(Hash, (uint32(I) << 3) | Flags);
			}
		}
		FString Error;
		const double SubmitStart = FPlatformTime::Seconds();
		if (ProviderCrowd && !ProviderCrowd->Step(Frame,Frames,Shapes,Contacts,Hash,Error))
		{
			UE_LOG(LogTemp,Error,TEXT("Provider crowd failed %s"),*Error);
			FPlatformMisc::RequestExit(false);
			return;
		}
		if ((Stress && !Stress->Before(Frame,Frames,*Surface,Error)) ||
			!(Selector ? Selector->Step(Frame,*Surface,Frames,Error,bForceMiss && Frame>=120 && !Surface->ReadSurfaceStats().bPaged) : Surface->SubmitBatch(Frames,!bDirect,Error)))
		{
			UE_LOG(LogTemp, Error, TEXT("AnimationTrial frame %d: %s"),Frame,*Error);
			FPlatformMisc::RequestExitWithStatus(false,1);
			return;
		}
		if (ProviderCrowd && !ProviderCrowd->CheckBounds(Surface->Bounds.GetBox()))
		{
			UE_LOG(LogTemp,Error,TEXT("Swept panel positions exceed the submitted bounds"));
			FPlatformMisc::RequestExitWithStatus(false,1);
			return;
		}
		if (Stress && !Stress->After(Frame,*Surface,Surface->bTraceResidency && Selector ? Selector->StorageBytes() : 0))
		{
			FPlatformMisc::RequestExitWithStatus(false,1);
			return;
		}
		SubmitMs = (FPlatformTime::Seconds() - SubmitStart) * 1000.;
	}
	if (!bSmoke) { ++Frame; return; }
	CommandHash = Hash;
	const auto Actual = Surface->ReadSurfaceStats();
	const int32 Palettes = Selector || bTexture ? Actual.Poses : bDirect ? Population : Distinct;
	// Payload estimates exclude one-time geometry/keys, alignment, allocator costs and retained history.
	const int32 Upload = int32(sizeof(FVector4f)) * (4 * Population + Palettes * (4 + FMath::DivideAndRoundUp(JointCount, 4)));
	const int32 PaletteBytes = int32(sizeof(FVector4f)) * 3 * JointCount * Palettes;
	PeakPalettes = FMath::Max(PeakPalettes, Palettes);
	PeakUpload = FMath::Max(PeakUpload, Upload);
	PeakLayers = FMath::Max(PeakLayers, Layered);
	PeakContacts = FMath::Max(PeakContacts, Contacts);
	PeakShapes = FMath::Max(PeakShapes, Shapes);
	const double Millis = DeltaSeconds * 1000.;
	const double GT = FPlatformTime::ToMilliseconds(GGameThreadTime);
	const double RT = FPlatformTime::ToMilliseconds(GRenderThreadTime);
	const double Device = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	FrameCSV += FString::Printf(TEXT("%d,%.9f,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%08X,%d,%d,%d,%d,%.6f,%d,%d\n"),
		Frame, Time, Population, Layered, Shapes, Contacts, Palettes, Upload, PaletteBytes, Surface->GetNumMaterials(),
		Population * TriangleCount, SubmitMs, Millis, GT, RT, Device, CommandHash, Actual.Poses,
		Actual.PrivatePoses, Actual.UploadBytes, Actual.PaletteBytes, Actual.PackMilliseconds, Actual.bReused, Actual.bFallback);
	if (!bMeasure && (Frame == 27 || Frame == 121 || Frame == 181))
		FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("AnimationTrial_%03d.png"), Frame), false, true);
	if (Frame >= 30)
	{
		Timings.Add(Millis);
		Submission.Add(SubmitMs);
		Game.Add(GT);
		Render.Add(RT);
		GPU.Add(Device);
		if (Millis > 16.67)
		{
			Worst = FMath::Max(Worst, ++Consecutive);
			Recovery += Millis;
			Longest = FMath::Max(Longest, Recovery);
		}
		else { Consecutive = 0; Recovery = 0; }
	}
	if (Frame % 30 == 0 || Frame == 239) HighWater = FMath::Max(HighWater, uint64(FPlatformMemory::GetStats().PeakUsedPhysical));
	if (++Frame == 240)
	{
		Timings.Sort();
		Game.Sort();
		Render.Sort();
		GPU.Sort();
		Submission.Sort();
		UE_LOG(LogTemp, Display, TEXT("AnimationTrial total p95 GT=%.3f RT=%.3f GPU=%.3f peakMiB=%llu overruns=%d recoveryMs=%.3f"),
			Game[199], Render[199], GPU[199], HighWater / (1024 * 1024), Worst, Longest);
		UE_LOG(LogTemp, Display, TEXT("AnimationTrial complete N=%d p50=%.3f p95=%.3f p99=%.3f max=%.3f ms"),
			Population, Timings[105], Timings[199], Timings[207], Timings.Last());
		const TCHAR* Workload = Population == 1 ? TEXT("Single") : (bUnique ? TEXT("Unique") : TEXT("Mixed"));
		const FString Summary = FString::Printf(TEXT("instances,p50,p95,p99,max,game95,render95,gpu95,peakMiB,overruns,recoveryMs,workload,submit95,peakEstimatedUploadBytes,peakExpectedPalettes,sectionBins,verticesPerPass,trianglesPerPass,peakLayered,peakShapes,peakContacts,commandHash\n%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%llu,%d,%.3f,%s,%.6f,%d,%d,%d,%d,%d,%d,%d,%d,%08X\n"),
			Population, Timings[105], Timings[199], Timings[207], Timings.Last(), Game[199], Render[199], GPU[199],
			HighWater / (1024 * 1024), Worst, Longest, Workload, Submission[199], PeakUpload, PeakPalettes,
			Surface->GetNumMaterials(), Population * VertexCount, Population * TriangleCount, PeakLayers, PeakShapes, PeakContacts, CommandHash);
		const FString Folder = FPaths::ProjectSavedDir() / TEXT("Trial");
		IFileManager::Get().MakeDirectory(*Folder, true);
		if ((ProviderCrowd && !ProviderCrowd->Save(Folder)) || (Selector && !Selector->Save(Folder)) ||
			(bTiming && !SaveTrialGPUTimings(Folder)))
		{
			UE_LOG(LogTemp,Error,TEXT("An expected diagnostic stream is incomplete"));
			FPlatformMisc::RequestExitWithStatus(false,1);
			return;
		}
		const FString File = FString::Printf(TEXT("Frames-%d-%s-%s-%d.csv"), Population,
			bTexture ? TEXT("Texture") : Selector ? TEXT("Selector") : bDirect ? TEXT("Direct") : TEXT("Shared"), Workload, AttackPercent);
		if (!FFileHelper::SaveStringToFile(FrameCSV, *(Folder / File)))
			UE_LOG(LogTemp, Error, TEXT("Could not write %s"), *File);
		FFileHelper::SaveStringToFile(Summary, *(FPaths::ProjectSavedDir() / TEXT("AnimationTrial.csv")));
		if (!Stress) FPlatformMisc::RequestExit(false);
	}
}
