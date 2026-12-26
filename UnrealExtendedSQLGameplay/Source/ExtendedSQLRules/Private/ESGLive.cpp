// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLive.h"

namespace ESG::Live
{
	static constexpr int64 MaxExact = 9007199254740991LL;
	static constexpr int32 MaxEdits = 64;
	static constexpr int32 MaxOwners = 4096;
	static constexpr auto Metadata = TEXT("rule_live_revision");
}

TSharedPtr<FESGLive> FESGLive::Open(TSharedRef<FESQLSession> Session, const FESGLiveConfig& Config)
{
	check(IsInGameThread());
	if (!Session->IsOpen() || !ESG::Id(Config.Scope) || !ESG::Id(Config.Issuer) || !ESG::Id(Config.Family)) return nullptr;
	if (Config.Policy == EESGLivePolicy::Checkpoint &&
		(Config.MaxDelayMs < 1 || Config.MaxChanges < 1 || Config.MaxChanges > ESG::Live::MaxEdits)) return nullptr;
	// A world cannot attach a second live writer while the first is draining. The SQL
	// generation and value guards below also detect competing writes through other sessions.
	static TArray<TWeakPtr<FESGLive>> Writers;
	Writers.RemoveAllSwap([](const TWeakPtr<FESGLive>& Weak){ return !Weak.IsValid(); });
	if (Writers.Num() >= 1024) return nullptr;
	for (const auto& Weak : Writers)
	{
		const auto Old = Weak.Pin();
		if (Old && Old->Database.Pin().Get() == &Session.Get() && Old->Options.Scope == Config.Scope &&
			Old->Options.Family == Config.Family) return nullptr;
	}
	TSharedPtr<FESGLive> Writer(new FESGLive);
	Writer->Database = Session;
	Writer->Options = Config;
	Writers.Add(Writer);
	if (Config.Policy == EESGLivePolicy::Transient) Writer->bLoaded = true;
	else
	{
		FESQLStatement Q;
		Q.Sql = TEXT("SELECT owner,amount FROM rule_fact WHERE scope=:scope AND fact=:fact");
		Q.Parameters.Add(TEXT("fact"), FESQLValue::Text(Config.Family));
		Q.Parameters.Add(TEXT("scope"), FESQLValue::Text(Config.Scope));
		Session->Read(MoveTemp(Q), [Writer](FESQLResult Data){ Writer->Loaded(MoveTemp(Data)); });
	}
	return Writer;
}

void FESGLive::Loaded(FESQLResult Result)
{
	using namespace ESG;
	if (!Result.IsSuccess()) { Error = TEXT("load_failed"); return; }
	for (const auto& Row : Result.Rows)
	{
		const auto& Owner = Row[0].TextValue;
		const int64 Value = Row[1].IntegerValue;
		if (Owner == Live::Metadata)
		{
			if (Value < 0) { Error = TEXT("invalid_revision"); return; }
			Current = Committed = Value;
			continue;
		}
		if (!Id(Owner) || Value < 0 || Value > MAX_int32 || Saved.Num() >= Live::MaxOwners)
		{ Error = TEXT("invalid_projection"); return; }
		Saved.Add(Owner,static_cast<int32>(Value));
	}
	Staged = Saved;
	bLoaded = true;
}

bool FESGLive::IsReady() const
{
	const auto Session = Database.Pin();
	return bLoaded && Session && Session->IsOpen();
}

FESGLiveHandle FESGLive::Attach(const FString& Owner)
{
	check(IsInGameThread());
	if (!IsReady() || bFrozen || !Error.IsEmpty() || !ESG::Id(Owner) || Owner == ESG::Live::Metadata ||
		Attached.Contains(Owner) || (!Staged.Contains(Owner) && Staged.Num() >= ESG::Live::MaxOwners)) return {};
	const FGuid Generation = FGuid::NewGuid();
	Attached.Add(Owner, Generation);
	Staged.FindOrAdd(Owner);
	return {Owner, Generation};
}

bool FESGLive::Bound(const FESGLiveHandle& Handle) const
{
	return IsReady() && Handle.Generation.IsValid() && Attached.FindRef(Handle.Owner) == Handle.Generation;
}

