// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLRead.h"
#include "ESQLReceipt.generated.h"

/** Use world and epoch from the managed save, an authenticated player and consecutive numbers starting at one. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLReceiptRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString WorldId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	int64 Epoch = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString PlayerId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	int64 Number = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	FString Operation;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Extended SQL")
	int32 Version = 1;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FESQLReceiptPin, const TArray<FESQLRecord>&, Rows,
	int64, Changes, bool, bReplayed, const FEFResult&, Result);

UCLASS()
class EXTENDEDSQL_API UESQLReceipt final : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Bind local named commands and return the stored result for a matching retry. Authority only. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Writes", meta=(BlueprintInternalUseOnly="true",
		WorldContext="WorldContextObject", DisplayName="Execute Replayable SQL Transaction"))
	static UESQLReceipt* ExecuteOnce(UObject* WorldContextObject, const FString& ProfileId,
		const FESQLReceiptRequest& Request, const TArray<FESQLNamedCommand>& Commands);

	static int64 Submit(TSharedRef<FESQLSession> Active, const FESQLReceiptRequest& Request,
		TArray<FESQLNamedCommand> Commands, FESQLSession::FCallback Callback);

	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLReceiptPin OnSuccess;
	UPROPERTY(BlueprintAssignable, Category="Extended SQL")
	FESQLReceiptPin OnFailure;
	virtual void Cancel() override;

protected:
	virtual void ExecuteAction() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;
	virtual FName GetResultSource() const override { return TEXT("ExtendedSQL"); }

private:
	FString Profile;
	FESQLReceiptRequest Identity;
	TArray<FESQLNamedCommand> Calls;
	bool bSubmitted = false;
};
