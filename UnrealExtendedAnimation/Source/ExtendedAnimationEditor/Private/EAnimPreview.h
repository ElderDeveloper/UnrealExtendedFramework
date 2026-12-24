// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EAnimSubsystem.h"
#include "EAnimProviders.h"

class SWidget;

// A compiled preview owns a snapshot so a broken edit can never invalidate a live track.
struct FEAnimPreview
{
	~FEAnimPreview();
	TStrongObjectPtr<UEAnimRigBinding> Rig;
	TStrongObjectPtr<UEAnimMotionBank> Bank;
	TStrongObjectPtr<UEAnimMotionProgram> Program;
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
	bool bShowRoles = false;
	TSet<FName> Omitted;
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
	bool bPageMiss = false;
	uint64 Serial = 0;
	FString Status;
	FString Report;

	bool Compile(UObject* Asset, FName SelectedTake);
	void Step(double Delta);
	void Scrub(double Time);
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
	TSharedRef<SWidget> MakeViewport(TSharedRef<FEAnimPreview> Preview);
	TSharedRef<SWidget> MakeTimeline(UObject* Asset, TSharedRef<FEAnimPreview> Preview, TFunction<void(FName)> OnCommit);
}
