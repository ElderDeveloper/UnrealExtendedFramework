// Copyright Moon Punch Games. All Rights Reserved.

#include "AnimationTrialMode.h"
#include "TrialRaster.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Motion/EAnimMotion.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "SceneView.h"
#include "UnrealClient.h"

// Native and direct are separate processes. Pipeline warmup may render different
// poses for a different number of frames. Start each shot with clean history and
// advance the renderer's temporal samples on the same clock as the animation.
class FTrialLitView final : public FSceneViewExtensionBase
{
public:
	explicit FTrialLitView(const FAutoRegister& Token) : FSceneViewExtensionBase(Token) {}

	int32 TakeFrame = INDEX_NONE;
	virtual void SetupView(FSceneViewFamily& Family, FSceneView& View) override
	{
		if (TakeFrame == INDEX_NONE || View.bIsSceneCapture) return;
		View.OverrideFrameIndexValue = uint32(TakeFrame);
		View.OverrideOutputFrameIndexValue = uint32(TakeFrame);
		if (TakeFrame == 0 || TakeFrame == 120) View.bCameraCut = true;
	}
};

// Compare renderers using the same shipped clip. The native sequence has
// already passed through UE's animation codec. Feeding the authored doubles
// to one path and cooked transforms to the other adds an unrelated codec error.
static bool PrepareTrialTake(UEAnimMotionBank& Bank, UAnimSequence& Clip, FName Id)
{
	USkeleton* Skeleton = Clip.GetSkeleton();
	if (!Skeleton || !Bank.Rig) return false;
	const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
	for (FEAnimTake& Take : Bank.Takes)
	{
		if (Take.Id != Id) continue;
		const int32 Count = Bank.Rig->Joints.Num();
		if (Count != Ref.GetNum() || Take.Intervals != 60 || Clip.GetPlayLength() != 1.) return false;
		TArray<FTransform> Samples;
		Samples.Reserve((Take.Intervals+1)*Count);
		for (int32 K=0; K<=Take.Intervals; ++K)
		{
			const double Time = Take.bLoop && K==Take.Intervals ? 0. : double(float(K/60.));
			const FAnimExtractContext Context(Time,false);
			for (int32 J=0; J<Count; ++J)
			{
				if (Ref.GetBoneName(J) != Bank.Rig->Joints[J].Id) return false;
				auto& Local = Samples.Add_GetRef(Bank.Rig->Joints[J].Rest);
				if (Take.Presence[J]) Clip.GetBoneTransform(Local,FSkeletonPoseBoneIndex(J),Context,false);
			}
		}
		FString Error;
		const TArray<uint8> Channels = Take.Presence;
		if (FEAnimMotion::Bake(*Bank.Rig,Samples,Channels,Clip.GetPlayLength(),Take,Error,
			TEXT("RGBA16F"),EEAnimRotationPacking::MinimizeAngularError)) return true;
		UE_LOG(LogTemp,Error,TEXT("Cannot bake trial sequence: %s"),*Error);
		return false;
	}
	return false;
}

bool AAnimationTrialMode::StartTake(UEAnimMotionBank* Bank, bool bNative)
{
	if (Population != 1) return false;
	TakeBank = Bank;
	if (FParse::Param(FCommandLine::Get(),TEXT("TrialRaster")))
		Raster = FSceneViewExtensions::NewExtension<FTrialRaster>();
	else
		LitView = FSceneViewExtensions::NewExtension<FTrialLitView>();
	TakeCSV = TEXT("frame,clip,seconds,command,expectedMarker,eyeX,eyeY,eyeZ,pitch,yaw,fov,worldY,joint,x,y,z,qx,qy,qz,qw,sx,sy,sz\n");
	Loop = LoadObject<UAnimSequence>(nullptr,TEXT("/Game/Trial/Move.Move"));
	ReachClip = LoadObject<UAnimSequence>(nullptr,TEXT("/Game/Trial/Reach.Reach"));
	if (!Loop || !ReachClip) return false;
	if (!bNative)
		return PrepareTrialTake(*Bank,*Loop,TEXT("move")) && PrepareTrialTake(*Bank,*ReachClip,TEXT("reach"));
	auto* Mesh = LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Trial/Character.Character"));
	if (!Mesh) return false;
	Native = NewObject<USkeletalMeshComponent>(Surface->GetOwner());
	Native->SetSkeletalMesh(Mesh);
	Native->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Native->SetCastShadow(true);
	Native->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Native->RegisterComponent();
	Native->SetComponentTickEnabled(false);
	return true;
}

