// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemRequests.h"
#include "ESGContext.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CoreDelegates.h"

UESGIntentComponent* UESGItemRequests::FindChannel() const
{
	const auto* Player = Cast<APlayerController>(GetOwner());
	if (!IsRegistered() || !IsValid(Player) || !Player->IsLocalController()) return nullptr;
	auto* Found = Player->FindComponentByClass<UESGIntentComponent>();
	return IsValid(Found) && Found->IsRegistered() ? Found : nullptr;
}

bool UESGItemRequests::CanSendItemRequest(const FString& Button) const
{
	return ESG::Id(Button) && Requests.Num()<16 && !Requests.Contains(Button) && FindChannel()!=nullptr;
}

EESGItemRequestState UESGItemRequests::ItemRequestState(const FString& Button, FGuid& RequestId) const
{
	const auto* Entry=Requests.Find(Button);
	RequestId=Entry ? Entry->Offer.RequestId : FGuid();
	if (!Entry) return EESGItemRequestState::Ready;
	return Entry->bRetry ? EESGItemRequestState::Retry : EESGItemRequestState::Pending;
}

bool UESGItemRequests::SendItemRequest(const FString& Button, const FESGIntent& Offer)
{
	if (!CanSendItemRequest(Button) || !Offer.IsValid()) return false;
	for (const auto& Entry : Requests)
		if (Entry.Value.Offer.RequestId==Offer.RequestId) return false;
	return Dispatch(Button,Offer,false);
}

bool UESGItemRequests::RetryItemRequest(const FString& Button)
{
	const auto* Current=Requests.Find(Button);
	return Current && Current->bRetry && Dispatch(Button,Current->Offer,true);
}

bool UESGItemRequests::Dispatch(const FString& Button, FESGIntent Offer, bool bRetry)
{
	auto* Found=FindChannel();
	if (!Found) return false;
	if (Channel.Get()!=Found)
	{
		if (!Requests.IsEmpty()) return false;
		Detach();
		Channel=Found;
		ReceiptHandle=Found->OnNativeReceipt.AddUObject(this,&UESGItemRequests::Receive);
		BindingHandle=Found->OnNativeBinding.AddUObject(this,&UESGItemRequests::Rebound);
	}
	// A local controller can answer during the RPC call. Publish Pending only
	// for sends that still have an outstanding reply when the call returns.
	Requests.Add(Button,FEntry{Offer,false});
	if (!Found->SendGameplayIntent(Offer))
	{
		if (bRetry) Requests.FindChecked(Button).bRetry=true;
		else Requests.Remove(Button);
		return false;
	}
	if (!IsValid(this)) return true;
	const auto* StillPending=Requests.Find(Button);
	if (StillPending && !StillPending->bRetry && StillPending->Offer.RequestId==Offer.RequestId)
	{
		if (!FrameHandle.IsValid()) FrameHandle=FCoreDelegates::OnEndFrame.AddUObject(this,&UESGItemRequests::CheckChannel);
		Notify(Button,Offer.RequestId,EESGItemRequestState::Pending,{});
	}
	return true;
}

void UESGItemRequests::Receive(FGuid RequestId, const FESGReceipt& Receipt)
{
	FString Button;
	for (const auto& Entry : Requests)
		if (Entry.Value.Offer.RequestId==RequestId && !Entry.Value.bRetry) { Button=Entry.Key; break; }
	if (Button.IsEmpty()) return;
	if (Receipt.Terminal) Requests.Remove(Button);
	else
	{
		Requests.FindChecked(Button).bRetry=true;
		if (!FrameHandle.IsValid()) FrameHandle=FCoreDelegates::OnEndFrame.AddUObject(this,&UESGItemRequests::CheckChannel);
	}
	if (Requests.IsEmpty() && FrameHandle.IsValid())
	{
		FCoreDelegates::OnEndFrame.Remove(FrameHandle);
		FrameHandle.Reset();
	}
	Notify(Button,RequestId,Receipt.Terminal ? EESGItemRequestState::Ready : EESGItemRequestState::Retry,Receipt);
}

void UESGItemRequests::Notify(FString Button, FGuid ID, EESGItemRequestState State, const FESGReceipt& Receipt)
{
	OnNativeChanged.Broadcast(Button,ID,State,Receipt);
	if (IsValid(this) && IsRegistered()) OnItemRequestChanged.Broadcast(Button,ID,State,Receipt);
}

void UESGItemRequests::Rebound(bool)
{
	auto Old=MoveTemp(Requests);
	Requests.Reset();
	Detach();
	FESGReceipt Missing;
	Missing.Reason=TEXT("outcome_unknown");
	for (const auto& Pair : Old)
	{
		if (!IsValid(this) || !IsRegistered()) break;
		Notify(Pair.Key,Pair.Value.Offer.RequestId,EESGItemRequestState::Ready,Missing);
	}
}

void UESGItemRequests::CheckChannel()
{
	if (!Channel.IsValid() || Channel.Get()!=FindChannel()) Rebound(false);
}

void UESGItemRequests::Detach()
{
	if (auto* Bound=Channel.Get())
	{
		Bound->OnNativeReceipt.Remove(ReceiptHandle);
		Bound->OnNativeBinding.Remove(BindingHandle);
	}
	if (FrameHandle.IsValid()) FCoreDelegates::OnEndFrame.Remove(FrameHandle);
	FrameHandle.Reset();
	BindingHandle.Reset();
	ReceiptHandle.Reset();
	Channel.Reset();
}

void UESGItemRequests::OnUnregister()
{
	Detach();
	Requests.Reset();
	Super::OnUnregister();
}
