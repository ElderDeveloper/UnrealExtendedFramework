// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "EDbgPlaytest.h"

#if EXTENDED_DEBUG_ENABLED

#include "Assets/EFAssetDiagnostics.h"
#include "Messages/EFGameplayTrace.h"

class UWorld;
class UGameInstance;

struct FEDbgEvent
{
	uint64 Frame = 0;
	int32 Sequence = 0;
	int32 Attempt = 0;
	int32 Step = 0;
	double Ms = 0.0;
	const TCHAR* Role = TEXT("unknown");
	const TCHAR* Kind = TEXT("");
	FString Field;
	TOptional<FEDbgValue> Value;
};

struct FEDbgCheck
{
	FString Id;
	FEDbgValue Expected;
	TOptional<FEDbgValue> Actual;
};

struct FEDbgBlockResult
{
	int32 Step = 0;
	EEDbgOutcome Outcome = EEDbgOutcome::Running;
	TArray<FEDbgCheck> Checks;
};

struct FEDbgAttemptResult
{
	EEDbgOutcome Outcome = EEDbgOutcome::Running;
	bool bCleaned = false;
	FString FirstMismatch;
	TArray<FEDbgBlockResult> Blocks;
};

/** Active run state is discarded immediately after publication. */
struct FEDbgRun
{
	~FEDbgRun();
	void UpdateTraceContext() const;
	void StopTrace();
	void ObserveGameplay(const UGameInstance* Source, const FEFGameplayTraceEntry& Entry);
	void ObserveAsset(const UGameInstance* Source, const FEFAssetLoadEvent& Entry);

	FEDbgScenario Plan;
	FEDbgActionContext Context;
	TWeakObjectPtr<UWorld> World;
	TArray<FEDbgAttemptResult> Attempts;
	TArray<FEDbgEvent> Events;
	// Independent from the test timeline. Gameplay must never evict a test assertion.
	TWeakObjectPtr<UGameInstance> TraceOwner;
	FDelegateHandle TraceHandle;
	uint64 StepTraceId = 0;
	TArray<FEFGameplayTraceEntry> Gameplay;
	static constexpr int32 GameplayCapacity = 1024;
	int32 GameplayDropped = 0;
	bool bTraceRequested = false;
	// A burst of requests must not displace gameplay evidence.
	FDelegateHandle AssetTraceHandle;
	TArray<FEFAssetLoadEvent> AssetEvents;
	static constexpr int32 AssetCapacity = 256;
	int32 AssetDropped = 0;
	bool bAssetTraceRequested = false;
	int32 Sequence = 0;
	double Start = 0.0;
	double Deadline = 0.0;
	double NextPoll = 0.0;
	uint64 Ticket = 0;
	FEDbgDetach Detach;
	TOptional<bool> Ack;
	bool bArrived = false;
	bool bCancel = false;
	bool bUnexpectedMap = false;
	bool bPreparing = false;
	bool bFinish = false;
	EEDbgOutcome FirstFailure = EEDbgOutcome::Passed;

	const FEDbgScenarioStep& Step() const { return Plan.Steps[Context.Step - 1]; }
	static constexpr int32 Capacity = 2048;
	const FEDbgEvent& BySequence(int32 Number) const { return Events[(Number - 1) % Capacity]; }
};

namespace EDbgRun
{
	const TCHAR* OutcomeName(EEDbgOutcome Outcome);
	enum class EFile { Scenario, Recording, Result, GameplayTrace, AssetTrace };
	bool Read(EFile File, const FString& Id, FString& Json, FString& Error);
	bool Publish(EFile File, const FString& Id, const FString& Json, FString& Error);
	bool CanPublish(EFile File, const FString& Id, FString& Error);
	bool WriteResult(const FEDbgRun& Run, FEDbgRunResult& Result);
}

#endif
