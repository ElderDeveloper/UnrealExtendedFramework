// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLive.h"
#include "ESGStorage.h"

struct FESGLive::FPart
{
	TWeakPtr<FESGLive> Writer;
	FString Family;
	int64 Through = 0;
	/** Owners whose change no plan accepts, with the reason. */
	TMap<FString, FString> LeftOut;
};
struct FESGLive::FSave
{
	FString Scope;
	ESG::Storage::FMark Before;
	TArray<FPart> Parts;
	bool bAsking = false;
};
struct FESGLive::FSession
{
	/** In the order in which they were taken. */
	TArray<TSharedRef<FSave>> Saves;
	/** Writers that nobody holds any more, until their last changes are out. */
	TArray<TSharedPtr<FESGLive>> Leaving;
};
TMap<FESQLSession*, FESGLive::FSession>& FESGLive::Sessions()
{
	static TMap<FESQLSession*, FSession> All;
	return All;
}

namespace ESG::Live
{
	static TArray<TWeakPtr<FESGLive>>& Writers()
	{
		static TArray<TWeakPtr<FESGLive>> All;
		return All;
	}

	static TSharedPtr<FJsonValue> Step(const FString& Json) { return MakeShared<FJsonValueObject>(Parse(Json)); }
	static TSharedPtr<FJsonValue> Fact(const FString& Family, const FString& Owner, int64 Value, bool bGuard)
	{
		auto Call = MakeShared<FJsonObject>();
		Call->SetStringField(TEXT("do"), bGuard ? TEXT("rule_check") : TEXT("rule_fact"));
		Call->SetStringField(TEXT("owner"), Owner);
		Call->SetStringField(TEXT("key"), Family);
		if (bGuard)
		{
			Call->SetNumberField(TEXT("min"), Value);
			Call->SetNumberField(TEXT("max"), Value);
		}
		else Call->SetNumberField(TEXT("value"), Value);
		return MakeShared<FJsonValueObject>(Call);
	}
	/** Refuse when the saved value of another feature is not the one that this writer knows. */
	static TSharedPtr<FJsonValue> Guard(const FString& Question, int64 Value)
	{
		auto When = Parse(Question);
		When->SetNumberField(TEXT("is"), Value);
		auto Call = MakeShared<FJsonObject>();
		Call->SetObjectField(TEXT("when"), When);
		Call->SetArrayField(TEXT("then"), {});
		Call->SetArrayField(TEXT("else"), {Step(TEXT(R"({"do":"rule_refuse","reason":"live_conflict"})"))});
		return MakeShared<FJsonValueObject>(Call);
	}
	/** The number of the last change of a family that these rows hold. */
	static int64 Counted(const FJsonObject& Root, const FString& Family)
	{
		const auto* Rules = Obj(Root, TEXT("rules"));
		const auto* Facts = Rules ? Obj(*Rules, TEXT("facts")) : nullptr;
		const auto* Known = Facts ? Obj(*Facts, FESGLive::Counters) : nullptr;
		return Known ? Int(*Known, Family) : 0;
	}

	static constexpr int64 MaxExact = 9007199254740991LL;
	static constexpr int32 MaxEdits = 64;
	// A plan has 256 calls. A guard and a value for each owner, and the two counters, must fit.
	static constexpr int32 MaxFlight = 100, MaxSteps = 200;
	static constexpr int32 MaxOwners = 4096;

	static bool TooManyCalls(const FString& Reason) { return Reason == TEXT("action_budget") || Reason == TEXT("event_budget"); }

	/** Add all of these steps to a command, or none. A long list becomes several plans of the same command. */
	static bool Append(const TSharedRef<FESQLSession>& Session, FESGRequest& R, TConstArrayView<TSharedPtr<FJsonValue>> Steps, FESQLCommand& Command, FString& Refusal)
	{
		if (Steps.Num() <= MaxSteps)
		{
			FJsonObject Plan;
			Plan.SetArrayField(TEXT("do"), TArray<TSharedPtr<FJsonValue>>(Steps));
			R.Input = Json(Plan);
			if (Storage::AppendPlan(Session, R, Command, Refusal)) return true;
			if (Steps.Num() < 2 || !TooManyCalls(Refusal)) return false;
		}
		const int32 Half = Steps.Num() / 2;
		return Append(Session, R, Steps.Left(Half), Command, Refusal) && Append(Session, R, Steps.RightChop(Half), Command, Refusal);
	}
}

