// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Assets/EFAssetDiagnostics.h"
#include "Engine/StreamableManager.h"

class UEFAssetLoadSubsystem;

namespace EFAssetLoadingPrivate
{
	/** Dispatch for tracked and legacy callers, without counting tracked groups as legacy preloads. */
	TSharedPtr<FStreamableHandle> Submit(TArray<FSoftObjectPath> Paths, TFunction<void()> OnLoaded, TAsyncLoadPriority Priority);
#if !UE_BUILD_SHIPPING
	bool Observed();
	void Stamp(FEFAssetLoadEvent& Event);
	void Emit(const UEFAssetLoadSubsystem* Loader, FEFAssetLoadEvent Event);
#endif
}

#if !UE_BUILD_SHIPPING
namespace EFAssetMetricsPrivate
{
	void Start();
	void Stop();
	bool Enabled();
	void Record(const UEFAssetLoadSubsystem* Loader, const FEFAssetLoadEvent& Event);
	void QueueDepth(FGuid Session, int32 Waiting);
	void AppendStatus(FGuid Session, TMap<FString, FString>& Details);
	void Forget(FGuid Session);
#if WITH_DEV_AUTOMATION_TESTS
	bool& TestEnabled();
#endif
}
#endif
