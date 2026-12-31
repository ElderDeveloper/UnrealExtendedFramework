// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPreview.h"
#include "Misc/EngineVersionComparison.h"
#include "EAnimStudioFloor.h"

#include "EditorViewportClient.h"
#include "Engine/Engine.h"
#include "DynamicMeshBuilder.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Engine/Texture2D.h"
#include "Components/DynamicMeshComponent.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Rendering/EAnimGarmentSurface.h"
#include "SceneView.h"
#include "Components/DirectionalLightComponent.h"
#include "Misc/App.h"
#include "PreviewScene.h"
#include "Studio/EAnimStudioPhysics.h"
#include "Studio/EAnimStudioAtlas.h"
#include "SceneManagement.h"
#include "PrimitiveDrawInterface.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "SEditorViewport.h"
#include "Widgets/Text/STextBlock.h"

static void DrawBody(FPrimitiveDrawInterface* PDI,const FEAnimBody& Body,const FTransform& At,FLinearColor Color)
{
	if (Body.Shape == EEAnimShape::Sphere)
	{
		DrawWireSphere(PDI,FTransform(At.GetRotation(),At.GetLocation()),Color,Body.Radius(),20,SDPG_Foreground,1.f);
		return;
	}
	if (Body.Shape == EEAnimShape::Capsule)
	{
		const int32 Axis = Body.LongAxis();
		const EAxis::Type Order[] = {EAxis::X,EAxis::Y,EAxis::Z};
		DrawWireCapsule(PDI,At.GetLocation(),At.GetUnitAxis(Order[(Axis+1)%3]),At.GetUnitAxis(Order[(Axis+2)%3]),
			At.GetUnitAxis(Order[Axis]),Color,Body.Radius(),Body.Extent[Axis],16,SDPG_Foreground,1.f);
		return;
	}
	DrawWireBox(PDI,At.ToMatrixWithScale(),FBox(-Body.Extent,Body.Extent),Color,SDPG_Foreground,1.f);
}

UMaterialInterface* FEAnimPreview::ResolveFinish(FName Slot,FName Section,UMaterialInterface* SourceMaterial) const
{
	const auto* Item=Finishes.Find({Slot,Section});
	return Item && SourceMaterial && Item->Source.Get()==SourceMaterial && Item->Material ? Item->Material.Get() : SourceMaterial;
}

void FEAnimPreview::SetFinish(FName Slot,FName Section,UMaterialInterface* SourceMaterial,FLinearColor Accent,float Roughness)
{
	if (!IsValid(SourceMaterial) || Section.IsNone() || Pinned.IsSet() || !FMath::IsFinite(Roughness)) return;
	auto& Item=Finishes.FindOrAdd({Slot,Section});
	if (Item.Source.Get()!=SourceMaterial || !Item.Material)
	{
		Item.Source=SourceMaterial;
		Item.Material.Reset(UMaterialInstanceDynamic::Create(SourceMaterial,GetTransientPackage()));
		++AppearanceRevision;
	}
	if (auto* Instance=Cast<UMaterialInstanceDynamic>(Item.Material.Get()))
	{
		Instance->SetVectorParameterValue(TEXT("EAnim Accent"),Accent);
		Instance->SetScalarParameterValue(TEXT("EAnim Roughness"),FMath::Clamp(Roughness,0.f,1.f));
		++Serial;
	}
}

void FEAnimPreview::ResetFinish(FName Slot,FName Section)
{
	if (Finishes.Remove({Slot,Section}))
	{
		++AppearanceRevision;
		++Serial;
	}
}

namespace EAnimEditor
{
	class FPreviewClient final : public FEditorViewportClient
	{
	public:
		FPreviewClient(FPreviewScene* Scene, TWeakPtr<SEditorViewport> Owner, TSharedRef<FEAnimPreview> InPreview)
			: FEditorViewportClient(nullptr,Scene,Owner), Preview(MoveTemp(InPreview))
		{
			SetRealtime(false);
			if (Preview->bStudioBackdrop) bDrawAxes=false;
			// A portrait lens keeps near limbs in proportion on narrow dock layouts.
			ViewFOV = FOVAngle = 13.5f;
			SetViewLocation(FVector(230,-260,134));
			SetViewRotation(FRotator(-8,-148,0));
			SetViewMode(VMI_Lit);
			EngineShowFlags.SetSelectionOutline(false);
		}

