// Copyright Devil of the Plague. All Rights Reserved.
#include "EGQuestDirective.h"
#include "Engine/World.h"
#include "EGQuestMessages.h"

UEFMessageSubsystem* UEGQuestDirectiveSubsystem::ResolveBus()
{
	const UWorld* World = GetWorld();
	auto* Bus = World && World->GetNetMode() != NM_Client ? UEFMessageSubsystem::Get(this) : nullptr;
	if (Bus && Bus->GetWorld() != World) Bus = nullptr;
	// Subscriptions can predate the GameInstance, and travel can temporarily leave two worlds.
	if (BoundBus.Get() != Bus)
	{
		BoundBus = Bus;
		BlueprintListener.Unregister();
		if (Bus)
		{
			// Bind before the native wrappers, even if Blueprint listeners are added later.
			BlueprintListener = Bus->RegisterListenerFrom<FEGQuestDirectiveMessage>(this, EGQuestMessages::Directive,
				[WeakThis = TWeakObjectPtr<UEGQuestDirectiveSubsystem>(this)](FGameplayTag, const FEGQuestDirectiveMessage& Message)
				{
					auto* Router = WeakThis.Get();
					if (Router && !Router->bClosing && Message.Directive.DirectiveTag.IsValid())
						Router->OnDirective.Broadcast(Message.RunId, Message.Directive, Message.Phase);
				}, this);
		}
		for (FSubscription& Entry : Subscriptions)
		{
			Entry.Listener.Unregister();
			if (Bus) BindSubscription(*Bus, Entry);
		}
	}
	return Bus;
}

void UEGQuestDirectiveSubsystem::FSubscription::Deliver(FGuid RunId, const FEGQuestDirective& Directive,
	EEGQuestDirectivePhase Phase) const
{
	if (Directive.DirectiveTag.IsValid() && (Query.IsEmpty() || Query.Matches(FGameplayTagContainer(Directive.DirectiveTag))))
		Callback.ExecuteIfBound(RunId, Directive, Phase);
}

void UEGQuestDirectiveSubsystem::BindSubscription(UEFMessageSubsystem& Bus, FSubscription& Subscription)
{
	// A callback can remove itself or add subscriptions. Never keep a reference into the array.
	const UObject* Owner = Subscription.Callback.GetUObject();
	Subscription.Listener = Bus.RegisterListenerFrom<FEGQuestDirectiveMessage>(this, EGQuestMessages::Directive,
		[Entry = Subscription](FGameplayTag, const FEGQuestDirectiveMessage& Message)
		{
			Entry.Deliver(Message.RunId, Message.Directive, Message.Phase);
		}, Owner ? Owner : this);
}

FDelegateHandle UEGQuestDirectiveSubsystem::Subscribe(const FGameplayTagQuery& Query,
	FEGQuestDirectiveNative::FDelegate&& Callback)
{
	if (bClosing || !Callback.IsBound()) return {};
	auto* Bus = ResolveBus();
	FSubscription& Subscription = Subscriptions.AddDefaulted_GetRef();
	Subscription.Handle = FDelegateHandle(FDelegateHandle::GenerateNewHandle);
	Subscription.Query = Query;
	Subscription.Callback = MoveTemp(Callback);
	if (Bus) BindSubscription(*Bus, Subscription);
	return Subscription.Handle;
}

void UEGQuestDirectiveSubsystem::Unsubscribe(FDelegateHandle Handle)
{
	const int32 Index = Subscriptions.IndexOfByPredicate([Handle](const FSubscription& Entry) { return Entry.Handle == Handle; });
	if (Index == INDEX_NONE) return;
	Subscriptions[Index].Listener.Unregister();
	Subscriptions.RemoveAt(Index);
}

void UEGQuestDirectiveSubsystem::Deinitialize()
{
	bClosing = true;
	BlueprintListener.Unregister();
	for (FSubscription& Entry : Subscriptions) Entry.Listener.Unregister();
	Subscriptions.Reset();
	BoundBus.Reset();
	OnDirective.Clear();
	Super::Deinitialize();
}

void UEGQuestDirectiveSubsystem::Dispatch(FGuid QuestInstanceGuid, const FEGQuestDirective& Directive,
	EEGQuestDirectivePhase Phase)
{
	if (bClosing || !Directive.DirectiveTag.IsValid()) return;
	const FEGQuestDirective Snapshot = Directive;
	if (auto* Bus = ResolveBus())
	{
		FEGQuestDirectiveMessage Message;
		Message.RunId = QuestInstanceGuid;
		Message.Directive = Snapshot;
		Message.Phase = Phase;
		Bus->PublishFrom(this, EGQuestMessages::Directive, Message);
		// Both compatibility paths are bus listeners. Rejected publications stay rejected.
		return;
	}
	// Without an authority bus, for example on a client, deliver directly.
	OnDirective.Broadcast(QuestInstanceGuid, Snapshot, Phase);
	if (!IsValid(this) || bClosing) return;
	const TArray<FSubscription> Copy = Subscriptions;
	for (const FSubscription& Entry : Copy)
	{
		if (bClosing) break;
		if (Subscriptions.ContainsByPredicate([&Entry](const FSubscription& Live) { return Live.Handle == Entry.Handle; }))
			Entry.Deliver(QuestInstanceGuid, Snapshot, Phase);
	}
}
