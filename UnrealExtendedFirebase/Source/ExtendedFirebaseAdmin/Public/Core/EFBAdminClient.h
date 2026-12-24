// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBAdminCredentials.h"
#include "Core/EFBAdminTokenManager.h"
#include "EFBEmulator.h"
#include "EFBRestClient.h"
#include "Services/EFBAdminServices.h"

/** Configuration for constructing an FEFBAdminClient directly in C++ tools, servers, or tests (§9.6). */
struct EXTENDEDFIREBASEADMIN_API FEFBAdminClientConfig
{
	FEFBServiceAccountInfo Credential;
	FString ProjectId;
	FString ProjectNumber;
	FString DatabaseUrl;
	FString StorageBucket;
	FString DefaultFirestoreDatabaseId = TEXT("(default)");
	FString Ga4MeasurementId;
	bool bGa4UseEuEndpoint = false;
	FString Ga4ApiSecretOverride;
	TArray<FString> OAuthScopes;
	double TokenRefreshMarginSeconds = 300.0;
	double KeyCacheFallbackSeconds = 3600.0;
	double ClockSkewSeconds = 0.0;
	float RequestTimeoutSeconds = 30.f;
	FEFBEmulatorConfig EmulatorConfig;
	TSharedPtr<IEFBClock> Clock;
	TSharedPtr<FEFBServerClock> ServerClock;
	bool bRegisterStatusReporter = false;
};

/**
 * Self-contained Firebase Admin client owning credentials, token manager, REST client,
 * and all 8 Admin services (§9.6).
 *
 * Usable directly in Editor tools, commandlets, servers, and tests without a UGameInstance.
 */
class EXTENDEDFIREBASEADMIN_API FEFBAdminClient : public TSharedFromThis<FEFBAdminClient>
{
public:
	static TSharedRef<FEFBAdminClient> Create(const FEFBAdminClientConfig& Config);
	static TSharedPtr<FEFBAdminClient> CreateFromSettings(FEFBError& OutError, bool bRegisterStatusReporter = false);

	~FEFBAdminClient();

	FEFBAdminClient(const FEFBAdminClient&) = delete;
	FEFBAdminClient& operator=(const FEFBAdminClient&) = delete;

	void Shutdown();

	const FString& GetProjectId() const { return ProjectId; }
	const FEFBServiceAccountInfo& GetCredential() const { return TokenManager->GetCredential(); }

	TSharedRef<FEFBAdminTokenManager> GetTokenManager() const { return TokenManager; }
	TSharedRef<FEFBRestClient> GetRestClient() const { return RestClient; }
	TSharedRef<FEFBServerClock> GetServerClock() const { return ServerClock; }

	FEFBAdminAuth& Auth() { return *AuthService; }
	FEFBAdminFirestore& Firestore() { return *FirestoreService; }
	FEFBAdminDatabase& Database() { return *DatabaseService; }
	FEFBAdminStorage& Storage() { return *StorageService; }
	FEFBAdminMessaging& Messaging() { return *MessagingService; }
	FEFBAdminRemoteConfig& RemoteConfig() { return *RemoteConfigService; }
	FEFBAdminAppCheck& AppCheck() { return *AppCheckService; }
	FEFBAdminAnalytics& Analytics() { return *AnalyticsService; }

private:
	explicit FEFBAdminClient(const FEFBAdminClientConfig& Config);

	FString ProjectId;
	TSharedRef<IEFBClock> Clock;
	TSharedRef<FEFBServerClock> ServerClock;
	TSharedRef<FEFBAdminTokenManager> TokenManager;
	TSharedRef<FEFBRestClient> RestClient;

	TUniquePtr<FEFBAdminAuth> AuthService;
	TUniquePtr<FEFBAdminFirestore> FirestoreService;
	TUniquePtr<FEFBAdminDatabase> DatabaseService;
	TUniquePtr<FEFBAdminStorage> StorageService;
	TUniquePtr<FEFBAdminMessaging> MessagingService;
	TUniquePtr<FEFBAdminRemoteConfig> RemoteConfigService;
	TUniquePtr<FEFBAdminAppCheck> AppCheckService;
	TUniquePtr<FEFBAdminAnalytics> AnalyticsService;
};
