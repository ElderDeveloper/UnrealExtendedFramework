// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "UnrealExtendedEOS.h"
#include "Shared/EEOSSettings.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#include "Auth/EEOSAuthSubsystem.h"
#include "CustomInvites/EEOSCustomInvitesSubsystem.h"
#endif
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 10)
#include "Features/IModularFeatures.h"
#include "Voice/EEOSVoiceRouteProvider.h"
#endif

// 1.12: the lobbies of the platform layer (UEFPlatformProviderSubsystem) that UEEOSPlatformProvider implements.
EF_REQUIRE_FOUNDATION_VERSION(1, 12, "UnrealExtendedEOS");

#define LOCTEXT_NAMESPACE "FUnrealExtendedEOSModule"

// LogExtendedEOS is now defined in ExtendedEOSShared (see ExtendedEOSSharedModule.cpp).

void FUnrealExtendedEOSModule::StartupModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::Register<FEEOSPendingInvitesMessage>(TEXT("Extended.EOS.PendingInvitesChanged"), TEXT("UnrealExtendedEOS"));
	EFMessages::Register<FEEOSSessionChangedMessage>(TEXT("Extended.EOS.SessionChanged"), TEXT("UnrealExtendedEOS"));
#endif
	// Re-apply the configured log verbosity here, not only from UEEOSSettings::PostInitProperties:
	// the settings CDO is constructed while ExtendedEOSShared loads (PreDefault), which can run
	// before the engine processes -LogCmds / [Core.Log] and resets category verbosities. This
	// module is Default phase, i.e. after that, so the setting is what actually sticks.
	if (const UEEOSSettings* Settings = UEEOSSettings::Get())
	{
		Settings->ApplyLogVerbosity();
	}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 10)
	IModularFeatures::Get().RegisterModularFeature(IEFVoiceRouteProvider::FeatureName(), &FEEOSVoiceRouteProvider::Get());
#endif
	UE_LOG(LogExtendedEOS, Log, TEXT("UnrealExtendedEOS module started"));
}

void FUnrealExtendedEOSModule::ShutdownModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::UnregisterOwner(TEXT("UnrealExtendedEOS"));
#endif
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 10)
	IModularFeatures::Get().UnregisterModularFeature(IEFVoiceRouteProvider::FeatureName(), &FEEOSVoiceRouteProvider::Get());
#endif
	UE_LOG(LogExtendedEOS, Log, TEXT("UnrealExtendedEOS module shutdown"));
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FUnrealExtendedEOSModule, UnrealExtendedEOS)
