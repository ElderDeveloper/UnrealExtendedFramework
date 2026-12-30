// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Native/EFBAppRegistry.h"

#include "EFBAppCheckSubsystem.h"
#include "EFBLog.h"
#include "EFBSettings.h"
#include "HAL/PlatformProcess.h"
#include "Native/EFBFutureBridge.h"
#include <exception>

#if WITH_EXTENDEDFIREBASE_SDK && PLATFORM_ANDROID
#include "Android/AndroidApplication.h"
#endif

#if PLATFORM_WINDOWS && WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_FIRESTORE
// Firebase C++ SDK 14.2.0 prebuilt firebase_firestore.lib was built with Windows SDK 10.0.26100 whose
// inlined wmemcmp (renamed f_b_wmemcmp) references _Avx2WmemEnabled. Windows SDK 10.0.22621 lacks the
// weak /alternatename fallback from 10.0.26100's wchar.h; mirror Microsoft's exact weak alias here so
// both 10.0.22621 and 10.0.26100 link cleanly without duplicate symbols (§5.4).
extern "C" int EFB_Avx2WmemEnabledWeakFallback = 0;
#pragma comment(linker, "/alternatename:_Avx2WmemEnabled=EFB_Avx2WmemEnabledWeakFallback")
#endif

FEFBAppRegistry& FEFBAppRegistry::Get()
{
	static FEFBAppRegistry Instance;
	return Instance;
}

bool FEFBAppRegistry::IsSdkCompiledIn()
{
#if WITH_EXTENDEDFIREBASE_SDK
	return true;
#else
	return false;
#endif
}

int32 FEFBAppRegistry::GetCachedAppCount() const
{
	FScopeLock Lock(&Mutex);
#if WITH_EXTENDEDFIREBASE_SDK
	return Apps.Num();
#else
	return 0;
#endif
}

EEFBAppCheckProviderType FEFBAppRegistry::GetInstalledAppCheckProvider() const
{
	FScopeLock Lock(&Mutex);
	return InstalledProvider;
}

void FEFBAppRegistry::ConfigureAppCheckProviderBeforeCreate(const FString& ProjectId, const FString& AppName)
{
#if WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_APP_CHECK
	const UEFBSettings* Settings = UEFBSettings::Get();
	if (InstalledProvider != EEFBAppCheckProviderType::None || !Apps.IsEmpty() || !Settings || !Settings->bEnableAppCheck)
	{
		return;
	}
	if (EFBLog::IsDevFeaturesAllowed() && Settings->bUseDebugProviderInDevelopment)
	{
		firebase::app_check::DebugAppCheckProviderFactory* Factory = firebase::app_check::DebugAppCheckProviderFactory::GetInstance();
		if (Factory)
		{
			FString DebugToken, Source;
			if (UEFBAppCheckSubsystem::ResolveDebugToken(ProjectId, AppName, DebugToken, Source) && !DebugToken.IsEmpty())
			{
				Factory->SetDebugToken(EFBFutureBridge::ToStdString(DebugToken));
			}
			firebase::app_check::AppCheck::SetAppCheckProviderFactory(Factory);
			InstalledProvider = EEFBAppCheckProviderType::Debug;
		}
		return;
	}
#if PLATFORM_ANDROID
	auto* Factory = firebase::app_check::PlayIntegrityProviderFactory::GetInstance();
	const auto Provider = EEFBAppCheckProviderType::PlayIntegrity;
#elif PLATFORM_IOS
	firebase::app_check::AppCheckProviderFactory* Factory = nullptr;
	const auto Provider = Settings->bUseDeviceCheckOnIOS ? EEFBAppCheckProviderType::DeviceCheck : EEFBAppCheckProviderType::AppAttest;
	if (Settings->bUseDeviceCheckOnIOS)
	{
		Factory = firebase::app_check::DeviceCheckProviderFactory::GetInstance();
	}
	else
	{
		Factory = firebase::app_check::AppAttestProviderFactory::GetInstance();
	}
#endif
#if PLATFORM_ANDROID || PLATFORM_IOS
	if (Factory)
	{
		firebase::app_check::AppCheck::SetAppCheckProviderFactory(Factory);
		InstalledProvider = Provider;
	}
#endif
#else
	(void)ProjectId;
	(void)AppName;
#endif
}

