// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EAnimSubsystem.h"
#include "EAnimProviders.h"

class SWidget;
class UMaterialInterface;

// A compiled preview owns a snapshot so a broken edit can never invalidate a live track.
struct FEAnimPreview
{
	~FEAnimPreview();
	TStrongObjectPtr<UEAnimRigBinding> Rig;
	TStrongObjectPtr<UEAnimMotionBank> Bank;
	TStrongObjectPtr<UEAnimMotionProgram> Program;
	TStrongObjectPtr<UEAnimPart> StandalonePart;
	FEAnimPlayback Player;
	struct FInput
	{
		double At;
		FName Name;
		TOptional<float> Value;
		FName Head;
	};
	TArray<FInput> Commands;
	TMap<FName,FEAnimFabric> Garments;
	TMap<FName,TArray<FTransform>> Participants;
	TMap<FName,FName> OfferedVariants;
	TMap<FName,FTransform> AttachmentSockets;
	FName SceneOwner, AttachmentSection;
	// Visibility is local to this preview. NAME_None identifies a directly opened part.
	TMap<FName,TSet<FName>> HiddenSections;
	// Local material overrides are keyed by the bank slot and mesh section.
	// The assigned material remains the source until a variant is explicitly saved.
	struct FFinish
	{
		TWeakObjectPtr<UMaterialInterface> Source;
		TStrongObjectPtr<UMaterialInterface> Material;
	};
	TMap<TPair<FName,FName>,FFinish> Finishes;
	UMaterialInterface* ResolveFinish(FName Slot,FName Section,UMaterialInterface* SourceMaterial) const;
	void SetFinish(FName Slot,FName Section,UMaterialInterface* SourceMaterial,FLinearColor Accent,float Roughness);
	void ResetFinish(FName Slot,FName Section);
	uint64 AppearanceRevision = 0;
	bool SectionVisible(FName Slot, FName Section) const
	{
		const auto* Hidden = HiddenSections.Find(Slot);
		return !Hidden || !Hidden->Contains(Section);
	}
	void SetSectionVisible(FName Slot, FName Section, bool bVisible)
	{
		if (SectionVisible(Slot,Section) == bVisible) return;
		if (bVisible)
		{
			auto& Hidden = HiddenSections.FindChecked(Slot);
			Hidden.Remove(Section);
			if (Hidden.IsEmpty()) HiddenSections.Remove(Slot);
		}
		else HiddenSections.FindOrAdd(Slot).Add(Section);
		++AppearanceRevision;
	}
	bool bStudioBackdrop = false;
	bool bCameraLighting = true;
	bool bPaletteSurface = false;
	bool bFrameFace = false;
	bool bInspectBodies = false;
	bool bSoloFace = true;
	bool IsolatingFace() const
	{
		return bFrameFace && bSoloFace && !Pinned.IsSet() && Program && Player.GetFace();
	}
	bool bFrameCloth = false;
	bool bSoloCloth = true;
	float Wind = .24f;
	bool IsolatingCloth() const
	{
		return bFrameCloth && bSoloCloth && !Pinned.IsSet() && Program &&
			Program->Garments.ContainsByPredicate([this](const auto& G){ return G.Id == ActiveGarment && !G.Rest.IsEmpty(); });
	}
	bool bBindPose = false;
	FName ActiveGarment;
	bool bShowBones = true;
	bool bShadeMask = true;
	TWeakObjectPtr<UMaterialInterface> PreviewMaterial;
	int32 CameraRequest = 0;
	float CameraYaw = -148;
	FRotator ViewRotation = FRotator(-8,-148,0);
	bool bShowRoles = false;
	TSet<FName> Omitted;
	// End the previewed scene early, as a host does when it cancels or loses a role.
	// Without a time of its own, the cancellation lands on the transfer beat.
	bool bCancelScene = false, bLoseRole = false;
	TOptional<double> CancelAt;
	TOptional<double> SceneEnd(double Beat) const
	{
		return bCancelScene || bLoseRole ? TOptional<double>(CancelAt.Get(Beat)) : TOptional<double>();
	}
	int32 InspectJoint = 0;
	FName ProbeId;
	double FirstResidual = -1;
	TArray<FVector> Requested, Accepted;
	TWeakObjectPtr<UEAnimPlaybackComponent> PinnedComponent;
	TWeakObjectPtr<UEAnimSurfaceComponent> TracedSurface;
	bool bOwnsTrace = false;
	FString Source;
	double LastVisual = 0;
	int32 Cursor = 0;
	TArray<FTransform> Pose;
	TWeakObjectPtr<UEAnimSubsystem> PinnedWorld;
	FEAnimHandle Pinned;
	FName Take, Mask;
	double Seconds = 0, Span = 1;
	bool bPlaying = false;
	bool bBlockRecovery = false;
	bool bUseImpactMarker = true;
	const FEAnimTake* ImpactSource(double& OutTime) const;
	// Editor-only, fixed-step Chaos samples. Retain transforms and the actual
	// recipient's speeds, never the temporary world or its rigid bodies.
	struct FImpactFrame
	{
		TArray<FTransform> Bones;
		TOptional<FVector2D> Speed;
	};
	struct FImpactSequence
	{
		static constexpr int32 Rate = 60;
		double Hit = .4, Sweep = 0., End = 0.;
		FName Body, Recipient, StanceTake;
		double StanceTime = 0.;
		float Strength = 0.f;
		bool bFull = false, bBlocked = false;
		TArray<FImpactFrame> Frames;
		int32 Sample(double Time) const
		{
			return FMath::Clamp(FMath::RoundToInt((Time-Hit)*Rate),0,Frames.Num()-1);
		}
	};
	TSharedPtr<FImpactSequence> ImpactSequence;
	bool HasImpactSequence() const
	{
		return bInspectBodies && !Pinned.IsSet() && !Fall && ImpactSequence && !ImpactSequence->Frames.IsEmpty();
	}
	void RecordImpact(FName Selected, float Strength, bool bFull);