bool AAnimationTrialMode::StepTake(const FVector& Eye)
{
	// Keep the camera stable and let both paths prepare their material pipelines
	// before starting either replay. No pose or event is advanced during loading.
	if (!Frame)
	{
		if (++TakePreparationTicks>3600) return false;
		if (TakePreparationTicks<3 || (Native ? Native->IsPSOPrecaching() : Surface->IsPSOPrecaching())) return true;
	}
	if (LitView) LitView->TakeFrame = Frame;
	const bool bReach = (Frame >= 60 && Frame < 120) || (Frame >= 150 && Frame < 177);
	const int32 First = Frame >= 177 ? 177 : Frame >= 150 ? 150 : Frame >= 120 ? 120 : Frame >= 60 ? 60 : 0;
	const double Seconds = (Frame - First) / 60.;
	const FName Id = bReach ? TEXT("reach") : TEXT("move");
	const FVector Location(0, Frame < 180 ? 0 : 50, 0);
	// The trial's cancel is a discontinuous seek from reach to walk. A
	// continuous transition would instead keep the rendered pose history.
	const bool bDiscontinuity = Frame==177 || Frame==180;
	const UEAnimRigBinding& Rig = *TakeBank->Rig;
	TArray<FTransform> Pose;
	if (Native)
	{
		if (Frame == First) Native->SetAnimation(bReach ? ReachClip.Get() : Loop.Get());
		Native->Stop();
		Native->SetPosition(float(bReach ? Seconds : FMath::Fmod(Seconds,double(Loop->GetPlayLength()))),false);
		Native->SetWorldLocation(Location,false,nullptr,ETeleportType::TeleportPhysics);
		Native->TickAnimation(0,false);
		Native->RefreshBoneTransforms();
		if (bDiscontinuity)
		{
			Native->ResetSceneVelocity();
			Native->ClearMotionVector();
			if (Frame==180) Native->MarkRenderStateDirty();
		}
		Pose = Native->GetComponentSpaceTransforms();
	}
	else
	{
		FEAnimSurfaceFrame Input;
		Input.Base = Id;
		Input.BaseSeconds = Seconds;
		Input.bResetHistory = bDiscontinuity;
		FString Error;
		Surface->SetWorldLocation(Location,false,nullptr,ETeleportType::TeleportPhysics);
		TArray<FTransform> Local;
		const FEAnimTake* Take = TakeBank->FindTake(Id);
		if (!Take || !Take->Sample(Rig, Seconds, Local) || !FEAnimMotion::BuildComponentPose(Rig, Local, Pose)
			|| !Surface->SubmitFrame(Input, Error)) return false;
	}
	if (Pose.Num() != Rig.Joints.Num()) return false;
	const TCHAR* Command = Frame == 177 ? TEXT("cancel") : Frame == 180 ? TEXT("teleport") :
		Frame == 120 ? TEXT("cut") : Frame == First ? TEXT("play") : TEXT("advance");
	const TCHAR* Expected = Frame == 87 ? TEXT("contact") : Frame == 30 || Frame == 207 ? TEXT("step") : TEXT("");
	const FRotator Aim = Camera->GetActorRotation();
	for (int32 I = 0; I < Pose.Num(); ++I)
	{
		const FVector P = Pose[I].GetTranslation(), S = Pose[I].GetScale3D();
		const FQuat Q = Pose[I].GetRotation();
		TakeCSV += FString::Printf(TEXT("%d,%s,%.12f,%s,%s,%g,%g,%g,%.9f,%.9f,%g,%g,%s,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f\n"),
			Frame,*Id.ToString(),Seconds,Command,Expected,Eye.X,Eye.Y,Eye.Z,Aim.Pitch,Aim.Yaw,Camera->GetCameraComponent()->FieldOfView,
			Location.Y,*Rig.Joints[I].Id.ToString(),P.X,P.Y,P.Z,Q.X,Q.Y,Q.Z,Q.W,S.X,S.Y,S.Z);
	}
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("Trial/Takes");
	const TCHAR* Path = Native ? TEXT("Native") : TEXT("Direct");
	if (Frame == 0) IFileManager::Get().MakeDirectory(*Folder, true);
	if (Raster)
	{
		Raster->Request(Frame);
		if (Frame==239 && !Raster->Save(Folder,Path)) return false;
	}
	else if (Frame == 27 || Frame == 87 || Frame == 121 || Frame == 177 || Frame == 181)
		FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(Folder / FString::Printf(TEXT("%s-%03d.png"),Path,Frame)), false, false);
	if (++Frame == 240)
	{
		if (!FFileHelper::SaveStringToFile(TakeCSV,*(Folder / FString(Path).Append(TEXT(".csv"))))) return false;
		FPlatformMisc::RequestExit(false);
	}
	return true;
}
