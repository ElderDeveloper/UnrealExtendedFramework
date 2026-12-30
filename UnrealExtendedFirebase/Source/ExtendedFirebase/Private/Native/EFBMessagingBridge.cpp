// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Native/EFBMessagingBridge.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if EFB_NATIVE_MESSAGING
#include "Async/Async.h"
#include "EFBAppSubsystem.h"
#include "Native/EFBAppRegistry.h"
#include "Native/EFBFutureBridge.h"
#if PLATFORM_ANDROID
#include "Android/AndroidPlatformMisc.h"
#if WITH_EFB_ANDROID_PERMISSION
#include "AndroidPermissionCallbackProxy.h"
#include "AndroidPermissionFunctionLibrary.h"
#endif
#elif PLATFORM_IOS
#include "Misc/CoreDelegates.h"
#endif
#endif

namespace EFBMessaging
{
	static constexpr EEFBService Service = EEFBService::Messaging;

	TSharedRef<FRequest> FRequest::Begin(const TSharedRef<FEFBServiceCore>& Core, bool bWaitForId,
		UEFBMessagingSubsystem::FOnRegistrationResult Callback, float TimeoutSeconds)
	{
		check(IsInGameThread() && Core->IsAlive());
		const auto Request = MakeShared<FRequest>();
		Request->WeakCore = Core;
		Request->OnDone = MoveTemp(Callback);
		Request->bNeedsId = bWaitForId;
		Request->CancelHandle = Core->RegisterCancelable([Request]() { Request->Finish(FEFBError::Cancelled(Service)); });
		Request->Timeout = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Weak = Request.ToWeakPtr(), TimeoutSeconds](float)
			{
				if (const auto Pending = Weak.Pin())
				{
					Pending->Timeout.Reset();
					Pending->Finish(FEFBError::TimedOut(Service, TimeoutSeconds));
				}
				return false;
			}), TimeoutSeconds);
		return Request;
	}

	void FRequest::OnRegistration(const FString& Id)
	{
		if (!IsPending() || !bNeedsId || Id.IsEmpty()) return;
		InstallationId = Id;
		if (bSucceeded) Finish(FEFBError::Ok(Service));
	}

	void FRequest::OnResult(const FEFBError& Error)
	{
		if (!IsPending()) return;
		bSucceeded = Error.IsOk();
		if (!bSucceeded || !bNeedsId || !InstallationId.IsEmpty()) Finish(Error);
	}

	void FRequest::Finish(const FEFBError& Error)
	{
		if (!IsPending()) return;
		auto Callback = MoveTemp(OnDone);
		if (Timeout.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Timeout);
		if (const auto Owner = WeakCore.Pin()) Owner->UnregisterCancelable(CancelHandle);
		CancelHandle = 0;
		if (Cleanup) Cleanup();
		if (Callback) Callback(Error, Error.IsOk() ? InstallationId : FString());
		InstallationId.Reset();
	}

	TOptional<bool> NotificationPermissionResult(const TArray<FString>& Permissions, const TArray<bool>& Granted)
	{
		const int32 Index = Permissions.IndexOfByKey(NotificationPermission);
		if (Index == INDEX_NONE) return {};
		return Granted.IsValidIndex(Index) && Granted[Index];
	}

	static FEFBTimestamp FromMilliseconds(int64 Milliseconds)
	{
		FEFBTimestamp Time;
		if (Milliseconds > 0)
		{
			Time.Seconds = Milliseconds / 1000;
			Time.Nanoseconds = static_cast<int32>(Milliseconds % 1000) * 1000000;
		}
		return Time;
	}

	bool ParseAppleNotification(const FString& Json, int32 AppState, FEFBRemoteMessage& Out)
	{
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root) return false;
		FEFBRemoteMessage Message;
		if (!Root->TryGetStringField(TEXT("gcm.message_id"), Message.MessageId))
		{
			Root->TryGetStringField(TEXT("google.message_id"), Message.MessageId);
		}
		// FCoreDelegates carries every APNs provider's payload. Only claim Firebase deliveries.
		if (Message.MessageId.IsEmpty()) return false;
		if (!Root->TryGetStringField(TEXT("from"), Message.From))
		{
			Root->TryGetStringField(TEXT("google.c.sender.id"), Message.From);
		}
		Root->TryGetStringField(TEXT("collapse_key"), Message.CollapseKey);
		int64 Sent = 0;
		if (Root->TryGetNumberField(TEXT("google.sent_time"), Sent)) Message.SentTime = FromMilliseconds(Sent);
		// IOSAppDelegate's notification delegate uses 1 for inactive and 2 for background.
		// Active (3) is foreground presentation. Silent pushes use the SDK listener.
		Message.bNotificationOpened = AppState == 1 || AppState == 2;
		const TSharedPtr<FJsonObject>* Aps = nullptr;
		if (Root->TryGetObjectField(TEXT("aps"), Aps))
		{
			const TSharedPtr<FJsonObject>* Alert = nullptr;
			if ((*Aps)->TryGetObjectField(TEXT("alert"), Alert))
			{
				(*Alert)->TryGetStringField(TEXT("title"), Message.Title);
				(*Alert)->TryGetStringField(TEXT("body"), Message.Body);
			}
			else
			{
				(*Aps)->TryGetStringField(TEXT("alert"), Message.Body);
			}
		}
		for (const auto& Field : Root->Values)
		{
			const FString Key(Field.Key);
			if (Key == TEXT("aps") || Key == TEXT("from") || Key == TEXT("collapse_key") ||
				Key.StartsWith(TEXT("google.")) || Key.StartsWith(TEXT("gcm."))) continue;
			if (Field.Value && Field.Value->Type == EJson::String)
			{
				Message.Data.Add(Key, Field.Value->AsString());
			}
		}
		Out = MoveTemp(Message);
		return true;
	}
}