	TSharedPtr<struct FEAnimPreviewFall> Fall;
	class UEAnimPhysics* LocalPhysics() const;
	double LocalPhysicsSeconds() const;
	bool RecoveryBlocked() const;
	bool StartImpact(FName Selected,float NewtonSeconds,bool bFull);
	void EndFall();
	void StepFall(double Delta);
	bool bPageMiss = false;
	uint64 Serial = 0;
	FString Status;
	FString Report;

	bool Compile(UObject* Asset, FName SelectedTake);
	void Step(double Delta);
	void Scrub(double Time);
	double SourceTime(FName Clip) const;
	void Evaluate();
	void PinNext();
	void Unpin();
	void ToggleTrace();
	void StopTrace();
	FString Passes() const;
	FString Ownership(const FEAnimPlayback* Runtime) const;
	void Probe(FName Id, bool bBlocked);
	void Compare(bool bExport);
	void Issue(FName Name, TOptional<float> Value = {}, FName Head = NAME_None);
	void ResetCommands();
	void ReplayStep(FEAnimPlayback& Runtime, int32& Next, double From, double To) const;
	void NetworkTrial();
	void Profile(const UEAnimQualityProfile& Limits);
	void SimulateProviders();
	bool BuildRoleFrames(TArray<struct FEAnimSurfaceFrame>& Frames) const;
	static UEAnimPart* WithoutAttachment(UEAnimPart& Part, FName Section);
	FVector Goal(const FEAnimConstraint& Constraint) const;
	FString Describe() const;
};

namespace EAnimEditor
{
	UEAnimPart* VisibleGeometry(const FEAnimPreview& Preview,FName Slot,UEAnimPart& Part);
	UEAnimPart* MakeMaskPreview(UEAnimPart& Source,TConstArrayView<float> Mask,UMaterialInterface* Material);
	TSharedRef<SWidget> MakeViewport(TSharedRef<FEAnimPreview> Preview);
	TSharedRef<SWidget> MakeTimeline(UObject* Asset, TSharedRef<FEAnimPreview> Preview, TFunction<void(FName)> OnCommit);
}
