// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

class UGameInstance;

/** A delivery, a decision and a real state change are different observations. */
enum class EEFTraceOutcome : uint8 { Info, Accepted, Changed, Skipped, Duplicate, Rejected };

/** Detached snapshots only. A trace must never retain a PIE world, actor or graph. */
struct FEFGameplayTraceEntry
{
	uint64 Id = 0;
	FString Time;
	FString World;
	FString NetMode;
	FString Context;
	FString Stage;
	EEFTraceOutcome Outcome = EEFTraceOutcome::Info;
	FString Detail;
	FString Blueprint;
	FString NativeClass;
	FString Asset;
	FString Playtest;
	int32 Attempt = 0;
	int32 Step = 0;
};

/** Game-thread only. Observe locally, never send messages or issue game commands from a listener. */
namespace EFGameplayTrace
{
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnRecord, const UGameInstance*, const FEFGameplayTraceEntry&);
	EXTENDEDFOUNDATION_API FOnRecord& OnRecord();
	EXTENDEDFOUNDATION_API bool IsEnabled();
	/** A new observation independent of the current dispatch, or zero without observers. */
	EXTENDEDFOUNDATION_API uint64 NewId();
	/** Only valid during synchronous gameplay action delivery. Capture by value for deferred work. */
	EXTENDEDFOUNDATION_API uint64 CurrentId();
	EXTENDEDFOUNDATION_API void Record(const UObject* Context, uint64 TraceId, const TCHAR* Stage,
		EEFTraceOutcome Outcome, const FString& Detail, const UObject* Source = nullptr, const UObject* Asset = nullptr);
	EXTENDEDFOUNDATION_API void SetPlaytest(const UGameInstance* Owner, const FString& RunId, int32 Attempt, int32 Step);
	/** Read only the run attached to this instance, even when gameplay capture is disabled. */
	EXTENDEDFOUNDATION_API void GetPlaytest(const UGameInstance* Owner, FString& RunId, int32& Attempt, int32& Step);
	EXTENDEDFOUNDATION_API void ClearPlaytest(const UGameInstance* Owner);
	EXTENDEDFOUNDATION_API const TCHAR* Label(EEFTraceOutcome Outcome);
	EXTENDEDFOUNDATION_API FString ToJson(const TArray<FEFGameplayTraceEntry>& Entries, int32 Dropped);
	/** Transactional import. Unknown formats, invalid fields or oversized recordings leave output intact. */
	EXTENDEDFOUNDATION_API bool FromJson(const FString& Json, TArray<FEFGameplayTraceEntry>& Entries, int32& Dropped);
	inline constexpr int32 MaxRows = 4096;
	inline constexpr int32 MaxFileBytes = 16 * 1024 * 1024;
}

#endif