TSharedPtr<FESGLive> FESGLive::Open(TSharedRef<FESQLSession> Session, const FESGLiveConfig& Config)
{
	check(IsInGameThread());
	if (!Session->IsOpen() || !ESG::Id(Config.Scope) || !ESG::Id(Config.Issuer) || !ESG::Id(Config.Family)) return nullptr;
	if (Config.Policy == EESGLivePolicy::Checkpoint &&
		(Config.MaxDelayMs < 1 || Config.MaxChanges < 1 || Config.MaxChanges > ESG::Live::MaxEdits)) return nullptr;
	if (bool(Config.Read) != bool(Config.Write)) return nullptr;
	// A world cannot attach a second live writer while the first is draining. The SQL
	// generation and value guards below also detect competing writes through other sessions.
	auto& Writers = ESG::Live::Writers();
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
	Writer->Portion = ESG::Live::MaxFlight;
	Writers.Add(Writer);
	if (Config.Policy == EESGLivePolicy::Transient) { Writer->bLoaded = true; return Writer; }
	auto* Key = &Session.Get();
	if (!Sessions().Contains(Key))
	{
		Sessions().Add(Key);
		Session->OnCollect().AddLambda([Key](FESQLCommand& Command) { Collect(Key, Command); });
		Session->OnUpdated().AddLambda([Key]() { Confirm(Key); });
		Session->OnClosed().AddLambda([Key]()
		{
			// The last holder of a writer may be in here.
			FSession Closed;
			Sessions().RemoveAndCopyValue(Key, Closed);
		});
	}
	Writer->Rows = ESG::Storage::Hold(Session, Config.Scope);
	Writer->Load();
	return Writer;
}

void FESGLive::Leave(TSharedPtr<FESGLive>& Writer, int64 Now)
{
	check(IsInGameThread());
	const auto Session = Writer ? Writer->Database.Pin() : nullptr;
	if (Session && Session->IsOpen() && Writer->IsDirty() && Writer->Error.IsEmpty())
	{
		Sessions().FindChecked(Session.Get()).Leaving.Add(Writer);
		Writer->Flush(FMath::Max(Now, Writer->Clock));
	}
	Writer.Reset();
}

FESGLive::~FESGLive()
{
	// The answer of a close that took them along goes to whoever closed the session.
	const int64 Left = Current - FMath::Max(Committed, Taken);
	if (Options.Policy != EESGLivePolicy::Transient && Left > 0)
		UE_LOG(LogExtendedSQLGameplay, Warning, TEXT("A live writer of %s in %s was released with %lld changes that are not saved."), *Options.Family, *Options.Scope, Left);
}

// ---- Reading what is saved

void FESGLive::Load()
{
	const auto Session = Database.Pin();
	if (!Session || !Session->IsOpen()) return;
	bLoading = true;
	// The rows are in memory. This answers when everything that is in the queue by now has reached the file.
	ESG::Storage::Fetch(Session.ToSharedRef(), Options.Scope, [Self = AsShared()](ESG::Storage::FScopePtr Scope, EESQLStatus){ Self->Loaded(Scope.IsValid()); });
}

bool FESGLive::Reload()
{
	check(IsInGameThread());
	const auto Session = Database.Pin();
	if (!Session || !Session->IsOpen() || bLoading || bBusy || bNotifying || Taken || Options.Policy == EESGLivePolicy::Transient) return false;
	Requeue();
	Error.Reset();
	bLoaded = false;
	Load();
	return true;
}

/** One list again, in the order of the changes. What was on its way did not arrive. */
void FESGLive::Requeue()
{
	Flight.Append(MoveTemp(Pending));
	Pending = MoveTemp(Flight);
	Flight.Reset();
	FlightRevision = 0;
	RequestId.Reset();
	Plan.Reset();
}

