// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBMessagingSubsystem.h"

#include "EFBAppSubsystem.h"
#include "EFBChecks.h"
#include "EFBMessages.h"
#include "EFBTags.h"
#include "Native/EFBMessagingBridge.h"
#include "Subsystems/EFSubsystems.h"

UEFBMessagingSubsystem* UEFBMessagingSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBMessagingSubsystem>(WorldContextObject);
}

void UEFBMessagingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();
#if EFB_NATIVE_MESSAGING
	if (UEFBAppSubsystem* App = GetAppSubsystem())
	{
		App->OnAppReady.AddWeakLambda(this, [this]() { Connect(); });
		if (App->IsReady()) Connect();
	}
#endif
}

void UEFBMessagingSubsystem::Deinitialize()
{
#if EFB_NATIVE_MESSAGING
	if (auto* App = GetAppSubsystem()) App->OnAppReady.RemoveAll(this);
	if (Bridge)
	{
		Bridge->Shutdown();
		Bridge.Reset();
	}
#endif
	for (const FMessageListenerEntry& Entry : Listeners) Entry.Handle.MarkEnded();
	Listeners.Reset();
	Super::Deinitialize();
}

bool UEFBMessagingSubsystem::Connect()
{
#if EFB_NATIVE_MESSAGING
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!ServiceCore || !ServiceCore->IsAlive() || !App || !App->IsReady() || App->GetActiveBackend() != EEFBActiveBackend::Native)
	{
		return false;
	}
	if (!Bridge)
	{
		auto Native = MakeShared<FEFBMessagingBridge>(*this);
		if (!Native->Initialize(*App)) return false;
		Bridge = Native;
		if (RegistrationPreference.IsSet()) Bridge->SetRegistrationOnInitEnabled(RegistrationPreference.GetValue());
	}
	return true;
#else
	return false;
#endif
}

bool UEFBMessagingSubsystem::IsMessagingAvailable() const
{
#if EFB_NATIVE_MESSAGING
	const UEFBAppSubsystem* App = GetAppSubsystem();
	return Bridge && App && App->IsReady() && App->GetActiveBackend() == EEFBActiveBackend::Native;
#else
	return false;
#endif
}

void UEFBMessagingSubsystem::SetRegistrationOnInitEnabled(bool bEnabled)
{
	if (!ValidateGameThread(nullptr)) return;
	RegistrationPreference = bEnabled;
#if EFB_NATIVE_MESSAGING
	// Opening the bridge already applies the latest explicit preference. Enabling triggers
	// registration immediately, so never replay an older value or set it twice.
	if (!Bridge) Connect();
	else if (IsMessagingAvailable()) Bridge->SetRegistrationOnInitEnabled(bEnabled);
#endif
}

bool UEFBMessagingSubsystem::IsRegistrationOnInitEnabled() const
{
#if EFB_NATIVE_MESSAGING
	if (IsMessagingAvailable()) return Bridge->IsRegistrationOnInitEnabled();
#endif
	return RegistrationPreference.Get(false);
}

static FEFBError EFBMessagingUnavailable()
{
	return FEFBError::NotAvailable(EEFBService::Messaging, TEXT("Cloud Messaging requires a ready native Android or iOS Firebase app."));
}

void UEFBMessagingSubsystem::RequestPermission(FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
#if EFB_NATIVE_MESSAGING
	if (Connect()) return Bridge->RequestPermission(MoveTemp(OnDone));
#endif
	DeferError(EFBMessagingUnavailable(), MoveTemp(OnDone));
}

void UEFBMessagingSubsystem::Register(FOnRegistrationResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FString()); })) return;
#if EFB_NATIVE_MESSAGING
	if (Connect()) return Bridge->Register(MoveTemp(OnDone));
#endif
	DeferError(EFBMessagingUnavailable(),
		[OnDone = MoveTemp(OnDone)](const FEFBError& E) { if (OnDone) OnDone(E, FString()); });
}

