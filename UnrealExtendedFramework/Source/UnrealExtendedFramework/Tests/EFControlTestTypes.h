// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "ModularSettings/Settings/EFModularSettingsBase.h"
#include "EFControlTestTypes.generated.h"

UCLASS(Transient, NotBlueprintable, HideDropdown)
class UEFTestDeviceOptions : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	int32 Applies = 0;
	bool bSwapOnRefresh = false;
	virtual void RefreshValues_Implementation() override
	{
		if (bSwapOnRefresh && Values.Num() == 2) Values.Swap(0, 1);
	}
	virtual void Apply_Implementation() override { ++Applies; }
};
