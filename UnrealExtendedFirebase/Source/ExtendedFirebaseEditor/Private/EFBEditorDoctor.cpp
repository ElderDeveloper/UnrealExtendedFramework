// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBEditorDoctor.h"

#include "Analytics/EFAnalyticsSettings.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Core/EFBAdminClient.h"
#include "Credentials/EFCredentialStore.h"
#include "EFBAdminSettings.h"
#include "EFBBuildSettings.h"
#include "EFBCookSecurityCheck.h"
#include "EFBEmulator.h"
#include "EFBSettings.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Http/EFHttpClient.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Platform/EFPlatformSettings.h"

#ifndef WITH_EXTENDEDFIREBASE_SDK
#define WITH_EXTENDEDFIREBASE_SDK 0
#endif
#ifndef EFB_SDK_VERSION
#define EFB_SDK_VERSION 0
#endif

TArray<FEFBDoctorCheck> FEFBEditorDoctor::RunAllChecks(const FString& ProjectDirOverride)
{
	TArray<FEFBDoctorCheck> Checks;
	const FString ProjectDir = ProjectDirOverride.IsEmpty() ? FPaths::ProjectDir() : ProjectDirOverride;

	const UEFBSettings* Settings = UEFBSettings::Get();
	const UEFBBuildSettings* BuildSettings = UEFBBuildSettings::Get();
	const UEFBAdminSettings* AdminSettings = UEFBAdminSettings::Get();

	// 1. SDK & Compiled Services (§5.4, §13)
	{
		const FString EnvSdk = FPlatformMisc::GetEnvironmentVariable(TEXT("FIREBASE_CPP_SDK_DIR"));
		TSharedPtr<IPlugin> SelfPlugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedFirebase"));
		const FString DropInSdk = SelfPlugin.IsValid()
			? (SelfPlugin->GetBaseDir() / TEXT("Source") / TEXT("ThirdParty") / TEXT("ExtendedFirebaseLibrary") / TEXT("SDK") / TEXT("include") / TEXT("firebase") / TEXT("version.h"))
			: FString();
		const bool bDropInPresent = !DropInSdk.IsEmpty() && IFileManager::Get().FileExists(*DropInSdk);

		if (WITH_EXTENDEDFIREBASE_SDK)
		{
			Checks.Add({ EEFBDoctorSeverity::Ok, TEXT("SDK"),
				FString::Printf(TEXT("Firebase C++ SDK linked (version=%d). Compiled services: %s."),
					EFB_SDK_VERSION, *FString::Join(UEFBBuildSettings::GetCompiledServiceNames(), TEXT(", "))) });
		}
		else
		{
			Checks.Add({ EEFBDoctorSeverity::Info, TEXT("SDK"),
				FString::Printf(TEXT("Running SDK-free REST build (WITH_EXTENDEDFIREBASE_SDK=0). DropInSDK=%s, FIREBASE_CPP_SDK_DIR=%s."),
					bDropInPresent ? TEXT("present") : TEXT("absent"), EnvSdk.IsEmpty() ? TEXT("unset") : TEXT("set")) });
		}
	}

	// 2. Build Settings mismatches & Desktop Shipping Native warning (§4.3, §5.3, §13)
	if (BuildSettings)
	{
		for (const FString& Mismatch : BuildSettings->FindRebuildMismatches())
		{
			Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("BuildSettings"), Mismatch });
		}

		if (BuildSettings->Win64Backend.Equals(TEXT("Native"), ESearchCase::IgnoreCase)
			|| BuildSettings->MacBackend.Equals(TEXT("Native"), ESearchCase::IgnoreCase))
		{
			Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("BackEnd"),
				TEXT("Desktop target (Win64/Mac) is set to Native. Google treats desktop C++ SDK as beta/dev-only; REST (Auto) is recommended for Shipping desktop builds (§4.3, D2). On Win64, SDK 14.2.0 also requires MSVC 14.44+ (D21).") });
		}
	}

	// 2b. MSVC toolset check on Win64 (D21: Firebase C++ SDK 14.2.0 requires MSVC 14.44+ / _MSC_FULL_VER >= 194400000)
