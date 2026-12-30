// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBAnalyticsSubsystem.generated.h"

/**
 * Direct Firebase Analytics subsystem (§8.9).
 *
 * Prefer UEFAnalyticsSubsystem::RecordEvent so consent, global attributes and all sinks stay unified.
 * Direct calls return NotAvailable while UEFAnalyticsSubsystem::IsCollecting() is false (§8.9).
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBAnalyticsSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	using FOnSimpleResult = TFunction<void(const FEFBError&)>;
	using FOnIdResult = TFunction<void(const FEFBError&, const FString&)>;

	static UEFBAnalyticsSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** True when UEFAnalyticsSubsystem::IsCollecting() allows analytics collection (§8.9). */
	UFUNCTION(BlueprintPure, Category = "Firebase|Analytics")
	bool IsCollectionAllowed() const;

	void LogEvent(const FString& EventName, const TMap<FString, FString>& Parameters, FOnSimpleResult OnDone = nullptr);
	void SetUserProperty(const FString& Name, const FString& Value, FOnSimpleResult OnDone = nullptr);
	void SetUserId(const FString& UserId, FOnSimpleResult OnDone = nullptr);
	void SetConsent(bool bAdStorage, bool bAnalyticsStorage, bool bAdUserData, bool bAdPersonalization);
	void SetAnalyticsCollectionEnabled(bool bEnabled);
	void ResetAnalyticsData(FOnSimpleResult OnDone = nullptr);
	void GetAppInstanceId(FOnIdResult OnDone);

	/** Returns the desktop GA4 client_id (for reporting to servers using FEFBAdminAnalytics, §8.9). */
	UFUNCTION(BlueprintPure, Category = "Firebase|Analytics")
	FString GetDesktopClientId() const;

	bool IsAdUserDataGranted() const { return bAdUserDataGranted; }
	bool IsAdPersonalizationGranted() const { return bAdPersonalizationGranted; }

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Analytics; }

private:
	friend class UEFBAnalyticsSinkSubsystem;
	TSharedPtr<class FEFBMobileAnalyticsSink> GetMobileSink() const;
	bool bCollectionEnabled = true;
	bool bAnalyticsStorageGranted = true;
	bool bAdStorageGranted = false;
	bool bAdUserDataGranted = false;
	bool bAdPersonalizationGranted = false;
};
