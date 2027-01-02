// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "EFMessageSubsystem.generated.h"

class UEFMessageSubsystem;

/** Sent includes the valid case where nobody was listening. It never acknowledges a game decision. */
UENUM(BlueprintType)
enum class EEFMessageResult : uint8
{
	Sent,
	InvalidChannel,
	Unregistered,
	WrongPayload,
	WrongWorld,
	Unauthorized,
	InvalidAction,
	DepthLimit,
	Unavailable
};

/** Which channels a listener hears. */
UENUM(BlueprintType)
enum class EEFMessageMatch : uint8
{
	/** Only messages sent on exactly this channel. */
	ExactMatch,
	/** Messages on this channel and on every channel below it: Game.Combat hears Game.Combat.EnemyKilled. */
	PartialMatch
};

/** One message that was sent, kept for debug tools. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFMessageRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Messages")
	FGameplayTag Channel;

	/** The payload's struct name, or None for a message without payload. */
	UPROPERTY(BlueprintReadOnly, Category = "Messages")
	FName PayloadType;

	/** Per game instance. These are transient, not transaction or network IDs. */
	UPROPERTY(BlueprintReadOnly, Category = "Messages")
	int64 PublicationId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Messages")
	int64 ParentPublicationId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Messages")
	FName OwnerModule;

	UPROPERTY(BlueprintReadOnly, Category = "Messages")
	FName SourceClass;

	/** Listeners that received it. */
	UPROPERTY(BlueprintReadOnly, Category = "Messages")
	int32 ListenerCount = 0;

	/** FPlatformTime::Seconds() when it was sent. */
	UPROPERTY(BlueprintReadOnly, Category = "Messages")
	double TimeSeconds = 0.0;
};

/** Identifies a listener so it can be removed. Removing it twice, or after the subsystem is gone, is harmless. */
struct EXTENDEDFOUNDATION_API FEFMessageListenerHandle
{
	bool IsValid() const { return Id != 0; }

	/** Removes the listener and clears the handle. */
	void Unregister();

private:
	friend class UEFMessageSubsystem;

	TWeakObjectPtr<UEFMessageSubsystem> Subsystem;
	FGameplayTag Channel;
	int64 Id = 0;
};

/**
 * A message bus for one game instance: code that sends a message does not need to know who listens.
 *
 * Messages travel on gameplay-tag channels and carry any USTRUCT as payload. One "enemy killed"
 * message can update a quest, an achievement, the HUD and analytics without any of them holding a
 * reference to the others.
 *
 *     // Sender
 *     UEFMessageSubsystem::Get(this)->BroadcastMessage(TAG_Game_Combat_EnemyKilled, FMyEnemyKilled{ Enemy, Weapon });
 *
 *     // Listener
 *     Handle = UEFMessageSubsystem::Get(this)->RegisterListener<FMyEnemyKilled>(TAG_Game_Combat_EnemyKilled,
 *         this, &UMyQuestTracker::HandleEnemyKilled);
 *     ...
 *     Handle.Unregister();
 *
 * Blueprint: Broadcast Message (payload from Make Instanced Struct) and the Listen For Message async
 * node (read the payload with Get Instanced Struct Value).
 *
 * - Listeners run on the game thread, before BroadcastMessage returns, in the order they registered
 *   (exact channel first, then each parent channel).
 * - Listeners may send messages and add or remove listeners while they run. Messages sent from a
 *   listener are delivered at once, up to a nesting depth of 16.
 * - Messages are local to this game instance. They are not replicated; send an RPC first if other
 *   machines need to know.
 * - A message that is not sent is named in the log with the reason, once per channel and reason in
 *   each game instance. Shipping builds stay silent.
 */
