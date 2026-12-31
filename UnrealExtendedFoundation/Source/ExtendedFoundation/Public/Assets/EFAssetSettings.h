// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Settings/EFDeveloperSettings.h"
#include "EFAssetSettings.generated.h"

/** Project Settings > Extended Framework > Extended Assets. */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Extended Assets"))
class EXTENDEDFOUNDATION_API UEFAssetSettings : public UEFDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Collect local, fixed-name counters, durations and gauges in non-Shipping builds. */
	UPROPERTY(Config, EditAnywhere, Category = "Diagnostics", meta = (ConfigRestartRequired = true))
	bool bEnableAssetMetrics = false;

	/** Retain the opt-out if saving the default value removes the setting from the ini. */
	UPROPERTY(Config)
	bool bAssetMetricsPreferenceMigrated = false;
};
