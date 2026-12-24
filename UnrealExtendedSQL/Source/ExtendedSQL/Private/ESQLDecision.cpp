// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLDecision.h"

#include "ESQLLedgerInternal.h"
#include "ESQLSubsystem.h"
#include "Engine/World.h"

int64 UESQLDecision::Request(TSharedRef<FESQLSession> Active, FString Operation, FString Occurrence,
	FString InputFingerprint, TFunction<void(FESQLResult, int32)> Reply)
{
	check(IsInGameThread());
	const auto Valid = [](const FString& Text)
	{
		return !Text.IsEmpty() && Text.Len() <= 1024 && Text.Len() == FCString::Strlen(*Text);
	};
	if (!Active->IsDurableAuthority())
	{
		if (Reply) Reply(FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("A durable managed authority is required.")), 0);
		return 0;
	}
	if (!Valid(Operation) || !Valid(Occurrence) || !Valid(InputFingerprint))
	{
		if (Reply) Reply(FESQLResult::Error(EESQLStatus::InvalidArgument,
			TEXT("Operation, occurrence and fingerprint each require 1 to 1024 characters without NUL.")), 0);
		return 0;
	}
	auto Op = MakeShared<ESQL::FLedgerOp>(ESQL::FLedgerOp::EKind::Decision);
	Op->Name = MoveTemp(Operation);
	Op->Occurrence = MoveTemp(Occurrence);
	Op->Digest = MoveTemp(InputFingerprint);
	Op->Seed = static_cast<int32>(FGuid::NewGuid().A);

	FESQLCommand Command;
	Command.Ledger = Op;
	Command.bFullSync = true;
	Command.DebugName = TEXT("random_decision");
	return Active->Write(MoveTemp(Command), [Reply = MoveTemp(Reply)](FESQLResult Result)
	{
		if (!Reply) return;
		const int32 Seed = Result.IsSuccess() ? static_cast<int32>(Result.Rows[0][0].IntegerValue) : 0;
		Reply(MoveTemp(Result), Seed);
	});
}

UESQLDecision* UESQLDecision::RandomDecision(UObject* WorldContextObject, const FString& ProfileId,
	const FString& Operation, const FString& Occurrence, const FString& InputFingerprint)
{
	auto* Action = NewObject<UESQLDecision>();
	Action->InitAsyncAction(WorldContextObject);
	Action->Profile = ProfileId;
	Action->OperationId = Operation;
	Action->OccurrenceId = Occurrence;
	Action->Fingerprint = InputFingerprint;
	return Action;
}

void UESQLDecision::ExecuteAction()
{
	auto Active = UESQLSubsystem::FindOpenSession(GetWorldContextObject(), Profile);
	const UWorld* World = EF::GetWorld(GetWorldContextObject());
	if (!Active || !World)
	{
		FailAction(FESQLResult::Error(EESQLStatus::Closed, TEXT("The requested SQL session is not open.")).ToEFResult());
		return;
	}
	if (World->GetNetMode() == NM_Client)
	{
		FailAction(FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("Random decisions require authority.")).ToEFResult());
		return;
	}
	Session = Active;
	Ticket = Request(Active.ToSharedRef(), MoveTemp(OperationId), MoveTemp(OccurrenceId), MoveTemp(Fingerprint),
		MakeWeakCallback<FESQLResult, int32>([this](FESQLResult Answer, int32 Seed)
		{
			if (!FinishAction()) return;
			if (Answer.IsSuccess()) OnSuccess.Broadcast(Seed, Answer.bReceiptReplay, Answer.ToEFResult());
			else BroadcastFailure(Answer.ToEFResult());
		}));
}

void UESQLDecision::Cancel()
{
	if (IsFinished()) return;
	if (Ticket)
	{
		const auto Active = Session.Pin();
		if (!Active || !Active->Cancel(Ticket)) return;
	}
	Super::Cancel();
}

void UESQLDecision::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast(0, false, Result);
}
