// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Commandlets/Commandlet.h"
#include "ESQLTwinCommandlet.generated.h"

UCLASS()
class UESQLTwinCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	int32 Main(const FString& Params) override;
};
