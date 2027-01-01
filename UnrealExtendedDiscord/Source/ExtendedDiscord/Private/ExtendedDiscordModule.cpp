// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedDiscordModule.h"

#include "EFFoundationVersion.h"
#include "Modules/ModuleManager.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EDiscordTypes.h"
#include "Messages/EFMessageCatalog.h"
#endif

// Fails the build with a readable message if this copy is paired with an older foundation.
EF_REQUIRE_FOUNDATION_VERSION(1, 11, "UnrealExtendedDiscord");

DEFINE_LOG_CATEGORY(LogExtendedDiscord);

void FExtendedDiscordModule::StartupModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::Register<FEDiscordConnectionChangedMessage>(TEXT("Extended.Discord.ConnectionChanged"), TEXT("ExtendedDiscord"));
	EFMessages::RegisterSignal(TEXT("Extended.Discord.JoinRequestReceived"), TEXT("ExtendedDiscord"));
	EFMessages::Register<FEDiscordJoinRequestedMessage>(TEXT("Extended.Discord.JoinRequested"), TEXT("ExtendedDiscord"));
#endif
}

void FExtendedDiscordModule::ShutdownModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::UnregisterOwner(TEXT("ExtendedDiscord"));
#endif
}

IMPLEMENT_MODULE(FExtendedDiscordModule, ExtendedDiscord)
