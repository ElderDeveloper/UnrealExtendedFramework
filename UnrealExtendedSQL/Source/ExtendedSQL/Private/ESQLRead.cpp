// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLRead.h"

#include "ESQLSubsystem.h"
#include "ESQLSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

bool UESQLRead::OpenMemory(UObject* WorldContextObject, const FString& ProfileId, FString& Error)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	auto* Owner = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UESQLSubsystem>() : nullptr;
	const FESQLResult Result = Owner ? Owner->OpenMemoryProfile(ProfileId)
		: FESQLResult::Error(EESQLStatus::Closed, TEXT("Missing SQL game instance."));
	Error = Result.Message;
	return Result.IsSuccess();
}

UESQLRead* UESQLRead::ReadNamed(UObject* WorldContextObject, const FString& ProfileId, const FString& Query,
	const TMap<FString, FESQLValue>& Inputs)
{
	UESQLRead* Node = NewObject<UESQLRead>();
	Node->InitAsyncAction(WorldContextObject);
	Node->Profile = ProfileId;
	Node->QueryId = Query;
	Node->Parameters = Inputs;
	return Node;
}

UESQLRead* UESQLRead::ReadCached(UObject* WorldContextObject, const FString& ProfileId, const FString& Query,
	const TMap<FString, FESQLValue>& Inputs, const FESQLQueryCacheOptions& Options)
{
	auto* Node = ReadNamed(WorldContextObject, ProfileId, Query, Inputs);
	Node->CacheOptions = Options;
	return Node;
}

TMap<FString, FESQLValue> UESQLRead::BindInteger(const FString& Name, int64 Value)
{
	TMap<FString, FESQLValue> Inputs;
	Inputs.Add(Name, FESQLValue::Integer(Value));
	return Inputs;
}

bool UESQLRead::ReadField(const FESQLRecord& Row, const FString& PinId, FESQLValue& Value)
{
	const int32 Index = Row.PinIds.IndexOfByPredicate([&](const FString& Name){ return Name.Equals(PinId); });
	const bool bFound = Row.Values.IsValidIndex(Index);
	Value = bFound ? Row.Values[Index] : FESQLValue::Null();
	return bFound;
}

bool UESQLRead::FindResident(UObject* WorldContextObject, const FString& ProfileId, const FString& Table,
	const FESQLKey& Key, FESQLRecord& Row, int64& Revision)
{
	Row = {};
	Revision = 0;
	const auto Active = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	if (!Active) return false;
	Revision = Active->GetRevision();
	const auto* Values = Active->FindRow(Table, Key);
	if (!Values) return false;
	Row.Values = *Values;
	Row.PinIds = *Active->ResidentColumns(Table);
	return true;
}

void UESQLRead::ExecuteAction()
{
	UESQLSubsystem* Owner = RequireGameInstanceSubsystem<UESQLSubsystem>();
	if (!Owner) return;
	const TSharedPtr<FESQLSession> Active = Owner->FindSession(Profile);
	if (!Active || !Active->GetId().Equals(Profile, ESearchCase::CaseSensitive))
	{
		FailAction(FESQLResult::Error(EESQLStatus::Closed, TEXT("The requested SQL session is not open.")).ToEFResult());
		return;
	}
	Session = Active;
	Ticket = Active->ReadCached(QueryId, MoveTemp(Parameters), MoveTemp(CacheOptions), MakeWeakCallback<FESQLResult>([this](FESQLResult Answer)
	{
		if (!FinishAction()) return;
		const FEFResult Result = Answer.ToEFResult();
		if (!Answer.IsSuccess())
		{
			BroadcastFailure(Result);
			return;
		}
		OnSuccess.Broadcast(TakeRecords(Answer), Result);
	}));
}

TArray<FESQLRecord> UESQLRead::TakeRecords(FESQLResult& Answer)
{
	TArray<FESQLRecord> Rows;
	Rows.Reserve(Answer.Rows.Num());
	for (TArray<FESQLValue>& Values : Answer.Rows)
	{
		auto& Row = Rows.AddDefaulted_GetRef();
		Row.Values = MoveTemp(Values);
		Row.PinIds = Answer.PinIds;
		Row.Columns = Answer.Columns;
	}
	Answer.Rows.Reset();
	return Rows;
}

