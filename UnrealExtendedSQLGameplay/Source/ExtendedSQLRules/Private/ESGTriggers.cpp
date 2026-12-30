// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTriggers.h"
#include "ESGPlan.h"
#include "ESGRetention.h"
#include "ESGValidation.h"
#include "ESGWakePage.h"
#include "ESGWorld.h"

// A trigger watches the recorded events of its scope and runs a plan when they complete a pattern. Its
// position in the event log, the evidence that it holds and the outcome commit together. So a crash neither
// loses an event nor pays twice, and a plan that is refused stays owed with its reason.
namespace ESG::Triggers
{
using namespace ESG::World;
static constexpr int32 MaxHits = 64;
// A plan may cause the event that its own trigger waits for. One cause gets at most this many rounds.
static constexpr int32 MaxChain = 8;
// Plans that one holder, and all together, can have owed. A bag that is full for ever must not fill the save.
static constexpr int32 MaxOwed = 64, MaxOwedAll = 1024;
// Rows that one unit of a wake clears after a trigger has ended or changed, and the units that one wake spends on it.
static constexpr int32 MaxCleared = 64, MaxClearings = 4;
static const TCHAR* Shared = TEXT("triggers");
// How often triggers have caused each other before this event, and the trigger whose condition has made this draw. An
// author cannot write a name with a tilde.
static const TCHAR* Chained = TEXT("~chain");
static const TCHAR* Drawn = TEXT("~drawn_for");

static const FRow* Family(const FRow& Root, const TCHAR* Name)
{
	const FRow* Rules = Obj(Root, TEXT("rules"));
	return Rules ? Obj(*Rules, Name) : nullptr;
}
// Keep a row while plans replace the family around it.
static TSharedPtr<FRow> Hold(const FRow& Root, const TCHAR* Name, const FString& Key)
{
	const FRow* Rows = Family(Root, Name);
	return Rows && Obj(*Rows, Key) ? Rows->TryGetField(Key)->AsObject() : nullptr;
}
static FRow& Mutable(FContext& C, const TCHAR* Name) { return Ensure(C.State(TEXT("rules")), Name); }

static void Sort(TArray<FString>& Names) { Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; }); }

// The progress of a holder lies under "trigger/holder" and the values of "per". Every pattern of a scope has a number of
// its own. The plan that ends or changes a trigger leaves the rows of the old pattern alone, because there may be
// thousands. They count for nothing from then on, and the next wakes clear them.
static FString TriggerOf(const FString& Row)
{
	int32 Cut = INDEX_NONE;
	return Row.FindChar(TEXT('/'), Cut) ? Row.Left(Cut) : Row;
}
static bool IsCurrent(const FRow& Known, const FRow& Trigger) { return Int(Known, TEXT("pattern")) == Int(Trigger, TEXT("pattern")); }
/** What a holder has earned stays counted while the trigger lives. */
static bool IsOver(const FRow& Known, const FRow* Trigger)
{
	return !Trigger || Int(Known, TEXT("pattern")) < Int(*Trigger, TEXT("first")) || (!IsCurrent(Known, *Trigger) && !Int(Known, TEXT("fired")));
}
static TSharedPtr<FRow> ProgressOf(const FRow& Root, const FRow& Trigger, const FString& Row)
{
	const auto Known = Hold(Root, TEXT("trigger_progress"), Row);
	return Known && !IsOver(*Known, &Trigger) ? Known : nullptr;
}
static TArray<FValue> HitsOf(const FRow* Known, const FRow& Trigger)
{
	return Known && IsCurrent(*Known, Trigger) ? Arr(*Known, TEXT("hits")) : TArray<FValue>();
}
static int32 WaitingOf(const FRow* Known, const FRow& Trigger)
{
	return Known && IsCurrent(*Known, Trigger) ? Arr(*Known, TEXT("waiting")).Num() : 0;
}
/** Beginnings stay until they are complete, for every holder and group. Say it before the scope is full of them. */
static void Crowded(FContext& C, const FString& Key, int32 Rows)
{
	if (Rows != C.RowLimit / 4 && Rows != C.RowLimit / 2) return;
	int32 Own = 0;
	for (const auto& Pair : Family(*C.Root, TEXT("trigger_progress"))->Values) Own += FString(*Pair.Key).StartsWith(Key + TEXT("/"), ESearchCase::CaseSensitive);
	FRow Note;
	Note.SetStringField(TEXT("trigger"), Key);
	Note.SetNumberField(TEXT("count"), Own);
	Note.SetNumberField(TEXT("rows"), Rows);
	Note.SetNumberField(TEXT("limit"), C.RowLimit);
	C.Emit(TEXT("trigger_crowded"), Note);
}
/** The progress of a holder for a change. What another pattern has left there is gone. */
static FRow& Begin(FContext& C, const FString& Key, const FRow& Trigger, const FString& Row)
{
	const auto Known = ProgressOf(*C.Root, Trigger, Row);
	FRow& All = Mutable(C, TEXT("trigger_progress"));
	if (!Known || !IsCurrent(*Known, Trigger))
	{
		const bool bNew = !All.HasField(Row);
		auto Next = MakeShared<FRow>();
		Next->SetNumberField(TEXT("fired"), Known ? Int(*Known, TEXT("fired")) : 0);
		Next->SetNumberField(TEXT("pattern"), Int(Trigger, TEXT("pattern")));
		Next->SetArrayField(TEXT("hits"), {});
		All.SetObjectField(Row, Next);
		if (bNew) Crowded(C, Key, All.Values.Num());
	}
	return Ensure(All, Row);
}
static FString ReaderKey(const FString& Key) { return TEXT("trigger/") + Key; }
static int64 Reader(const FRow& Root, const FString& Name)
{
	const FRow* Readers = Family(Root, TEXT("readers"));
	return Readers ? Int(*Readers, Name, -1) : -1;
}
// A reader may stand inside an event, with some of its triggers and holders already served. The place names the last
// one: "bells" for a trigger that is done, "bells/ada" for one of its holders.
static FString Place(const FRow& Root, const FString& Name)
{
	const FRow* Places = Family(Root, TEXT("trigger_places"));
	return Places ? Str(*Places, Name) : FString();
}
static void SetPlace(FContext& C, const FString& Name, const FString& At)
{
	if (At.IsEmpty() && !Family(*C.Root, TEXT("trigger_places"))) return;
	if (At.IsEmpty()) Mutable(C, TEXT("trigger_places")).RemoveField(Name);
	else Mutable(C, TEXT("trigger_places")).SetStringField(Name, At);
}
static int64 Latest(const FRow& Root)
{
	const FRow* Rules = Obj(Root, TEXT("rules"));
	return Rules ? Int(*Rules, TEXT("seq")) : 0;
}

// "shop" reads a field of the event, "payload.shop" one of its nested objects.
static FValue Field(const FRow& Event, const FString& Path)
{
	FString Head, Tail;
	if (!Path.Split(TEXT("."), &Head, &Tail)) return FContext::EventValue(Event, Path);
	const FRow* Inner = Obj(Event, Head);
	return Inner ? Field(*Inner, Tail) : FValue();
}

