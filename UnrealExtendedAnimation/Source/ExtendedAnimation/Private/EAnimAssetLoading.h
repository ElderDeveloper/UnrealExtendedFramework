// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"

namespace EAnimAssetLoading
{
	/** Returns a cancellation function. The consumer copies or retains its data during delivery. */
	TFunction<void()> Request(UObject* Owner, FName Group, UClass* Type, TArray<FSoftObjectPath> Paths,
		TFunction<void()> Complete, int64 BytesPerAsset = -1);
}
