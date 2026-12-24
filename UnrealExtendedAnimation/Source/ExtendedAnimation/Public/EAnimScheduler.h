// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EAnimBudget.h"
#include "Rendering/EAnimSurfaceComponent.h"

class UEAnimQualityProfile;

/** Measurements cover a complete cell at fixed quality, including packing and all passes.
 * Revision is assigned by the host for a specific device, RHI, shader, rig, workload and pass set.
 * Leave it unset for the uncalibrated direct path. */
struct EXTENDEDANIMATION_API FEAnimMeasurements
{
	FString Revision;
	int32 Population = 0;
	FEAnimCandidate Direct;
	FEAnimCandidate Shared;
	double Noise = 0.05;
	int32 Confirmations = 3;
	/** Use repeated complete samples from a single frozen quality and workload. */
	bool Calibrate(const FString& DeviceWorkload,int32 Count,TConstArrayView<FEAnimCost> ForcedDirect,
		TConstArrayView<FEAnimCost> ForcedShared);
};

/** A group of compatible instances. Baseline is a separately qualified conservative direct reservation. */
struct EXTENDEDANIMATION_API FEAnimCell
{
	FEAnimMeasurements Profile;
	FString Revision;
	int32 Count=0;
	TOptional<FEAnimCandidate> Baseline;
	bool bPrivate=false;
};

struct EXTENDEDANIMATION_API FEAnimPlan
{
	bool bShared = false;
	bool bMeasured = false;
	bool bFeasible = true;
	bool bPredictedShared = false;
	FEAnimDecision Decision;
	FName Reason;
};

/** One controller per render cell. Selection never owns time, pose history or events. */
class EXTENDEDANIMATION_API FEAnimScheduler
{
public:
	SIZE_T GetAllocatedSize() const { return Revision.GetAllocatedSize() + FrozenTolerance.GetAllocatedSize(); }
	/** Dispatch only complete results. A partial search may return a feasible complete plan. */
	static FEAnimDecision SelectCells(TConstArrayView<FEAnimCell> Cells,const UEAnimQualityProfile& Quality,int32 Probes);
	FEAnimPlan Select(const FEAnimMeasurements& Measurements, const FString& CurrentRevision,
		int32 Population, const UEAnimQualityProfile& Quality, bool bObserve = false);
	bool Submit(UEAnimSurfaceComponent& Surface, const TArray<FEAnimSurfaceFrame>& Frames,
		const FEAnimMeasurements& Measurements, const FString& CurrentRevision,
		const UEAnimQualityProfile& Quality, FEAnimPlan& Plan, FString& Error, bool bObserve = false);
private:
	FString Revision;
	int32 Count = 0;
	int32 Streak = 0;
	bool bSharing = false;
	FEAnimCost FrozenCost;
	TArray<double> FrozenTolerance;
};
