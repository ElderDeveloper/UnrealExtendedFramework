// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EAnimScheduler.h"
#include "EAnimProgram.h"
#include "UObject/StrongObjectPtr.h"

struct FTrialSelector
{
	bool Step(int32 Frame,UEAnimSurfaceComponent& Surface,const TArray<FEAnimSurfaceFrame>& Frames,FString& Error,bool bForcedMiss=false);
	bool Save(const FString& Folder) const;
	// The caller owns the sample logs. Only retain the selector's working state here.
	SIZE_T StorageBytes() const
	{
		return sizeof(*this) + Current.GetAllocatedSize() + Next.GetAllocatedSize() + Selector.GetAllocatedSize() +
			Profile.Revision.GetAllocatedSize() + Direct.GetAllocatedSize() + Shared.GetAllocatedSize() +
			Case.GetAllocatedSize() + Revision.GetAllocatedSize() + (Quality.IsValid() ? sizeof(UEAnimQualityProfile) : 0);
	}
private:
	struct FLayout
	{
		FName Base, Overlay, Morph, Garment;
		int32 Actor, PhaseClass, OverlayClass, Mask, Contact, PrivatePose, Vertices, LOD;
		bool bAdditive, bReset;
		bool operator==(const FLayout&) const = default;
	};
	TStrongObjectPtr<UEAnimQualityProfile> Quality;
	TArray<FLayout> Current, Next;
	FEAnimScheduler Selector;
	FEAnimMeasurements Profile;
	TArray<FEAnimCost> Direct, Shared;
	FString Case, Revision;
	int32 Epoch=0, Age=0, Rows=0, Auto=0, Observed=0, SharedFrames=0, Deficits=0;
	uint64 LastPass=0;
	bool bMiss=false;
	FString CSV=TEXT("case,frame,engine_frame,epoch,age,stage,reason,miss,measured,predicted_shared,shared,feasible,limit,margin,confirmations,n_direct,n_shared,pred_gt_ms,pred_rt_ms,pred_gpu_ms,direct_gt_ms,direct_rt_ms,direct_gpu_ms,shared_gt_ms,shared_rt_ms,shared_gpu_ms,gt_ms,rt_ms,gpu_ms,select_ms,submit_ms,pack_ms,poses,private_poses,upload_B,palette_B,pool_B,reservation_B,reused,fallback,revision\n");
	FString PassCSV=TEXT("case,observed_frame,serial,engine_epoch,revision,view,shader,capture,poses,instances,triangles,upload_B,surface_B,working_B,verified\n");
};
