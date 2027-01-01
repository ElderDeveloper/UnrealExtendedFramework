// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "EFPlayerNoticeComponent.generated.h"

class APlayerController;

/** A cosmetic result, never an instruction to grant progress. Recipient is resolved on this machine. */
USTRUCT(BlueprintType)
struct EXTENDEDFOUNDATION_API FEFPlayerNotice
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Messages") TObjectPtr<APlayerController> Recipient = nullptr;
	UPROPERTY(BlueprintReadOnly, Category="Messages") int64 Sequence = 0;
	UPROPERTY(BlueprintReadOnly, Category="Messages") int32 Value = 0;
};

/**
 * Optional default subobject of a player controller. Disabled until both peers explicitly enable
 * the component and list the same registered FEFPlayerNotice channel. The server chooses either
 * this call or an existing replicated property for each outcome. Never subscribes to the bus.
 */
UCLASS(ClassGroup=(Extended), meta=(BlueprintSpawnableComponent))
class EXTENDEDFOUNDATION_API UEFPlayerNoticeComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UEFPlayerNoticeComponent();

	UPROPERTY(EditDefaultsOnly, Category="Messages")
	bool bEnablePlayerNotices = false;

	/** Up to 32 exact channels. Version 1, fixed-size FEFPlayerNotice only. */
	UPROPERTY(EditDefaultsOnly, Category="Messages")
	TArray<FGameplayTag> AllowedChannels;

	/** Positive, increasing sequence per channel and connection. True means submitted, never acknowledged. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended Framework|Messages")
	bool SendPlayerNotice(FGameplayTag Channel, int64 Sequence, int32 Value);

	/** Optional OnRep adapter. Use the same sequence as SendPlayerNotice to coalesce both paths. */
	UFUNCTION(BlueprintCallable, Category="Extended Framework|Messages")
	bool ReceiveReplicatedNotice(FGameplayTag Channel, int64 Sequence, int32 Value);

protected:
	virtual void OnRegister() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION(Client, Reliable)
	void ClientReceiveNotice(uint32 ChannelKey, uint8 Version, int64 Sequence, int32 Value);

	bool DeliverLocal(uint32 Key, uint8 Version, int64 Sequence, int32 Value);
	TMap<uint32, FGameplayTag> Routes;
	TMap<uint32, int64> Sent;
	TMap<uint32, int64> Received;
	double WindowStarted = 0.0;
	int32 Submitted = 0;
};
