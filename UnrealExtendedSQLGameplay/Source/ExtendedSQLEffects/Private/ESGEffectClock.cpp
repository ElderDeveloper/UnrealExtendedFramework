// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"
#include "Misc/ScopeExit.h"

namespace ESGEffects
{
static constexpr int32 MaxHeldChildren = 64, MaxTurnsAtOnce = 100;
static constexpr int64 UnstableRest = 10000;

/** How long something waits before it is tried again. A calendar moves when the host moves it, so there it is the next tick. */
static int64 Later(const FJsonObject& M, int64 Ms) { return M.HasField(TEXT("clock")) ? 1 : Ms; }

/** Full length of a member. A computed one is pinned on the member. */
int64 LengthOf(const FEffects& E, const FJsonObject& M)
{
	return M.HasField(TEXT("duration")) ? Int(M,TEXT("duration")) : FMath::Max<int64>(0,Millis(E.ProgramOf(M),TEXT("seconds"),TEXT("duration_ms")));
}

bool FEffects::Try(TFunctionRef<bool()> Body, FString& Refusal)
{
	const auto Moves = Moved, Marks = Dirty;
	const auto Batch = Together;
	const auto Due = Agenda;
	const bool bQueue = bQueueMoved, bKeeper = bHolder;
	const int64 First = Earliest;
	if (C.Attempt(Body,Refusal)) return true;
	Moved = Moves;
	Dirty = Marks;
	Together = Batch;
	Agenda = Due;
	bQueueMoved = bQueue;
	bHolder = bKeeper;
	Earliest = First;
	return false;
}

void FEffects::Block(const FString& Handle, int64 At)
{
	if (At < 0 && !Member(Handle)->HasField(TEXT("blocked"))) return;
	Halts += At >= 0;
	Watch(Handle,false);
	auto& M = Edit(Handle);
	if (At >= 0) M.SetNumberField(TEXT("blocked"),At);
	else for (const TCHAR* Field : {TEXT("blocked"),TEXT("capture_retry_at"),TEXT("capture_failures"),TEXT("capture_reason")}) M.RemoveField(Field);
	Watch(Handle,true);
}

/** Set the next tick of a member that goes on: now, or after one whole period. */
void Beat(FJsonObject& M, int64 Now, bool bAtOnce)
{
	M.SetNumberField(TEXT("next"),Now + (bAtOnce ? 0 : Int(M,TEXT("period"))));
	if (!bAtOnce) return;
	// Two effects that wake each other in this way could do so for ever within one moment.
	M.SetNumberField(TEXT("turns"),Int(M,TEXT("turn_at"),-1) == Now ? Int(M,TEXT("turns"))+1 : 1);
	M.SetNumberField(TEXT("turn_at"),Now);
}

/** The beat after this one. There is none behind the end of time, or for a member that has lost its rhythm. */
static void GoOn(FJsonObject& M, int64 At)
{
	const int64 Period = Int(M,TEXT("period"));
	if (Period < 1 || At > LastMillisecond - Period) M.RemoveField(TEXT("next"));
	else M.SetNumberField(TEXT("next"),At + Period);
}

bool FEffects::End(const FString& Handle, int64 Due, EEnd How, const FString& Why)
{
	if (!Member(Handle)) return true;
	// An owner that retires takes its contributions along.
	if (How != EEnd::Retired && !Contribute(Handle,false)) return false;
	const auto Row = Hold(Handle);
	const FString Group = Str(*Row,TEXT("group")), Chain = Str(*Row,TEXT("chain"));
	const bool bShared = Find(TEXT("groups"),Group) != nullptr;
	if (How != EEnd::Moved)
	{
		if (bShared && How != EEnd::Retired && InGroup(Group).Num() > 1 && !Trigger(TEXT("lost"),*Row)) return false;
		if (!Trigger(How == EEnd::Expired ? TEXT("over") : TEXT("removed"),*Hold(Handle)) || !Trigger(TEXT("ended"),*Hold(Handle))) return false;
	}
	const auto Last = Hold(Handle);
	if (How != EEnd::Moved) Event(How == EEnd::Expired ? TEXT("effect_expired") : How == EEnd::Retired ? TEXT("effect_retired") : TEXT("effect_removed"),*Last,Due,Why);
	Event(TEXT("effect_ended"),*Last,Due,Why);
	if (const auto* Controls = Family(TEXT("controls")))
		for (const FString& Key : World::SortedKeys(*Controls))
			if (const auto* Step = Find(TEXT("controls"),Key); Step && Str(*Step,TEXT("handle")) == Handle) { Erase(TEXT("controls"),Key); bQueueMoved = true; }
	Delist(Handle);
	Close(Chain);
	return !bShared || How == EEnd::Retired || Sync(Group);
}

bool FEffects::Expire(const FString& Handle, int64 Due)
{
	const auto Row = Hold(Handle);
	const auto* Policy = StackingOf(ProgramOf(*Row));
	const auto Kind = Policy ? Str(*Policy,TEXT("at_end"),TEXT("all")) : FString(TEXT("all"));
	if (Kind == TEXT("all")) return End(Handle,Due,EEnd::Expired);
	TArray<FString> Batch;
	for (const FString& ID : InGroup(Str(*Row,TEXT("group"))))
	{
		const auto& Other = *Member(ID);
		if (Int(Other,TEXT("end")) == Due && !Other.HasField(TEXT("paused_at")) && !Other.HasField(TEXT("blocked"))) Batch.Add(ID);
	}
	// Whoever is due takes part, even if its group does not know it.
	if (!Batch.Contains(Handle)) Batch.Insert(Handle,0);
	if (Kind == TEXT("one"))
	{
		const int32 First = Str(*Policy,TEXT("leaves_first")) == TEXT("newest") ? Batch.Num()-1 : 0;
		const FString Gone = Batch[First];
		Batch.RemoveAt(First);
		if (!End(Gone,Due,EEnd::Expired)) return false;
	}
	for (const FString& ID : Batch)
	{
		if (!Member(ID)) continue;
		auto& M = Edit(ID);
		const int64 Length = LengthOf(*this,M);
		if (Due > LastMillisecond - FMath::Max(Length,Int(M,TEXT("period")))) return C.Fail(TEXT("clock_overflow"));
		M.SetNumberField(TEXT("end"),Due + Length);
		if (M.HasField(TEXT("next"))) M.SetNumberField(TEXT("next"),Due + Int(M,TEXT("period")));
		M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
		Event(TEXT("effect_renewed"),M,Due);
	}
	return true;
}

// Freeze and suppression are independent. Only the final freeze release
// shifts the clock, even when a connection and a cutscene overlap.
bool FEffects::Pause(const FString& Handle, const FString& Reason, bool bStop, bool bTicks, const FString& Resume, bool bScheduled)
{
	auto& M = Edit(Handle);
	const int64 Now = Time(M);
	const bool bWasHeld = !IsOn(M) || M.HasField(TEXT("suppressed"));
	auto& Freezes = Ensure(M,TEXT("freezes"));
	auto& Silences = Ensure(M,TEXT("silences"));
	if (bStop == (Freezes.HasField(Reason) || Silences.HasField(Reason)))
	{
		if (!bScheduled) return C.Fail(bStop ? TEXT("already_stopped") : TEXT("wrong_reason"));
		Event(TEXT("effect_control_skipped"),M,C.Now,bStop ? TEXT("already_stopped") : TEXT("wrong_reason"));
		return true;
	}
	if (bStop)
	{
		(bTicks ? Silences : Freezes).SetBoolField(Reason,true);
		if (bTicks) M.SetBoolField(TEXT("suppressed"),true);
		else if (!M.HasField(TEXT("paused_at"))) M.SetNumberField(TEXT("paused_at"),Now);
	}
	else
	{
		Silences.RemoveField(Reason);
		Freezes.RemoveField(Reason);
		if (Silences.Values.IsEmpty()) M.RemoveField(TEXT("suppressed"));
		if (Freezes.Values.IsEmpty() && M.HasField(TEXT("paused_at")))
		{
			const int64 Gap = Now - Int(M,TEXT("paused_at"));
			if (Gap < 0) return C.Fail(TEXT("stale_clock"));
			for (const TCHAR* Field : {TEXT("next"),TEXT("end"),TEXT("blocked"),TEXT("capture_retry_at"),TEXT("retry_at")})
			{
				// The host is asked again in world time, whatever calendar the effect lives by.
				if (!M.HasField(Field) || (M.HasField(TEXT("clock")) && !FCString::Strcmp(Field,TEXT("capture_retry_at")))) continue;
				if (Gap > LastMillisecond - Int(M,Field)) return C.Fail(TEXT("clock_overflow"));
				M.SetNumberField(Field,Int(M,Field)+Gap);
			}
			M.RemoveField(TEXT("paused_at"));
		}
	}
	M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
	Dirty.Add(Str(M,TEXT("owner")));
	const bool bHeld = !IsOn(M) || M.HasField(TEXT("suppressed"));
	if (bWasHeld == bHeld) return true;
	if (!bHeld && M.HasField(TEXT("period")) && Resume != TEXT("keep"))
	{
		if (Now > LastMillisecond-Int(M,TEXT("period"))) return C.Fail(TEXT("clock_overflow"));
		Block(Handle,-1);
		Beat(M,Now,Resume == TEXT("tick"));
	}
	if (!Trigger(bHeld ? TEXT("held") : TEXT("resumed"),*Member(Handle))) return false;
	Event(bHeld ? TEXT("effect_held") : TEXT("effect_resumed"),*Member(Handle),C.Now);
	return true;
}

bool FEffects::Shelve(const FString& Owner, bool& bChanged)
{
	for (const FString& Handle : Ordered(Owner))
	{
		const auto* Holds = Obj(*Member(Handle),TEXT("freezes"));
		if (Holds && Holds->HasField(TEXT("@set"))) continue;
		if (Yields()) { bMore = true; return true; }
		bChanged = true;
		Watch(Handle,false);
		const bool bDone = Pause(Handle,TEXT("@set"),true,false,TEXT("keep"),false);
		Watch(Handle,true);
		if (!bDone) return false;
		bProgress = true;
	}
	return true;
}

bool FEffects::Control(const FJsonObject& Step)
{
	const FString Handle = Str(Step,TEXT("handle")), Action = Str(Step,TEXT("action"));
	const auto Row = Hold(Handle);
	if (!Row || Int(*Row,TEXT("generation")) != Int(Step,TEXT("generation"))) return true;
	const FString Group = Str(*Row,TEXT("group"));
	if (Action != TEXT("refresh"))
		return Pause(Handle,Str(Step,TEXT("reason")),Action != TEXT("resume"),Action == TEXT("suppress"),Str(Step,TEXT("resume"),TEXT("keep")),true) && Sync(Group);
	const auto* Policy = StackingOf(ProgramOf(*Row));
	for (const FString& ID : SharesClock(Policy) ? InGroup(Group) : TArray<FString>{Handle})
	{
		auto& M = Edit(ID);
		if (!M.HasField(TEXT("end"))) continue;
		const int64 Base = Int(M,TEXT("paused_at"),Time(M)), Length = LengthOf(*this,M);
		if (Base > LastMillisecond - FMath::Max(Length,Int(M,TEXT("period")))) return C.Fail(TEXT("clock_overflow"));
		M.SetNumberField(TEXT("end"),Base+Length);
		if (Policy && Str(*Policy,TEXT("rhythm")) == TEXT("restart") && M.HasField(TEXT("period"))) M.SetNumberField(TEXT("next"),Base+Int(M,TEXT("period")));
		M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
		Event(TEXT("effect_refreshed"),M,C.Now);
	}
	return true;
}

// A new reader is not in the live dependency graph yet. Check all of its
// bindings against the same parked set for direct and deferred admissions.
bool FEffects::ParkedRole(const FJsonObject& Step, const TSet<FString>& Waiting) const
{
	if (Waiting.IsEmpty()) return false;
	for (const TCHAR* Role : {TEXT("owner"),TEXT("origin"),TEXT("source"),TEXT("striker")})
		if (Waiting.Contains(Str(Step,Role))) return true;
	if (const auto* Others = Obj(Step,TEXT("others")))
		for (const auto& Pair : Others->Values) if (Waiting.Contains(Str(*Others,FString(*Pair.Key)))) return true;
	return false;
}

/** Owners that read each other, in either direction. Work on the others cannot touch them. */
TSet<FString> FEffects::Component(const FString& Owner) const
{
	TMultiMap<FString,FString> Links;
	if (const auto* Watches = Family(TEXT("watches")))
		for (const auto& Pair : Watches->Values)
			for (const TCHAR* Part : {TEXT("members"),TEXT("ticks")})
				if (const auto* Readers = Obj(*Pair.Value->AsObject(),Part))
					for (const auto& Reader : Readers->Values)
						if (const auto* M = Member(FString(*Reader.Key)))
							if (const FString Other = Str(*M,TEXT("owner")); Other != FString(*Pair.Key)) { Links.AddUnique(FString(*Pair.Key),Other); Links.AddUnique(Other,FString(*Pair.Key)); }
	// Numbers of one owner can also follow from those of another.
	const auto* Attributes = Obj(*C.Root,TEXT("attributes"));
	if (const auto* Owners = Attributes ? Obj(*Attributes,TEXT("owners")) : nullptr)
		for (const auto& Pair : Owners->Values)
			if (const auto* Roles = Obj(*Pair.Value->AsObject(),TEXT("links")))
				for (const auto& Role : Roles->Values)
				{
					const FString Other = Role.Value->Type == EJson::Object ? Str(*Role.Value->AsObject(),TEXT("owner")) : FString();
					if (!Other.IsEmpty()) { Links.AddUnique(FString(*Pair.Key),Other); Links.AddUnique(Other,FString(*Pair.Key)); }
				}
	TSet<FString> Found{Owner};
	TArray<FString> Front{Owner};
	for (int32 I=0; I<Front.Num(); ++I)
	{
		// The iterator refers to its key, and the list grows meanwhile.
		const FString Name = Front[I];
		for (auto It = Links.CreateConstKeyIterator(Name); It; ++It)
			if (!Found.Contains(It.Value())) { Found.Add(It.Value()); Front.Add(It.Value()); }
	}
	return Found;
}

static bool IsDue(const FJsonObject& M, const FString& Clock, int64 At, bool bEnd)
{
	if (M.HasField(TEXT("paused_at")) || M.HasField(TEXT("blocked")) || Str(M,TEXT("clock")) != Clock) return false;
	return Int(M,!bEnd ? TEXT("next") : M.HasField(TEXT("retry_at")) ? TEXT("retry_at") : TEXT("end"),-1) == At;
}

/** What an instant will write at least, to keep large ones out of a page that is half full. */
FSize FEffects::Estimate(const TSet<FString>& Owners, const FString& Clock, int64 At) const
{
	int32 Events = 0, Records = 0, Drops = 0, People = 0, Values = 0, Sources = 0;
	TArray<FString,TInlineAllocator<8>> Names;
	for (const FString& Owner : Owners)
	{
		const auto* Row = Find(TEXT("owners"),Owner);
		const auto* Members = Row ? Obj(*Row,TEXT("members")) : nullptr;
		if (!Members) continue;
		const int32 Before = Events;
		Names.Reset();
		for (const auto& Pair : Members->Values)
		{
			const auto* M = Member(FString(*Pair.Key));
			if (!M) continue;
			const bool bBeat = IsDue(*M,Clock,At,false), bEnds = IsDue(*M,Clock,At,true);
			if (!bBeat && !bEnds) continue;
			const auto& D = ProgramOf(*M);
			const int32 Told = Arr(D,TEXT("shows")).Num() + Arr(D,TEXT("starts")).Num();
			const FList& Hits = Arr(D,TEXT("on_tick"));
			const FList& Parts = Arr(D,TEXT("while_active"));
			if (bEnds) ++Drops; else ++Records;
			if (bBeat)
			{
				Events += 1 + 2 * Hits.Num() + Told;
				for (const auto& V : Hits) Names.AddUnique(Str(*V->AsObject(),TEXT("attribute")));
			}
			if (bEnds)
			{
				Events += 2 + Told;
				Sources += !Parts.IsEmpty();
				for (const auto& V : Parts) Names.AddUnique(Str(*V->AsObject(),TEXT("attribute")));
			}
		}
		if (Events == Before) continue;
		++Records;
		People += !Names.IsEmpty();
		Values += Names.Num();
	}
	return CostOf(Events,Records,Drops,People,Values,Sources);
}

void FEffects::Stick(const FString& Handle, const FString& Reason, EEnd How, const FString& Why)
{
	// The effect is over, but its value cannot be taken back yet. Try again later, then wait for the host or for a change of the owner.
	Watch(Handle,false);
	auto& M = Edit(Handle);
	auto& Stuck = Ensure(M,TEXT("stuck"));
	const int64 Tries = Int(Stuck,TEXT("tries")) + 1;
	Stuck.SetNumberField(TEXT("tries"),Tries);
	Stuck.SetStringField(TEXT("reason"),Reason);
	if (How != EEnd::Expired) Stuck.SetStringField(TEXT("why"),Why);
	M.SetNumberField(TEXT("retry_at"),Tries <= 8 ? Time(M) + Later(M,1000LL << (Tries-1)) : LastMillisecond);
	Watch(Handle,true);
	if (Tries == 1 || Tries == 9) Event(TEXT("effect_unstable"),M,C.Now,Reason);
}

// One moment of the world for owners that belong together: controls, conditions, endings, ticks, reactions, last
// endings, conditions. When a page is full the place is saved, with the values that were read for the ticks that
// are still to come. So a crowded moment gives the same result as one that fits into a single plan.
bool FEffects::RunInstant(FJsonObject& I, bool bCareful, bool& bStop)
{
	const FString Clock = Str(I,TEXT("clock"));
	const int64 At = Int(I,TEXT("at"));
	const TGuardValue<bool> Isolated(bIsolate,bCareful);
	TSet<FString> Owners;
	for (const auto& V : Arr(I,TEXT("owners"))) Owners.Add(V->AsString());
	int64 Stage = Int(I,TEXT("stage"));
	auto Leave = [&]() { I.SetNumberField(TEXT("stage"),Stage); bStop = true; return true; };
	auto Full = [&]() { return bCareful && bProgress && IsFull(); };
	auto Conditions = [&]() { return Reconcile() && (!Family(TEXT("dirty")) || (bStop = true)); };
	/** Members with work at this moment, in the order of their admission over all owners. */
	auto Members = [&](bool bEnd)
	{
		TArray<TPair<int64,FString>> Found;
		for (const FString& Owner : Owners)
			for (const FString& Handle : Ordered(Owner))
				if (const auto* M = Member(Handle); M && IsDue(*M,Clock,At,bEnd)) Found.Emplace(Int(*M,TEXT("sequence")),Handle);
		Found.Sort([](const auto& L, const auto& R) { return L.Key < R.Key; });
		return Found;
	};
	auto Endings = [&](bool bLast)
	{
		for (const auto& Entry : Members(true))
		{
			const FString& Handle = Entry.Value;
			const auto* M = Member(Handle);
			if (!M || !IsDue(*M,Clock,At,true) || (!bLast && Str(ProgramOf(*M),TEXT("final_tick")) == TEXT("tick_first"))) continue;
			// Whoever was taken away and could not leave then is still removed, and does not run out.
			const auto* Stuck = M->HasField(TEXT("retry_at")) ? Obj(*M,TEXT("stuck")) : nullptr;
			const bool bAgain = M->HasField(TEXT("retry_at"));
			const EEnd How = Stuck && Stuck->HasField(TEXT("why")) ? EEnd::Removed : EEnd::Expired;
			const FString Cause_ = Stuck ? Str(*Stuck,TEXT("why")) : FString();
			if (Full()) return Leave();
			if (!Piece(bCareful,bStop,[&] { return bAgain ? End(Handle,At,How,Cause_) : Expire(Handle,At); },[&](const FString& Why) { Stick(Handle,Why,How,Cause_); }))
				return bStop ? Leave() : false;
		}
		return true;
	};
	for (; Stage < 8; ++Stage)
	{
		if (Stage == 0)
		{
			for (;;)
			{
				FString Next;
				int64 Order = MAX_int64;
				if (const auto* Controls = Family(TEXT("controls")))
					for (const auto& Pair : Controls->Values)
						if (const auto& Step = *Pair.Value->AsObject(); Int(Step,TEXT("due")) == At && Str(Step,TEXT("clock")) == Clock && Owners.Contains(Str(Step,TEXT("owner"))) && Int(Step,TEXT("order")) < Order)
						{
							Order = Int(Step,TEXT("order"));
							Next = Pair.Key;
						}
				if (Next.IsEmpty()) break;
				if (Full()) return Leave();
				const auto* Planned = Find(TEXT("controls"),Next);
				const auto Step = Planned ? Clone(*Planned) : MakeShared<FJsonObject>();
				if (!Piece(bCareful,bStop,[&] { return Control(*Step); },[&](const FString& Why)
				{
					if (const auto* M = Member(Str(*Step,TEXT("handle")))) Event(TEXT("effect_control_skipped"),*M,C.Now,Why);
				})) return bStop ? Leave() : false;
				Erase(TEXT("controls"),Next);
				bQueueMoved = true;
			}
		}
		else if (Stage == 1 || Stage == 3 || Stage == 7)
		{
			if (!Conditions()) return false;
			if (bStop) return Leave();
		}
		else if (Stage == 2 || Stage == 6)
		{
			if (!Endings(Stage == 6)) return false;
			if (bStop) return true;
		}
		else if (Stage == 4)
		{
			// All inputs at this instant are captured against the same post-expiry state.
			struct FExecution { FString Handle; FList Hits; };
			TArray<FExecution> Executions;
			bool bParks = false;
			Reckon();
			TSet<FString> Waiting = Parked();
			for (const auto& Entry : Members(false))
			{
				const auto Row = Hold(Entry.Value);
				if (Waiting.Contains(Str(*Row,TEXT("owner")))) continue;
				FExecution Next{Entry.Value,{}};
				if (Row->HasField(TEXT("hits"))) Next.Hits = Arr(*Row,TEXT("hits"));
				else if (Strikes(*Row) && !Capture(*Row,TEXT("on_tick"),Next.Hits))
				{
					Block(Entry.Value,At);
					Event(TEXT("effect_waiting"),*Member(Entry.Value),At,LackOf);
					bParks = true;
					continue;
				}
				Executions.Add(MoveTemp(Next));
			}
			// A later member can park a provider already read by an earlier member at this same instant.
			// Publish none of those captures.
			if (bParks) { Reckon(); Waiting = Parked(); }
			for (int32 Index=0; Index<Executions.Num(); ++Index)
			{
				const auto& Turn = Executions[Index];
				const auto Row = Hold(Turn.Handle);
				if (!Row || Waiting.Contains(Str(*Row,TEXT("owner")))) continue;
				bool bFull = Full();
				if (!bFull) Piece(bCareful,bFull,[&]
				{
					auto& M = Edit(Turn.Handle);
					// The hits see the member as it was before them. Its clock moves on first.
					const auto Shown = MakeShared<FJsonObject>(M);
					for (const TCHAR* Field : {TEXT("tick_calculated"),TEXT("capture_failures"),TEXT("capture_reason"),TEXT("hits")}) M.RemoveField(Field);
					M.SetNumberField(TEXT("ordinal"),Int(M,TEXT("ordinal"))+1);
					GoOn(M,At);
					if (!Strikes(*Shown)) { Event(TEXT("effect_tick_skipped"),*Shown,At); return true; }
					Event(TEXT("effect_tick"),*Shown,At);
					if (Arr(ProgramOf(*Shown),TEXT("starts")).ContainsByPredicate([](const auto& V) { return Str(*V->AsObject(),TEXT("on")) == TEXT("ticked"); }))
					{
						auto Struck = Arr(I,TEXT("struck"));
						Struck.Add(MakeShared<FJsonValueString>(Turn.Handle));
						I.SetArrayField(TEXT("struck"),Struck);
					}
					return Execute(*Shown,Turn.Hits,true);
				},[&](const FString& Why)
				{
					// One execution that no plan can hold. It is consumed, or the clock would never pass it.
					auto& M = Edit(Turn.Handle);
					for (const TCHAR* Field : {TEXT("tick_calculated"),TEXT("hits")}) M.RemoveField(Field);
					M.SetNumberField(TEXT("ordinal"),Int(M,TEXT("ordinal"))+1);
					GoOn(M,At);
					Event(TEXT("effect_unstable"),M,At,Why);
				});
				if (!C.Error.IsEmpty()) return false;
				if (!bFull) continue;
				// Keep what the others have read. Nothing may change their part of this moment any more.
				for (int32 Rest=Index; Rest<Executions.Num(); ++Rest)
					if (const auto* M = Member(Executions[Rest].Handle); M && !Waiting.Contains(Str(*M,TEXT("owner")))) Edit(Executions[Rest].Handle).SetArrayField(TEXT("hits"),Executions[Rest].Hits);
				return Leave();
			}
		}
		else if (Stage == 5)
		{
			// Reactions decide after all hits of the moment have landed, as they do for an immediate hit.
			while (!Arr(I,TEXT("struck")).IsEmpty())
			{
				auto Struck = Arr(I,TEXT("struck"));
				if (Full()) return Leave();
				const FString Handle = Struck[0]->AsString();
				if (const auto Row = Hold(Handle))
				{
					auto View = MakeShared<FJsonObject>(*Row);
					View->SetNumberField(TEXT("ordinal"),Int(*Row,TEXT("ordinal"))-1);
					if (!Piece(bCareful,bStop,[&] { return Trigger(TEXT("ticked"),*View); },[&](const FString& Why) { Event(TEXT("effect_unstable"),*View,At,Why); })) return bStop ? Leave() : false;
				}
				Struck.RemoveAt(0);
				I.SetArrayField(TEXT("struck"),Struck);
			}
		}
	}
	return true;
}

bool FEffects::Rest(const FString& Handle)
{
	const auto Row = Hold(Handle);
	const int64 Rests = Int(*Row,TEXT("rests")) + 1;
	auto& M = Edit(Handle);
	M.SetNumberField(TEXT("rests"),Rests);
	M.RemoveField(TEXT("turns"));
	M.RemoveField(TEXT("turn_at"));
	if (!Pause(Handle,TEXT("@unstable"),true,false,TEXT("keep"),true)) return false;
	if (Rests > 3) return Sync(Str(*Member(Handle),TEXT("group")));
	const int64 Order = Following(TEXT("control_sequence"));
	Head().SetNumberField(TEXT("control_sequence"),Order);
	auto& Step = Ensure(Table(TEXT("controls")),LexToString(Order));
	Step.SetNumberField(TEXT("order"),Order);
	Step.SetStringField(TEXT("handle"),Handle);
	Step.SetStringField(TEXT("owner"),Str(*Row,TEXT("owner")));
	Step.SetNumberField(TEXT("generation"),Int(*Row,TEXT("generation")));
	Step.SetStringField(TEXT("action"),TEXT("resume"));
	Step.SetStringField(TEXT("reason"),TEXT("@unstable"));
	Step.SetStringField(TEXT("resume"),TEXT("restart"));
	Step.SetNumberField(TEXT("due"),Time(*Row) + Later(*Row,UnstableRest));
	if (Row->HasField(TEXT("clock"))) Step.SetField(TEXT("clock"),Row->TryGetField(TEXT("clock")));
	bQueueMoved = true;
	return Sync(Str(*Member(Handle),TEXT("group")));
}

/** Put a member that never comes to rest within one moment aside. */
static bool Calm(FEffects& E, const FString& Handle)
{
	const auto Row = E.Hold(Handle);
	if (!Row || Int(*Row,TEXT("turns")) <= MaxTurnsAtOnce || Int(*Row,TEXT("turn_at")) != E.Time(*Row)) return true;
	// Name what it reads, so that somebody can find the loop.
	TMap<FString,TSet<FString>> Living;
	TSet<FString> Striking;
	E.Reads(*Row,Living,Striking);
	TArray<FString> Places;
	for (const auto& Pair : Living) for (const FString& Name : Pair.Value) Places.Add(Pair.Key + TEXT("/") + Name);
	Places.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	FList Path;
	for (const FString& Place : Places) Path.Add(MakeShared<FJsonValueString>(Place));
	E.Event(TEXT("effect_unstable"),*Row,E.C.Now,TEXT("oscillation"),Path);
	return E.Rest(Handle);
}

// Settle everything that is due on one clock, in the order of its time. A long frame gives the same result as
// many short ones. An owner that waits for an input keeps its place and stops nobody who does not read it.
bool FEffects::Tick(const FString& Clock, int64 Through, int32& Turns, int32 Limit)
{
	const bool bWorld = Clock.IsEmpty();
	// One look at all owners. After that only those that moved can become due again.
	Agenda.Reset();
	AgendaClock = Clock;
	AgendaEnd = Through;
	bAgenda = true;
	ON_SCOPE_EXIT { bAgenda = false; };
	Reckon();
	if (const auto* All = Family(TEXT("owners")))
		EachTimes(*All,[&](const FString& Owner, const FJsonObject& Row, const FTimes& Times)
		{
			const auto* Clocks = !bWorld && Times.bClocks ? Obj(Row,TEXT("clocks")) : nullptr;
			if (const int64 Due = bWorld ? Times.Due : Clocks ? Int(*Clocks,Clock,MAX_int64) : MAX_int64; Due <= Through && Due != MAX_int64) Agenda.Add(Owner,Due);
		});
	auto Rest = [&](const TArray<FString>& Names)
	{
		for (const FString& Name : Names)
			for (const FString& Handle : Ordered(Name))
				if (const auto* M = Member(Handle); M && M->HasField(TEXT("turns")) && !Calm(*this,Handle)) return false;
		return true;
	};
	for (;;)
	{
		Reckon();
		const TSet<FString> Waiting = Parked();
		// Ask the host again for an input that it could not give before.
		TArray<FString> Sorted = Waiting.Array();
		Sorted.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		for (const FString& Owner : Sorted)
			if (const auto* Row = Find(TEXT("owners"),Owner); Row && Int(*Row,TEXT("asks"),MAX_int64) <= C.Now)
				for (const FString& Handle : Ordered(Owner))
					if (const auto* M = Member(Handle); M && M->HasField(TEXT("blocked")) && !M->HasField(TEXT("paused_at")) && Int(*M,TEXT("capture_retry_at"),MAX_int64) <= C.Now)
					{
						Edit(Handle).RemoveField(TEXT("capture_retry_at"));
						Event(TEXT("effect_capture_due"),*Member(Handle),Int(*Member(Handle),TEXT("blocked")));
					}
		Reckon();
		int64 First = MAX_int64;
		for (const auto& Pair : Agenda) if (Pair.Value < First && !Waiting.Contains(Pair.Key)) First = Pair.Value;
		if (const auto* Controls = Family(TEXT("controls")))
			for (const auto& Pair : Controls->Values)
				if (const auto& Step = *Pair.Value->AsObject(); Str(Step,TEXT("clock")) == Clock && !Waiting.Contains(Str(Step,TEXT("owner")))) First = FMath::Min(First,Int(Step,TEXT("due")));
		FString Child;
		int64 ChildDue = MAX_int64, ChildOrder = MAX_int64;
		if (const auto* Queue = bWorld && !bNoChildren ? Family(TEXT("queue")) : nullptr)
			for (const auto& Pair : Queue->Values)
			{
				const auto& Job = *Pair.Value->AsObject();
				const int64 Due = Int(Job,TEXT("due"),MAX_int64), Order = Int(Job,TEXT("sequence"));
				if (Due > Through || Due > ChildDue || (Due == ChildDue && Order > ChildOrder) || (bAdmitting && Str(Job,TEXT("request")) == C.Request && !C.Request.IsEmpty()) ||
					!Obj(Job,TEXT("step")) || ParkedRole(*Obj(Job,TEXT("step")),Waiting)) continue;
				Child = Pair.Key;
				ChildDue = Due;
				ChildOrder = Order;
			}
		const int64 At = FMath::Min(First,ChildDue);
		if (At > Through) return true;
		if (Turns >= Limit || (Turns && IsFull())) { bMore = true; return true; }
		++Turns;
		const int32 Done = Pieces, Parks = Halts;
		TGuardValue<int64> Logical(C.Now,bWorld ? At : C.Now);
		if (!bWorld) Ticks.Add(Clock,At);
		if (First > At)
		{
			// Children of this moment follow after everything else that it brings.
			if (!Deliver(Child,false)) return false;
			if (bMore) return true;
			if (!Reconcile()) return false;
			if (Family(TEXT("dirty"))) { bMore = true; return true; }
			continue;
		}
		TArray<FString> Due;
		bool bPlanned = false;
		for (const auto& Pair : Agenda) if (Pair.Value == At && !Waiting.Contains(Pair.Key)) Due.Add(Pair.Key);
		if (const auto* Controls = Family(TEXT("controls")))
			for (const auto& Pair : Controls->Values)
				if (const auto& Step = *Pair.Value->AsObject(); Str(Step,TEXT("clock")) == Clock && Int(Step,TEXT("due")) == At && !Waiting.Contains(Str(Step,TEXT("owner"))))
				{
					Due.AddUnique(Str(Step,TEXT("owner")));
					bPlanned = true;
				}
		Due.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		bool bShelved = false;
		for (const FString& Owner : Due)
			if (const auto* Life = Target(Owner); Life && Life->HasField(TEXT("quarantine")) && !Shelve(Owner,bShelved)) return false;
		if (bMore) return true;
		if (bShelved) continue;
		TSet<FString> Part(Due);
		const bool bCareful = Int(Rows(),TEXT("careful"),-1) == At && Str(Rows(),TEXT("careful_clock")) == Clock;
		FSize Size = Estimate(Part,Clock,At);
		if (Due.Num() > 1 && (bCareful || !Size.Fits(Room())))
		{
			const auto Linked = Component(Due[0]);
			for (auto It = Part.CreateIterator(); It; ++It) if (!Linked.Contains(*It)) It.RemoveCurrent();
			Size = Estimate(Part,Clock,At);
		}
		if (!Size.Events && !bPlanned)
		{
			// The row of the owner names a moment that none of its effects knows. Without a look it would come for ever.
			for (const FString& Owner : Part) Moved.Add(Owner);
			bTorn = true;
			continue;
		}
		// A new page has more room than what is left of this one.
		if (bProgress && !Size.Fits(Room()) && Size.Fits(PageSize())) { bMore = true; return true; }
		TArray<FString> Names = Part.Array();
		Names.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		FList Owners;
		for (const FString& Name : Names) Owners.Add(MakeShared<FJsonValueString>(Name));
		auto Instant = MakeShared<FJsonObject>();
		Instant->SetNumberField(TEXT("at"),At);
		Instant->SetNumberField(TEXT("stage"),0);
		if (!bWorld) Instant->SetStringField(TEXT("clock"),Clock);
		Instant->SetArrayField(TEXT("owners"),Owners);
		bool bStop = false;
		if (!bCareful && Size.Fits(Room()))
		{
			// Nearly always everything succeeds. Only a refusal costs a second look at each piece.
			FString Refusal;
			if (Try([&] { return RunInstant(*Instant,false,bStop) && !bStop && (!IsOver() || C.Fail(TEXT("plan_too_large"))); },Refusal))
			{
				if (Pieces == Done && Halts > Parks) --Turns; else bProgress = true;
				if (!Rest(Names)) return false;
				continue;
			}
			Head().SetNumberField(TEXT("careful"),At);
			if (bWorld) Head().RemoveField(TEXT("careful_clock")); else Head().SetStringField(TEXT("careful_clock"),Clock);
			if (Calls > 48 || !bFresh) { bMore = true; return true; }
			Instant->SetNumberField(TEXT("stage"),0);
			Instant->RemoveField(TEXT("struck"));
			bStop = false;
		}
		else if (!bCareful)
		{
			Head().SetNumberField(TEXT("careful"),At);
			if (bWorld) Head().RemoveField(TEXT("careful_clock")); else Head().SetStringField(TEXT("careful_clock"),Clock);
		}
		if (!RunInstant(*Instant,true,bStop)) return false;
		if (bStop)
		{
			Table(TEXT("instant")).SetObjectField(TEXT("now"),Instant);
			bQueueMoved = bMore = true;
			return true;
		}
		if (Pieces == Done && Halts > Parks) --Turns; else bProgress = true;
		if (!Rest(Names)) return false;
	}
}

bool FEffects::Advance(int32 Limit, bool bAdmission, bool bWake)
{
	bMore = false;
	const TGuardValue<bool> Admitting(bAdmitting,bAdmission), Clocked(bClock,true);
	// The alarm halves its limit after a page that the database has refused. The last steps also make the page smaller.
	const TGuardValue<int32> Sized(PageShare,bWake ? FMath::Clamp(Limit * 4,4,32) : 32);
	bFresh = !bAdmission && C.IsFresh();
	int32 Turns = 0;
	auto Finish = [&](bool bOk) { Ticks.Reset(); if (bOk) Index(); if (bMore) C.Output->SetBoolField(TEXT("more"),true); return bOk; };
	// Finish a moment that filled an earlier page before anything else happens.
	if (const auto* Saved = Find(TEXT("instant"),TEXT("now")))
	{
		auto Instant = Clone(*Saved);
		const FString Clock = Str(*Instant,TEXT("clock"));
		TGuardValue<int64> Logical(C.Now,Clock.IsEmpty() ? Int(*Instant,TEXT("at")) : C.Now);
		if (!Clock.IsEmpty()) Ticks.Add(Clock,Int(*Instant,TEXT("at")));
		bool bStop = false;
		++Turns;
		if (!RunInstant(*Instant,true,bStop)) return Finish(false);
		bQueueMoved = true;
		if (bStop)
		{
			Table(TEXT("instant")).SetObjectField(TEXT("now"),Instant);
			bMore = true;
			return Finish(true);
		}
		Erase(TEXT("instant"),TEXT("now"));
	}
	if (!Resume()) return Finish(false);
	if (bMore) return Finish(true);
	const auto Ready = [&]() { return Moved.Num() || bQueueMoved || (Int(Rows(),TEXT("wake_at"),0) >= 0 && Int(Rows(),TEXT("wake_at"),0) <= C.Now); };
	if (Ready() && !Tick(FString(),C.Now,Turns,Limit)) return Finish(false);
	if (!bMore && (Family(TEXT("clocks")) || Moved.Num()))
	{
		Index();
		TArray<FString> Clocks;
		if (const auto* Heads = Family(TEXT("clocks")))
			for (const FString& Clock : World::SortedKeys(*Heads)) if (Int(*Heads,Clock,MAX_int64) <= Time(Clock)) Clocks.Add(Clock);
		for (const FString& Clock : Clocks)
		{
			const int64 Through = Time(Clock);
			if (!Tick(Clock,Through,Turns,Limit)) return Finish(false);
			Ticks.Remove(Clock);
			if (bMore) break;
		}
		// What a calendar started belongs to the present moment of the world.
		if (!bMore && !Clocks.IsEmpty() && !Tick(FString(),C.Now,Turns,Limit)) return Finish(false);
	}
	// Lists of grants that did not fit into the plan of their source. A command does not wait for them.
	if (!bMore && !bAdmission)
		if (const auto* Sets = Family(TEXT("sets")))
			for (const FString& Key : World::SortedKeys(*Sets))
			{
				if (const auto* Set = Find(TEXT("sets"),Key); !Set || !Set->HasField(TEXT("pending"))) continue;
				int32 Budget = FMath::Min(24,Limit);
				const bool bServed = !Yields() && ServeSet(*this,Key,Budget);
				if (!C.Error.IsEmpty() || !Reconcile()) return Finish(false);
				if (bServed) continue;
				bMore = true;
				if (Yields()) break;
			}
	// The luggage of somebody who has a body now, as far as it did not fit into the plan that made it.
	if (!bMore && !bAdmission && Family(TEXT("arrivals")))
		for (const FString& Owner : World::SortedKeys(*Family(TEXT("arrivals"))))
		{
			if (const auto* Row = Find(TEXT("arrivals"),Owner); !Row || !Row->HasField(TEXT("pending"))) continue;
			if (Yields()) { bMore = true; break; }
			if (!Unload(Owner) || !Reconcile()) return Finish(false);
			if (const auto* Row = Find(TEXT("arrivals"),Owner); Row && Row->HasField(TEXT("pending"))) { bMore = true; break; }
		}
	if (!bMore && Rows().HasField(TEXT("careful"))) { Head().RemoveField(TEXT("careful")); Head().RemoveField(TEXT("careful_clock")); }
	return Finish(true);
}

bool FEffects::Wait() { return C.Fail(C.ExtraWrites ? TEXT("alarm_first") : TEXT("pending_ticks")); }

bool FEffects::Barrier(const FJsonObject* Admission, const FJsonObject* Action)
{
	const bool bDurable = C.ExtraWrites != nullptr;
	if (!Convert()) return Wait();
	if (!Advance(64,true)) return false;
	if (bMore) return Wait();
	C.Output->RemoveField(TEXT("more"));
	Cause = Occasion();
	if (Admission && bDurable && Int(Rows(),TEXT("waiting")))
	{
		const auto Waiting = Parked();
		if (ParkedRole(*Admission,Waiting)) return C.Fail(TEXT("alarm_first"));
		if (Action)
			for (const auto& Step : Arr(*Action,TEXT("effects")))
				if (Step->Type == EJson::Object && ParkedRole(*Step->AsObject(),Waiting)) return C.Fail(TEXT("alarm_first"));
	}
	return true;
}

static FRow ChildNotice(const FString& Key, const FJsonObject& Job)
{
	auto Notice = MakeShared<FJsonObject>();
	Notice->SetStringField(TEXT("child"),Key);
	Quote(*Notice,Job,{TEXT("effect"),TEXT("parent"),TEXT("moment"),TEXT("status"),TEXT("reason")},{TEXT("ordinal"),TEXT("depth"),TEXT("generation"),TEXT("created"),TEXT("completed")});
	if (const auto* Step = Obj(Job,TEXT("step"))) Quote(*Notice,*Step,{TEXT("owner"),TEXT("origin")},{});
	Notice->SetNumberField(TEXT("attempts"),Int(Job,TEXT("attempts")));
	if (Str(Job,TEXT("status")) == TEXT("retrying")) Notice->SetNumberField(TEXT("retry_at"),Int(Job,TEXT("due")));
	return Notice;
}

// Children that wait for the host may not fill the world. The oldest goes first.
static void KeepHeld(FEffects& E)
{
	TArray<TPair<int64,FString>> Held;
	for (const auto& Pair : E.Family(TEXT("queue"))->Values)
		if (const auto* Job_ = E.Find(TEXT("queue"),FString(*Pair.Key)); Job_ && !Job_->HasField(TEXT("due"))) Held.Emplace(Int(*Job_,TEXT("sequence")),FString(*Pair.Key));
	Held.Sort([](const auto& L, const auto& R) { return L.Key < R.Key; });
	for (int32 I=0; I + MaxHeldChildren < Held.Num(); ++I)
	{
		auto Job = Clone(*E.Find(TEXT("queue"),Held[I].Value));
		Job->SetStringField(TEXT("status"),TEXT("discarded"));
		Job->SetStringField(TEXT("reason"),TEXT("held_limit"));
		E.Erase(TEXT("queue"),Held[I].Value);
		E.Close(Str(*Job,TEXT("chain")));
		E.C.EmitOwned(TEXT("effect_child_discarded"),ChildNotice(Held[I].Value,*Job));
	}
}

// Apply and consume together. A refusal undoes the application alone and stays with the job.
bool FEffects::Deliver(const FString& Key, bool bByHand)
{
	const auto Job = Clone(*Find(TEXT("queue"),Key));
	const auto* Step = Obj(*Job,TEXT("step"));
	const FString Root = Str(*Job,TEXT("chain"));
	const int64 Attempts = Int(*Job,TEXT("attempts")) + 1;
	FString Refusal;
	TSharedPtr<FJsonObject> Began;
	bJoined = false;
	const bool bBlocked = Bool(*Job,TEXT("missing_inputs")) || !Step->HasField(TEXT("level"));
	if (bBlocked) Refusal = TEXT("missing_child_input");
	else if (Int(Rows(),TEXT("waiting")) && ParkedRole(*Step,Parked())) Refusal = TEXT("pending_capture");
	const bool bApplied = Refusal.IsEmpty() && Try([&]
	{
		FAdmission How;
		How.Origin = &*Job;
		How.bChild = How.bQueued = true;
		TGuardValue<FString> By(Supplier,TEXT("effects"));
		TGuardValue<FCause> Occurrence(Cause,FCause{Root,Int(*Job,TEXT("depth"))});
		if (!Apply(*Step,How)) return false;
		Began = C.Output;
		return true;
	},Refusal);
	bQueueMoved = true;
	if (!bApplied && IsCapacity(Refusal) && !bByHand)
	{
		if (bProgress || !bFresh) { bMore = true; return true; }
		Refusal = TEXT("indivisible_child");
	}
	else if (!bApplied && IsCapacity(Refusal)) return C.Fail(Refusal);
	bProgress = true;
	Job->SetNumberField(TEXT("attempts"),Attempts);
	Job->RemoveField(TEXT("due"));
	Job->RemoveField(TEXT("reason"));
	if (bApplied)
	{
		Erase(TEXT("queue"),Key);
		if (!bJoined) Close(Root);
		Job->SetStringField(TEXT("status"),TEXT("delivered"));
		Job->SetNumberField(TEXT("completed"),C.Now);
		C.Output = ChildNotice(Key,*Job);
		C.Emit(TEXT("effect_child_delivered"),*C.Output);
		// The host that has delivered it by hand also learns how the effect began.
		if (bByHand && Began) for (const auto& Pair : Began->Values) if (!C.Output->HasField(Pair.Key)) C.Output->SetField(Pair.Key,Pair.Value);
		return true;
	}
	Job->SetStringField(TEXT("reason"),Refusal);
	// Something that is only absent can come back. Anything else is a decision and stays one.
	const bool bPassing = Listed(TEXT("missing_number missing_child_input missing_target owner_away pending_capture missing_child"),Refusal) && !Bool(*Job,TEXT("once"));
	const int64 Delay = 100LL << FMath::Min<int64>(Attempts-1,20);
	bool bKeep = true;
	if (bPassing && Attempts < 4 && C.Now <= LastMillisecond-Delay)
	{
		Job->SetStringField(TEXT("status"),TEXT("retrying"));
		Job->SetNumberField(TEXT("due"),C.Now+Delay);
	}
	else
	{
		Job->SetStringField(TEXT("status"),bPassing && Attempts == 4 ? TEXT("exhausted") : TEXT("failed"));
		Job->SetNumberField(TEXT("closed_at"),C.Now);
		// Only an input that the host can still supply is worth a row. A denial never changes.
		bKeep = bPassing || bByHand;
	}
	C.Output = ChildNotice(Key,*Job);
	C.Emit(TEXT("effect_child_") + Str(*Job,TEXT("status")),*C.Output);
	if (Str(*Job,TEXT("status")) == TEXT("failed")) C.Emit(TEXT("effect_refused"),*C.Output);
	if (bKeep)
	{
		Table(TEXT("queue")).SetObjectField(Key,Job);
		KeepHeld(*this);
	}
	else
	{
		Erase(TEXT("queue"),Key);
		Close(Root);
	}
	return true;
}

// A later provider can fill a gap but cannot replace an already observed value.
static bool CompleteChild(FESGContext& C, FJsonObject& Job, const FJsonObject& A)
{
	auto& Step = Ensure(Job,TEXT("step"));
	if (A.HasField(TEXT("inputs")))
	{
		const auto* Inputs = Obj(A,TEXT("inputs"));
		if (!Inputs || Inputs->Values.Num() > 64) return C.Fail(TEXT("invalid_capture"));
		auto& Captured = Ensure(Step,TEXT("inputs"));
		for (const auto& Pair : Inputs->Values)
		{
			if (!Id(FString(*Pair.Key)) || Pair.Value->Type != EJson::Number || !FMath::IsFinite(Pair.Value->AsNumber()) ||
				(Captured.HasField(FString(*Pair.Key)) && Num(Captured,FString(*Pair.Key)) != Pair.Value->AsNumber())) return C.Fail(TEXT("invalid_capture"));
			Captured.SetField(Pair.Key,Pair.Value);
		}
		for (const auto& Name : Arr(Job,TEXT("missing"))) if (!Captured.HasField(Name->AsString())) return C.Fail(TEXT("missing_child_input"));
		Job.RemoveField(TEXT("missing"));
		Job.RemoveField(TEXT("missing_inputs"));
	}
	if (A.HasField(TEXT("level")))
	{
		if (!A.HasTypedField<EJson::Number>(TEXT("level")) || Step.HasField(TEXT("level"))) return C.Fail(TEXT("invalid_capture"));
		Step.SetNumberField(TEXT("level"),Num(A,TEXT("level")));
		if (!Job.HasField(TEXT("missing"))) Job.RemoveField(TEXT("missing_inputs"));
	}
	return true;
}

/** effect_child, effect_dispatch and effect_retry. The alarm delivers children by itself. The host can look at one,
 * supply what is missing, hurry it or drop it. */
bool Child(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	TOptional<FReading> Reading;
	if (C.Operation == TEXT("effect_child")) Reading.Emplace(C);
	FEffects E(C);
	if (!Reading && !E.Convert()) return E.Wait();
	const auto Key = Str(A,TEXT("child"));
	const auto* Job = E.Find(TEXT("queue"),Key);
	if (!Job)
	{
		// A settled child leaves at once. Its number tells that it existed.
		FString Number;
		const bool bPast = Key.StartsWith(TEXT("child_")) && (Number = Key.Mid(6)).IsNumeric() && FCString::Atoi64(*Number) > 0 && FCString::Atoi64(*Number) <= Int(E.Rows(),TEXT("queue_sequence"));
		if (!bPast) return C.Fail(TEXT("unknown_child"));
		if (C.Operation != TEXT("effect_child")) return C.Fail(TEXT("settled"));
		C.Output->SetStringField(TEXT("child"),Key);
		C.Output->SetStringField(TEXT("status"),TEXT("settled"));
		return true;
	}
	const auto Status = Str(*Job,TEXT("status"));
	if (C.Operation == TEXT("effect_child"))
	{
		C.Output = ChildNotice(Key,*Job);
		C.Output->SetNumberField(TEXT("age_ms"),FMath::Max<int64>(0,C.Now-Int(*Job,TEXT("created"),C.Now)));
		return true;
	}
	const bool bRetry = C.Operation == TEXT("effect_retry"), bDiscard = Bool(A,TEXT("discard"));
	if ((bRetry || A.HasField(TEXT("attempts"))) && Int(A,TEXT("attempts"),-1) != Int(*Job,TEXT("attempts"))) return C.Fail(TEXT("stale_attempt"));
	if (bDiscard || (bRetry && Listed(TEXT("exhausted failed"),Status)))
		if (!Id(Str(A,TEXT("reason")))) return C.Fail(TEXT("invalid_reason"));
	if (bRetry && Status == TEXT("retrying")) return C.Fail(TEXT("retry_scheduled"));
	E.bNoChildren = true;
	if (!E.Barrier(bDiscard || bRetry ? nullptr : Obj(*Job,TEXT("step")))) return false;
	if (!E.Find(TEXT("queue"),Key)) return C.Fail(TEXT("settled"));
	auto& Row = Ensure(E.Table(TEXT("queue")),Key);
	E.bQueueMoved = true;
	if (bDiscard)
	{
		auto Gone = Clone(Row);
		Gone->SetStringField(TEXT("status"),TEXT("discarded"));
		Gone->SetStringField(TEXT("reason"),Str(A,TEXT("reason")));
		Gone->SetNumberField(TEXT("completed"),C.Now);
		E.Erase(TEXT("queue"),Key);
		E.Close(Str(*Gone,TEXT("chain")));
		C.Output = ChildNotice(Key,*Gone);
		C.Emit(TEXT("effect_child_discarded"),*C.Output);
		E.Index();
		return true;
	}
	if (A.HasField(TEXT("reason"))) Row.SetStringField(TEXT("operator_reason"),Str(A,TEXT("reason")));
	if (!CompleteChild(C,Row,A)) return false;
	if (!bRetry && (Bool(Row,TEXT("missing_inputs")) || !Obj(Row,TEXT("step"))->HasField(TEXT("level")))) return C.Fail(TEXT("missing_child_input"));
	if (!E.Deliver(Key,true)) return false;
	// A dispatch either happens or says why not. A retry keeps count and waits again.
	if (!bRetry && Str(*C.Output,TEXT("status")) != TEXT("delivered")) return C.Fail(Str(*C.Output,TEXT("reason")));
	const auto Answer = C.Output;
	if (!E.Reconcile()) return false;
	E.Index();
	C.Output = Answer;
	C.Output->SetNumberField(TEXT("age_ms"),FMath::Max<int64>(0,C.Now-Int(*C.Output,TEXT("created"),C.Now)));
	return true;
}

static void AlarmResult(FEffects& E)
{
	auto& C = E.C;
	const auto Waiting = E.Parked();
	int64 Next = E.NextDue(Waiting), Wait = MAX_int64;
	if (const auto* Heads = E.Family(TEXT("clocks")))
		for (const auto& Pair : Heads->Values) if (int64(Pair.Value->AsNumber()) <= E.Time(FString(*Pair.Key))) Next = FMath::Min(Next,C.Now);
	for (const FString& Owner : Waiting)
		if (const auto* Row = E.Find(TEXT("owners"),Owner); Row && Bool(*Row,TEXT("waits")))
			for (const FString& Handle : E.Ordered(Owner))
				if (const auto* M = E.Member(Handle); M && !M->HasField(TEXT("paused_at"))) Wait = FMath::Min(Wait,Int(*M,TEXT("blocked"),MAX_int64));
	C.Output = MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("next"),Next == MAX_int64 ? -1 : Next);
	C.Output->SetNumberField(TEXT("parked"),Waiting.Num());
	C.Output->SetNumberField(TEXT("oldest_wait"),Wait == MAX_int64 ? -1 : Wait);
	C.Output->SetNumberField(TEXT("lag_ms"),FMath::Max<int64>(0,C.Now-FMath::Min(Next,Wait)));
	C.Output->SetBoolField(TEXT("more"),Next <= C.Now);
}