void FEFBAppRegistry::ShutdownOnModuleUnload()
{
	FScopeLock Lock(&Mutex);
#if WITH_EXTENDEDFIREBASE_SDK
	for (auto& Pair : Apps)
	{
		bool bLeaveAppForProcessExit = false;

#if WITH_EFB_FIRESTORE
		TArray<firebase::firestore::Firestore*> SafeToDeleteFirestores;
		for (auto& FsPair : Pair.Value.Firestores)
		{
			if (firebase::firestore::Firestore* Fs = FsPair.Value)
			{
				try
				{
					// Bounded wait for pending Firestore writes to prevent firebase-cpp-sdk#1973 crash (§4.5, §11.9).
					const firebase::Future<void> WaitFut = Fs->WaitForPendingWrites();
					const double Deadline = FPlatformTime::Seconds() + 2.0;
					while (WaitFut.status() == firebase::kFutureStatusPending && FPlatformTime::Seconds() < Deadline)
					{
						FPlatformProcess::Sleep(0.01f);
					}
					if (WaitFut.status() == firebase::kFutureStatusPending)
					{
						UE_LOG(LogExtendedFirebase, Warning, TEXT("Firestore pending writes did not finish within shutdown window; leaving native Firestore/App for process exit (firebase-cpp-sdk#1973)."));
						bLeaveAppForProcessExit = true;
						continue;
					}

					const firebase::Future<void> TermFut = Fs->Terminate();
					const double TermDeadline = FPlatformTime::Seconds() + 1.0;
					while (TermFut.status() == firebase::kFutureStatusPending && FPlatformTime::Seconds() < TermDeadline)
					{
						FPlatformProcess::Sleep(0.01f);
					}
					if (TermFut.status() == firebase::kFutureStatusPending)
					{
						bLeaveAppForProcessExit = true;
						continue;
					}
					SafeToDeleteFirestores.Add(Fs);
				}
				catch (const std::exception& Ex)
				{
					UE_LOG(LogExtendedFirebase, Warning, TEXT("Firestore shutdown exception: %hs; leaving native App for process exit."), Ex.what());
					bLeaveAppForProcessExit = true;
				}
			}
		}
		Pair.Value.Firestores.Reset();
		if (!bLeaveAppForProcessExit)
		{
			for (firebase::firestore::Firestore* Fs : SafeToDeleteFirestores)
			{
				delete Fs;
			}
		}
#endif

		if (!bLeaveAppForProcessExit)
		{
#if WITH_EFB_DATABASE
			for (auto& DbPair : Pair.Value.Databases) { delete DbPair.Value; }
			Pair.Value.Databases.Reset();
#endif
#if WITH_EFB_STORAGE
			for (auto& StPair : Pair.Value.Storages) { delete StPair.Value; }
			Pair.Value.Storages.Reset();
#endif
#if WITH_EFB_FUNCTIONS
			for (auto& FnPair : Pair.Value.Functions) { delete FnPair.Value; }
			Pair.Value.Functions.Reset();
#endif
#if WITH_EFB_REMOTE_CONFIG
			delete Pair.Value.RemoteConfig;
			Pair.Value.RemoteConfig = nullptr;
#endif
#if WITH_EFB_APP_CHECK
			delete Pair.Value.AppCheck;
			Pair.Value.AppCheck = nullptr;
#endif
#if WITH_EFB_INSTALLATIONS && (PLATFORM_ANDROID || PLATFORM_IOS)
			delete Pair.Value.Installations;
			Pair.Value.Installations = nullptr;
#endif
#if WITH_EFB_AUTH
			delete Pair.Value.Auth;
			Pair.Value.Auth = nullptr;
#endif
			if (Pair.Value.bOwnsApp && Pair.Value.App)
			{
				delete Pair.Value.App;
				Pair.Value.App = nullptr;
			}
		}
	}
	Apps.Reset();
#endif
}

#if WITH_EXTENDEDFIREBASE_SDK

