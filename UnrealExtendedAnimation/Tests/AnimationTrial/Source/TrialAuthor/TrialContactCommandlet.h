// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Commandlets/Commandlet.h"
#include "TrialContactCommandlet.generated.h"

UCLASS()
class UTrialContactCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
