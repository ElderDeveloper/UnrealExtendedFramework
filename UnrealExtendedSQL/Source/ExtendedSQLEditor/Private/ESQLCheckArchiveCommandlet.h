// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Commandlets/Commandlet.h"
#include "ESQLCheckArchiveCommandlet.generated.h"

/** CI entry point for the same archive compatibility check used by Blueprint. */
UCLASS()
class UESQLCheckArchiveCommandlet final : public UCommandlet
{
	GENERATED_BODY()

public:
	UESQLCheckArchiveCommandlet();
	virtual int32 Main(const FString& Params) override;
};
