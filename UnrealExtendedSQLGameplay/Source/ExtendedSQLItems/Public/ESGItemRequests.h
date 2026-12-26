// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGIntentComponent.h"
#include "ESGItemRequests.generated.h"

UENUM(BlueprintType)
enum class EESGItemRequestState : uint8
{
	Ready,
	Pending,
	Retry
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FESGItemRequestChanged, const FString&, Button, FGuid, RequestId,
	EESGItemRequestState, State, const FESGReceipt&, Receipt);

/** Local button state on the owning player controller. The existing gameplay
 * intent component still owns authentication, RPC transport and disclosure. */
UCLASS(ClassGroup=(Gameplay), meta=(BlueprintSpawnableComponent))
class EXTENDEDSQLITEMS_API UESGItemRequests final : public UActorComponent
{
	GENERATED_BODY()
public:
	/** Send a project-offered verb and selection. A false return means no new send.
	 * Use one stable button ID for every input method that activates this offer. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Items")
	bool SendItemRequest(const FString& Button, const FESGIntent& Offer);

	/** Retry a nonterminal answer with the identical GUID, offer and revision. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Items")
	bool RetryItemRequest(const FString& Button);

	/** Bind the normal action button's enabled state to this result. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Items")
	bool CanSendItemRequest(const FString& Button) const;

	UFUNCTION(BlueprintPure, Category="Extended SQL|Items")
	EESGItemRequestState ItemRequestState(const FString& Button, FGuid& RequestId) const;

	/** Pending carries an empty receipt. Ready or Retry carries the public reply.
	 * A binding change releases the old button with outcome_unknown. */
	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Items")
	FESGItemRequestChanged OnItemRequestChanged;
	DECLARE_MULTICAST_DELEGATE_FourParams(FNativeChanged,const FString&,FGuid,EESGItemRequestState,const FESGReceipt&);
	FNativeChanged OnNativeChanged;

protected:
	virtual void OnUnregister() override;

private:
	struct FEntry
	{
		FESGIntent Offer;
		bool bRetry = false;
	};
	TMap<FString,FEntry> Requests;
	TWeakObjectPtr<UESGIntentComponent> Channel;
	FDelegateHandle ReceiptHandle, BindingHandle, FrameHandle;

	UESGIntentComponent* FindChannel() const;
	bool Dispatch(const FString& Button, FESGIntent Offer, bool bRetry);
	void Receive(FGuid RequestId, const FESGReceipt& Receipt);
	void Rebound(bool bBound);
	void CheckChannel();
	void Detach();
	void Notify(FString Button, FGuid ID, EESGItemRequestState State, const FESGReceipt& Receipt);
};
