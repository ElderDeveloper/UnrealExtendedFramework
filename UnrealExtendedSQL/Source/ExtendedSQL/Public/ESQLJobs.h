// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWatch.h"
#include "ESQLJobs.generated.h"

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLQueueOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString Queue;
	/** Trusted commands have two text parameters named job_id and payload. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString CompleteCommand;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString CancelCommand;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	double CheckpointSeconds = 5.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	double RetrySeconds = 2.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bManualClock = false;
	/** -1 retries forever. Zero archives the first failed completion. Finite limits require sql_failed_jobs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL", meta=(ClampMin="-1"))
	int32 MaxRetries = -1;
	/** One keeps the original fixed delay. Two doubles the delay after each failed retry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL", meta=(ClampMin="1"))
	double RetryMultiplier = 1;
	/** Zero disables the cap. A positive cap must be at least RetrySeconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL", meta=(ClampMin="0"))
	double MaxRetrySeconds = 0;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLJob
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString JobId;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString Payload;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	double Duration = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	double Elapsed = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Attempts = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	double RetryRemainingSeconds = 0;
	/** Populated on failed records. Use this ID for recovery, even if the logical job ID is reused. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString FailureId;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString FailureKind;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FString FailureReason;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int32 SQLiteCode = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FDateTime FailedAtUtc;
};

UENUM(BlueprintType)
enum class EESQLJobEvent : uint8 { Queued, Progress, Completed, Cancelled, Retrying, Rejected, Stopped, Failed, Recovered, Discarded };

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESQLJobPin, EESQLJobEvent, Event, const FESQLJob&, Job, const FEFResult&, Result);

/** One FIFO per (session, queue). Activate again after reopening a save. Cancelling the action stops the clock. */
UCLASS(BlueprintType, meta=(ExposedAsyncProxy="QueueHandle"))
class EXTENDEDSQL_API UESQLJobQueue final : public UESQLWatchAction
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Jobs", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Run SQL Job Queue"))
	static UESQLJobQueue* RunQueue(UObject* WorldContextObject, const FString& ProfileId, const FESQLQueueOptions& Options);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Jobs")
	static FString SQLJobSchema();

	/** Optional companion schema. Keep sql_jobs unchanged and add a queue_id list on this table. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Jobs")
	static FString SQLFailedJobSchema();

	/** A true return means submitted. Wait for Queued before treating the job as saved. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Jobs")
	bool EnqueueSQLJob(const FString& JobId, const FString& Payload, double Duration);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Jobs")
	bool CancelSQLJob(const FString& JobId);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Jobs")
	TArray<FESQLJob> GetSQLJobs() const;

	/** Persisted terminal failures for this queue, oldest first. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Jobs")
	TArray<FESQLJob> GetFailedSQLJobs() const;

	/** Requeue at the tail with a fresh retry budget. RestartClock also reruns the original duration. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Jobs")
	bool RetryFailedSQLJob(const FString& FailureId, bool bRestartClock = false);

	/** Explicitly remove a failed entry without running project commands. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Jobs")
	bool DiscardFailedSQLJob(const FString& FailureId);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Jobs")
	bool AdvanceSQLJobs(double Seconds);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Jobs")
	void PauseSQLJobs(bool bPaused);

	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnJob, EESQLJobEvent, const FESQLJob&, const FEFResult&);
	FOnJob OnJob;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLJobPin OnEvent;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLJobPin OnFailure;

protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;

private:
	void Pump();
	void Listed(TConstArrayView<FESQLDelta> Changes);
	void Advance(double Seconds);
	void Collect(FESQLCommand& Command);
	void Reload();
	void SaveProgress(bool bRetry);
	void FinishJob(FESQLJob Job, int64 Sequence, bool bCancel);
	void ArchiveFailure(FESQLJob Job, int64 Sequence, const FESQLResult& Failure);
	bool ResolveFailure(const FString& FailureId, bool bDiscard, bool bRestartClock);
	void Notify(EESQLJobEvent Event, FESQLJob Job, const FEFResult& Result);
	FString Profile;
	FESQLQueueOptions Settings;
	TWeakPtr<FESQLSession> Session;
	FDelegateHandle Updated, Collecting, Closed;
	FESQLJob Current;
	/** Sequences of every waiting job, oldest first. */
	TArray<int64> Order;
	int64 Head = 0, ListWatch = 0;
	double Stamp = 0, Persisted = 0;
	bool bFailureStore = false;
	bool bBusy = false, bHalted = false, bEdited = false, bSubmitting = false;
};
