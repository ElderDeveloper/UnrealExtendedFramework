// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "Components/ActorComponent.h"
#include "ESGBlueprint.h"
#include "ESGIntentComponent.generated.h"

/** Only a named verb, an offered target and one bounded selection may cross the connection. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLRULES_API FESGIntent
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Verb;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Target;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int32 Version = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int32 Selection = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 OfferedRevision = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FGuid RequestId;
	/** Preserve both fields with a saved intent. The host still selects the session, scope and issuer. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Gameplay") FGuid WorldId;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Gameplay") int64 Epoch = 0;
	bool IsValid() const;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FESGIntentReply, FGuid, RequestId, const FESGReceipt&, Receipt);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESGIntentBinding, bool, Bound);

/**
 * Attach to the owning player controller. A project supplies authenticated scope,
 * intent allowlist, pricing and disclosure. No stored state or plan is replicated.
 */
UCLASS(Blueprintable, ClassGroup=(Gameplay), meta=(BlueprintSpawnableComponent))
class EXTENDEDSQLRULES_API UESGIntentComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UESGIntentComponent();

	/** Optional native policy and listener. By default the Blueprint policy refuses every verb. */
	DECLARE_DELEGATE_RetVal_ThreeParams(FString, FBuildPlan, const FString&, const FString&, const FESGIntent&);
	DECLARE_DELEGATE_RetVal_ThreeParams(int32, FPublicAction, const FESGIntent&, const FString&, int32);
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAnswer, FGuid, const FESGReceipt&);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnBinding, bool);
	FBuildPlan NativePolicy;
	FPublicAction NativePublicAction;
	FOnAnswer OnNativeReceipt;
	FOnBinding OnNativeBinding;

	/** Call after authentication and on every change of scope. An empty player revokes the binding. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay")
	bool BindGameplayPlayer(const FString& Profile, const FString& Scope, const FString& Player);

	/** Pin a new decision before saving it. An existing ticket is never rewritten on reconnect. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay")
	bool PinGameplayIntent(UPARAM(ref) FESGIntent& Intent) const;

	/** Queue up to 16 decisions. Busy retries retain the original head. An uncertain outcome blocks successors until rebind. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay")
	bool QueueGameplayIntent(const FESGIntent& Intent);

	/** Retry with the same ID, inputs and offered revision. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay")
	bool SendGameplayIntent(const FESGIntent& Intent);

	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGIntentReply OnGameplayReceipt;
	/** Owning client has applied the new binding and cleared any old pending requests. */
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGIntentBinding OnGameplayBinding;

	/** Authority only. Return an empty string to reject. Recheck the target, verbs and ownership here. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay")
	FString BuildGameplayPlan(const FString& Player, const FString& Scope, const FESGIntent& Intent) const;
	/** Only return a public reason that this viewer may still see. The default never forwards private detail. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay")
	FString GameplayPublicReason(const FESGIntent& Intent, const FString& PrivateReason) const;
	/** Map a private one-based step to an authorized zero-based offer action. Return -1 for private. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay")
	int32 GameplayPublicAction(const FESGIntent& Intent, const FString& PrivateReason, int32 PrivateStep) const;
private:
	UFUNCTION(Server, Reliable) void ServerIntent(FGuid Binding, const FESGIntent& Intent);
	UFUNCTION(Client, Reliable) void ClientBound(FGuid Binding, FGuid WorldId, int64 Epoch);
	UFUNCTION(Client, Reliable) void ClientAnswer(FGuid Binding, FGuid RequestId, const FESGReceipt& Result);
	FString ProfileId, StateScope, Issuer;
	void ClearLane();
	void PumpLane();
	bool Dispatch(const FESGIntent& Intent);
	FGuid Current, BoundWorld;
	int64 BoundEpoch = 0;
	TArray<FESGIntent> Lane;
	FTimerHandle Backoff;
	int32 BusyCount = 0;
	bool bBlocked = false;
	TSet<FGuid> Pending;
	TWeakPtr<class FESQLSession> BoundSession;
};