#if PLATFORM_WINDOWS && defined(_MSC_FULL_VER)
	{
		const bool bNeedsModernMsvc = (WITH_EXTENDEDFIREBASE_SDK != 0)
			|| (BuildSettings && BuildSettings->Win64Backend.Equals(TEXT("Native"), ESearchCase::IgnoreCase));
		if (bNeedsModernMsvc && _MSC_FULL_VER < 194400000)
		{
			Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Toolchain"),
				FString::Printf(TEXT("Compiled with MSVC _MSC_FULL_VER=%d (< 194400000 / 14.44). Firebase C++ SDK 14.2.0 static libraries require MSVC 14.44+ (D21)."), _MSC_FULL_VER) });
		}
		else
		{
			Checks.Add({ EEFBDoctorSeverity::Info, TEXT("Toolchain"),
				FString::Printf(TEXT("MSVC _MSC_FULL_VER=%d (SDK 14.2.0 requirement >= 194400000 satisfied: %s)."),
					_MSC_FULL_VER, (_MSC_FULL_VER >= 194400000) ? TEXT("yes") : TEXT("no")) });
		}
	}
#endif

	// 3. Engine Firebase plugin conflict check (§5.9, §13)
	if (TSharedPtr<IPlugin> EngineFirebase = IPluginManager::Get().FindPlugin(TEXT("Firebase")))
	{
		if (EngineFirebase->IsEnabled())
		{
			Checks.Add({ EEFBDoctorSeverity::Error, TEXT("PluginConflict"),
				TEXT("Engine 'Firebase' plugin is enabled alongside UnrealExtendedFirebase. Disable the engine Firebase plugin to avoid duplicate mobile SDK symbols (§5.9).") });
		}
	}

	// 4. Environment & App Options checks (§13, §15.2)
	if (Settings)
	{
		if (Settings->Environments.Num() == 0)
		{
			Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Config"),
				TEXT("No Firebase environments are configured in UEFBSettings::Environments. Import google-services.json, GoogleService-Info.plist or Web config JSON.") });
		}
		else
		{
			for (const TPair<FString, FEFBAppOptions>& Pair : Settings->Environments)
			{
				const FString& EnvName = Pair.Key;
				const FEFBAppOptions& Opts = Pair.Value;
				if (Opts.ProjectId.IsEmpty() || Opts.ApiKey.IsEmpty())
				{
					Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Config"),
						FString::Printf(TEXT("Environment '%s' is missing ProjectId or ApiKey."), *EnvName) });
				}
				if (Settings->bEnablePlatformProvider && Settings->bEnableCloudStorageFeature && Opts.StorageBucket.IsEmpty())
				{
					Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Config"),
						FString::Printf(TEXT("Environment '%s' has Platform CloudStorage enabled but StorageBucket is empty."), *EnvName) });
				}
				if (Settings->bEnablePlatformProvider && Settings->bEnablePresenceFeature && Opts.DatabaseUrl.IsEmpty())
				{
					Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Config"),
						FString::Printf(TEXT("Environment '%s' has Platform Presence enabled but DatabaseUrl is empty."), *EnvName) });
				}
			}
		}

		// App Check shipping readiness (§8.8, §13)
		if (Settings->bEnableAppCheck)
		{
			Checks.Add({ EEFBDoctorSeverity::Info, TEXT("AppCheck"),
				TEXT("App Check is enabled. Remember desktop builds have no hardware attestation provider and must register a Custom provider via UEFBAppCheckSubsystem::SetCustomProvider() before enforcing App Check (§8.8).") });
		}

		// Remote Config interval & Presence heartbeat checks for Shipping (§11.10, §13)
		if (Settings->MinimumFetchIntervalSeconds < 43200.f)
		{
			Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("RemoteConfig"),
				FString::Printf(TEXT("MinimumFetchIntervalSeconds is %.0fs (< 12h / 43200s). Shipping builds enforce a 12-hour minimum to avoid Remote Config throttling & billing spikes (§8.7, §15.3)."), Settings->MinimumFetchIntervalSeconds) });
		}
		if (Settings->bEnablePlatformProvider && Settings->bEnablePresenceFeature && Settings->PresenceHeartbeatSeconds < 30.f)
		{
			Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Presence"),
				FString::Printf(TEXT("PresenceHeartbeatSeconds is %.0fs (< 30s). Short intervals increase Realtime Database download costs in Shipping (§11.10, §13)."), Settings->PresenceHeartbeatSeconds) });
		}
	}

	// 5. Platform ProviderOrder check (§10.1, §13)
	if (const UEFPlatformSettings* PlatSettings = UEFPlatformSettings::Get())
	{
		const int32 FbIdx = PlatSettings->ProviderOrder.IndexOfByKey(FName(TEXT("Firebase")));
		const int32 LocalIdx = PlatSettings->ProviderOrder.IndexOfByKey(FName(TEXT("Local")));
		if (Settings && Settings->bEnablePlatformProvider)
		{
			if (FbIdx == INDEX_NONE || (LocalIdx != INDEX_NONE && FbIdx > LocalIdx))
			{
				Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Platform"),
					TEXT("UEFPlatformSettings::ProviderOrder lists 'Firebase' after 'Local' (or omits it). Place 'Firebase' before 'Local' so Firebase serves enabled features (§10.1).") });
			}
			else
			{
				Checks.Add({ EEFBDoctorSeverity::Ok, TEXT("Platform"), TEXT("Firebase precedes Local in UEFPlatformSettings::ProviderOrder.") });
			}
		}
	}

	// 6. Messaging channels forwarded to Analytics check (§8.10, §13)
	if (const UEFAnalyticsSettings* AnalyticsSettings = UEFAnalyticsSettings::Get())
	{
		for (const FGameplayTag& Tag : AnalyticsSettings->ForwardedMessageChannels)
		{
			const FString TagStr = Tag.ToString();
			if (TagStr.StartsWith(TEXT("Extended.Firebase.Messaging")) || TagStr == TEXT("Extended.Firebase"))
			{
				Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Privacy"),
					FString::Printf(TEXT("Analytics ForwardedMessageChannels includes '%s', which forwards Messaging payloads to analytics (§8.10)."), *TagStr) });
			}
		}
	}

	// 7. Admin PIE clients warning (§9.1, §13)
	if (AdminSettings && AdminSettings->bAllowAdminInPIEClients)
	{
		Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Admin"),
			TEXT("UEFBAdminSettings::bAllowAdminInPIEClients is enabled (editor-only convenience; ignored in packaged clients).") });
	}

	// 8. HTTPS certificate verification cvar & Engine.ini [HTTP] bVerifyPeer / [Core.Log] LogHttp checks (§13, §14 item 8, R20)
	if (IConsoleVariable* VerifyPeerVar = IConsoleManager::Get().FindConsoleVariable(TEXT("n.VerifyPeer")))
	{
		if (VerifyPeerVar->GetInt() == 0)
		{
			Checks.Add({ EEFBDoctorSeverity::Error, TEXT("Transport"),
				TEXT("Console variable n.VerifyPeer is 0 (TLS certificate verification disabled). Every Firebase REST call is exposed to MITM attacks (§13, §14).") });
		}
	}
	{
		TArray<FString> EngineInis;
		EngineInis.Add(ProjectDir / TEXT("Config") / TEXT("DefaultEngine.ini"));
		TArray<FString> PlatDirs;
		IFileManager::Get().FindFiles(PlatDirs, *(ProjectDir / TEXT("Config") / TEXT("*")), false, true);
		for (const FString& P : PlatDirs)
		{
			EngineInis.Add(ProjectDir / TEXT("Config") / P / (P + TEXT("Engine.ini")));
		}
		for (const FString& EngineIni : EngineInis)
		{
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *EngineIni)) continue;
			TArray<FString> Lines;
			Text.ParseIntoArrayLines(Lines);
			FString Section;
			for (const FString& RawLine : Lines)
			{
				const FString Line = RawLine.TrimStartAndEnd();
				if (Line.IsEmpty() || Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("#"))) continue;
				if (Line.StartsWith(TEXT("["))) { Section = Line; continue; }
				if (Section.Equals(TEXT("[HTTP]"), ESearchCase::IgnoreCase)
					&& (Line.Equals(TEXT("bVerifyPeer=false"), ESearchCase::IgnoreCase) || Line.Equals(TEXT("bVerifyPeer=0"), ESearchCase::IgnoreCase)))
				{
					Checks.Add({ EEFBDoctorSeverity::Error, TEXT("Transport"),
						FString::Printf(TEXT("%s sets [HTTP] bVerifyPeer=false (disables TLS verification, §14)."), *EngineIni) });
				}
				if (Section.Equals(TEXT("[Core.Log]"), ESearchCase::IgnoreCase)
					&& (Line.StartsWith(TEXT("LogHttp=VeryVerbose"), ESearchCase::IgnoreCase) || Line.StartsWith(TEXT("LogHttp=Verbose"), ESearchCase::IgnoreCase)))
				{
					Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Privacy"),
						FString::Printf(TEXT("%s sets %s — verbose HTTP logging can print request headers/URLs in logs (R20, §14)."), *EngineIni, *Line) });
				}
			}
		}
	}

	// 8b. iOS entitlements check when iOS GoogleService-Info plist is present (§5.8, §13)
	{
		const FString IosBuildDir = ProjectDir / TEXT("Build") / TEXT("IOS");
		if (IFileManager::Get().FileExists(*(IosBuildDir / TEXT("GoogleService-Info.plist")))
			|| IFileManager::Get().FileExists(*(IosBuildDir / TEXT("GoogleService-Info-Shipping.plist"))))
		{
			TSharedPtr<IPlugin> SelfPlugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedFirebase"));
			const FString PluginEntitlements = SelfPlugin.IsValid()
				? (SelfPlugin->GetBaseDir() / TEXT("Resources") / TEXT("IOS") / TEXT("ExtendedFirebase.entitlements"))
				: FString();
			if (!PluginEntitlements.IsEmpty() && IFileManager::Get().FileExists(*PluginEntitlements))
			{
				Checks.Add({ EEFBDoctorSeverity::Ok, TEXT("IOS"),
					TEXT("iOS GoogleService-Info plist and plugin ExtendedFirebase.entitlements are present.") });
			}
			else
			{
				Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("IOS"),
					TEXT("iOS GoogleService-Info plist is present, but Resources/IOS/ExtendedFirebase.entitlements was not found.") });
			}
		}
	}

	// 9. Blueprints referencing ExtendedFirebaseAdminBlueprints (§12, §13)
	if (FModuleManager::Get().IsModuleLoaded(TEXT("AssetRegistry")))
	{
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FName> AdminReferencers;
		AssetRegistry.GetReferencers(FName(TEXT("/Script/ExtendedFirebaseAdminBlueprints")), AdminReferencers);
		if (AdminReferencers.Num() > 0)
		{
			Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Blueprints"),
				FString::Printf(TEXT("%d asset(s) reference ExtendedFirebaseAdminBlueprints (desktop/server-only module). Ensure these assets are excluded from mobile/console cooks (§12, §13)."), AdminReferencers.Num()) });
		}
	}

	// 10. Credential store presence summary (never prints any secret!)
	{
		FString EnvName;
		const FEFBAppOptions ActiveOpts = Settings ? Settings->ResolveAppOptions(&EnvName) : FEFBAppOptions();
		const FString ProjId = !ActiveOpts.ProjectId.IsEmpty() ? ActiveOpts.ProjectId : TEXT("default");
		const bool bHasAdminCred = FEFCredentialStore::Has(TEXT("UnrealExtendedFirebaseAdmin"), ProjId);
		const bool bHasGa4Secret = FEFCredentialStore::Has(TEXT("UnrealExtendedFirebaseAdmin"), TEXT("Ga4Secret.") + ProjId)
			|| (Settings && !Settings->Ga4MeasurementId.IsEmpty() && FEFCredentialStore::Has(TEXT("UnrealExtendedFirebaseGa4"), Settings->Ga4MeasurementId));
		const bool bHasAppCheckDebug = FEFCredentialStore::Has(TEXT("UnrealExtendedFirebaseAdmin"), TEXT("AppCheck.") + ProjId);
		Checks.Add({ EEFBDoctorSeverity::Info, TEXT("Credentials"),
			FString::Printf(TEXT("CredentialStore (%s) for project '%s': AdminKey=%s, Ga4Secret=%s, AppCheckDebug=%s."),
				FEFCredentialStore::IsProtectedAtRest() ? TEXT("encrypted at rest") : TEXT("unencrypted file"),
				*ProjId,
				bHasAdminCred ? TEXT("stored") : TEXT("none"),
				bHasGa4Secret ? TEXT("stored") : TEXT("none"),
				bHasAppCheckDebug ? TEXT("stored") : TEXT("none")) });
	}

	// 11. On-demand cook security scan (§13)
	const TArray<FEFBCookSecurityFinding> SecurityFindings = FEFBCookSecurityCheck::ScanProject(ProjectDir, {}, /*bCheckLoadedEFSecrets=*/true);
	if (SecurityFindings.IsEmpty())
	{
		Checks.Add({ EEFBDoctorSeverity::Ok, TEXT("CookSecurity"), TEXT("No service-account keys, PEM private keys, or secrets detected in staged project directories or ini files.") });
	}
	else
	{
		for (const FEFBCookSecurityFinding& Finding : SecurityFindings)
		{
			Checks.Add({ EEFBDoctorSeverity::Error, TEXT("CookSecurity:") + Finding.Category,
				FString::Printf(TEXT("%s — %s"), *Finding.SourcePath, *Finding.Description) });
		}
	}

	return Checks;
}

