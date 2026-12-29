// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Async/EFAsyncActionBase.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"
#include "EFAsyncWaitLoadingTransition.generated.h"

class UEFLoadingScreenSubsystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFLoadingWaitPin, const FEFResult&, Result, const FEFLoadingTransition&, Transition);

/** Observes one transition in the caller's game instance. Cancelling this task only detaches this observer. */
UCLASS(meta = (ExposedAsyncProxy = "AsyncTask"))
class UNREALEXTENDEDFRAMEWORK_API UEFAsyncWaitLoadingTransition : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Loading|Transitions")
	FEFLoadingWaitPin OnSuccess;

	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Loading|Transitions")
	FEFLoadingWaitPin OnFailure;

	/** Wait for the final result. Use a persistent GameInstance as context across map changes. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading|Transitions",
		meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UEFAsyncWaitLoadingTransition* WaitForLoadingTransition(UObject* WorldContextObject, int64 TransitionId, float TimeoutSeconds = 0.f);

	/** Wait for required assets before issuing your own travel. Does not start or cancel travel. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading|Transitions",
		meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject"))
	static UEFAsyncWaitLoadingTransition* WaitForLoadingPreparation(UObject* WorldContextObject, int64 TransitionId, float TimeoutSeconds = 0.f);

protected:
	virtual void ExecuteAction() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;
	virtual void CancelWork() override;
	virtual FName GetResultSource() const override { return TEXT("Loading"); }

private:
	TWeakObjectPtr<UEFLoadingScreenSubsystem> Screen;
	int64 ObservedId = 0;
	int64 CallId = 0;
	bool bPreparationOnly = false;
	bool bDetaching = false;
};
