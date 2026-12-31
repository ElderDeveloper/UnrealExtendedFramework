// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "AssetCompilingManager.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Motion/EAnimMorphDeltas.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"

// Read-only study. Every actor, camera and light is confined to an editor preview world.
namespace EAnimConsumerStudy
{
	struct FProbeImage
	{
		TArray<FColor> Pixels;
		double GpuMs = -1;
		int32 Lit = 0;

		double Difference(const FProbeImage& Other) const
		{
			if (Pixels.IsEmpty() || Other.Pixels.Num()!=Pixels.Num()) return -1;
			int64 Sum = 0;
			for (int32 I=0; I<Pixels.Num(); ++I)
			{
				const FColor A=Pixels[I], B=Other.Pixels[I];
				Sum += FMath::Abs(int32(A.R)-B.R)+FMath::Abs(int32(A.G)-B.G)+FMath::Abs(int32(A.B)-B.B);
			}
			return Sum/(Pixels.Num()*3.);
		}
	};

	struct FStudyView
	{
		FPreviewScene Scene;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;
		USceneCaptureComponent2D* Camera = nullptr;
		int32 Resolution;
		bool bDirty = true;

		void Temporal(bool bEnable)
		{
			Camera->ShowFlags.SetAntiAliasing(bEnable);
			Camera->ShowFlags.SetTemporalAA(bEnable);
			Camera->bCameraCutThisFrame = true;
		}

		void AddSurface(UEAnimSurfaceComponent* Component)
		{
			Component->SetCastShadow(false);
			Component->SetVisibleInRayTracing(false);
			Scene.AddComponent(Component,FTransform::Identity);
		}

		void Draw()
		{
			// The isolated study commandlet has no game frame pump. Distinct
			// presentation samples must receive distinct view-family epochs.
			if (IsRunningCommandlet()) ++GFrameCounter;
			Camera->CaptureScene();
		}

		explicit FStudyView(int32 Size) :
			Scene(FPreviewScene::ConstructionValues().SetCreatePhysicsScene(false).SetTransactional(false)
				.SetLightRotation(FRotator(-30,-100,0)).SetLightBrightness(3).SetSkyBrightness(1)),
			Target(NewObject<UTextureRenderTarget2D>()), Resolution(Size)
		{
			Target->ClearColor = FLinearColor::Black;
			Target->InitCustomFormat(Size,Size,PF_B8G8R8A8,false);
			Target->UpdateResourceImmediate(true);
			Camera = NewObject<USceneCaptureComponent2D>();
			Camera->bCaptureEveryFrame = false;
			Camera->bCaptureOnMovement = false;
			Camera->bAlwaysPersistRenderingState = true;
			Camera->CaptureSource = SCS_FinalColorLDR;
			Camera->TextureTarget = Target.Get();
			Camera->FOVAngle = 48.f;
			Camera->PostProcessSettings.bOverride_AutoExposureMethod = true;
			Camera->PostProcessSettings.AutoExposureMethod = AEM_Manual;
			Camera->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
			Camera->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = false;
			Camera->PostProcessSettings.bOverride_AutoExposureBias = true;
			Camera->PostProcessSettings.AutoExposureBias = -1.f;
			Camera->PostProcessSettings.bOverride_FilmGrainIntensity = true;
			Camera->PostProcessSettings.FilmGrainIntensity = 0.f;
			Camera->ShowFlags.SetGrain(false);
			// Compare deformation under identical lighting. The native skeletal
			// component otherwise casts a self-shadow missing on this trial cell.
			Camera->ShowFlags.SetDynamicShadows(false);
			Camera->ShowFlags.SetAmbientOcclusion(false);
			Camera->ShowFlags.SetScreenSpaceAO(false);
			Camera->ShowFlags.SetLumenGlobalIllumination(false);
			Camera->ShowFlags.SetLumenReflections(false);
			Camera->ShowFlags.SetBloom(false);
			Camera->ShowFlags.SetMotionBlur(false);
			Temporal(false);
			Camera->ShowFlags.SetAtmosphere(false);
			Camera->ShowFlags.SetFog(false);
			Scene.AddComponent(Camera,FTransform::Identity);
		}

