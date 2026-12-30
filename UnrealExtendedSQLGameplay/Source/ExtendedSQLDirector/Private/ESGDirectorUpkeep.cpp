// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorState.h"
#include "ESGAlarm.h"
#include "ESGOpening.h"
#include "ESGRetention.h"

namespace ESG::Director
{
enum class EWork : uint8 { Ledger, Timer, Crossing, Fire, Stop, Leftover, Hold, Owed, Permits, Leave };
struct FWork
{
	int64 At = 0;
	EWork Kind = EWork::Ledger;
	FString Key, Fire;
};

/** A kind of work of one source that failed waits for its own next attempt. The others go on. */
static const TCHAR* WaitOf(EWork Kind)
{
	switch (Kind)
	{
	case EWork::Ledger: return TEXT("ledger");
	case EWork::Timer: return TEXT("timer");
	case EWork::Crossing: return TEXT("crossing");
	case EWork::Fire: return TEXT("fire");
	case EWork::Stop: return TEXT("stop");
	default: return TEXT("leftover");
	}
}
static int64 HeldUntil(const FRow& S, EWork Kind)
{
	const auto* Waits = Obj(S,TEXT("waits"));
	const auto* Row = Waits ? Obj(*Waits,WaitOf(Kind)) : nullptr;
	return Row ? Int(*Row,TEXT("retry_at")) : 0;
}

// Since when this source has something to read. Unread events of other kinds only count when many of them wait.
// The answer stands still while nothing is read, so the alarm can tell progress from a source that is stuck.
static int64 LedgerDue(const FRow& Root, const FRow& S, const FString& Source, int64 Now)
{
	const auto* Rules = Obj(Root,TEXT("rules"));
	const auto* History = Rules ? Obj(*Rules,TEXT("history")) : nullptr;
	const int64 Latest = Rules ? Int(*Rules,TEXT("seq")) : 0, Cursor = Int(S,TEXT("cursor"));
	const auto& D = DefinitionOf(S);
	// Without its reader, or with a hole in the history, there is a gap to report.
	bool bDue = !IsReading(Root,Source) || (Rules && Cursor < Int(*Rules,TEXT("trimmed")));
	int64 Since = -1;
	for (int64 I=Cursor+1; I<=FMath::Min(Latest,Cursor+256); ++I)
	{
		const auto* Event = History ? Obj(*History,LexToString(I)) : nullptr;
		if (Event && Since < 0) Since = Int(*Event,TEXT("at"));
		if (!Event) bDue = true;
		else if (Selects(D,*Event)) return FMath::Min(Now,bDue ? Since : Int(*Event,TEXT("at")));
	}
	if (!bDue && Latest-Cursor < 256) return MAX_int64;
	return FMath::Min(Now,Since >= 0 ? Since : Int(S,TEXT("started")));
}

static void CollectReaders(const FRow& Root, int64 Now, TFunctionRef<void(FWork)> Add)
{
	for (const auto& Pair : Bank(Root,TEXT("sources")).Values)
	{
		const auto* S = AsRow(Pair.Value);
		if (!S || !S->HasField(TEXTVIEW("cursor")) || !Is(*S,TEXTVIEW("open"))) continue;
		const int64 At = LedgerDue(Root,*S,FString(*Pair.Key),Now);
		if (At < MAX_int64) Add({FMath::Max(At,HeldUntil(*S,EWork::Ledger)),EWork::Ledger,FString(*Pair.Key),{}});
	}
}

/** What the rows of the director alone make due. */
static void CollectRows(const FRow& Root, int64 Now, TFunctionRef<void(FWork)> Add)
{
	TMap<FString,const FRow*> Draining;
	for (const auto& Pair : Bank(Root,TEXT("sources")).Values)
	{
		const auto* S = AsRow(Pair.Value);
		if (!S) continue;
		if (Is(*S,TEXTVIEW("draining"))) Draining.Add(FString(*Pair.Key),S);
		auto Due = [&](int64 At, EWork Kind, const FString& Fire = FString()) { if (At < MAX_int64) Add({FMath::Max(At,HeldUntil(*S,Kind)),Kind,FString(*Pair.Key),Fire}); };
		const auto* Warnings = Obj(*S,TEXT("warnings"));
		// A refused fire outlives its source, and needs nobody for its actions.
		if (Is(*S,TEXTVIEW("open")))
		{
			const int64 End = Int(*S,TEXT("stop_at"),MAX_int64);
			Due(End,EWork::Stop);
			if (Resting(*S)) continue;
			if (const int64 Timer = Int(*S,TEXT("timer"),MAX_int64); Timer < End && !Bool(*S,TEXT("reconciling")) && Ticks(*S)) Due(Timer,EWork::Timer);
			Due(CrossingAt(*S),EWork::Crossing);
		}
		if (!Warnings) continue;
		for (const auto& Fire : Warnings->Values)
		{
			const auto* W = AsRow(Fire.Value);
			if (!W || Bool(*W,TEXT("held"))) continue;
			if (RunsItself(*S,*W)) Due(FMath::Max(Int(*W,TEXT("due")),Int(*W,TEXT("retry_at"))),EWork::Fire,FString(*Fire.Key));
			else if (Is(*S,TEXTVIEW("open")) && !Bool(*W,TEXT("told")) && Int(DefinitionOf(*S),TEXT("warning"))) Due(Int(*W,TEXT("due")),EWork::Fire,FString(*Fire.Key));
		}
	}
	for (const auto& Pair : Bank(Root,TEXT("entries")).Values)
	{
		const auto* E = AsRow(Pair.Value);
		if (!E) continue;
		if (E->HasField(TEXTVIEW("outcome")))
		{
			const auto* Owed = E->HasField(TEXTVIEW("owed")) ? Obj(*E,TEXT("owed")) : nullptr;
			if (Owed && Owed->HasField(TEXTVIEW("retry_at"))) Add({Int(*Owed,TEXT("retry_at")),EWork::Owed,FString(*Pair.Key),{}});
			continue;
		}
		const bool bPending = Is(*E,TEXTVIEW("pending"));
		if (bPending && E->HasField(TEXTVIEW("until"))) Add({FMath::Max(Int(*E,TEXT("until")),Int(*E,TEXT("retry_at"))),EWork::Hold,FString(*Pair.Key),{}});
		if (E->HasField(TEXTVIEW("leaves")) && Is(*E,TEXTVIEW("live"))) Add({FMath::Max(Int(*E,TEXT("leaves")),Int(*E,TEXT("retry_at"))),EWork::Leave,FString(*Pair.Key),{}});
		if (Draining.IsEmpty()) continue;
		const bool bWaits = bPending || Is(*E,TEXTVIEW("away"));
		if (!bWaits && !Is(*E,TEXTVIEW("live"))) continue;
		const FString Source = Str(*E,TEXT("source"));
		const auto* S = Draining.FindRef(Source);
		if (!S || (!bWaits && !Bool(*S,TEXT("expired")))) continue;
		// One page takes them all together.
		Add({FMath::Max(Int(*S,TEXT("ending"),Int(*S,TEXT("started"))),HeldUntil(*S,EWork::Leftover)),EWork::Leftover,Source,{}});
		Draining.Remove(Source);
	}
	if (const auto* Leases = Obj(Bank(Root,TEXT("permits")),TEXT("leases")))
	{
		int64 First = MAX_int64;
		for (const auto& Pair : Leases->Values) if (const auto* L = AsRow(Pair.Value)) First = FMath::Min(First,Int(*L,TEXT("until"),MAX_int64));
		if (First < MAX_int64) Add({First,EWork::Permits,{},{}});
	}
}

int64 NextWake(const FRow& Root, int64 Now)
{
	int64 First = MAX_int64;
	auto Earliest = [&](FWork W){ First = FMath::Min(First,W.At); };
	CollectReaders(Root,Now,Earliest);
	CollectRows(Root,Now,Earliest);
	return First == MAX_int64 ? -1 : First;
}

// The alarm asks after every commit of its scope, and most of them leave these rows alone. Committed rows never
// change, so an answer that lies ahead stays right as long as they are the same.
static int64 NextOfAlarm(const FRow& Root, int64 Now)
{
	struct FAnswer
	{
		TWeakPtr<FRow> Rows;
		int64 First = -1;
	};
	static FAnswer Known[4];
	static int32 Next = 0;
	const auto* Slot = Root.Values.Find(TEXT("director"));
	const TSharedPtr<FRow> Own = Slot && (*Slot)->Type == EJson::Object ? (*Slot)->AsObject() : nullptr;
	if (!Own || !IsInGameThread()) return Own ? NextWake(Root,Now) : -1;
	int64 First = MAX_int64;
	auto Earliest = [&](FWork W){ First = FMath::Min(First,W.At); };
	const FAnswer* Found = nullptr;
	for (const auto& Answer : Known) if (Answer.First > Now && Answer.Rows.Pin() == Own) Found = &Answer;
	if (Found) First = Found->First;
	else
	{
		CollectRows(Root,Now,Earliest);
		Known[Next] = {Own,First};
		Next = (Next+1) % UE_ARRAY_COUNT(Known);
	}
	CollectReaders(Root,Now,Earliest);
	return First == MAX_int64 ? -1 : First;
}

static void Stuck(FContext& C, const TCHAR* Field, const FString& Key, const FString& Reason, int64 Tries)
{
	auto Event = MakeShared<FRow>();
	Event->SetStringField(Field,Key);
	Event->SetStringField(TEXT("scope"),C.Scope);
	Event->SetStringField(TEXT("reason"),Reason);
	Event->SetNumberField(TEXT("tries"),Tries);
	C.EmitOwned(TEXT("encounter_stuck"),Event);
}

bool Conclude(FContext& C, const FString& Source, int32 Limit, bool bAlone, bool& bMore)
{
	enum class EPiece : uint8 { Events, Ticks, Crossings, Fires, End };
	TSet<EPiece> Failed;
	for (int32 I=0;; ++I)
	{
		const auto* S = Find(*C.Root,TEXT("sources"),Source);
		if (!S || !Is(*S,TEXT("open"))) return true;
		if (I >= 64 || C.Events.Num() >= 192) { bMore = true; return true; }
		const int64 End = Int(*S,TEXT("stop_at"),C.Now);
		// In this order it would have come with a shorter frame. Somebody who rests or has lost the provider misses nothing.
		FString Fire;
		auto Next = [&]
		{
			if (!Failed.Contains(EPiece::Events) && S->HasField(TEXT("cursor")) && LedgerDue(*C.Root,*S,Source,C.Now) < End) return EPiece::Events;
			if (!Failed.Contains(EPiece::Ticks) && Ticks(*S) && Int(*S,TEXT("timer"),MAX_int64) < End) return EPiece::Ticks;
			if (!Failed.Contains(EPiece::Crossings) && CrossingAt(*S) <= C.Now) return EPiece::Crossings;
			int64 First = End;
			if (const auto* Fires = Failed.Contains(EPiece::Fires) ? nullptr : Obj(*S,TEXT("warnings")))
				for (const FString& Name : SortedKeys(*Fires))
				{
					const auto& W = *Obj(*Fires,Name);
					if (Int(W,TEXT("due")) >= First || Bool(W,TEXT("held")) || Int(W,TEXT("retry_at")) > C.Now || !RunsItself(*S,W)) continue;
					First = Int(W,TEXT("due"));
					Fire = Name;
				}
			return Fire.IsEmpty() ? EPiece::End : EPiece::Fires;
		};
		const EPiece Piece = Next();
		FString Refusal;
		if (C.Attempt([&]
		{
			FPage Page;
			FTimer Timer;
			switch (Piece)
			{
			case EPiece::Events: return ReadLedger(C,Source,1024,Page);
			case EPiece::Ticks: return RunTimer(C,Source,16,Timer,true);
			case EPiece::Crossings: return Drain(C,Source);
			case EPiece::Fires: return RunFire(C,Source,Fire,bAlone && !I);
			default: return Shut(C,Source,false,Limit,bMore);
			}
		},Refusal)) continue;
		if (IsNotNow(Refusal,bAlone && !I)) { bMore = true; return true; }
		if (Piece == EPiece::End) return C.Fail(Refusal);
		// The end does not wait for something that can never be counted.
		Failed.Add(Piece);
		Stuck(C,TEXT("source"),Source,Refusal,1);
	}
}

/** One piece of due work. Refused means that authored steps were refused and wait for another attempt. */
static bool Settle(FContext& C, const FWork& W, bool bAlone, bool& bRefused)
{
	const auto* S = Find(*C.Root,TEXT("sources"),W.Key);
	const auto* E = Find(*C.Root,TEXT("entries"),W.Key);
	bool bMore = false;
	switch (W.Kind)
	{
	case EWork::Ledger:
	{
		FPage Page;
		return !S || !S->HasField(TEXT("cursor")) || ReadLedger(C,W.Key,1024,Page);
	}
	case EWork::Timer:
	{
		FTimer Timer;
		return !S || RunTimer(C,W.Key,16,Timer);
	}
	case EWork::Crossing:
		for (int32 I=0; I<64 && C.Events.Num() < 192; ++I)
		{
			const auto* Row = Find(*C.Root,TEXT("sources"),W.Key);
			if (!Row || !Is(*Row,TEXT("open")) || CrossingAt(*Row) > C.Now) break;
			if (!Drain(C,W.Key)) return false;
		}
		return true;
	case EWork::Fire:
	{
		const auto* Warnings = S ? Obj(*S,TEXT("warnings")) : nullptr;
		const auto* Fire = Warnings ? Obj(*Warnings,W.Fire) : nullptr;
		if (!Fire) return true;
		if (RunsItself(*S,*Fire))
		{
			if (!RunFire(C,W.Key,W.Fire,bAlone)) return false;
			const auto* After = Find(*C.Root,TEXT("sources"),W.Key);
			const auto* Left = After ? Obj(*After,TEXT("warnings")) : nullptr;
			const auto* Row = Left ? Obj(*Left,W.Fire) : nullptr;
			bRefused = Row && Row->HasField(TEXT("tries"));
			return true;
		}
		// The warning time is over. Whoever plays this fire hears it from the event.
		auto Event = MakeShared<FRow>();
		Event->SetStringField(TEXT("source"),W.Key);
		Event->SetStringField(TEXT("scope"),C.Scope);
		Event->SetStringField(TEXT("fire"),W.Fire);
		Event->SetNumberField(TEXT("due"),Int(*Fire,TEXT("due")));
		if (const auto* Context = Obj(*Fire,TEXT("context")); Context && !Str(*Context,TEXT("child")).IsEmpty()) Event->SetStringField(TEXT("child"),Str(*Context,TEXT("child")));
		if (Fire->HasField(TEXT("children"))) Event->SetField(TEXT("children"),Fire->TryGetField(TEXT("children")));
		if (Fire->HasField(TEXT("chain"))) Event->SetField(TEXT("chain"),Fire->TryGetField(TEXT("chain")));
		Ensure(Ensure(Edit(C,TEXT("sources"),W.Key),TEXT("warnings")),W.Fire).SetBoolField(TEXT("told"),true);
		C.EmitOwned(TEXT("encounter_due"),Event);
		return C.Error.IsEmpty();
	}
	case EWork::Stop: return Conclude(C,W.Key,64,bAlone,bMore);
	case EWork::Leftover: return !S || !Is(*S,TEXT("draining")) || Shut(C,W.Key,Bool(*S,TEXT("expired")),64,bMore);
	case EWork::Hold: return !E || !Is(*E,TEXT("pending")) || Int(*E,TEXT("until"),MAX_int64) > C.Now || ExpireHold(C,W.Key);
	case EWork::Leave: return !E || !Is(*E,TEXT("live")) || Int(*E,TEXT("leaves"),MAX_int64) > C.Now || Finish(C,W.Key,TEXT("left"));
	case EWork::Owed:
	{
		if (!E || !Obj(*E,TEXT("owed"))) return true;
		if (!PayEntry(C,W.Key,false,bAlone)) return false;
		const auto* After = Find(*C.Root,TEXT("entries"),W.Key);
		bRefused = After && After->HasField(TEXT("owed"));
		return true;
	}
	case EWork::Permits: ExpirePermits(C,128); return C.Error.IsEmpty();
	}
	return true;
}

// One piece that cannot be settled waits longer each time. The others go on, and the host reads the reason.
static void SetAside(FContext& C, const FWork& W, const FString& Reason)
{
	const bool bOwn = W.Kind == EWork::Hold || W.Kind == EWork::Leave, bEntry = bOwn || W.Kind == EWork::Owed;
	const TCHAR* Family = bEntry ? TEXT("entries") : TEXT("sources");
	if (W.Kind == EWork::Permits || !Find(*C.Root,Family,W.Key)) return;
	auto& Known = Edit(C,Family,W.Key);
	// An owed reward looks at its own debt.
	auto& Row = bOwn ? Known : bEntry ? Ensure(Known,TEXT("owed")) : Ensure(Ensure(Known,TEXT("waits")),WaitOf(W.Kind));
	const int64 Tries = Int(Row,TEXT("tries"))+1;
	Row.SetNumberField(TEXT("tries"),Tries);
	Row.SetNumberField(TEXT("retry_at"),Later(C.Now,Tries));
	Row.SetStringField(bEntry ? TEXT("reason") : TEXT("stuck"),Reason);
	Stuck(C,bEntry ? TEXT("entry") : TEXT("source"),W.Key,Reason,Tries);
}
static void Freed(FContext& C, const FWork& W)
{
	if (W.Kind == EWork::Permits || W.Kind == EWork::Owed) return;
	const bool bOwn = W.Kind == EWork::Hold || W.Kind == EWork::Leave;
	const auto* Row = Find(*C.Root,bOwn ? TEXT("entries") : TEXT("sources"),W.Key);
	if (Row && bOwn && Row->HasField(TEXT("retry_at"))) for (const TCHAR* K : {TEXT("tries"),TEXT("retry_at"),TEXT("reason")}) Edit(C,TEXT("entries"),W.Key).RemoveField(K);
	const auto* Waits = Row && !bOwn ? Obj(*Row,TEXT("waits")) : nullptr;
	if (!Waits || !Waits->HasField(WaitOf(W.Kind))) return;
	auto& Free = Edit(C,TEXT("sources"),W.Key);
	auto& Left = Ensure(Free,TEXT("waits"));
	Left.RemoveField(WaitOf(W.Kind));
	if (Left.Values.IsEmpty()) Free.RemoveField(TEXT("waits"));
}

/** Whether a source counts something that this transaction has just reported. */
static bool IsHeard(const FContext& C)
{
	if (C.Events.Num())
		for (const auto& Pair : Bank(*C.Root,TEXT("sources")).Values)
			if (const auto* S = AsRow(Pair.Value); S && S->HasField(TEXT("cursor")) && Is(*S,TEXT("open")))
				for (const auto& V : C.Events) if (Selects(DefinitionOf(*S),*V->AsObject())) return true;
	return false;
}

static bool Tick(FContext& C, const FRow& A)
{
	const int64 Limit = Positive(A,TEXT("limit"),16,128);
	if (!HostOnly(C)) return false;
	if (!Limit) return C.Fail(TEXT("invalid_limit"));
	TArray<FWork> Due;
	auto Take = [&](FWork W){ if (W.At <= C.Now) Due.Add(MoveTemp(W)); };
	CollectReaders(*C.Root,C.Now,Take);
	CollectRows(*C.Root,C.Now,Take);
	Due.Sort([](const FWork& L, const FWork& R)
	{
		if (L.At != R.At) return L.At < R.At;
		// At one tick what ends comes before what begins, so freed places can be used at once.
		static const int32 Rank[] = {5,6,7,8,0,1,2,9,4,3};
		if (L.Kind != R.Kind) return Rank[int32(L.Kind)] < Rank[int32(R.Kind)];
		return L.Key != R.Key ? L.Key.Compare(R.Key,ESearchCase::CaseSensitive) < 0 : L.Fire.Compare(R.Fire,ESearchCase::CaseSensitive) < 0;
	});
	// The alarm asks for a single piece after the database has refused a larger page. If the first one is too large by
	// itself, the others get their turns past it.
	if (const int64 Turn = Int(A,TEXT("turn")); Turn > 0 && Due.Num() > 1) Due.Swap(0,int32(Turn % Due.Num()));
	int32 Done = 0, Failed = 0;
	bool bMore = Due.Num() > Limit;
	for (int32 I=0; I<Due.Num() && I<Limit; ++I)
	{
		if (C.Events.Num() >= 192) { bMore = true; break; }
		FString Refusal;
		bool bRefused = false;
		const bool bAlone = !Done && !Failed;
		if (C.Attempt([&]{ return Settle(C,Due[I],bAlone,bRefused); },Refusal))
		{
			Freed(C,Due[I]);
			++(bRefused ? Failed : Done);
			continue;
		}
		// Too much for this transaction: leave it to the next one. If it was alone, it does not fit at all.
		if (IsNotNow(Refusal,bAlone)) { bMore = true; break; }
		SetAside(C,Due[I],Refusal);
		++Failed;
	}
	// What has been settled may have made something else due. The events of this tick are read by the next one.
	int64 Next = NextWake(*C.Root,C.Now);
	if (IsHeard(C)) Next = Next < 0 ? C.Now : FMath::Min(Next,C.Now);
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("count"),Done);
	C.Output->SetNumberField(TEXT("stuck"),Failed);
	C.Output->SetBoolField(TEXT("more"),bMore || (Next >= 0 && Next <= C.Now));
	C.Output->SetNumberField(TEXT("next"),Next);
	return C.Error.IsEmpty();
}