void FESGLive::Fail(const TCHAR* Reason)
{
	Error = Reason;
	LoadAt = FPlatformTime::Seconds() + .5;
}

void FESGLive::Loaded(bool bRead)
{
	using namespace ESG;
	bLoading = false;
	const auto Session = Database.Pin();
	const auto Scope = bRead && Session ? Storage::Latest(*Session, Options.Scope) : nullptr;
	if (!Scope)
	{
		if (Session && Session->IsOpen()) Rows = Storage::Hold(Session.ToSharedRef(), Options.Scope);
		return Fail(TEXT("load_failed"));
	}
	const int64 Written = Live::Counted(*Scope->Root, Options.Family);
	if (Written < 0) return Fail(TEXT("invalid_revision"));
	Error.Reset();
	bLoaded = true;
	Committed = Written;
	Saved.Reset();
	for (const auto& Pair : Attached) if (int32 Value = 0; SavedValue(Pair.Key, Value)) Saved.Add(Pair.Key, Value);
	Staged = Saved;
	// Changes that were staged before the values were read again.
	for (const auto& Edit : Pending) if (!Edit.Owner.IsEmpty()) Staged.Add(Edit.Owner, Edit.Value);
	Current = Committed + Pending.Num();
}

bool FESGLive::SavedValue(const FString& Owner, int32& Out) const
{
	using namespace ESG;
	Out = 0;
	const auto Session = Database.Pin();
	const auto Scope = Session ? Storage::Latest(*Session, Options.Scope) : nullptr;
	if (!Scope) return false;
	auto Fits = [&Out](int64 Value)
	{
		Out = int32(FMath::Clamp<int64>(Value, 0, MAX_int32));
		return Out == Value;
	};
	if (!Options.Read)
	{
		const auto* Rules = Obj(*Scope->Root, TEXT("rules"));
		auto Row = [Rules](const TCHAR* Table, const FString& Name) { const auto* All = Rules ? Obj(*Rules, Table) : nullptr; return All ? Obj(*All, Name) : nullptr; };
		const auto* Held = Row(TEXT("facts"), Owner);
		if (Held && Held->HasField(Options.Family)) return Fits(Int(*Held, Options.Family, -1));
		// Somebody without a row holds what the declaration of the fact gives to everybody.
		const auto* Type = Row(TEXT("fact_types"), Options.Family);
		return Fits(Type ? Int(*Type, TEXT("default")) : 0);
	}
	FESGContext C;
	C.Root = Share(*Scope->Root);
	C.Scope = Options.Scope;
	C.Issuer = Options.Issuer;
	C.Now = Scope->Clock;
	const auto Question = Parse(Options.Read(Owner));
	const FString Name = Str(*Question, TEXT("ask")), Field = Str(*Question, TEXT("field"));
	Question->RemoveField(TEXT("ask"));
	Question->RemoveField(TEXT("field"));
	Question->SetStringField(TEXT("do"), Name);
	if (!C.Run(Name, *Question)) return false;
	for (const FString& Key : {Field, FString(TEXT("value")), FString(TEXT("count")), FString(TEXT("amount"))})
		if (!Key.IsEmpty() && C.Output->HasField(Key)) return Fits(Int(*C.Output, Key, -1));
	return false;
}

TSharedPtr<FJsonValue> FESGLive::WriteStep(const FString& Owner, int32 Before, int32 After) const
{
	return Options.Write ? ESG::Live::Step(Options.Write(Owner, Before, After)) : ESG::Live::Fact(Options.Family, Owner, After, false);
}

// ---- Saving and closing