// A value that may name a separate progress: an ID, a whole number or a flag.
static FString Label(const FValue& V)
{
	if (!V) return {};
	if (V->Type == EJson::String) return Id(V->AsString()) ? V->AsString() : FString();
	if (V->Type == EJson::Boolean) return V->AsBool() ? TEXT("true") : TEXT("false");
	if (V->Type != EJson::Number || FMath::Abs(V->AsNumber()) > 9007199254740991. || FMath::Frac(V->AsNumber()) != 0) return {};
	return LexToString(int64(V->AsNumber()));
}

static bool Selects(const FString& Key, const FRow& Trigger, const FRow& Event)
{
	// Whoever waits for lost draws does not hear the ones of the own condition, or it would draw until it has won.
	if (Str(Event, TEXT("event")) != Str(Trigger, TEXT("event")) || Str(Event, Drawn).Equals(Key, ESearchCase::CaseSensitive)) return false;
	const FRow* Filter = Obj(Trigger, TEXT("filter"));
	if (!Filter) return true;
	for (const auto& Pair : Filter->Values)
	{
		const FValue Has = Field(Event, FString(*Pair.Key));
		if (!Has) return false;
		if (Pair.Value->Type != EJson::Array) { if (!Same(*Pair.Value, *Has)) return false; }
		else if (!Pair.Value->AsArray().ContainsByPredicate([&](const FValue& V) { return Same(*V, *Has); })) return false;
	}
	return true;
}

// Replace every "@event.field" of a plan or condition by that field of the event, with its own type.
static bool BindEvent(FContext& C, FValue& V, const FRow& Event)
{
	return FillNames(C, V, [&](const FString& Name, FValue& Out)
	{
		if (!Name.StartsWith(TEXT("event."), ESearchCase::CaseSensitive)) return true;
		Out = Field(Event, Name.Mid(6));
		// Something that names no amount has happened once.
		if (!Out && Name.Equals(TEXT("event.amount"), ESearchCase::CaseSensitive)) Out = MakeShared<FJsonValueNumber>(1);
		return Out.IsValid() || C.Fail(TEXT("missing_event_field"));
	});
}

static int64 Later(int64 Now, int64 Tries) { return Now + 1000 * (int64(1) << FMath::Min<int64>(Tries, 12)); }

// An event that matched but cannot count is reported, never dropped in silence. A report about a report would go
// round for ever, so that one ends here.
static bool Skip(FContext& C, const FString& Key, const FRow& Event, const TCHAR* Reason)
{
	if (Str(Event, TEXT("event")) == TEXT("trigger_skipped")) return true;
	FRow Note;
	Note.SetStringField(TEXT("trigger"), Key);
	Note.SetNumberField(TEXT("cause"), Int(Event, TEXT("seq")));
	Note.SetStringField(TEXT("reason"), Reason);
	C.Emit(TEXT("trigger_skipped"), Note);
	return C.Error.IsEmpty();
}

static bool Stop(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("trigger"));
	if (!Hold(*C.Root, TEXT("triggers"), Key)) return C.Fail(TEXT("missing_trigger"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("forfeit")})) return C.Fail(TEXT("invalid_trigger"));
	Mutable(C, TEXT("triggers")).RemoveField(Key);
	Mutable(C, TEXT("readers")).RemoveField(ReaderKey(Key));
	SetPlace(C, ReaderKey(Key), {});
	// An owed plan was earned. It carries its own actions and stays unless the host writes it off.
	if (const FRow* Owed = Bool(A, TEXT("forfeit")) ? Family(*C.Root, TEXT("trigger_owed")) : nullptr)
		for (const FString& Row : SortedKeys(*Owed))
			if (Row.StartsWith(Key + TEXT("/"), ESearchCase::CaseSensitive)) Mutable(C, TEXT("trigger_owed")).RemoveField(Row);
	if (Family(*C.Root, TEXT("triggers"))->Values.IsEmpty())
	{
		Mutable(C, TEXT("readers")).RemoveField(Shared);
		SetPlace(C, Shared, {});
	}
	return true;
}

/** Only the name is another one. What it has read, counted and still owes goes along. */
static bool Rename(FContext& C, const FRow& A)
{
	const FString From = Str(A, TEXT("trigger")), To = Str(A, TEXT("to"));
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	if (!Id(To) || From == To) return C.Fail(TEXT("invalid_rename"));
	const auto Known = Hold(*C.Root, TEXT("triggers"), From);
	if (!Known) return C.Fail(TEXT("missing_trigger"));
	if (Hold(*C.Root, TEXT("triggers"), To)) return C.Fail(TEXT("name_taken"));
	int64 Own = Reader(*C.Root, ReaderKey(From));
	FString Inside = Place(*C.Root, ReaderKey(From));
	if (const FString At = Place(*C.Root, Shared); Own < 0 && !At.IsEmpty())
	{
		// The others stand inside an event and go through it by name. This one goes on alone from where it is.
		const bool bBegun = At.StartsWith(From + TEXT("/"), ESearchCase::CaseSensitive);
		Own = Reader(*C.Root, Shared) + int64(!bBegun && From.Compare(At, ESearchCase::CaseSensitive) <= 0);
		if (bBegun) Inside = At;
	}
	Mutable(C, TEXT("readers")).RemoveField(ReaderKey(From));
	SetPlace(C, ReaderKey(From), {});
	if (Own >= 0) Mutable(C, TEXT("readers")).SetNumberField(ReaderKey(To), Own);
	if (!Inside.IsEmpty()) SetPlace(C, ReaderKey(To), To + Inside.Mid(From.Len()));
	Mutable(C, TEXT("triggers")).RemoveField(From);
	Mutable(C, TEXT("triggers")).SetObjectField(To, Clone(*Known));
	int64 Count = 1;
	for (const TCHAR* Name : {TEXT("trigger_progress"), TEXT("trigger_owed")})
		if (const FRow* Rows = Family(*C.Root, Name))
			for (const FString& Row : SortedKeys(*Rows))
			{
				if (!Row.StartsWith(From + TEXT("/"), ESearchCase::CaseSensitive)) continue;
				const auto Moved = Clone(*Hold(*C.Root, Name, Row));
				if (Moved->HasField(TEXT("trigger"))) Moved->SetStringField(TEXT("trigger"), To);
				Mutable(C, Name).RemoveField(Row);
				Mutable(C, Name).SetObjectField(To + Row.Mid(From.Len()), Moved);
				++Count;
			}
	C.Output->SetNumberField(TEXT("count"), Count);
	return true;
}

static bool TextList(const FRow& A, const TCHAR* Name, int32 Most)
{
	if (!A.HasField(Name)) return true;
	const auto& Items = Arr(A, Name);
	return A.HasTypedField<EJson::Array>(Name) && Items.Num() > 0 && Items.Num() <= Most &&
		!Items.ContainsByPredicate([](const FValue& V) { return V->Type != EJson::String || V->AsString().IsEmpty(); });
}