void UEFBMessagingSubsystem::Unregister(FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
#if EFB_NATIVE_MESSAGING
	if (Connect()) return Bridge->Unregister(MoveTemp(OnDone));
#endif
	DeferError(EFBMessagingUnavailable(), MoveTemp(OnDone));
}

void UEFBMessagingSubsystem::SubscribeToTopic(const FString& Topic, FOnSimpleResult OnDone)
{
	ChangeTopic(Topic, true, MoveTemp(OnDone));
}

void UEFBMessagingSubsystem::UnsubscribeFromTopic(const FString& Topic, FOnSimpleResult OnDone)
{
	ChangeTopic(Topic, false, MoveTemp(OnDone));
}

void UEFBMessagingSubsystem::ChangeTopic(const FString& Topic, bool bSubscribe, FOnSimpleResult OnDone)
{
	if (!ValidateGameThread(OnDone)) return;
	const FEFBError Check = EFBChecks::ValidateTopicName(Topic);
	if (!Check.IsOk()) return DeferError(Check, MoveTemp(OnDone));
#if EFB_NATIVE_MESSAGING
	if (Connect()) return Bridge->ChangeTopic(Topic, bSubscribe, MoveTemp(OnDone));
#endif
	DeferError(EFBMessagingUnavailable(), MoveTemp(OnDone));
}

FEFBListenerHandle UEFBMessagingSubsystem::AddMessageListener(UObject* Owner, FOnMessageReceived Callback)
{
#if EFB_NATIVE_MESSAGING
	Connect();
#endif
	const int64 Id = ++NextListenerId;
	FMessageListenerEntry Entry;
	Entry.Id = Id;
	Entry.Owner = Owner;
	Entry.bHasOwner = (Owner != nullptr);
	Entry.Callback = MoveTemp(Callback);

	TWeakObjectPtr<UEFBMessagingSubsystem> WeakObj(this);
	Entry.Handle = FEFBListenerHandle([WeakObj, Id]()
	{
		if (UEFBMessagingSubsystem* Self = WeakObj.Get())
		{
			Self->Listeners.RemoveAll([Id](const FMessageListenerEntry& E) { return E.Id == Id; });
		}
	});
	return Listeners.Add_GetRef(MoveTemp(Entry)).Handle;
}

void UEFBMessagingSubsystem::DispatchIncomingMessage(const FEFBRemoteMessage& Message)
{
	// The bus and each callback can add listeners, cancel a later listener or
	// shut down the subsystem. Copies share their handle's cancellation state.
	Listeners.RemoveAll([](const FMessageListenerEntry& E)
	{
		if (E.bHasOwner && !E.Owner.IsValid()) E.Handle.MarkEnded();
		return !E.Handle.IsValid();
	});
	const TArray<FMessageListenerEntry> Snapshot = Listeners;
	FEFBMessagingReceivedMessage BusMsg;
	BusMsg.Message = Message;
	BroadcastFirebaseMessage(EFBTags::MessagingMessageReceived, BusMsg);

	for (const FMessageListenerEntry& E : Snapshot)
	{
		if (E.bHasOwner && !E.Owner.IsValid()) E.Handle.MarkEnded();
		if (E.Handle.IsValid() && E.Callback) E.Callback(Message);
	}
}

void UEFBMessagingSubsystem::NotifyRegistrationChanged(bool bRegistered)
{
	// Retrieving or rotating the installation ID does not change registration availability.
	if (!IsInGameThread() || !ServiceCore || !ServiceCore->IsAlive() ||
		(RegistrationState.IsSet() && RegistrationState.GetValue() == bRegistered)) return;
	RegistrationState = bRegistered;
	FEFBMessagingRegisteredMessage BusMsg;
	BusMsg.bRegistered = bRegistered;
	BroadcastFirebaseMessage(EFBTags::MessagingRegistered, BusMsg);
}
