// Copyright Moon Punch Games. All Rights Reserved.
// Standalone test fixture. These stand-ins are never part of an Unreal module.
#pragma once
#include "Analytics/EFAnalyticsTypes.h"
struct UEFAnalyticsSubsystem
{
    EEFAnalyticsConsent Consent = EEFAnalyticsConsent::Granted;
    bool Collecting = true;
    TArray<FEFAnalyticsEvent> Recent;
    EEFAnalyticsConsent GetConsent() const
    {
        return Consent;
    }
    bool IsCollecting() const
    {
        return Collecting;
    }
    FString GetSessionId() const
    {
        return "s";
    }
    const auto &GetRecentEvents() const
    {
        return Recent;
    }
};