		// Fit once with the actual projection of this docked viewport. Preserve manual
		// orbit and zoom on ordinary animation ticks, including while scrubbing.
		void Fit(bool bRequested)
		{
			if (!bRequested && !bProjectionChanged) return;
			if (!Preview->Rig || Preview->Pose.IsEmpty() || Projection.X <= 0) return;
			bProjectionChanged = false;
			FBox Bounds(ForceInit);
			for (const auto& Bone : Preview->Pose) Bounds += Bone.GetLocation();
			if (Preview->StandalonePart)
				for (const auto& Vertex : Preview->StandalonePart->Vertices) Bounds += FVector(Vertex.Position);
			if (Preview->bShowRoles)
				for (const auto& Role : Preview->Participants)
					for (const auto& Bone : Role.Value) Bounds += Bone.GetLocation();
			FVector Center = Bounds.GetCenter();
			if (Preview->bShowRoles && Preview->Participants.Num()>=2)
			{
				FBox Actors(ForceInit);
				for (const auto& Role : Preview->Participants)
					for (const auto& Bone : Role.Value) Actors+=Bone.GetLocation();
				if (Actors.IsValid) Center=Actors.GetCenter();
			}
			Center.Z += Bounds.GetSize().Z*.051;
			// Frame a human-scale performance in centimetres. Use the root (or
			// midpoint of the scene roots) as a stable reference, so a reaching
			// hand does not move the aim point when resetting or changing clips.
			const bool bPair=Preview->bShowRoles && Preview->Participants.Num()>=2;
			const bool bPortrait=Preview->bFrameFace;
			const bool bImpact=Preview->HasImpactSequence();
			const bool bAction=!bImpact && !Preview->bShowRoles && !bPortrait && !Preview->bBindPose && !Preview->bFrameCloth;
			// Look across the handoff from the opposite side of the stage,
			// placing the offering role on the left in the initial view.
			const double StudioYaw=Preview->CameraYaw+180. +
				(bPortrait ? -16. : bPair ? 159. : Preview->bShowRoles ? -21. : Preview->bFrameCloth ? 105. : 0.);
			const FRotator Rotation(-FMath::RadiansToDegrees(bPortrait?.04:.146),StudioYaw-180.,0);
			const bool bStageActor=Preview->bStudioBackdrop && !Preview->StandalonePart &&
				Bounds.GetSize().Z>=110. && Bounds.GetSize().Z<=200.;
			double Distance=32;
			auto Lens=Projection;
			if (bStageActor)
			{
				const double Aspect=Projection.Y/Projection.X;
				// Sparse bindings lack a head or hand anchor for the edges of the
				// displayed geometry. Leave additional room for attached parts.
				const bool bFullBody=Preview->Rig->FindJoint("head")!=INDEX_NONE;
				const double Span=bImpact?160.:Preview->bShowRoles?198.:!bFullBody?154.:bAction?129.+32.*FMath::Square(FMath::Sin(FMath::DegreesToRadians(StudioYaw))):132.;
				const double FramingWidth=FMath::Max(Span,(Preview->bShowRoles?240.:222.)*Aspect);
				constexpr double FocusDistance=680.;
				// Preserve the focal distance as the user resizes the dock. UE may
				// maintain either axis, so derive the lens from its actual projection.
				const double Factor=FMath::Tan(FMath::DegreesToRadians(ViewFOV*.5))*Projection.X;
				const double LensX=2.*FocusDistance/FramingWidth;
				ViewFOV=FOVAngle=FMath::Clamp(float(2.*FMath::RadiansToDegrees(FMath::Atan(Factor/LensX))),2.f,90.f);
				Lens=FVector2D(LensX,LensX*Aspect);
				Distance=FocusDistance;
				Center=Preview->Pose[0].GetLocation();
				if (bPair)
				{
					FBox Roots(ForceInit);
					for (const auto& Actor:Preview->Participants)
						if (!Actor.Value.IsEmpty()) Roots+=Actor.Value[0].GetLocation();
					if (Roots.IsValid) Center=Roots.GetCenter();
				}
				Center+=FVector(bAction && bFullBody?17.:0.,0,bFullBody?87.:Bounds.GetSize().Z*.56);
			}
			else if (Preview->bBindPose) Distance=FMath::Max(Distance,Bounds.GetSize().Z*.405*Lens.X);
			if (Preview->bFrameFace)
			{
				int32 Focus = Preview->Rig->FindJoint(TEXT("head"));
				if (Focus == INDEX_NONE) Focus = Preview->Rig->FindJoint(TEXT("jaw"));
				if (Preview->Pose.IsValidIndex(Focus))
				{
					Center = Preview->Pose[Focus].GetLocation()-FVector(0,0,Preview->IsolatingFace()?Bounds.GetSize().Z*.062:3.);
					if (Preview->IsolatingFace() && bStageActor && Preview->bPaletteSurface)
					{
						// Keep a steady centre when the gaze driver moves the head.
						Center=Preview->Pose[0].GetLocation()+FVector(0,0,153.);
					}
					const double Scale = FMath::Max(Bounds.GetSize().Z,40.);
					Distance = Preview->IsolatingFace() && bStageActor && Preview->bPaletteSurface
						? FMath::Max(32.*Lens.X,36.5*Lens.Y) : FMath::Max(32.,Scale*.308*Lens.Y);
					SetViewRotation(Rotation);
					SetLookAtLocation(Center);
					SetViewLocation(Center-Rotation.Vector()*Distance);
					Invalidate();
					return;
				}
			}
			auto Include = [&](const FVector& Point)
			{
				const auto V = Rotation.UnrotateVector(Point-Center);
				Distance = FMath::Max(Distance,FMath::Max((FMath::Abs(V.Y)+9.)*Lens.X/(bStageActor?.94:.80),
					(FMath::Abs(V.Z)+8.)*Lens.Y/(bStageActor?.87:.775))-V.X);
			};
			if (!bPair) for (const auto& Bone : Preview->Pose) Include(Bone.GetLocation());
			if (Preview->StandalonePart)
				for (const auto& Vertex : Preview->StandalonePart->Vertices) Include(FVector(Vertex.Position));
			if (Preview->bShowRoles)
				for (const auto& Role : Preview->Participants)
					for (const auto& Bone : Role.Value) Include(Bone.GetLocation());
			SetViewRotation(Rotation);
			SetLookAtLocation(Center);
			SetViewLocation(Center-Rotation.Vector()*Distance);
			Invalidate();
		}

