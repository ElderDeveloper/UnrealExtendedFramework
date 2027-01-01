// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "UnrealExtendedSteam.h"
#include "EFFoundationVersion.h"
#include "Shared/ESteamLog.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#include "User/ESteamUserSubsystem.h"
#endif

// 1.13: WriteCloudFileNow of the platform layer (UEFPlatformProviderSubsystem), which UESteamPlatformProvider implements.
EF_REQUIRE_FOUNDATION_VERSION(1, 13, "UnrealExtendedSteam");

void FUnrealExtendedSteamModule::StartupModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::RegisterSignal(TEXT("Extended.Steam.RichPresenceJoinRequested"), TEXT("UnrealExtendedSteam"));
	EFMessages::Register<FESteamMicroTxnAuthorizationMessage>(TEXT("Extended.Steam.MicroTxnAuthorization"), TEXT("UnrealExtendedSteam"));
	EFMessages::Register<FESteamConnectionChangedMessage>(TEXT("Extended.Steam.ConnectionChanged"), TEXT("UnrealExtendedSteam"));
#endif
	UE_LOG(LogExtendedSteam, Verbose, TEXT("UnrealExtendedSteam module started"));
}

void FUnrealExtendedSteamModule::ShutdownModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::UnregisterOwner(TEXT("UnrealExtendedSteam"));
#endif
}

IMPLEMENT_MODULE(FUnrealExtendedSteamModule, UnrealExtendedSteam)