int32 FEFBEditorDoctor::CountBySeverity(const TArray<FEFBDoctorCheck>& Checks, EEFBDoctorSeverity Severity)
{
	int32 Count = 0;
	for (const FEFBDoctorCheck& C : Checks)
	{
		if (C.Severity == Severity)
		{
			++Count;
		}
	}
	return Count;
}

FString FEFBEditorDoctor::FormatReport(const TArray<FEFBDoctorCheck>& Checks)
{
	FString Out;
	Out += TEXT("=== UnrealExtendedFirebase Editor Doctor ===\n");
	for (const FEFBDoctorCheck& Check : Checks)
	{
		const TCHAR* Tag = TEXT("INFO");
		switch (Check.Severity)
		{
		case EEFBDoctorSeverity::Ok:      Tag = TEXT("OK  "); break;
		case EEFBDoctorSeverity::Warning: Tag = TEXT("WARN"); break;
		case EEFBDoctorSeverity::Error:   Tag = TEXT("ERR "); break;
		default: break;
		}
		Out += FString::Printf(TEXT("[%s] [%s] %s\n"), Tag, *Check.Category, *Check.Message);
	}
	Out += FString::Printf(TEXT("Summary: %d error(s), %d warning(s), %d ok, %d info.\n"),
		CountBySeverity(Checks, EEFBDoctorSeverity::Error),
		CountBySeverity(Checks, EEFBDoctorSeverity::Warning),
		CountBySeverity(Checks, EEFBDoctorSeverity::Ok),
		CountBySeverity(Checks, EEFBDoctorSeverity::Info));
	return Out;
}

