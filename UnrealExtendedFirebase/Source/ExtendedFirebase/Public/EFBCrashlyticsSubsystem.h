// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBCrashlyticsSubsystem.generated.h"

class IEFBCrashlyticsBridge;

/**
 * Client Firebase Crashlytics subsystem (§8.11).
 *
 * Mobile (Android/iOS) routes to native Crashlytics bridges; desktop and Linux write SetCustomKey
 * and SetUserId into FGenericCrashContext::SetGameData (game thread) while all other calls succeed
 * silently so game code needs no platform checks. Use IsCrashReportingAvailable() to distinguish.
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBCrashlyticsSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	static UEFBCrashlyticsSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "Firebase|Crashlytics")
	bool IsCrashReportingAvailable() const;

	UFUNCTION(BlueprintCallable, Category = "Firebase|Crashlytics")
	void Log(const FString& Message);

	UFUNCTION(BlueprintCallable, Category = "Firebase|Crashlytics")
	void SetCustomKey(const FString& Key, const FString& Value);

	UFUNCTION(BlueprintCallable, Category = "Firebase|Crashlytics")
	void SetCustomKeyInt(const FString& Key, int64 Value);

	UFUNCTION(BlueprintCallable, Category = "Firebase|Crashlytics")
	void SetCustomKeyFloat(const FString& Key, double Value);

	UFUNCTION(BlueprintCallable, Category = "Firebase|Crashlytics")
	void SetCustomKeyBool(const FString& Key, bool Value);

	UFUNCTION(BlueprintCallable, Category = "Firebase|Crashlytics")
	void SetUserId(const FString& UserId);

	UFUNCTION(BlueprintCallable, Category = "Firebase|Crashlytics")
	void RecordException(const FString& Name, const FString& Reason, const TArray<FString>& StackFrames);

	/** Mobile collection defaults off. The SDK saves this choice across launches.
	 * Disabling stops game events immediately. The SDK may apply upload changes on the next launch. */
	UFUNCTION(BlueprintCallable, Category = "Firebase|Crashlytics")
	void SetCrashlyticsCollectionEnabled(bool bEnabled);

	/** Local permission for new game events. The SDK may defer upload changes until restart. */
	UFUNCTION(BlueprintPure, Category = "Firebase|Crashlytics")
	bool IsCrashlyticsCollectionEnabled() const;

	UFUNCTION(BlueprintPure, Category = "Firebase|Crashlytics")
	bool DidCrashOnPreviousExecution() const;

	/** Explicit one-time upload after user approval, even when automatic collection is off. */
	UFUNCTION(BlueprintCallable, Category = "Firebase|Crashlytics")
	void SendUnsentReports();

	UFUNCTION(BlueprintCallable, Category = "Firebase|Crashlytics")
	void DeleteUnsentReports();

	/** Test helper: inspects keys written into FGenericCrashContext::SetGameData on desktop. */
	const TMap<FString, FString>& GetRecordedGameDataForTesting() const { return RecordedGameData; }
	const FString& GetRecordedUserIdForTesting() const { return RecordedUserId; }

#if WITH_DEV_AUTOMATION_TESTS
	void SetBridgeForTesting(TSharedPtr<IEFBCrashlyticsBridge> InBridge);
#endif

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Crashlytics; }

private:
	static constexpr int32 MaxCustomKeys = 64;
	static constexpr int32 MaxCustomValueBytes = 1024;
	static constexpr int32 MaxLogBytes = 64 * 1024;
	void ClearContext();
	void HandleSignOut(bool bClearCache);
	TSharedPtr<IEFBCrashlyticsBridge> GetBridge() const;

	FDelegateHandle SignOutHandle;
	mutable TSharedPtr<IEFBCrashlyticsBridge> Bridge;
	TOptional<bool> CollectionOverride;
	TSet<FString> RecordedCustomKeys;
	bool bHasNativeUserId = false;
	FString RecordedUserId;
	TMap<FString, FString> RecordedGameData;
};
