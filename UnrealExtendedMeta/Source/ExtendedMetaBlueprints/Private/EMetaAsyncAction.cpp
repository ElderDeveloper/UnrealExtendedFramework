// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaAsyncAction.h"
#include "Modules/ModuleManager.h"
#include "Misc/Base64.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, ExtendedMetaBlueprints)

UEMetaAsyncAction* UEMetaAsyncAction::MetaRequest(UObject* WorldContextObject, FName Operation, const TMap<FString,FString>& Arguments)
{
    auto* Node = NewObject<UEMetaAsyncAction>();
    Node->OperationName = Operation;
    Node->Values = Arguments;
    Node->InitAsyncAction(WorldContextObject);
    return Node;
}

UEMetaAsyncAction* UEMetaAsyncAction::MetaLogin(UObject* WorldContextObject, bool bClassicIOS)
{
    FEMetaArgs Args;
    if (bClassicIOS) Args.Add(TEXT("Tracking"), TEXT("Classic"));
    return MetaRequest(WorldContextObject, TEXT("Mobile.Login"), Args);
}

UEMetaAsyncAction* UEMetaAsyncAction::MetaShareLink(UObject* WorldContextObject, const FString& Url)
{
    return MetaRequest(WorldContextObject, TEXT("Mobile.Share"), {{TEXT("Url"),Url}});
}

UEMetaAsyncAction* UEMetaAsyncAction::MetaSharePhoto(UObject* WorldContextObject, const TArray<uint8>& ImageBytes)
{
    auto* Node = MetaRequest(WorldContextObject, TEXT("Mobile.SharePhoto"), {});
    if (ImageBytes.IsEmpty() || ImageBytes.Num() > 1024 * 1024)
        Node->FailInvalidArgument(TEXT("Select one JPEG or PNG up to 1 MiB."));
    else
        Node->Values.Add(TEXT("ImageBase64"), FBase64::Encode(ImageBytes));
    return Node;
}

UEMetaAsyncAction* UEMetaAsyncAction::MetaQuestUnlockFromCatalog(UObject* WorldContextObject, FName GameId)
{
    return MetaRequest(WorldContextObject, TEXT("Quest.Unlock"), {{TEXT("CatalogId"), GameId.ToString()}});
}

UEMetaAsyncAction* UEMetaAsyncAction::MetaQuestSubmitCatalogScore(UObject* WorldContextObject, FName GameId, int64 Score)
{
    return MetaRequest(WorldContextObject, TEXT("Quest.SubmitScore"),
        {{TEXT("CatalogId"), GameId.ToString()}, {TEXT("Score"), LexToString(Score)}});
}

void UEMetaAsyncAction::ExecuteAction()
{
    FEMetaArgs Inputs = MoveTemp(Values);
    UEMetaSubsystem* Meta = RequireGameInstanceSubsystem<UEMetaSubsystem>();
    if (!Meta) return;
    OwnerSubsystem = Meta;
    Id = Meta->Execute(OperationName, Inputs, MakeWeakCallback<FEMetaReply>([this](FEMetaReply Reply)
    {
        if (!FinishAction()) return;
        if (Reply.Result.IsSuccess()) OnSuccess.Broadcast(Reply);
        else OnFailure.Broadcast(Reply.Result);
    }));
    // A login can synchronously cancel older requests whose listeners cancel this node
    // before Execute returns its ID. A completed synchronous call has already been removed.
    if (IsFinished() && Id.IsValid() && OwnerSubsystem.IsValid()) OwnerSubsystem->CancelRequest(Id);
}

void UEMetaAsyncAction::CancelWork()
{
    Values.Reset();
    if (Id.IsValid() && OwnerSubsystem.IsValid()) OwnerSubsystem->CancelRequest(Id);
}
