// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Analytics/EFAnalyticsTypes.h"
#include "EAStudioSettings.h"
#include "Result/EFResult.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "EAStudioSubsystem.generated.h"

class UEFAnalyticsSubsystem;
class FEALocalSink;

USTRUCT(BlueprintType)
struct EXTENDEDANALYTICS_API FEARecordingStatus
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Recording")
    FGuid CaptureId;
    UPROPERTY(BlueprintReadOnly, Category="Recording")
    FString Phase = TEXT("Inactive");
    UPROPERTY(BlueprintReadOnly, Category="Recording")
    FString Error;
    UPROPERTY(BlueprintReadOnly, Category="Recording")
    int64 Recorded = 0;
    UPROPERTY(BlueprintReadOnly, Category="Recording")
    int64 Dropped = 0;
    UPROPERTY(BlueprintReadOnly, Category="Recording")
    int32 Queued = 0;
    UPROPERTY(BlueprintReadOnly, Category="Recording")
    int64 LastFlushUnix = 0;
    UPROPERTY(BlueprintReadOnly, Category="Recording")
    int32 PendingErasures = 0;
    UPROPERTY(BlueprintReadOnly, Category="Recording")
    TArray<FGuid> FailedErasures;
};

/** Opaque, local handle. Copies refer to the same attempt. */
USTRUCT(BlueprintType)
struct EXTENDEDANALYTICS_API FEAStudioAttempt
{
    GENERATED_BODY()

private:
    friend class UEAStudioSubsystem;
    UPROPERTY(Transient, NotReplicated)
    FGuid Scope;
    UPROPERTY(Transient, NotReplicated)
    FGuid Key;
};

/**
 * Explicit game-thread instrumentation. A successful submission means Foundation received
 * the event. Its configured sinks may include remote destinations. Never pass player data.
 */
UCLASS()
class EXTENDEDANALYTICS_API UEAStudioSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Explicit host grant for the current account. Renew after foregrounding. Empty matches anonymous events only. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio")
    FGuid StartLocalRecording(const FString& ExpectedUserId);

    /** Same grant as StartLocalRecording with a Foundation result. OutCaptureId is invalid on failure. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio")
    FEFResult TryStartLocalRecording(const FString& ExpectedUserId, FGuid& OutCaptureId);

    /** Asynchronously seal events already delivered by Foundation. Never flushes other sinks. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio")
    void StopLocalRecording();

    /** Invalidate permission now and request deletion of active or still-closing journals. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio")
    void RevokeLocalRecording();

    /** Request managed journal deletion in this project. Refresh Studio to reconcile derived data. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio")
    bool EraseLocalCapture(FGuid CaptureId);

    UFUNCTION(BlueprintPure, Category="Extended Framework|Analytics Studio")
    FEARecordingStatus GetRecordingStatus() const;

    /** Review before authorizing. SDK state outside Foundation is unknown. */
    UFUNCTION(BlueprintPure, Category="Extended Framework|Analytics Studio")
    FString GetDestinationSummary() const;

    /** Resolved ownership at game instance creation. Only Helper can submit through the Studio helpers. */
    UFUNCTION(BlueprintPure, Category="Extended Framework|Analytics Studio")
    EEAStudioActionOwner GetActionOwner(const FString& ActionKey) const;

    /** Start a fresh scope after the host approves this account. Requires granted Foundation consent. */
    bool BeginInstrumentation();
    /** Call before logout, changing Foundation user ID, or losing host permission. No event is emitted. */
    void EndInstrumentation();

    FEAStudioAttempt StartAttempt(const FString& Level);
    bool IsAttemptActive(const FEAStudioAttempt& Attempt) const;
    bool CompleteAttempt(const FEAStudioAttempt& Attempt, int32 Score);
    bool FailAttempt(const FEAStudioAttempt& Attempt, const FString& Reason, int32 Score);
    bool AbandonAttempt(const FEAStudioAttempt& Attempt);

    bool RecordResourceSource(const FString& Currency, int64 Amount, const FString& Reason);
    bool RecordResourceSink(const FString& Currency, int64 Amount, const FString& Reason);
    bool RecordDesignEvent(const FString& Category, const FString& Action, int64 Value, const FString& Unit);

private:
    struct FOpenAttempt
    {
        FString Level;
        double Started;
    };

    UFUNCTION()
    void OnConsentChanged(EEFAnalyticsConsent Consent);
    bool CanSubmit() const;
    void InitializeActionOwners();
    bool OwnsAction(const TCHAR* Kind, const FString& Subject, const FString* Detail = nullptr) const;
    TArray<FEAStudioActionMapping> ActionOwners;
    FString OwnershipSummary;
    bool bInvalidActionKeys = false;
    bool bOwnershipWarning = false;
    bool RequireScope();
    bool Finish(const FEAStudioAttempt& Attempt, int32 Score, const FString* FailureReason);
    bool Resource(const TCHAR* Name, const FString& Currency, int64 Amount, const FString& Reason);
    void Submit(const TCHAR* Name, const TMap<FString, FString>& Fields);

    void InitializeRecording();
    void DeinitializeRecording();
    friend class FEAStudioRecordingTest;
    void HandleRecordingBackground();
    void HandleRecordingForeground();
    bool bRecordingSuspended = false;
    bool TickRecording(float DeltaSeconds);
    TSharedPtr<FEALocalSink> LocalSink;
    FTSTicker::FDelegateHandle RecordingTicker;
    FDelegateHandle CaptureInvalidatedHandle;
    FDelegateHandle BackgroundHandle;
    FDelegateHandle ForegroundHandle;
    int32 RecordingStatusHandle = 0;

    TWeakObjectPtr<UEFAnalyticsSubsystem> Stream;
    TMap<FGuid, FOpenAttempt> Attempts;
    FGuid Scope;
    bool bForwarding = false;
};
