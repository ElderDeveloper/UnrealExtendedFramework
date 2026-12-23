// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Async/EFAsyncActionBase.h"
#include "ESQLSession.h"
#include "ESQLDecision.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESQLDecisionPin, int32, Seed, bool, bReplayed, const FEFResult&, Result);

/** One durable random stream seed per managed world, operation and occurrence. */
UCLASS()
class EXTENDEDSQL_API UESQLDecision final : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	/** First use commits a fresh seed. A retry with a changed fingerprint fails. Include the algorithm version in the fingerprint. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|World", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Get or Create SQL Random Decision"))
	static UESQLDecision* RandomDecision(UObject* WorldContextObject, const FString& ProfileId,
		const FString& Operation, const FString& Occurrence, const FString& InputFingerprint);

	/** Game thread. Pass the returned seed to FRandomStream. Result.bReceiptReplay identifies retries. */
	static int64 Request(TSharedRef<FESQLSession> Active, FString Operation, FString Occurrence,
		FString InputFingerprint, TFunction<void(FESQLResult, int32)> Reply);

	UPROPERTY(BlueprintAssignable, Category="Extended SQL|World")
	FESQLDecisionPin OnSuccess;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL|World")
	FESQLDecisionPin OnFailure;

	virtual void Cancel() override;

protected:
	virtual void ExecuteAction() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;
	virtual FName GetResultSource() const override { return TEXT("ExtendedSQL"); }

private:
	FString Profile, OperationId, OccurrenceId, Fingerprint;
	TWeakPtr<FESQLSession> Session;
	int64 Ticket = 0;
};