firebase::App* FEFBAppRegistry::GetOrCreateApp(const FString& AppName, const FEFBAppOptions& Options, const FEFBEmulatorConfig& Emulator,
	FEFBError& OutError, bool bUsePackagedConfig)
{
	FScopeLock Lock(&Mutex);

	const bool bIsDefault = AppName.IsEmpty() || AppName.Equals(TEXT("[DEFAULT]"), ESearchCase::IgnoreCase);
	const FString Key = bIsDefault ? TEXT("[DEFAULT]") : AppName;
	const auto MatchesOptions = [&Options, &OutError, bUsePackagedConfig](const firebase::App* App)
	{
		const auto& Active = App->options();
		if ((!Options.ProjectId.IsEmpty() && !Options.ProjectId.Equals(UTF8_TO_TCHAR(Active.project_id()), ESearchCase::CaseSensitive)) ||
			(!bUsePackagedConfig && !Options.AppId.IsEmpty() && !Options.AppId.Equals(UTF8_TO_TCHAR(Active.app_id()), ESearchCase::CaseSensitive)))
		{
			OutError = FEFBError::NotConfigured(EEFBService::App, TEXT("The native app uses a different Firebase project or app ID."));
			return false;
		}
		return true;
	};
	if (FAppSlot* Existing = Apps.Find(Key))
	{
		if (Existing->App)
		{
			if (!MatchesOptions(Existing->App)) return nullptr;
			OutError = FEFBError::Ok(EEFBService::App);
			return Existing->App;
		}
	}

	const std::string NameUtf8 = EFBFutureBridge::ToStdString(Key);

	firebase::App* NativeApp = nullptr;
	bool bOwnsApp = false;
	try
	{
		// Check if firebase::App already exists in the process (e.g. reused across PIE restarts)
		NativeApp = bIsDefault ? firebase::App::GetInstance() : firebase::App::GetInstance(NameUtf8.c_str());
		if (NativeApp && !MatchesOptions(NativeApp)) return nullptr;
		if (!NativeApp)
		{
			firebase::AppOptions NativeOpts;
			if (!Options.ProjectId.IsEmpty()) NativeOpts.set_project_id(EFBFutureBridge::ToStdString(Options.ProjectId).c_str());
			if (!Options.AppId.IsEmpty()) NativeOpts.set_app_id(EFBFutureBridge::ToStdString(Options.AppId).c_str());
			if (!Options.ApiKey.IsEmpty()) NativeOpts.set_api_key(EFBFutureBridge::ToStdString(Options.ApiKey).c_str());
			if (!Options.StorageBucket.IsEmpty()) NativeOpts.set_storage_bucket(EFBFutureBridge::ToStdString(Options.StorageBucket).c_str());
			if (!Options.MessagingSenderId.IsEmpty()) NativeOpts.set_messaging_sender_id(EFBFutureBridge::ToStdString(Options.MessagingSenderId).c_str());

			FString EffectiveDbUrl = Options.DatabaseUrl;
			if (Emulator.bEnabled && EFBLog::IsDevFeaturesAllowed() && Emulator.DatabasePort > 0 && !Options.ProjectId.IsEmpty())
			{
				// RTDB C++ SDK takes emulator URL directly (§8.4); preserve an explicit emulator URL if already provided.
				if (!EffectiveDbUrl.StartsWith(TEXT("http://127.0.0.1")) && !EffectiveDbUrl.StartsWith(TEXT("http://localhost")))
				{
					EffectiveDbUrl = FString::Printf(TEXT("http://%s:%d/?ns=%s-default-rtdb"), *Emulator.Host, Emulator.DatabasePort, *Options.ProjectId);
				}
			}
			if (!EffectiveDbUrl.IsEmpty())
			{
				NativeOpts.set_database_url(EFBFutureBridge::ToStdString(EffectiveDbUrl).c_str());
			}

#if PLATFORM_ANDROID
			JNIEnv* Env = FAndroidApplication::GetJavaEnv();
			jobject Activity = FAndroidApplication::GetGameActivityThis();
			if (!Env || !Activity)
			{
				OutError = FEFBError::NotAvailable(EEFBService::App, TEXT("Firebase requires the Android game activity."));
				return nullptr;
			}
#if WITH_EFB_AUTH || WITH_EFB_FIRESTORE || WITH_EFB_DATABASE || WITH_EFB_FUNCTIONS || WITH_EFB_REMOTE_CONFIG || WITH_EFB_STORAGE || WITH_EFB_MESSAGING
			const auto Availability = google_play_services::CheckAvailability(Env, Activity);
			if (Availability != google_play_services::kAvailabilityAvailable)
			{
				static bool bUpdateRequested = false;
				if (!bUpdateRequested && Availability == google_play_services::kAvailabilityUnavailableUpdateRequired)
				{
					bUpdateRequested = true;
					(void)google_play_services::MakeAvailable(Env, Activity);
				}
				OutError = FEFBError::NotAvailable(EEFBService::App, TEXT("Google Play services unavailable. Restart after updating to use native services."));
				return nullptr;
			}
#endif
#endif
			ConfigureAppCheckProviderBeforeCreate(Options.ProjectId, Key);
			bOwnsApp = true;
#if PLATFORM_ANDROID
			NativeApp = bIsDefault
				? (bUsePackagedConfig ? firebase::App::Create(Env, Activity) : firebase::App::Create(NativeOpts, Env, Activity))
				: firebase::App::Create(NativeOpts, NameUtf8.c_str(), Env, Activity);
#else
			NativeApp = bIsDefault
				? (bUsePackagedConfig ? firebase::App::Create() : firebase::App::Create(NativeOpts))
				: firebase::App::Create(NativeOpts, NameUtf8.c_str());
#endif
		}
	}
	catch (const std::exception&)
	{
		OutError = FEFBError::Make(EEFBService::App, EFBResultCodes::Internal, TEXT("Native Firebase app initialization failed."));
		return nullptr;
	}

	if (!NativeApp)
	{
		OutError = FEFBError::Make(EEFBService::App, EFBResultCodes::Internal, TEXT("firebase::App::Create returned null."));
		return nullptr;
	}

	// A stale package must not silently initialize a different environment.
	if (!MatchesOptions(NativeApp))
	{
		if (bOwnsApp) delete NativeApp;
		return nullptr;
	}

	FAppSlot& Slot = Apps.FindOrAdd(Key);
	Slot.App = NativeApp;
	Slot.bOwnsApp = bOwnsApp;
	OutError = FEFBError::Ok(EEFBService::App);
	return NativeApp;
}

