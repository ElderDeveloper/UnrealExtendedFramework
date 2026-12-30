// Copyright Moon Punch Games. All Rights Reserved.
// UE type substitutes. Use real Foundation asset types and provider-id resolution.
#pragma once
#include "CoreMinimal.h"
#define UCLASS(...)
#define NAME_SIZE 1024
using FText = FString;
struct UObject { virtual ~UObject() = default; };
struct UDataAsset : UObject { static int StaticClass() { return 1; } };
template<class T> using TSubclassOf = int;
template<class T> T* Cast(UObject* O) { return dynamic_cast<T*>(O); }
enum class EEFPlatformCatalogKind { Achievement, Stat, Leaderboard };
struct FSoftObjectPath
{
    int value = 0;
    bool IsNull() const { return !value; }
    FSoftObjectPath ToSoftObjectPath() const { return *this; }
    bool operator==(const FSoftObjectPath&) const = default;
};
#include "Assets/EFAssetLoadTypes.h"
#include "Platform/EFPlatformCatalog.h"
#include "Catalog.inl"

struct UEFPlatformSettings
{
    FSoftObjectPath Catalog;
    static UEFPlatformSettings* Get() { static UEFPlatformSettings Settings; return &Settings; }
};
struct UEFAssetLoadSubsystem
{
    bool Accept = true;
    int Cancelled = 0, Released = 0;
    int64 LastId = 0;
    using FCompletion = TFunction<void(const FEFAssetBatchResult&)>;
    std::map<int64,FCompletion> Pending;
    std::set<int64> Leases;
    FEFAssetRequestId RequestAssets(UObject* Owner, const TArray<FEFAssetItem>& Items,
                                   const FEFAssetRequestOptions& Options, FCompletion Done)
    {
        assert(Owner && Items.Num() == 1 && Items[0].ExpectedClass == UEFPlatformCatalog::StaticClass());
        assert(Items[0].Path == UEFPlatformSettings::Get()->Catalog);
        assert(Options.Scope == EEFAssetLoadScope::GameInstance && Options.Group == "Meta.Quest.Catalog");
        assert(Options.TimeoutSeconds == 10);
        if (!Accept) return {};
        Pending[++LastId] = std::move(Done);
        return {FGuid{1}, LastId};
    }
    void CancelRequest(FEFAssetRequestId Id)
    {
        // Keep callbacks to model a late result racing the cancel.
        assert(Pending.count(Id.Id));
        ++Cancelled;
    }
    void ReleaseLease(FEFAssetLease Lease)
    {
        assert(Leases.erase(Lease.Id) == 1);
        ++Released;
    }
    void Deliver(int64 Id, UObject* Object)
    {
        auto Done = std::move(Pending.at(Id));
        Pending.erase(Id);
        FEFAssetBatchResult Batch;
        if (Object)
        {
            Batch.Result.bSuccess = true;
            Batch.Lease = {FGuid{1}, Id};
            Leases.insert(Id);
            Batch.Items.emplace_back().Object = Object;
        }
        Done(Batch);
        assert(Leases.empty());
    }
};
class UGameInstance : public UObject
{
public:
    UEFAssetLoadSubsystem Service;
    template<class T> T* GetSubsystem() { return &Service; }
};
