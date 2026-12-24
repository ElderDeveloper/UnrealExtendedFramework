// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialCrowd.h"
#include "EAnimPhysics.h"
#include "EAnimProviders.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Rendering/EAnimGarmentSurface.h"
#include "Rendering/EAnimSurfaceComponent.h"

struct FTrialCrowdState
{
	struct FRole
	{
		int32 Actor = INDEX_NONE;
		int32 Pair = INDEX_NONE;
		bool bRecipient = false;
		FEAnimFace Face;
		FEAnimFabric Fabric;
		TArray<FVector> PreviousPanel;
	};
	struct FPair
	{
		FEAnimScene Host;
		FEAnimReplica Viewer;
		FVector Origin = FVector::ZeroVector;
		int32 Transfers = 0;
	};
	TStrongObjectPtr<UEAnimMotionProgram> Program;
	TWeakObjectPtr<UEAnimPhysics> Physics;
	TWeakObjectPtr<UEAnimPhysics> Observer;
	FEAnimBodyHistory History;
	FEAnimGarment Garment;
	TArray<int32> ActiveVertices;
	TArray<int32> FirstCopies;
	FBox SweptPanel{ForceInit};
	FEAnimChannel Speech;
	TArray<FRole> Roles;
	TArray<FPair> Pairs;
	int32 Count = 0, NextFrame = 0, Falls = 0, Joins = 0, Recoveries = 0;
	int32 InterruptedPair = 0;
	FVector ReleaseOrigin = FVector::ZeroVector;
	double SetupMs = 0;
	FString CSV;

	// Every pair shares its own clock. The centre pair cancels exactly on the beat.
	bool SceneStep(int32 Frame, FString& Error)
	{
		if (Frame<90 || Frame>117) return true;
		for (int32 I=0; I<Pairs.Num(); ++I)
		{
			FPair& Pair = Pairs[I];
			const bool Cancel = I==InterruptedPair;
			if (Pair.Host.AdvanceTo((Frame-90)/60.,Frame==117 && Cancel)) ++Pair.Transfers;
			if (Frame==117 && !Cancel) Pair.Host.AdvanceTo(.45,true);
			if (Frame==117 && (Pair.Transfers!=int32(!Cancel) || Pair.Host.Snapshot.Owner !=
				(Cancel ? Pair.Host.Snapshot.Giver : Pair.Host.Snapshot.Recipient)))
			{
				Error = TEXT("Provider crowd observed an incorrect transfer count or owner.");
				return false;
			}
			if (Frame==111 || Frame==117)
			{
				TArray<uint8> Wire;
				FEAnimSnapshot Snapshot;
				if (!Pair.Host.Snapshot.Encode(Wire) || !FEAnimSnapshot::Decode(Wire,Snapshot)) return false;
				auto Receive = [&]()
				{
					return Pair.Viewer.Receive(Snapshot,true,FTransform::Identity,[](const FTransform&){});
				};
				if (Receive()!=EEAnimDelivery::Accepted || Receive()!=EEAnimDelivery::Stale ||
					Pair.Viewer.Get().Owner!=Pair.Host.Snapshot.Owner) return false;
			}
		}
		return true;
	}