#if WITH_EFB_AUTH
firebase::auth::Auth* FEFBAppRegistry::GetAuth(const FString& AppName, const FEFBEmulatorConfig& Emulator)
{
	FScopeLock Lock(&Mutex);
	FAppSlot* Slot = Apps.Find(AppName.IsEmpty() ? TEXT("[DEFAULT]") : AppName);
	if (!Slot || !Slot->App) return nullptr;

	try
	{
		firebase::InitResult InitRes = firebase::kInitResultSuccess;
		firebase::auth::Auth* Auth = Slot->Auth ? Slot->Auth : firebase::auth::Auth::GetAuth(Slot->App, &InitRes);
		if (!Auth || InitRes != firebase::kInitResultSuccess) return nullptr;
		Slot->Auth = Auth;

		if (!Slot->bAuthEmulatorConfigured && Emulator.bEnabled && EFBLog::IsDevFeaturesAllowed() && Emulator.AuthPort > 0)
		{
			Auth->UseEmulator(EFBFutureBridge::ToStdString(Emulator.Host), static_cast<uint32_t>(Emulator.AuthPort));
			Slot->bAuthEmulatorConfigured = true;
		}
		return Auth;
	}
	catch (const std::exception& Ex)
	{
		UE_LOG(LogExtendedFirebase, Error, TEXT("Native Auth initialization exception: %hs"), Ex.what());
		return nullptr;
	}
}
#endif

