// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"
#include "EFLoadingTestListener.generated.h"

/** Captures the actual Blueprint pins for loading automation. */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class UEFLoadingTestListener : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void Receive(const FEFResult& Result, const FEFLoadingTransition& Transition)
	{
		++Calls;
		LastId = Transition.TransitionId;
		LastResult = Result;
	}

	int32 Calls = 0;
	int64 LastId = 0;
	FEFResult LastResult;
};
