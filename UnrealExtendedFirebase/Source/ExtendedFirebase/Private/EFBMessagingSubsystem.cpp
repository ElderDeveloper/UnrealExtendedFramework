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
	auto Ending = MoveTemp(Subscriptions);
	for (const auto& Entry : Ending) Entry->Handle.Remove();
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
	if (!IsInGameThread() || !ServiceCore || !ServiceCore->IsAlive() || !Callback || (Owner && !IsValid(Owner))) return {};
#if EFB_NATIVE_MESSAGING
	Connect();
#endif
	const auto Entry = MakeShared<FMessageListenerEntry>();
	Entry->Owner = Owner;
	Entry->bHasOwner = Owner != nullptr;
	Entry->Callback = MoveTemp(Callback);
	const TWeakPtr<FMessageListenerEntry> WeakEntry(Entry);
	FEFMessageListenerHandle Binding;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	auto* Bus = UEFMessageSubsystem::Get(this);
	if (!Bus) return {};
	Binding = Bus->RegisterListenerFrom<FEFBMessagingReceivedMessage>(this, EFBTags::MessagingMessageReceived,
		[this, WeakEntry](FGameplayTag, const FEFBMessagingReceivedMessage& Update)
		{
			if (!IsListenerDelivery(&Update)) return;
			if (auto Listener = WeakEntry.Pin(); Listener && Listener->CanDeliver())
				Listener->Callback(Update.Message);
		}, Owner);
	if (!Binding.IsValid()) return {};
#endif
	const TWeakObjectPtr<UEFBMessagingSubsystem> WeakThis(this);
	Entry->Handle = FEFBListenerHandle([WeakThis, WeakEntry, Binding]() mutable
	{
		Binding.Unregister();
		if (auto* Self = WeakThis.Get()) Self->Subscriptions.RemoveSingle(WeakEntry.Pin());
	});
	Subscriptions.Add(Entry);
	return Entry->Handle;
}

void UEFBMessagingSubsystem::PruneMessageListeners()
{
	// Foundation also skips dead owners during dispatch. Invalidate the caller's handle too.
	for (int32 Index = Subscriptions.Num() - 1; Index >= 0; --Index)
	{
		const auto Entry = Subscriptions[Index];
		if (!Entry->CanDeliver()) Entry->Handle.Remove();
	}
}

void UEFBMessagingSubsystem::DispatchIncomingMessage(const FEFBRemoteMessage& Message)
{
	if (!IsInGameThread() || !ServiceCore || !ServiceCore->IsAlive()) return;
	PruneMessageListeners();
	FEFBMessagingReceivedMessage BusMsg;
	BusMsg.Message = Message;
	if (!DispatchListenerMessage(EFBTags::MessagingMessageReceived, BusMsg))
	{
		// Private delivery when the project opts out. Older Foundation versions lack source filters.
		const auto Snapshot = Subscriptions;
#if !EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
		BroadcastFirebaseMessage(EFBTags::MessagingMessageReceived, BusMsg);
#endif
		for (const auto& Entry : Snapshot)
			if (Entry->CanDeliver()) Entry->Callback(Message);
	}
	PruneMessageListeners();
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