		virtual FSceneView* CalcSceneView(FSceneViewFamily* Family, const int32 StereoViewIndex = INDEX_NONE) override
		{
			FSceneView* View=FEditorViewportClient::CalcSceneView(Family,StereoViewIndex);
			bStage=false;
			if (!View || !Family || !Preview->bStudioBackdrop || StereoViewIndex!=INDEX_NONE) return View;
			Preview->ViewRotation=GetViewRotation();
			// Bloom is driven by the emissive output of the actual material.
			View->FinalPostProcessSettings.BloomThreshold = 1.35f;
			View->FinalPostProcessSettings.BloomIntensity = 1.65f;
			FEAnimStudioFloor Stage;
			Stage.bFloor=!Preview->bFrameFace;
			Stage.bStudioLight=Preview->bCameraLighting && Preview->bPaletteSurface && !Preview->Pinned.IsSet()
				&& !Preview->bShowBones && Preview->Finishes.IsEmpty() && View->IsPerspectiveProjection();
			if (Stage.bStudioLight && Preview->Rig)
			{
				// The painted emitters are attached to the articulated shutter and breastplate.
				const int32 Shutter=Preview->Rig->FindJoint("visor");
				const int32 Breast=Preview->Rig->FindJoint("spine_03");
				auto AddLights=[&](const TArray<FTransform>& Pose)
				{
					if (Pose.IsValidIndex(Shutter))
						for (double Side : {-3.,3.})
							Stage.Emitters.Emplace(Pose[Shutter].TransformPosition(FVector(.18,Side,-.35)),7.);
					if (Pose.IsValidIndex(Breast))
						Stage.Emitters.Emplace(Pose[Breast].TransformPosition(FVector(14.,0,-12.)),7.);
				};
				if (Preview->bShowRoles && Preview->Participants.Num()>=2)
				{
					for (const auto& Role : Preview->Participants) AddLights(Role.Value);
				}
				else AddLights(Preview->Pose);
			}
			if (Stage.bFloor && Preview->Rig)
			{
				const int32 Left=Preview->Rig->FindJoint("foot_l");
				const int32 Right=Preview->Rig->FindJoint("foot_r");
				auto AddContacts=[&](const TArray<FTransform>& Pose)
				{
					if (Pose.IsEmpty()) return;
					const FVector Base=Pose[0].GetLocation();
					Stage.Contacts.Emplace(Base.X,Base.Y,55.,15.);
					for (const int32 Joint : {Left,Right})
					{
						if (!Pose.IsValidIndex(Joint)) continue;
						const FVector Foot=Pose[Joint].TransformPosition(FVector(4,0,0));
						const double Weight=FMath::Clamp(1.-(Foot.Z-9.)/45.,0.,1.);
						if (Weight>0.) Stage.Contacts.Emplace(Foot.X,Foot.Y,23.*Weight,6.*Weight);
					}
				};
				if (Preview->bShowRoles && Preview->Participants.Num()>=2)
				{
					for (const auto& Actor : Preview->Participants) AddContacts(Actor.Value);
				}
				else AddContacts(Preview->Pose);
			}
			bStage=Stage.Attach(*Family);
			return View;
		}

		virtual FLinearColor GetBackgroundColor() const override
		{
			return FLinearColor::FromSRGBColor(FColor(64,73,82));
		}

