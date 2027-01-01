// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "UnrealExtendedPlayFab.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#include "Messages/EPFMessagesSubsystem.h"
#include "Shared/EPFTypes.h"
#endif

// 1.1: the platform layer (UEFPlatformProviderSubsystem) and analytics sinks (IEFAnalyticsSink).
EF_REQUIRE_FOUNDATION_VERSION(1, 3, "UnrealExtendedPlayFab");

#define LOCTEXT_NAMESPACE "FUnrealExtendedPlayFabModule"

void FUnrealExtendedPlayFabModule::StartupModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::Register<FEPFNewMessagesAvailableMessage>(TEXT("Extended.PlayFab.NewMessagesAvailable"), TEXT("UnrealExtendedPlayFab"));
	EFMessages::Register<FEPFSessionChangedMessage>(TEXT("Extended.PlayFab.SessionChanged"), TEXT("UnrealExtendedPlayFab"),
		false, { TEXT("bAuthenticated"), TEXT("bReplacedAccount") });
#endif
	EF_LOG(ExtendedPlayFab, Log, TEXT("UnrealExtendedPlayFab module started"));
}

void FUnrealExtendedPlayFabModule::ShutdownModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::UnregisterOwner(TEXT("UnrealExtendedPlayFab"));
#endif
	EF_LOG(ExtendedPlayFab, Log, TEXT("UnrealExtendedPlayFab module shutdown"));
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FUnrealExtendedPlayFabModule, UnrealExtendedPlayFab)