bool FESGLive::Detach(const FESGLiveHandle& Handle)
{
	check(IsInGameThread());
	if (!Bound(Handle) || bFrozen) return false;
	for (const auto& Edit : Flight) if (Edit.Owner == Handle.Owner) return false;
	for (const auto& Edit : Pending)
		if (Edit.Owner == Handle.Owner && !Edit.bIndependent) return false;
	// Keep the ordered sequence boundary even if every independent hit was skipped.
	for (auto& Edit : Pending) if (Edit.Owner == Handle.Owner) Edit.Owner.Reset();
	if (Options.Policy == EESGLivePolicy::Transient) Staged.Remove(Handle.Owner);
	else Staged.Add(Handle.Owner, Saved.FindRef(Handle.Owner));
	Attached.Remove(Handle.Owner);
	return true;
}

bool FESGLive::Read(const FESGLiveHandle& Handle, int32& Out, bool bCommitted) const
{
	check(IsInGameThread());
	if (!Bound(Handle) || (bCommitted && Options.Policy == EESGLivePolicy::Transient)) return false;
	Out = (bCommitted ? Saved : Staged).FindRef(Handle.Owner);
	return true;
}

bool FESGLive::Set(const FESGLiveHandle& Handle, int32 Value, int64 Now, bool bIndependent)
{
	check(IsInGameThread());
	if (!Bound(Handle) || bFrozen || !Error.IsEmpty() || Value < 0 || Now < Clock || Now > ESG::Live::MaxExact ||
		Current == ESG::Live::MaxExact || Pending.Num() >= ESG::Live::MaxEdits ||
		(bIndependent && Options.Policy != EESGLivePolicy::Frame)) return false;
	Clock = Now;
	Staged.Add(Handle.Owner, Value);
	++Current;
	if (Options.Policy == EESGLivePolicy::Transient) return true;
	Pending.Add(FEdit{Handle.Owner, Value, Now, bIndependent});
	if (Options.Policy == EESGLivePolicy::Checkpoint && Due()) Flush(Now);
	return true;
}

int64 FESGLive::DirtyAgeMs(int64 Now) const
{
	const auto& Edits = Flight.IsEmpty() ? Pending : Flight;
	return Edits.IsEmpty() || Now <= Edits[0].Time ? 0 : Now - Edits[0].Time;
}

bool FESGLive::Due() const
{
	return !Pending.IsEmpty() && (Options.Policy == EESGLivePolicy::Frame || Pending.Num() >= Options.MaxChanges ||
		Clock - Pending[0].Time >= Options.MaxDelayMs);
}

void FESGLive::Tick(int64 Now)
{
	check(IsInGameThread());
	if (Now < Clock || Now > ESG::Live::MaxExact) return;
	Clock = Now;
	if (Due()) Flush(Now);
}

void FESGLive::Prepare()
{
	Flight = MoveTemp(Pending);
	FlightRevision = Current;
	TArray<TSharedPtr<FJsonValue>> Steps;
	auto Add = [&](const FString& Owner, int64 Value, bool bGuard)
	{
		auto Call = MakeShared<FJsonObject>();
		Call->SetStringField(TEXT("do"), bGuard ? TEXT("rule_check") : TEXT("rule_fact"));
		Call->SetStringField(TEXT("owner"), Owner);
		Call->SetStringField(TEXT("key"), Options.Family);
		if (bGuard)
		{
			Call->SetNumberField(TEXT("min"), Value);
			Call->SetNumberField(TEXT("max"), Value);
		}
		else Call->SetNumberField(TEXT("value"), Value);
		Steps.Add(MakeShared<FJsonValueObject>(Call));
	};
	Add(ESG::Live::Metadata, Committed, true);
	TMap<FString, int32> Last;
	for (int32 I = 0; I < Flight.Num(); ++I)
	{
		const FString& Owner = Flight[I].Owner;
		if (Owner.IsEmpty()) continue;
		if (!Last.Contains(Owner)) Add(Owner, Saved.FindRef(Owner), true);
		Last.Add(Owner, I);
	}
	for (int32 I = 0; I < Flight.Num(); ++I)
	{
		const auto& Edit = Flight[I];
		if (Edit.Owner.IsEmpty()) continue;
		if (Options.Policy == EESGLivePolicy::Frame || Last[Edit.Owner] == I) Add(Edit.Owner, Edit.Value, false);
	}
	Add(ESG::Live::Metadata, FlightRevision, false);
	FJsonObject Batch;
	Batch.SetArrayField(TEXT("do"), Steps);
	Plan = ESG::Json(Batch);
}