void UESQLRead::CancelWork()
{
	if (const TSharedPtr<FESQLSession> Active = Session.Pin()) Active->Cancel(Ticket);
}

void UESQLRead::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast(TArray<FESQLRecord>(), Result);
}

UESQLExecute* UESQLExecute::ExecuteNamed(UObject* WorldContextObject, const FString& ProfileId,
	const FString& Command, const TMap<FString, FESQLValue>& Inputs)
{
	auto* Node = NewObject<UESQLExecute>();
	Node->InitAsyncAction(WorldContextObject);
	Node->Profile = ProfileId;
	Node->CommandId = Command;
	Node->Parameters = Inputs;
	return Node;
}

UESQLExecute* UESQLExecute::ExecuteBatch(UObject* WorldContextObject, const FString& ProfileId, const TArray<FESQLNamedCommand>& Commands)
{
	auto* Node = ExecuteNamed(WorldContextObject, ProfileId, {}, {});
	Node->Operation = EOperation::Batch;
	Node->Calls = Commands;
	return Node;
}

UESQLExecute* UESQLExecute::ApplyDefaults(UObject* WorldContextObject, const FString& ProfileId, const TMap<FString, FESQLValue>& Defaults)
{
	auto* Node = ExecuteNamed(WorldContextObject, ProfileId, {}, Defaults);
	Node->Operation = EOperation::Defaults;
	return Node;
}

UESQLExecute* UESQLExecute::SetConfig(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, const FESQLValue& Value)
{
	auto* Node = ExecuteNamed(WorldContextObject, ProfileId, Key, {});
	Node->Operation = EOperation::Set;
	Node->Setting = Value;
	return Node;
}

UESQLExecute* UESQLExecute::ResetConfig(UObject* WorldContextObject, const FString& ProfileId, const FString& Key)
{
	auto* Node = ExecuteNamed(WorldContextObject, ProfileId, Key, {});
	Node->Operation = EOperation::Reset;
	return Node;
}

void UESQLExecute::ExecuteAction()
{
	const auto Active = UESQLSubsystem::FindOpenSession(GetWorldContextObject(), Profile);
	const UWorld* World = EF::GetWorld(GetWorldContextObject());
	if (!Active || !World)
	{
		FailAction(FESQLResult::Error(EESQLStatus::Closed, TEXT("The requested SQL session is not open.")).ToEFResult());
		return;
	}
	if (World->GetNetMode() == NM_Client)
	{
		FailAction(FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("SQL commands require authority.")).ToEFResult());
		return;
	}
	Session = Active;
	auto Done = MakeWeakCallback<FESQLResult>([this](FESQLResult Answer)
	{
		if (!FinishAction()) return;
		if (Answer.IsSuccess()) OnSuccess.Broadcast(Answer.Revision, Answer.Changes, Answer.ToEFResult());
		else OnFailure.Broadcast(Answer.Revision, 0, Answer.ToEFResult());
	});
	if (Operation == EOperation::Named)
		Ticket = Active->WriteNamed(CommandId, MoveTemp(Parameters), MoveTemp(Done));
	else if (Operation == EOperation::Batch)
		Ticket = Active->WriteBatch(MoveTemp(Calls), MoveTemp(Done));
	else
	{
		if (!Active->ResidentColumns(TEXT("sql_config")))
		{
			FailInvalidArgument(TEXT("Declare sql_config as a resident table."));
			return;
		}
		FESQLCommand Built;
		auto Result = Operation == EOperation::Defaults ? UESQLSettings::Defaults(Parameters, Built)
			: UESQLSettings::Change(CommandId, Operation == EOperation::Set ? &Setting : nullptr, Built);
		if (!Result.IsSuccess()) FailAction(Result.ToEFResult());
		else Ticket = Active->Write(MoveTemp(Built), MoveTemp(Done));
	}
}

void UESQLExecute::Cancel()
{
	if (IsFinished()) return;
	if (Ticket)
	{
		const auto Active = Session.Pin();
		// A started write may already have committed. Keep its definitive reply.
		if (!Active || !Active->Cancel(Ticket)) return;
	}
	Super::Cancel();
}

void UESQLExecute::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast(0, 0, Result);
}
