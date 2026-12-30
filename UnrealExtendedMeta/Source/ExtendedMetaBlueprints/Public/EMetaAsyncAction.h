// Copyright Moon Punch Games. All Rights Reserved.
#pragma once
#include "Async/EFAsyncActionBase.h"
#include "EMetaSubsystem.h"
#include "EMetaAsyncAction.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEMetaReplyPin, const FEMetaReply&, Reply);

/** Completion data belongs to this call only. Never print access tokens or user proofs. */
UCLASS(meta=(ExposedAsyncProxy="Request"))
class EXTENDEDMETABLUEPRINTS_API UEMetaAsyncAction : public UEFAsyncActionBase
{
    GENERATED_BODY()
public:
    UPROPERTY(BlueprintAssignable, Category="Meta")
    FEMetaReplyPin OnSuccess;

    UPROPERTY(BlueprintAssignable, Category="Meta")
    FEFAsyncFailurePin OnFailure;

    UFUNCTION(BlueprintCallable, meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", AutoCreateRefTerm="Arguments"), Category="Extended Framework|Meta")
    static UEMetaAsyncAction* MetaRequest(UObject* WorldContextObject, FName Operation, const TMap<FString,FString>& Arguments);

    UFUNCTION(BlueprintCallable, meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject"), Category="Extended Framework|Meta")
    static UEMetaAsyncAction* MetaLogin(UObject* WorldContextObject, bool bClassicIOS = false);

    UFUNCTION(BlueprintCallable, meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject"), Category="Extended Framework|Meta")
    static UEMetaAsyncAction* MetaShareLink(UObject* WorldContextObject, const FString& Url);

    /** Supply bytes obtained from an explicit user selection. No filesystem access. */
    UFUNCTION(BlueprintCallable, meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject"), Category="Extended Framework|Meta")
    static UEMetaAsyncAction* MetaSharePhoto(UObject* WorldContextObject, const TArray<uint8>& ImageBytes);

protected:
    virtual void ExecuteAction() override;
    virtual void BroadcastFailure(const FEFResult& Result) override { OnFailure.Broadcast(Result); }
    virtual void CancelWork() override;
    virtual FName GetResultSource() const override { return TEXT("Meta"); }
private:
    FEMetaArgs Values;
    FName OperationName;
    FGuid Id;
    TWeakObjectPtr<UEMetaSubsystem> OwnerSubsystem;
};
