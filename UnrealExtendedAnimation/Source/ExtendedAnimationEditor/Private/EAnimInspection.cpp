// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPreview.h"

#include "Rendering/EAnimSurfaceComponent.h"

FEAnimPreview::~FEAnimPreview()
{
	StopTrace();
}

void FEAnimPreview::StopTrace()
{
	if (bOwnsTrace && TracedSurface.IsValid())
	{
		TracedSurface->bTracePasses = false;
		if (TracedSurface->IsRegistered()) TracedSurface->MarkRenderStateDirty();
	}
	TracedSurface.Reset();
	bOwnsTrace = false;
}

void FEAnimPreview::ToggleTrace()
{
	if (TracedSurface.IsValid())
	{
		StopTrace();
		return;
	}
	auto* Owner = PinnedComponent.Get();
	if (!Owner || Owner->Active.Handle != Pinned || !Owner->Surface)
	{
		Report = TEXT("Pin a playback component with a surface to inspect its shader bindings.");
		return;
	}
	TracedSurface = Owner->Surface.Get();
	bOwnsTrace = !TracedSurface->bTracePasses;
	if (bOwnsTrace)
	{
		TracedSurface->bTracePasses = true;
		TracedSurface->MarkRenderStateDirty();
	}
}

FString FEAnimPreview::Passes() const
{
	const auto* Owner = PinnedComponent.Get();
	if (!Owner || Owner->Active.Handle != Pinned) return TEXT("\nNo matching playback component");
	const auto* Surface = Owner->Surface.Get();
	if (!Surface) return TEXT("\nNo surface    ") + Owner->SurfaceError;
	const auto Stats = Surface->ReadSurfaceStats();
	FString Result = FString::Printf(TEXT("\nPIE surface    packet %llu    %d instances    %d poses (%d private)"
		"\nResident pages %d    %s    %s\nPack %.3f ms CPU    upload %d B    palette %d B"),
		Stats.Revision,Stats.Instances,Stats.Poses,Stats.PrivatePoses,Surface->ResidentPageCount(),
		Stats.bPaged ? TEXT("Paged") : TEXT("Full bank"), Stats.bFallback ? TEXT("Fallback") : TEXT(""),
		Stats.PackMilliseconds,Stats.UploadBytes,Stats.PaletteBytes);
	if (!Owner->SurfaceError.IsEmpty()) Result += TEXT("\n") + Owner->SurfaceError;
	if (TracedSurface.Get() != Surface) return Result;
	TArray<FEAnimPassTrace> Samples;
	Surface->ReadPasses(Samples);
	if (Samples.IsEmpty()) return Result + TEXT("\nWaiting for pass samples");
	Result += TEXT("\nShader bindings    previous > current");
	for (int32 i = FMath::Max(Samples.Num()-6,0); i < Samples.Num(); ++i)
	{
		const auto& S = Samples[i];
		Result += FString::Printf(TEXT("\n%s view %u    %s    %s%s\nFrame %llu > %llu    packet %llu > %llu    lag %llu packets"),
			S.bCapture ? TEXT("Capture") : TEXT("Scene"),S.ViewKey,*S.Shader.ToString(),
			S.bVerified ? TEXT("Verified") : TEXT("Unverified"),S.bCameraCut ? TEXT(" cut") : TEXT(""),
			S.PreviousEpoch,S.Epoch,S.PreviousRevision,S.Revision,
			Stats.Revision >= S.Revision ? Stats.Revision - S.Revision : uint64(0));
	}
	return Result;
}

