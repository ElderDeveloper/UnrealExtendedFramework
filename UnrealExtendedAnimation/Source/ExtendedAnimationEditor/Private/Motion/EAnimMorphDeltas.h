// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Animation/MorphTarget.h"
#include "Misc/EngineVersionComparison.h"

namespace EAnim
{
	// The morph target owns the returned data on every engine version.
	inline TConstArrayView<FMorphTargetDelta> MorphDeltas(const UMorphTarget& Morph, int32 LOD)
	{
#if UE_VERSION_OLDER_THAN(5, 7, 0)
		int32 Count = 0;
		const FMorphTargetDelta* Data = Morph.GetMorphTargetDelta(LOD, Count);
		return Data ? TConstArrayView<FMorphTargetDelta>(Data, Count) : TConstArrayView<FMorphTargetDelta>();
#else
		return Morph.GetMorphTargetDeltas(LOD);
#endif
	}
}
