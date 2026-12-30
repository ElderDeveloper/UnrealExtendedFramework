// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedDiscordModule.h"

#include "EFFoundationVersion.h"
#include "Modules/ModuleManager.h"

// Fails the build with a readable message if this copy is paired with an older foundation.
EF_REQUIRE_FOUNDATION_VERSION(1, 11, "UnrealExtendedDiscord");

DEFINE_LOG_CATEGORY(LogExtendedDiscord);

void FExtendedDiscordModule::StartupModule()
{
}

void FExtendedDiscordModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FExtendedDiscordModule, ExtendedDiscord)
