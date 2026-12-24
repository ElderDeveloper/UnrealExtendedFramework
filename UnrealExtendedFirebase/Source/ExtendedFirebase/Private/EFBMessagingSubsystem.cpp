// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBMessagingSubsystem.h"

#include "EFBAppSubsystem.h"
#include "EFBChecks.h"
#include "EFBMessages.h"
#include "EFBTags.h"
#include "Subsystems/EFSubsystems.h"

UEFBMessagingSubsystem* UEFBMessagingSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBMessagingSubsystem>(WorldContextObject);
}

void UEFBMessagingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();
}

void UEFBMessagingSubsystem::Deinitialize()
{
	Listeners.Reset();
	Super::Deinitialize();
}

bool UEFBMessagingSubsystem::IsMessagingAvailable() const
{
#if (PLATFORM_ANDROID || PLATFORM_IOS) && WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_MESSAGING
	return true;
#else
	return false;
#endif
}

void UEFBMessagingSubsystem::SetRegistrationOnInitEnabled(bool bEnabled)
{
	bRegistrationOnInitEnabled = bEnabled;
}

void UEFBMessagingSubsystem::RequestPermission(FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	if (!IsMessagingAvailable())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Firebase Cloud Messaging is only available on Android and iOS.")), MoveTemp(OnDone));
		return;
	}
	DeferError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Mobile messaging native bridge not active on this platform.")), MoveTemp(OnDone));
}

void UEFBMessagingSubsystem::Register(FOnRegistrationResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
	if (!IsMessagingAvailable())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Firebase Cloud Messaging registration is only available on Android and iOS.")),
			[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FString()); });
		return;
	}
	DeferError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Mobile messaging native bridge not active on this platform.")),
		[OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable { if (OnDone) OnDone(E, FString()); });
}

void UEFBMessagingSubsystem::Unregister(FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	if (!IsMessagingAvailable())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Firebase Cloud Messaging unregistration is only available on Android and iOS.")), MoveTemp(OnDone));
		return;
	}
	DeferError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Mobile messaging native bridge not active on this platform.")), MoveTemp(OnDone));
}

void UEFBMessagingSubsystem::SubscribeToTopic(const FString& Topic, FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError Check = EFBChecks::ValidateTopicName(Topic);
	if (!Check.IsOk())
	{
		DeferError(Check, MoveTemp(OnDone));
		return;
	}
	if (!IsMessagingAvailable())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Firebase Cloud Messaging topics are only available on Android and iOS.")), MoveTemp(OnDone));
		return;
	}
	DeferError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Mobile messaging native bridge not active on this platform.")), MoveTemp(OnDone));
}

void UEFBMessagingSubsystem::UnsubscribeFromTopic(const FString& Topic, FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError Check = EFBChecks::ValidateTopicName(Topic);
	if (!Check.IsOk())
	{
		DeferError(Check, MoveTemp(OnDone));
		return;
	}
	if (!IsMessagingAvailable())
	{
		DeferError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Firebase Cloud Messaging topics are only available on Android and iOS.")), MoveTemp(OnDone));
		return;
	}
	DeferError(FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Mobile messaging native bridge not active on this platform.")), MoveTemp(OnDone));
}

FEFBListenerHandle UEFBMessagingSubsystem::AddMessageListener(UObject* Owner, FOnMessageReceived Callback)
{
	const int64 Id = ++NextListenerId;
	FMessageListenerEntry Entry;
	Entry.Id = Id;
	Entry.Owner = Owner;
	Entry.bHasOwner = (Owner != nullptr);
	Entry.Callback = MoveTemp(Callback);
	Listeners.Add(MoveTemp(Entry));

	TWeakObjectPtr<UEFBMessagingSubsystem> WeakObj(this);
	return FEFBListenerHandle([WeakObj, Id]()
	{
		if (UEFBMessagingSubsystem* Self = WeakObj.Get())
		{
			Self->Listeners.RemoveAll([Id](const FMessageListenerEntry& E) { return E.Id == Id; });
		}
	});
}

void UEFBMessagingSubsystem::DispatchIncomingMessage(const FEFBRemoteMessage& Message)
{
	FEFBMessagingReceivedMessage BusMsg;
	BusMsg.Message = Message;
	BroadcastFirebaseMessage(EFBTags::MessagingMessageReceived, BusMsg);

	Listeners.RemoveAll([](const FMessageListenerEntry& E) { return E.bHasOwner && !E.Owner.IsValid(); });
	TArray<FMessageListenerEntry> Snapshot = Listeners;
	for (const FMessageListenerEntry& E : Snapshot)
	{
		if (E.Callback) E.Callback(Message);
	}
}

void UEFBMessagingSubsystem::NotifyRegistrationChanged(bool bRegistered)
{
	FEFBMessagingRegisteredMessage BusMsg;
	BusMsg.bRegistered = bRegistered;
	BroadcastFirebaseMessage(EFBTags::MessagingRegistered, BusMsg);
}
