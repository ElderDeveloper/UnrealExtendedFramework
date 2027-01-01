// Copyright Moon Punch Games. All Rights Reserved.

#include "Messages/EFMessageLibrary.h"

#include "ExtendedFoundationModule.h"
#include "Engine/World.h"
#include "Messages/EFMessageCatalog.h"
#include "UObject/UObjectGlobals.h"

bool UEFMessageLibrary::PublishGameplayAction(const FEFGameplayAction& Action)
{
	return Action.Publish();
}

void UEFMessageLibrary::BroadcastMessage(const UObject* WorldContextObject, FGameplayTag Channel, const FInstancedStruct& Payload)
{
	if (!IsInGameThread()) return;
	if (UEFMessageSubsystem* Messages = UEFMessageSubsystem::Get(WorldContextObject))
	{
		Messages->PublishFrom(WorldContextObject, Channel, Payload);
	}
	else
	{
		UE_LOG(LogExtendedFoundation, Warning, TEXT("BroadcastMessage %s: no game instance."), *Channel.ToString());
	}
}

EEFMessageResult UEFMessageLibrary::TryBroadcastMessage(const UObject* WorldContextObject, FGameplayTag Channel, const FInstancedStruct& Payload)
{
	if (IsInGameThread())
		if (auto* Messages = UEFMessageSubsystem::Get(WorldContextObject))
			return Messages->PublishFrom(WorldContextObject, Channel, Payload);
	return EEFMessageResult::Unavailable;
}

TArray<FEFMessageChannelInfo> UEFMessageLibrary::GetMessageChannels(FGameplayTag Root)
{
	TArray<FEFMessageChannelInfo> Result;
	for (FName Name : EFMessages::Channels())
	{
		const auto Channel = FGameplayTag::RequestGameplayTag(Name, false);
		if (!Channel.IsValid() || (Root.IsValid() && !Channel.MatchesTag(Root))) continue;
		const auto* Contract = EFMessages::Find(Name);
		if (!Contract) continue;
		const UScriptStruct* Type = Contract->Resolve ? Contract->Resolve() : nullptr;
		if (Contract->Resolve && !Type) continue;
		auto& Info = Result.AddDefaulted_GetRef();
		Info.Channel = Channel;
		Info.OwnerModule = Contract->Owner;
		Info.Version = Contract->Version;
		Info.PayloadType = Type ? Type->GetFName() : NAME_None;
		Info.bAuthorityOnly = Contract->bAuthorityOnly;
		Info.bAllowEmpty = Contract->bAllowEmpty;
		Info.bAllowDerived = Contract->bAllowDerived;
	}
	return Result;
}

bool UEFMessageLibrary::GetCurrentMessage(const UObject* WorldContextObject, FEFMessageRecord& Record)
{
	Record = {};
	const UEFMessageSubsystem* Messages = UEFMessageSubsystem::Get(WorldContextObject);
	if (!Messages || !Messages->GetCurrentMessage()) return false;
	Record = *Messages->GetCurrentMessage();
	return true;
}

int32 UEFMessageLibrary::CountMessageListeners(const UObject* WorldContextObject, FGameplayTag Channel)
{
	const UEFMessageSubsystem* Messages = UEFMessageSubsystem::Get(WorldContextObject);
	return Messages ? Messages->CountListeners(Channel) : 0;
}

TArray<FEFMessageRecord> UEFMessageLibrary::GetRecentMessages(const UObject* WorldContextObject)
{
	const UEFMessageSubsystem* Messages = UEFMessageSubsystem::Get(WorldContextObject);
	return Messages ? Messages->GetRecentMessages() : TArray<FEFMessageRecord>();
}

