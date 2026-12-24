// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Commandlets/Commandlet.h"
#include "TrialClothCommandlet.generated.h"

/** Editor-only comparison on the cooked-profile garment produced by TrialAuthor. */
UCLASS()
class UTrialClothCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
