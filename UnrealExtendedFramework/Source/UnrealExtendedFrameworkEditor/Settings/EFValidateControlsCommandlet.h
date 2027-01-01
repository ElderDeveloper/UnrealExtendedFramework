// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "EFValidateControlsCommandlet.generated.h"

/** Checks configured containers and authored input and audio assets without opening devices. */
UCLASS()
class UNREALEXTENDEDFRAMEWORKEDITOR_API UEFValidateControlsCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UEFValidateControlsCommandlet(const FObjectInitializer& Initializer);
	virtual int32 Main(const FString& Params) override;
};

/** Extends EFValidateControls to every configured scope and device profile. */
UCLASS()
class UNREALEXTENDEDFRAMEWORKEDITOR_API UEFValidateSettingsCommandlet : public UEFValidateControlsCommandlet
{
	GENERATED_BODY()
public:
	UEFValidateSettingsCommandlet(const FObjectInitializer& Initializer);
	virtual int32 Main(const FString& Params) override;
};
