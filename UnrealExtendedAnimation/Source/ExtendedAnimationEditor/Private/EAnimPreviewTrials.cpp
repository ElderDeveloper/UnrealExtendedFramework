// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPreview.h"

#include "EAnimBudget.h"
#include "EAnimRecords.h"
#include "Rendering/EAnimSurfaceComponent.h"

namespace EAnimEditor
{
	// FEAnimScene is also used by the authoring viewport. Its synchronous
	// notifications must never become part of a game-world recording.
	static thread_local bool bPreviewScene = false;
	bool IsPreviewScene()
	{
		return bPreviewScene;
	}
}

void FEAnimPreview::Issue(FName Name, TOptional<float> Value, FName Head)
{
	if (!Program || Pinned.IsSet() || Name.IsNone()) return;
	if (Value.IsSet())
	{
		const TMap<FName,float> Inputs{{Name,Value.GetValue()}};
		const bool bAccepted = Head.IsNone() ? Player.Submit(Inputs) :
			Player.SubmitFace(Head,Cursor+1,Seconds,Inputs);
		if (!bAccepted)
		{
			Report = TEXT("Value rejected by the declared input type.");
			return;
		}
	}
	else Player.Trigger(Name);
	Commands.Insert(FInput{Seconds,Name,Value,Head},Cursor++);
	Evaluate();
}

void FEAnimPreview::ResetCommands()
{
	Commands.Reset();
	Cursor = 0;
	Scrub(0);
}

void FEAnimPreview::ReplayStep(FEAnimPlayback& Runtime, int32& Next, double From, double To) const
{
	while (Commands.IsValidIndex(Next) && Commands[Next].At <= To)
	{
		const auto& Input = Commands[Next++];
		if (Input.At > From) Runtime.Advance(Input.At-From);
		From = Input.At;
		if (!Input.Head.IsNone()) Runtime.SubmitFace(Input.Head,Next,Input.At,{{Input.Name, Input.Value.GetValue()}});
		else if (Input.Value.IsSet()) Runtime.Submit({{Input.Name, Input.Value.GetValue()}});
		else Runtime.Trigger(Input.Name);
	}
	if (To > From) Runtime.Advance(To-From);
}

FVector FEAnimPreview::Goal(const FEAnimConstraint& Constraint) const
{
	const int32 Driver = Rig ? Rig->FindJoint(Constraint.Driver) : INDEX_NONE;
	return Pose.IsValidIndex(Driver) ? Pose[Driver].TransformPosition(Constraint.Target) : Constraint.Target;
}

