// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBAdminSettings.h"
#include "EFBEmulator.h"
#include "EFBErrors.h"
#include "EFBTypes.h"

class UGameInstance;

/** Resolved Admin service account or keyless/emulator credential info (§9.2). */
struct EXTENDEDFIREBASEADMIN_API FEFBServiceAccountInfo
{
	FString ProjectId;
	FString ClientEmail;
	FString PrivateKeyId;
	FString PrivateKeyPem;
	FString TokenUri = TEXT("https://oauth2.googleapis.com/token");
	EEFBAdminCredentialSource ResolvedSource = EEFBAdminCredentialSource::Auto;
	bool bKeyless = false;
	bool bEmulator = false;

	bool HasPrivateKey() const { return !PrivateKeyPem.IsEmpty() && !ClientEmail.IsEmpty(); }
	bool IsValid() const { return bEmulator || bKeyless || HasPrivateKey(); }
};

/**
 * Admin host eligibility checks and 6-source credential loader (§9.1, §9.2).
 *
 * Never reads credentials from inside the project's Content/ or Config/ folders.
 * Rejects authorized_user and external_account JSON files with NotAvailable.
 */
namespace EFBAdminCredentials
{
	/** Credential store service name for editor/tools service-account JSON (§9.2). */
	inline constexpr const TCHAR* CredentialStoreService = TEXT("UnrealExtendedFirebaseAdmin");

	/**
	 * Enforces §9.1 host gating:
	 *  - Compiled in (WITH_EFB_ADMIN == 1)
	 *  - Dedicated servers, Editor, Commandlets, or PIE clients only when bAllowAdminInPIEClients is on
	 *  - Never game clients, listen servers or P2P hosts
	 */
	EXTENDEDFIREBASEADMIN_API bool IsHostAllowed(const UGameInstance* GameInstance, FString& OutDeniedReason);

	/** True when FilePath points inside the project's Content/ or Config/ directory (§9.1). */
	EXTENDEDFIREBASEADMIN_API bool IsPathInsideProjectContentOrConfig(const FString& FilePath);

	/** Parses a service_account JSON string; rejects authorized_user and external_account with NotAvailable (§9.2). */
	EXTENDEDFIREBASEADMIN_API bool ParseServiceAccountJson(const FString& JsonText, FEFBServiceAccountInfo& OutInfo, FEFBError& OutError);

	/** Loads a service account key file after rejecting any path inside Content/ or Config/. */
	EXTENDEDFIREBASEADMIN_API bool LoadServiceAccountFile(const FString& FilePath, FEFBServiceAccountInfo& OutInfo, FEFBError& OutError);

	/**
	 * Resolves credentials following §9.2 order:
	 *  1. -FirebaseServiceAccountPath=<file>
	 *  2. FIREBASE_SERVICE_ACCOUNT_JSON
	 *  3. GOOGLE_APPLICATION_CREDENTIALS
	 *  4. Metadata server (on servers or when explicitly selected)
	 *  5. FEFCredentialStore (editor/tools)
	 *  6. Emulators (Bearer owner in dev builds)
	 */
	EXTENDEDFIREBASEADMIN_API bool Resolve(
		const UEFBAdminSettings* Settings,
		const FString& ProjectIdHint,
		const FEFBEmulatorConfig& EmulatorConfig,
		FEFBServiceAccountInfo& OutInfo,
		FEFBError& OutError);
}