/** What is staged on top of these rows, one step for each owner. False when somebody else has written the family. */
bool FESGLive::Take(const FJsonObject& Root, TArray<TPair<FString, TSharedPtr<FJsonValue>>>& Values) const
{
	using namespace ESG;
	const int64 Written = Live::Counted(Root, Options.Family);
	// A write or a save that is still on its way may be part of the rows already.
	if (Written != Committed && (Flight.IsEmpty() || Written != FlightRevision) && (!Taken || Written != Taken)) return false;
	const auto* Rules = Obj(Root, TEXT("rules"));
	const auto* Facts = Rules ? Obj(*Rules, TEXT("facts")) : nullptr;
	TMap<FString, int32> Before, Last;
	TArray<FString> Order;
	int64 At = Committed;
	for (const auto* Edits : {&Flight, &Pending})
		for (const auto& Edit : *Edits)
		{
			++At;
			const int64* Out = Refused.Find(Edit.Owner);
			if (Edit.Owner.IsEmpty() || (Out && At <= *Out)) continue;
			if (At <= Written) { Before.Add(Edit.Owner, Edit.Value); continue; }
			Order.AddUnique(Edit.Owner);
			Last.Add(Edit.Owner, Edit.Value);
		}
	for (const FString& Owner : Order)
	{
		const int32 Old = Before.Contains(Owner) ? Before[Owner] : Saved.FindRef(Owner);
		const auto* Row = Options.Read || !Facts ? nullptr : Obj(*Facts, Owner);
		if (Row && Row->HasField(Options.Family) && Int(*Row, Options.Family) != Old)
			UE_LOG(LogExtendedSQLGameplay, Warning, TEXT("The %s of %s in %s was changed to %lld by somebody else. The staged value %d replaces it."),
				*Options.Family, *Owner, *Options.Scope, Int(*Row, Options.Family), Last[Owner]);
		Values.Emplace(Owner, WriteStep(Owner, Old, Last[Owner]));
	}
	return true;
}

/** Add what these writers have staged to a save, all of them or nobody. Returns why not. */
FString FESGLive::Gather(FESQLSession& Session, TConstArrayView<TSharedPtr<FESGLive>> Together, FESQLCommand& Command, int64& Steps, FSave& Save)
{
	using namespace ESG;
	const auto Mark = Storage::Mark(Session, Save.Scope);
	if (!Mark.Tip) return TEXT("not_loaded");
	FESGRequest R;
	R.Scope = Save.Scope;
	R.Issuer = Together[0]->Options.Issuer;
	R.Request = TEXT("live_collect");
	R.Now = Mark.Tip->Clock;
	auto Trial = Share(*Mark.Tip->Root);
	TArray<TSharedPtr<FJsonValue>> All;
	TArray<FPart> Parts;
	for (const auto& Writer : Together)
	{
		TArray<TPair<FString, TSharedPtr<FJsonValue>>> Values;
		if (!Writer->bLoaded) return TEXT("not_loaded");
		if (!Writer->Take(*Trial, Values)) return TEXT("live_conflict");
		R.Now = FMath::Max(R.Now, Writer->Clock);
		auto& Part = Parts.AddDefaulted_GetRef();
		Part.Writer = Writer;
		Part.Family = Writer->Options.Family;
		Part.Through = Writer->Current;
		// Try every value alone first. One that no plan accepts must not cost the others.
		for (const auto& Value : Values)
		{
			FJsonObject One;
			One.SetArrayField(TEXT("do"), {Value.Value});
			const auto Tried = Evaluate(R, One, Trial);
			if (Tried.bAccepted) All.Add(Value.Value);
			// Nothing is wrong with the value when the scope takes no plan at all.
			else if (Tried.Reason == TEXT("reader_behind")) return Tried.Reason;
			else Part.LeftOut.Add(Value.Key, Tried.Reason);
		}
		All.Add(Live::Fact(Part.Family, Counters, Part.Through, false));
	}
	// A value costs some 90 steps of SQLite, its event included. Beyond the limit the whole save would fail.
	const int64 Cost = 300 + 100 * All.Num();
	if (Steps + Cost > Session.GetLimits().MaxCommandSteps) return TEXT("plan_too_large");
	const int32 Statements = Command.Statements.Num();
	FString Refusal;
	if (!Live::Append(Session.AsShared(), R, All, Command, Refusal))
	{
		Command.Statements.SetNum(Statements);
		Storage::Restore(Session, Save.Scope, Mark, false);
		return Refusal;
	}
	Steps += Cost;
	for (auto& Part : Parts)
	{
		const auto Writer = Part.Writer.Pin();
		Writer->Taken = Part.Through;
		for (const auto& Pair : Part.LeftOut)
		{
			Writer->Refused.Add(Pair.Key, Part.Through);
			UE_LOG(LogExtendedSQLGameplay, Error, TEXT("The staged %s of %s in %s cannot be saved: %s."), *Part.Family, *Pair.Key, *Save.Scope, *Pair.Value);
		}
		Save.Parts.Add(MoveTemp(Part));
	}
	return {};
}

