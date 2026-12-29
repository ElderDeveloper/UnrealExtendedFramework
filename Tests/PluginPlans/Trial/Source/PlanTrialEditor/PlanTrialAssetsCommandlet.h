// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "PlanTrialAssetsCommandlet.generated.h"

/** Creates missing fixtures in the isolated PlanTrial host. Existing packages are never saved. */
UCLASS()
class PLANTRIALEDITOR_API UPlanTrialAssetsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UPlanTrialAssetsCommandlet(const FObjectInitializer& Initializer);
	virtual int32 Main(const FString& Params) override;
};
