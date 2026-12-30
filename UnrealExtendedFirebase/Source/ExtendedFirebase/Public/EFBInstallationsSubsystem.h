// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBInstallationsSubsystem.generated.h"

/**
 * Client Firebase Installations subsystem (§7.3, §8.12).
 *
 * Native mobile builds use the same installation as the SDK's other services.
 * Desktop builds use the Installations REST API (FIS_v2) with a locally persisted 22-char FID
 * stored per-game/project/app in FEFCredentialStore and 1-week auth tokens refreshed with a 1-hour margin.
 * Installation IDs and auth tokens are never logged or forwarded to analytics (§8.12, §14).
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBInstallationsSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	using FOnIdResult = TFunction<void(const FEFBError&, const FString& InstallationId)>;
	using FOnTokenResult = TFunction<void(const FEFBError&, const FString& InstallationToken)>;
	using FOnSimpleResult = TFunction<void(const FEFBError&)>;

	static UEFBInstallationsSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void GetInstallationId(FOnIdResult OnDone);
	void GetInstallationToken(bool bForceRefresh, FOnTokenResult OnDone);
	void DeleteInstallation(FOnSimpleResult OnDone);

	/** Convenience: retrieves both FID and a valid FIS auth token (used by REST Remote Config fetch, §8.7). */
	void GetInstallationIdAndToken(bool bForceRefresh, TFunction<void(const FEFBError&, const FString& Fid, const FString& Token)> OnDone);

	/** Injects a custom back end (or Fake in tests). */
	void SetBackend(TSharedPtr<IEFBInstallationsBackend> InBackend);

	/** Clears in-memory and persisted installation record (for testing). */
	void ClearCachedRecordForTesting();

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Installations; }

private:
	bool UsesNativeInstallation() const;
	void ReadNativeInstallation(bool bReadToken, bool bForceRefresh, FOnIdResult OnDone);
	void DeleteNativeInstallation(FOnSimpleResult OnDone);
	bool bNativeDeleteInFlight = false;

	TSharedPtr<IEFBInstallationsBackend> GetOrCreateBackend();
	void LoadPersistedRecord();
	void PersistRecord() const;
	void DeletePersistedRecord() const;
	void StartRegister(bool bAlsoNeedToken);
	void StartGenerateToken(bool bAllowReRegisterOnAuthFailure);
	void FlushIdWaiters(const FEFBError& Err, const FString& Fid);
	void FlushTokenWaiters(const FEFBError& Err, const FString& Token);

	TSharedPtr<IEFBInstallationsBackend> Backend;
	FEFBInstallationRecord Record;
	int64 OperationGeneration = 0;
	bool bLoadedPersisted = false;
	bool bRegistrationInFlight = false;
	bool bTokenRefreshInFlight = false;

	TArray<FOnIdResult> PendingIdWaiters;
	TArray<FOnTokenResult> PendingTokenWaiters;
};