/** Before a save, a suspend or a close: everything that is staged goes into the file with it. The changes stay staged
 * until the file confirms them, because the save can still fail. */
void FESGLive::Collect(FESQLSession* Key, FESQLCommand& Command)
{
	TMap<FString, TArray<TSharedPtr<FESGLive>>> Groups;
	for (const auto& Weak : ESG::Live::Writers())
	{
		const auto Writer = Weak.Pin();
		if (Writer && Writer->Options.Policy != EESGLivePolicy::Transient && Writer->IsDirty() && Writer->Database.Pin().Get() == Key)
			Groups.FindOrAdd(Writer->Options.Scope + TEXT("/") + Writer->Options.Issuer).Add(Writer);
	}
	int64 Steps = 0;
	for (const auto& Pair : Groups)
	{
		auto Save = MakeShared<FSave>();
		Save->Scope = Pair.Value[0]->Options.Scope;
		Save->Before = ESG::Storage::Mark(*Key, Save->Scope);
		// One plan for all of them. If somebody spoils it, each goes alone.
		if (!Gather(*Key, Pair.Value, Command, Steps, *Save).IsEmpty())
			for (const auto& Writer : Pair.Value)
			{
				Writer->LeftBehind = Gather(*Key, MakeArrayView(&Writer, 1), Command, Steps, *Save);
				if (Writer->LeftBehind.IsEmpty()) continue;
				UE_LOG(LogExtendedSQLGameplay, Error, TEXT("The staged %s values of %s are not part of this save: %s."), *Writer->Options.Family, *Save->Scope, *Writer->LeftBehind);
			}
		if (auto* Open = Sessions().Find(Key); Open && Save->Parts.Num()) Open->Saves.Add(Save);
	}
}

void FESGLive::Confirm(FESQLSession* Key)
{
	const auto* Known = Sessions().Find(Key);
	if (!Known) return;
	// A listener may open or release writers, and close the session.
	const auto Session = Key->AsShared();
	for (const auto& Save : TArray<TSharedRef<FSave>>(Known->Saves)) if (!Save->bAsking) Ask(Key, Save);
	TArray<TSharedPtr<FESGLive>> Behind;
	for (const auto& Weak : ESG::Live::Writers())
		if (const auto Writer = Weak.Pin(); Writer && !Writer->LeftBehind.IsEmpty() && Writer->Database.Pin() == Session) Behind.Add(Writer);
	for (const auto& Writer : Behind)
	{
		FString Why;
		Swap(Why, Writer->LeftBehind);
		Writer->Tell(TEXT("live_left_behind"), Why);
		Writer->GoOn();
	}
	auto* Open = Sessions().Find(Key);
	if (!Open || Open->Leaving.IsEmpty()) return;
	Open->Leaving.RemoveAll([](const TSharedPtr<FESGLive>& Writer) { return !Writer->IsDirty() || !(Writer->Error.IsEmpty() || Writer->Error == TEXT("load_failed")); });
	for (const auto& Writer : TArray<TSharedPtr<FESGLive>>(Open->Leaving))
	{
		Writer->Tick(Writer->Clock);
		Writer->Flush(Writer->Clock);
	}
}

/** The answer comes after the save, because the session works in order. */
void FESGLive::Ask(FESQLSession* Key, const TSharedRef<FSave>& Save)
{
	Save->bAsking = true;
	FESQLStatement Q;
	Q.Sql = TEXT("SELECT fact,amount FROM rule_fact WHERE scope=:scope AND owner=:owner");
	Q.Parameters.Add(TEXT("scope"), FESQLValue::Text(Save->Scope));
	Q.Parameters.Add(TEXT("owner"), FESQLValue::Text(Counters));
	Key->Read(MoveTemp(Q), [Key, Save](FESQLResult Result) { Answered(Key, Save, Result); });
}