static bool Define(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("trigger"));
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	if (C.Operation == TEXT("rule_trigger_stop")) return Stop(C, A);
	const auto Old = Hold(*C.Root, TEXT("triggers"), Key);
	const auto& Order = Arr(A, TEXT("order"));
	const int64 Count = Int(A, TEXT("count"), A.HasField(TEXT("count")) ? 0 : 1);
	const bool bOrder = A.HasField(TEXT("order"));
	if (!Id(Key) || !Id(Str(A, TEXT("event"))) || Arr(A, TEXT("actions")).IsEmpty() || Arr(A, TEXT("actions")).Num() > 64 || Count < 1 || Count > MaxHits ||
		bOrder != A.HasField(TEXT("by")) || (bOrder && (Order.IsEmpty() || Order.Num() > MaxHits || A.HasField(TEXT("count")) || A.HasField(TEXT("distinct")))) ||
		!TextList(A, TEXT("per"), 4) || !OptionalIntegers(A, {TEXT("within"), TEXT("keep")}, 1) || !OptionalIntegers(A, {TEXT("after")}, 0) ||
		!OptionalFields(A, EJson::Object, {TEXT("filter")}) || !OptionalFields(A, EJson::String, {TEXT("by"), TEXT("distinct")}))
		return C.Fail(TEXT("invalid_trigger"));
	if (Int(A, TEXT("revision"), -1) != (Old ? Int(*Old, TEXT("revision")) : 0)) return C.Fail(TEXT("stale_trigger"));
	// Events of this same plan came before the definition. They do not count for it.
	const int64 Through = Latest(*C.Root) + C.Events.Num(), After = Int(A, TEXT("after"), Through);
	if (Old ? A.HasField(TEXT("after")) : After > Through) return C.Fail(TEXT("invalid_trigger"));
	const FRow* Rules = Obj(*C.Root, TEXT("rules"));
	if (!Old && Rules && After < Int(*Rules, TEXT("trimmed"), FMath::Max<int64>(0, Latest(*C.Root) - 512))) return C.Fail(TEXT("history_unavailable"));

	auto Row = MakeShared<FRow>();
	bool bSame = Old.IsValid();
	auto Take = [&](const TCHAR* Name, bool bPattern)
	{
		const FValue V = A.TryGetField(Name), Before = Old ? Old->TryGetField(Name) : FValue();
		if (V) Row->SetField(Name, V);
		if (bPattern && (V.IsValid() != Before.IsValid() || (V && !Same(*V, *Before)))) bSame = false;
	};
	for (const TCHAR* Name : {TEXT("event"), TEXT("filter"), TEXT("holder"), TEXT("per"), TEXT("distinct"), TEXT("by"), TEXT("order"), TEXT("count"), TEXT("within"), TEXT("keep"), TEXT("count_when")}) Take(Name, true);
	for (const TCHAR* Name : {TEXT("repeat"), TEXT("actions"), TEXT("visible")}) Take(Name, false);
	// What happened before the pattern changed does not count for the new one, read or not.
	const int64 Revision = Int(A, TEXT("revision")) + 1, Since = Old && bSame ? Int(*Old, TEXT("since")) : After;
	Row->SetStringField(TEXT("issuer"), C.Issuer);
	Row->SetNumberField(TEXT("revision"), Revision);
	// Evidence counts for one pattern. A changed pattern starts again, what was granted stays granted.
	int64 Pattern = bSame ? Int(*Old, TEXT("pattern")) : 0;
	if (!bSame)
	{
		FRow& State = C.State(TEXT("rules"));
		Pattern = Int(State, TEXT("trigger_patterns")) + 1;
		State.SetNumberField(TEXT("trigger_patterns"), Pattern);
	}
	Row->SetNumberField(TEXT("pattern"), Pattern);
	Row->SetNumberField(TEXT("first"), Old ? Int(*Old, TEXT("first")) : Pattern);
	Row->SetNumberField(TEXT("since"), Since);
	Mutable(C, TEXT("triggers")).SetObjectField(Key, Row);
	if (Old && !bSame)
	{
		Mutable(C, TEXT("readers")).RemoveField(ReaderKey(Key));
		SetPlace(C, ReaderKey(Key), {});
	}
	int64 Cursor = Reader(*C.Root, Shared);
	if (Cursor < 0)
	{
		// The first trigger begins to read here. If somebody has dropped the reader of the others, they go on at the present.
		const int64 End = Latest(*C.Root);
		Cursor = Family(*C.Root, TEXT("triggers"))->Values.Num() == 1 ? FMath::Min(Since, End) : End;
		Mutable(C, TEXT("readers")).SetNumberField(Shared, Cursor);
		SetPlace(C, Shared, {});
	}
	if (!Old && (Since < Cursor || (Since == Cursor && !Place(*C.Root, Shared).IsEmpty())))
	{
		Mutable(C, TEXT("readers")).SetNumberField(ReaderKey(Key), Since);
		SetPlace(C, ReaderKey(Key), {});
	}
	C.Output->SetNumberField(TEXT("revision"), Revision);
	C.Output->SetNumberField(TEXT("after"), Since);
	return true;
}

/** Run an earned plan. A refusal keeps the claim with its reason and tries again later. bAlone says that the page
 * has done nothing else yet. A plan that would fit on a page of its own is not refused, it waits. */
static bool Settle(FContext& C, const FString& Name, const FRow& Claim, bool bAlone = true)
{
	const FRow& Event = *Obj(Claim, TEXT("event"));
	TGuardValue<FString> Issuer(C.Issuer, Str(Claim, TEXT("issuer")));
	TGuardValue<FString> Occurrence(C.Request, TEXT("trigger|") + Name);
	TGuardValue<uint32> Draws(C.Slot, 2166136261u);
	TGuardValue<int64> Round(C.Chain, Int(Event, Chained) + 1);
	auto Note = [&]
	{
		auto Out = MakeShared<FRow>();
		for (const TCHAR* Part : {TEXT("trigger"), TEXT("holder"), TEXT("causes")}) Out->SetField(Part, Claim.TryGetField(Part));
		return Out;
	};
	auto Known = [&]
	{
		const FRow* Owed = Family(*C.Root, TEXT("trigger_owed"));
		return Owed ? Obj(*Owed, Name) : nullptr;
	};
	FString Refusal;
	const bool bDone = C.Attempt([&]
	{
		FValue Actions = Claim.TryGetField(TEXT("actions"));
		if (!BindEvent(C, Actions, Event)) return false;
		FRow Plan;
		Plan.SetField(TEXT("do"), Actions);
		if (!C.Run(TEXT("rule_plan"), Plan)) return false;
		if (Known()) Mutable(C, TEXT("trigger_owed")).RemoveField(Name);
		C.Settled(C.Chain);
		// The report is part of the work. A plan that leaves no room for it is too large itself and holds up nobody.
		C.EmitOwned(TEXT("trigger_fired"), Note());
		return C.Error.IsEmpty();
	}, Refusal);
	if (bDone) return true;
	if (IsNotNow(Refusal, bAlone)) return C.Fail(Refusal);
	const FRow* Owed = Family(*C.Root, TEXT("trigger_owed"));
	const FRow* Before = Known();
	const int64 Tries = (Before ? Int(*Before, TEXT("tries")) : 0) + 1;
	const bool bNew = !Before;
	if (bNew && Owed)
	{
		FString Row = Name;
		int32 Cut = INDEX_NONE, Own = 0;
		if (Name.FindLastChar(TEXT('/'), Cut)) Row.LeftInline(Cut + 1);
		for (const auto& Pair : Owed->Values) Own += FString(*Pair.Key).StartsWith(Row, ESearchCase::CaseSensitive);
		if (Own >= MaxOwed || Owed->Values.Num() >= MaxOwedAll) return Skip(C, Str(Claim, TEXT("trigger")), Event, TEXT("owed_full"));
	}
	auto Kept = Clone(Claim);
	Kept->SetStringField(TEXT("reason"), Refusal);
	Kept->SetNumberField(TEXT("tries"), Tries);
	Kept->SetNumberField(TEXT("retry_at"), Later(C.Now, Tries));
	Mutable(C, TEXT("trigger_owed")).SetObjectField(Name, Kept);
	if (bNew)
	{
		auto Report = Note();
		Report->SetStringField(TEXT("reason"), Refusal);
		Report->SetStringField(TEXT("owed"), Name);
		C.EmitOwned(TEXT("trigger_owed"), Report);
	}
	return C.Error.IsEmpty();
}

