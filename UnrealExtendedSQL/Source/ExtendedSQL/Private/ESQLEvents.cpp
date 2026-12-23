// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLEvents.h"
#include "ESQLLedger.h"
#include "Engine/World.h"

TSharedPtr<FESQLEventConsumer> FESQLEventConsumer::Subscribe(TSharedRef<FESQLSession> Active,
	FESQLEventOptions Settings, FPage OnEvents, FError OnError, TFunction<void(int64)> OnConfirmed)
{
	check(IsInGameThread());
	if (!OnEvents || Settings.PageSize < 1 || Settings.PageSize > 128)
	{
		if (OnError) OnError(FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Supply a handler and a page size of 1 to 128.")));
		return nullptr;
	}
	const auto* Routes = Active->ResidentColumns(Settings.RoutesTable);
	if (Settings.RoutesTable.IsEmpty() ? (!Settings.Channel.IsEmpty() || !Settings.Category.IsEmpty()) :
		(Settings.Channel.IsEmpty() || !Routes || !Routes->Contains(TEXT("category")) ||
		 !Active->HasResidentKey(Settings.RoutesTable, {TEXT("type"), TEXT("channel")})))
	{
		if (OnError) OnError(FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("Expected a channel and a resident route catalog keyed by type and channel with category.")));
		return nullptr;
	}
	// Only one in-process handler may own a cursor. Other game instances may use the same names.
	static TArray<TWeakPtr<FESQLEventConsumer>> Readers;
	Readers.RemoveAllSwap([](const auto& Weak){ const auto P = Weak.Pin(); return !P || !P->IsActive(); });
	for (const auto& Weak : Readers)
	{
		const auto Other = Weak.Pin();
		if (Other->Session.Pin() == Active && Settings.Table.Equals(Other->Options.Table) && Settings.Reader.Equals(Other->Options.Reader))
		{
			if (OnError) OnError(FESQLResult::Error(EESQLStatus::InUse, TEXT("An active consumer already owns this cursor.")));
			return nullptr;
		}
	}
	auto Result = MakeShared<FESQLEventConsumer>();
	Result->Session = Active;
	Result->Options = MoveTemp(Settings);
	Result->Deliver = MoveTemp(OnEvents);
	Result->Error = MoveTemp(OnError);
	Result->Confirmed = MoveTemp(OnConfirmed);
	Readers.Add(Result);
	const TWeakPtr<FESQLEventConsumer> Weak = Result;
	Result->UpdatedHandle = Active->OnUpdated().AddLambda([Weak]{ if (auto Self = Weak.Pin()) Self->Pump(); });
	Result->ClosedHandle = Active->OnClosed().AddLambda([Weak]
	{
		if (auto Self = Weak.Pin()) Self->Failed(FESQLResult::Error(EESQLStatus::Closed, TEXT("Event session closed.")));
	});
	// A tracked stream announces its own events. A catalog table of the same name does not.
	const FString& Table = Result->Options.Table;
	if (!Active->ResidentColumns(Table) || Active->HasResidentKey(Table, {TEXT("id")}, true))
		Result->Watch = Active->WatchTable(Table, [Weak](int64, TConstArrayView<FESQLDelta>){ if (auto Self = Weak.Pin()) Self->bNews = true; });
	Result->Limit = Result->Options.PageSize;
	Result->Register();
	return Result->IsActive() ? Result.ToSharedPtr() : nullptr;
}

FESQLEventConsumer::~FESQLEventConsumer() { Stop(); }

void FESQLEventConsumer::Stop()
{
	if (!IsActive()) return;
	State = EState::Stopped;
	if (const auto Active = Session.Pin())
	{
		Active->OnUpdated().Remove(UpdatedHandle);
		Active->OnClosed().Remove(ClosedHandle);
		if (Watch) Active->Unwatch(Watch);
	}
}

void FESQLEventConsumer::Failed(FESQLResult Result)
{
	if (!IsActive()) return;
	Stop();
	if (Error) Error(MoveTemp(Result));
}

bool FESQLEventConsumer::Postpone(const FESQLResult& Result)
{
	// A full queue or a suspend refuses work before it starts. Ending the reader here would repeat a handled page.
	bPostponed = Result.Status == EESQLStatus::Busy;
	return bPostponed;
}

