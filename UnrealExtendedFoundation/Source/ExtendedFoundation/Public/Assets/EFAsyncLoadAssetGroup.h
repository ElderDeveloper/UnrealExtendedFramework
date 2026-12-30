// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Assets/EFAssetLoadTypes.h"
#include "Async/EFAsyncActionBase.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "EFAsyncLoadAssetGroup.generated.h"

class UEFAssetLoadSubsystem;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFAssetGroupPin, const FEFAssetBatchResult&, Batch);

/** Cancel the pending action, or release Batch.Lease after using a successful group. */
UCLASS(meta = (ExposedAsyncProxy = "AsyncTask"))
class EXTENDEDFOUNDATION_API UEFAsyncLoadAssetGroup : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable)
	FEFAssetGroupPin OnSuccess;
	UPROPERTY(BlueprintAssignable)
	FEFAssetGroupPin OnFailure;

	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Assets", meta = (BlueprintInternalUseOnly = "true",
		DisplayName = "Load Asset Group", DefaultToSelf = "Owner", AutoCreateRefTerm = "Items"))
	static UEFAsyncLoadAssetGroup* LoadAssetGroup(UObject* Owner, const TArray<FEFAssetItem>& Items, FEFAssetRequestOptions Options);

	virtual void BeginDestroy() override;

protected:
	virtual void ExecuteAction() override;
	virtual void CancelWork() override;
	virtual void BroadcastFailure(const FEFResult& Result) override;
	virtual FName GetResultSource() const override { return TEXT("Assets"); }

private:
	UPROPERTY(Transient)
	TArray<FEFAssetItem> Inputs;
	FEFAssetRequestOptions Policy;
	FEFAssetRequestId Ticket;
	TWeakObjectPtr<UEFAssetLoadSubsystem> Loader;
};

UCLASS()
class EXTENDEDFOUNDATION_API UEFAssetResultLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Never performs I/O. Keep the lease until done with the objects. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Assets")
	static UObject* GetLoadedAsset(const FEFAssetItemResult& Item) { return Item.Object.Get(); }
};
