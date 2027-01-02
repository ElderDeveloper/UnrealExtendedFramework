// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedDiscordModule.h"

#include "EFFoundationVersion.h"

// Fails the build with a readable message if this copy is paired with an older foundation.
EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedDiscord");

#include "Modules/ModuleManager.h"
#include "EDiscordTypes.h"
#include "Messages/EFMessageCatalog.h"

DEFINE_LOG_CATEGORY(LogExtendedDiscord);

void FExtendedDiscordModule::StartupModule()
{
	EFMessages::Register<FEDiscordConnectionChangedMessage>(TEXT("Extended.Discord.ConnectionChanged"), TEXT("ExtendedDiscord"));
	EFMessages::RegisterSignal(TEXT("Extended.Discord.JoinRequestReceived"), TEXT("ExtendedDiscord"));
	EFMessages::Register<FEDiscordJoinRequestedMessage>(TEXT("Extended.Discord.JoinRequested"), TEXT("ExtendedDiscord"));
}

void FExtendedDiscordModule::ShutdownModule()
{
	EFMessages::UnregisterOwner(TEXT("ExtendedDiscord"));
}

IMPLEMENT_MODULE(FExtendedDiscordModule, ExtendedDiscord)