	bool Fall(int32 Frame, FEAnimSurfaceFrame& Sample, TArray<FTransform>& Locals, FString& Error)
	{
		auto& Rig = *Program->Bank->Rig;
		if (!Physics.IsValid() || !Observer.IsValid()) return false;
		auto& Components = Sample.ComponentPose;
		if (Frame<=117 && !History.Record(Rig,Frame/60.,Sample.Placement,Components)) return false;
		if (Frame==117)
		{
			const auto Result = Physics->StartFromHistory(Program.Get(),History,true);
			if (!Result.bSuccess) { Error=Result.ToString(); return false; }
			const FVector Point = Sample.Placement.TransformPosition(Components[1].GetLocation());
			if (!Physics->Impact(1,TEXT("spine"),FVector(-140,0,50),Point)) return false;
			++Falls;
			ReleaseOrigin = Sample.Placement.GetLocation();
		}
		if (Frame>=117 && Frame<=207) Sample.Placement.SetTranslation(ReleaseOrigin);
		if (Frame==143)
		{
			// Transfer to a fresh observer after real world ticks, retiring the previous bodies first.
			FEAnimFallState Snapshot;
			if (!Physics->Capture(Snapshot)) return false;
			Physics->Recycle();
			if (!Observer->Join(Program.Get(),Snapshot) ||
				Observer->Impact(1,TEXT("spine"),FVector(1,0,0),Sample.Placement.GetLocation())) return false;
			++Joins;
		}
		if (Frame>=117 && Frame<171)
		{
			UEAnimPhysics* Active = Frame<143 ? Physics.Get() : Observer.Get();
			if (!Active->ReadPose(Sample.Placement,Locals)) return false;
			return FEAnimMotion::BuildComponentPose(Rig,Locals,Components);
		}
		if (Frame==171)
		{
			auto Recovered = Locals;
			if (!Observer->TryRecover(Sample.Placement,ReleaseOrigin+FVector(0,0,75),12,24,Recovered))
			{
				Error = TEXT("Provider crowd get-up capsule obstructed.");
				return false;
			}
			++Recoveries;
		}
		if (Frame>=171 && Frame<=207)
		{
			if (!Observer->BlendRecovery(Rig,(Frame-171)/36.,Locals)) return false;
			return FEAnimMotion::BuildComponentPose(Rig,Locals,Components);
		}
		return true;
	}
};

