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

void UEMetaAsyncAction::ExecuteAction()
{
    UEMetaSubsystem* Meta = RequireGameInstanceSubsystem<UEMetaSubsystem>();
    if (!Meta) return;
    OwnerSubsystem = Meta;
    Id = Meta->Execute(OperationName, Values, MakeWeakCallback<FEMetaReply>([this](FEMetaReply Reply)
    {
        if (!FinishAction()) return;
        if (Reply.Result.IsSuccess()) OnSuccess.Broadcast(Reply);
        else OnFailure.Broadcast(Reply.Result);
    }));
    Values.Reset();
}

void UEMetaAsyncAction::CancelWork()
{
    if (OwnerSubsystem.IsValid()) OwnerSubsystem->CancelRequest(Id);
}