bool FESGLive::Flush(int64 Now)
{
	check(IsInGameThread());
	if (!IsReady() || !Error.IsEmpty() || Now < Clock || Now > ESG::Live::MaxExact) return false;
	Clock = Now;
	if (Pending.IsEmpty()) return true;
	if (bBusy || bNotifying) { bRequested = true; return true; }
	Prepare();
	Dispatch();
	return true;
}

void FESGLive::Dispatch()
{
	const auto Session = Database.Pin();
	check(Session && !bBusy && !Flight.IsEmpty());
	if (RequestId.IsEmpty()) RequestId = TEXT("live_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	FESGRequest R;
	R.Scope = Options.Scope;
	R.Issuer = Options.Issuer;
	R.Request = RequestId;
	R.Now = Clock;
	R.Input = Plan;
	bBusy = true;
	const uint64 Attempt = ++Serial;
	ESG::Submit(Session.ToSharedRef(), MoveTemp(R), [Self = AsShared(), Attempt](FESGResult Reply)
	{
		Self->Finish(Attempt, MoveTemp(Reply));
	});
}

void FESGLive::Finish(uint64 Attempt, FESGResult Result)
{
	if (!bBusy || Serial != Attempt) return;
	bBusy = false;
	if (Result.bTerminal && Result.bAccepted)
	{
		for (const auto& Edit : Flight) if (!Edit.Owner.IsEmpty()) Saved.Add(Edit.Owner, Edit.Value);
		Committed = FlightRevision;
		Flight.Reset();
		Plan.Reset();
		RequestId.Reset();
	}
	else
	{
		// A proven refusal requires a fresh receipt. Unknown outcomes keep the exact old intent.
		if (Result.bTerminal) RequestId.Reset();
		Error = Result.Reason.IsEmpty() ? TEXT("outcome_unknown") : Result.Reason;
	}
	{
		TGuardValue<bool> BusyNotifying(bNotifying, true);
		OnSettled.Broadcast(Result);
	}
	if (!Error.IsEmpty()) return;
	const bool bDrain = bFrozen || bRequested || (Options.Policy == EESGLivePolicy::Checkpoint && Due());
	bRequested = false;
	if (bDrain && !Pending.IsEmpty()) Flush(Clock);
}

bool FESGLive::Retry(int64 Now)
{
	check(IsInGameThread());
	if (!IsReady() || bNotifying || bBusy || Error.IsEmpty() || Flight.IsEmpty() ||
		Now < Clock || Now > ESG::Live::MaxExact) return false;
	Clock = Now;
	Error.Reset();
	Dispatch();
	return true;
}

EESGBarrier FESGLive::BeginBarrier(int64 Now)
{
	check(IsInGameThread());
	if (!IsReady() || Now < Clock || Now > ESG::Live::MaxExact) return EESGBarrier::Blocked;
	bFrozen = true;
	const auto Hold = AsShared(); // An inline refusal can invoke a listener that drops its handle.
	Flush(Now);
	return Hold->Barrier();
}

EESGBarrier FESGLive::Barrier() const
{
	if (!bFrozen) return EESGBarrier::Open;
	if (!IsReady() || !Error.IsEmpty()) return EESGBarrier::Blocked;
	return IsDirty() ? EESGBarrier::Draining : EESGBarrier::Ready;
}

bool FESGLive::Resume()
{
	check(IsInGameThread());
	if (Barrier() != EESGBarrier::Ready) return false;
	bFrozen = false;
	return true;
}
