// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectAction.h"

#include "ESGContext.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CoreDelegates.h"

FString UESGEffectActionPolicy::ResolveEffectAction(const FString& Player, const FESGIntent& Intent,
	const FString& AllowedAction, int64 OwnerGeneration, int64 CancelOccurrence)
{
	if (!ESG::Id(Player) || !Intent.IsValid() || Intent.OfferedRevision < 1 || Intent.Selection != 0 ||
		!ESG::Id(AllowedAction) || !Intent.Target.Equals(CancelOccurrence
			? TEXT("use_") + LexToString(CancelOccurrence) : AllowedAction, ESearchCase::CaseSensitive) ||
		OwnerGeneration < 1 || OwnerGeneration > 9007199254740991LL ||
		CancelOccurrence < 0 || CancelOccurrence > 9007199254740991LL ||
		Intent.Verb != (CancelOccurrence ? TEXT("effect_cancel_use") : TEXT("effect_use"))) return {};
	FJsonObject Step;
	Step.SetStringField(TEXT("do"), Intent.Verb);
	Step.SetStringField(TEXT("owner"), Player);
	Step.SetNumberField(TEXT("generation"), OwnerGeneration);
	Step.SetStringField(TEXT("use"), AllowedAction);
	Step.SetNumberField(TEXT("version"), Intent.Version);
	if (CancelOccurrence) Step.SetNumberField(TEXT("occurrence"), CancelOccurrence);
	return ESG::Json(Step);
}

UESGEffectAction* UESGEffectAction::UseEffectAction(UESGIntentComponent* ControllerChannel, const FString& Action,
	int32 ActionVersion, int64 OfferedRevision, FGuid RequestId)
{
	auto* Node = NewObject<UESGEffectAction>();
	Node->Channel = ControllerChannel;
	Node->Offer.Verb = TEXT("effect_use");
	Node->Offer.Target = Action;
	Node->Offer.Version = ActionVersion;
	Node->Offer.OfferedRevision = OfferedRevision;
	Node->Offer.RequestId = RequestId;
	if (IsValid(ControllerChannel) && ControllerChannel->GetWorld()) Node->RegisterWithGameInstance(ControllerChannel);
	return Node;
}

UESGEffectAction* UESGEffectAction::CancelEffectAction(UESGIntentComponent* ControllerChannel, int64 Occurrence,
	int32 ActionVersion, int64 OfferedRevision, FGuid RequestId)
{
	const FString Target = Occurrence > 0 && Occurrence <= 9007199254740991LL
		? TEXT("use_") + LexToString(Occurrence) : FString();
	auto* Node = UseEffectAction(ControllerChannel, Target, ActionVersion, OfferedRevision, RequestId);
	Node->Offer.Verb = TEXT("effect_cancel_use");
	return Node;
}

void UESGEffectAction::Activate()
{
	if (bStarted || bDone) return;
	bStarted = true;
	auto* Bound = Channel.Get();
	const auto* Player = Bound ? Cast<APlayerController>(Bound->GetOwner()) : nullptr;
	if (!Player || !Player->IsLocalController() || !Bound->IsRegistered() || !Offer.IsValid() || Offer.OfferedRevision < 1)
		return Fail(TEXT("not_submitted"));
	// Local refusals and full queues can reply inline.
	ReceiptHandle = Bound->OnNativeReceipt.AddUObject(this, &UESGEffectAction::Answer);
	BindingHandle = Bound->OnNativeBinding.AddUObject(this, &UESGEffectAction::Rebound);
	Deadline = FPlatformTime::Seconds() + 30;
	FrameHandle = FCoreDelegates::OnEndFrame.AddUObject(this, &UESGEffectAction::CheckConnection);
	if (!Bound->SendGameplayIntent(Offer)) Fail(TEXT("not_submitted"));
}

void UESGEffectAction::Answer(FGuid Key, const FESGReceipt& Receipt)
{
	if (Key == Offer.RequestId) Finish(Receipt);
}

void UESGEffectAction::Rebound(bool)
{
	Fail(TEXT("outcome_unknown"));
}

void UESGEffectAction::CheckConnection()
{
	if (!Channel.IsValid() || !Channel->IsRegistered() || FPlatformTime::Seconds() >= Deadline)
		Fail(TEXT("outcome_unknown"));
}

void UESGEffectAction::Fail(const TCHAR* Reason)
{
	FESGReceipt Failure;
	Failure.Reason = Reason;
	Finish(Failure);
}

void UESGEffectAction::Finish(const FESGReceipt& Receipt)
{
	if (bDone) return;
	bDone = true;
	Detach();
	OnNativeResult.Broadcast(Receipt);
	if (Receipt.Accepted) Completed.Broadcast(Receipt);
	else Refused.Broadcast(Receipt);
	SetReadyToDestroy();
}

void UESGEffectAction::Detach()
{
	if (auto* Bound = Channel.Get())
	{
		Bound->OnNativeReceipt.Remove(ReceiptHandle);
		Bound->OnNativeBinding.Remove(BindingHandle);
	}
	FCoreDelegates::OnEndFrame.Remove(FrameHandle);
}

void UESGEffectAction::BeginDestroy()
{
	Detach();
	Super::BeginDestroy();
}