#if WITH_EFB_FIRESTORE
firebase::firestore::Firestore* FEFBAppRegistry::GetFirestore(const FString& AppName, const FString& DatabaseId, const FEFBEmulatorConfig& Emulator)
{
	FScopeLock Lock(&Mutex);
	FAppSlot* Slot = Apps.Find(AppName.IsEmpty() ? TEXT("[DEFAULT]") : AppName);
	if (!Slot || !Slot->App) return nullptr;

	const FString DbKey = DatabaseId.IsEmpty() ? TEXT("(default)") : DatabaseId;
	if (firebase::firestore::Firestore** Cached = Slot->Firestores.Find(DbKey))
	{
		return *Cached;
	}

	try
	{
		firebase::InitResult InitRes = firebase::kInitResultSuccess;
		firebase::firestore::Firestore* Fs = DbKey == TEXT("(default)")
			? firebase::firestore::Firestore::GetInstance(Slot->App, &InitRes)
			: firebase::firestore::Firestore::GetInstance(Slot->App, EFBFutureBridge::ToStdString(DbKey).c_str(), &InitRes);

		if (!Fs || InitRes != firebase::kInitResultSuccess) return nullptr;

		if (!Slot->ConfiguredFirestoreDbs.Contains(DbKey))
		{
			firebase::firestore::Settings NativeSettings = Fs->settings();
			if (const UEFBSettings* Settings = UEFBSettings::Get())
			{
				NativeSettings.set_persistence_enabled(Settings->bEnableOfflinePersistence);
				NativeSettings.set_cache_size_bytes(static_cast<int64_t>(FMath::Max<int64>(1048576, Settings->CacheSizeBytes)));
			}
			if (Emulator.bEnabled && EFBLog::IsDevFeaturesAllowed() && Emulator.FirestorePort > 0)
			{
				const FString HostPort = FString::Printf(TEXT("%s:%d"), *Emulator.Host, Emulator.FirestorePort);
				NativeSettings.set_host(EFBFutureBridge::ToStdString(HostPort));
				NativeSettings.set_ssl_enabled(false);
			}
			Fs->set_settings(NativeSettings);
			Slot->ConfiguredFirestoreDbs.Add(DbKey);
		}

		Slot->Firestores.Add(DbKey, Fs);
		return Fs;
	}
	catch (const std::exception& Ex)
	{
		UE_LOG(LogExtendedFirebase, Error, TEXT("Native Firestore initialization exception: %hs"), Ex.what());
		return nullptr;
	}
}

firebase::firestore::Firestore* FEFBAppRegistry::DetachFirestoreForClearPersistence(const FString& AppName, const FString& DatabaseId)
{
	FScopeLock Lock(&Mutex);
	FAppSlot* Slot = Apps.Find(AppName.IsEmpty() ? TEXT("[DEFAULT]") : AppName);
	if (!Slot) return nullptr;
	const FString DbKey = DatabaseId.IsEmpty() ? TEXT("(default)") : DatabaseId;
	firebase::firestore::Firestore* Found = nullptr;
	Slot->Firestores.RemoveAndCopyValue(DbKey, Found);
	Slot->ConfiguredFirestoreDbs.Remove(DbKey);
	return Found;
}
#endif