/** Before anyone plays: charges and places agree with the entries, sources of the last session end or wait for their
 * host, and a delivery that was under way asks for a lookup. */
static void Open(FContext& C, int64& Budget, bool& bMore)
{
	const FString Session = Opening::Session(C);
	for (const FString& Problem : Repair(C)) Opening::Report(C,TEXT("director/") + Problem,TEXT("repaired"));
	// Other definitions came during play. The bodies still stand, and the host still drives its sources.
	if (!Opening::IsNewHost(C)) return;
	for (const FString& Key : SortedKeys(Bank(*C.Root,TEXT("sources"))))
	{
		const auto* S = Find(*C.Root,TEXT("sources"),Key);
		if (!S || Is(*S,TEXT("closed")) || Str(*S,TEXT("opened")) == Session) continue;
		if (Budget <= 0) { bMore = true; return; }
		--Budget;
		bool bLeft = false;
		int32 Ended = 0;
		FString Refusal;
		const bool bDone = C.Attempt([&]
		{
			const bool bTransient = Str(*Find(*C.Root,TEXT("sources"),Key),TEXT("lifetime")) == TEXT("transient");
			if (bTransient && !Shut(C,Key,true,int32(FMath::Clamp<int64>(Budget,1,32)),bLeft,&Ended)) return false;
			Uncertain(C,Key);
			auto& Row = Edit(C,TEXT("sources"),Key);
			// Whoever drove this source is gone. It counts events, but starts nothing until its host has restored it.
			if (!bTransient && Row.HasField(TEXT("session"))) Row.SetBoolField(TEXT("resting"),true);
			if (Obj(Row,TEXT("decisions")))
			{
				// The ordinal of the timer and the cursor of the reader already prove these.
				auto& Old = Ensure(Row,TEXT("decisions"));
				for (const FString& Name : SortedKeys(Old)) if (Name.StartsWith(TEXT("timer_")) || Name.StartsWith(TEXT("ledger_"))) Old.RemoveField(Name);
				if (Old.Values.IsEmpty()) Row.RemoveField(TEXT("decisions"));
			}
			if (!bLeft) Row.SetStringField(TEXT("opened"),Session);
			return true;
		},Refusal);
		// Every entry of a wave counts, or a dozen waves would make one page too large for the database.
		Budget -= Ended;
		if (bLeft) bMore = true;
		if (bDone) continue;
		Edit(C,TEXT("sources"),Key).SetStringField(TEXT("opened"),Session);
		Opening::Report(C,TEXT("director/sources/") + Key,Refusal);
	}
	// Holds of a lane that only lives in one session belong to actors that are gone.
	const auto& All = Bank(*C.Root,TEXT("permits"));
	const auto* Leases = Obj(All,TEXT("leases"));
	TArray<FString> Gone;
	if (Leases)
		for (const auto& Pair : Leases->Values)
			if (const auto* Costs = Obj(*AsRow(Pair.Value),TEXT("costs")))
				for (const auto& Cost : Costs->Values)
					if (const auto* B = Allocation::BucketOf(All,FString(*Cost.Key)); B && Str(*B,TEXT("lifetime")) == TEXT("transient")) { Gone.Add(FString(*Pair.Key)); break; }
	for (const FString& Key : Gone)
	{
		const auto L = Clone(*Allocation::Lease(Bank(*C.Root,TEXT("permits")),Key));
		Allocation::Release(Edit(C,TEXT("permits")),Key,Str(*L,TEXT("holder")),Int(*L,TEXT("fence")));
	}
}

