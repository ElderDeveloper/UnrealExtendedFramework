// Copyright Moon Punch Games. All Rights Reserved.
#pragma once
#include "Settings/EFDeveloperSettings.h"
#include "EMetaSettings.generated.h"

/** Put profile-specific values in the consuming project's custom Engine configuration. */
UCLASS(Config=Engine, DefaultConfig, meta=(DisplayName="Meta"))
class EXTENDEDMETA_API UEMetaSettings : public UEFDeveloperSettings
{
    GENERATED_BODY()
public:
    UPROPERTY(Config, EditAnywhere, Category="Mobile")
    FString FacebookAppId;

    /** Public client configuration only. Never put an app secret here. */
    UPROPERTY(Config, EditAnywhere, Category="Mobile")
    FString FacebookClientToken;

    UPROPERTY(Config, EditAnywhere, Category="Mobile")
    bool bEvents = false;

    UPROPERTY(Config, EditAnywhere, Category="Mobile")
    bool bLogin = false;

    UPROPERTY(Config, EditAnywhere, Category="Mobile")
    bool bSharing = false;

    UPROPERTY(Config, EditAnywhere, Category="Mobile")
    bool bAds = false;

    UPROPERTY(Config, EditAnywhere, Category="Quest")
    bool bXR = false;

    UPROPERTY(Config, EditAnywhere, Category="Server")
    bool bVerifyPurchases = false;

    UPROPERTY(Config, EditAnywhere, Category="Server")
    bool bConversions = false;

    UPROPERTY(Config, EditAnywhere, Category="Requests", meta=(ClampMin="1", ClampMax="600"))
    float RequestTimeoutSeconds = 90.f;
};
