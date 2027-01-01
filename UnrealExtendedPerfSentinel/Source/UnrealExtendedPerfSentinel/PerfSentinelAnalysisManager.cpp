// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "PerfSentinelAnalysisManager.h"

#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "PerfSentinelTraceController.h"
#include "EFFoundationVersion.h"
#if !UE_BUILD_SHIPPING && EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFGameplayTrace.h"
#endif

FPerfSentinelAnalysisManager::~FPerfSentinelAnalysisManager()
{
	Shutdown();
}

bool FPerfSentinelAnalysisManager::StartAnalysis(const FPerfSentinelAnalysisRequest& Request, FString& OutError)
{
	if (IsRunning())
	{
		OutError = TEXT("A PerfSentinel analysis job is already running.");
		return false;
	}

	State = EPerfSentinelAnalysisState::Running;
	LastResult = FPerfSentinelProcessResult();
	LastError.Reset();
	CancellationToken = MakeShared<FPerfSentinelCancellationToken, ESPMode::ThreadSafe>();

	const TWeakPtr<FPerfSentinelAnalysisManager> WeakSelf = AsShared();
	const TSharedPtr<FPerfSentinelCancellationToken, ESPMode::ThreadSafe> Token = CancellationToken;
	WorkerFuture = Async(EAsyncExecution::ThreadPool, [WeakSelf, Token, Request]()
	{
		FPerfSentinelPythonRunner Runner;
		FPerfSentinelProcessResult Result;
		FString Error;
		const bool bSucceeded = Runner.RunAnalysis(Request, Result, Error, Token.Get());
		AsyncTask(ENamedThreads::GameThread, [WeakSelf, bSucceeded, Result = MoveTemp(Result), Error = MoveTemp(Error)]() mutable
		{
			if (const TSharedPtr<FPerfSentinelAnalysisManager> Pinned = WeakSelf.Pin())
			{
				Pinned->CompleteOnGameThread(bSucceeded, MoveTemp(Result), MoveTemp(Error));
			}
		});
	});

	UE_LOG(LogPerfSentinel, Log, TEXT("AnalysisManager: Started asynchronous analysis for %s"), *Request.InputTracePath);
	return true;
}

void FPerfSentinelAnalysisManager::CancelAnalysis()
{
	if (!IsRunning() || !CancellationToken)
	{
		return;
	}
	State = EPerfSentinelAnalysisState::Cancelling;
	CancellationToken->Cancel();
}

void FPerfSentinelAnalysisManager::Shutdown()
{
	CancelAnalysis();
	if (WorkerFuture.IsValid())
	{
		WorkerFuture.Wait();
	}
	CancellationToken.Reset();
}

void FPerfSentinelAnalysisManager::CompleteOnGameThread(bool bSucceeded, FPerfSentinelProcessResult Result, FString Error)
{
	if (!IsRunning()) return;
	// Cancellation can arrive after the worker has posted success, before this game-thread callback.
	const bool bCancelled = State == EPerfSentinelAnalysisState::Cancelling ||
		(CancellationToken && CancellationToken->IsCancelled());
	bSucceeded = bSucceeded && !bCancelled;
	Result.bCancelled = bCancelled;
	// A completion listener may immediately start the next job and reset the manager.
	// Keep the completed values stable for the rest of the synchronous listeners.
	LastResult = Result;
	LastError = Error;
	State = bSucceeded
		? EPerfSentinelAnalysisState::Succeeded
		: (bCancelled ? EPerfSentinelAnalysisState::Cancelled : EPerfSentinelAnalysisState::Failed);
	CancellationToken.Reset();
	if (bSucceeded)
	{
		UE_LOG(LogPerfSentinel, Log, TEXT("AnalysisManager: Analysis succeeded with %d generated artifact(s)."), LastResult.GeneratedFiles.Num());
	}
	else if (bCancelled)
	{
		UE_LOG(LogPerfSentinel, Log, TEXT("AnalysisManager: Analysis cancelled."));
	}
	else
	{
		UE_LOG(LogPerfSentinel, Error, TEXT("AnalysisManager: Analysis failed: %s"), *LastError);
	}
#if !UE_BUILD_SHIPPING && EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFGameplayTrace::RecordLocal(EFGameplayTrace::ELocalScope::Process, TEXT("UnrealExtendedPerfSentinel"),
		TEXT("PerfSentinel.Analysis"), bCancelled ? EEFTraceOutcome::Skipped :
		bSucceeded ? EEFTraceOutcome::Accepted : EEFTraceOutcome::Rejected);
#endif
	CompletedEvent.Broadcast(bSucceeded, Result, Error);
}

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING && EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPerfSentinelProcessEventsTest, "PerfSentinel.Analysis.ProcessEvents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPerfSentinelProcessEventsTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance First, Second;
	if (!First.Get() || !Second.Get()) return false;
	TArray<FEFGameplayTraceEntry> Rows;
	bool bGameDelivery = false;
	const auto Observer = EFGameplayTrace::OnRecord().AddLambda(
		[&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Entry)
		{
			if (Entry.Origin.OwnerModule != TEXT("UnrealExtendedPerfSentinel")) return;
			bGameDelivery |= Owner != nullptr || Entry.Origin.Scope != TEXT("Process") || !Entry.Playtest.IsEmpty();
			Rows.Add(Entry);
		});
	ON_SCOPE_EXIT { EFGameplayTrace::OnRecord().Remove(Observer); };
	EFGameplayTrace::FScope DuringGameplay(EFGameplayTrace::Capture(First.Get()));
	FPerfSentinelTraceController::RecordCapture(true, true);
	FPerfSentinelTraceController::RecordCapture(false, false);
	const auto Manager = MakeShared<FPerfSentinelAnalysisManager>();
	Manager->State = EPerfSentinelAnalysisState::Running;
	Manager->CancellationToken = MakeShared<FPerfSentinelCancellationToken, ESPMode::ThreadSafe>();
	Manager->CancelAnalysis();
	int32 Completions = 0;
	Manager->OnCompleted().AddLambda([&](bool bOk, const FPerfSentinelProcessResult& Result, const FString&)
	{
		++Completions;
		TestTrue(TEXT("Cancellation survives the local callback"), !bOk && Result.bCancelled &&
			!Result.Succeeded() && Result.ExitCode == 0);
	});
	FPerfSentinelProcessResult Queued;
	Queued.ExitCode = 0;
	Manager->CompleteOnGameThread(true, Queued, TEXT("private-test-path"));
	Manager->CompleteOnGameThread(true, Queued, TEXT("duplicate"));
	TestTrue(TEXT("Queued success cannot win after cancellation"), Completions == 1 &&
		!Manager->GetLastResult().Succeeded() && Manager->GetState() == EPerfSentinelAnalysisState::Cancelled);
	TestFalse(TEXT("Process observations never target either game"), bGameDelivery);
	TestTrue(TEXT("One start, failed output and cancelled analysis"), Rows.Num() == 3 &&
		Rows[0].Outcome == EEFTraceOutcome::Accepted && Rows[1].Outcome == EEFTraceOutcome::Rejected &&
		Rows[2].Outcome == EEFTraceOutcome::Skipped && Rows[2].Origin.ChainId != EFGameplayTrace::CurrentId());
	TestFalse(TEXT("No analyzer details"), EFGameplayTrace::ToJson(Rows, 0).Contains(TEXT("private-test-path")));
	return true;
}
#endif