UCLASS(Config=Game)
class EXTENDEDFOUNDATION_API UEFMessageSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FListener = TFunction<void(FGameplayTag Channel, const FInstancedStruct& Payload)>;

	/** Every message, after its listeners ran. For tools such as the debug menu and analytics forwarding. */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAnyMessage, FGameplayTag /*Channel*/, const FInstancedStruct& /*Payload*/);

	/** The subsystem of WorldContextObject's game instance, or null. */
	static UEFMessageSubsystem* Get(const UObject* WorldContextObject);

	virtual void Deinitialize() override;

	/** Compatibility mode accepts existing project tags. Registered channels are always checked. */
	UPROPERTY(Config)
	bool bRequireRegisteredChannels = false;

	/** Valid only while a synchronous callback runs. A nested publication restores its parent. */
	const FEFMessageRecord* GetCurrentMessage() const { return Current; }

	EEFMessageResult PublishFrom(const UObject* Source, FGameplayTag Channel, const FInstancedStruct& Payload);

	template <typename TPayload>
	EEFMessageResult PublishFrom(const UObject* Source, FGameplayTag Channel, const TPayload& Payload)
	{
		// Refused on any other thread, so the payload is not copied there.
		return PublishFrom(Source, Channel, IsInGameThread() ? FInstancedStruct::Make(Payload) : FInstancedStruct());
	}

	/** Sends Payload to every listener that hears Channel. Payload may be empty. */
	void BroadcastMessage(FGameplayTag Channel, const FInstancedStruct& Payload);

	template <typename TPayload>
	void BroadcastMessage(FGameplayTag Channel, const TPayload& Payload)
	{
		PublishFrom(nullptr, Channel, Payload);
	}

	/**
	 * Calls Callback for messages on Channel. With PayloadType set, only messages whose payload is
	 * that struct or a child of it are delivered. With Owner set, the listener is removed once Owner
	 * is destroyed, so a forgotten handle cannot call into a dead object.
	 */
	FEFMessageListenerHandle RegisterListener(FGameplayTag Channel, FListener Callback, EEFMessageMatch Match = EEFMessageMatch::ExactMatch,
		const UScriptStruct* PayloadType = nullptr, const UObject* Owner = nullptr);

	/**
	 * Listen only to publications from this particular live object in this game instance.
	 * Both the source and optional listener owner are weak. Anonymous broadcasts never match.
	 * This is a routing filter, not proof of authority. Check the producer's state before acting.
	 */
	FEFMessageListenerHandle RegisterListenerFrom(const UObject* Source, FGameplayTag Channel, FListener Callback,
		const UObject* Owner = nullptr, EEFMessageMatch Match = EEFMessageMatch::ExactMatch,
		const UScriptStruct* PayloadType = nullptr);

	template <typename TPayload>
	FEFMessageListenerHandle RegisterListenerFrom(const UObject* Source, FGameplayTag Channel,
		TFunction<void(FGameplayTag, const TPayload&)> Callback, const UObject* Owner = nullptr,
		EEFMessageMatch Match = EEFMessageMatch::ExactMatch)
	{
		if (!IsInGameThread() || !Callback) return {};
		return RegisterListenerFrom(Source, Channel,
			[Callback = MoveTemp(Callback)](FGameplayTag ActualChannel, const FInstancedStruct& Payload)
			{
				if (const TPayload* Typed = Payload.GetPtr<TPayload>()) Callback(ActualChannel, *Typed);
			}, Owner, Match, TBaseStructure<TPayload>::Get());
	}

	/** Typed listener: receives only payloads of type TPayload (or a child struct). */
	template <typename TPayload>
	FEFMessageListenerHandle RegisterListener(FGameplayTag Channel, TFunction<void(FGameplayTag, const TPayload&)> Callback,
		EEFMessageMatch Match = EEFMessageMatch::ExactMatch, const UObject* Owner = nullptr)
	{
		if (!IsInGameThread() || !Callback) return {};
		return RegisterListener(Channel, [Callback = MoveTemp(Callback)](FGameplayTag ActualChannel, const FInstancedStruct& Payload)
		{
			if (const TPayload* Typed = Payload.GetPtr<TPayload>())
			{
				Callback(ActualChannel, *Typed);
			}
		}, Match, TBaseStructure<TPayload>::Get(), Owner);
	}

	/** Typed listener bound to a member function. Removed automatically when Owner is destroyed. */
	template <typename TPayload, typename TOwner>
	FEFMessageListenerHandle RegisterListener(FGameplayTag Channel, TOwner* Owner, void (TOwner::*Function)(FGameplayTag, const TPayload&),
		EEFMessageMatch Match = EEFMessageMatch::ExactMatch)
	{
		TWeakObjectPtr<TOwner> WeakOwner(Owner);
		return RegisterListener<TPayload>(Channel, [WeakOwner, Function](FGameplayTag ActualChannel, const TPayload& Payload)
		{
			if (TOwner* StrongOwner = WeakOwner.Get())
			{
				(StrongOwner->*Function)(ActualChannel, Payload);
			}
		}, Match, Owner);
	}

	/** Removes the listener and clears Handle. */
	void UnregisterListener(FEFMessageListenerHandle& Handle);

	/** Live subscriptions to Channel, before filtering a particular payload or source. */
	int32 CountListeners(FGameplayTag Channel) const;

	/** The most recent messages, oldest first. */
	const TArray<FEFMessageRecord>& GetRecentMessages() const { return RecentMessages; }

	FOnAnyMessage OnAnyMessage;

private:
	friend class UEFPlayerNoticeComponent;
	friend struct FEFGameplayAction;
	EEFMessageResult BroadcastInternal(FGameplayTag Channel, const FInstancedStruct& Payload, const UObject* Source, bool bNotice = false);

	/** Names a message that was not sent in the log. Bus is null if its game is unknown, and then every refusal is logged. */
	static void WarnRefused(UEFMessageSubsystem* Bus, FGameplayTag Name, const UObject* Source, const TCHAR* Reason, const TCHAR* Help);
#if !UE_BUILD_SHIPPING
	/** Names and reasons that this game already logged. */
	TSet<TPair<FName, FName>> ReportedRefusals;
#endif

	const FEFMessageRecord* Current = nullptr;
	int64 NextPublication = 0;
	bool bClosed = false;

	struct FListenerEntry
	{
		int64 Id = 0;
		EEFMessageMatch Match = EEFMessageMatch::ExactMatch;
		TWeakObjectPtr<const UScriptStruct> PayloadType;
		TWeakObjectPtr<const UObject> Owner;
		bool bHasPayloadType = false;
		bool bHasOwner = false;
		bool bHasSource = false;
		TWeakObjectPtr<const UObject> Source;
		FListener Callback;

		bool IsExpired() const
		{
			return (bHasOwner && !Owner.IsValid()) || (bHasSource && !Source.IsValid());
		}
	};

	/** Whether Entry, registered on a channel that is ExactLevel or a parent, hears a message with PayloadStruct. */
	static bool Hears(const FListenerEntry& Entry, bool bExactLevel, const UScriptStruct* PayloadStruct);

	FEFMessageListenerHandle AddListener(FGameplayTag Channel, FListener Callback, EEFMessageMatch Match,
		const UScriptStruct* PayloadType, const UObject* Owner, const UObject* Source);
	void RemoveListener(FGameplayTag Channel, int64 Id);
	void PruneDeadListeners();
	void RecordMessage(const FEFMessageRecord& Record);

	TMap<FGameplayTag, TArray<FListenerEntry>> ListenersByChannel;
	TArray<FEFMessageRecord> RecentMessages;
	int64 LastListenerId = 0;
	int32 BroadcastDepth = 0;
};
