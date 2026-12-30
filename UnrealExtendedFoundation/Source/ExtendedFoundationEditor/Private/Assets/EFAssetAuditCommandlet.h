// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "EFAssetAuditCommandlet.generated.h"

/** Produce local packaging evidence from the editor registry without modifying the cook. */
UCLASS()
class UEFAssetAuditCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UEFAssetAuditCommandlet(const FObjectInitializer& Initializer);
	virtual int32 Main(const FString& Params) override;
};
