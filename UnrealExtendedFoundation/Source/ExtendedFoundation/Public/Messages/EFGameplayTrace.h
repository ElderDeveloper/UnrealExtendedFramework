// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

class UGameInstance;

/** A delivery, a decision and a real state change are different observations. */
enum class EEFTraceOutcome : uint8 { Info, Accepted, Changed, Skipped, Duplicate, Rejected };

/** A chain may contain multiple nested publications. Publication numbers are local to one game. */
struct FEFGameplayTraceOrigin
{
	uint64 ChainId = 0;
	int64 PublicationId = 0;
	int64 ParentPublicationId = 0;
	int32 Delivered = INDEX_NONE;
	// Empty continuations must stay allocation-free when tracing is disabled.
	FString Scope;
	FString Instance;
	FString Player;
	FString Channel;
	FString OwnerModule;
	FString PublisherClass;
	FString PayloadType;
};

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
	/** Optional asynchronous operation within a chain. Time measured on the submitting process. */
	uint64 Operation = 0;
	double ElapsedMs = -1.;
	FEFGameplayTraceOrigin Origin;
};

/** Game-thread only. Observe locally, never send messages or issue game commands from a listener. */
namespace EFGameplayTrace
{
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnRecord, const UGameInstance*, const FEFGameplayTraceEntry&);
	EXTENDEDFOUNDATION_API FOnRecord& OnRecord();
	EXTENDEDFOUNDATION_API bool IsEnabled();
	/** A new observation independent of the current dispatch, or zero without observers. */
	EXTENDEDFOUNDATION_API uint64 NewId();
	/** Active dispatch or scoped continuation on this thread. Never an RPC or request key. */
	EXTENDEDFOUNDATION_API uint64 CurrentId();
	EXTENDEDFOUNDATION_API void Record(const UObject* Context, uint64 TraceId, const TCHAR* Stage,
		EEFTraceOutcome Outcome, const FString& Detail, const UObject* Source = nullptr, const UObject* Asset = nullptr);
	/** Local observations have no game, message delivery or inherited playtest. Pass constant labels only. */
	enum class ELocalScope : uint8 { Editor, Process };
	EXTENDEDFOUNDATION_API void RecordLocal(ELocalScope Scope, const TCHAR* Module, const TCHAR* Stage, EEFTraceOutcome Outcome);

	/** Capture at submission. Copy into the callback, never retain actors or the game instance. */
	struct EXTENDEDFOUNDATION_API FContinuation
	{
		uint64 Id = 0;
		uint64 Operation = 0;
		double Started = 0.;
		TWeakObjectPtr<const UGameInstance> Game;
		FString Playtest;
		int32 Attempt = 0;
		int32 Step = 0;

		/** Detached names survive travel without extending the life of the submitting world. */
		FString World;
		FString NetMode;
		FEFGameplayTraceOrigin Origin;

		void Emit(const TCHAR* Stage, EEFTraceOutcome Outcome, const FString& Detail, const UObject* Source = nullptr) const;
	};

	/** Inherit only within the same game. A native caller without context must already be in a dispatch. */
	EXTENDEDFOUNDATION_API FContinuation Capture(const UObject* Context = nullptr, uint64 ExplicitId = 0);

	/** Restore the submitting chain for downstream work started by an asynchronous completion. */
	class EXTENDEDFOUNDATION_API FScope
	{
	public:
		explicit FScope(const FContinuation& Origin);
		~FScope();
		FScope(const FScope&) = delete;
		FScope& operator=(const FScope&) = delete;
	private:
		FContinuation Previous;
	};

	EXTENDEDFOUNDATION_API void SetPlaytest(const UGameInstance* Owner, const FString& RunId, int32 Attempt, int32 Step);
	/** Read only the run attached to this instance, even when gameplay capture is disabled. */
	EXTENDEDFOUNDATION_API void GetPlaytest(const UGameInstance* Owner, FString& RunId, int32& Attempt, int32& Step);
	EXTENDEDFOUNDATION_API void ClearPlaytest(const UGameInstance* Owner);
	EXTENDEDFOUNDATION_API const TCHAR* Label(EEFTraceOutcome Outcome);
	EXTENDEDFOUNDATION_API FString ToJson(const TArray<FEFGameplayTraceEntry>& Entries, int32 Dropped);
	/** Export the newest rows within both limits and count each omitted row. */
	EXTENDEDFOUNDATION_API FString ToBoundedJson(TArray<FEFGameplayTraceEntry> Entries, int32& Dropped);
	/** Transactional import. Unknown formats, invalid fields or oversized recordings leave output intact. */
	EXTENDEDFOUNDATION_API bool FromJson(const FString& Json, TArray<FEFGameplayTraceEntry>& Entries, int32& Dropped);
	inline constexpr int32 MaxRows = 4096;
	inline constexpr int32 MaxFileBytes = 16 * 1024 * 1024;
}

#endif