#if WITH_EFB_DATABASE
firebase::database::Database* FEFBAppRegistry::GetDatabase(const FString& AppName, const FString& DatabaseUrl, const FString& ProjectId, const FEFBEmulatorConfig& Emulator)
{
	FScopeLock Lock(&Mutex);
	FAppSlot* Slot = Apps.Find(AppName.IsEmpty() ? TEXT("[DEFAULT]") : AppName);
	if (!Slot || !Slot->App) return nullptr;

	FString EffectiveUrl = DatabaseUrl;
	if (Emulator.bEnabled && EFBLog::IsDevFeaturesAllowed() && Emulator.DatabasePort > 0 && !ProjectId.IsEmpty())
	{
		if (!EffectiveUrl.StartsWith(TEXT("http://127.0.0.1")) && !EffectiveUrl.StartsWith(TEXT("http://localhost")))
		{
			EffectiveUrl = FString::Printf(TEXT("http://%s:%d/?ns=%s-default-rtdb"), *Emulator.Host, Emulator.DatabasePort, *ProjectId);
		}
		// Firebase C++ SDK has no Database::UseEmulator() and desktop builds abort/AV on plain http:// emulator URLs (§8.4).
		// Return nullptr so UEFBDatabaseSubsystem seamlessly falls back to FEFBRestDatabaseBackend against the RTDB emulator.
		UE_LOG(LogExtendedFirebase, Warning, TEXT("Native RTDB C++ SDK does not support plain HTTP emulator URLs (%s); falling back to REST backend for RTDB emulator."), *EffectiveUrl);
		return nullptr;
	}

	if (firebase::database::Database** Cached = Slot->Databases.Find(EffectiveUrl))
	{
		return *Cached;
	}

	try
	{
		firebase::InitResult InitRes = firebase::kInitResultSuccess;
		firebase::database::Database* Db = EffectiveUrl.IsEmpty()
			? firebase::database::Database::GetInstance(Slot->App, &InitRes)
			: firebase::database::Database::GetInstance(Slot->App, EFBFutureBridge::ToStdString(EffectiveUrl).c_str(), &InitRes);

		if (!Db || InitRes != firebase::kInitResultSuccess) return nullptr;

		if (!Slot->ConfiguredDatabaseUrls.Contains(EffectiveUrl))
		{
			if (const UEFBSettings* Settings = UEFBSettings::Get())
			{
				Db->set_persistence_enabled(Settings->bEnableDatabasePersistence);
			}
			Slot->ConfiguredDatabaseUrls.Add(EffectiveUrl);
		}
		Slot->Databases.Add(EffectiveUrl, Db);
		return Db;
	}
	catch (const std::exception& Ex)
	{
		UE_LOG(LogExtendedFirebase, Error, TEXT("Native Database initialization exception: %hs"), Ex.what());
		return nullptr;
	}
}
#endif

#if WITH_EFB_STORAGE
firebase::storage::Storage* FEFBAppRegistry::GetStorage(const FString& AppName, const FString& Bucket, const FEFBEmulatorConfig& Emulator)
{
	FScopeLock Lock(&Mutex);
	FAppSlot* Slot = Apps.Find(AppName.IsEmpty() ? TEXT("[DEFAULT]") : AppName);
	if (!Slot || !Slot->App) return nullptr;

	FString BucketUrl;
	if (!Bucket.IsEmpty())
	{
		BucketUrl = Bucket.StartsWith(TEXT("gs://")) ? Bucket : (TEXT("gs://") + Bucket);
	}

	if (firebase::storage::Storage** Cached = Slot->Storages.Find(BucketUrl))
	{
		return *Cached;
	}

	try
	{
		firebase::InitResult InitRes = firebase::kInitResultSuccess;
		firebase::storage::Storage* St = BucketUrl.IsEmpty()
			? firebase::storage::Storage::GetInstance(Slot->App, &InitRes)
			: firebase::storage::Storage::GetInstance(Slot->App, EFBFutureBridge::ToStdString(BucketUrl).c_str(), &InitRes);
		if (!St || InitRes != firebase::kInitResultSuccess) return nullptr;

		if (!Slot->ConfiguredStorageBuckets.Contains(BucketUrl))
		{
			// firebase/storage.h requires UseEmulator() before invoking any other methods on a new Storage instance.
			if (Emulator.bEnabled && EFBLog::IsDevFeaturesAllowed() && Emulator.StoragePort > 0)
			{
				St->UseEmulator(EFBFutureBridge::ToStdString(Emulator.Host), Emulator.StoragePort);
			}
			if (const UEFBSettings* Settings = UEFBSettings::Get())
			{
				St->set_max_upload_retry_time(Settings->UploadMaxRetrySeconds);
				St->set_max_download_retry_time(Settings->DownloadMaxRetrySeconds);
				St->set_max_operation_retry_time(Settings->OperationMaxRetrySeconds);
			}
			Slot->ConfiguredStorageBuckets.Add(BucketUrl);
		}
		Slot->Storages.Add(BucketUrl, St);
		return St;
	}
	catch (const std::exception& Ex)
	{
		UE_LOG(LogExtendedFirebase, Error, TEXT("Native Storage initialization exception: %hs"), Ex.what());
		return nullptr;
	}
}
#endif

