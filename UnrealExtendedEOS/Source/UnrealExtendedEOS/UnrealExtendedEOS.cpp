// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "UnrealExtendedEOS.h"
#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedEOS");

#include "Shared/EEOSSettings.h"
#include "Messages/EFMessageCatalog.h"
#include "Auth/EEOSAuthSubsystem.h"
#include "CustomInvites/EEOSCustomInvitesSubsystem.h"
#include "Features/IModularFeatures.h"
#include "Voice/EEOSVoiceRouteProvider.h"

#define LOCTEXT_NAMESPACE "FUnrealExtendedEOSModule"

// LogExtendedEOS is now defined in ExtendedEOSShared (see ExtendedEOSSharedModule.cpp).

void FUnrealExtendedEOSModule::StartupModule()
{
	EFMessages::Register<FEEOSPendingInvitesMessage>(TEXT("Extended.EOS.PendingInvitesChanged"), TEXT("UnrealExtendedEOS"));
	EFMessages::Register<FEEOSSessionChangedMessage>(TEXT("Extended.EOS.SessionChanged"), TEXT("UnrealExtendedEOS"));
	// Re-apply the configured log verbosity here, not only from UEEOSSettings::PostInitProperties:
	// the settings CDO is constructed while ExtendedEOSShared loads (PreDefault), which can run
	// before the engine processes -LogCmds / [Core.Log] and resets category verbosities. This
	// module is Default phase, i.e. after that, so the setting is what actually sticks.
	if (const UEEOSSettings* Settings = UEEOSSettings::Get())
	{
		Settings->ApplyLogVerbosity();
	}

	IModularFeatures::Get().RegisterModularFeature(IEFVoiceRouteProvider::FeatureName(), &FEEOSVoiceRouteProvider::Get());
	UE_LOG(LogExtendedEOS, Log, TEXT("UnrealExtendedEOS module started"));
}

void FUnrealExtendedEOSModule::ShutdownModule()
{
	EFMessages::UnregisterOwner(TEXT("UnrealExtendedEOS"));
	IModularFeatures::Get().UnregisterModularFeature(IEFVoiceRouteProvider::FeatureName(), &FEEOSVoiceRouteProvider::Get());
	UE_LOG(LogExtendedEOS, Log, TEXT("UnrealExtendedEOS module shutdown"));
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FUnrealExtendedEOSModule, UnrealExtendedEOS)
