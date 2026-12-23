// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#if !UE_SERVER
#include "EAnimRender.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "Motion/EAnimPages.h"

struct FEAnimPageResources;

/** Each component owns its current lease. Cells sharing a bank in a world reuse uploads. */
class FEAnimSurfaceStream
{
public:
	~FEAnimSurfaceStream();
	bool Open(UWorld* World, UEAnimPageSet* Pages, int64 Budget, FString& Error);
	bool Prepare(TConstArrayView<FEAnimSurfaceFrame> Inputs, EAnimRender::FFrame& Frame, FString& Error);
	int32 Resident() const;
	FEAnimPageStats Stats() const;
	SIZE_T MetadataBytes() const;
	bool Drain(TConstArrayView<FEAnimSurfaceFrame> Inputs, EAnimRender::FFrame& Frame, FString& Error);

private:
	TSharedPtr<FEAnimPageResources> Resources;
	TWeakObjectPtr<UEAnimMotionBank> BoundBank;
	TMap<FName, FString> Revisions;
	uint64 WaitingLease = 0;
};
#endif
