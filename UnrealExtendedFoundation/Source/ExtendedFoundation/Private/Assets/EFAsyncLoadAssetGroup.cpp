// Copyright Moon Punch Games. All Rights Reserved.

#include "Assets/EFAsyncLoadAssetGroup.h"

#include "Assets/EFAssetLoadSubsystem.h"

UEFAsyncLoadAssetGroup* UEFAsyncLoadAssetGroup::LoadAssetGroup(UObject* Owner, const TArray<FEFAssetItem>& Items,
	FEFAssetRequestOptions Options)
{
	auto* Node = NewObject<UEFAsyncLoadAssetGroup>();
	// The subsystem owns the only deadline, including for queued delivery.
	Node->InitAsyncAction(Owner);
	Node->Inputs = Items;
	Node->Policy = Options;
	return Node;
}

void UEFAsyncLoadAssetGroup::ExecuteAction()
{
	UEFAssetLoadSubsystem* Service = RequireGameInstanceSubsystem<UEFAssetLoadSubsystem>();
	if (!Service) return;
	Loader = Service;
	const TWeakObjectPtr<UEFAsyncLoadAssetGroup> Weak(this);
	Ticket = Service->RequestAssets(GetWorldContextObject(), Inputs, Policy,
		[Weak, WeakService = Loader](const FEFAssetBatchResult& Batch)
		{
			auto* Node = Weak.Get();
			if (!Node || !Node->FinishAction())
			{
				if (WeakService.IsValid() && Batch.Lease.IsValid()) WeakService->ReleaseLease(Batch.Lease);
				return;
			}
			if (Batch.Result.IsSuccess()) Node->OnSuccess.Broadcast(Batch);
			else Node->OnFailure.Broadcast(Batch);
		},
		[Weak]()
		{
			// World teardown / lost owner. Drop the game-instance registration without firing pins.
			if (auto* Node = Weak.Get()) Node->FinishAction();
		});
	if (!Ticket.IsValid()) FailInvalidArgument(TEXT("Invalid asset request owner, scope or deadline."));
}

void UEFAsyncLoadAssetGroup::CancelWork()
{
	if (Loader.IsValid() && Ticket.IsValid()) Loader->CancelRequest(Ticket);
}

void UEFAsyncLoadAssetGroup::BeginDestroy()
{
	if (!IsFinished()) CancelWork();
	Super::BeginDestroy();
}

void UEFAsyncLoadAssetGroup::BroadcastFailure(const FEFResult& Result)
{
	FEFAssetBatchResult Batch;
	Batch.Result = Result;
	Batch.RequestId = Ticket;
	for (const FEFAssetItem& Input : Inputs)
	{
		FEFAssetItemResult& Item = Batch.Items.AddDefaulted_GetRef();
		Item.Path = Input.Path;
		Item.Result = Result;
	}
	OnFailure.Broadcast(Batch);
}
