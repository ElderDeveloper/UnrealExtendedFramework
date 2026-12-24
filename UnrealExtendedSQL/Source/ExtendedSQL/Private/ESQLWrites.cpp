// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWrites.h"

#include "ESQLSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

void UESQLFrameWriter::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UESQLSubsystem>();
	Tick = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &UESQLFrameWriter::EndTick);
	// A paused world ticks no actors and skips that delegate, but its menus can still join a group.
	PausedTick = FWorldDelegates::OnWorldTickEnd.AddWeakLambda(this, [this](UWorld* World, ELevelTick Type, float Delta)
	{
		if (World->IsPaused()) EndTick(World, Type, Delta);
	});
}

void UESQLFrameWriter::Deinitialize()
{
	bClosing = true;
	FWorldDelegates::OnWorldPostActorTick.Remove(Tick);
	FWorldDelegates::OnWorldTickEnd.Remove(PausedTick);
	auto Remaining = MoveTemp(Pending);
	for (auto& Group : Remaining) Dispatch(MoveTemp(Group));
	Super::Deinitialize();
}

void UESQLFrameWriter::EndTick(UWorld* World, ELevelTick, float)
{
	if (World != GetWorld() || Pending.IsEmpty()) return;
	auto Ready = MoveTemp(Pending);
	for (auto& Group : Ready) Dispatch(MoveTemp(Group));
}

