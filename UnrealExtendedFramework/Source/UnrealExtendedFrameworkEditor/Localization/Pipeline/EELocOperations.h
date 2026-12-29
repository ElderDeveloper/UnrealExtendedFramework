// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#if WITH_EDITOR
class FEELocalizationSession;
class FEELocReviewStore;

namespace EELocPipeline
{
/** Slate modals can pump the game thread. Never start a second writer for this target.
 * Pending commands retain only a weak panel reference and recheck the session before running. */
class FOperationScope
{
public:
	explicit FOperationScope(const FString& InTarget);
	FOperationScope(const FOperationScope&) = delete;
	FOperationScope& operator=(const FOperationScope&) = delete;
	~FOperationScope();
	explicit operator bool() const { return bAcquired; }
	static bool DeferIfBusy(const FString& Target, TFunction<void()> Work);

private:
	FString Target;
	bool bAcquired;
};

bool CheckRevisions(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews, FString& Error);
/** Both exports and development resources go to fresh directories outside Content. */
bool BuildDelivery(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews, bool bDevelopment, FString& Directory,
                   TArray<FString>& Outputs, FString& Error);
bool VerifyDelivery(const FString& Target, const FString& Directory, const TArray<FString>& Cultures, bool bDevelopment,
                    TArray<FString>& Outputs, FString& Error);

/** The on-disk record deliberately excludes translations, comments and raw error strings. */
FString RecordOperation(const FString& Target, FName Action, const TArray<FString>& Cultures, const TArray<FString>& Outputs, bool bSuccess,
                        const FString& Statistics = FString());
} // namespace EELocPipeline
#endif
