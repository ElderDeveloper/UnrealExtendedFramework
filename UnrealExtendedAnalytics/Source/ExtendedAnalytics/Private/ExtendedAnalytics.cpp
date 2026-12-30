// Copyright Moon Punch Games. All Rights Reserved.
#include "EFFoundationVersion.h"
#include "Modules/ModuleManager.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 10, "UnrealExtendedAnalytics");
namespace EAStudio { void ShutdownRecording(); }

class FExtendedAnalyticsModule final : public IModuleInterface
{
public:
    virtual void ShutdownModule() override { EAStudio::ShutdownRecording(); }
};

IMPLEMENT_MODULE(FExtendedAnalyticsModule, ExtendedAnalytics)
