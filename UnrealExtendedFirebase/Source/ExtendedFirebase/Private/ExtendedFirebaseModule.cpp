// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseModule.h"

#include "EFFoundationVersion.h"
#include "Modules/ModuleManager.h"
#include "Native/EFBAppRegistry.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "EFBMessages.h"
#include "Messages/EFMessageCatalog.h"
#endif

EF_REQUIRE_FOUNDATION_VERSION(1, 8, "UnrealExtendedFirebase");

void FExtendedFirebaseModule::StartupModule()
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	// Keep configuration keys, project IDs, token metadata and push contents local.
	EFMessages::Register<FEFBAppInitializedMessage>(TEXT("Extended.Firebase.App.Initialized"), TEXT("ExtendedFirebase"),
		false, { TEXT("Backend") });
	EFMessages::Register<FEFBAppFailedMessage>(TEXT("Extended.Firebase.App.InitializationFailed"), TEXT("ExtendedFirebase"));
	EFMessages::Register<FEFBServiceStateMessage>(TEXT("Extended.Firebase.Service.StateChanged"), TEXT("ExtendedFirebase"),
		false, { TEXT("Service"), TEXT("OldState"), TEXT("NewState") });
	EFMessages::Register<FEFBAuthStateMessage>(TEXT("Extended.Firebase.Auth.SignedIn"), TEXT("ExtendedFirebase"),
		false, { TEXT("Reason") });
	EFMessages::Register<FEFBAuthStateMessage>(TEXT("Extended.Firebase.Auth.SignedOut"), TEXT("ExtendedFirebase"),
		false, { TEXT("Reason") });
	EFMessages::Register<FEFBTokenRefreshedMessage>(TEXT("Extended.Firebase.Auth.TokenRefreshed"), TEXT("ExtendedFirebase"));
	EFMessages::Register<FEFBRemoteConfigUpdatedMessage>(TEXT("Extended.Firebase.RemoteConfig.Updated"), TEXT("ExtendedFirebase"));
	EFMessages::Register<FEFBRemoteConfigActivatedMessage>(TEXT("Extended.Firebase.RemoteConfig.Activated"), TEXT("ExtendedFirebase"),
		false, { TEXT("bChanged") });
	EFMessages::Register<FEFBAppCheckTokenMessage>(TEXT("Extended.Firebase.AppCheck.TokenRefreshed"), TEXT("ExtendedFirebase"));
	EFMessages::Register<FEFBMessagingRegisteredMessage>(TEXT("Extended.Firebase.Messaging.Registered"), TEXT("ExtendedFirebase"),
		false, { TEXT("bRegistered") });
	EFMessages::Register<FEFBMessagingReceivedMessage>(TEXT("Extended.Firebase.Messaging.MessageReceived"), TEXT("ExtendedFirebase"));
#endif
}

void FExtendedFirebaseModule::ShutdownModule()
{
	FEFBAppRegistry::Get().ShutdownOnModuleUnload();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	EFMessages::UnregisterOwner(TEXT("ExtendedFirebase"));
#endif
}

IMPLEMENT_MODULE(FExtendedFirebaseModule, ExtendedFirebase)
