// Copyright Moon Punch Games. All Rights Reserved.
// Standalone test fixture. These stand-ins are never part of an Unreal module.
#pragma once
#include "CoreMinimal.h"
struct UEFAnalyticsSettings
{
    TSet<FName> DisabledSinks;
    static UEFAnalyticsSettings *Get()
    {
        static UEFAnalyticsSettings A;
        return &A;
    }
};