#if EFB_NATIVE_MESSAGING

namespace EFBMessaging
{
	/** A stable address for SDK callbacks. Only touch the game instance after pinning on the game thread. */
	class FListener final : public firebase::messaging::Listener
	{
	public:
		bool Attach(const TSharedRef<FEFBMessagingBridge>& InTarget)
		{
			FScopeLock Lock(&Mutex);
			if (Target.IsValid()) return false;
			Target = InTarget;
			return true;
		}

		void Detach()
		{
			FScopeLock Lock(&Mutex);
			Target.Reset();
		}

		void OnMessage(const firebase::messaging::Message& Native) override
		{
			using EFBFutureBridge::FromStdString;
			FEFBRemoteMessage Message;
			Message.MessageId = FromStdString(Native.message_id);
			Message.From = FromStdString(Native.from);
			Message.CollapseKey = FromStdString(Native.collapse_key);
			Message.SentTime = FromMilliseconds(Native.sent_time);
			Message.bNotificationOpened = Native.notification_opened;
			if (Native.notification)
			{
				Message.Title = FromStdString(Native.notification->title);
				Message.Body = FromStdString(Native.notification->body);
				Message.Icon = FromStdString(Native.notification->icon);
			}
			for (const auto& Pair : Native.data)
			{
				Message.Data.Add(FromStdString(Pair.first), FromStdString(Pair.second));
			}
			Post([Message = MoveTemp(Message)](FEFBMessagingBridge& Bridge) { Bridge.OnMessage(Message); });
		}

		void OnRegistrationReceived(const char* InstallationId) override
		{
			const FString Id = InstallationId ? UTF8_TO_TCHAR(InstallationId) : TEXT("");
			Post([Id](FEFBMessagingBridge& Bridge) { Bridge.OnRegistration(true, Id); });
		}

		void OnUnregistrationReceived(const char*) override
		{
			Post([](FEFBMessagingBridge& Bridge) { Bridge.OnRegistration(false, FString()); });
		}

	private:
		void Post(TFunction<void(FEFBMessagingBridge&)> Work)
		{
			FScopeLock Lock(&Mutex);
			if (!Target.IsValid()) return;
			AsyncTask(ENamedThreads::GameThread, [Weak = Target, Work = MoveTemp(Work)]()
			{
				if (const auto Bridge = Weak.Pin()) Work(*Bridge);
			});
		}

		FCriticalSection Mutex;
		TWeakPtr<FEFBMessagingBridge> Target;
	};

	static FListener Listener;

	static void Bind(const firebase::Future<void>& Future, const TSharedRef<FRequest>& Request)
	{
		// SDK diagnostics can contain identifiers. Only map the numeric error code.
		Future.OnCompletion([Weak = Request.ToWeakPtr()](const firebase::Future<void>& Completed)
		{
			if (!Weak.IsValid()) return;
			AsyncTask(ENamedThreads::GameThread, [Weak, Code = Completed.error()]()
			{
				if (const auto Pending = Weak.Pin())
				{
					Pending->OnResult(EFBErrorMapper::FromNativeCode(Service, Code, FString()));
				}
			});
		});
	}