		virtual void Draw(const FSceneView* View, FPrimitiveDrawInterface* PDI) override
		{
			FEditorViewportClient::Draw(View,PDI);
#if UE_VERSION_OLDER_THAN(5, 8, 0)
			const auto& Matrix = View->ViewMatrices.GetProjectionMatrix();
#else
			const auto& Matrix = View->ViewMatrices.GetViewToClip();
#endif
			const FVector2D Current(Matrix.M[0][0],Matrix.M[1][1]);
			bProjectionChanged |= !Projection.Equals(Current,.001);
			Projection = Current;
			// The floor is drawn in world space, below the animated pose.
			const FLinearColor Grid = FLinearColor::FromSRGBColor(FColor(57,66,77));
			const FLinearColor Major = FLinearColor::FromSRGBColor(FColor(69,79,92));
			for (int32 Line = -18; !bStage && !Preview->bFrameFace && Line <= 18; ++Line)
			{
				const float At = Line * 25.f;
				PDI->DrawLine(FVector(-500,At,-1),FVector(500,At,-1),Line%4 ? Grid : Major,SDPG_World);
				PDI->DrawLine(FVector(At,-500,-1),FVector(At,500,-1),Line%4 ? Grid : Major,SDPG_World);
			}
			// A part opened directly has geometry and materials but no motion bank.
			// Draw its validated bind mesh without creating a synthetic clip.
			if (const UEAnimPart* Part = Preview->StandalonePart.Get())
			{
				for (const auto& Section : Part->Sections)
				{
					if (!Section.NumTriangles || !Preview->SectionVisible(NAME_None,Section.Id)) continue;
					FDynamicMeshBuilder Mesh(View->GetFeatureLevel());
					TMap<int32,int32> Mapped;
					auto Vertex = [&](int32 Corner)
					{
						const int32 Index = Part->Indices[Corner];
						if (const auto* Known = Mapped.Find(Index)) return *Known;
						const auto& V = Part->Vertices[Index];
						const int32 Local = Mesh.AddVertex(V.Position,V.UV,V.Tangent,
							FVector3f::CrossProduct(V.Normal,V.Tangent)*V.TangentSign,V.Normal,FColor::White);
						Mapped.Add(Index,Local);
						return Local;
					};
					for (int32 T = 0; T < Section.NumTriangles; ++T)
					{
						const int32 First = Section.FirstIndex+3*T;
						const int32 A = Vertex(First), B = Vertex(First+1), D = Vertex(First+2);
						Mesh.AddTriangle(A,Section.bMirrored ? D : B,Section.bMirrored ? B : D);
					}
					auto* Material = Preview->ResolveFinish(NAME_None,Section.Id,Section.Material.Get());
					if (!Material) Material=UMaterial::GetDefaultMaterial(MD_Surface);
					Mesh.Draw(PDI,FMatrix::Identity,Material->GetRenderProxy(),SDPG_World);
				}
			}
			if (!Preview->Rig || !Preview->bShowBones) return;
			const auto& Pose = Preview->Pose;
			const auto& Rig = *Preview->Rig;
			if (Rig.Joints.Num() != Pose.Num()) return;
			const auto Weights = Preview->Player.Weights(Preview->Mask);
			const FLinearColor Aqua(.15f,.9f,.77f);
			const FLinearColor Orange(1,.38f,.06f);
			const bool bRoles = Preview->bShowRoles && !Preview->Pinned.IsSet() &&
				Preview->Participants.Num() >= 2 && Preview->Participants.Contains(Preview->SceneOwner);
			if (Preview->bInspectBodies && Preview->Program)
			{
				const auto& Bodies=Preview->Program->Bodies;
				const auto Draft = Bodies.IsEmpty() ? EAnimStudio::FitBodies(Rig) : TArray<FEAnimBody>();
				for (const auto& B : Bodies.IsEmpty() ? Draft : Bodies)
				{
					const int32 J=Rig.FindJoint(B.Joint);
					if (!Pose.IsValidIndex(J)) continue;
					const auto Transform=B.Offset * Pose[J];
					const auto Color=J==Preview->InspectJoint ? Orange : Aqua;
					DrawBody(PDI,B,Transform,Color);
					if (!B.bRoot) PDI->DrawPoint(Transform.TransformPosition(B.Pivot),Color,7.f,SDPG_Foreground);
				}
			}
			for (int32 i = 0; !bRoles && i < Pose.Num(); ++i)
			{
				const auto& J = Rig.Joints[i];
				const FVector Here = Pose[i].GetTranslation();
				const auto Tint = Weights.IsValidIndex(i) ? FMath::Lerp(FLinearColor(.18f,.2f,.26f), Aqua, Weights[i]) :
					(J.bPrivate ? Orange : Aqua);
				PDI->DrawPoint(Here,i == Preview->InspectJoint ? Orange : Tint,i == Preview->InspectJoint ? 8.f : 5.f,SDPG_Foreground);
				if (Pose.IsValidIndex(J.Parent))
					PDI->DrawLine(Pose[J.Parent].GetTranslation(),Here,Tint,SDPG_Foreground,2,0,true);
			}
			for (const auto& S : Rig.Sockets)
			{
				FTransform Attachment;
				if (!bRoles && Rig.SocketTransform(S.Id,Pose,Attachment))
					PDI->DrawPoint(Attachment.GetLocation(),FLinearColor::Yellow,8,SDPG_Foreground);
			}
			if (!Preview->Program) return;
			const auto& P = *Preview->Program;
			if (Preview->Pinned.IsSet()) return;
			for (int32 i = 1; i < Preview->Requested.Num() && i < Preview->Accepted.Num(); ++i)
			{
				PDI->DrawLine(Preview->Requested[i-1],Preview->Requested[i],Orange,SDPG_Foreground,3,0,true);
				PDI->DrawLine(Preview->Accepted[i-1],Preview->Accepted[i],Aqua,SDPG_Foreground,2,0,true);
				if (i % 5 == 0) PDI->DrawLine(Preview->Requested[i],Preview->Accepted[i],FLinearColor::Yellow,SDPG_Foreground);
			}
			for (const auto& Participant : Preview->Participants)
			{
				const auto& Bones = Participant.Value;
				const bool bOwner = Participant.Key == Preview->SceneOwner;
				for (int32 i = 0; i < Bones.Num(); ++i)
				{
					const int32 Parent = Rig.Joints[i].Parent;
					if (Bones.IsValidIndex(Parent))
						PDI->DrawLine(Bones[Parent].GetLocation(),Bones[i].GetLocation(),bOwner ? Aqua : Orange,SDPG_Foreground,2,0,true);
				}
				for (const auto& Role : P.Roles)
				{
					FTransform Socket;
					if (Role.Id == Participant.Key && Rig.SocketTransform(Role.Socket,Bones,Socket))
					{
						PDI->DrawPoint(Socket.GetLocation(),FLinearColor::Yellow,bOwner ? 15 : 6,SDPG_Foreground);
						PDI->DrawLine(Socket.GetLocation(),Socket.TransformPosition(FVector(18,0,0)),FLinearColor::Yellow,SDPG_Foreground,4,0,true);
						PDI->DrawLine(Role.Anchor.GetLocation(),Bones[0].GetLocation(),Aqua,SDPG_Foreground,1,0,true);
					}
				}
			}
			if (bRoles) return;
			for (const auto& Constraint : P.Constraints)
			{
				const FVector Target = Preview->Goal(Constraint);
				PDI->DrawPoint(Target,Orange,10,SDPG_Foreground);
				const int32 i = Rig.FindJoint(Constraint.Joint);
				if (Pose.IsValidIndex(i))
					PDI->DrawLine(Target,Pose[i].GetLocation(),Orange,SDPG_Foreground,2,0,true);
			}
			for (const auto& Body : P.Bodies)
			{
				const int32 i = Rig.FindJoint(Body.Joint);
				if (!Pose.IsValidIndex(i)) continue;
				DrawBody(PDI,Body,Body.Offset * Pose[i],Body.bRoot ? Orange : Aqua);
			}
			for (const auto& Garment : P.Garments)
			{
				const auto* Fabric = Preview->Garments.Find(Garment.Id);
				const auto& Positions = Fabric ? Fabric->Current : Garment.Rest;
				for (const auto& E : Garment.Seams)
					if (Positions.IsValidIndex(E.X) && Positions.IsValidIndex(E.Y))
						PDI->DrawLine(Positions[E.X], Positions[E.Y], Aqua, SDPG_Foreground);
				for (const auto& Pin : Garment.Pins)
				{
					const int32 i = Rig.FindJoint(Pin.Driver);
					if (Pose.IsValidIndex(i)) PDI->DrawPoint(Pose[i].TransformPosition(Pin.Offset),Orange,7,SDPG_Foreground);
				}
			}
		}
	private:
		bool bStage = false;
		FVector2D Projection = FVector2D::ZeroVector;
		bool bProjectionChanged = true;
		TSharedRef<FEAnimPreview> Preview;
	};

