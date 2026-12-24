// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLEvents.h"
#include "ESQLCounter.generated.h"

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLCounterOptions
{
	GENERATED_BODY()

	/** Choose a unique reader per counter, subject and filter. Confirmation is always managed here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FESQLEventOptions Events;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString SubjectColumn;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FESQLValue Subject;
	/** Count matching rows when empty, otherwise sum a nonnegative integer column. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString AmountColumn;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TArray<int64> Milestones;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESQLCounterPin, int64, Total, int64, Threshold, const FEFResult&, Result);

/** Replays retained events then follows live commits. The total and reader cursor commit together. */
UCLASS(BlueprintType, meta=(ExposedAsyncProxy="Counter"))
class EXTENDEDSQL_API UESQLCountEvents final : public UESQLWatchAction
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Events", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Count SQL Events"))
	static UESQLCountEvents* CountEvents(UObject* WorldContextObject, const FString& ProfileId, const FESQLCounterOptions& Options);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Events")
	static FString SQLCounterSchema();

	UFUNCTION(BlueprintPure, Category="Extended SQL|Events")
	int64 GetSQLCounterTotal() const { return Total; }

	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnTotal, int64, int64);
	/** Zero threshold for initial or updated progress. Bind before Activate(). */
	FOnTotal OnTotal;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLCounterPin OnProgress;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLCounterPin OnMilestone;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLCounterPin OnFailure;

protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;

private:
	void Page(int64 Id, const TArray<FESQLRecord>& Records);
	bool Load(int64& Stored) const;
	void Publish();
	FString Profile;
	FESQLCounterOptions Settings;
	TWeakPtr<FESQLSession> Session;
	TSharedPtr<FESQLEventConsumer> Subscription;
	int64 Total = 0, Watch = 0;
};