bool FTrialCrowd::Start(AActor& Owner,UEAnimMotionBank& Bank,UEAnimPart& Part,int32 Population,FString& Error)
{
	const double Begin = FPlatformTime::Seconds();
	if (State || !Bank.Rig || !Owner.GetWorld() || Population<500 || Population%500 ||
		!Bank.FindTake(TEXT("move")) || !Bank.FindTake(TEXT("reach")) || Part.Shape.IsNone())
	{
		Error = TEXT("Provider crowd expects the character fixture and a population in multiples of 500.");
		return false;
	}
	State = MakeShared<FTrialCrowdState>();
	auto& Data = *State;
	Data.Count = Population;
	Data.InterruptedPair = (Population/500-1)/2;
	Data.Program.Reset(NewObject<UEAnimMotionProgram>());
	auto& Program = *Data.Program;
	Program.Bank = &Bank;
	if (!Program.PopulateFromBank()) return false;
	const FName Giver(TEXT("giver")), Recipient(TEXT("recipient"));
	for (FName Name : {Giver,Recipient})
	{
		auto& Role = Program.Roles.AddDefaulted_GetRef();
		Role.Id = Role.Claim = Name;
		Role.State = TEXT("reach");
		Role.Socket = TEXT("tool");
		Role.Marker = TEXT("contact");
	}
	for (const auto& Joint : Bank.Rig->Joints)
	{
		auto& Body = Program.Bodies.AddDefaulted_GetRef();
		Body.Id = Body.Joint = Joint.Id;
		Body.bRoot = Joint.Parent<0;
		if (!Body.bRoot) Body.Parent = Bank.Rig->Joints[Joint.Parent].Id;
		Body.Extent = Joint.Id==TEXT("spine") ? FVector(10,14,18) : FVector(5);
	}
	Data.Speech.Id = TEXT("vowel");
	Data.Speech.Head = TEXT("head");
	Data.Speech.Shape = Part.Shape;
	Data.Speech.Type = EEAnimFaceType::Speech;
	auto& Jaw = Program.Channels.Add_GetRef(Data.Speech);
	Jaw.Joint = TEXT("jaw");
	Jaw.Degrees = 12;
	auto* Wardrobe = LoadObject<UEAnimMotionProgram>(nullptr,TEXT("/Game/Trial/Wardrobe.Wardrobe"));
	if (!Wardrobe || !Wardrobe->Validate().IsSuccess() || Wardrobe->Bank->Rig->Signature()!=Bank.Rig->Signature() ||
		Wardrobe->Garments.Num()!=1 || Wardrobe->Garments[0].RenderMap.Num()!=Part.Vertices.Num())
	{
		Error = TEXT("Run the authoring commandlet before cooking the panel and its LOD map.");
		return false;
	}
	Data.Garment = Wardrobe->Garments[0];
	TMap<FVector,int32> First;
	for (int32 Vertex=0; Vertex<Part.Vertices.Num(); ++Vertex)
	{
		if (Data.Garment.RenderMap[Vertex].Blend<=0) continue;
		const FVector Point(Part.Vertices[Vertex].Position);
		Data.FirstCopies.Add(First.FindOrAdd(Point,Vertex));
		Data.ActiveVertices.Add(Vertex);
	}
	if (First.IsEmpty() || First.Num()==Data.ActiveVertices.Num())
	{
		Error = TEXT("The test panel requires nonzero weights and split seam vertices.");
		return false;
	}

	for (int32 I=0; I<Population; ++I)
	{
		if (I%100<98) continue;
		auto& Role = Data.Roles.AddDefaulted_GetRef();
		Role.Actor = I;
		if (I%500<498) continue;
		Role.Pair = I/500;
		Role.bRecipient = I%500==499;
		if (Role.bRecipient) continue;
		auto& Pair = Data.Pairs.AddDefaulted_GetRef();
		const TMap<FName,FGuid> Members = {{Giver,FGuid(1,1,1,I+1)},{Recipient,FGuid(1,1,1,I+2)}};
		const auto Result = Pair.Host.Begin(Program,Members,FGuid(2,2,2,I+1),1,1,Giver,Recipient,.45);
		if (!Result.bSuccess) { Error=Result.ToString(); return false; }
	}
	Data.Physics = NewObject<UEAnimPhysics>(&Owner);
	Data.Observer = NewObject<UEAnimPhysics>(&Owner);
	Data.Physics->RegisterComponent();
	Data.Observer->RegisterComponent();
	Data.SetupMs = (FPlatformTime::Seconds()-Begin)*1000.;
	Data.CSV = TEXT("frame,actors,face_only,paired_roles,garment_panels,transfers,interrupted_owner,falls,physical_joins,recoveries,peak_goal_cm,stretch_cm,penetration_cm,peak_speed_cm_s,face_fabric_bytes,setup_ms,provider_ms,panel_ms,seam_gap_cm,mapped_speed_cm_s,swept_width_cm,swept_depth_cm,swept_height_cm\n");
	return true;
}