	// Filter a transient index buffer only. The source, skin maps and vertex indices remain intact.
	UEAnimPart* VisibleGeometry(const FEAnimPreview& Preview,FName Slot,UEAnimPart& Part)
	{
		const auto* Hidden = Preview.HiddenSections.Find(Slot);
		if (!Hidden || Hidden->IsEmpty()) return &Part;
		if (!Part.Sections.ContainsByPredicate([Hidden](const auto& S){ return !Hidden->Contains(S.Id); })) return nullptr;
		auto* Copy = DuplicateObject<UEAnimPart>(&Part,GetTransientPackage());
		Copy->Sections.Reset();
		Copy->Indices.Reset();
		for (const auto& S : Part.Sections)
		{
			if (Hidden->Contains(S.Id)) continue;
			if (S.FirstIndex < 0 || S.NumTriangles <= 0 || S.FirstIndex + 3LL*S.NumTriangles > Part.Indices.Num()) return &Part;
			auto& Added = Copy->Sections.Add_GetRef(S);
			Added.FirstIndex = Copy->Indices.Num();
			Copy->Indices.Append(Part.Indices.GetData()+S.FirstIndex,3*S.NumTriangles);
		}
		return Copy;
	}

	// Visualize the same skin influences used by the renderer. Work on a
	// transient duplicate so the preview cannot edit source UVs or materials.
	UEAnimPart* MakeMaskPreview(UEAnimPart& Source,TConstArrayView<float> Mask,UMaterialInterface* Material)
	{
		if (!Source.Rig || Mask.Num()!=Source.Rig->Joints.Num()) return nullptr;
		auto* Copy=DuplicateObject<UEAnimPart>(&Source,GetTransientPackage());
		Copy->ClearFlags(RF_Public|RF_Standalone);
		Copy->SetFlags(RF_Transient);
		// A palette material can preserve its trim and emitters while the
		// primary panels show coverage. Ordinary meshes use the full ramp.
		UTexture* Palette=nullptr;
		const bool bArmor=!Copy->Sections.IsEmpty() && Copy->Sections[0].Material &&
			Copy->Sections[0].Material->GetTextureParameterValue(FMaterialParameterInfo(TEXT("EAnim Armor Palette")),Palette) && Palette;
		for (auto& Vertex : Copy->Vertices)
		{
			float Coverage=0;
			for (int32 Influence=0; Influence<FEAnimVertex::MaxInfluences; ++Influence)
			{
				const float Weight=Vertex.GetWeight(Influence);
				if (Weight<=0) continue;
				const int32 Joint=Vertex.GetJoint(Influence);
				if (!Mask.IsValidIndex(Joint)) return nullptr;
				Coverage+=Weight*Mask[Joint];
			}
			const float Row=bArmor ? Vertex.UV.X : .5f/16.f;
			Vertex.UV=FVector2f((FMath::Clamp(Coverage,0.f,1.f)*255.f+.5f)/256.f,Row);
		}
		for (auto& Section : Copy->Sections) Section.Material=Material;
		return Copy;
	}

	static UMaterial* MakePreviewMaterial(bool bCloth)
	{
		auto* Map=NewObject<UTexture2D>(GetTransientPackage(),NAME_None,RF_Transient);
		TArray<FColor> Ramp;
		const auto Palette=EAnimStudio::Atlas::PaletteColors();
		const int32 Rows=bCloth ? 1 : Palette.Num();
		Ramp.SetNumUninitialized(256*Rows);
		const auto Low=FLinearColor::FromSRGBColor(FColor(78,95,111));
		const auto High=FLinearColor::FromSRGBColor(FColor(82,183,198));
		for (int32 I=0;I<256;++I)
		{
			if (bCloth) Ramp[I]=I>=208 && I<225 ? FColor(210,220,226) : FColor(249,104,30);
			else Ramp[I]=FMath::Lerp(Low,High,I/255.f).ToFColor(true);
		}
		for (int32 Row=1; Row<Rows; ++Row)
		{
			for (int32 I=0; I<256; ++I) Ramp[Row*256+I]=Palette[Row];
		}
		Map->Source.Init(256,Rows,1,1,TSF_BGRA8,reinterpret_cast<const uint8*>(Ramp.GetData()));
		Map->AddressY=TA_Clamp;
		Map->SRGB=true;
		Map->AddressX=TA_Clamp;
		Map->CompressionSettings=TC_EditorIcon;
		Map->MipGenSettings=TMGS_NoMipmaps;
		Map->PostEditChange();
		auto* Material=NewObject<UMaterial>(GetTransientPackage(),NAME_None,RF_Transient);
#if UE_VERSION_OLDER_THAN(5, 8, 0)
		Material->bUsedWithSkeletalMesh=true;
#else
		Material->SetUsageByFlag(MATUSAGE_SkeletalMesh, true);
#endif
		Material->TwoSided=bCloth;
		auto* Sample=NewObject<UMaterialExpressionTextureSample>(Material);
		Sample->Texture=Map;
		Material->GetExpressionCollection().AddExpression(Sample);
		Material->GetEditorOnlyData()->BaseColor.Expression=Sample;
		if (bCloth)
		{
			// Keep the folds legible on both sides under the studio rim light.
			auto* Fill=NewObject<UMaterialExpressionMultiply>(Material);
			Fill->A.Connect(0,Sample);
			Fill->ConstB=.32f;
			Material->GetExpressionCollection().AddExpression(Fill);
			Material->GetEditorOnlyData()->EmissiveColor.Connect(0,Fill);
		}
		Material->PostEditChange();
		return Material;
	}

