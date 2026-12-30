// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBEmulator.h"
#include "EFBErrors.h"
#include "EFBTypes.h"

#if WITH_EXTENDEDFIREBASE_SDK
#include "Native/EFBThirdPartyIncludes.h"
#endif

/**
 * Process-wide registry of native firebase::App and per-product SDK instances (§4.5, §11.9).
 *
 * Lives in the ExtendedFirebase module so PIE sessions reuse native apps and product singletons
 * cleanly across restarts without hitting firebase-cpp-sdk#1973 teardown crashes.
 * On module shutdown, waits up to a bounded window for pending Firestore writes and intentionally
 * leaks any busy Firestore/App pair to OS process teardown rather than crashing ~Firestore().
 */
class FEFBAppRegistry
{
public:
	static FEFBAppRegistry& Get();

	/** Returns true when the Firebase C++ SDK was compiled into ExtendedFirebase. */
	static bool IsSdkCompiledIn();

	EEFBAppCheckProviderType GetInstalledAppCheckProvider() const;

	/** Releases/drains cached native instances safely on ExtendedFirebase module shutdown (§4.5, §11.9). */
	void ShutdownOnModuleUnload();

	/** Returns the number of cached native apps (for PIE reuse verification in tests). */
	int32 GetCachedAppCount() const;

#if WITH_EXTENDEDFIREBASE_SDK
	firebase::App* GetOrCreateApp(const FString& AppName, const FEFBAppOptions& Options, const FEFBEmulatorConfig& Emulator,
		FEFBError& OutError, bool bUsePackagedConfig = false);

#if WITH_EFB_AUTH
	firebase::auth::Auth* GetAuth(const FString& AppName, const FEFBEmulatorConfig& Emulator);
#endif

#if WITH_EFB_FIRESTORE
	firebase::firestore::Firestore* GetFirestore(const FString& AppName, const FString& DatabaseId, const FEFBEmulatorConfig& Emulator);
	/** Detaches a cached Firestore instance so ClearPersistence can terminate + clear + recreate cleanly (§8.3). */
	firebase::firestore::Firestore* DetachFirestoreForClearPersistence(const FString& AppName, const FString& DatabaseId);
#endif

#if WITH_EFB_DATABASE
	firebase::database::Database* GetDatabase(const FString& AppName, const FString& DatabaseUrl, const FString& ProjectId, const FEFBEmulatorConfig& Emulator);
#endif

#if WITH_EFB_STORAGE
	firebase::storage::Storage* GetStorage(const FString& AppName, const FString& Bucket, const FEFBEmulatorConfig& Emulator);
#endif

#if WITH_EFB_FUNCTIONS
	firebase::functions::Functions* GetFunctions(const FString& AppName, const FString& Region, const FEFBEmulatorConfig& Emulator);
#endif

#if WITH_EFB_REMOTE_CONFIG
	firebase::remote_config::RemoteConfig* GetRemoteConfig(const FString& AppName);
#endif

#if WITH_EFB_APP_CHECK
	firebase::app_check::AppCheck* GetAppCheck(const FString& AppName);
#endif
#if WITH_EFB_INSTALLATIONS && (PLATFORM_ANDROID || PLATFORM_IOS)
	firebase::installations::Installations* GetInstallations(const FString& AppName);
#endif

#endif // WITH_EXTENDEDFIREBASE_SDK

private:
	FEFBAppRegistry() = default;
	~FEFBAppRegistry() = default;

	/** Called with Mutex held. Install the process-wide provider before the first app. */
	void ConfigureAppCheckProviderBeforeCreate(const FString& ProjectId, const FString& AppName);

	mutable FCriticalSection Mutex;
	EEFBAppCheckProviderType InstalledProvider = EEFBAppCheckProviderType::None;

#if WITH_EXTENDEDFIREBASE_SDK
	struct FAppSlot
	{
		firebase::App* App = nullptr;
		bool bOwnsApp = false;
		bool bAuthEmulatorConfigured = false;
		TSet<FString> ConfiguredStorageBuckets;
		TSet<FString> ConfiguredFirestoreDbs;
		TSet<FString> ConfiguredDatabaseUrls;
		TSet<FString> ConfiguredFunctionRegions;
#if WITH_EFB_AUTH
		firebase::auth::Auth* Auth = nullptr;
#endif
#if WITH_EFB_FIRESTORE
		TMap<FString, firebase::firestore::Firestore*> Firestores;
#endif
#if WITH_EFB_DATABASE
		TMap<FString, firebase::database::Database*> Databases;
#endif
#if WITH_EFB_STORAGE
		TMap<FString, firebase::storage::Storage*> Storages;
#endif
#if WITH_EFB_FUNCTIONS
		TMap<FString, firebase::functions::Functions*> Functions;
#endif
#if WITH_EFB_REMOTE_CONFIG
		firebase::remote_config::RemoteConfig* RemoteConfig = nullptr;
#endif
#if WITH_EFB_APP_CHECK
		firebase::app_check::AppCheck* AppCheck = nullptr;
#endif
#if WITH_EFB_INSTALLATIONS && (PLATFORM_ANDROID || PLATFORM_IOS)
		firebase::installations::Installations* Installations = nullptr;
#endif
	};

	TMap<FString, FAppSlot> Apps;
#endif
};
