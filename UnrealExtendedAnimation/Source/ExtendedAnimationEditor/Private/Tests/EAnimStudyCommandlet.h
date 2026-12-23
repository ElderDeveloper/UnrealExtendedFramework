// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Commandlets/Commandlet.h"
#include "EAnimStudyCommandlet.generated.h"

/** Runs plugin checks or the requested read-only consumer comparisons. */
UCLASS()
class UEAnimStudyCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
