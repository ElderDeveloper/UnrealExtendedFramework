// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING
class UGameInstance;

struct FEFAssetRowInfo
{
	FString Path, Expected, Actual, Code;
	bool bRequired = true;
	bool bClassReference = false;
};

/** Detached values only. The service never stores a history or loads assets to inspect them. */
struct FEFAssetLoadEvent
{
	static constexpr int32 MaxRows = 64;
	FGuid Session;
	int64 RequestId = 0, LeaseId = 0, TransitionId = 0;
	int32 Priority = 0, Attempt = 0, Step = 0, TotalItems = 0;
	FString Stage, Group, World, Owner, Scope, Playtest, Code, Time, NetMode;
	double DurationMs = 0;
	double QueueMs = -1; // Negative means no queue was used.
	TArray<FEFAssetRowInfo> Items;

	/** Capture identity at emission. Session above is the game instance, never the recording. */
	FString BuildId, RunId, CaptureSessionId;
	uint32 ProcessId = 0;
	double PlatformSeconds = -1, CaptureElapsedSeconds = -1;
};

/** Fixed-name, path-free measurements. Durations and counters sum, gauges hold the last sample. */
struct FEFAssetMetric
{
	FName Unit, Aggregation;
	double Value = 0;
	int64 Samples = 0;
};

namespace EFAssets
{
	/** Game-thread observers only. Never issue commands from an observer. Null owner means process scope. */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAssetEvent, const UGameInstance*, const FEFAssetLoadEvent&);
	EXTENDEDFOUNDATION_API FOnAssetEvent& OnAssetEvent();
	EXTENDEDFOUNDATION_API FString ToJson(const TArray<FEFAssetLoadEvent>& Events, int32 Dropped);
	EXTENDEDFOUNDATION_API TArray<FEFAssetLoadEvent> GetLiveAssets();

	/** Game-thread capture context. Clearing a superseded capture cannot clear the current one. */
	EXTENDEDFOUNDATION_API void BeginTraceContext(const FString& BuildId, const FString& RunId,
		const FString& CaptureSessionId, double StartedPlatformSeconds);
	EXTENDEDFOUNDATION_API void EndTraceContext(const FString& CaptureSessionId);

	/** Game-thread observation only. Never issue commands here. An invalid session means process scope. */
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnAssetMetric, const FGuid&, FName, const FEFAssetMetric&);
	EXTENDEDFOUNDATION_API FOnAssetMetric& OnAssetMetric();
	/** Game-thread snapshot. Session totals are discarded on subsystem shutdown. */
	EXTENDEDFOUNDATION_API TMap<FName, FEFAssetMetric> GetMetrics(FGuid Session = FGuid());
}
#endif
