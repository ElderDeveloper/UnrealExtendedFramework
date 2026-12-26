// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGIntentComponent.h"
#include "ESGEffectAction.generated.h"

/** Host policy helper. Check project access and derive the current owner generation before calling. */
UCLASS()
class EXTENDEDSQLEFFECTS_API UESGEffectActionPolicy final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Build the permitted step or return an empty string. AllowedAction must come from the host. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Effects")
	static FString ResolveEffectAction(const FString& Player, const FESGIntent& Intent, const FString& AllowedAction,
		int64 OwnerGeneration, int64 CancelOccurrence = 0);
};

/** One authenticated controller request. Local authority and remote owners use the same path. */
UCLASS()
class EXTENDEDSQLEFFECTS_API UESGEffectAction final : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()
public:
	/** Use a host-offered action. Preserve the GUID and both revisions across retries. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Effects", meta=(BlueprintInternalUseOnly="true"))
	static UESGEffectAction* UseEffectAction(UESGIntentComponent* ControllerChannel, const FString& Action,
		int32 ActionVersion, int64 OfferedRevision, FGuid RequestId);

	/** Cancel the offered occurrence with a fresh request. This never refunds an admission. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Effects", meta=(BlueprintInternalUseOnly="true"))
	static UESGEffectAction* CancelEffectAction(UESGIntentComponent* ControllerChannel, int64 Occurrence,
		int32 ActionVersion, int64 OfferedRevision, FGuid RequestId);

	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Effects") FESGReplyPin Completed;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL|Effects") FESGReplyPin Refused;
	DECLARE_MULTICAST_DELEGATE_OneParam(FNativeResult, const FESGReceipt&);
	FNativeResult OnNativeResult;
	virtual void Activate() override;
	virtual void BeginDestroy() override;
private:
	TWeakObjectPtr<UESGIntentComponent> Channel;
	FESGIntent Offer;
	bool bStarted = false, bDone = false;
	double Deadline = 0;
	FDelegateHandle ReceiptHandle, BindingHandle, FrameHandle;
	void Answer(FGuid Key, const FESGReceipt& Receipt);
	void Rebound(bool bBound);
	void CheckConnection();
	void Fail(const TCHAR* Reason);
	void Finish(const FESGReceipt& Receipt);
	void Detach();
};
