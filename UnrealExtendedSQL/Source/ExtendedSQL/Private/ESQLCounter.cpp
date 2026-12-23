// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCounter.h"
#include "Engine/World.h"

UESQLCountEvents* UESQLCountEvents::CountEvents(UObject* WorldContextObject, const FString& ProfileId,
	const FESQLCounterOptions& Options)
{
	auto* Node = NewObject<UESQLCountEvents>();
	Node->InitAsyncAction(WorldContextObject);
	Node->Profile = ProfileId;
	Node->Settings = Options;
	return Node;
}

FString UESQLCountEvents::SQLCounterSchema()
{
	return TEXT("CREATE TABLE sql_event_counters(stream TEXT NOT NULL,reader TEXT NOT NULL,")
		TEXT("total INTEGER NOT NULL CHECK(total>=0),PRIMARY KEY(stream,reader)) STRICT;");
}

namespace ESQL::Counters
{
	static const FString Table = TEXT("sql_event_counters");

	static FESQLKey Key(const FESQLEventOptions& Events)
	{
		return FESQLKey({FESQLValue::Text(Events.Table), FESQLValue::Text(Events.Reader)});
	}
}

bool UESQLCountEvents::Load(int64& Stored) const
{
	using namespace ESQL::Counters;
	Stored = 0;
	const auto Active = Session.Pin();
	const auto* Row = Active ? Active->FindRow(Table, Key(Settings.Events)) : nullptr;
	if (!Row) return Active.IsValid();
	const auto& Cell = (*Row)[Active->ResidentColumns(Table)->IndexOfByKey(TEXT("total"))];
	Stored = Cell.IntegerValue;
	return Cell.Type == EESQLType::Integer && Stored >= 0;
}

void UESQLCountEvents::ExecuteAction()
{
	using namespace ESQL::Counters;
	const auto Active = OpenWatch(Profile);
	if (!Active) return;
	const auto* World = EF::GetWorld(GetWorldContextObject());
	const auto* Columns = Active->ResidentColumns(Table);
	if (!World || World->GetNetMode() == NM_Client || !Columns || !Columns->Contains(TEXT("total")) ||
		!Active->HasResidentKey(Table, {TEXT("stream"), TEXT("reader")}, true) ||
		Settings.Milestones.ContainsByPredicate([](int64 Value){ return Value <= 0; }))
	{
		FailAction(FESQLResult::Error(EESQLStatus::InvalidProfile,
			TEXT("Expected local authority, resident sql_event_counters and positive milestones.")).ToEFResult());
		return;
	}
	Settings.Milestones.Sort();
	auto& Events = Settings.Events;
	Events.bManualConfirmation = true;
	Session = Active;
	if (!Load(Total))
	{
		FailAction(FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Invalid counter total.")).ToEFResult());
		return;
	}
	// Follow the stored total. The last page of a cancelled counter can still commit after its successor starts.
	Watch = Active->WatchRow(Table, Key(Events), MakeWeakCallback<int64, TConstArrayView<FESQLDelta>>(
		[this](int64, TConstArrayView<FESQLDelta>){ Publish(); }));
	if (!Watch)
	{
		FailAction(FESQLResult::Error(EESQLStatus::Busy, TEXT("Could not subscribe to the counter.")).ToEFResult());
		return;
	}
	Subscription = FESQLEventConsumer::Subscribe(Active.ToSharedRef(), Events,
		MakeWeakCallback<int64, const TArray<FESQLRecord>&>([this](int64 Id, const TArray<FESQLRecord>& Rows){ Page(Id, Rows); }),
		MakeWeakCallback<FESQLResult>([this](FESQLResult Result){ FailAction(Result.ToEFResult()); }));
	if (Subscription)
	{
		OnTotal.Broadcast(Total, 0);
		if (Subscription) OnProgress.Broadcast(Total, 0, FEFResult::Success(GetResultSource()));
	}
}

void UESQLCountEvents::Page(int64 Id, const TArray<FESQLRecord>& Records)
{
	const auto& Names = Records[0].PinIds;
	const int32 Subject = Names.IndexOfByKey(Settings.SubjectColumn);
	const int32 Amount = Names.IndexOfByKey(Settings.AmountColumn);
	if ((!Settings.SubjectColumn.IsEmpty() && Subject < 0) || (!Settings.AmountColumn.IsEmpty() && Amount < 0))
	{
		FailAction(FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Missing subject or amount column.")).ToEFResult());
		return;
	}
	int64 Next = Total;
	for (const auto& Record : Records)
	{
		if (Subject >= 0 && !(Record.Values[Subject] == Settings.Subject)) continue;
		const int64 Add = Amount >= 0 ? Record.Values[Amount].IntegerValue : 1;
		if ((Amount >= 0 && Record.Values[Amount].Type != EESQLType::Integer) || Add < 0 || MAX_int64 - Next < Add)
		{
			FailAction(FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected a nonnegative, in-range counter increment.")).ToEFResult());
			return;
		}
		Next += Add;
	}
	FESQLCommand Effect;
	if (Next != Total)
	{
		auto& Step = Effect.Statements.AddDefaulted_GetRef();
		Step.Sql = TEXT("INSERT INTO main.sql_event_counters(stream,reader,total) VALUES(:stream,:reader,:next) ")
			TEXT("ON CONFLICT(stream,reader) DO UPDATE SET total=excluded.total WHERE total=:previous");
		Step.Parameters.Add(TEXT("stream"), FESQLValue::Text(Settings.Events.Table));
		Step.Parameters.Add(TEXT("reader"), FESQLValue::Text(Settings.Events.Reader));
		Step.Parameters.Add(TEXT("next"), FESQLValue::Integer(Next));
		Step.Parameters.Add(TEXT("previous"), FESQLValue::Integer(Total));
		Step.ExpectedChanges = 1;
	}
	Subscription->ConfirmWithCommand(Id, MoveTemp(Effect));
}

void UESQLCountEvents::Publish()
{
	int64 Stored = 0;
	if (!Load(Stored))
	{
		FailAction(FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Invalid counter total.")).ToEFResult());
		return;
	}
	if (Stored == Total) return;
	const int64 Previous = Total;
	Total = Stored;
	const auto Result = FEFResult::Success(GetResultSource());
	OnTotal.Broadcast(Total, 0);
	if (Subscription) OnProgress.Broadcast(Total, 0, Result);
	int64 Last = Previous;
	for (const int64 Threshold : Settings.Milestones)
	{
		if (!Subscription || Threshold > Total) break;
		if (Threshold <= Last) continue;
		Last = Threshold;
		OnTotal.Broadcast(Total, Threshold);
		if (Subscription) OnMilestone.Broadcast(Total, Threshold, Result);
	}
}

void UESQLCountEvents::CancelWork()
{
	if (Subscription) Subscription->Stop();
	Subscription.Reset();
	if (const auto Active = Session.Pin(); Active && Watch) Active->Unwatch(Watch);
	Session.Reset();
}

void UESQLCountEvents::BroadcastFailure(const FEFResult& Result)
{
	CancelWork();
	OnFailure.Broadcast(Total, 0, Result);
}