	static void ReplyLater(const TSharedRef<FEFBServiceCore>& Core, const TSharedRef<FRequest>& Request, const FEFBError& Error)
	{
		Core->PostToGameThread([Request, Error]() { Request->OnResult(Error); });
	}

	static UEFBMessagingSubsystem::FOnRegistrationResult Simple(UEFBMessagingSubsystem::FOnSimpleResult Result)
	{
		return [Result = MoveTemp(Result)](const FEFBError& Error, const FString&) { if (Result) Result(Error); };
	}

#if PLATFORM_IOS || (WITH_EFB_ANDROID_PERMISSION && USE_ANDROID_JNI)
	static FEFBError Denied()
	{
		return FEFBError::Make(Service, EFBResultCodes::PermissionDenied, TEXT("Remote notification permission was denied or registration failed."));
	}
#endif
}

FEFBMessagingBridge::FEFBMessagingBridge(UEFBMessagingSubsystem& Subsystem)
	: Owner(&Subsystem), Core(Subsystem.GetServiceCore())
{
}

bool FEFBMessagingBridge::Initialize(UEFBAppSubsystem& App)
{
	FEFBError Error;
	firebase::App* Native = FEFBAppRegistry::Get().GetOrCreateApp(
		App.GetAppName(), App.GetActiveOptions(), App.GetEmulatorConfig(), Error);
	if (!Native || !EFBMessaging::Listener.Attach(AsShared())) return false;

	firebase::messaging::MessagingOptions Options;
	Options.suppress_notification_permission_prompt = true;
	if (firebase::messaging::Initialize(*Native, &EFBMessaging::Listener, Options) != firebase::kInitResultSuccess)
	{
		EFBMessaging::Listener.Detach();
		return false;
	}
#if PLATFORM_IOS
	FCoreDelegates::ApplicationRegisteredForRemoteNotificationsDelegate.AddSPLambda(this,
		[](TArray<uint8> Token) { EFBMessaging::SetAppleToken(Token); });
	FCoreDelegates::ApplicationFailedToRegisterForRemoteNotificationsDelegate.AddSPLambda(this,
		[this](FString)
		{
			if (const auto Pending = Permission.Pin()) Pending->OnResult(EFBMessaging::Denied());
			if (const auto Pending = Registration.Pin()) Pending->OnResult(EFBMessaging::Denied());
		});
	FCoreDelegates::ApplicationReceivedRemoteNotificationDelegate.AddSPLambda(this,
		[this](FString Json, int32 State)
		{
			FEFBRemoteMessage Message;
			if (EFBMessaging::ParseAppleNotification(Json, State, Message)) OnMessage(Message);
		});
#endif
	return true;
}

void FEFBMessagingBridge::Shutdown()
{
	Owner.Reset();
#if PLATFORM_IOS
	FCoreDelegates::ApplicationRegisteredForRemoteNotificationsDelegate.RemoveAll(this);
	FCoreDelegates::ApplicationFailedToRegisterForRemoteNotificationsDelegate.RemoveAll(this);
	FCoreDelegates::ApplicationReceivedRemoteNotificationDelegate.RemoveAll(this);
#endif
	EFBMessaging::Listener.Detach();
	firebase::messaging::SetListener(nullptr);
	firebase::messaging::Terminate();
}

bool FEFBMessagingBridge::IsRegistrationOnInitEnabled() const
{
	return firebase::messaging::IsRegistrationOnInitEnabled();
}

void FEFBMessagingBridge::SetRegistrationOnInitEnabled(bool bEnabled)
{
	firebase::messaging::SetRegistrationOnInitEnabled(bEnabled);
}

void FEFBMessagingBridge::OnMessage(const FEFBRemoteMessage& Message)
{
	if (!Owner.IsValid() || !Core->IsAlive()) return;
	// iOS may deliver through the SDK and UE. A tap on a previously presented message is distinct.
	if (!Message.MessageId.IsEmpty())
	{
		const FString Key = (Message.bNotificationOpened ? TEXT("tap:") : TEXT("delivery:")) + Message.MessageId;
		if (RecentMessages.Contains(Key)) return;
		if (RecentMessages.Num() == 64) RecentMessages.RemoveAt(0);
		RecentMessages.Add(Key);
	}
	Owner->DispatchIncomingMessage(Message);
}