/** Forget what the window has left behind, and all of it when nothing was added for too long. An ordered pattern keeps the
 * longest tail that still begins it. */
static void Trim(TArray<FValue>& Hits, const FRow& Trigger, int64 At)
{
	const int64 Within = Int(Trigger, TEXT("within")), Keep = Int(Trigger, TEXT("keep"));
	int64 Last = 0;
	for (const auto& V : Hits) Last = FMath::Max(Last, Int(*V->AsObject(), TEXT("at")));
	if (Keep && At - Last > Keep) Hits.Reset();
	// Late work reports its events with the time at which it was due. The window ends at the latest one of all.
	At = FMath::Max(At, Last);
	// It includes both ends.
	if (Within) Hits.RemoveAll([&](const FValue& V) { return Int(*V->AsObject(), TEXT("at")) < At - Within; });
	const auto& Order = Arr(Trigger, TEXT("order"));
	while (Order.Num() && Hits.Num())
	{
		bool bFits = Hits.Num() <= Order.Num();
		for (int32 I = 0; bFits && I < Hits.Num(); ++I) bFits = Same(*Hits[I]->AsObject()->TryGetField(TEXT("value")), *Order[I]);
		if (bFits) break;
		Hits.RemoveAt(0);
	}
}
/** The last moment at which all of these hits still count, or -1 if they do so for ever. */
static int64 EndOf(const TArray<FValue>& Hits, const FRow& Trigger)
{
	const int64 Within = Int(Trigger, TEXT("within")), Keep = Int(Trigger, TEXT("keep"));
	if (Hits.IsEmpty() || (!Within && !Keep)) return -1;
	int64 First = MAX_int64, Last = 0;
	for (const auto& V : Hits)
	{
		const int64 At = Int(*V->AsObject(), TEXT("at"));
		First = FMath::Min(First, At);
		Last = FMath::Max(Last, At);
	}
	return FMath::Min(Within ? First + Within : MAX_int64, Keep ? Last + Keep : MAX_int64);
}

enum class EVerdict { No, Yes, Open };
static EVerdict Qualifies(FContext& C, const FRow& Trigger, const FString& Row, const FString& As, const FRow& Event, FString& Refusal)
{
	FValue When = Trigger.TryGetField(TEXT("count_when"));
	if (!When) return EVerdict::Yes;
	TGuardValue<FString> Issuer(C.Issuer, As);
	TGuardValue<FString> Occurrence(C.Request, FString::Printf(TEXT("trigger|%s|when|%lld"), *Row, Int(Event, TEXT("seq"))));
	TGuardValue<uint32> Draws(C.Slot, 2166136261u);
	const int32 First = C.Events.Num();
	FString Answer;
	C.Attempt([&]
	{
		if (!BindEvent(C, When, Event)) return false;
		FRow Test;
		Test.SetField(TEXT("when"), When);
		if (!C.Run(TEXT("rule_evaluate"), Test)) return false;
		Answer = Str(*C.Output, TEXT("answer"));
		return true;
	}, Refusal);
	for (int32 I = First; I < C.Events.Num(); ++I) C.Events[I]->AsObject()->SetStringField(Drawn, TriggerOf(Row));
	return Answer == TEXT("true") ? EVerdict::Yes : Answer == TEXT("false") ? EVerdict::No : EVerdict::Open;
}

/** Count one qualifying event for one holder and run the plan when it completes the pattern. */
static bool Hit(FContext& C, const FString& Key, const FRow& Trigger, const FString& Row, const FString& Holder, const FString& As, const FRow& Event, bool bAlone)
{
	const auto Known = ProgressOf(*C.Root, Trigger, Row);
	const int64 At = Int(Event, TEXT("at")), Fired = Known ? Int(*Known, TEXT("fired")) : 0;
	const auto& Order = Arr(Trigger, TEXT("order"));
	const FString Path = Str(Trigger, Order.Num() ? TEXT("by") : TEXT("distinct"));
	const FValue Value = Path.IsEmpty() ? FValue() : Field(Event, Path);
	if (!Path.IsEmpty() && !Value) return Skip(C, Key, Event, TEXT("missing_event_field"));
	TArray<FValue> Hits = HitsOf(Known.Get(), Trigger);
	Trim(Hits, Trigger, At);
	// A distinct value keeps its latest time only.
	if (Order.IsEmpty() && Value) Hits.RemoveAll([&](const FValue& V) { return Same(*V->AsObject()->TryGetField(TEXT("value")), *Value); });
	auto Mark = MakeShared<FRow>();
	Mark->SetNumberField(TEXT("at"), At);
	Mark->SetNumberField(TEXT("seq"), Int(Event, TEXT("seq")));
	if (Value) Mark->SetField(TEXT("value"), Value);
	if (Int(Event, Chained)) Mark->SetNumberField(Chained, Int(Event, Chained));
	Hits.Add(MakeShared<FJsonValueObject>(Mark));
	Trim(Hits, Trigger, At);
	const bool bComplete = Hits.Num() >= (Order.Num() ? Order.Num() : Int(Trigger, TEXT("count"), 1));
	TArray<FValue> Causes;
	if (bComplete)
	{
		for (const auto& V : Hits) Causes.Add(V->AsObject()->TryGetField(TEXT("seq")));
		Hits.Reset();
	}
	FRow& Next = Begin(C, Key, Trigger, Row);
	Next.SetNumberField(TEXT("fired"), Fired + int64(bComplete));
	Next.SetNumberField(TEXT("at"), At);
	Next.SetArrayField(TEXT("hits"), Hits);
	if (!bComplete) return C.Error.IsEmpty();
	FRow Claim;
	Claim.SetStringField(TEXT("trigger"), Key);
	Claim.SetStringField(TEXT("holder"), Holder);
	Claim.SetStringField(TEXT("issuer"), As);
	Claim.SetObjectField(TEXT("event"), Clone(Event));
	Claim.SetArrayField(TEXT("causes"), Causes);
	// The definition may change while the plan is owed. What was earned keeps its own actions.
	Claim.SetField(TEXT("actions"), Trigger.TryGetField(TEXT("actions")));
	return Settle(C, Row + TEXT("/") + LexToString(Int(Event, TEXT("seq"))), Claim, bAlone);
}

static bool Spent(const FRow& Trigger, const FRow* Known)
{
	return Known && Int(*Known, TEXT("fired")) && Str(Trigger, TEXT("repeat"), TEXT("once")) == TEXT("once");
}

