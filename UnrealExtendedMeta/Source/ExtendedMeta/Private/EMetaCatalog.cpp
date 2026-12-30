// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaSubsystem.h"
#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 9, "UnrealExtendedMeta");
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
#include "Assets/EFAssetLoadSubsystem.h"
#include "Engine/GameInstance.h"
#include "Platform/EFPlatformCatalog.h"
#include "Platform/EFPlatformSettings.h"

namespace EMetaCatalog
{
    // Resolve an existing entry only. Do not intern caller strings or accept an unknown id as a store id.
    static FString Resolve(const UEFPlatformCatalog& Catalog, FName Operation, const FString& GameId)
    {
        const auto Kind = Operation == TEXT("Quest.Unlock") ? EEFPlatformCatalogKind::Achievement : EEFPlatformCatalogKind::Leaderboard;
        const auto& Entries = Catalog.GetEntries(Kind);
        const FEFPlatformCatalogEntry* Match = nullptr;
        for (const auto& Entry : Entries)
        {
            if (Entry.Id.IsNone() || !Entry.Id.ToString().Equals(GameId, ESearchCase::IgnoreCase)) continue;
            if (Match) return {};
            Match = &Entry;
        }
        if (!Match) return {};

        const FName Provider(TEXT("MetaQuest"));
        const FString Id = Catalog.ToProviderId(Kind, Match->Id, Provider);
        if (Id.IsEmpty() || Id.Len() > 128 || Id.Len() != FCString::Strlen(*Id)) return {};
        // Include collisions with unoverridden entries. Preserve the original store spelling on success.
        for (const auto& Entry : Entries)
        {
            if (&Entry == Match) continue;
            const FString* Override = Entry.ProviderIds.Find(Provider);
            const FString Other = Override && !Override->IsEmpty() ? *Override : Entry.Id.ToString();
            if (Other.Equals(Id, ESearchCase::IgnoreCase)) return {};
        }
        return Id;
    }

    static FEMetaReply Failure(const FEFResult& Result)
    {
        FEMetaReply Reply;
        Reply.Result = Result;
        return Reply;
    }
}

void UEMetaSubsystem::StartCatalogWrite(FGuid RequestId, FName Operation, const FEMetaArgs& Args, float Limit)
{
    const FString GameId = Args.FindRef(TEXT("CatalogId"));
    if (GameId.IsEmpty() || GameId.Len() >= NAME_SIZE || GameId.Len() != FCString::Strlen(*GameId)
        || GameId.TrimStartAndEnd().Len() != GameId.Len())
        return Complete(RequestId, EMetaCatalog::Failure(FEFResult::InvalidArgument(TEXT("Meta"), TEXT("Invalid catalog id"))));

    auto* Loader = GetGameInstance()->GetSubsystem<UEFAssetLoadSubsystem>();
    const auto Path = UEFPlatformSettings::Get()->Catalog.ToSoftObjectPath();
    if (!Bridge->IsReady() || !Loader || Path.IsNull())
        return Complete(RequestId, EMetaCatalog::Failure(FEFResult::NotAvailable(TEXT("Meta"), TEXT("Quest account or platform catalog unavailable"))));

    FEFAssetItem Item;
    Item.Path = Path;
    Item.ExpectedClass = UEFPlatformCatalog::StaticClass();
    FEFAssetRequestOptions Options;
    Options.Group = TEXT("Meta.Quest.Catalog");
    Options.Scope = EEFAssetLoadScope::GameInstance;
    Options.TimeoutSeconds = Limit;

    FEMetaArgs Inputs;
    if (Args.Contains(TEXT("ExpectedUser"))) Inputs.Add(TEXT("ExpectedUser"), Args.FindRef(TEXT("ExpectedUser")));
    if (Operation == TEXT("Quest.SubmitScore")) Inputs.Add(TEXT("Score"), Args.FindRef(TEXT("Score")));
    TWeakObjectPtr<UEMetaSubsystem> Weak(this);
    TWeakObjectPtr<UEFAssetLoadSubsystem> Service(Loader);
    const auto Ticket = Loader->RequestAssets(this, {Item}, Options,
        [Weak, Service, RequestId, Operation, GameId, Path, Inputs = MoveTemp(Inputs)](const FEFAssetBatchResult& Batch) mutable
        {
            const auto* Catalog = Batch.Result.IsSuccess() && Batch.Items.Num() == 1 && Batch.Lease.IsValid()
                ? Cast<UEFPlatformCatalog>(Batch.Items[0].Object.Get()) : nullptr;
            const bool bLoaded = Catalog != nullptr;
            const FString Id = Catalog ? EMetaCatalog::Resolve(*Catalog, Operation, GameId) : FString();
            if (Service.IsValid() && Batch.Lease.IsValid()) Service->ReleaseLease(Batch.Lease);

            // Release can notify observers. Reacquire state only afterwards, including on a cache hit.
            auto* Self = Weak.Get();
            auto* PendingWrite = Self ? Self->Requests.Find(RequestId) : nullptr;
            if (!PendingWrite || !PendingWrite->CancelLoad) return;
            PendingWrite->CancelLoad = nullptr;
            if (Self->bStopping || PendingWrite->Generation != Self->Generation || Batch.Result.IsCancelled())
                return Self->Complete(RequestId, EMetaCatalog::Failure(FEFResult::Cancelled(TEXT("Meta"))));
            if (Batch.Result.IsTimedOut() || FPlatformTime::Seconds() >= PendingWrite->Deadline)
                return Self->Complete(RequestId, EMetaCatalog::Failure(FEFResult::TimedOut(TEXT("Meta"), PendingWrite->TimeoutSeconds)));
            if (!bLoaded || !Service.IsValid() || Path != UEFPlatformSettings::Get()->Catalog.ToSoftObjectPath()
                || !Self->Bridge || !Self->Bridge->IsReady())
                return Self->Complete(RequestId, EMetaCatalog::Failure(FEFResult::NotAvailable(TEXT("Meta"), TEXT("Quest account or platform catalog unavailable"))));
            if (Id.IsEmpty())
                return Self->Complete(RequestId, EMetaCatalog::Failure(FEFResult::InvalidArgument(TEXT("Meta"), TEXT("Missing or ambiguous Quest catalog entry"))));

            Inputs.Add(TEXT("Id"), Id);
            Self->Dispatch(RequestId, Operation, Inputs);
        });
    if (!Ticket.IsValid())
        return Complete(RequestId, EMetaCatalog::Failure(FEFResult::NotAvailable(TEXT("Meta"), TEXT("Platform catalog load rejected"))));
    if (FRequest* Request = Requests.Find(RequestId))
    {
        Request->CancelLoad = [Service, Ticket]()
        {
            if (Service.IsValid()) Service->CancelRequest(Ticket);
        };
    }
    else if (Service.IsValid()) Service->CancelRequest(Ticket);
}
#endif