#if WITH_EFB_FUNCTIONS
firebase::functions::Functions* FEFBAppRegistry::GetFunctions(const FString& AppName, const FString& Region, const FEFBEmulatorConfig& Emulator)
{
	FScopeLock Lock(&Mutex);
	FAppSlot* Slot = Apps.Find(AppName.IsEmpty() ? TEXT("[DEFAULT]") : AppName);
	if (!Slot || !Slot->App) return nullptr;

	const FString RegionKey = Region.IsEmpty() ? TEXT("us-central1") : Region;
	if (firebase::functions::Functions** Cached = Slot->Functions.Find(RegionKey))
	{
		return *Cached;
	}

	try
	{
		firebase::InitResult InitRes = firebase::kInitResultSuccess;
		firebase::functions::Functions* Fn = firebase::functions::Functions::GetInstance(Slot->App, EFBFutureBridge::ToStdString(RegionKey).c_str(), &InitRes);
		if (!Fn || InitRes != firebase::kInitResultSuccess) return nullptr;

		if (!Slot->ConfiguredFunctionRegions.Contains(RegionKey))
		{
			if (Emulator.bEnabled && EFBLog::IsDevFeaturesAllowed() && Emulator.FunctionsPort > 0)
			{
				const FString Origin = FString::Printf(TEXT("http://%s:%d"), *Emulator.Host, Emulator.FunctionsPort);
				Fn->UseFunctionsEmulator(EFBFutureBridge::ToStdString(Origin).c_str());
			}
			Slot->ConfiguredFunctionRegions.Add(RegionKey);
		}
		Slot->Functions.Add(RegionKey, Fn);
		return Fn;
	}
	catch (const std::exception& Ex)
	{
		UE_LOG(LogExtendedFirebase, Error, TEXT("Native Functions initialization exception: %hs"), Ex.what());
		return nullptr;
	}
}
#endif

#if WITH_EFB_REMOTE_CONFIG
firebase::remote_config::RemoteConfig* FEFBAppRegistry::GetRemoteConfig(const FString& AppName)
{
	FScopeLock Lock(&Mutex);
	FAppSlot* Slot = Apps.Find(AppName.IsEmpty() ? TEXT("[DEFAULT]") : AppName);
	if (!Slot || !Slot->App) return nullptr;
	if (Slot->RemoteConfig) return Slot->RemoteConfig;
	try
	{
		Slot->RemoteConfig = firebase::remote_config::RemoteConfig::GetInstance(Slot->App);
		return Slot->RemoteConfig;
	}
	catch (const std::exception& Ex)
	{
		UE_LOG(LogExtendedFirebase, Error, TEXT("Native RemoteConfig initialization exception: %hs"), Ex.what());
		return nullptr;
	}
}
#endif

#if WITH_EFB_INSTALLATIONS && (PLATFORM_ANDROID || PLATFORM_IOS)
firebase::installations::Installations* FEFBAppRegistry::GetInstallations(const FString& AppName)
{
	FScopeLock Lock(&Mutex);
	FAppSlot* Slot = Apps.Find(AppName.IsEmpty() ? TEXT("[DEFAULT]") : AppName);
	if (!Slot || !Slot->App) return nullptr;
	if (!Slot->Installations)
	{
		Slot->Installations = firebase::installations::Installations::GetInstance(Slot->App);
	}
	return Slot->Installations;
}
#endif

#if WITH_EFB_APP_CHECK
firebase::app_check::AppCheck* FEFBAppRegistry::GetAppCheck(const FString& AppName)
{
	FScopeLock Lock(&Mutex);
	FAppSlot* Slot = Apps.Find(AppName.IsEmpty() ? TEXT("[DEFAULT]") : AppName);
	if (!Slot || !Slot->App) return nullptr;
	if (Slot->AppCheck) return Slot->AppCheck;
	try
	{
		Slot->AppCheck = firebase::app_check::AppCheck::GetInstance(Slot->App);
		return Slot->AppCheck;
	}
	catch (const std::exception& Ex)
	{
		UE_LOG(LogExtendedFirebase, Error, TEXT("Native AppCheck initialization exception: %hs"), Ex.what());
		return nullptr;
	}
}
#endif

#endif // WITH_EXTENDEDFIREBASE_SDK