/** An event whose condition has no answer yet waits, and later events of the same progress wait behind it. */
static bool Wait(FContext& C, const FString& Key, const FRow& Trigger, const FString& Row, const FString& Holder, const FRow& Event, const FString& Refusal)
{
	FRow& Next = Begin(C, Key, Trigger, Row);
	auto Waiting = Arr(Next, TEXT("waiting"));
	if (Waiting.Num() >= MaxHits) return Skip(C, Key, Event, TEXT("waiting_full"));
	if (Waiting.IsEmpty())
	{
		Next.SetStringField(TEXT("trigger"), Key);
		Next.SetStringField(TEXT("holder"), Holder);
		Next.SetNumberField(TEXT("tries"), 1);
		Next.SetNumberField(TEXT("retry_at"), Later(C.Now, 1));
		if (!Refusal.IsEmpty())
		{
			// The condition is not open, it is broken. Somebody has to repair it, so say it once.
			FRow Note;
			Note.SetStringField(TEXT("trigger"), Key);
			Note.SetStringField(TEXT("holder"), Holder);
			Note.SetStringField(TEXT("reason"), Refusal);
			Note.SetNumberField(TEXT("cause"), Int(Event, TEXT("seq")));
			C.Emit(TEXT("trigger_waiting"), Note);
		}
	}
	Waiting.Add(MakeShared<FJsonValueObject>(Clone(Event)));
	Next.SetArrayField(TEXT("waiting"), Waiting);
	return C.Error.IsEmpty();
}

static FString Runner(const FRow& Trigger, const FString& Holder) { return Holder == TEXT("scope") ? Str(Trigger, TEXT("issuer")) : Holder; }

/** Who an event concerns, in the order of their IDs, and the group of the progress. Or the reason why it cannot count. */
static const TCHAR* Concerns(const FRow& Root, const FRow& Trigger, const FRow& Event, TArray<FString>& Holders, FString& Group)
{
	if (Int(Event, Chained) >= MaxChain) return TEXT("chain_limit");
	for (const auto& Path : Arr(Trigger, TEXT("per")))
	{
		const FString Part = Label(Field(Event, Path->AsString()));
		if (Part.IsEmpty()) return TEXT("missing_event_field");
		Group += TEXT("/") + Part;
	}
	const FString Kind = Str(Trigger, TEXT("holder"), TEXT("actor"));
	if (Kind == TEXT("scope")) Holders.Add(TEXT("scope"));
	else if (Kind == TEXT("roster") && Event.HasTypedField<EJson::Array>(TEXT("roster")))
	{
		for (const auto& V : Arr(Event, TEXT("roster"))) if (V->Type == EJson::String) Holders.AddUnique(V->AsString());
		Sort(Holders);
	}
	else if (Kind == TEXT("person"))
	{
		Holders = FContext::EventPeople(Root, Event);
		if (Holders.IsEmpty()) return TEXT("missing_event_field");
	}
	else Holders.Add(Str(Event, TEXT("actor")));
	return Holders.ContainsByPredicate([](const FString& Holder) { return !Id(Holder); }) ? TEXT("missing_event_field") : nullptr;
}

static bool Consider(FContext& C, const FString& Key, const FRow& Trigger, const FRow& Event, const FString& Holder, const FString& Group, bool bAlone)
{
	const FString Row = Key + TEXT("/") + Holder + Group, As = Runner(Trigger, Holder);
	const auto Known = ProgressOf(*C.Root, Trigger, Row);
	if (Spent(Trigger, Known.Get())) return true;
	FString Refusal;
	const auto Verdict = WaitingOf(Known.Get(), Trigger) ? EVerdict::Open : Qualifies(C, Trigger, Row, As, Event, Refusal);
	if (Verdict == EVerdict::No) return true;
	if (Verdict == EVerdict::Yes) return Hit(C, Key, Trigger, Row, Holder, As, Event, bAlone);
	// The condition is fine, it only comes behind work that has used this page up.
	if (IsNotNow(Refusal, bAlone)) return C.Fail(Refusal);
	return Wait(C, Key, Trigger, Row, Holder, Event, Refusal);
}

/** Ask again about the first waiting event of each progress. */
static bool Resume(FContext& C, FWakePage& Page)
{
	const FRow* Rows = Family(*C.Root, TEXT("trigger_progress"));
	if (!Rows) return true;
	TArray<FString> Due;
	for (const auto& Pair : Rows->Values) if (AsRow(Pair.Value)->HasField(TEXT("retry_at")) && Int(*AsRow(Pair.Value), TEXT("retry_at")) <= C.Now) Due.Add(FString(*Pair.Key));
	Sort(Due);
	for (const FString& Row : Due)
	{
		const FString Key = TriggerOf(Row);
		while (Page.Left())
		{
			const auto Trigger = Hold(*C.Root, TEXT("triggers"), Key);
			const auto Known = Trigger ? ProgressOf(*C.Root, *Trigger, Row) : nullptr;
			if (!Known || !WaitingOf(Known.Get(), *Trigger) || Int(*Known, TEXT("retry_at")) > C.Now) break;
			const auto Event = Arr(*Known, TEXT("waiting"))[0]->AsObject();
			const FString Holder = Str(*Known, TEXT("holder")), As = Runner(*Trigger, Holder);
			const bool bDone = Page.Do([&]
			{
				TGuardValue<int64> Round(C.Chain, Int(*Event, Chained) + 1);
				FString Refusal;
				const auto Verdict = Spent(*Trigger, Known.Get()) ? EVerdict::No : Qualifies(C, *Trigger, Row, As, *Event, Refusal);
				if (Verdict == EVerdict::Open && Page.MustWait(Refusal)) return C.Fail(Refusal);
				FRow& Next = Begin(C, Key, *Trigger, Row);
				if (Verdict == EVerdict::Open)
				{
					const int64 Tries = Int(Next, TEXT("tries")) + 1;
					Next.SetNumberField(TEXT("tries"), Tries);
					Next.SetNumberField(TEXT("retry_at"), Later(C.Now, Tries));
					return true;
				}
				auto Waiting = Arr(Next, TEXT("waiting"));
				Waiting.RemoveAt(0);
				if (Waiting.Num()) Next.SetArrayField(TEXT("waiting"), Waiting);
				else for (const TCHAR* Name : {TEXT("waiting"), TEXT("tries"), TEXT("retry_at"), TEXT("trigger"), TEXT("holder")}) Next.RemoveField(Name);
				if (Verdict == EVerdict::Yes) return Hit(C, Key, *Trigger, Row, Holder, As, *Event, Page.bAlone);
				if (Waiting.IsEmpty() && Arr(Next, TEXT("hits")).IsEmpty() && !Int(Next, TEXT("fired"))) Mutable(C, TEXT("trigger_progress")).RemoveField(Row);
				return true;
			});
			if (!bDone) return C.Error.IsEmpty();
		}
	}
	return true;
}

/** Close windows that ended without another event, so nobody has to ring again for the bells to go dark. One blast may
 * have begun hundreds of them, so each takes its place on the page like any other work. */
