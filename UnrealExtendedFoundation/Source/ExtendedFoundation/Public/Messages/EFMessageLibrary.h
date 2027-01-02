// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/CancellableAsyncAction.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFMessageSubsystem.h"
#include "EFMessageLibrary.generated.h"

USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFMessageChannelInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Messages") FGameplayTag Channel;
	UPROPERTY(BlueprintReadOnly, Category="Messages") FName OwnerModule;
	UPROPERTY(BlueprintReadOnly, Category="Messages") FName PayloadType;
	UPROPERTY(BlueprintReadOnly, Category="Messages") int32 Version = 0;
	UPROPERTY(BlueprintReadOnly, Category="Messages") bool bAuthorityOnly = false;
	UPROPERTY(BlueprintReadOnly, Category="Messages") bool bAllowEmpty = false;
	UPROPERTY(BlueprintReadOnly, Category="Messages") bool bAllowDerived = false;
};

UCLASS(meta = (ScriptName = "EFMessageLibrary"))
class EXTENDEDFOUNDATION_API UEFMessageLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Publish a confirmed action on authority. Success indicates dispatch, independent of listener progress. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Extended Framework|Messages")
	static bool PublishGameplayAction(const FEFGameplayAction& Action);

	/**
	 * Sends a message to everything listening on Channel in this game instance. Build the payload
	 * with Make Instanced Struct, or leave it empty for a message that carries no data. A message with
	 * the wrong payload, or a server-only message from a client, is not sent: the log says why.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Messages", meta = (WorldContext = "WorldContextObject", AutoCreateRefTerm = "Payload"))
	static void BroadcastMessage(const UObject* WorldContextObject, FGameplayTag Channel, const FInstancedStruct& Payload);

	/** The checked Blueprint node exposes the result without changing legacy pins. */
	UFUNCTION(BlueprintCallable, Category="Extended Framework|Messages", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", AutoCreateRefTerm="Payload"))
	static EEFMessageResult TryBroadcastMessage(const UObject* WorldContextObject, FGameplayTag Channel, const FInstancedStruct& Payload);

	/** Leave Root empty to list all loaded channels. Does not load optional modules. */
	UFUNCTION(BlueprintCallable, Category="Extended Framework|Messages")
	static TArray<FEFMessageChannelInfo> GetMessageChannels(FGameplayTag Root);

	/** Read inside a callback. Outside a publication this returns false and an empty record. */
	UFUNCTION(BlueprintPure, Category="Extended Framework|Messages", meta=(WorldContext="WorldContextObject"))
	static bool GetCurrentMessage(const UObject* WorldContextObject, FEFMessageRecord& Record);

	/** Listeners that would receive a message sent on Channel now. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Messages", meta = (WorldContext = "WorldContextObject"))
	static int32 CountMessageListeners(const UObject* WorldContextObject, FGameplayTag Channel);

	/** The most recent messages, oldest first, for debug UI. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Messages", meta = (WorldContext = "WorldContextObject"))
	static TArray<FEFMessageRecord> GetRecentMessages(const UObject* WorldContextObject);
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFOnMessageReceivedPin, FGameplayTag, Channel, const FInstancedStruct&, Payload);

/**
 * Listen For Message: fires On Message Received for every message on the channel until it is
 * cancelled through its Async Task pin or its world context object is destroyed.
 */
UCLASS()
class EXTENDEDFOUNDATION_API UEFAsyncListenForMessage : public UCancellableAsyncAction
{
	GENERATED_BODY()

public:
	/** Channel is the channel the message was sent on, which differs from the one listened to with Partial Match. */
	UPROPERTY(BlueprintAssignable)
	FEFOnMessageReceivedPin OnMessageReceived;

	/**
	 * Listens on Channel. With Payload Type set, only messages carrying that struct are delivered;
	 * read the payload with Get Instanced Struct Value.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Messages", meta = (WorldContext = "WorldContextObject", BlueprintInternalUseOnly = "true", DisplayName = "Listen For Message"))
	static UEFAsyncListenForMessage* ListenForMessage(UObject* WorldContextObject, FGameplayTag Channel,
		EEFMessageMatch Match = EEFMessageMatch::ExactMatch, UScriptStruct* PayloadType = nullptr);

	/** After the channel listeners, once per publication in this game instance. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Messages", meta = (WorldContext = "WorldContextObject", BlueprintInternalUseOnly = "true", DisplayName = "Listen For Any Message"))
	static UEFAsyncListenForMessage* ListenForAnyMessage(UObject* WorldContextObject);

	virtual void Activate() override;
	virtual void Cancel() override;
	virtual void SetReadyToDestroy() override;

private:
	friend class FEFMessageObservationTest;
	void HandleMessage(FGameplayTag ActualChannel, const FInstancedStruct& Payload);

	TWeakObjectPtr<UObject> ContextObject;
	FGameplayTag ListenChannel;
	EEFMessageMatch ListenMatch = EEFMessageMatch::ExactMatch;
	TWeakObjectPtr<UScriptStruct> ListenPayloadType;
	FEFMessageListenerHandle Handle;
	TWeakObjectPtr<UEFMessageSubsystem> Bus;
	TWeakObjectPtr<UWorld> BoundWorld;
	FDelegateHandle AnyHandle, WorldCleanup, GarbageCollected;
	bool bAllChannels = false;
	bool bStarted = false;
	bool bTyped = false;

	void Detach();
	void CheckContext();
	void OnCleanup(UWorld* World, bool, bool);
};
