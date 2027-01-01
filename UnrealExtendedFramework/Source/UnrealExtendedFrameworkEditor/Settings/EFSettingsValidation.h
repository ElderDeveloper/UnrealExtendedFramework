// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

class UEFModularSettingsBase;

/** Validation never registers rows or opens the device lists of the build machine. */
namespace EFSettingsValidation
{
	using FRows = TMap<FGameplayTag, TObjectPtr<UEFModularSettingsBase>>;
	using FReport = TFunctionRef<void(const UObject*, const FString&)>;

	void CheckRow(const UEFModularSettingsBase& Row, FReport Error, FReport MissingText);
	void CheckProfiles(const FRows& Local, FReport Error);
}