// Entries first, then what only served them, and a closed source when nothing of it is left.
static void Prune(FContext& C, int64 Before, Retention::FBudget& Budget)
{
	const FString Director(TEXT("director"));
	auto Closed = [&](const FString&, const FRow& Row) { return Retention::Ended(Row,Before); };
	// An earlier release noted no end. Its retired entries are only records.
	Retention::Drop(C,Director,TEXT("entries"),Budget,[&](const FString&, const FRow& E) { return Is(E,TEXT("retired")) && !E.HasField(TEXT("owed")) && (!E.HasField(TEXT("ended")) || Retention::Ended(E,Before,TEXT("ended"))); });
	Retention::Drop(C,Director,TEXT("groups"),Budget,[&](const FString&, const FRow& G)
	{
		if (G.HasField(TEXT("closed_at"))) return Retention::Ended(G,Before);
		for (const auto& Pair : MembersOf(G)->Values) if (Find(*C.Root,TEXT("entries"),FString(*Pair.Key))) return false;
		return !G.HasField(TEXT("at")) || Retention::Ended(G,Before,TEXT("at"));
	});
	Retention::Drop(C,Director,TEXT("rosters"),Budget,[&](const FString& Key, const FRow&) { return !Find(*C.Root,TEXT("groups"),Key); });
	Retention::Drop(C,Director,TEXT("outcomes"),Budget,[&](const FString&, const FRow& O)
	{
		const auto* Answer = Obj(O,TEXT("answer"));
		return O.HasField(TEXT("closed_at")) ? Retention::Ended(O,Before) : !Answer || !Find(*C.Root,TEXT("entries"),Str(*Answer,TEXT("entry")));
	});
	Retention::Drop(C,Director,TEXT("decisions"),Budget,[&](const FString&, const FRow& Row) { return Retention::Ended(Row,Before,TEXT("at")); });
	Retention::Drop(C,Director,TEXT("bindings"),Budget,[&](const FString&, const FRow& B)
	{
		if (B.HasField(TEXT("closed_at"))) return Retention::Ended(B,Before);
		return !Find(*C.Root,TEXT("entries"),Str(B,TEXT("entry")));
	});
	if (Budget.bMore) return;
	TSet<FString> Needed;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
		if (const auto* E = AsRow(Pair.Value)) { Needed.Add(Str(*E,TEXT("source"))); Needed.Add(Str(*E,TEXT("home"))); }
	Retention::Drop(C,Director,TEXT("sources"),Budget,[&](const FString& Key, const FRow& S)
	{
		// A fire that was refused is still owed.
		return Is(S,TEXT("closed")) && !Needed.Contains(Key) && !S.HasField(TEXT("warnings")) && Retention::Ended(S,Before,S.HasField(TEXT("closed_at")) ? TEXT("closed_at") : TEXT("started"));
	});
}

void RegisterUpkeep()
{
	FESGContext::Register(TEXT("director"), TEXT("director_tick"), &ESG::Director::Tick, TEXT("host limit:count? turn:int? > count:int stuck:int more:bool next:int"));
	FESGAlarmSource Due;
	Due.Next = &NextOfAlarm;
	Due.Plan = [](int32 Limit)
	{
		static int32 Turn = 0;
		if (Limit > 1) return FString::Printf(TEXT(R"({"do":"director_tick","limit":%d})"),Limit);
		Turn = (Turn+1) & 0xffff;
		return FString::Printf(TEXT(R"({"do":"director_tick","limit":1,"turn":%d})"),Turn);
	};
	Due.Limit = 32;
	Due.bReadsOthers = true;
	RegisterAlarm(TEXT("director"),Due);
	Opening::Register(TEXT("director"),&Open);
	Retention::Register(TEXT("director"),&Prune);
}
void UnregisterUpkeep()
{
	UnregisterAlarm(TEXT("director"));
	Opening::Unregister(TEXT("director"));
	Retention::Unregister(TEXT("director"));
}
}
