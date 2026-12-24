// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBTypes.h"
#include "Settings/EFDeveloperSettings.h"
#include "EFBAdminSettings.generated.h"

/**
 * Project Settings > Extended Framework > Extended Firebase Admin (§6.3, §9.2).
 *
 * No field holds a secret. Credentials come from -FirebaseServiceAccountPath,
 * FIREBASE_SERVICE_ACCOUNT_JSON, GOOGLE_APPLICATION_CREDENTIALS, the metadata server,
 * FEFCredentialStore (editor/tools) or the emulator.
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Extended Firebase Admin"))
class EXTENDEDFIREBASESHARED_API UEFBAdminSettings : public UEFDeveloperSettings
{
	GENERATED_BODY()

public:
	UEFBAdminSettings();

	static const UEFBAdminSettings* Get() { return GetDefault<UEFBAdminSettings>(); }

	UPROPERTY(config, EditAnywhere, Category = "Admin")
	bool bEnableAdmin = false;

	/** Editor only: allow Admin subsystems inside PIE clients / standalone PIE for single-process testing (§9.1). */
	UPROPERTY(config, EditAnywhere, Category = "Admin")
	bool bAllowAdminInPIEClients = false;

	UPROPERTY(config, EditAnywhere, Category = "Admin|Credentials")
	EEFBAdminCredentialSource CredentialSource = EEFBAdminCredentialSource::Auto;

	/** Service account email used for keyless IAM signing (signJwt/signBlob/generateIdToken, §9.2). */
	UPROPERTY(config, EditAnywhere, Category = "Admin|Credentials")
	FString ServiceAccountEmail;

	UPROPERTY(config, EditAnywhere, Category = "Admin|Overrides")
	FString ProjectIdOverride;

	UPROPERTY(config, EditAnywhere, Category = "Admin|Overrides")
	FString DatabaseUrlOverride;

	UPROPERTY(config, EditAnywhere, Category = "Admin|Overrides")
	FString StorageBucketOverride;

	/** OAuth2 scopes requested for service-account tokens (§9.3). */
	UPROPERTY(config, EditAnywhere, Category = "Admin|Tokens")
	TArray<FString> OAuthScopes;

	UPROPERTY(config, EditAnywhere, Category = "Admin|Tokens", meta = (ClampMin = "30.0", Units = "Seconds"))
	float TokenRefreshMarginSeconds = 300.f;

	UPROPERTY(config, EditAnywhere, Category = "Admin|Tokens", meta = (ClampMin = "60.0", Units = "Seconds"))
	float KeyCacheFallbackSeconds = 3600.f;

	UPROPERTY(config, EditAnywhere, Category = "Admin|Requests", meta = (ClampMin = "1.0", Units = "Seconds"))
	float RequestTimeoutSeconds = 30.f;

	/** Allowed clock skew in seconds when verifying ID tokens and App Check tokens (0 by default, §9.4). */
	UPROPERTY(config, EditAnywhere, Category = "Admin|Verification", meta = (ClampMin = "0.0", Units = "Seconds"))
	float ClockSkewSeconds = 0.f;
};