void FESGLive::Answered(FESQLSession* Key, const TSharedRef<FSave>& Save, const FESQLResult& Result)
{
	Save->bAsking = false;
	auto* Open = Sessions().Find(Key);
	if (!Open || !Result.IsSuccess()) return; // The next update asks again.
	Open->Saves.Remove(Save);
	TMap<FString, int64> Written;
	for (const auto& Row : Result.Rows) Written.Add(Row[0].TextValue, Row[1].IntegerValue);
	const bool bSaved = !Save->Parts.ContainsByPredicate([&](const FPart& Part) { return Written.FindRef(Part.Family) < Part.Through; });
	// After a failure the rows in memory are ahead of the file.
	if (!bSaved) ESG::Storage::Restore(*Key, Save->Scope, Save->Before, true);
	for (const auto& Part : Save->Parts) if (const auto Writer = Part.Writer.Pin()) Writer->Settle(Part, bSaved);
}

void FESGLive::Settle(const FPart& Part, bool bSaved)
{
	const auto Hold = AsShared();
	if (Taken == Part.Through) Taken = 0;
	for (const auto& Pair : Part.LeftOut) if (Refused.FindRef(Pair.Key) == Part.Through) Refused.Remove(Pair.Key);
	if (bSaved && Part.Through > Committed)
	{
		// A write of its own that had not reached the queue before the save comes too late now. Its answer means nothing.
		++Serial;
		bBusy = false;
		Requeue();
		const int32 Done = FMath::Min(int32(Part.Through - Committed), Pending.Num());
		for (int32 I = 0; I < Done; ++I)
			if (!Pending[I].Owner.IsEmpty() && !Part.LeftOut.Contains(Pending[I].Owner)) Saved.Add(Pending[I].Owner, Pending[I].Value);
		Pending.RemoveAt(0, Done);
		Committed = Part.Through;
		Error.Reset();
		for (const auto& Pair : Part.LeftOut)
			if (!Pending.ContainsByPredicate([&](const FEdit& Edit) { return Edit.Owner == Pair.Key; })) Staged.Add(Pair.Key, Saved.FindRef(Pair.Key));
	}
	// The save has failed, and a write had made room for it.
	else if (!bSaved && !bBusy && !Taken && Flight.Num() && Error.IsEmpty())
	{
		Requeue();
		bRequested = true;
	}
	if (bSaved) for (const auto& Pair : Part.LeftOut) Tell(TEXT("live_refused"), Pair.Key);
	GoOn();
}

void FESGLive::Tell(const TCHAR* Reason, const FString& Where)
{
	const auto Hold = AsShared();
	TGuardValue<bool> Guard(bNotifying, true);
	FESGResult Result;
	Result.bTerminal = true;
	Result.Reason = Reason;
	Result.Where = Where;
	OnSettled.Broadcast(Result);
}

// ---- Owners and their values

bool FESGLive::IsReady() const
{
	const auto Session = Database.Pin();
	return bLoaded && Session && Session->IsOpen();
}

FESGLiveHandle FESGLive::Attach(const FString& Owner)
{
	check(IsInGameThread());
	if (!IsReady() || bFrozen || !Error.IsEmpty() || !ESG::Id(Owner) || Owner == Counters ||
		Attached.Contains(Owner) || Attached.Num() >= ESG::Live::MaxOwners) return {};
	int32 Value = 0;
	if (Options.Policy != EESGLivePolicy::Transient)
	{
		if (!SavedValue(Owner, Value)) return {};
		Saved.Add(Owner, Value);
	}
	Staged.Add(Owner, Value);
	return {Owner, Attached.Add(Owner, FGuid::NewGuid())};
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
	Saved.Remove(Handle.Owner);
	Staged.Remove(Handle.Owner);
	Attached.Remove(Handle.Owner);
	return true;
}

