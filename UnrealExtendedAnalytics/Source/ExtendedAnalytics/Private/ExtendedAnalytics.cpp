// Copyright Moon Punch Games. All Rights Reserved.
#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedAnalytics");

#include "Modules/ModuleManager.h"

namespace EAStudio { void ShutdownRecording(); }

class FExtendedAnalyticsModule final : public IModuleInterface
{
public:
    virtual void ShutdownModule() override { EAStudio::ShutdownRecording(); }
};

IMPLEMENT_MODULE(FExtendedAnalyticsModule, ExtendedAnalytics)