static bool Lapse(FContext& C, FWakePage& Page)
{
	const FRow* Rows = Family(*C.Root, TEXT("trigger_progress"));
	if (!Rows) return true;
	TArray<FString> Over;
	for (const auto& Pair : Rows->Values)
	{
		const FRow& Known = *AsRow(Pair.Value);
		const auto Trigger = Hold(*C.Root, TEXT("triggers"), TriggerOf(FString(*Pair.Key)));
		if (!Trigger || !IsCurrent(Known, *Trigger) || WaitingOf(&Known, *Trigger)) continue;
		const int64 End = EndOf(Arr(Known, TEXT("hits")), *Trigger);
		if (End >= 0 && End < C.Now) Over.Add(FString(*Pair.Key));
	}
	Sort(Over);
	for (const FString& Row : Over)
	{
		if (!Page.Left()) break;
		const bool bDone = Page.Do([&]
		{
			const FString Key = TriggerOf(Row);
			const auto Known = Hold(*C.Root, TEXT("trigger_progress"), Row);
			const auto Trigger = Hold(*C.Root, TEXT("triggers"), Key);
			auto Hits = HitsOf(Known.Get(), *Trigger);
			int64 Chain = 0;
			for (const auto& Hit : Hits) Chain = FMath::Max(Chain, Int(*Hit->AsObject(), Chained));
			Trim(Hits, *Trigger, C.Now);
			if (Hits.IsEmpty() && !Int(*Known, TEXT("fired"))) Mutable(C, TEXT("trigger_progress")).RemoveField(Row);
			else Ensure(Mutable(C, TEXT("trigger_progress")), Row).SetArrayField(TEXT("hits"), Hits);
			FRow Note;
			Note.SetStringField(TEXT("trigger"), Key);
			Note.SetStringField(TEXT("progress"), Row.Mid(Key.Len() + 1));
			Note.SetNumberField(TEXT("count"), Hits.Num());
			TGuardValue<int64> Round(C.Chain, Chain + 1);
			C.Emit(TEXT("trigger_lapsed"), Note);
			return C.Error.IsEmpty();
		});
		if (!bDone) return C.Error.IsEmpty();
	}
	return true;
}

/** Clear what counts for nothing any more, many rows for one unit. */
static void Sweep(FContext& C, FWakePage& Page)
{
	const FRow* Rows = Family(*C.Root, TEXT("trigger_progress"));
	const FRow* All = Family(*C.Root, TEXT("triggers"));
	if (!Rows || !Page.Left()) return;
	TArray<FString> Over;
	for (const auto& Pair : Rows->Values) if (IsOver(*AsRow(Pair.Value), All ? Obj(*All, TriggerOf(FString(*Pair.Key))) : nullptr)) Over.Add(FString(*Pair.Key));
	if (Over.IsEmpty()) return;
	Sort(Over);
	const int32 Units = int32(FMath::Min3<int64>(MaxClearings, Page.Budget, FMath::DivideAndRoundUp(Over.Num(), MaxCleared)));
	FRow& Progress = Mutable(C, TEXT("trigger_progress"));
	for (int32 I = 0; I < FMath::Min(Over.Num(), Units * MaxCleared); ++I) Progress.RemoveField(Over[I]);
	Page.Budget -= Units;
}

/** The next recorded event after Cursor. A reader keeps its events, so a gap needs a repair by hand or a damaged file.
 * It is reported once and never holds up the other work of the scope. */
static TSharedPtr<FRow> NextEvent(FContext& C, FWakePage& Page, const FString& Name, int64& Cursor, int64 End)
{
	const int64 From = Cursor + 1;
	auto Event = Hold(*C.Root, TEXT("history"), LexToString(From));
	if (Event || Cursor >= End) return Event;
	while (!Event && ++Cursor < End) Event = Hold(*C.Root, TEXT("history"), LexToString(Cursor + 1));
	const bool bTold = Page.Do([&]
	{
		Mutable(C, TEXT("readers")).SetNumberField(Name, Cursor);
		FRow Note;
		Note.SetStringField(TEXT("reason"), TEXT("history_unavailable"));
		Note.SetNumberField(TEXT("from"), From);
		Note.SetNumberField(TEXT("to"), Cursor);
		C.Emit(TEXT("trigger_skipped"), Note);
		return C.Error.IsEmpty();
	});
	return bTold ? Event : nullptr;
}

/** The triggers that wait for one kind of event, in the order of their names. */
struct FWaiting
{
	TSharedPtr<FRow> Known;
	TMap<FString, TArray<FString>> ByName;

	const TArray<FString>* For(const FRow& Root, const FString& Event)
	{
		const FRow* Rules = Obj(Root, TEXT("rules"));
		const auto Now = Obj(*Rules, TEXT("triggers")) ? Rules->TryGetField(TEXT("triggers"))->AsObject() : nullptr;
		if (!Now) return nullptr;
		// A unit that defines or stops a trigger leaves another object behind.
		if (Now != Known)
		{
			Known = Now;
			ByName.Reset();
			for (const FString& Key : SortedKeys(*Now)) ByName.FindOrAdd(Str(*Obj(*Now, Key), TEXT("event"))).Add(Key);
		}
		return ByName.Find(Event);
	}
};

// Every position in the log is stored together with the work that it stands for. A plan may define or stop any
// trigger, also its own, so nothing about them is remembered over a unit.
enum class EServed { Done, Moved, Halt };

/** One event for one trigger, holder by holder. Name is the reader that keeps the place. Moved says that a plan has
 * replaced the trigger or the reader, Halt that the page is over or has failed. */
static EServed Serve(FContext& C, FWakePage& Page, const FString& Name, const FString& Key, const FRow& Event)
{
	auto Trigger = Hold(*C.Root, TEXT("triggers"), Key);
	const int64 At = Reader(*C.Root, Name);
	TArray<FString> Holders;
	FString Group, Last;
	if (!Trigger) return EServed::Moved;
	TGuardValue<int64> Round(C.Chain, Int(Event, Chained) + 1);
	const TCHAR* const Why = Concerns(*C.Root, *Trigger, Event, Holders, Group);
	if (Why)
	{
		// The report takes its place on the page too. Many of them may come at once.
		if (!Page.Left()) return EServed::Halt;
		return Page.Do([&] { return Skip(C, Key, Event, Why); }) ? EServed::Done : EServed::Halt;
	}
	const FString Before = Place(*C.Root, Name);
	if (Before.StartsWith(Key + TEXT("/"), ESearchCase::CaseSensitive)) Last = Before.Mid(Key.Len() + 1);
	for (const FString& Holder : Holders)
	{
		if (!Last.IsEmpty() && Holder.Compare(Last, ESearchCase::CaseSensitive) <= 0) continue;
		if (!Page.Left()) return EServed::Halt;
		const FString Here = Key + TEXT("/") + Holder;
		if (!Page.Do([&]
		{
			SetPlace(C, Name, Here);
			return Consider(C, Key, *Trigger, Event, Holder, Group, Page.bAlone);
		})) return EServed::Halt;
		// The plan may have stopped the trigger, changed it, or taken the reader away with the last one.
		const auto Now = Hold(*C.Root, TEXT("triggers"), Key);
		if (Reader(*C.Root, Name) != At || Place(*C.Root, Name) != Here) return EServed::Moved;
		// A new pattern begins with the next event. New actions count for the rest of this one.
		if (!Now || Int(*Now, TEXT("pattern")) != Int(*Trigger, TEXT("pattern"))) break;
		Trigger = Now;
	}
	return EServed::Done;
}