	class SEAnimViewport final : public SEditorViewport
	{
	public:
		SLATE_BEGIN_ARGS(SEAnimViewport){}
		SLATE_END_ARGS()

		void Construct(const FArguments& Args,TSharedRef<FEAnimPreview> InPreview)
		{
			Preview = InPreview;
			Scene = MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues().SetCreatePhysicsScene(false)
				.SetLightRotation(FRotator(-47,-107,0)).SetLightBrightness(4.15f));
			if (Scene->DirectionalLight)
			{
				Scene->DirectionalLight->SetForwardShadingPriority(1);
				// The small studio uses contact shadows on the floor. Avoid
				// cascading shadow bands across the visor and collar on close-ups.
				if (Preview->bStudioBackdrop) Scene->DirectionalLight->SetCastShadows(false);
			}
			if (Preview->bStudioBackdrop)
			{
				auto* Fill = NewObject<UDirectionalLightComponent>();
				Fill->SetCastShadows(false);
				Fill->SetIntensity(.69f);
				Fill->SetLightColor(FLinearColor(.81f,.90f,1.f));
				Scene->AddComponent(Fill,FTransform(FRotator(12,155,0)));
			}
			// A cool rim keeps reverse-facing sections legible while orbiting.
			auto* Rim = NewObject<UDirectionalLightComponent>();
			Rim->SetCastShadows(false);
			Rim->SetIntensity(1.75f);
			Rim->SetLightColor(FLinearColor(.66f,.79f,1.f));
			Scene->AddComponent(Rim,FTransform(FRotator(-38,65,0)));
			SEditorViewport::Construct(SEditorViewport::FArguments());
		}

		virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override
		{
			return MakeShared<FPreviewClient>(Scene.Get(), SharedThis(this),Preview.ToSharedRef());
		}

		virtual ~SEAnimViewport() override
		{
			if (Cloth) Scene->RemoveComponent(Cloth);
			if (Peers) Scene->RemoveComponent(Peers);
			if (Surface) Scene->RemoveComponent(Surface);
			if (Client) Client->Viewport = nullptr;
			Client.Reset();
		}

