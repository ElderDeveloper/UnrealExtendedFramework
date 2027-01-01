// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBListenerHandle.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBTypes.h"
#include "EFBMessagingSubsystem.generated.h"

class FEFBMessagingBridge;

/**
 * Client Firebase Cloud Messaging subsystem (§8.10).
 *
 * Mobile (Android/iOS) uses installation-id registration (D24) and topic subscriptions;
 * desktop and Linux answer NotAvailable for push operations while keeping topic validation intact.
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBMessagingSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	using FOnSimpleResult = TFunction<void(const FEFBError&)>;
	using FOnRegistrationResult = TFunction<void(const FEFBError&, const FString& RegistrationId)>;
	using FOnMessageReceived = TFunction<void(const FEFBRemoteMessage& Message)>;

	static UEFBMessagingSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "Firebase|Messaging")
	bool IsMessagingAvailable() const;

	UFUNCTION(BlueprintCallable, Category = "Firebase|Messaging")
	void SetRegistrationOnInitEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "Firebase|Messaging")
	bool IsRegistrationOnInitEnabled() const;

	void RequestPermission(FOnSimpleResult OnDone);
	void Register(FOnRegistrationResult OnDone);
	void Unregister(FOnSimpleResult OnDone);
	void SubscribeToTopic(const FString& Topic, FOnSimpleResult OnDone);
	void UnsubscribeFromTopic(const FString& Topic, FOnSimpleResult OnDone);

	FEFBListenerHandle AddMessageListener(UObject* Owner, FOnMessageReceived Callback);

	/** Internal / mobile bridge / test hook: delivers a received message on the game thread. */
	void DispatchIncomingMessage(const FEFBRemoteMessage& Message);

	/** Internal / mobile bridge hook: broadcasts MessagingRegistered without exposing any token/id (§8.10). */
	void NotifyRegistrationChanged(bool bRegistered);

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Messaging; }

private:
	struct FMessageListenerEntry
	{
		TWeakObjectPtr<UObject> Owner;
		bool bHasOwner = false;
		FOnMessageReceived Callback;
		FEFBListenerHandle Handle;
		bool CanDeliver() const { return Handle.IsValid() && (!bHasOwner || Owner.IsValid()); }
	};

	bool Connect();
	void ChangeTopic(const FString& Topic, bool bSubscribe, FOnSimpleResult OnDone);
	TSharedPtr<FEFBMessagingBridge> Bridge;
	TOptional<bool> RegistrationPreference;
	TOptional<bool> RegistrationState;
	void PruneMessageListeners();
	// Own cancellation and the compatibility path when global broadcasts are disabled.
	TArray<TSharedPtr<FMessageListenerEntry>> Subscriptions;
};