void FEAnimPreview::SimulateProviders()
{
	const double Delta = FMath::Max(0.,Seconds - LastVisual);
	LastVisual = Seconds;
	for (const auto& G : Program->Garments)
	{
		auto& Fabric = Garments.FindOrAdd(G.Id);
		// Reconstruct up to the last second on a jump in the isolated rest
		// pose. A long jump cannot be integrated as a single clamped step.
		const bool bSelected = bFrameCloth && G.Id == ActiveGarment;
		const double Interval = bSelected && IsolatingCloth() ? FMath::Min(Delta,1.) : FMath::Min(Delta,1./15.);
		const int32 Steps = bSelected ? FMath::Max(1,FMath::CeilToInt(Interval*60.)) : 1;
		const double Dt = Interval/Steps;
		bool bOK = true;
		for (int32 Index=0; Index<Steps && bOK; ++Index)
		{
			const double At = Seconds-Interval+Dt*(Index+1);
			const FVector Gust = FVector(-1.,.22*FMath::Sin(At*4.),0.)*(bSelected ? Wind*1200. : 0.);
			bOK = Fabric.SimulateWithAcceleration(G,*Rig,Pose,Dt,{},Gust);
		}
		if (!bOK)
			Report = TEXT("Invalid simulation binding ") + G.Id.ToString();
	}
	Participants.Reset();
	AttachmentSockets.Reset();
	SceneOwner = AttachmentSection = NAME_None;
	if (bShowRoles)
	{
		TGuardValue<bool> Guard(EAnimEditor::bPreviewScene, true);
		FEAnimScene Scene;
		FEAnimStage Stage;
		TMap<FName,FGuid> Members;
		TMap<FName,FName> Variants;
		TArray<FName> Actors;
		for (int32 i=0; i<Program->Roles.Num(); ++i)
		{
			const auto& Role = Program->Roles[i];
			if (!Role.bRequired && Omitted.Contains(Role.Id)) continue;
			Members.Add(Role.Id, FGuid(1,0,0,i+1));
			const FName* Offered = OfferedVariants.Find(Role.Id);
			Variants.Add(Role.Id,Offered ? *Offered : Role.Variant);
			Actors.Add(Role.Id);
		}
		if (Actors.Num() < 2) { Report = TEXT("Admit at least two roles to preview a handoff."); return; }
		const auto* Giver = Program->Roles.FindByPredicate([&](const auto& Role){ return Role.Id == Actors[0]; });
		const FGuid Entity(1,2,3,4);
		const auto Result = Stage.Admit(*Program,Members,Variants,Entity,1,1,
			Actors[0],Actors[1],Giver->Beat);
		if (!Result.bSuccess) { Report = Result.ToString(); return; }
		// A cancelled scene keeps the owner and the pose of its last moment.
		const auto End = SceneEnd(Giver->Beat);
		const bool bEnded = End && *End <= Seconds;
		if (!Stage.AdvanceTo(Entity,bEnded ? *End : Seconds,bEnded,Scene.Snapshot)) { Report = TEXT("Invalid scene time"); return; }
		FString Summary = FString::Printf(TEXT("Handoff %s > %s at %.3f s    owner %s"),
			*Actors[0].ToString(),*Actors[1].ToString(),Giver->Beat,*Scene.Snapshot.Owner.ToString());
		if (bEnded) Summary += FString::Printf(TEXT("\nCancelled at %.3f s"),*End);
		TMap<FName,TArray<FTransform>> Staged;
		TMap<FName,FTransform> Sockets, Contacts;
		const auto& Quality = Program->Quality ? *Program->Quality : *GetDefault<UEAnimQualityProfile>();
		FName Section = Giver->Socket;
		for (const auto& Role : Program->Roles)
		{
			if (!Members.Contains(Role.Id))
			{
				Summary += TEXT("\nOptional role omitted    ") + Role.Id.ToString();
				continue;
			}
			const auto* State = Player.State(Role.State);
			const auto* RoleTake = State ? Bank->FindTake(State->Clip) : nullptr;
			if (!RoleTake) { Report = TEXT("Missing take for ") + Role.Id.ToString(); return; }
			const double At = Scene.SourceSeconds(Role,RoleTake->Duration,Span);
			auto Sample = [&](double Time,TArray<FTransform>& Out)
			{
				TArray<FTransform> Local;
				FTransform Travel;
				if (!RoleTake->Sample(*Rig,Time,Local) || !FEAnimMotion::BuildComponentPose(*Rig,Local,Out) ||
					!RoleTake->SampleRoot(*Rig,Time,Travel)) return false;
				for (auto& Bone : Out) Bone = Bone * Travel;
				return true;
			};
			// Fix placement at the transfer beat. Solving anew at every frame would
			// pin the socket in place throughout the approach and withdrawal.
			TArray<FTransform> BeatPose;
			auto& Bones = Staged.Add(Role.Id);
			FTransform Actor;
			if (!Sample(Role.Beat,BeatPose) || !Sample(At,Bones) ||
				!Scene.ResolveActor(Role,Variants.FindRef(Role.Id),*Rig,BeatPose,FTransform::Identity,Actor))
			{
				Report = TEXT("Unresolved variant or socket    ") + Role.Id.ToString();
				return;
			}
			for (auto& Bone : Bones) Bone = Bone * Actor;
			if (!Role.Socket.IsNone())
			{
				FTransform BeatSocket, LiveSocket;
				if (!Rig->SocketTransform(Role.Socket,BeatPose,BeatSocket) || !Rig->SocketTransform(Role.Socket,Bones,LiveSocket))
				{
					Report = TEXT("Invalid socket for ") + Role.Id.ToString();
					return;
				}
				Contacts.Add(Role.Id,BeatSocket*Actor);
				Sockets.Add(Role.Id,LiveSocket);
			}
			if (Role.Id == Actors[1] && Role.Socket != Section) Section = NAME_None;
			Summary += FString::Printf(TEXT("\n%s    %.3f / beat %.3f s    claim %s    socket %s    variant %s\nRoot adjustment %s cm    %.2f deg"),
				*Role.Id.ToString(),At,Role.Beat,*Role.Claim.ToString(),*Role.Socket.ToString(),*Variants.FindRef(Role.Id).ToString(),
				*(Actor.GetLocation()-Role.Anchor.GetLocation()).ToCompactString(),
				FMath::RadiansToDegrees(Actor.GetRotation().AngularDistance(Role.Anchor.GetRotation())));
		}
		if (Contacts.Contains(Actors[0]) && Contacts.Contains(Actors[1]))
		{
			const auto& A = Contacts.FindChecked(Actors[0]);
			const auto& B = Contacts.FindChecked(Actors[1]);
			const double Cm = FVector::Distance(A.GetLocation(),B.GetLocation());
			const double Degrees = FMath::RadiansToDegrees(A.GetRotation().AngularDistance(B.GetRotation()));
			if (Cm > Quality.ContactCm || Degrees > Quality.ContactDegrees)
			{
				Report = FString::Printf(TEXT("Impossible contact %s > %s at %.3f s\nGap %.3f cm / %.3f deg, allowed %.3f cm / %.3f deg"),
					*Actors[0].ToString(),*Actors[1].ToString(),Giver->Beat,Cm,Degrees,Quality.ContactCm,Quality.ContactDegrees);
				return;
			}
			Summary += FString::Printf(TEXT("\nTransfer gap %.3f cm / %.3f deg"),Cm,Degrees);
		}
		else Summary += TEXT("\nContact unchecked. Assign both handoff sockets.");
		Participants = MoveTemp(Staged);
		AttachmentSockets = MoveTemp(Sockets);
		SceneOwner = Scene.Snapshot.Owner;
		AttachmentSection = Section;
		Report = MoveTemp(Summary);
	}
}

