// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "UnrealExtendedSteam.h"
#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedSteam");

#include "Shared/ESteamLog.h"
#include "Messages/EFMessageCatalog.h"
#include "User/ESteamUserSubsystem.h"

void FUnrealExtendedSteamModule::StartupModule()
{
	EFMessages::RegisterSignal(TEXT("Extended.Steam.RichPresenceJoinRequested"), TEXT("UnrealExtendedSteam"));
	EFMessages::Register<FESteamMicroTxnAuthorizationMessage>(TEXT("Extended.Steam.MicroTxnAuthorization"), TEXT("UnrealExtendedSteam"));
	EFMessages::Register<FESteamConnectionChangedMessage>(TEXT("Extended.Steam.ConnectionChanged"), TEXT("UnrealExtendedSteam"));
	UE_LOG(LogExtendedSteam, Verbose, TEXT("UnrealExtendedSteam module started"));
}

void FUnrealExtendedSteamModule::ShutdownModule()
{
	EFMessages::UnregisterOwner(TEXT("UnrealExtendedSteam"));
}

IMPLEMENT_MODULE(FUnrealExtendedSteamModule, UnrealExtendedSteam)
