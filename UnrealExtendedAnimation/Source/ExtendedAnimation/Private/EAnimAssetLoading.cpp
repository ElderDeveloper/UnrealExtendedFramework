// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimAssetLoading.h"

#include "Assets/EFAssetLoading.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
#include "Assets/EFAssetLoadSubsystem.h"
#include "Subsystems/EFSubsystems.h"
#endif

TFunction<void()> EAnimAssetLoading::Request(UObject* Owner, FName Group, UClass* Type,
	TArray<FSoftObjectPath> Paths, TFunction<void()> Complete, int64 BytesPerAsset)
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
	if (UGameInstance* Game = EF::GetGameInstance(Owner))
	{
		auto* Loader = Game->GetSubsystem<UEFAssetLoadSubsystem>();
		if (!Loader) return nullptr;
		TArray<FEFAssetItem> Items;
		Items.Reserve(Paths.Num());
		for (const auto& Path : Paths)
		{
			auto& Item = Items.AddDefaulted_GetRef();
			Item.Path = Path;
			Item.ExpectedClass = Type;
			Item.EstimatedBytes = BytesPerAsset;
		}
		FEFAssetRequestOptions Options;
		Options.Group = Group;
		const TWeakObjectPtr<UEFAssetLoadSubsystem> Service(Loader);
		const auto Ticket = Loader->RequestAssets(Owner, Items, Options,
			[Service, Complete = MoveTemp(Complete)](const FEFAssetBatchResult& Batch)
			{
				// Consumers validate their revision and resolve each reference before returning.
				Complete();
				if (Batch.Lease.IsValid() && Service.IsValid()) Service->ReleaseLease(Batch.Lease);
			});
		if (!Ticket.IsValid()) return nullptr;
		return [Service, Ticket]() { if (Service.IsValid()) Service->CancelRequest(Ticket); };
	}
#endif
	// Standalone page pools and editor previews have no game instance. Foundation < 1.9
	// offers only this API. Never retry a rejected game request on the process loader.
	auto Handle = EFAssets::Preload(MoveTemp(Paths), MoveTemp(Complete));
	if (!Handle) return nullptr;
	return [Handle]() { Handle->CancelHandle(); };
}
