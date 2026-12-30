// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Analytics/EFAnalyticsTypes.h"
#include "Containers/Ticker.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBAnalyticsSinkSubsystem.generated.h"

class FEFBGa4MeasurementClient;

/**
 * Bridges UEFAnalyticsSubsystem to Firebase Analytics (native mobile SDK) or GA4 Measurement Protocol
 * (desktop/Linux web data stream) through an IEFAnalyticsSink named "Firebase" (§8.9, §10.3).
 *
 * Initialises after UEFAnalyticsSubsystem, applies initial consent state once, and binds OnConsentChanged
 * via AddDynamic so Denied discards pending events and native collection strictly follows IsCollecting().
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBAnalyticsSinkSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	static UEFBAnalyticsSinkSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Applies current UEFAnalyticsSubsystem::IsCollecting() and ad consent flags to the active sink. */
	void SyncConsentState();

	void SetCustomUserProperty(const FString& Key, const FString& Value);
	void ResetDesktopClientIdentity();
	FString GetDesktopClientId() const;
	bool IsSinkInstalled() const { return Sink.IsValid(); }
	FString DescribeSinkStatus() const;

	/** Test helper: installs a desktop GA4 sink with explicit measurement/proxy/secret config. */
	void ConfigureDesktopSinkForTesting(const FString& MeasurementId, const FString& ProxyUrl, const FString& DevSecretOverride = FString(), bool bValidateInDev = false);

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Analytics; }

private:
	friend class UEFBAnalyticsSubsystem;
	UFUNCTION()
	void HandleConsentChanged(EEFAnalyticsConsent NewConsent);

	void InstallDesktopGa4Sink(const FString& MeasurementId, const FString& ProxyUrl, bool bUseEu, bool bValidateInDev, int32 MaxHeld, const FString& DevSecretOverride);
	void TryInstallFromSettings();
	void HandleWillEnterBackground();

	TSharedPtr<FEFBGa4MeasurementClient> Ga4Client;
	TSharedPtr<class FEFBMobileAnalyticsSink> MobileSink;
	FTSTicker::FDelegateHandle MobileConsentTicker;
	TSharedPtr<IEFAnalyticsSink> Sink;
	FDelegateHandle BackgroundDelegateHandle;
	FDelegateHandle SignOutDelegateHandle;
	bool bConsentDelegateBound = false;
};
