// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "ESGEffectCalculation.generated.h"

class FESQLSession;

/** Resolve the private ticket returned by effect_calculation before submission.
 * A successful reply is a complete, trusted effect_apply or effect_capture step.
 * Preserve its input bytes and request identity until the receipt is final. */
struct EXTENDEDSQLEFFECTS_API FESGEffectCalculation
{
	using FReply = TFunction<void(FString Step, FString Reason)>;
	static void Resolve(TSharedRef<FESQLSession> Session, const FString& Ticket, FReply Reply);
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESGEffectCalculationPin, const FString&, Value);

/** Authority-only capture. Worker functions never receive a UObject. */
UCLASS()
class EXTENDEDSQLEFFECTS_API UESGCalculateEffect final : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Effects",
		meta=(WorldContext="WorldContextObject", BlueprintInternalUseOnly="true"))
	static UESGCalculateEffect* CalculateEffect(UObject* WorldContextObject, const FString& Profile, const FString& Ticket);
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGEffectCalculationPin Completed;
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGEffectCalculationPin Failed;
	virtual void Activate() override;
private:
	TWeakObjectPtr<UObject> Context;
	FString ProfileId, Input;
	void Finish(const FString& Step, const FString& Reason);
};
