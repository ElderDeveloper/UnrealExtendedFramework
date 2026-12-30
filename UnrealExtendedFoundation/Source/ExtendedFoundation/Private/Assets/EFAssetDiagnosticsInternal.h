// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Assets/EFAssetDiagnostics.h"
#include "Engine/StreamableManager.h"

namespace EFAssetLoadingPrivate
{
	/** Dispatch for tracked and legacy callers, without counting tracked groups as legacy preloads. */
	TSharedPtr<FStreamableHandle> Submit(TArray<FSoftObjectPath> Paths, TFunction<void()> OnLoaded, TAsyncLoadPriority Priority);
#if !UE_BUILD_SHIPPING
	bool Observed();
	void Emit(const UGameInstance* Game, FEFAssetLoadEvent Event);
#endif
}