bool Alarm(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	FEffects E(C);
	if (E.IsFormer())
	{
		// The rows of a former release are converted by the next wake.
		for (const TCHAR* Field : {TEXT("parked"),TEXT("lag_ms")}) C.Output->SetNumberField(Field,0);
		C.Output->SetNumberField(TEXT("oldest_wait"),-1);
		C.Output->SetNumberField(TEXT("next"),C.Now);
		C.Output->SetBoolField(TEXT("more"),true);
		return true;
	}
	E.Convert();
	bool bRepair = false;
	if (Bool(A,TEXT("restore")) && !E.Verify(false,bRepair)) return false;
	AlarmResult(E);
	bool bChanged = false;
	if (Bool(A,TEXT("probe")))
		if (const auto* Watches = E.Family(TEXT("watches")))
			EachUnseen(Obj(*C.Root,TEXT("attributes")),*Watches,[&](const FString&) { bChanged = true; });
	if (bRepair || bChanged)
	{
		if (bRepair) C.Output->SetBoolField(TEXT("repair"),true);
		C.Output->SetNumberField(TEXT("next"),C.Now);
		C.Output->SetBoolField(TEXT("more"),true);
	}
	return true;
}

bool AdvanceDue(FESGContext& C, const FJsonObject& A)
{
	if (C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	const int64 Limit = Int(A,TEXT("limit"),A.HasField(TEXT("limit")) ? 0 : 32);
	if (Limit < 1 || Limit > 64) return C.Fail(TEXT("invalid_limit"));
	FEffects E(C);
	if (E.IsFormer())
	{
		int64 Budget = E.FormerRows(Limit);
		if (!E.ConvertPage(Budget)) return Alarm(C,FJsonObject());
	}
	E.Convert();
	if (Bool(A,TEXT("restore")))
	{
		if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
		bool bChanged = false;
		if (!E.Verify(true,bChanged)) return false;
	}
	if (!E.Advance(int32(Limit),false,true)) return false;
	AlarmResult(E);
	if (E.bMore) C.Output->SetBoolField(TEXT("more"),true);
	return true;
}

// A host callback must name the exact parked execution. It cannot attach to
// the next ordinal of the same member after a late or duplicated reply.
static const FJsonObject* WaitingMember(FEffects& E, const FJsonObject& Step)
{
	const auto* M = E.Member(Str(Step,TEXT("handle")));
	return M && M->HasField(TEXT("blocked")) && !M->HasField(TEXT("paused_at")) && Str(*M,TEXT("owner")) == Str(Step,TEXT("owner")) &&
		Int(*M,TEXT("ordinal")) == Int(Step,TEXT("ordinal"),-1) && Int(*M,TEXT("revision")) == Int(Step,TEXT("revision"),-1) &&
		Int(*M,TEXT("generation")) == Int(Step,TEXT("generation"),-1) && Int(*M,TEXT("blocked")) == Int(Step,TEXT("due"),-1) ? M : nullptr;
}

bool Calculation(FESGContext& C, const FJsonObject& A)
{
	if (IsRestricted(C)) return C.Fail(TEXT("access_denied"));
	const auto* Step = Obj(A,TEXT("step"));
	if (!Step || Step->HasField(TEXT("calculated")) || !OtherRoles(*Step)) return C.Fail(TEXT("invalid_calculation"));
	const FReading Reading(C);
	FEffects E(C);
	if (Str(*Step,TEXT("do")) == TEXT("effect_apply"))
	{
		const auto* D = E.Definition(Str(*Step,TEXT("effect")));
		if (!D) return C.Fail(TEXT("unknown_effect"));
		return E.Ticket(*Step,*D,*Step,false,*C.Output);
	}
	if (Str(*Step,TEXT("do")) != TEXT("effect_capture")) return C.Fail(TEXT("invalid_calculation"));
	const auto* M = WaitingMember(E,*Step);
	if (!M) return C.Fail(TEXT("stale_capture"));
	auto Input = Clone(*Step);
	if (!Input->HasField(TEXT("inputs")))
	{
		if (const auto* Existing = Obj(*M,TEXT("inputs"))) Input->SetObjectField(TEXT("inputs"),Clone(*Existing));
		else Ensure(*Input,TEXT("inputs"));
	}
	if (!Obj(*Input,TEXT("inputs"))) return C.Fail(TEXT("invalid_capture"));
	auto Sample = Clone(*M);
	Sample->SetField(TEXT("inputs"),Input->TryGetField(TEXT("inputs")));
	return E.Ticket(*Input,E.ProgramOf(*M),*Sample,true,*C.Output);
}

static bool CaptureOne(FEffects& E, const FJsonObject& A)
{
	auto& C = E.C;
	const auto Key = Str(A,TEXT("handle"));
	const auto* Inputs = Obj(A,TEXT("inputs"));
	const auto* Waits = IsRestricted(C) ? nullptr : WaitingMember(E,A);
	if (!Waits) return C.Fail(TEXT("stale_capture"));
	if (A.HasField(TEXT("failure")))
	{
		if (!Id(Str(A,TEXT("failure"))) || A.HasField(TEXT("inputs"))) return C.Fail(TEXT("invalid_capture"));
		if (Int(*Waits,TEXT("capture_retry_at")) > C.Now) return C.Fail(TEXT("retry_scheduled"));
		auto& Failed = E.Edit(Key);
		const int64 Attempts = Int(Failed,TEXT("capture_failures"))+1, Delay = Attempts == 1 ? 100 : 200;
		Failed.SetNumberField(TEXT("capture_failures"),Attempts);
		Failed.SetStringField(TEXT("capture_reason"),Str(A,TEXT("failure")));
		if ((Attempts >= 3 || C.Now > LastMillisecond-Delay) && Bool(Failed,TEXT("equipment_grant")))
		{
			// What is worn belongs to its item and cannot be put aside. It rests, and the others on its owner go on.
			E.Block(Key,-1);
			if (!E.Rest(Key)) return false;
			E.Report(*E.Member(Key));
			C.Output->SetNumberField(TEXT("capture_failures"),Attempts);
			C.Emit(TEXT("effect_capture_exhausted"),*C.Output);
			return true;
		}
		if (Attempts >= 3 || C.Now > LastMillisecond-Delay)
		{
			// Preserve the pinned program, blocked ordinal and unrelated holds
			// through the existing audited, generation-fenced recovery path.
			FJsonObject Suspend;
			Suspend.SetStringField(TEXT("owner"),Str(Failed,TEXT("owner")));
			Suspend.SetStringField(TEXT("handle"),Key);
			Suspend.SetNumberField(TEXT("revision"),Int(Failed,TEXT("revision")));
			Suspend.SetStringField(TEXT("recovery"),FString::Printf(TEXT("capture_%lld_%lld_%lld"),Int(Failed,TEXT("sequence")),Int(Failed,TEXT("ordinal")),Int(Failed,TEXT("revision"))));
			E.Index();
			if (!C.Run(TEXT("effect_suspend"),Suspend)) return false;
			C.Output->SetNumberField(TEXT("capture_failures"),Attempts);
			C.Emit(TEXT("effect_capture_exhausted"),*C.Output);
			return true;
		}
		Failed.SetNumberField(TEXT("capture_retry_at"),C.Now+Delay);
		Failed.SetNumberField(TEXT("revision"),Int(Failed,TEXT("revision"))+1);
		E.Report(Failed);
		C.Emit(TEXT("effect_capture_retry"),*C.Output);
		return true;
	}
	if (!Inputs || Inputs->Values.Num() > 64) return C.Fail(TEXT("invalid_capture"));
	for (const auto& Pair : Inputs->Values)
		if (!Id(FString(*Pair.Key)) || Pair.Value->Type != EJson::Number || !FMath::IsFinite(Pair.Value->AsNumber())) return C.Fail(TEXT("invalid_capture"));
	auto& M = E.Edit(Key);
	M.SetObjectField(TEXT("inputs"),Clone(*Inputs));
	if (!E.BindCalculations(A,E.ProgramOf(M),M,true)) return false;
	FList Probe;
	if (!E.Capture(M,TEXT("on_tick"),Probe)) return C.Fail(TEXT("missing_number"));
	E.Block(Key,-1);
	M.SetNumberField(TEXT("revision"),Int(M,TEXT("revision"))+1);
	return true;
}

bool CaptureReply(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	if (!E.Convert()) return E.Wait();
	TArray<FString> Captured;
	if (!A.HasField(TEXT("captures")))
	{
		if (!CaptureOne(E,A)) return false;
		if (A.HasField(TEXT("failure"))) { const auto Answer = C.Output; E.Index(); C.Output = Answer; return true; }
		Captured.Add(Str(A,TEXT("handle")));
	}
	else
	{
		// Simultaneous reads of a single owner have to be released together.
		// Check every revision against the same image before applying any hit.
		const auto& Group = Arr(A,TEXT("captures"));
		if (Group.IsEmpty() || Group.Num() > 32 || A.HasField(TEXT("failure"))) return C.Fail(TEXT("invalid_capture"));
		int64 Due = -1;
		for (const auto& V : Group)
		{
			if (V->Type != EJson::Object) return C.Fail(TEXT("invalid_capture"));
			const auto& Step = *V->AsObject();
			if (Str(Step,TEXT("do")) != TEXT("effect_capture") || Step.HasField(TEXT("failure")) || Step.HasField(TEXT("captures")) || (Due >= 0 && Due != Int(Step,TEXT("due")))) return C.Fail(TEXT("invalid_capture"));
			if (!CaptureOne(E,Step)) return false;
			Due = Int(Step,TEXT("due"));
			Captured.Add(Str(Step,TEXT("handle")));
		}
	}
	if (!E.Advance(1)) return false;
	// Never persist an unconsumed sample. An earlier deadline or another
	// blocked reader could otherwise make stale world values runnable later.
	for (const FString& Handle : Captured)
		if (const auto* M = E.Member(Handle); M && M->HasField(TEXT("tick_calculated"))) return C.Fail(TEXT("capture_pending"));
	AlarmResult(E);
	return true;
}

bool Schedule(FESGContext& C, const FJsonObject& A)
{
	FEffects E(C);
	if (!E.Barrier()) return false;
	const auto Key = Str(A,TEXT("handle")), Action = Str(A,TEXT("action"));
	const auto* M = E.Member(Key);
	const auto Due = Int(A,TEXT("due"),-1);
	if (IsRestricted(C) && (!M || Str(*M,TEXT("owner")) != C.Issuer)) return C.Fail(TEXT("access_denied"));
	if (!M || Str(*M,TEXT("owner")) != Str(A,TEXT("owner")) || Int(*M,TEXT("revision")) != Int(A,TEXT("revision"))) return C.Fail(TEXT("changed_already"));
	if (Due <= E.Time(*M) || !Id(Action) || !Choice(A,TEXT("action"),TEXT("refresh freeze suppress resume")) || !Choice(A,TEXT("resume"),TEXT("keep restart tick")) ||
		(Action == TEXT("refresh") ? !M->HasField(TEXT("end")) : !Id(Str(A,TEXT("reason"))))) return C.Fail(TEXT("invalid_control"));
	const int64 Order = E.Following(TEXT("control_sequence"));
	const auto* Controls = E.Family(TEXT("controls"));
	if (Order > LastMillisecond || (Controls && Controls->Values.Num() >= 128)) return C.Fail(TEXT("control_limit"));
	auto Step = MakeShared<FJsonObject>();
	Step->SetNumberField(TEXT("order"),Order);
	Step->SetStringField(TEXT("handle"),Key);
	Step->SetStringField(TEXT("owner"),Str(*M,TEXT("owner")));
	Step->SetNumberField(TEXT("generation"),Int(*M,TEXT("generation")));
	Step->SetNumberField(TEXT("due"),Due);
	Step->SetStringField(TEXT("action"),Action);
	Step->SetStringField(TEXT("reason"),C.Issuer + TEXT("/") + Str(A,TEXT("reason")));
	Step->SetStringField(TEXT("resume"),Str(A,TEXT("resume"),TEXT("keep")));
	if (M->HasField(TEXT("clock"))) Step->SetField(TEXT("clock"),M->TryGetField(TEXT("clock")));
	E.Table(TEXT("controls")).SetObjectField(LexToString(Order),Step);
	E.Head().SetNumberField(TEXT("control_sequence"),Order);
	E.bQueueMoved = true;
	E.Index();
	C.Output = Clone(*Step);
	return true;
}
}
