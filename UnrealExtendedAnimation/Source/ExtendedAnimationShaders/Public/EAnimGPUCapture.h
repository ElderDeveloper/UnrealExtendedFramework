// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING
// One explicitly requested capture per process. The RHI clock and frame boundary
// are retained independently from game ticks. Pass durations may overlap.
namespace EAnimGPUCapture
{
	struct FSample
	{
		uint32 Queue = 0;
		uint32 Frame = 0;
		FString Name;
		uint64 Begin = 0, End = 0, Submitted = 0;
	};

	EXTENDEDANIMATIONSHADERS_API void Start();
	EXTENDEDANIMATIONSHADERS_API bool Stop(TArray<FSample>& Samples);
}
#endif
