// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBTypes.h"

/**
 * Emulator host/port configuration and URL rewriter (§7, §10.5, §15.2).
 *
 * Active only in builds with development features (EFB_ALLOW_DEV_FEATURES=1).
 * In Test and Shipping builds, IsEnabled() always returns false and URLs pass through unchanged.
 */
struct EXTENDEDFIREBASEREST_API FEFBEmulatorConfig
{
	bool bEnabled = false;
	FString Host = TEXT("127.0.0.1");
	FString AuthHost;
	FString FirestoreHost;
	FString DatabaseHost;
	FString StorageHost;
	FString FunctionsHost;
	int32 AuthPort = 9099;
	int32 FirestorePort = 8080;
	int32 DatabasePort = 9000;
	int32 StoragePort = 9199;
	int32 FunctionsPort = 5001;

	/** Loads from UEFBSettings and environment variables (*_EMULATOR_HOST) when dev features are allowed. */
	static FEFBEmulatorConfig FromSettingsAndEnvironment();

	/** Returns "host:port" for Service, or empty if Service has no emulator (Remote Config, App Check, Installations, Messaging, Analytics). */
	FString GetHostPortForService(EEFBService Service) const;

	bool IsServiceEmulated(EEFBService Service) const;

	/** Rewrites a production Firebase REST URL to the matching local emulator URL if active for Service. */
	FString RewriteUrl(EEFBService Service, const FString& ProductionUrl, const FString& ProjectId) const;
};
