// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "Settings/EFDeveloperSettings.h"
#include "EAStudioSettings.generated.h"

/** Project policy for Analytics Studio previews. These settings do not enable event collection. */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Analytics Studio"))
class EXTENDEDANALYTICS_API UEAStudioSettings : public UEFDeveloperSettings
{
    GENERATED_BODY()

public:
    /** Non-secret project slug for Foundation files that have no project ID. */
    UPROPERTY(Config, EditAnywhere, Category="Import Preview")
    FString LegacyProjectId;

    /** Additional approved event names. The preview field restrictions still apply. */
    UPROPERTY(Config, EditAnywhere, Category="Import Preview")
    TArray<FString> ExtraEventNames;
};