		virtual void Tick(const FGeometry& Geometry, double Now, float Delta) override
		{
			SEditorViewport::Tick(Geometry,Now,Delta);
			const FName Mask=Preview->bStudioBackdrop && Preview->bShadeMask && !Preview->Pinned.IsSet() ? Preview->Mask : NAME_None;
			const bool bSourceChanged = LastBank != Preview->Bank.Get() || LastRig != Preview->Rig.Get() || Mask!=LastMask || bWasPinned!=Preview->Pinned.IsSet();
			const bool bNew = bSourceChanged || LastAppearance != Preview->AppearanceRevision;
			const bool bRoleChange = bLastShowRoles != Preview->bShowRoles;
			bLastShowRoles = Preview->bShowRoles;
			if (Client) static_cast<FPreviewClient*>(Client.Get())->Fit(bSourceChanged || bRoleChange || LastRequest != Preview->CameraRequest);
			LastRequest = Preview->CameraRequest;
			const bool bChanged = bNew || LastSerial != Preview->Serial;
			// A paused editor viewport otherwise retains the default material tile
			// forever after the first asynchronous compile or texture upload.
			const auto* PreviewMat=Preview->PreviewMaterial.Get();
			if (PreviewMat && PreviewMat->IsCompiling())
			{
				bAwaitingMaterial=true;
			}
			else if (bAwaitingMaterial)
			{
				if (Cloth && Cloth->IsVisible()) Cloth->MarkRenderStateDirty();
				bAwaitingMaterial=false;
				PaintUntil=Now+.6;
			}
			// A section's real material can still be warming up after the first
			// frame has drawn. Keep painting the paused viewport until uploads
			// have settled, without advancing the animation or rebuilding the mesh.
			if (Surface && (bWaitingOnSurface || Now<PaintUntil))
			{
				bool bCompiling=false;
				for (int32 Index=0; Index<Surface->GetNumMaterials() && !bCompiling; ++Index)
					if (const auto* Mat=Surface->GetMaterial(Index)) bCompiling=Mat->IsCompiling();
				if (bWaitingOnSurface && !bCompiling) PaintUntil=FMath::Max(PaintUntil,Now+1.);
				bWaitingOnSurface=bCompiling;
			}
			if (Now<PaintUntil) Invalidate();
			if (!bChanged) return;
			LastSerial = Preview->Serial;
			UpdateGarment();
			if (bNew)
			{
				Preview->bPaletteSurface=false;
				LastMask=Mask;
				bWasPinned=Preview->Pinned.IsSet();
				if (!Preview->bFrameCloth) Preview->PreviewMaterial.Reset();
				LastAppearance = Preview->AppearanceRevision;
				LastBank = Preview->Bank.Get();
				LastRig = Preview->Rig.Get();
				if (Surface)
				{
					Scene->RemoveComponent(Surface);
					Surface = nullptr;
				}
				if (Preview->Bank && !Preview->Bank->Parts.IsEmpty())
				{
					TArray<UEAnimPart*> Parts;
					TArray<UMaterialInterface*> Finishes;
					bool bLoaded = true;
					for (const auto& Slot : Preview->Bank->Parts)
					{
						auto* Part = Slot.Part.LoadSynchronous();
						if (!Part) { bLoaded = false; break; }
						if (auto* Visible = VisibleGeometry(*Preview,Slot.Id,*Part))
						{
							Parts.Add(Visible);
							for (const auto& S:Visible->Sections)
							{
								auto* Paint=Preview->ResolveFinish(Slot.Id,S.Id,S.Material.Get());
								Finishes.Add(Paint!=S.Material.Get()?Paint:nullptr);
							}
						}
					}
					if (!bLoaded) Preview->Report = TEXT("One or more part slots could not be loaded.");
					else if (!Parts.IsEmpty())
					{
						// Opt in only if every visible section uses the studio palette contract.
						Preview->bPaletteSurface=true;
						for (const auto* Piece : Parts)
						{
							for (const auto& Section : Piece->Sections)
							{
								UTexture* Palette=nullptr;
								if (!Section.Material || !Section.Material->GetTextureParameterValue(
									FMaterialParameterInfo(TEXT("EAnim Armor Palette")),Palette) || !Palette)
									Preview->bPaletteSurface=false;
							}
						}
						if (!Mask.IsNone())
						{
							const auto Weights=Preview->Player.Weights(Mask);
							if (!MaskMaterial) MaskMaterial.Reset(MakePreviewMaterial(false));
							Preview->PreviewMaterial=MaskMaterial.Get();
							for (auto*& Part : Parts)
								if (auto* Painted=MakeMaskPreview(*Part,Weights,MaskMaterial.Get())) Part=Painted;
						}
						auto* Candidate = NewObject<UEAnimSurfaceComponent>();
						FString Error;
						if (Candidate->Configure(Preview->Bank.Get(), Parts, Error))
						{
							Surface = Candidate;
							if (Mask.IsNone() && !Preview->Pinned.IsSet())
								for (int32 I=0; I<Finishes.Num(); ++I)
									if (Finishes[I]) Surface->SetMaterial(I,Finishes[I]);
							Scene->AddComponent(Surface, FTransform::Identity);
							bWaitingOnSurface=true;
						}
						else Preview->Report = Error;
					}
				}
			}
			TArray<FEAnimSurfaceFrame> RoleFrames;
			const bool bRoles = Preview->BuildRoleFrames(RoleFrames);
			if (bNew || LastSection != Preview->AttachmentSection || bHadRoles != bRoles)
			{
				LastSection = Preview->AttachmentSection;
				bHadRoles = bRoles;
				if (Peers)
				{
					Scene->RemoveComponent(Peers);
					Peers = nullptr;
				}
				if (bRoles)
				{
					// Keep one batch unless there is either an exclusive prop or a material
					// that can visually distinguish the other role.
					bool bAccent=false;
					for (int32 I=0; Surface && I<Surface->GetNumMaterials() && !bAccent; ++I)
					{
						auto* Base=Surface->GetMaterial(I);
						FLinearColor Color;
						bAccent=Base && Base->GetVectorParameterValue(FMaterialParameterInfo(TEXT("EAnim Accent")),Color);
					}
					if (Surface && (!LastSection.IsNone() || bAccent))
					{
						TArray<UEAnimPart*> Parts;
						for (const auto& Slot : Preview->Bank->Parts)
							if (auto* Part = Slot.Part.Get())
								if (auto* Visible = VisibleGeometry(*Preview,Slot.Id,*Part))
									if (auto* Body = FEAnimPreview::WithoutAttachment(*Visible,LastSection)) Parts.Add(Body);
						auto* Candidate = NewObject<UEAnimSurfaceComponent>();
						FString Error;
						if (!Parts.IsEmpty() && Candidate->Configure(Preview->Bank.Get(),Parts,Error))
						{
							Peers = Candidate;
							// Distinguish the other participants on materials that expose the accent.
							for (int32 I=0; I<Peers->GetNumMaterials(); ++I)
							{
								auto* Base=Peers->GetMaterial(I);
								FLinearColor Color;
								if (Base && Base->GetVectorParameterValue(FMaterialParameterInfo(TEXT("EAnim Accent")),Color))
									if (auto* Variant=Peers->CreateDynamicMaterialInstance(I,Base))
										Variant->SetVectorParameterValue(TEXT("EAnim Accent"),FLinearColor::FromSRGBColor(FColor(16,156,171)));
							}
							Scene->AddComponent(Peers,FTransform::Identity);
						}
						else if (!Error.IsEmpty()) Preview->Report = Error;
					}
				}
			}
			if (Surface && bRoles)
			{
				Surface->SetVisibility(true);
				FString Error;
				if (Peers || !LastSection.IsNone())
				{
					// With separate sockets there is no shared prop to reassign.
					// Keep the accent with the same participant through the handoff.
					if (LastSection.IsNone()) RoleFrames.Sort([](const auto& A,const auto& B){ return A.InstanceId < B.InstanceId; });
					if (!Surface->SubmitFrame(RoleFrames[0],Error)) Preview->Report = Error;
					RoleFrames.RemoveAt(0);
					if (Peers && !Peers->SubmitBatch(RoleFrames,false,Error)) Preview->Report = Error;
				}
				else if (!Surface->SubmitBatch(RoleFrames,false,Error)) Preview->Report = Error;
			}
			else if (Surface)
			{
				FEAnimSurfaceFrame Frame;
				if (Preview->Pinned.IsSet()) Frame.ComponentPose = Preview->Pose;
				else if (Preview->bBindPose) Frame.ComponentPose = Preview->Pose;
				else if (Preview->Program)
				{
					Preview->Player.BuildSurfaceFrame(Frame);
					if (Preview->IsolatingFace() || Preview->IsolatingCloth() || Preview->LocalPhysics() || Preview->HasImpactSequence()) Frame.ComponentPose=Preview->Pose;
				}
				else { Frame.Base = Preview->Take; Frame.BaseSeconds = Preview->Seconds; }
				Frame.bResetHistory = bNew || !Preview->bPlaying;
				FString Error;
				Surface->SetVisibility(true);
				if (Preview->Program && !Preview->Pinned.IsSet() && !Preview->bBindPose && !Preview->IsolatingFace() && !Preview->LocalPhysics())
				{
					for (const auto& Garment : Preview->Program->Garments)
					{
						if (Garment.RenderMap.IsEmpty()) continue;
						const auto* Fabric=Preview->Garments.Find(Garment.Id);
						if (Fabric && !FEAnimGarmentSurface::Apply(Garment,*Fabric,Frame,Error)) Preview->Report=Error;
						break;
					}
				}
				if (!Surface->SubmitFrame(Frame, Error)) Preview->Report = Error;
			}
			Invalidate();
		}

