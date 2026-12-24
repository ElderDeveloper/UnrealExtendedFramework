// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Async/EFAsyncActionBase.h"
#include "EFBErrors.h"
#include "EFBTypes.h"
#include "EFBAsyncActionBase.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFBAsyncFailurePin, const FEFResult&, Result, const FEFBError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FEFBAsyncSuccessPin);

/**
 * Base class for every client Firebase Blueprint async node (§12).
 *
 * Derives from UEFAsyncActionBase so lifecycle, GC protection, timeout, cancellation and
 * pre-Activate failures match every other Extended plugin. Implements BroadcastFailure once,
 * carrying both FEFResult (Source = "Firebase") and the structured FEFBError.
 */
UCLASS(Abstract)
class EXTENDEDFIREBASEBLUEPRINTS_API UEFBAsyncActionBase : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase")
	FEFBAsyncFailurePin OnFailure;

protected:
	virtual FName GetResultSource() const override { return EFBResultSources::Firebase; }
	virtual EEFBService GetFirebaseService() const { return EEFBService::App; }

	virtual void BroadcastFailure(const FEFResult& Result) override;

	/** Stores Error and triggers UEFAsyncActionBase::FailAction (safe before or after Activate). */
	void FailWithFirebaseError(const FEFBError& Error);

	/** Completes the node once: broadcasts failure if !Error.IsOk(), otherwise invokes BroadcastSuccess. */
	void CompleteFromFirebaseError(const FEFBError& Error, TFunctionRef<void()> BroadcastSuccess);

	/** Completes a simple void-result action once. */
	void CompleteSimple(const FEFBError& Error, FEFBAsyncSuccessPin& SuccessPin);

private:
	FEFBError PendingFirebaseError;
	bool bHasPendingFirebaseError = false;
};