		void Aim(FVector Focus,FVector Offset)
		{
			Camera->SetWorldLocationAndRotation(Focus+Offset,(-Offset).Rotation());
		}

		USkeletalMeshComponent* Native(USkeletalMesh* Mesh,UAnimSequence* Clip,const FTransform& Placement)
		{
			auto* Component = NewObject<USkeletalMeshComponent>();
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Component->SetCastShadow(false);
			Component->SetVisibleInRayTracing(false);
			Component->SetSkeletalMesh(Mesh);
			Component->SetForcedLOD(1);
			Component->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			Scene.AddComponent(Component,Placement);
			Component->SetAnimation(Clip);
			Component->Stop();
			bDirty = true;
			return Component;
		}

		static void Position(USkeletalMeshComponent* Component,double Seconds,FName Shape=NAME_None,float Weight=0)
		{
			Component->SetPosition(float(Seconds),false);
			if (!Shape.IsNone()) Component->SetMorphTarget(Shape,Weight,false);
			Component->TickAnimation(0,false);
			Component->RefreshBoneTransforms();
			Component->UpdateBounds();
			Component->MarkRenderDynamicDataDirty();
		}

		bool Capture(const FString& Name,FProbeImage& Image)
		{
			if (bDirty)
			{
				FAssetCompilingManager::Get().FinishAllCompilation();
				Scene.GetWorld()->SendAllEndOfFrameUpdates();
				Draw();
				FlushRenderingCommands();
				bDirty = false;
			}
			Scene.GetWorld()->SendAllEndOfFrameUpdates();
			FlushRenderingCommands();
			// Bracket the entire capture on the RHI queue. Report the elapsed interval
			// including any bubbles, never attribute it to the face shader alone.
			FRenderQueryRHIRef Start,End;
			ENQUEUE_RENDER_COMMAND(EAnimProbeStart)([&Start,&End](FRHICommandListImmediate& Cmd)
			{
				if (!GRHIGlobals.SupportsTimestampRenderQueries) return;
				Start = RHICreateRenderQuery(RQT_AbsoluteTime);
				End = RHICreateRenderQuery(RQT_AbsoluteTime);
				if (Start && End) Cmd.EndRenderQuery(Start);
			});
			Draw();
			ENQUEUE_RENDER_COMMAND(EAnimProbeEnd)([&Start,&End](FRHICommandListImmediate& Cmd)
			{
				if (Start && End) Cmd.EndRenderQuery(End);
			});
			FlushRenderingCommands();
			Image = {};
			FReadSurfaceDataFlags ReadFlags(RCM_UNorm);
			ReadFlags.SetLinearToGamma(false);
			if (!Target->GameThread_GetRenderTargetResource()->ReadPixels(Image.Pixels,ReadFlags) ||
				Image.Pixels.Num()!=Resolution*Resolution) return false;
			if (Start && End)
			{
				ENQUEUE_RENDER_COMMAND(EAnimProbeRead)([&Start,&End,&Image](FRHICommandListImmediate& Cmd)
				{
					uint64 A=0,B=0;
					if (RHIGetRenderQueryResult(Start,A,true) && RHIGetRenderQueryResult(End,B,true) && B>A)
						Image.GpuMs = (B-A)*.001;
				});
				FlushRenderingCommands();
			}
			for (auto& Pixel : Image.Pixels)
			{
				Pixel.A = 255;
				Image.Lit += int32(Pixel.R>12 || Pixel.G>12 || Pixel.B>12);
			}
			if (!Name.IsEmpty())
			{
				const FString Directory = FPaths::ProjectSavedDir()/TEXT("ExtendedAnimationStudy/Images");
				IFileManager::Get().MakeDirectory(*Directory,true);
				TArray64<uint8> PNG;
				FImageUtils::PNGCompressImageArray(Resolution,Resolution,Image.Pixels,PNG);
				if (PNG.IsEmpty() || !FFileHelper::SaveArrayToFile(PNG,*(Directory/(Name+TEXT(".png"))))) return false;
			}
			return Image.Lit>20;
		}
	};