void FEFBMessagingBridge::OnRegistration(bool bRegistered, const FString& Id)
{
	if (!Owner.IsValid() || !Core->IsAlive()) return;
	if (bRegistered)
	{
		if (Id.IsEmpty()) return;
		if (const auto Pending = Registration.Pin()) Pending->OnRegistration(Id);
	}
	if (Owner.IsValid()) Owner->NotifyRegistrationChanged(bRegistered);
}

void FEFBMessagingBridge::RequestPermission(UEFBMessagingSubsystem::FOnSimpleResult OnDone)
{
	using namespace EFBMessaging;
	const auto Request = FRequest::Begin(Core, false, Simple(MoveTemp(OnDone)), UEFBSettings::Get()->DefaultTimeoutSeconds);
	if (const auto Previous = Permission.Pin(); Previous && Previous->IsPending())
	{
		ReplyLater(Core, Request, FEFBError::Make(Service, EFBResultCodes::FailedPrecondition, TEXT("A permission request is pending.")));
		return;
	}
	Permission = Request;
#if PLATFORM_IOS
	Bind(firebase::messaging::RequestPermission(), Request);
#elif PLATFORM_ANDROID
#if USE_ANDROID_JNI
	if (FAndroidMisc::GetAndroidBuildVersion() < 33)
	{
		ReplyLater(Core, Request, FEFBError::Ok(Service));
		return;
	}
#endif
#if WITH_EFB_ANDROID_PERMISSION && USE_ANDROID_JNI
	if (UAndroidPermissionFunctionLibrary::CheckPermission(NotificationPermission))
	{
		ReplyLater(Core, Request, FEFBError::Ok(Service));
		return;
	}
	auto* Proxy = UAndroidPermissionCallbackProxy::GetInstance();
	const FDelegateHandle Handle = Proxy->OnPermissionsGrantedDelegate.AddLambda(
		[Weak = Request.ToWeakPtr()](const TArray<FString>& Permissions, const TArray<bool>& Granted)
		{
			const TOptional<bool> Result = NotificationPermissionResult(Permissions, Granted);
			if (!Result.IsSet()) return;
			if (const auto Pending = Weak.Pin()) Pending->OnResult(Result.GetValue() ? FEFBError::Ok(Service) : Denied());
		});
	Request->Cleanup = [Proxy, Handle]() { Proxy->OnPermissionsGrantedDelegate.Remove(Handle); };
	UAndroidPermissionFunctionLibrary::AcquirePermissions({NotificationPermission});
#else
	ReplyLater(Core, Request, FEFBError::NotAvailable(Service, TEXT("Enable AndroidPermission for Android 13+ notifications.")));
#endif
#endif
}

void FEFBMessagingBridge::Register(UEFBMessagingSubsystem::FOnRegistrationResult OnDone)
{
	using namespace EFBMessaging;
	const auto Request = FRequest::Begin(Core, true, MoveTemp(OnDone), UEFBSettings::Get()->DefaultTimeoutSeconds);
	if (const auto Previous = Registration.Pin(); Previous && Previous->IsPending())
	{
		ReplyLater(Core, Request, FEFBError::Make(Service, EFBResultCodes::FailedPrecondition, TEXT("A registration change is pending.")));
		return;
	}
	Registration = Request;
	Bind(firebase::messaging::Register(), Request);
}

void FEFBMessagingBridge::Unregister(UEFBMessagingSubsystem::FOnSimpleResult OnDone)
{
	using namespace EFBMessaging;
	const auto Request = FRequest::Begin(Core, false, Simple(MoveTemp(OnDone)), UEFBSettings::Get()->DefaultTimeoutSeconds);
	if (const auto Previous = Registration.Pin(); Previous && Previous->IsPending())
	{
		ReplyLater(Core, Request, FEFBError::Make(Service, EFBResultCodes::FailedPrecondition, TEXT("A registration change is pending.")));
		return;
	}
	Registration = Request;
	Bind(firebase::messaging::Unregister(), Request);
}

void FEFBMessagingBridge::ChangeTopic(const FString& Topic, bool bSubscribe, UEFBMessagingSubsystem::FOnSimpleResult OnDone)
{
	using namespace EFBMessaging;
	const auto Request = FRequest::Begin(Core, false, Simple(MoveTemp(OnDone)), UEFBSettings::Get()->DefaultTimeoutSeconds);
	const FTCHARToUTF8 Name(*Topic);
	Bind(bSubscribe ? firebase::messaging::Subscribe(Name.Get()) : firebase::messaging::Unsubscribe(Name.Get()), Request);
}

#endif // EFB_NATIVE_MESSAGING
