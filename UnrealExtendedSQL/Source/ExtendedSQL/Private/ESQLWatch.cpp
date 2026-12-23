// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWatch.h"

#include "ESQLReactive.h"
#include "ESQLSubsystem.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	FEFResult ClosedWatchResult()
	{
		return FESQLResult::Error(EESQLStatus::Closed, TEXT("The requested SQL session is not open.")).ToEFResult();
	}
}

TSharedPtr<FESQLSession> UESQLWatchAction::OpenWatch(const FString& ProfileId)
{
	const auto Active = UESQLSubsystem::FindOpenSession(GetWorldContextObject(), ProfileId);
	if (!Active) FailAction(ClosedWatchResult());
	else ContextHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddUObject(this, &UESQLWatchAction::CheckContext);
	return Active;
}

void UESQLWatchAction::CheckContext()
{
	if (!GetWorldContextObject())
	{
		CancelWork();
		FinishAction();
	}
}

void UESQLWatchAction::DetachContext()
{
	if (!ContextHandle.IsValid()) return;
	FCoreUObjectDelegates::GetPostGarbageCollect().Remove(ContextHandle);
	ContextHandle.Reset();
}

void UESQLWatchAction::SetReadyToDestroy()
{
	DetachContext();
	Super::SetReadyToDestroy();
}

void UESQLWatchAction::BeginDestroy()
{
	DetachContext();
	CancelWork();
	Super::BeginDestroy();
}

UESQLWatch* UESQLWatch::WatchAll(UObject* WorldContextObject, const FString& ProfileId, bool bTriggerOnce)
{
	auto* Node = NewObject<UESQLWatch>();
	Node->InitAsyncAction(WorldContextObject);
	Node->Profile = ProfileId;
	Node->bOnce = bTriggerOnce;
	return Node;
}

UESQLWatch* UESQLWatch::WatchTable(UObject* WorldContextObject, const FString& ProfileId, const FString& Table,
	bool bTriggerOnce)
{
	auto* Node = WatchAll(WorldContextObject, ProfileId, bTriggerOnce);
	Node->Filter = EFilter::Table;
	Node->TableName = Table;
	return Node;
}

UESQLWatch* UESQLWatch::WatchRow(UObject* WorldContextObject, const FString& ProfileId, const FString& Table,
	const FESQLKey& Key, bool bTriggerOnce)
{
	auto* Node = WatchTable(WorldContextObject, ProfileId, Table, bTriggerOnce);
	Node->Filter = EFilter::Row;
	Node->RowKey = Key;
	return Node;
}

UESQLWatch* UESQLWatch::WatchList(UObject* WorldContextObject, const FString& ProfileId, const FString& Table,
	const FString& Column, const FESQLValue& Value, bool bTriggerOnce)
{
	auto* Node = WatchTable(WorldContextObject, ProfileId, Table, bTriggerOnce);
	Node->Filter = EFilter::List;
	Node->ListColumn = Column;
	Node->ListValue = Value;
	return Node;
}

UESQLWatch* UESQLWatch::WatchConfig(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, bool bTriggerOnce)
{
	return Key.IsEmpty() ? WatchTable(WorldContextObject, ProfileId, TEXT("sql_config"), bTriggerOnce)
		: WatchRow(WorldContextObject, ProfileId, TEXT("sql_config"), FESQLKey({FESQLValue::Text(Key)}), bTriggerOnce);
}

void UESQLWatch::ExecuteAction()
{
	const auto Active = OpenWatch(Profile);
	if (!Active) return;
	auto Handler = MakeWeakCallback<int64, TConstArrayView<FESQLDelta>>(
		[this](int64 Revision, TConstArrayView<FESQLDelta> Batch) { Changed(Revision, Batch); });
	switch (Filter)
	{
	case EFilter::All:   Watch = Active->WatchAll(MoveTemp(Handler)); break;
	case EFilter::Table: Watch = Active->WatchTable(TableName, MoveTemp(Handler)); break;
	case EFilter::Row:   Watch = Active->WatchRow(TableName, MoveTemp(RowKey), MoveTemp(Handler)); break;
	case EFilter::List:  Watch = Active->WatchList(TableName, ListColumn, MoveTemp(ListValue), MoveTemp(Handler)); break;
	}
	if (!Watch)
	{
		FailInvalidArgument(TEXT("Check tracked table, list column, key and watcher limit."));
		return;
	}
	Session = Active;
	ClosedHandle = Active->OnClosed().AddUObject(this, &UESQLWatch::Closed);
}

void UESQLWatch::Changed(int64 Revision, TConstArrayView<FESQLDelta> Batch)
{
	if (!GetWorldContextObject())
	{
		CancelWork();
		FinishAction();
		return;
	}

	TArray<FESQLChange> Changes;
	Changes.Reserve(Batch.Num());
	for (const auto& Delta : Batch) Changes.Add(FESQLChange::FromDelta(Delta));
	if (bOnce)
	{
		CancelWork();
		if (!FinishAction()) return;
	}
	OnChanged.Broadcast(Changes, Revision, FEFResult::Success(GetResultSource()));
}

void UESQLWatch::Closed()
{
	CancelWork();
	if (GetWorldContextObject()) FailAction(ClosedWatchResult());
	else FinishAction();
}

void UESQLWatch::CancelWork()
{
	if (const auto Active = Session.Pin())
	{
		Active->Unwatch(Watch);
		Active->OnClosed().Remove(ClosedHandle);
	}
	Session.Reset();
}

void UESQLWatch::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast(TArray<FESQLChange>(), 0, Result);
}

UESQLWatchQuery* UESQLWatchQuery::WatchNamed(UObject* WorldContextObject, const FString& ProfileId,
	const FString& Query, const TMap<FString, FESQLValue>& Inputs, const TArray<FString>& Dependencies, bool bAutomaticDependencies)
{
	auto* Node = NewObject<UESQLWatchQuery>();
	Node->InitAsyncAction(WorldContextObject);
	Node->Profile = ProfileId;
	Node->QueryId = Query;
	Node->Parameters = Inputs;
	Node->Tables = Dependencies;
	Node->bDiscover = bAutomaticDependencies;
	return Node;
}

void UESQLWatchQuery::ExecuteAction()
{
	const auto Active = OpenWatch(Profile);
	if (!Active) return;
	Subscription = FESQLReactiveQuery::Subscribe(Active.ToSharedRef(), MoveTemp(QueryId), MoveTemp(Parameters), Tables,
		[Weak = TWeakObjectPtr<UESQLWatchQuery>(this)](FESQLResult Answer)
	{
		if (auto* Node = Weak.Get(); Node && Node->IsActive()) Node->Receive(MoveTemp(Answer));
	}, bDiscover);
}

void UESQLWatchQuery::Receive(FESQLResult Answer)
{
	if (!GetWorldContextObject())
	{
		CancelWork();
		FinishAction();
		return;
	}
	const auto Result = Answer.ToEFResult();
	if (!Answer.IsSuccess())
	{
		Subscription.Reset();
		FailAction(Result);
		return;
	}
	OnResults.Broadcast(UESQLRead::TakeRecords(Answer), Answer.Revision, Result);
}

void UESQLWatchQuery::CancelWork()
{
	if (Subscription) Subscription->Cancel();
	Subscription.Reset();
}

void UESQLWatchQuery::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast(TArray<FESQLRecord>(), 0, Result);
}
