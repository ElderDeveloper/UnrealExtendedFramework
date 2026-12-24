// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPreview.h"

#include "EditorViewportClient.h"
#include "Misc/App.h"
#include "PreviewScene.h"
#include "PrimitiveDrawInterface.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "SEditorViewport.h"
#include "Widgets/Text/STextBlock.h"

namespace EAnimEditor
{
	class FPreviewClient final : public FEditorViewportClient
	{
	public:
		FPreviewClient(FPreviewScene* Scene, TWeakPtr<SEditorViewport> Owner, TSharedRef<FEAnimPreview> InPreview)
			: FEditorViewportClient(nullptr,Scene,Owner), Preview(MoveTemp(InPreview))
		{
			SetRealtime(false);
			SetViewLocation(FVector(230,-260,134));
			SetViewRotation(FRotator(-8,132,0));
			SetViewMode(VMI_Lit);
			EngineShowFlags.SetSelectionOutline(false);
		}

		virtual void Draw(const FSceneView* View, FPrimitiveDrawInterface* PDI) override
		{
			FEditorViewportClient::Draw(View,PDI);
			if (!Preview->Rig) return;
			const auto& Pose = Preview->Pose;
			const auto& Rig = *Preview->Rig;
			if (Rig.Joints.Num() != Pose.Num()) return;
			const auto Weights = Preview->Player.Weights(Preview->Mask);
			const FLinearColor Aqua(.15f,.9f,.77f);
			const FLinearColor Orange(1,.38f,.06f);
			const bool bRoles = Preview->bShowRoles && !Preview->Pinned.IsSet();
			for (int32 i = 0; !bRoles && i < Pose.Num(); ++i)
			{
				const auto& J = Rig.Joints[i];
				const FVector Here = Pose[i].GetTranslation();
				const auto Tint = Weights.IsValidIndex(i) ? FMath::Lerp(FLinearColor(.18,.2,.26), Aqua, Weights[i]) :
					(J.bPrivate ? Orange : Aqua);
				PDI->DrawPoint(Here,Tint,6,SDPG_Foreground);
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
				const auto Box = Body.Offset * Pose[i];
				for (int32 Corner = 0; Corner < 8; ++Corner)
				{
					const FVector A = Body.Extent * FVector(Corner&1 ? 1:-1, Corner&2 ? 1:-1, Corner&4 ? 1:-1);
					for (int32 Axis = 0; Axis < 3; ++Axis)
					{
						if ((Corner & (1 << Axis)) != 0) continue;
						FVector B = A;
						B[Axis] = -B[Axis];
						PDI->DrawLine(Box.TransformPosition(A),Box.TransformPosition(B),Body.bRoot ? Orange : Aqua,SDPG_Foreground);
					}
				}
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
		TSharedRef<FEAnimPreview> Preview;
	};

	class SEAnimViewport final : public SEditorViewport
	{
	public:
		SLATE_BEGIN_ARGS(SEAnimViewport){}
		SLATE_END_ARGS()

		void Construct(const FArguments& Args,TSharedRef<FEAnimPreview> InPreview)
		{
			Preview = InPreview;
			Scene = MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues().SetCreatePhysicsScene(false));
			SEditorViewport::Construct(SEditorViewport::FArguments());
		}

		virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override
		{
			return MakeShared<FPreviewClient>(Scene.Get(), SharedThis(this),Preview.ToSharedRef());
		}

		virtual ~SEAnimViewport() override
		{
			if (Peers) Scene->RemoveComponent(Peers);
			if (Surface) Scene->RemoveComponent(Surface);
			if (Client) Client->Viewport = nullptr;
			Client.Reset();
		}

		virtual void Tick(const FGeometry& Geometry, double Now, float Delta) override
		{
			SEditorViewport::Tick(Geometry,Now,Delta);
			const bool bNew = LastBank != Preview->Bank.Get() || LastRig != Preview->Rig.Get();
			const bool bChanged = bNew || LastSerial != Preview->Serial;
			if (!bChanged) return;
			LastSerial = Preview->Serial;
			if (bNew)
			{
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
					for (const auto& Slot : Preview->Bank->Parts)
						if (auto* Part = Slot.Part.LoadSynchronous()) Parts.Add(Part);
					if (Parts.Num() == Preview->Bank->Parts.Num())
					{
						auto* Candidate = NewObject<UEAnimSurfaceComponent>();
						FString Error;
						if (Candidate->Configure(Preview->Bank.Get(), Parts, Error))
						{
							Surface = Candidate;
							Scene->AddComponent(Surface, FTransform::Identity);
						}
						else Preview->Report = Error;
					}
					else Preview->Report = TEXT("One or more part slots could not be loaded.");
				}
				FBox Bounds(ForceInit);
				for (const auto& Transform : Preview->Pose) Bounds += Transform.GetLocation();
				if (Bounds.IsValid && Client->Viewport) Client->FocusViewportOnBox(Bounds.ExpandBy(12), true);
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
					FBox Bounds(ForceInit);
					for (const auto& RoleFrame : RoleFrames)
						for (const auto& Bone : RoleFrame.ComponentPose) Bounds += Bone.GetLocation();
					if (Bounds.IsValid && Client->Viewport) Client->FocusViewportOnBox(Bounds.ExpandBy(20),true);
					if (Surface && !LastSection.IsNone())
					{
						TArray<UEAnimPart*> Parts;
						for (const auto& Slot : Preview->Bank->Parts)
							if (auto* Part = Slot.Part.Get())
								if (auto* Body = FEAnimPreview::WithoutAttachment(*Part,LastSection)) Parts.Add(Body);
						auto* Candidate = NewObject<UEAnimSurfaceComponent>();
						FString Error;
						if (!Parts.IsEmpty() && Candidate->Configure(Preview->Bank.Get(),Parts,Error))
						{
							Peers = Candidate;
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
				if (!LastSection.IsNone())
				{
					if (!Surface->SubmitFrame(RoleFrames[0],Error)) Preview->Report = Error;
					RoleFrames.RemoveAt(0);
					if (Peers && !Peers->SubmitBatch(RoleFrames,false,Error)) Preview->Report = Error;
				}
				else if (!Surface->SubmitBatch(RoleFrames,false,Error)) Preview->Report = Error;
			}
			else if (Surface)
			{
				FEAnimSurfaceFrame Frame;
				if (Preview->Program) Preview->Player.BuildSurfaceFrame(Frame);
				else { Frame.Base = Preview->Take; Frame.BaseSeconds = Preview->Seconds; }
				Frame.bResetHistory = bNew || !Preview->bPlaying;
				FString Error;
				Surface->SetVisibility(!Preview->Pinned.IsSet() && !Preview->bShowRoles);
				if (!Preview->Pinned.IsSet() && !Surface->SubmitFrame(Frame, Error)) Preview->Report = Error;
			}
			Invalidate();
		}

	private:
		TSharedPtr<FEAnimPreview> Preview;
		TUniquePtr<FPreviewScene> Scene;
		TWeakObjectPtr<UEAnimMotionBank> LastBank;
		TWeakObjectPtr<UEAnimRigBinding> LastRig;
		uint64 LastSerial = 0;
		FName LastSection;
		bool bHadRoles = false;
		UEAnimSurfaceComponent* Peers = nullptr;
		UEAnimSurfaceComponent* Surface = nullptr;
	};

	TSharedRef<SWidget> MakeViewport(TSharedRef<FEAnimPreview> Preview)
	{
		if (!FApp::CanEverRender()) return SNew(STextBlock).Text(NSLOCTEXT("EAnim","CPU","CPU preview only"));
		return SNew(SEAnimViewport,Preview);
	}
}
