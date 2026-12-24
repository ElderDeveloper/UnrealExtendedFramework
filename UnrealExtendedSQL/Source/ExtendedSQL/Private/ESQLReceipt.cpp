// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLReceipt.h"
#include "ESQLLedger.h"
#include "ESQLSubsystem.h"
#include "Engine/World.h"

UESQLReceipt* UESQLReceipt::ExecuteOnce(UObject* WorldContextObject, const FString& ProfileId,
	const FESQLReceiptRequest& Request, const TArray<FESQLNamedCommand>& Commands)
{
	auto* Node = NewObject<UESQLReceipt>();
	Node->InitAsyncAction(WorldContextObject);
	Node->Profile = ProfileId;
	Node->Identity = Request;
	Node->Calls = Commands;
	return Node;
}

int64 UESQLReceipt::Submit(TSharedRef<FESQLSession> Active, const FESQLReceiptRequest& Request,
	TArray<FESQLNamedCommand> Commands, FESQLSession::FCallback Callback)
{
	FESQLCommand Bound;
	auto Status = Active->BindBatch(MoveTemp(Commands), Bound);
	if (!Active->IsManagedAuthority() || !Active->GetWorldId().Equals(Request.WorldId))
		Status = FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("Expected the active managed world."));
	if (!Status.IsSuccess())
	{
		if (Callback) Callback(MoveTemp(Status));
		return 0;
	}
	Bound.bFullSync = true;
	Bound.DebugName = Request.Operation;
	return FESQLLedger(Active).Submit({Request.WorldId, Request.Epoch, Request.PlayerId, Request.Number},
		Request.Operation, Request.Version, MoveTemp(Bound), MoveTemp(Callback));
}

void UESQLReceipt::ExecuteAction()
{
	const auto Active = UESQLSubsystem::FindOpenSession(GetWorldContextObject(), Profile);
	const auto* World = EF::GetWorld(GetWorldContextObject());
	if (!Active || !World || World->GetNetMode() == NM_Client)
	{
		FailAction(FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("Open an authority profile.")).ToEFResult());
		return;
	}
	bSubmitted = true;
	Submit(Active.ToSharedRef(), Identity, MoveTemp(Calls), MakeWeakCallback<FESQLResult>([this](FESQLResult Answer)
	{
		if (!FinishAction()) return;
		const auto Result = Answer.ToEFResult();
		if (Answer.IsSuccess()) OnSuccess.Broadcast(UESQLRead::TakeRecords(Answer), Answer.Changes, Answer.bReceiptReplay, Result);
		else OnFailure.Broadcast({}, 0, Answer.bReceiptReplay, Result);
	}));
}

void UESQLReceipt::Cancel()
{
	if (!bSubmitted) Super::Cancel();
}

void UESQLReceipt::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast({}, 0, false, Result);
}