	private:
		// Non-mapped garments still have a real solver mesh. Display its
		// triangles through a transient scene component with normal depth testing.
		void UpdateGarment()
		{
			const auto* G=Preview->bFrameCloth && Preview->Program && !Preview->Pinned.IsSet()
				? Preview->Program->Garments.FindByPredicate([this](const auto& Item){return Item.Id==Preview->ActiveGarment;}) : nullptr;
			const FEAnimFabric* Fabric=G ? Preview->Garments.Find(G->Id) : nullptr;
			if (!Fabric || !G->RenderMap.IsEmpty() || Fabric->Current.Num()!=G->Rest.Num() || G->Triangles.IsEmpty())
			{
				if (Cloth) Cloth->SetVisibility(false);
				return;
			}
			const auto& V=Fabric->Current;
			const auto& Triangles=G->Triangles;
			if (!Cloth)
			{
				Cloth=NewObject<UDynamicMeshComponent>();
				Cloth->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Cloth->SetEnableFlatShading(true);
				Cloth->SetMaterial(0,MakePreviewMaterial(true));
				bAwaitingMaterial=true;
				Scene->AddComponent(Cloth,FTransform::Identity);
			}
			Cloth->SetVisibility(true);
			Preview->PreviewMaterial=Cloth->GetMaterial(0);
			auto* Mesh=Cloth->GetMesh();
			if (!Mesh || ClothTopology!=Triangles || ClothRest!=G->Rest || Mesh->VertexCount()!=V.Num())
			{
				UE::Geometry::FDynamicMesh3 Control;
				// Derive UVs from the rest mesh so the lower band follows the same
				// vertices through all simulation steps, including pin edits.
				Control.EnableAttributes();
				auto* UV=Control.Attributes()->PrimaryUV();
				const FBox RestBounds(G->Rest);
				const double Height=FMath::Max(.001,RestBounds.GetSize().Z);
				for (int32 I=0;I<V.Num();++I)
				{
					Control.AppendVertex(V[I]);
					UV->AppendElement(FVector2f(float((RestBounds.Max.Z-G->Rest[I].Z)/Height),.5f));
				}
				for (const FIntVector& T : Triangles)
				{
					if (!V.IsValidIndex(T.X) || !V.IsValidIndex(T.Y) || !V.IsValidIndex(T.Z)) continue;
					const int32 Id=Control.AppendTriangle(T.X,T.Y,T.Z);
					if (Id>=0) UV->SetTriangle(Id,UE::Geometry::FIndex3i(T.X,T.Y,T.Z));
				}
				ClothRest=G->Rest;
				ClothTopology=Triangles;
				Cloth->SetMesh(MoveTemp(Control));
			}
			else
			{
				for (int32 I=0; I<V.Num(); ++I)
				{
					Mesh->SetVertex(I,V[I]);
				}
				Cloth->FastNotifyPositionsUpdated(true);
			}
		}

		UDynamicMeshComponent* Cloth = nullptr;
		TArray<FIntVector> ClothTopology;
		TArray<FVector> ClothRest;
		TSharedPtr<FEAnimPreview> Preview;
		TUniquePtr<FPreviewScene> Scene;
		TWeakObjectPtr<UEAnimMotionBank> LastBank;
		TWeakObjectPtr<UEAnimRigBinding> LastRig;
		bool bLastShowRoles = false;
		int32 LastRequest = 0;
		uint64 LastSerial = 0;
		uint64 LastAppearance = 0;
		FName LastSection, LastMask;
		TStrongObjectPtr<UMaterial> MaskMaterial;
		bool bHadRoles = false;
		bool bWasPinned = false;
		bool bAwaitingMaterial = false;
		bool bWaitingOnSurface = false;
		double PaintUntil = 0;
		UEAnimSurfaceComponent* Peers = nullptr;
		UEAnimSurfaceComponent* Surface = nullptr;
	};

	TSharedRef<SWidget> MakeViewport(TSharedRef<FEAnimPreview> Preview)
	{
		if (!FApp::CanEverRender()) return SNew(STextBlock).Text(NSLOCTEXT("EAnim","CPU","CPU preview only"));
		return SNew(SEAnimViewport,Preview);
	}
}