void UESQLFrameWriter::Enqueue(TSharedRef<FESQLSession> Session, FName Group, TArray<FESQLNamedCommand> Commands,
	FESQLSession::FCallback Reply)
{
	check(IsInGameThread());
	const auto* Owner = GetGameInstance()->GetSubsystem<UESQLSubsystem>();
	if (bClosing || !Owner || Owner->FindSession(Session->GetId()).Get() != &Session.Get() || !Session->IsOpen() ||
		Commands.IsEmpty() || (GetWorld() && GetWorld()->GetNetMode() == NM_Client) || !Session->ConnectFrameWriter(this))
	{
		if (Reply) Reply(FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected commands for an open local writer.")));
		return;
	}
	auto* Found = Pending.FindByPredicate([&](const FGroup& Item)
	{
		return Item.Name == Group && Item.Session.Pin().Get() == &Session.Get();
	});
	if (!Found)
	{
		Found = &Pending.AddDefaulted_GetRef();
		Found->Name = Group;
		Found->Profile = Session->GetId();
		Found->Session = Session;
	}
	Found->Commands.Append(MoveTemp(Commands));
	Found->Replies.Add(MoveTemp(Reply));
}

bool UESQLFrameWriter::Dispatch(FGroup Group)
{
	const auto Refusal = MakeShared<EESQLStatus>(EESQLStatus::Completed);
	auto Complete = [Replies = MoveTemp(Group.Replies), Refusal](FESQLResult Result) mutable
	{
		*Refusal = Result.Status;
		Result.Rows.Empty();
		Result.PinIds.Empty();
		Result.Columns.Empty();
		for (auto& Reply : Replies) if (Reply) Reply(Result);
	};
	// An invalid group is over once its participants know. Only a group the queue had no room for can hold up a save.
	if (const auto Active = Group.Session.Pin())
		return Active->SubmitBatch(MoveTemp(Group.Commands), MoveTemp(Complete), true) != 0 ||
			(*Refusal != EESQLStatus::Busy && *Refusal != EESQLStatus::Closed);
	Complete(FESQLResult::Error(EESQLStatus::Closed, TEXT("Frame transaction owner closed.")));
	return false;
}

bool UESQLFrameWriter::FlushForSave(FESQLSession& Session)
{
	TArray<FGroup> Ready;
	for (int32 I = 0; I < Pending.Num();)
	{
		if (Pending[I].Session.Pin().Get() != &Session) { ++I; continue; }
		Ready.Add(MoveTemp(Pending[I]));
		Pending.RemoveAt(I);
	}
	bool bAccepted = true;
	for (auto& Group : Ready) bAccepted &= Dispatch(MoveTemp(Group));
	return bAccepted;
}

bool UESQLFrameWriter::FlushSQLFrameGroup(const FString& ProfileId, FName Group)
{
	const int32 Index = Pending.IndexOfByPredicate([&](const FGroup& Item)
	{
		return Item.Name == Group && Item.Profile.Equals(ProfileId);
	});
	if (Index == INDEX_NONE) return false;
	auto Ready = MoveTemp(Pending[Index]);
	Pending.RemoveAt(Index);
	Dispatch(MoveTemp(Ready));
	return true;
}

bool UESQLFrameWriter::SetSQLProfiling(UObject* WorldContextObject, const FString& ProfileId, bool bEnabled)
{
	const auto Active = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	if (!Active) return false;
	Active->SetProfiling(bEnabled);
	return true;
}

bool UESQLFrameWriter::GetSQLTraceSample(UObject* WorldContextObject, const FString& ProfileId, FESQLTraceSample& Sample)
{
	const auto Active = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	Sample = Active ? Active->GetTraceSample() : FESQLTraceSample{};
	return Active.IsValid();
}

UESQLMutation* UESQLMutation::Transaction(UObject* WorldContextObject, const FString& ProfileId,
	const TArray<FESQLNamedCommand>& Commands)
{
	auto* Node = NewObject<UESQLMutation>();
	Node->InitAsyncAction(WorldContextObject);
	Node->Profile = ProfileId;
	Node->Calls = Commands;
	return Node;
}

UESQLMutation* UESQLMutation::PatchJSON(UObject* WorldContextObject, const FString& ProfileId, const FString& Table,
	const FESQLKey& Key, const FString& Column, const FString& Patch)
{
	auto* Node = Transaction(WorldContextObject, ProfileId, {});
	Node->Kind = EKind::Patch;
	Node->Target = Table;
	Node->Field = Column;
	Node->RowKey = Key;
	Node->Json = Patch;
	return Node;
}

UESQLMutation* UESQLMutation::JoinFrame(UObject* WorldContextObject, const FString& ProfileId,
	FName Group, const TArray<FESQLNamedCommand>& Commands)
{
	auto* Node = Transaction(WorldContextObject, ProfileId, Commands);
	Node->Kind = EKind::Frame;
	Node->GroupId = Group;
	return Node;
}

void UESQLMutation::ExecuteAction()
{
	const auto Active = UESQLSubsystem::FindOpenSession(GetWorldContextObject(), Profile);
	const UWorld* World = EF::GetWorld(GetWorldContextObject());
	if (!Active || !World || World->GetNetMode() == NM_Client)
	{
		FailAction(FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("Open an authoritative SQL session.")).ToEFResult());
		return;
	}
	Session = Active;
	auto Reply = MakeWeakCallback<FESQLResult>([this](FESQLResult Answer)
	{
		if (!FinishAction()) return;
		if (Answer.IsSuccess()) OnSuccess.Broadcast(UESQLRead::TakeRecords(Answer), Answer.Revision, Answer.Changes, Answer.ToEFResult());
		else OnFailure.Broadcast({}, Answer.Revision, 0, Answer.ToEFResult());
	});
	if (Kind == EKind::Frame)
	{
		auto* Writer = RequireGameInstanceSubsystem<UESQLFrameWriter>();
		if (!Writer) return;
		bJoined = true;
		Writer->Enqueue(Active.ToSharedRef(), GroupId, MoveTemp(Calls), MoveTemp(Reply));
	}
	else if (Kind == EKind::Patch) Ticket = Active->PatchJSON(Target, RowKey, Field, MoveTemp(Json), MoveTemp(Reply));
	else Ticket = Active->WriteBatch(MoveTemp(Calls), MoveTemp(Reply));
}

void UESQLMutation::Cancel()
{
	if (IsFinished() || bJoined) return;
	const auto Active = Session.Pin();
	if (Ticket && (!Active || !Active->Cancel(Ticket))) return;
	Super::Cancel();
}

void UESQLMutation::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast({}, 0, 0, Result);
}