bool FEAnimPreview::BuildRoleFrames(TArray<FEAnimSurfaceFrame>& Frames) const
{
	Frames.Reset();
	if (!Program || !bShowRoles || Pinned.IsSet() || !Participants.Contains(SceneOwner)) return false;
	for (int32 i=0; i<Program->Roles.Num(); ++i)
	{
		const auto& Role = Program->Roles[i];
		const auto* Bones = Participants.Find(Role.Id);
		if (!Bones) continue;
		auto& Frame = Frames.AddDefaulted_GetRef();
		Frame.InstanceId = i+1;
		Frame.ComponentPose = *Bones;
		Frame.bResetHistory = !bPlaying;
		if (Role.Id == SceneOwner && Frames.Num() > 1) Frames.Swap(0,Frames.Num()-1);
	}
	return Frames.Num() >= 2;
}

UEAnimPart* FEAnimPreview::WithoutAttachment(UEAnimPart& Part,FName Section)
{
	if (Section.IsNone() || !Part.Sections.ContainsByPredicate([&](const auto& S){return S.Id == Section;})) return &Part;
	auto* Body = DuplicateObject(&Part,GetTransientPackage());
	Body->Sections.Reset();
	Body->Indices.Reset();
	for (const auto& S : Part.Sections)
	{
		if (S.Id == Section) continue;
		if (S.FirstIndex < 0 || S.NumTriangles <= 0 || S.FirstIndex + 3LL*S.NumTriangles > Part.Indices.Num()) return nullptr;
		auto& Added = Body->Sections.Add_GetRef(S);
		Added.FirstIndex = Body->Indices.Num();
		Body->Indices.Append(Part.Indices.GetData()+S.FirstIndex,3*S.NumTriangles);
	}
	return Body->Sections.IsEmpty() ? nullptr : Body;
}