void FEFBEditorDoctor::RunAsyncConnectivityChecks(TFunction<void(const TArray<FEFBDoctorCheck>&)> OnDone)
{
	if (!OnDone)
	{
		return;
	}

	struct FProbeState
	{
		TArray<FEFBDoctorCheck> Checks;
		int32 Remaining = 0;
		TFunction<void(const TArray<FEFBDoctorCheck>&)> OnDone;
		TSharedPtr<FEFBAdminClient> AdminClientKeepAlive;

		void FinishOne()
		{
			if (--Remaining == 0 && OnDone)
			{
				auto LocalDone = MoveTemp(OnDone);
				if (AdminClientKeepAlive.IsValid())
				{
					AdminClientKeepAlive->Shutdown();
					AdminClientKeepAlive.Reset();
				}
				LocalDone(Checks);
			}
		}
	};

	TSharedRef<FProbeState> State = MakeShared<FProbeState>();
	State->OnDone = MoveTemp(OnDone);

	const FEFBEmulatorConfig Emu = FEFBEmulatorConfig::FromSettingsAndEnvironment();
	if (Emu.bEnabled)
	{
		struct FEmuTarget { const TCHAR* Name; FString Url; };
		TArray<FEmuTarget> Targets;
		if (Emu.AuthPort > 0) Targets.Add({ TEXT("Auth Emulator"), FString::Printf(TEXT("http://%s:%d/"), *Emu.Host, Emu.AuthPort) });
		if (Emu.FirestorePort > 0) Targets.Add({ TEXT("Firestore Emulator"), FString::Printf(TEXT("http://%s:%d/"), *Emu.Host, Emu.FirestorePort) });
		if (Emu.DatabasePort > 0) Targets.Add({ TEXT("Database Emulator"), FString::Printf(TEXT("http://%s:%d/.json?shallow=true"), *Emu.Host, Emu.DatabasePort) });
		if (Emu.StoragePort > 0) Targets.Add({ TEXT("Storage Emulator"), FString::Printf(TEXT("http://%s:%d/"), *Emu.Host, Emu.StoragePort) });

		State->Remaining += Targets.Num();
		for (const FEmuTarget& T : Targets)
		{
			FEFHttpRequest Req;
			Req.Verb = EEFHttpVerb::Get;
			Req.Url = T.Url;
			Req.TimeoutSeconds = 3.f;
			Req.MaxRetries = 0;
			Req.bLogFailuresAsWarnings = false;
			const FString Label(T.Name);
			FEFHttpOperation::Start(Req, [State, Label](const FEFHttpResponse& Resp)
			{
				if (Resp.StatusCode > 0)
				{
					State->Checks.Add({ EEFBDoctorSeverity::Ok, TEXT("Emulator"),
						FString::Printf(TEXT("%s reachable (HTTP %d)."), *Label, Resp.StatusCode) });
				}
				else
				{
					const FString Reason = Resp.ErrorMessage;
					State->Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("Emulator"),
						FString::Printf(TEXT("%s unreachable (%s)."), *Label, Reason.IsEmpty() ? TEXT("connection failed") : *Reason) });
				}
				State->FinishOne();
			});
		}
	}

	// Optional Admin connectivity & clock-offset probe
	FEFBError AdminErr;
	TSharedPtr<FEFBAdminClient> AdminClient = FEFBAdminClient::CreateFromSettings(AdminErr, /*bRegisterStatusReporter=*/false);
	if (AdminClient.IsValid())
	{
		State->AdminClientKeepAlive = AdminClient;
		State->Remaining += 1;
		AdminClient->GetTokenManager()->GetAccessToken(false, [State, AdminClient](const FEFBError& Err, const FString&)
		{
			if (Err.IsOk())
			{
				const FEFServiceStatus Status = AdminClient->GetTokenManager()->BuildStatus();
				const FString Scopes = Status.Details.FindRef(TEXT("Scopes"));
				const double OffsetSec = AdminClient->GetServerClock()->GetOffsetSeconds();
				State->Checks.Add({ EEFBDoctorSeverity::Ok, TEXT("AdminConnectivity"),
					FString::Printf(TEXT("Admin access token acquired cleanly (clock offset %.1fs%s)."),
						OffsetSec, Scopes.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(", scopes=%s"), *Scopes)) });
			}
			else
			{
				State->Checks.Add({ EEFBDoctorSeverity::Warning, TEXT("AdminConnectivity"),
					FString::Printf(TEXT("Admin token exchange failed: %s"), *Err.ToString()) });
			}
			State->FinishOne();
		});
	}

	if (State->Remaining == 0)
	{
		State->Checks.Add({ EEFBDoctorSeverity::Info, TEXT("Connectivity"),
			TEXT("No active emulator or Admin credentials configured to probe.") });
		State->OnDone(State->Checks);
	}
}
