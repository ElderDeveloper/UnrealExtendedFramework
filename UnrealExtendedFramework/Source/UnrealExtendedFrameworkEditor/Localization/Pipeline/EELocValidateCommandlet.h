// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "EELocValidateCommandlet.generated.h"

/** Read-only localization release gate. Run with -run=EELocValidate -Target=Game -unattended -nop4 -nullrhi. */
UCLASS()
class UNREALEXTENDEDFRAMEWORKEDITOR_API UEELocValidateCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UEELocValidateCommandlet(const FObjectInitializer& ObjectInitializer);
	virtual int32 Main(const FString& Params) override;
};

#if WITH_EDITOR
namespace EELocPipeline
{
	struct FReleaseReport;
	/** A null report denotes invalid arguments or an unreadable target. Never serialize per-row text. */
	int32 EncodeValidation(const FReleaseReport* Report, const FString& Target, FString& OutJson);
}
#endif