void FEAnimPreview::NetworkTrial()
{
	TGuardValue<bool> Guard(EAnimEditor::bPreviewScene, true);
	if (!Program || Program->Roles.Num() < 2)
	{
		Report = TEXT("Compile at least two scene roles to replay the handoff.");
		return;
	}
	TMap<FName,FGuid> Members;
	for (int32 i=0; i<Program->Roles.Num(); ++i) Members.Add(Program->Roles[i].Id, FGuid(1,0,0,i+1));
	const auto From = Program->Roles[0].Id;
	const auto To = Program->Roles[1].Id;
	const double Beat = Program->Roles[0].Beat;
	Report = FString::Printf(TEXT("Synthetic transport faults    %s to %s"),*From.ToString(),*To.ToString());
	for (const int32 Offset : {-1,0,1})
	{
		FEAnimScene Host, Guest;
		const FEFResult Result = Host.Begin(*Program,Members,FGuid(1,2,3,4),1,1,From,To,Beat);
		if (!Result.bSuccess) { Report = Result.ToString(); return; }
		const auto Baseline = Host.Snapshot;
		Guest.Apply(Baseline,true);
		Host.AdvanceTo(Beat*.5);
		const auto Missed = Host.Snapshot;
		const double At = FMath::Max(0.,Beat+Offset*.001);
		const bool bTransferred = Host.AdvanceTo(At,true);
		const bool bGap = Guest.Apply(Host.Snapshot,false) == EEAnimDelivery::NeedBaseline;
		const bool bConverged = Guest.Apply(Host.Snapshot,true) == EEAnimDelivery::Accepted &&
			Guest.Apply(Missed,false) == EEAnimDelivery::Stale && Guest.Apply(Host.Snapshot,true) == EEAnimDelivery::Stale &&
			Guest.Snapshot.Owner == Host.Snapshot.Owner;
		Report += FString::Printf(TEXT("\nCancel %.1f ms    %d transfer    owner %s    %s"),
			At*1000,int32(bTransferred),*Guest.Snapshot.Owner.ToString(),bGap && bConverged ? TEXT("Gap repaired") : TEXT("Mismatch"));
	}
}

void FEAnimPreview::Profile(const UEAnimQualityProfile& Limits)
{
	const auto Valid = Limits.Validate();
	if (!Valid.bSuccess) { Report = Valid.ToString(); return; }
	TStrongObjectPtr<UEAnimMotionProgram> Fixture(NewObject<UEAnimMotionProgram>());
	Fixture->Bank = NewObject<UEAnimMotionBank>();
	FString Error;
	if (!FEAnimMotion::MakeFixture(*NewObject<UEAnimRigBinding>(),*Fixture->Bank,true,Error) || !Fixture->PopulateFromBank())
	{
		Report = Error;
		return;
	}
	FEAnimPlayback Playback;
	if (!Playback.Bind(Fixture.Get()).bSuccess || !Playback.Start(Fixture->Entry)) return;
	constexpr int32 Population = 256;
	constexpr int32 Frames = 100;
	Report = TEXT("Synthetic crowd    256 identical loops    100 frames\nEditor CPU pose time in ms");
	TArray<FEAnimCandidate> Modes;
	for (const bool bShared : {false,true})
	{
		Playback.Start(Fixture->Entry);
		TArray<double> Costs;
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			Playback.Advance(1./60.);
			FEAnimPoseCache Cache;
			TArray<FTransform> Out;
			const double Begin = FPlatformTime::Seconds();
			for (int32 i = 0; i < Population; ++i)
				if (!Playback.Evaluate(Out,bShared ? &Cache : nullptr)) { Report = TEXT("Pose evaluation failed"); return; }
			Costs.Add(1000.*(FPlatformTime::Seconds()-Begin));
		}
		Costs.Sort();
		auto& Mode = Modes.AddDefaulted_GetRef();
		Mode.Name = bShared ? TEXT("Shared") : TEXT("Direct");
		Mode.Cost.Game = Costs[94];
		Report += FString::Printf(TEXT("\n%s   p50 %.3f   p95 %.3f   p99 %.3f   max %.3f"),
			*Mode.Name.ToString(),Costs[49],Costs[94],Costs[98],Costs[99]);
	}
	const TArray<TArray<FEAnimCandidate>> Choices{Modes};
	const auto Result = FEAnimBudget::Select(Choices,{Limits.GameThreadMs,Limits.GpuMs,Limits.RenderThreadMs,
		int64(Limits.UploadMiB)<<20,int64(Limits.ResidentMiB)<<20},8);
	Report += Result.Indices.Num() ? TEXT("\nCPU candidate at p95    ") + Modes[Result.Indices[0]].Name.ToString() :
		FString(TEXT("\nCPU budget exceeded at p95"));
	Report += TEXT("\nOther budgets and target hardware remain unmeasured.");
}