UEFAsyncListenForMessage* UEFAsyncListenForMessage::ListenForMessage(UObject* WorldContextObject, FGameplayTag Channel, EEFMessageMatch Match, UScriptStruct* PayloadType)
{
	UEFAsyncListenForMessage* Action = NewObject<UEFAsyncListenForMessage>();
	Action->ContextObject = WorldContextObject;
	Action->ListenChannel = Channel;
	Action->ListenMatch = Match;
	Action->ListenPayloadType = PayloadType;
	Action->bTyped = PayloadType != nullptr;
	if (WorldContextObject)
	{
		Action->RegisterWithGameInstance(WorldContextObject);
	}
	return Action;
}

UEFAsyncListenForMessage* UEFAsyncListenForMessage::ListenForAnyMessage(UObject* WorldContextObject)
{
	auto* Action = ListenForMessage(WorldContextObject, FGameplayTag());
	Action->bAllChannels = true;
	return Action;
}

void UEFAsyncListenForMessage::Activate()
{
	if (bStarted) return;
	bStarted = true;
	UEFMessageSubsystem* Messages = UEFMessageSubsystem::Get(ContextObject.Get());
	if (!Messages || (!bAllChannels && !ListenChannel.IsValid()) || (bTyped && !ListenPayloadType.IsValid()))
	{
		UE_LOG(LogExtendedFoundation, Warning, TEXT("Listen For Message: %s; the node stops."),
			Messages ? TEXT("the channel is empty") : TEXT("no game instance for the world context"));
		SetReadyToDestroy();
		return;
	}

	Bus = Messages;
	GarbageCollected = FCoreUObjectDelegates::GetPostGarbageCollect().AddUObject(this, &ThisClass::CheckContext);
	if (bAllChannels)
	{
		BoundWorld = ContextObject->GetWorld();
		WorldCleanup = FWorldDelegates::OnWorldCleanup.AddUObject(this, &ThisClass::OnCleanup);
		AnyHandle = Messages->OnAnyMessage.AddUObject(this, &ThisClass::HandleMessage);
		return;
	}

	TWeakObjectPtr<UEFAsyncListenForMessage> WeakThis(this);
	Handle = Messages->RegisterListener(ListenChannel, [WeakThis](FGameplayTag ActualChannel, const FInstancedStruct& Payload)
	{
		if (UEFAsyncListenForMessage* This = WeakThis.Get())
		{
			This->HandleMessage(ActualChannel, Payload);
		}
	}, ListenMatch, ListenPayloadType.Get(), this);
}

void UEFAsyncListenForMessage::HandleMessage(FGameplayTag ActualChannel, const FInstancedStruct& Payload)
{
	if (!ContextObject.IsValid())
	{
		// The widget or actor that started listening is gone: stop instead of calling into it.
		Cancel();
		return;
	}
	OnMessageReceived.Broadcast(ActualChannel, Payload);
}

void UEFAsyncListenForMessage::CheckContext()
{
	if (!ContextObject.IsValid() || !Bus.IsValid() || (bTyped && !ListenPayloadType.IsValid())) Cancel();
}

void UEFAsyncListenForMessage::OnCleanup(UWorld* World, bool, bool)
{
	if (BoundWorld.Get() == World || !ContextObject.IsValid()) Cancel();
}

void UEFAsyncListenForMessage::Detach()
{
	bStarted = true;
	Handle.Unregister();
	if (AnyHandle.IsValid() && Bus.IsValid()) Bus->OnAnyMessage.Remove(AnyHandle);
	if (WorldCleanup.IsValid()) FWorldDelegates::OnWorldCleanup.Remove(WorldCleanup);
	if (GarbageCollected.IsValid()) FCoreUObjectDelegates::GetPostGarbageCollect().Remove(GarbageCollected);
	AnyHandle.Reset();
	WorldCleanup.Reset();
	GarbageCollected.Reset();
	Bus.Reset();
}

void UEFAsyncListenForMessage::Cancel()
{
	Detach();
	Super::Cancel();
}

void UEFAsyncListenForMessage::SetReadyToDestroy()
{
	Detach();
	Super::SetReadyToDestroy();
}
