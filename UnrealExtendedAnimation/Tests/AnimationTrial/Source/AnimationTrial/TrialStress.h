// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EAnimPlayback.h"
#include "Motion/EAnimPages.h"
#include "Rendering/EAnimSurfaceComponent.h"

/** Shared phase clocks, with an independent membership record for each slot. */
struct FTrialStress
{
	bool Begin(UEAnimMotionBank& Source,UEAnimPart& Mesh,bool bCold,FString& Error);
	bool ReadyForTake(UEAnimSurfaceComponent& Surface);
	bool Before(int32 Frame,const TArray<FEAnimSurfaceFrame>& Batch,UEAnimSurfaceComponent& Surface,FString& Error);
	bool After(int32 Frame,UEAnimSurfaceComponent& Surface,uint64 ControllerBytes);
	void Retire(int32 Frame,UEAnimSurfaceComponent& Surface,const FString& Folder);
	bool Save(const FString& Folder) const;

private:
	struct FClock
	{
		FEAnimPlayback Player;
		double Offset = 0;
		int32 Count = 0;
		uint32 Members = 0;
	};
	TStrongObjectPtr<UEAnimMotionProgram> Program;
	TStrongObjectPtr<UEAnimPageSet> Manifest;
	TStrongObjectPtr<UEAnimPart> Part;
	TArray<TUniquePtr<FClock>> Phases;
	FEAnimPlayback Survivors, Cancelled;
	TBitArray<> Attacking;
	int32 Admitted = 0, Interruptions = 0, Contacts = 0, Steps = 0;
	bool bColdFallback = false, bRestored = false;
	void Collect(int32 Frame,UEAnimSurfaceComponent& Surface);
	uint64 LastPass = 0, VerifiedRevision = 0;
	int32 Verified = 0, BadStamps = 0;
	TSet<uint64> Drawn, Matched;
	double PreparationStarted = 0;
	int32 PreparationTicks = 0, PreparationViews = 0;
	bool bPrimeViews = false;
	uint32 EventHash = 24017;
	FString Trace, Passes;

	void BeginStorage();
	void SampleStorage(int32 Frame, const UEAnimSurfaceComponent& Surface);
	bool SaveStorage(const FString& Folder,const UEAnimSurfaceComponent& Surface) const;
	FString StorageTrace;
	uint64 AssetBytes=0, AllPageBytes=0, InputBytes=0, SelectorBytes=0;
	uint64 PeakCPU=0, PeakReserved=0;
	int32 StorageSamples=0;
};