/** A trigger that began in the past reads alone until it has caught up with the others. */
static bool CatchUp(FContext& C, FWakePage& Page, const FString& Key)
{
	const FString Name = ReaderKey(Key);
	while (Page.Left())
	{
		const auto Trigger = Hold(*C.Root, TEXT("triggers"), Key);
		int64 Own = Reader(*C.Root, Name);
		const int64 Cursor = Reader(*C.Root, Shared);
		if (!Trigger || Own < 0) return true;
		if (Own >= Cursor)
		{
			// Join only between two events of the shared reader. Within one it may already be passed over.
			if (Place(*C.Root, Shared).IsEmpty()) Mutable(C, TEXT("readers")).RemoveField(Name);
			return true;
		}
		const auto Event = NextEvent(C, Page, Name, Own, Cursor);
		if (!Event) continue;
		if (Selects(Key, *Trigger, *Event))
		{
			const auto Served = Serve(C, Page, Name, Key, *Event);
			if (Served == EServed::Halt) return C.Error.IsEmpty();
			if (Served == EServed::Moved) continue;
		}
		Mutable(C, TEXT("readers")).SetNumberField(Name, Own + 1);
		SetPlace(C, Name, {});
	}
	return C.Error.IsEmpty();
}

/** One event of the shared reader for every trigger that waits for it. False when the page is over. */
static bool Deliver(FContext& C, FWakePage& Page, FWaiting& Waiting, const FRow& Event, int64 Cursor)
{
	const FString Before = Place(*C.Root, Shared);
	const auto* Waits = Waiting.For(*C.Root, Str(Event, TEXT("event")));
	const TArray<FString> Keys = Waits ? *Waits : TArray<FString>();
	for (const FString& Key : Keys)
	{
		// Go on behind the last trigger that is done, or inside the one whose holders are not all served.
		if (!Before.IsEmpty() && !Before.StartsWith(Key + TEXT("/"), ESearchCase::CaseSensitive) && Key.Compare(Before, ESearchCase::CaseSensitive) <= 0) continue;
		const auto Trigger = Hold(*C.Root, TEXT("triggers"), Key);
		if (!Trigger || Reader(*C.Root, ReaderKey(Key)) >= 0 || Cursor + 1 <= Int(*Trigger, TEXT("since")) || !Selects(Key, *Trigger, Event)) continue;
		const auto Served = Serve(C, Page, Shared, Key, Event);
		if (Served == EServed::Halt) return false;
		if (Served == EServed::Moved) return true;
		SetPlace(C, Shared, Key);
	}
	Mutable(C, TEXT("readers")).SetNumberField(Shared, Cursor + 1);
	SetPlace(C, Shared, {});
	return true;
}

bool React(FWakePage& Page)
{
	FContext& C = Page.C;
	if (C.bResolvedIntent) return true;
	// No trigger has caused the work before this one.
	if (!Page.bAlone) C.Settled(0);
	const int64 End = Latest(*C.Root);
	if (const FRow* All = Family(*C.Root, TEXT("triggers")); All && All->Values.Num())
	{
		if (Reader(*C.Root, Shared) < 0)
		{
			// Somebody dropped the reader. It starts again at the present.
			Mutable(C, TEXT("readers")).SetNumberField(Shared, End);
			SetPlace(C, Shared, {});
		}
		for (const FString& Key : SortedKeys(*All))
			if (Reader(*C.Root, ReaderKey(Key)) >= 0 && !CatchUp(C, Page, Key)) return false;
		FWaiting Waiting;
		while (Page.Left())
		{
			int64 Cursor = Reader(*C.Root, Shared);
			if (Cursor < 0 || Cursor >= End) break;
			const auto Event = NextEvent(C, Page, Shared, Cursor, End);
			if (Event && !Deliver(C, Page, Waiting, *Event, Cursor)) break;
		}
		const int64 Read = Reader(*C.Root, Shared);
		if (!Page.Left()) return C.Error.IsEmpty();
		if (!Resume(C, Page) || ((Read < 0 || Read >= End) && !Lapse(C, Page))) return false;
	}
	if (const FRow* Owed = Family(*C.Root, TEXT("trigger_owed")))
		for (const FString& Name : SortedKeys(*Owed))
		{
			const auto Claim = Hold(*C.Root, TEXT("trigger_owed"), Name);
			if (!Page.Left()) break;
			if (!Claim || Int(*Claim, TEXT("retry_at")) > C.Now) continue;
			if (!Page.Do([&] { return Settle(C, Name, *Claim, Page.bAlone); })) return C.Error.IsEmpty();
		}
	Sweep(C, Page);
	return true;
}

void Prune(FESGContext& C, int64 Before, Retention::FBudget& Budget)
{
	const FRow* All = Family(*C.Root, TEXT("triggers"));
	Retention::Drop(C, TEXT("rules"), TEXT("trigger_progress"), Budget, [&](const FString& Row, const FRow& Known)
	{
		const FRow* Trigger = All ? Obj(*All, TriggerOf(Row)) : nullptr;
		if (IsOver(Known, Trigger)) return true;
		// "once" has to remember that it fired, and a beginning is no finished record.
		return Str(*Trigger, TEXT("repeat")) == TEXT("always") && Retention::Ended(Known, Before, TEXT("at")) &&
			!WaitingOf(&Known, *Trigger) && HitsOf(&Known, *Trigger).IsEmpty();
	});
}

int64 NextDue(const FJsonObject& Root, int64 Now)
{
	int64 First = -1;
	auto Least = [&](int64 At) { if (First < 0 || At < First) First = At; };
	if (const FRow* Owed = Family(Root, TEXT("trigger_owed")))
		for (const auto& Pair : Owed->Values) Least(Int(*AsRow(Pair.Value), TEXT("retry_at")));
	const FRow* All = Family(Root, TEXT("triggers"));
	// Waiting events are due since they happened. The same answer every time lets the alarm see that a wake is stuck.
	const FRow* History = Family(Root, TEXT("history"));
	auto Since = [&](int64 Seq) { const FRow* Event = History ? Obj(*History, LexToString(Seq)) : nullptr; return Event ? FMath::Min(Now, Int(*Event, TEXT("at"))) : int64(0); };
	const int64 End = Latest(Root);
	if (const FRow* Rows = Family(Root, TEXT("trigger_progress")))
		for (const auto& Pair : Rows->Values)
		{
			const FRow& Known = *AsRow(Pair.Value);
			const FRow* Trigger = All ? Obj(*All, TriggerOf(FString(*Pair.Key))) : nullptr;
			// Nobody waits for these rows to leave. Everything that is due longer comes first.
			if (IsOver(Known, Trigger)) { Least(Since(End)); continue; }
			if (!IsCurrent(Known, *Trigger)) continue;
			if (Known.HasField(TEXT("retry_at"))) Least(Int(Known, TEXT("retry_at")));
			else if (const int64 Over = EndOf(Arr(Known, TEXT("hits")), *Trigger); Over >= 0) Least(Over + 1);
		}
	if (!All || All->Values.IsEmpty()) return First;
	const int64 Cursor = Reader(Root, Shared);
	// Events of other kinds may wait. Move on before the reader holds back the cleanup of the log.
	if (Cursor < 0 || End - Cursor > 256) return Since(Cursor + 1);
	TMap<FString, TArray<FString>> ByName;
	for (const auto& Pair : All->Values)
	{
		if (const int64 Own = Reader(Root, ReaderKey(FString(*Pair.Key))); Own >= 0) return Since(Own + 1);
		ByName.FindOrAdd(Str(*AsRow(Pair.Value), TEXT("event"))).Add(FString(*Pair.Key));
	}
	if (History)
		for (int64 Seq = Cursor + 1; Seq <= End; ++Seq)
		{
			const FRow* Event = Obj(*History, LexToString(Seq));
			const auto* Keys = Event ? ByName.Find(Str(*Event, TEXT("event"))) : nullptr;
			if (Keys && Keys->ContainsByPredicate([&](const FString& Key) { return Seq > Int(*Obj(*All, Key), TEXT("since")) && Selects(Key, *Obj(*All, Key), *Event); })) return Since(Seq);
		}
	return First;
}

