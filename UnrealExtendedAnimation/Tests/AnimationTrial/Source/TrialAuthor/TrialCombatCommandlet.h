// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Commandlets/Commandlet.h"
#include "TrialCombatCommandlet.generated.h"

UCLASS()
class UTrialCombatCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
