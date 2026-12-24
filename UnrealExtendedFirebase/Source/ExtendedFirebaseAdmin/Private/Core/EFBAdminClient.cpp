// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Core/EFBAdminClient.h"

#include "EFBAdminSettings.h"
#include "EFBSettings.h"

TSharedRef<FEFBAdminClient> FEFBAdminClient::Create(const FEFBAdminClientConfig& Config)
{
	TSharedRef<FEFBAdminClient> Client = MakeShareable(new FEFBAdminClient(Config));
	if (Config.bRegisterStatusReporter)
	{
		Client->TokenManager->RegisterStatusReporter();
	}
	return Client;
}

TSharedPtr<FEFBAdminClient> FEFBAdminClient::CreateFromSettings(FEFBError& OutError, bool bRegisterStatusReporter)
{
	const UEFBAdminSettings* AdminSettings = UEFBAdminSettings::Get();
	const UEFBSettings* ClientSettings = UEFBSettings::Get();
	const FEFBAppOptions AppOpts = ClientSettings ? ClientSettings->ResolveAppOptions() : FEFBAppOptions();
	const FEFBEmulatorConfig Emulator = FEFBEmulatorConfig::FromSettingsAndEnvironment();

	const FString ProjectHint = (AdminSettings && !AdminSettings->ProjectIdOverride.IsEmpty())
		? AdminSettings->ProjectIdOverride
		: AppOpts.ProjectId;

	FEFBServiceAccountInfo Cred;
	if (!EFBAdminCredentials::Resolve(AdminSettings, ProjectHint, Emulator, Cred, OutError))
	{
		return nullptr;
	}

	FEFBAdminClientConfig Cfg;
	Cfg.Credential = Cred;
	Cfg.ProjectId = !Cred.ProjectId.IsEmpty() ? Cred.ProjectId : ProjectHint;
	Cfg.ProjectNumber = AppOpts.MessagingSenderId;
	Cfg.DatabaseUrl = (AdminSettings && !AdminSettings->DatabaseUrlOverride.IsEmpty()) ? AdminSettings->DatabaseUrlOverride : AppOpts.DatabaseUrl;
	Cfg.StorageBucket = (AdminSettings && !AdminSettings->StorageBucketOverride.IsEmpty()) ? AdminSettings->StorageBucketOverride : AppOpts.StorageBucket;
	Cfg.DefaultFirestoreDatabaseId = ClientSettings ? ClientSettings->DatabaseId : TEXT("(default)");
	Cfg.Ga4MeasurementId = ClientSettings ? ClientSettings->Ga4MeasurementId : FString();
	Cfg.bGa4UseEuEndpoint = ClientSettings ? ClientSettings->bGa4UseEuEndpoint : false;
	if (AdminSettings)
	{
		Cfg.OAuthScopes = AdminSettings->OAuthScopes;
		Cfg.TokenRefreshMarginSeconds = AdminSettings->TokenRefreshMarginSeconds;
		Cfg.KeyCacheFallbackSeconds = AdminSettings->KeyCacheFallbackSeconds;
		Cfg.ClockSkewSeconds = AdminSettings->ClockSkewSeconds;
		Cfg.RequestTimeoutSeconds = AdminSettings->RequestTimeoutSeconds;
	}
	Cfg.EmulatorConfig = Emulator;
	Cfg.bRegisterStatusReporter = bRegisterStatusReporter;

	OutError = FEFBError::Ok(EEFBService::Admin, true);
	return Create(Cfg);
}

FEFBAdminClient::FEFBAdminClient(const FEFBAdminClientConfig& Config)
	: ProjectId(!Config.ProjectId.IsEmpty() ? Config.ProjectId : Config.Credential.ProjectId)
	, Clock(Config.Clock.IsValid() ? Config.Clock.ToSharedRef() : FEFBServerClock::GetDefaultClock())
	, ServerClock(Config.ServerClock.IsValid() ? Config.ServerClock.ToSharedRef() : MakeShared<FEFBServerClock>(Clock))
	, TokenManager(MakeShared<FEFBAdminTokenManager>(
		Config.Credential,
		Config.OAuthScopes,
		Config.TokenRefreshMarginSeconds,
		Clock,
		ServerClock))
	, RestClient(MakeShared<FEFBRestClient>(FEFBRestClientConfig{
		ProjectId,
		Config.EmulatorConfig,
		TokenManager->CreateAuthorizer(),
		Clock,
		ServerClock,
		32,
		3,
		Config.RequestTimeoutSeconds,
		5,
		30.0,
		true
	}))
{
	const bool bAuthEmulator = Config.EmulatorConfig.IsServiceEmulated(EEFBService::Auth);

	AuthService = MakeUnique<FEFBAdminAuth>(
		ProjectId,
		TokenManager,
		RestClient,
		bAuthEmulator,
		Config.ClockSkewSeconds,
		Config.KeyCacheFallbackSeconds,
		Clock);

	FirestoreService = MakeUnique<FEFBAdminFirestore>(
		ProjectId,
		RestClient,
		Config.DefaultFirestoreDatabaseId);

	DatabaseService = MakeUnique<FEFBAdminDatabase>(
		Config.DatabaseUrl,
		RestClient,
		Clock);

	StorageService = MakeUnique<FEFBAdminStorage>(
		Config.StorageBucket,
		TokenManager,
		RestClient);

	MessagingService = MakeUnique<FEFBAdminMessaging>(
		ProjectId,
		RestClient);

	RemoteConfigService = MakeUnique<FEFBAdminRemoteConfig>(
		ProjectId,
		RestClient);

	AppCheckService = MakeUnique<FEFBAdminAppCheck>(
		ProjectId,
		Config.ProjectNumber,
		TokenManager,
		RestClient,
		Config.ClockSkewSeconds,
		Clock);

	AnalyticsService = MakeUnique<FEFBAdminAnalytics>(
		Config.Ga4MeasurementId,
		Config.bGa4UseEuEndpoint,
		RestClient,
		Config.Ga4ApiSecretOverride);
}

FEFBAdminClient::~FEFBAdminClient()
{
	Shutdown();
}

void FEFBAdminClient::Shutdown()
{
	RestClient->Shutdown();
	TokenManager->Shutdown();
}