static bool Inspect(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("trigger")), Holder = Str(A, TEXT("holder"), C.Issuer);
	// The progress of a shared puzzle belongs to nobody. A host may show it to a viewer.
	if ((C.bResolvedIntent || C.VisibleQuestions) && Holder != C.Issuer && !(C.VisibleQuestions && Holder == TEXT("scope"))) return C.Fail(TEXT("private"));
	const auto Trigger = Hold(*C.Root, TEXT("triggers"), Key);
	if (!Trigger) return C.Fail(TEXT("missing_trigger"));
	FString Row = Key + TEXT("/") + Holder;
	if (Arr(A, TEXT("group")).Num() != Arr(*Trigger, TEXT("per")).Num()) return C.Fail(TEXT("invalid_trigger"));
	for (const auto& Part : Arr(A, TEXT("group")))
	{
		if (Label(Part).IsEmpty()) return C.Fail(TEXT("invalid_trigger"));
		Row += TEXT("/") + Label(Part);
	}
	const auto Known = ProgressOf(*C.Root, *Trigger, Row);
	auto Hits = HitsOf(Known.Get(), *Trigger);
	Trim(Hits, *Trigger, C.Now);
	C.Output->SetNumberField(TEXT("value"), Known ? Int(*Known, TEXT("fired")) : 0);
	C.Output->SetNumberField(TEXT("count"), Hits.Num());
	C.Output->SetNumberField(TEXT("need"), Arr(*Trigger, TEXT("order")).Num() ? Arr(*Trigger, TEXT("order")).Num() : Int(*Trigger, TEXT("count"), 1));
	if (const int64 End = EndOf(Hits, *Trigger); End >= 0) C.Output->SetNumberField(TEXT("until"), End);
	if (C.bResolvedIntent || C.VisibleQuestions) return true;
	int64 Owed = 0;
	if (const FRow* Kept = Family(*C.Root, TEXT("trigger_owed")))
		for (const auto& Pair : Kept->Values) Owed += FString(*Pair.Key).StartsWith(Row + TEXT("/"), ESearchCase::CaseSensitive);
	C.Output->SetNumberField(TEXT("owed"), Owed);
	C.Output->SetNumberField(TEXT("waiting"), WaitingOf(Known.Get(), *Trigger));
	return true;
}

/** Progress that a player may see: the own one, and the shared one of a trigger that is visible to all. */
static bool Show(FContext& C, const FRow&)
{
	auto Out = MakeShared<FRow>();
	const FRow* All = Family(*C.Root, TEXT("triggers"));
	const FRow* Rows = Family(*C.Root, TEXT("trigger_progress"));
	if (All)
		for (const auto& Pair : All->Values)
		{
			const FRow& Trigger = *AsRow(Pair.Value);
			const FString Audience = Str(Trigger, TEXT("visible"));
			if (Audience != TEXT("holder") && Audience != TEXT("all")) continue;
			auto Entry = MakeShared<FRow>();
			const int64 Need = Arr(Trigger, TEXT("order")).Num() ? Arr(Trigger, TEXT("order")).Num() : Int(Trigger, TEXT("count"), 1);
			Entry->SetNumberField(TEXT("need"), Need);
			auto Progress = MakeShared<FRow>();
			for (const FString& Holder : {C.Issuer, FString(TEXT("scope"))})
			{
				if (!Rows || (Holder == TEXT("scope") && Audience != TEXT("all"))) continue;
				const FString Start = FString(*Pair.Key) + TEXT("/") + Holder;
				for (const auto& Known : Rows->Values)
				{
					if (!FString(*Known.Key).StartsWith(Start, ESearchCase::CaseSensitive) || (FString(*Known.Key).Len() > Start.Len() && FString(*Known.Key)[Start.Len()] != TEXT('/')) ||
						IsOver(*AsRow(Known.Value), &Trigger)) continue;
					auto Hits = HitsOf(AsRow(Known.Value), Trigger);
					Trim(Hits, Trigger, C.Now);
					auto Row = MakeShared<FRow>();
					Row->SetNumberField(TEXT("count"), Hits.Num());
					Row->SetNumberField(TEXT("fired"), Int(*AsRow(Known.Value), TEXT("fired")));
					if (const int64 End = EndOf(Hits, Trigger); End >= 0) Row->SetNumberField(TEXT("until"), End);
					Progress->SetObjectField(FString(*Known.Key).Mid(Start.Len() + 1).IsEmpty() ? FString(TEXT("all")) : FString(*Known.Key).Mid(Start.Len() + 1), Row);
				}
			}
			Entry->SetObjectField(TEXT("progress"), Progress);
			Out->SetObjectField(Pair.Key, Entry);
		}
	C.Output->SetObjectField(TEXT("triggers"), Out);
	return true;
}

/** The host settles one owed plan now or writes it off. */
static bool Resolve(FContext& C, const FRow& A)
{
	const FString Name = Str(A, TEXT("owed"));
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	const auto Claim = Hold(*C.Root, TEXT("trigger_owed"), Name);
	if (!Claim) return C.Fail(TEXT("missing_claim"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("forfeit")})) return C.Fail(TEXT("invalid_trigger"));
	if (Bool(A, TEXT("forfeit")))
	{
		Mutable(C, TEXT("trigger_owed")).RemoveField(Name);
		FRow Note;
		for (const TCHAR* Part : {TEXT("trigger"), TEXT("holder"), TEXT("causes"), TEXT("reason")}) Note.SetField(Part, Claim->TryGetField(Part));
		C.Emit(TEXT("trigger_forfeited"), Note);
		return C.Error.IsEmpty();
	}
	if (!Settle(C, Name, *Claim)) return false;
	const auto Left = Hold(*C.Root, TEXT("trigger_owed"), Name);
	return !Left || C.Fail(Str(*Left, TEXT("reason")));
}
}

void RegisterESGTriggers()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_trigger"), &ESG::Triggers::Define, TEXT("host trigger:id event:id revision:int actions:steps filter:object? holder:actor|person|roster|scope? per:array? count:count? distinct:text? order:array? by:text? within:count? keep:count? repeat:once|always? count_when:condition? after:int? visible:holder|all|host? > revision:int after:int"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_trigger_rename"), &ESG::Triggers::Rename, TEXT("host trigger:id to:id > count:int"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_trigger_stop"), &ESG::Triggers::Define, TEXT("host trigger:id forfeit:bool?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_trigger_read"), &ESG::Triggers::Inspect, TEXT("live trigger:id holder:id? group:array? > value:int count:int need:int until:int? owed:int? waiting:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_triggers_view"), &ESG::Triggers::Show, TEXT("view live > triggers:object"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_trigger_resolve"), &ESG::Triggers::Resolve, TEXT("host owed:text forfeit:bool?"));
}
