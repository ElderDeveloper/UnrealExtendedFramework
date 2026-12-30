// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Analytics/EFAnalyticsTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EAStudioSubsystem.generated.h"

class UEFAnalyticsSubsystem;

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
    bool RequireScope();
    bool Finish(const FEAStudioAttempt& Attempt, int32 Score, const FString* FailureReason);
    bool Resource(const TCHAR* Name, const FString& Currency, int64 Amount, const FString& Reason);
    void Submit(const TCHAR* Name, const TMap<FString, FString>& Fields);

    TWeakObjectPtr<UEFAnalyticsSubsystem> Stream;
    TMap<FGuid, FOpenAttempt> Attempts;
    FGuid Scope;
    bool bForwarding = false;
};
