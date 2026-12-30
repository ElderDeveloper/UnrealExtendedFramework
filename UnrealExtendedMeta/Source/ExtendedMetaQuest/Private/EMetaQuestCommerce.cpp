// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaQuestNative.h"

#if WITH_EMETA_QUEST
namespace EMetaQuest
{
static const TCHAR* ProductKind(ovrProductType Type)
{
    switch (Type)
    {
    case ovrProductType_CONSUMABLE: return TEXT("Consumable");
    case ovrProductType_DURABLE: return TEXT("Durable");
    default: return nullptr; // Subscription renewals need a separate grant and integration.
    }
}

void FQuestBridge::Checkout(FCall Call)
{
    if (Call->Operation == TEXT("Quest.Purchases"))
        return Send(Call, EStep::Purchases, ovr_IAP_GetViewerPurchases());

    const FString Sku = Call->Get(TEXT("Sku"));
    if (!ContainsId(Session->Policy.Products, Sku)) return Reject(Call, TEXT("UnknownProduct"));
    if (Call->Operation == TEXT("Quest.Checkout"))
    {
        if (UncertainCheckouts.Contains(Sku)) return Reject(Call, TEXT("ReconcilePurchases"));
        for (const auto& Pair : InFlight)
            if (Pair.Value->Operation == Call->Operation) return Reject(Call, TEXT("CheckoutBusy"));
    }
    // Even a direct checkout must validate the live SKU and product type before opening UI.
    FTCHARToUTF8 Name(*Sku);
    const char* Names[] = {Name.Get()};
    Send(Call, EStep::Products, ovr_IAP_GetProductsBySKU(Names, 1));
}

void FQuestBridge::Products(FCall Call, ovrMessageHandle Message)
{
    const auto List = ovr_Message_GetProductArray(Message);
    if (!List || ovr_ProductArray_GetSize(List) != 1) return Reject(Call, TEXT("ProductUnavailable"));
    const auto Item = ovr_ProductArray_GetElement(List, 0);
    const FString Sku = Call->Get(TEXT("Sku"));
    if (!Item || !String(ovr_Product_GetSKU(Item)).Equals(Sku, ESearchCase::CaseSensitive)) return Reject(Call, TEXT("UnexpectedProduct"));
    const auto Kind = ProductKind(ovr_Product_GetType(Item));
    if (!Kind) return Reject(Call, TEXT("UnsupportedProductType"));
    if (Call->Operation == TEXT("Quest.Checkout"))
        return Send(Call, EStep::Checkout, ovr_IAP_LaunchCheckoutFlow(TCHAR_TO_UTF8(*Sku)));

    auto& Fields = Call->Reply.Rows.AddDefaulted_GetRef().Fields;
    Fields.Add(TEXT("Sku"), Sku);
    Fields.Add(TEXT("Type"), Kind);
    Fields.Add(TEXT("Name"), String(ovr_Product_GetName(Item)));
    Fields.Add(TEXT("FormattedPrice"), String(ovr_Product_GetFormattedPrice(Item)));
    Call->Done(MoveTemp(Call->Reply));
}

bool FQuestBridge::AddPurchase(FCall Call, ovrPurchaseHandle Item)
{
    if (!Item) return false;
    const FString Sku = String(ovr_Purchase_GetSKU(Item));
    const auto Type = ovr_Purchase_GetType(Item);
    const auto Kind = ProductKind(Type);
    if (!Kind || !ContainsId(Session->Policy.Products, Sku)) return false;
    if (Call->Step == EStep::Checkout && !Call->Get(TEXT("Sku")).Equals(Sku, ESearchCase::CaseSensitive)) return false;
    if (Call->Step == EStep::CachedPurchases && Type != ovrProductType_DURABLE) return false;

    const FString Purchase = String(ovr_Purchase_GetPurchaseStrID(Item));
    auto& Fields = Call->Reply.Rows.AddDefaulted_GetRef().Fields;
    Fields.Add(TEXT("Sku"), Sku);
    Fields.Add(TEXT("Type"), Kind);
    Fields.Add(TEXT("PurchaseId"), Purchase);
    Fields.Add(TEXT("GrantTime"), LexToString(static_cast<uint64>(ovr_Purchase_GetGrantTime(Item))));
    Fields.Add(TEXT("ExpirationTime"), LexToString(static_cast<uint64>(ovr_Purchase_GetExpirationTime(Item))));
    // A shared or cached entitlement is not a new transaction. No client path grants or consumes goods.
    Fields.Add(TEXT("Verification"), Purchase.IsEmpty() || Purchase == TEXT("0") || Call->Step == EStep::CachedPurchases
        ? TEXT("Quarantined") : TEXT("ServerRequired"));
    return true;
}

void FQuestBridge::Purchases(FCall Call, ovrMessageHandle Message)
{
    const auto Rows = ovr_Message_GetPurchaseArray(Message);
    if (!Rows || ++Call->Pages > 64) return Reject(Call, TEXT("InvalidPurchaseList"));
    const bool bCached = Call->Step == EStep::CachedPurchases;
    for (size_t Index = 0; Index < ovr_PurchaseArray_GetSize(Rows); ++Index)
    {
        const auto Item = ovr_PurchaseArray_GetElement(Rows, Index);
        if (!Item) return Reject(Call, TEXT("InvalidPurchase"));
        AddPurchase(Call, Item);
    }
    if (ovr_PurchaseArray_HasNextPage(Rows))
        return Send(Call, Call->Step, ovr_IAP_GetNextPurchaseArrayPage(Rows));
    Call->Reply.Data.Add(TEXT("Cached"), bCached ? TEXT("1") : TEXT("0"));
    if (!bCached && Call->Revision == LastPurchaseChange)
    {
        // Do not offer a second checkout until the authoritative list no longer contains the SKU.
        UncertainCheckouts.Reset();
        for (const auto& Row : Call->Reply.Rows) UncertainCheckouts.Add(Row.Fields.FindRef(TEXT("Sku")));
    }
    Call->Done(MoveTemp(Call->Reply));
}
}
#endif
