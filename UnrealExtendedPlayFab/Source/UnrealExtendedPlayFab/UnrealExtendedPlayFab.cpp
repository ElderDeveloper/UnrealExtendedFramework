// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "UnrealExtendedPlayFab.h"
#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedPlayFab");

#include "Messages/EFMessageCatalog.h"
#include "Messages/EPFMessagesSubsystem.h"
#include "Shared/EPFTypes.h"

#define LOCTEXT_NAMESPACE "FUnrealExtendedPlayFabModule"

void FUnrealExtendedPlayFabModule::StartupModule()
{
	EFMessages::Register<FEPFNewMessagesAvailableMessage>(TEXT("Extended.PlayFab.NewMessagesAvailable"), TEXT("UnrealExtendedPlayFab"));
	EFMessages::Register<FEPFSessionChangedMessage>(TEXT("Extended.PlayFab.SessionChanged"), TEXT("UnrealExtendedPlayFab"),
		false, { TEXT("bAuthenticated"), TEXT("bReplacedAccount") });
	EF_LOG(ExtendedPlayFab, Log, TEXT("UnrealExtendedPlayFab module started"));
}

void FUnrealExtendedPlayFabModule::ShutdownModule()
{
	EFMessages::UnregisterOwner(TEXT("UnrealExtendedPlayFab"));
	EF_LOG(ExtendedPlayFab, Log, TEXT("UnrealExtendedPlayFab module shutdown"));
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FUnrealExtendedPlayFabModule, UnrealExtendedPlayFab)
