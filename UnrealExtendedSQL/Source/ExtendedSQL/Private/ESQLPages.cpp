// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPages.h"
#include "ESQLResident.h"

UESQLReadPages* UESQLReadPages::ReadPages(UObject* WorldContextObject, const FString& ProfileId, const FESQLPageOptions& Options)
{
	auto* Node = NewObject<UESQLReadPages>();
	Node->InitAsyncAction(WorldContextObject);
	Node->Settings = Options;
	Node->Profile = ProfileId;
	return Node;
}

void UESQLReadPages::Reject(EESQLStatus Status, const FString& Reason)
{
	FailAction(FESQLResult::Error(Status, Reason).ToEFResult());
}

void UESQLReadPages::ExecuteAction()
{
	const auto Active = OpenWatch(Profile);
	if (!Active) return;
	if (Settings.PageSize <= 0 || Settings.PageSize >= MAX_int32 || Settings.LimitParameter.IsEmpty() ||
		Settings.Keys.IsEmpty() || Settings.Inputs.Contains(Settings.LimitParameter))
		return Reject(EESQLStatus::InvalidArgument, TEXT("Supply ordered keys and a reserved page limit parameter."));
	TSet<FString> Fields, Names;
	Names.Add(Settings.LimitParameter);
	for (const auto& Key : Settings.Keys)
	{
		if (Key.FieldId.IsEmpty() || Key.Parameter.IsEmpty() || Names.Contains(Key.Parameter) || Fields.Contains(Key.FieldId))
			return Reject(EESQLStatus::InvalidArgument, TEXT("Duplicate or empty page key."));
		Names.Add(Key.Parameter);
		Fields.Add(Key.FieldId);
		const auto& Value = Settings.Inputs.FindOrAdd(Key.Parameter);
		if (Value.Type != EESQLType::Null) Progress.Continuation.Parts.Add(Value);
	}
	if (!Progress.Continuation.Parts.IsEmpty() && Progress.Continuation.Parts.Num() != Settings.Keys.Num())
		return Reject(EESQLStatus::InvalidArgument, TEXT("Supply all or none of the starting key values."));
	Session = Active;
	Closed = Active->OnClosed().AddWeakLambda(this, [this]{ Reject(EESQLStatus::Closed, TEXT("Page session closed.")); });
	Settings.Inputs.Add(Settings.LimitParameter, FESQLValue::Integer(Settings.PageSize + 1));
	Progress.Revision = Settings.ExpectedRevision;
	Submit();
}

bool UESQLReadPages::RequestNextSQLPage()
{
	if (!IsActive() || !bWaiting) return false;
	Submit();
	return true;
}

void UESQLReadPages::Submit()
{
	bWaiting = false;
	const auto Active = Session.Pin();
	if (!Active) return Reject(EESQLStatus::Closed, TEXT("Page session closed."));
	Active->OnUpdated().Remove(Retry);
	Retry.Reset();
	Ticket = Active->ReadNamed(Settings.Query, Settings.Inputs,
		MakeWeakCallback<FESQLResult>([this](FESQLResult R){ Receive(MoveTemp(R)); }));
}

void UESQLReadPages::Receive(FESQLResult Answer)
{
	const bool bImmediate = Ticket == 0;
	Ticket = 0;
	if (const auto Active = Session.Pin(); Active && bImmediate && Answer.Status == EESQLStatus::Busy)
	{
		// A full queue, a suspend or a replica update refused this page before it started. Ask again after the next update.
		Retry = Active->OnUpdated().AddUObject(this, &UESQLReadPages::Submit);
		return;
	}
	if (!Answer.IsSuccess()) return FailAction(Answer.ToEFResult());
	if (Progress.Revision >= 0 && Progress.Revision != Answer.Revision)
		return Reject(EESQLStatus::Refused, TEXT("Data changed while paging. Restart from the first page."));
	if (Answer.Rows.Num() > Settings.PageSize + 1)
		return Reject(EESQLStatus::SchemaMismatch, TEXT("Named query ignored the page limit."));
	TArray<int32> Indices;
	for (const auto& Key : Settings.Keys)
	{
		const int32 Index = Answer.PinIds.IndexOfByPredicate([&](const FString& Id){ return Id.Equals(Key.FieldId); });
		if (Index == INDEX_NONE) return Reject(EESQLStatus::SchemaMismatch, TEXT("Unknown continuation field ID."));
		Indices.Add(Index);
	}
	FESQLKey Previous = Progress.Continuation;
	for (int32 Row = 0; Row < Answer.Rows.Num(); ++Row)
	{
		FESQLKey Next;
		int32 Order = 0;
		for (int32 I = 0; I < Indices.Num(); ++I)
		{
			const auto& Value = Answer.Rows[Row][Indices[I]];
			if (Value.Type == EESQLType::Null) return Reject(EESQLStatus::SchemaMismatch, TEXT("NULL page key."));
			if (!Order && !Previous.Parts.IsEmpty())
				Order = Settings.Keys[I].bDescending ? ESQL::Resident::Compare(Previous.Parts[I], Value)
					: ESQL::Resident::Compare(Value, Previous.Parts[I]);
			Next.Parts.Add(Value);
		}
		if (!Previous.Parts.IsEmpty() && Order <= 0)
			return Reject(EESQLStatus::SchemaMismatch, TEXT("Page keys must be unique and strictly ordered."));
		if (Row < Settings.PageSize) Previous = MoveTemp(Next);
	}
	Progress.Revision = Answer.Revision;
	Progress.bHasMore = Answer.Rows.Num() > Settings.PageSize;
	if (Progress.bHasMore) Answer.Rows.Pop(EAllowShrinking::No);
	Progress.Delivered += Answer.Rows.Num();
	Progress.Continuation = MoveTemp(Previous);
	for (int32 I = 0; I < Progress.Continuation.Parts.Num(); ++I)
		Settings.Inputs[Settings.Keys[I].Parameter] = Progress.Continuation.Parts[I];
	const auto Result = Answer.ToEFResult();
	auto Rows = UESQLRead::TakeRecords(Answer);
	bWaiting = !Settings.bAutoAdvance && Progress.bHasMore;
	OnPageNative.Broadcast(Rows, Progress, Result);
	if (IsFinished()) return;
	OnPage.Broadcast(Rows, Progress, Result);
	if (IsFinished()) return;
	if (!Progress.bHasMore)
	{
		CancelWork();
		if (FinishAction()) OnCompleted.Broadcast({}, Progress, Result);
	}
	else if (Settings.bAutoAdvance) Submit();
}

void UESQLReadPages::CancelWork()
{
	if (const auto Active = Session.Pin())
	{
		Active->OnClosed().Remove(Closed);
		Active->OnUpdated().Remove(Retry);
		if (Ticket) Active->Cancel(Ticket);
	}
	Session.Reset();
}

void UESQLReadPages::BroadcastFailure(const FEFResult& Result)
{
	CancelWork();
	OnPageNative.Broadcast({}, Progress, Result);
	OnFailure.Broadcast({}, Progress, Result);
}