FString FEAnimPreview::Ownership(const FEAnimPlayback* Runtime) const
{
	if (!Rig || !Rig->Joints.IsValidIndex(InspectJoint)) return {};
	const auto& Bone = Rig->Joints[InspectJoint];
	int32 Descendants = 0;
	TBitArray<> Below(false,Rig->Joints.Num());
	Below[InspectJoint] = true;
	for (int32 i = InspectJoint+1; i < Rig->Joints.Num(); ++i)
	{
		const int32 Parent = Rig->Joints[i].Parent;
		if (Parent >= 0 && Parent < i && Below[Parent]) { Below[i] = true; ++Descendants; }
	}
	FString Info = FString::Printf(TEXT("\n%s    descendants %d    %s"),*Bone.Id.ToString(),Descendants,
		Bone.bPrivate ? TEXT("Private joint") : TEXT("Rig joint"));
	const auto Append = [&](const FEAnimTake* Clip, const FEAnimLayer* Layer, double At)
	{
		if (!Clip || !Clip->Presence.IsValidIndex(InspectJoint)) return;
		const uint8 Bits = Clip->Presence[InspectJoint];
		float Weight = Layer ? (Layer->bMuted ? 0.f : Layer->Weight) : 1.f;
		if (Layer && Runtime && !Layer->Mask.IsNone())
		{
			const auto Weights = Runtime->Weights(Layer->Mask);
			Weight *= Weights.IsValidIndex(InspectJoint) ? Weights[InspectJoint] : 0.f;
		}
		Info += FString::Printf(TEXT("\n%s at %.3f    %s%s%s    %s    %.3f    %s"),
			*Clip->Id.ToString(),At,(Bits & FEAnimTake::Translation) ? TEXT("T") : TEXT("-"),
			(Bits & FEAnimTake::Rotation) ? TEXT("R") : TEXT("-"),(Bits & FEAnimTake::Scale) ? TEXT("S") : TEXT("-"),
			Layer ? *Layer->Id.ToString() : TEXT("Base"),Bits ? Weight : 0.f,
			Layer && Layer->Mode == EEAnimLayerMode::Additive ? (Clip->AdditiveBase.IsEmpty() ? TEXT("Additive from rest") : TEXT("Additive from authored pose")) :
				*StaticEnum<EEAnimLayerMode>()->GetNameStringByValue(int64(Layer ? Layer->Mode : EEAnimLayerMode::Base)));
	};
	if (Runtime && Runtime->GetProgram() && Runtime->GetProgram()->Bank)
	{
		Info += FString::Printf(TEXT("\nShare by rig, take and sample time\nOutgoing blends    %d"),Runtime->ActiveResiduals());
		FString FirstPrivate;
		int32 Readers = 0, Writers = 0;
		for (const auto& Op : Runtime->Dependencies())
		{
			if (!Op.Reads.IsValidIndex(InspectJoint) || !Op.Writes.IsValidIndex(InspectJoint)) continue;
			Readers += int32(Op.Reads[InspectJoint]);
			Writers += int32(Op.Writes[InspectJoint]);
			if (!FirstPrivate.IsEmpty() || (!Op.Reads[InspectJoint] && !Op.Writes[InspectJoint])) continue;
			if (Op.bPure && !(Op.Op == EEAnimOperator::Hierarchy && Bone.bPrivate)) continue;
			const TCHAR* Name = TEXT("Hierarchy");
			switch (Op.Op)
			{
				case EEAnimOperator::Residual: Name = TEXT("Residual"); break;
				case EEAnimOperator::Face: Name = TEXT("Face"); break;
				case EEAnimOperator::Contact: Name = TEXT("Contact"); break;
				case EEAnimOperator::Body: Name = TEXT("Body"); break;
				case EEAnimOperator::Cloth: Name = TEXT("Cloth"); break;
				default: break;
			}
			FirstPrivate = FString::Printf(TEXT("%s %s%s"),Name,Op.Id.IsNone() ? TEXT("") : *Op.Id.ToString(),
				Op.bHistory ? TEXT(" (history)") : TEXT(""));
		}
		Info += FString::Printf(TEXT("\nCompiled readers %d    writers %d\nFirst private operation    %s"),
			Readers,Writers,FirstPrivate.IsEmpty() ? TEXT("None") : *FirstPrivate);
		for (const auto& Track : Runtime->GetTracks())
			if (const auto* State = Runtime->State(Track.State))
				Append(Runtime->GetProgram()->Bank->FindTake(State->Clip),Runtime->Layer(State->Layer),Track.Seconds);
	}
	else if (Bank) Append(Bank->FindTake(Take),nullptr,Seconds);
	return Info;
}