bool FESGLive::Discard(const FESGLiveHandle& Handle)
{
	check(IsInGameThread());
	if (!Bound(Handle) || bBusy || bNotifying || Taken || Options.Policy == EESGLivePolicy::Transient) return false;
	// A refused write goes back into the line without this owner. Every change keeps its number.
	Requeue();
	for (auto& Edit : Pending) if (Edit.Owner == Handle.Owner) Edit.Owner.Reset();
	Staged.Add(Handle.Owner, Saved.FindRef(Handle.Owner));
	Error.Reset();
	if (bFrozen || Due()) Flush(Clock);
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

// ---- The writes of its own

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
	// Reading can fail in a busy moment. Nothing works before it has succeeded, so it is tried again.
	if (!bLoaded && !bLoading && Error == TEXT("load_failed") && FPlatformTime::Seconds() >= LoadAt) { Load(); return; }
	if (Due()) Flush(Now);
}

void FESGLive::Prepare()
{
	// What does not fit follows with the next write.
	const int32 Many = FMath::Min(Pending.Num(), Portion);
	Flight = TArray<FEdit>(Pending.GetData(), Many);
	Pending.RemoveAt(0, Many);
	FlightRevision = Committed + Many;
	bRequested |= !Pending.IsEmpty();
	TArray<TSharedPtr<FJsonValue>> Steps;
	Steps.Add(ESG::Live::Fact(Options.Family, Counters, Committed, true));
	TMap<FString, int32> Last;
	for (int32 I = 0; I < Flight.Num(); ++I)
	{
		const FString& Owner = Flight[I].Owner;
		if (Owner.IsEmpty()) continue;
		if (!Last.Contains(Owner))
			Steps.Add(Options.Read ? ESG::Live::Guard(Options.Read(Owner), Saved.FindRef(Owner)) : ESG::Live::Fact(Options.Family, Owner, Saved.FindRef(Owner), true));
		Last.Add(Owner, I);
	}
	TMap<FString, int32> Now = Saved;
	for (int32 I = 0; I < Flight.Num(); ++I)
	{
		const auto& Edit = Flight[I];
		if (Edit.Owner.IsEmpty()) continue;
		if (Options.Policy != EESGLivePolicy::Frame && Last[Edit.Owner] != I) continue;
		Steps.Add(WriteStep(Edit.Owner, Now.FindRef(Edit.Owner), Edit.Value));
		Now.Add(Edit.Owner, Edit.Value);
	}
	Steps.Add(ESG::Live::Fact(Options.Family, Counters, FlightRevision, false));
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
	if (bBusy || bNotifying || Taken) { bRequested = true; return true; }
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
	const bool bUnknown = !Result.bTerminal && Result.Reason == TEXT("outcome_unknown");
	if (Result.bTerminal && Result.bAccepted)
	{
		for (const auto& Edit : Flight) if (!Edit.Owner.IsEmpty()) Saved.Add(Edit.Owner, Edit.Value);
		Committed = FlightRevision;
		Flight.Reset();
		Plan.Reset();
		RequestId.Reset();
		Portion = FMath::Min(ESG::Live::MaxFlight, Portion * 2);
	}
	else if (Taken && !bUnknown)
	{
		// A save has taken these changes along, and this write has met them in the rows. The answer of the save decides.
		RequestId.Reset();
		bRequested = true;
		return;
	}
	else if (ESG::Live::TooManyCalls(Result.Reason) && Flight.Num() > 1)
	{
		// Too many calls for one plan, because each value of another feature takes several. Write fewer at once.
		Portion = Flight.Num() / 2;
		Requeue();
		Prepare();
		return Dispatch();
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
	GoOn();
}

/** Write what has come up meanwhile, if somebody waits for it or if it is time. */
void FESGLive::GoOn()
{
	if (!Error.IsEmpty() || bBusy || Taken) return;
	const bool bWrite = bFrozen || bRequested || (Options.Policy == EESGLivePolicy::Checkpoint && Due());
	bRequested = false;
	if (bWrite && !Pending.IsEmpty()) Flush(Clock);
}

bool FESGLive::Retry(int64 Now)
{
	check(IsInGameThread());
	if (!IsReady() || bNotifying || bBusy || Taken || Error.IsEmpty() || Flight.IsEmpty() ||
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
