// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EAnimSubsystem.h"
#include "Rendering/EAnimSurfaceComponent.h"

struct FEAnimPreview;

// Scoped to one world, handle generation and play. Never infer missing input history from a sampled pose.
struct FEAnimCapture : TSharedFromThis<FEAnimCapture>
{
	struct FSample
	{
		FEAnimStep Step;
		bool bSeek = false;
		FName State;
		double SourceSeconds = 0;
		TArray<FEAnimEvent> Events;
		TSet<FName> Claims, Windows;
		TArray<FEAnimTrack> Tracks;
		FTransform Root;
		TArray<FTransform> Pose;
		TMap<FName,double> Contacts;
		uint64 Frame = 0;
		double Stamp = 0, EvaluateMs = 0, PoseAgeMs = -1;
		bool bSurface = false;
		FEAnimSurfaceStats Surface;
		FEAnimPageStats Pages;
		TArray<FEAnimPassTrace> Passes;

		// Populated only by Replay, alongside the exported fixture.
		FString Difference;
		double DirectMs = 0, SharedMs = 0, AdaptiveMs = 0;
		FName DirectState, AdaptiveState, Decision;
		int32 DirectEvents = 0, AdaptiveEvents = 0, DirectJoints = 0, AdaptiveJoints = 0;
		bool bShared = false, bFeasible = false;
	};
	TWeakObjectPtr<UEAnimSubsystem> World;
	FEAnimToken Token;
	TSharedPtr<FEAnimPreview> Snapshot;
	FName InitialState;
	TMap<FName,float> InitialInputs;
	TArray<FSample> Samples;
	bool bEnded = false;
	int32 FirstMismatch = INDEX_NONE;
	bool bCompared = false;
	int64 PoseBytes = 0;

	bool Begin(UEAnimSubsystem* Subsystem,FEAnimHandle Handle, UEAnimPlaybackComponent* Component = nullptr);
	void Started(FEAnimToken Play,FName State);
	void Step(FEAnimToken Play,const FEAnimStep& Value);
	void Seek(FEAnimToken Play,double Seconds);
	void Replay(bool bExport, FString* Fixture = nullptr);
	FString Status() const;
private:
	TWeakObjectPtr<UEAnimPlaybackComponent> Owner;
	TWeakObjectPtr<UEAnimSurfaceComponent> Surface;
	TMap<uint64,uint64> PacketFrames;
	TArray<FEAnimEvent> EntryEvents;
	int32 PendingDispatch = 0;
	uint64 LastPass = 0, LastPacket = 0;
	double PacketStamp = -1;
	void ObserveSurface();
	void Event(FEAnimToken Play, const FEAnimEvent& Value);
	void Append(const FEAnimStep& Value,bool bSeek);
};
