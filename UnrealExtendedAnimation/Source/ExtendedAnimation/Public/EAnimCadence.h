// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EAnimPlayback.h"

/** Offline qualification of a visual loop. Distances are measured in rig space.
 * The maximum displacement of any vertex bounds orthographic silhouette movement. */
struct EXTENDEDANIMATION_API FEAnimVisualError
{
	double PeakPx=0, FootCm=0, AgeSeconds=0;
	int32 Samples=0;
	bool Measure(const UEAnimPart& Part,const FEAnimTake& Take,double Exact,double Displayed,
		double Rate,double PixelsPerCm,FName Foot);
	bool Fits(const UEAnimQualityProfile& Quality) const;
};

/** One fixed-quality visual stream. The owner advances its gameplay clock
 * independently. A missing visual update never postpones a cue or query. */
struct EXTENDEDANIMATION_API FEAnimDemand
{
	uint64 Id = 0;
	const FEAnimPlayback* Playback = nullptr;
	double LastPoseTime = -1;
	double MaxAge = 0;
	double PhaseQuantum = 0;
	int32 Period = 1;
	bool bVisible = false;
	bool bCaster = false;
	bool bSameStep = false;
	bool bPaired = false;
	bool bContact = false;
	bool bChanged = false;
	bool bSteering = false;
	bool bApprovedLoop = false;
	bool bSpeedChanged=false;
	bool bNewAction=false;
	/** Cohort clock in source seconds. Advance with the world for moving phase groups. */
	double PhaseOrigin=0;
	FName PreviousState;
	double PreviousRate=-1;
	/** Optional measured qualification for this loop, cadence and distance tier. */
	const FEAnimVisualError* Error=nullptr;
	const UEAnimQualityProfile* Quality=nullptr;
};

struct EXTENDEDANIMATION_API FEAnimDue
{
	uint64 Id = 0;
	double WakeAfter = 0;
	double SampleAt = 0;
	double Age = 0;
	bool bDecision = false;
	bool bPose = false;
	bool bRequired = false;
	bool bGroupedPhase = false;
	FName Detached;
	double PhaseLag=0;
};

struct EXTENDEDANIMATION_API FEAnimCadence
{
	static bool Schedule(TConstArrayView<FEAnimDemand> Requests, uint64 Frame,
		double Now, double UntilNextFrame, int32 MaxPromotions, TArray<FEAnimDue>& Out);
};
