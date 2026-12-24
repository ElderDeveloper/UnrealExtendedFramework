// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBTags.h"

namespace EFBTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(FirebaseRoot, TEXT("Extended.Firebase"), "Root tag for all UnrealExtendedFirebase message bus channels.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AppInitialized, TEXT("Extended.Firebase.App.Initialized"), "Broadcast when a Firebase app finishes starting.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AppInitializationFailed, TEXT("Extended.Firebase.App.InitializationFailed"), "Broadcast when a Firebase app fails to start.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ServiceStateChanged, TEXT("Extended.Firebase.Service.StateChanged"), "Broadcast when a Firebase service changes state (e.g. Degraded while circuit breaker is open).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AuthSignedIn, TEXT("Extended.Firebase.Auth.SignedIn"), "Broadcast when a Firebase user signs in (no uid or tokens in payload).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AuthSignedOut, TEXT("Extended.Firebase.Auth.SignedOut"), "Broadcast when a Firebase user signs out.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AuthTokenRefreshed, TEXT("Extended.Firebase.Auth.TokenRefreshed"), "Broadcast when the Firebase ID token refreshes (expiry time only).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RemoteConfigUpdated, TEXT("Extended.Firebase.RemoteConfig.Updated"), "Broadcast when new Remote Config keys arrive.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RemoteConfigActivated, TEXT("Extended.Firebase.RemoteConfig.Activated"), "Broadcast when fetched Remote Config values are activated.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AppCheckTokenRefreshed, TEXT("Extended.Firebase.AppCheck.TokenRefreshed"), "Broadcast when a new App Check token is obtained (expiry time only).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(MessagingRegistered, TEXT("Extended.Firebase.Messaging.Registered"), "Broadcast when the app instance is registered for FCM (no id or token).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(MessagingMessageReceived, TEXT("Extended.Firebase.Messaging.MessageReceived"), "Broadcast when a push or data message arrives.");
}
