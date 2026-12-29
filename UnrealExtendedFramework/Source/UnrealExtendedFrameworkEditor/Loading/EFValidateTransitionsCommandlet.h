// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "EFValidateTransitionsCommandlet.generated.h"

/** Read-only pre-cook validation of transition profiles and their presentation layers. */
UCLASS()
class UNREALEXTENDEDFRAMEWORKEDITOR_API UEFValidateTransitionsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UEFValidateTransitionsCommandlet(const FObjectInitializer& Initializer);
	virtual int32 Main(const FString& Params) override;
};
