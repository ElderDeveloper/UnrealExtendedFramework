// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EAStudioSubsystem.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "EAStudioLibrary.generated.h"

/** Explicit Foundation gameplay events. Use stable ASCII identifiers of 1–64 letters, digits, dots, dashes or underscores. */
UCLASS()
class EXTENDEDANALYTICS_API UEAStudioLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    /** Call after authorizing the current account and reviewing all Foundation destinations. Resets old attempts. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio", meta=(WorldContext="WorldContextObject"))
    static bool BeginInstrumentation(const UObject* WorldContextObject);

    /** Call before changing accounts or withdrawing permission. Invalidates handles without recording a failure. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio", meta=(WorldContext="WorldContextObject"))
    static void EndInstrumentation(const UObject* WorldContextObject);

    /** Starts one of up to 128 concurrent attempts. Check the returned handle with Is Attempt Active. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio", meta=(WorldContext="WorldContextObject"))
    static FEAStudioAttempt StartAttempt(const UObject* WorldContextObject, const FString& Level);

    UFUNCTION(BlueprintPure, Category="Extended Framework|Analytics Studio", meta=(WorldContext="WorldContextObject"))
    static bool IsAttemptActive(const UObject* WorldContextObject, const FEAStudioAttempt& Attempt);

    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio", meta=(WorldContext="WorldContextObject"))
    static bool CompleteAttempt(const UObject* WorldContextObject, const FEAStudioAttempt& Attempt, int32 Score);

    /** Record an explicit gameplay failure. Use a controlled reason code. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio", meta=(WorldContext="WorldContextObject"))
    static bool FailAttempt(const UObject* WorldContextObject, const FEAStudioAttempt& Attempt, const FString& Reason, int32 Score);

    /** Release an interrupted attempt without a terminal event. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio", meta=(WorldContext="WorldContextObject"))
    static bool AbandonAttempt(const UObject* WorldContextObject, const FEAStudioAttempt& Attempt);

    /** Granted virtual currency, 1 to 10^12 whole units. The reason must be a code. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio", meta=(WorldContext="WorldContextObject"))
    static bool RecordResourceSource(const UObject* WorldContextObject, const FString& Currency, int64 Amount, const FString& Reason);

    /** Spent virtual currency. Supply a positive amount, 1 to 10^12 whole units. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio", meta=(WorldContext="WorldContextObject"))
    static bool RecordResourceSink(const UObject* WorldContextObject, const FString& Currency, int64 Amount, const FString& Reason);

    /** A signed integer between -10^12 and 10^12, with an explicit unit. Keep names independent of the value. */
    UFUNCTION(BlueprintCallable, Category="Extended Framework|Analytics Studio", meta=(WorldContext="WorldContextObject"))
    static bool RecordDesignEvent(const UObject* WorldContextObject, const FString& Category, const FString& Action, int64 Value, const FString& Unit);
};