// Replay the authored take in isolation. The callback below is the only movement owner in this probe.
void FEAnimPreview::Probe(FName Id, bool bBlocked)
{
	if (!Program || !Rig || !Bank || Pinned.IsSet()) return;
	const auto* C = Program->Constraints.FindByPredicate([Id](const auto& Row){ return Row.Id == Id; });
	const auto* State = Player.State(Player.CurrentState());
	const auto* Clip = State ? Bank->FindTake(State->Clip) : nullptr;
	if (!C || !Clip) { Report = TEXT("Compile a valid constraint and active state first."); return; }
	Requested.Reset();
	Accepted.Reset();
	ProbeId = Id;
	FirstResidual = -1;
	bPlaying = bShowRoles = false;
	Participants.Reset();
	++Serial;
	const int32 Joint = Rig->FindJoint(C->Joint);
	const int32 Driver = Rig->FindJoint(C->Driver);
	const double Tolerance = Program->Quality ? Program->Quality->ContactCm : GetDefault<UEAnimQualityProfile>()->ContactCm;
	const int32 Count = FMath::Clamp(FMath::CeilToInt(FMath::Min(30.,C->WarpEnd)*60.),1,1800);
	FEAnimWarp Warp;
	FTransform Previous;
	double Peak = 0, Rejected = 0;
	int32 Clamped = 0;
	for (int32 i = 0; i <= Count; ++i)
	{
		const double At = i * C->WarpEnd / Count;
		TArray<FTransform> Local, Bones;
		if (!Clip->Sample(*Rig,FMath::Min(At,Clip->Duration),Local) ||
			!FEAnimMotion::BuildComponentPose(*Rig,Local,Bones) || !Bones.IsValidIndex(Joint))
		{
			Report = FString::Printf(TEXT("%s failed at %.4f s"),*C->Id.ToString(),At);
			return;
		}
		auto Root = Bones[0];
		if (Clip->RootPolicy == EEAnimRootPolicy::Extract && !Clip->SampleRoot(*Rig,At,Root))
		{
			Report = FString::Printf(TEXT("%s failed root travel at %.4f s"),*C->Id.ToString(),At);
			return;
		}
		if (i > 0)
		{
			const FTransform Target(Bones.IsValidIndex(Driver) ? Bones[Driver].TransformPosition(C->Target) : C->Target);
			const FTransform Travel = Root.GetRelativeTransform(Previous);
			const auto Contact = Bones[Joint].GetRelativeTransform(Bones[0]);
			if (!Warp.Align(*C,At,Travel,Contact,&Target,[&](const FTransform& Wanted)
			{
				auto Moved = Wanted;
				if (bBlocked) Moved.SetLocation(Warp.Accepted.GetLocation());
				return Moved;
			}))
			{
				Report = FString::Printf(TEXT("%s invalid warp at %.4f s"),*C->Id.ToString(),At);
				return;
			}
			if (At >= C->WarpStart)
			{
				Peak = FMath::Max(Peak,Warp.Residual.Size());
				Rejected += Warp.Blocked.Size();
				Clamped += int32(Warp.RemainingDistance <= UE_SMALL_NUMBER);
				if (FirstResidual < 0 && Warp.Residual.Size() > Tolerance) FirstResidual = At;
			}
		}
		Requested.Add(Warp.Requested.GetLocation());
		Accepted.Add(Warp.Accepted.GetLocation());
		Previous = Root;
	}
	Report = FString::Printf(TEXT("Synthetic %s mover    %s / %s\nOrange requested    teal accepted\n"
		"Axes XYZ %s (0 frozen)    weight %.2f    limit %.1f deg\nCorrection budget %.2f cm    exhausted %d samples\n"
		"Blocked %.3f cm    peak residual %.3f cm    final %.3f cm"),
		bBlocked ? TEXT("blocked") : TEXT("free"),*Clip->Id.ToString(),*C->Id.ToString(),*C->Allowed.ToCompactString(),
		C->Weight,C->LimitDegrees,C->MaxDistance,Clamped,Rejected,Peak,Warp.Residual.Size());
	if (FirstResidual >= 0) Report += FString::Printf(TEXT("\nFirst residual above %.3f cm at %.4f s"),Tolerance,FirstResidual);
}
