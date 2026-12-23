// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWatch.h"
#include "ESQLPages.generated.h"

/** Map a stable output field ID to the corresponding :continuation parameter, in ORDER BY order. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLPageKey
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString FieldId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString Parameter;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bDescending = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLPageOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString Query;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TMap<FString, FESQLValue> Inputs;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	TArray<FESQLPageKey> Keys;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString LimitParameter = TEXT("page_size");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	int32 PageSize = 32;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	bool bAutoAdvance = true;
	/** A negative revision starts a new stream. With a resumed key, pass the prior revision. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	int64 ExpectedRevision = -1;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLPageProgress
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Delivered = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	int64 Revision = -1;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	FESQLKey Continuation;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL")
	bool bHasMore = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESQLPagePin, const TArray<FESQLRecord>&, Rows,
	const FESQLPageProgress&, Progress, const FEFResult&, Result);

/** One bounded named read per page. The contract needs space for PageSize plus one lookahead row. */
UCLASS(BlueprintType, meta=(ExposedAsyncProxy="PageReader"))
class EXTENDEDSQL_API UESQLReadPages final : public UESQLWatchAction
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Reads", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Read SQL Pages"))
	static UESQLReadPages* ReadPages(UObject* WorldContextObject, const FString& ProfileId, const FESQLPageOptions& Options);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Reads")
	bool RequestNextSQLPage();

	DECLARE_MULTICAST_DELEGATE_ThreeParams(FPageNative, const TArray<FESQLRecord>&, const FESQLPageProgress&, const FEFResult&);
	/** Each page including the last one, or a terminal failure. */
	FPageNative OnPageNative;

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLPagePin OnPage;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLPagePin OnCompleted;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLPagePin OnFailure;

protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;

private:
	void Submit();
	void Receive(FESQLResult Answer);
	void Reject(EESQLStatus Status, const FString& Reason);
	FString Profile;
	FESQLPageOptions Settings;
	FESQLPageProgress Progress;
	TWeakPtr<FESQLSession> Session;
	FDelegateHandle Closed, Retry;
	int64 Ticket = 0;
	bool bWaiting = false;
};
