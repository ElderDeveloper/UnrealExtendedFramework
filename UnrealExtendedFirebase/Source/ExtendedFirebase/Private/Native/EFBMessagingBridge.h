// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "EFBMessagingSubsystem.h"

#define EFB_NATIVE_MESSAGING ((PLATFORM_ANDROID || PLATFORM_IOS) && WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_MESSAGING)

namespace EFBMessaging
{
	/** Register() completes with void. Its listener supplies the FID separately, in either order. */
	class FRequest
	{
	public:
		static TSharedRef<FRequest> Begin(const TSharedRef<FEFBServiceCore>& Core, bool bWaitForId,
			UEFBMessagingSubsystem::FOnRegistrationResult Callback, float TimeoutSeconds);

		void OnResult(const FEFBError& Error);
		void OnRegistration(const FString& Id);
		bool IsPending() const { return CancelHandle != 0; }
		TFunction<void()> Cleanup;

	private:
		void Finish(const FEFBError& Error);
		TWeakPtr<FEFBServiceCore> WeakCore;
		UEFBMessagingSubsystem::FOnRegistrationResult OnDone;
		int64 CancelHandle = 0;
		FTSTicker::FDelegateHandle Timeout;
		FString InstallationId;
		bool bNeedsId = false;
		bool bSucceeded = false;
	};

	bool ParseAppleNotification(const FString& Json, int32 AppState, FEFBRemoteMessage& Out);
	TOptional<bool> NotificationPermissionResult(const TArray<FString>& Permissions, const TArray<bool>& Granted);
	inline constexpr const TCHAR* NotificationPermission = TEXT("android.permission.POST_NOTIFICATIONS");
}

#if EFB_NATIVE_MESSAGING

/** FCM exposes one listener per process. Bind only while the native mobile app is alive. */
class FEFBMessagingBridge : public TSharedFromThis<FEFBMessagingBridge>
{
public:
	explicit FEFBMessagingBridge(UEFBMessagingSubsystem& Subsystem);
	bool Initialize(UEFBAppSubsystem& App);
	void Shutdown();
	bool IsRegistrationOnInitEnabled() const;
	void SetRegistrationOnInitEnabled(bool bEnabled);
	void RequestPermission(UEFBMessagingSubsystem::FOnSimpleResult OnDone);
	void Register(UEFBMessagingSubsystem::FOnRegistrationResult OnDone);
	void Unregister(UEFBMessagingSubsystem::FOnSimpleResult OnDone);
	void ChangeTopic(const FString& Topic, bool bSubscribe, UEFBMessagingSubsystem::FOnSimpleResult OnDone);

	void OnMessage(const FEFBRemoteMessage& Message);
	void OnRegistration(bool bRegistered, const FString& Id);

private:
	TWeakObjectPtr<UEFBMessagingSubsystem> Owner;
	TSharedRef<FEFBServiceCore> Core;
	TWeakPtr<EFBMessaging::FRequest> Registration;
	TWeakPtr<EFBMessaging::FRequest> Permission;
	TArray<FString> RecentMessages;
};

#if PLATFORM_IOS
namespace EFBMessaging
{
	void SetAppleToken(const TArray<uint8>& Token);
}
#endif
#endif