bool FTrialCrowd::Step(int32 Frame,TArray<FEAnimSurfaceFrame>& Frames,int32& Shapes,int32& Contacts,uint32& Hash,FString& Error)
{
	if (!State || Frame!=State->NextFrame || Frames.Num()!=State->Count)
	{
		Error=TEXT("Provider crowd requires ordered frames with stable identities.");
		return false;
	}
	const double Begin = FPlatformTime::Seconds();
	auto& Data = *State;
	auto& Rig = *Data.Program->Bank->Rig;
	const double Now = Frame/60.;
	if (!Data.SceneStep(Frame,Error)) return false;
	double PeakError=0, Stretch=0, Penetration=0, Speed=0;
	double PanelMs=0, Seam=0, MappedSpeed=0;
	Data.SweptPanel.Init();
	SIZE_T Bytes=0;
	Shapes=Contacts=0;
	const auto* Overlay = Data.Program->Bank->FindTake(TEXT("reach"));
	for (auto& Role : Data.Roles)
	{
		auto& Sample = Frames[Role.Actor];
		if (Sample.InstanceId!=Role.Actor) return false;
		const bool Paired = Role.Pair>=0;
		const TConstArrayView<FEAnimChannel> Channels = Paired ?
			TConstArrayView<FEAnimChannel>(Data.Program->Channels) : TConstArrayView<FEAnimChannel>(&Data.Speech,1);
		const int64 Line = Frame<117 ? 1 : 2;
		const double Clock = Frame<117 ? Now : (Frame-117)/60.;
		const float Weight = float(.5+.47*FMath::Sin(Clock*13.+Role.Actor*.271));
		if (!Role.Face.Submit(Rig,Channels,Data.Speech.Head,Line,Clock,{{Data.Speech.Id,Weight}},1.f)) return false;
		if (Frame==117 && Role.Face.Submit(Rig,Channels,Data.Speech.Head,1,Now,{{Data.Speech.Id,1.f}},1.f)) return false;
		Sample.MorphId = Data.Speech.Shape;
		Sample.Morph = Role.Face.Shapes.FindRef(Sample.MorphId);
		Hash = HashCombineFast(Hash,GetTypeHash(Sample.Morph));
		Bytes += Role.Face.HistoryBytes();
		++Shapes;
		if (!Paired) continue;
		++Contacts;
		auto& Pair = Data.Pairs[Role.Pair];
		const bool Falling = Role.Pair==Data.InterruptedPair && !Role.bRecipient;
		if (Frame==0 && !Role.bRecipient) Pair.Origin=Sample.Placement.GetLocation();
		const FVector Platform = Pair.Origin + FVector(15*FMath::Sin(3*Now),0,42+6*FMath::Cos(2*Now));
		const FVector Offset = Role.bRecipient ? FVector(94,46,0) : FVector::ZeroVector;
		Sample.Placement=FTransform(FQuat(FVector::UpVector,Role.bRecipient ? UE_DOUBLE_PI : 0.),Platform+Offset);
		if (Falling && Frame>207 && Frame<225)
			Sample.Placement.SetTranslation(FMath::Lerp(Data.ReleaseOrigin,Platform,(Frame-207)/18.));
		const FVector WorldGoal = Platform+FVector(47,23,115);
		FEAnimConstraint Grip;
		Grip.Id = TEXT("goal");
		Grip.Joint = TEXT("hand_r");
		Grip.Iterations = 4;
		Grip.Target = Sample.Placement.InverseTransformPosition(WorldGoal);
		Grip.Weight = Frame>=90 && Frame<=117 ? 1.f : .6f;
		Sample.ContactTarget = Grip.Target;
		Sample.ContactWeight = Grip.Weight;
		Sample.ContactJoint = 5;
		TArray<FTransform> Local, Reach;
		const auto* Base = Data.Program->Bank->FindTake(Sample.Base);
		if (!Base || !Base->Sample(Rig,Sample.BaseSeconds,Local)) return false;
		if (Frame>=90 && Frame<=117)
		{
			Sample.Overlay = Overlay->Id;
			Sample.OverlaySeconds = Pair.Host.SourceSeconds(Data.Program->Roles[Role.bRecipient ? 1 : 0],1.,1.);
			Sample.Weight = 1;
		}
		if (!Sample.Overlay.IsNone() && (!Overlay->Sample(Rig,Sample.OverlaySeconds,Reach) ||
			!FEAnimMotion::Compose(Rig,*Overlay,Reach,Sample.Mask,Sample.Weight,Sample.bAdditive,Local))) return false;
		Role.Face.Pose(Local);
		if (!FEAnimMotion::BuildComponentPose(Rig,Local,Sample.ComponentPose)) return false;
		TMap<FName,double> Errors;
		if (!FEAnimContacts::Solve(Rig,MakeArrayView(&Grip,1),Sample.ComponentPose,&Errors)) return false;
		if (Grip.Weight==1) PeakError = FMath::Max(PeakError,Errors.FindRef(Grip.Id));
		// Convert the contact result back to parent-relative transforms for later recovery.
		for (int32 J=0; J<Local.Num(); ++J)
		{
			const int32 Parent = Rig.Joints[J].Parent;
			Local[J] = Parent<0 ? Sample.ComponentPose[J] : Sample.ComponentPose[J].GetRelativeTransform(Sample.ComponentPose[Parent]);
		}
		if (Falling && !Data.Fall(Frame,Sample,Local,Error)) return false;
		const double PanelStart = FPlatformTime::Seconds();
		if (!Role.Fabric.Simulate(Data.Garment,Rig,Sample.ComponentPose,1./60,{}))
		{
			Error = FString::Printf(TEXT("Garment simulation failed at actor %d (%s)"),Role.Actor,*Role.Fabric.Failure.ToString());
			return false;
		}
		if (!FEAnimGarmentSurface::Apply(Data.Garment,Role.Fabric,Sample,Error)) return false;
		PanelMs += (FPlatformTime::Seconds()-PanelStart)*1000.;
		const bool bPrior = !Sample.bResetHistory && Role.PreviousPanel.Num()==Data.ActiveVertices.Num();
		Role.PreviousPanel.SetNum(Data.ActiveVertices.Num());
		// Compare split copies before blending. Report motion of the mapped target, including placement.
		for (int32 I=0; I<Data.ActiveVertices.Num(); ++I)
		{
			const FVector LocalPoint(FVector3f(Sample.Garment[Data.ActiveVertices[I]]));
			const FVector Copy(FVector3f(Sample.Garment[Data.FirstCopies[I]]));
			Seam = FMath::Max(Seam,FVector::Dist(LocalPoint,Copy));
			const FVector Target = Sample.Placement.TransformPosition(LocalPoint);
			if (bPrior)
			{
				MappedSpeed = FMath::Max(MappedSpeed,60.*FVector::Dist(Target,Role.PreviousPanel[I]));
				Data.SweptPanel += Role.PreviousPanel[I];
			}
			Role.PreviousPanel[I] = Target;
			Data.SweptPanel += Target;
		}
		Stretch = FMath::Max(Stretch,Role.Fabric.StretchCm);
		Penetration = FMath::Max(Penetration,Role.Fabric.PenetrationCm);
		Speed = FMath::Max(Speed,Role.Fabric.PeakSpeed);
		Bytes += Role.Fabric.StateBytes();
	}
	if (!Data.SweptPanel.IsValid || !FMath::IsFinite(MappedSpeed) || Seam>0.001)
	{
		Error = TEXT("Mapped panel is invalid or split copies have separated.");
		return false;
	}
	const FVector Width=Data.SweptPanel.GetSize();
	int32 Transfers=0;
	for (const auto& Pair : Data.Pairs) Transfers+=Pair.Transfers;
	const FName Owner = Data.Pairs[Data.InterruptedPair].Host.Snapshot.Owner;
	Hash = HashCombineFast(Hash,uint32(Transfers));
	Data.CSV += FString::Printf(TEXT("%d,%d,%d,%d,%d,%d,%s,%d,%d,%d,%.6f,%.6f,%.6f,%.6f,%llu,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n"),
		Frame,Data.Count,Shapes-Contacts,Contacts,Contacts,Transfers,*Owner.ToString(),Data.Falls,Data.Joins,Data.Recoveries,
		PeakError,Stretch,Penetration,Speed,uint64(Bytes),Data.SetupMs,(FPlatformTime::Seconds()-Begin)*1000.,
		PanelMs,Seam,MappedSpeed,Width.X,Width.Y,Width.Z);
	++Data.NextFrame;
	return true;
}

bool FTrialCrowd::CheckBounds(const FBox& Bounds) const
{
	return State && Bounds.ExpandBy(.001).IsInsideOrOn(State->SweptPanel);
}

bool FTrialCrowd::Save(const FString& Folder) const
{
	if (!State || State->NextFrame!=240 || State->Falls!=1 || State->Joins!=1 || State->Recoveries!=1) return false;
	IFileManager::Get().MakeDirectory(*Folder,true);
	return FFileHelper::SaveStringToFile(State->CSV,*(Folder/TEXT("ProviderCrowd.csv")));
}