void FESQLEventConsumer::Register()
{
	FESQLLedger(Session.Pin().ToSharedRef()).RegisterReader(Options.Table, Options.Reader, Options.bStartNow,
		[Weak = AsWeak()](FESQLResult Answer)
		{
			const auto Self = Weak.Pin();
			if (!Self || !Self->IsActive() || Self->Postpone(Answer)) return;
			if (!Answer.IsSuccess()) Self->Failed(MoveTemp(Answer));
			else Self->State = EState::Idle;
		});
}

void FESQLEventConsumer::Pump()
{
	const auto Active = Session.Pin();
	if (!Active) return;
	if (bPostponed)
	{
		bPostponed = false;
		if (State == EState::Registering) Register();
		else if (State == EState::Writing) Submit();
	}
	// Without a feed for this table, look again after every commit.
	if (State != EState::Idle || (Watch ? !bNews : Active->GetRevision() == IdleRevision)) return;
	State = EState::Reading;
	bNews = false;
	FESQLLedger(Active.ToSharedRef()).ReadPage(Options.Table, Options.Reader, Limit,
		[Weak = AsWeak()](FESQLResult Answer)
		{
			if (auto Self = Weak.Pin()) Self->Received(MoveTemp(Answer));
		});
}

void FESQLEventConsumer::Received(FESQLResult Result)
{
	if (!IsActive()) return;
	if (!Result.IsSuccess())
	{
		// A slow disk, a busy PC or large rows can exceed the budget of one read. Try a few smaller pages first.
		const bool bHeavy = Result.Status == EESQLStatus::TimedOut || Result.Status == EESQLStatus::TooLarge ||
			Result.Status == EESQLStatus::TooManyRows;
		if (!Postpone(Result) && (!bHeavy || ++Strikes > 8)) { Failed(MoveTemp(Result)); return; }
		if (bHeavy) Limit = FMath::Max(1, Limit / 2);
		bNews = true;
		State = EState::Idle;
		return;
	}
	Strikes = 0;
	if (Result.Rows.Num() >= Limit) bNews = true; // A full page can have more behind it.
	Limit = FMath::Min(Limit + 1, Options.PageSize);
	const int32 IdIndex = Result.Columns.IndexOfByKey(TEXT("id"));
	const int32 TypeIndex = Result.Columns.IndexOfByKey(Options.TypeColumn);
	const auto Active = Session.Pin();
	const bool bRoute = !Options.RoutesTable.IsEmpty();
	if (!Active || IdIndex == INDEX_NONE || ((bRoute || !Options.Types.IsEmpty()) && TypeIndex == INDEX_NONE))
	{
		Failed(FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Event stream is missing the id or type column.")));
		return;
	}
	Count = Result.Rows.Num();
	if (!Count)
	{
		IdleRevision = Result.Revision;
		State = EState::Idle;
		return;
	}
	TArray<FESQLRecord> Page;
	for (auto& Row : Result.Rows)
	{
		LastId = Row[IdIndex].IntegerValue;
		if (bRoute || !Options.Types.IsEmpty())
		{
			const auto& Type = Row[TypeIndex];
			if (Type.Type != EESQLType::Text)
			{
				Failed(FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("An event type must be text.")));
				return;
			}
			if (!Options.Types.IsEmpty() && !Options.Types.ContainsByPredicate([&](const FString& Name){ return Name.Equals(Type.TextValue); })) continue;
			if (bRoute)
			{
				const auto* Route = Active->FindRow(Options.RoutesTable, FESQLKey({Type, FESQLValue::Text(Options.Channel)}));
				if (!Route) continue;
				const auto& Category = (*Route)[Active->ResidentColumns(Options.RoutesTable)->IndexOfByKey(TEXT("category"))];
				if (Category.Type != EESQLType::Text)
				{
					Failed(FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Expected a text route category.")));
					return;
				}
				if (!Options.Category.IsEmpty() && !Category.TextValue.Equals(Options.Category)) continue;
			}
		}
		auto& Record = Page.AddDefaulted_GetRef();
		Record.Values = MoveTemp(Row);
		Record.PinIds = Result.Columns;
	}
	State = EState::Waiting;
	if (!Page.IsEmpty()) Deliver(LastId, Page);
	if (State == EState::Waiting && (Page.IsEmpty() || !Options.bManualConfirmation)) Confirm(LastId);
}

bool FESQLEventConsumer::Confirm(int64 ThroughId, TArray<FESQLNamedCommand> Effects)
{
	check(IsInGameThread());
	const auto Active = Session.Pin();
	if (!Active || State != EState::Waiting || ThroughId != LastId) return false;
	// The subscriber may release its last handle inside an immediate failure callback.
	const auto KeepAlive = AsShared();
	FESQLCommand Work;
	if (!Effects.IsEmpty())
	{
		auto Result = Active->BindBatch(MoveTemp(Effects), Work);
		if (!Result.IsSuccess()) { Failed(MoveTemp(Result)); return false; }
	}
	return ConfirmWithCommand(ThroughId, MoveTemp(Work));
}

bool FESQLEventConsumer::ConfirmWithCommand(int64 ThroughId, FESQLCommand Work)
{
	check(IsInGameThread());
	const auto Active = Session.Pin();
	if (!Active || State != EState::Waiting || ThroughId != LastId) return false;
	const auto KeepAlive = AsShared();
	State = EState::Writing;
	Effect = MoveTemp(Work);
	Submit();
	return IsActive();
}

void FESQLEventConsumer::Submit()
{
	FESQLLedger(Session.Pin().ToSharedRef()).ConfirmPage(Options.Table, Options.Reader, LastId, Count, Effect,
		[Weak = AsWeak()](FESQLResult Result)
		{
			const auto Self = Weak.Pin();
			if (!Self || !Self->IsActive() || Self->Postpone(Result)) return;
			if (!Result.IsSuccess()) { Self->Failed(MoveTemp(Result)); return; }
			Self->Effect = {};
			Self->State = EState::Idle;
			if (Self->Confirmed) Self->Confirmed(Self->LastId);
		});
}

UESQLConsumeEvents* UESQLConsumeEvents::ConsumeEvents(UObject* WorldContextObject, const FString& ProfileId, const FESQLEventOptions& Options)
{
	auto* Node = NewObject<UESQLConsumeEvents>();
	Node->InitAsyncAction(WorldContextObject);
	Node->Profile = ProfileId;
	Node->ReaderOptions = Options;
	return Node;
}

FString UESQLConsumeEvents::SQLLedgerSchema() { return FESQLLedger::Schema(); }

FString UESQLConsumeEvents::SQLRoutesSchema()
{
	return TEXT("CREATE TABLE sql_event_routes(type TEXT NOT NULL,channel TEXT NOT NULL,category TEXT NOT NULL,PRIMARY KEY(type,channel)) STRICT;");
}

void UESQLConsumeEvents::ExecuteAction()
{
	const auto Active = OpenWatch(Profile);
	if (!Active) return;
	const auto* World = EF::GetWorld(GetWorldContextObject());
	if (!World || World->GetNetMode() == NM_Client)
	{
		FailAction(FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("SQL consumers require authority.")).ToEFResult());
		return;
	}
	Subscription = FESQLEventConsumer::Subscribe(Active.ToSharedRef(), ReaderOptions,
		MakeWeakCallback<int64, const TArray<FESQLRecord>&>([this](int64 Id, const TArray<FESQLRecord>& Records)
		{
			if (!GetWorldContextObject() || !OnEvents.IsBound())
			{
				CancelWork();
				FinishAction();
				return;
			}
			OnEvents.Broadcast(Records, Id, FEFResult::Success(GetResultSource()));
		}),
		MakeWeakCallback<FESQLResult>([this](FESQLResult Result){ FailAction(Result.ToEFResult()); }),
		MakeWeakCallback<int64>([this](int64 Id){ OnConfirmed.Broadcast({}, Id, FEFResult::Success(GetResultSource())); }));
}

bool UESQLConsumeEvents::ConfirmSQLPage(int64 ThroughId, const TArray<FESQLNamedCommand>& Effects)
{
	return Subscription && Subscription->Confirm(ThroughId, Effects);
}

void UESQLConsumeEvents::CancelWork()
{
	if (Subscription) Subscription->Stop();
	Subscription.Reset();
}

void UESQLConsumeEvents::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast({}, 0, Result);
}