	struct FLandmarks
	{
		int32 Count = 0;
		double Peak = 0, SumSquared = 0, PeakNormal = 0;
		FVector Center = FVector::ZeroVector;
		// Compare each affected split vertex to independent engine vertices,
		// bone indices, unquantized animation poses and source morph deltas.
		bool Compare(USkeletalMesh& Source,const UEAnimPart& Part,const TArray<FTransform>& Reference,
			const TArray<FTransform>& Actual,float Requested,float Applied)
		{
			const auto* Morph = Source.FindMorphTarget(Part.Shape);
			if (!Morph || !Source.GetResourceForRendering()) return false;
			const auto& LOD = Source.GetResourceForRendering()->LODRenderData[0];
			const auto* Skin = LOD.GetSkinWeightVertexBuffer();
			const auto Deltas = EAnim::MorphDeltas(*Morph, 0);
			if (!Skin || Deltas.IsEmpty() || Actual.Num()!=Reference.Num()) return false;
			TMap<int32,const FMorphTargetDelta*> Map;
			for (const auto& Delta : Deltas) Map.Add(Delta.SourceIdx, &Delta);
			for (const auto& V : Part.Vertices)
			{
				const auto* const* Found = Map.Find(V.SourceVertex);
				if (!Found || (*Found)->PositionDelta.IsNearlyZero()) continue;
				const uint32 Index = V.SourceVertex;
				int32 Section=0,Local=0;
				LOD.GetSectionFromVertexIndex(Index,Section,Local);
				if (!LOD.RenderSections.IsValidIndex(Section)) return false;
				const auto& BoneMap = LOD.RenderSections[Section].BoneMap;
				const auto RefPos = LOD.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(Index)+(*Found)->PositionDelta*Requested;
				const auto BakedPos = V.Position+V.Delta*Applied;
				const auto RefN = FVector3f(LOD.StaticVertexBuffers.StaticMeshVertexBuffer.VertexTangentZ(Index))+(*Found)->TangentZDelta*Requested;
				const auto BakedN = V.Normal+V.NormalDelta*Applied;
				uint32 Offset=0,Influences=0;
				Skin->GetVertexInfluenceOffsetCount(Index,Offset,Influences);
				FVector3f A=FVector3f::ZeroVector,B=FVector3f::ZeroVector;
				for (uint32 I=0; I<Influences; ++I)
				{
					const uint16 W = Skin->GetBoneWeight(Index,I);
					if (!W) continue;
					const int32 Bone = BoneMap[Skin->GetBoneIndex(Index,I)];
					const auto M = Source.GetRefBasesInvMatrix()[Bone]*FMatrix44f(Reference[Bone].ToMatrixWithScale());
					A += FVector3f(M.TransformPosition(RefPos))*(float(W)/65535.f);
				}
				for (int32 I=0; I<FEAnimVertex::MaxInfluences; ++I)
				{
					const float W = V.GetWeight(I);
					if (W<=0) continue;
					const int32 Bone = V.GetJoint(I);
					const auto M = Part.InverseBinds[Bone]*FMatrix44f(Actual[Bone].ToMatrixWithScale());
					B += FVector3f(M.TransformPosition(BakedPos))*W;
				}
				const double Error = FVector3f::Distance(A,B);
				if (!FMath::IsFinite(Error)) return false;
				Peak = FMath::Max(Peak,Error);
				SumSquared += Error*Error;
				PeakNormal = FMath::Max(PeakNormal,double(FVector3f::Distance(RefN,BakedN)));
				Center += FVector(A);
				++Count;
			}
			if (!Count) return false;
			Center /= Count;
			return true;
		}
	};
}
