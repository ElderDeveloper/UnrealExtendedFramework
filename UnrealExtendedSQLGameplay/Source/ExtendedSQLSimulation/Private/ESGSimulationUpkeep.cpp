// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationUpkeep.h"
#include "ESGAlarm.h"
#include "ESGSimulationAgents.h"
#include "ESGSimulationNeeds.h"
#include "ESGSimulationPlaces.h"
#include "ESGSimulationProduction.h"
#include "ESGSimulationScenes.h"

// Everything that becomes due by itself. One page takes the earliest pieces of work in the order of their
// logical ticks, settles each one on its own and leaves the rest for the next page. So the same world comes
// out of 15 or 120 updates per second, and one broken record never holds up the others.
namespace ESG::Simulation
{
/** Pieces of work that one page settles at most. */
static constexpr int32 MaxPage = 64;

/** The order of different work at the same tick. What ends comes before what arrives. */
enum class EDue : uint8 { Clearing, Expiry, Hold, Deadline, Offer, Queue, Need, Finish, Rest, Arrival, Happening, Program, Wake, Owed };

struct FDue
{
	int64 At = 0;
	EDue Kind = EDue::Wake;
	int64 Priority = 0;
	FString Line;
	int64 Sequence = 0;
	FString Key, Part;

	bool operator<(const FDue& R) const
	{
		if (At != R.At) return At < R.At;
		if (Kind != R.Kind) return Kind < R.Kind;
		if (Priority != R.Priority) return Priority > R.Priority;
		if (const int32 Order = Line.Compare(R.Line, ESearchCase::CaseSensitive)) return Order < 0;
		if (Sequence != R.Sequence) return Sequence < R.Sequence;
		if (const int32 Order = Key.Compare(R.Key, ESearchCase::CaseSensitive)) return Order < 0;
		return Part.Compare(R.Part, ESearchCase::CaseSensitive) < 0;
	}
};

/** Collects the work that is due and remembers when the next would be. A row is out after one number if it is
 * neither. That matters, because every update looks at every row that could become due. */
struct FSink
{
	/** Where the due work goes. Nothing when only the next tick is asked for. */
	TArray<FDue>* Work = nullptr;
	int64 Through = -1;
	int64 Next = -1;
	/** The row that is due next. Without a name somebody else has looked at its family before. */
	EDue NextKind = EDue::Wake;
	FString NextKey;

	bool Cares(int64 At) const { return (Work && At <= Through) || Next < 0 || At < Next; }
	void Expect(int64 At, EDue Kind, const FString& Key)
	{
		if (At < 0 || (Next >= 0 && At >= Next)) return;
		Next = At;
		NextKind = Kind;
		NextKey = Key;
	}
	void Add(int64 At, EDue Kind, const FString& Key, const FString& Part = {}, int64 Sequence = 0, int64 Priority = 0, const FString& Line = {})
	{
		if (!Work || At > Through) return Expect(At, Kind, Key);
		FDue& Item = Work->AddDefaulted_GetRef();
		Item.At = At;
		Item.Kind = Kind;
		Item.Priority = Priority;
		Item.Line = Line;
		Item.Sequence = Sequence;
		Item.Key = Key;
		Item.Part = Part;
	}
};

/** Names of the numbers that decide whether a row is due. */
struct FFields
{
	const FString Due = TEXT("due"), Until = TEXT("until"), Retry = TEXT("retry_at"), Needs = TEXT("needs"), Route = TEXT("route"), Deadline = TEXT("deadline"), Ends = TEXT("ends_at"), Next = TEXT("next"), Token = TEXT("token");
	static const FFields& Get() { static const FFields Fields; return Fields; }
};
static int64 Later(const FRow& Row, int64 At) { return FMath::Max(At, Quick(Row, FFields::Get().Retry, At)); }

static int64 PresentTick = -1;
int64 Present(const FContext& C) { return PresentTick >= 0 ? PresentTick : C.Now; }
FAtTick::FAtTick(FContext& C, int64 Tick) : Clock(PresentTick, Present(C)), Stamp(C.Now, Tick) {}

static void WakeOf(const FRow& Root, const FRow* Agents, const FString& Agent, const FRow& Plan, FSink& Sink)
{
	const FRow* W = Agents ? Obj(*Agents, Agent) : nullptr;
	if (W && Plan.HasField(FFields::Get().Token) && !ScheduleOf(Root, Agent)) return;
	// A schedule without its agent is swept away at once.
	const int64 At = W ? Later(*W, Quick(*W, FFields::Get().Due)) : 0;
	if (!Sink.Cares(At) || (W && (IsHeld(*W) || Asleep(Root, Agent, *W)))) return;
	Sink.Add(At, EDue::Wake, Agent, {}, Int(Plan, TEXT("sequence")), Int(Plan, TEXT("priority")), Str(Plan, TEXT("line"), Agent));
}

static void AgentWork(const FString& Agent, const FRow& W, FSink& Sink)
{
	const FFields& Fields = FFields::Get();
	const FValue *Needs = W.Values.Find(*Fields.Needs), *Way = W.Values.Find(*Fields.Route), *Ends = W.Values.Find(*Fields.Ends);
	if ((!Needs && !Way && !Ends) || Bool(W, TEXT("retired"))) return;
	if (Ends && !IsHeld(W)) Sink.Add(Later(W, FMath::Max<int64>(0, Quick(Ends, 0))), EDue::Rest, Agent);
	if (const FRow* All = Needs ? AsRow(*Needs) : nullptr)
		for (const auto& Pair : All->Values)
			if (const FRow* Need = AsRow(Pair.Value))
				if (const int64 At = Quick(*Need, Fields.Due, -1); At >= 0 && Sink.Cares(At)) Sink.Add(At, EDue::Need, Agent, FString(*Pair.Key));
	const FRow* Route = Way ? AsRow(*Way) : nullptr;
	if (Route && !IsHeld(W) && (Bool(*Route, TEXT("auto")) || Bool(*Route, TEXT("partial")))) Sink.Add(Later(W, Int(*Route, TEXT("end"))), EDue::Arrival, Agent);
}
static void TicketWork(const FString& Key, const FRow& T, FSink& Sink)
{
	const int64 At = Quick(T, FFields::Get().Until);
	if (!Sink.Cares(At) || IsHeld(T)) return;
	const FString State = Str(T, TEXT("state"));
	if (State != TEXT("waiting") && State != TEXT("reserved") && State != TEXT("occupied")) return;
	// A refused grant is tried again later, too. That does not move the end of the wait.
	Sink.Add(T.HasField(TEXT("stalled")) ? Later(T, At) : At, EDue::Expiry, Key, {}, Int(T, TEXT("sequence")));
}
static void PlaceWork(const FString& Key, const FRow& Place, FSink& Sink)
{
	if (Bool(Place, TEXT("fenced")) && !IsHeld(Place)) Sink.Add(Later(Place, Int(Place, TEXT("changed_at"))), EDue::Clearing, Key);
}
static void JobWork(const FString& Key, const FRow& J, FSink& Sink)
{
	const FFields& Fields = FFields::Get();
	const int64 Due = Quick(J, Fields.Due, -1), End = Quick(J, Fields.Ends, Quick(J, Fields.Deadline, -1));
	if (!(Due >= 0 && Sink.Cares(Due)) && !(End >= 0 && Sink.Cares(End))) return;
	const FString State = Str(J, TEXT("state"));
	if (IsHeld(J)) return;
	if (State == TEXT("running") && Bool(J, TEXT("auto"))) Sink.Add(Later(J, FMath::Max<int64>(0, Due)), EDue::Finish, Key);
	if (State == TEXT("offered") && End >= 0) Sink.Add(Later(J, End), EDue::Offer, Key);
}
static void SceneWork(const FString& Key, const FRow& S, FSink& Sink)
{
	bool bDeadline = false;
	if (const int64 At = SceneDue(S, bDeadline); At >= 0) Sink.Add(At, bDeadline ? EDue::Deadline : EDue::Program, Key);
}
static void StreamWork(const FString& Key, const FRow& Stream, FSink& Sink)
{
	int64 First = -1;
	Each(Obj(Stream, TEXT("holds")), [&](const FString&, const FRow& Claim) { if (const int64 At = Int(Claim, TEXT("until")); First < 0 || At < First) First = At; });
	if (First >= 0 && !IsHeld(Stream)) Sink.Add(Later(Stream, First), EDue::Hold, Key);
}
static void HappeningWork(const FString& Key, const FRow& H, FSink& Sink) { if (const int64 At = HappeningDue(H); At >= 0) Sink.Add(At, EDue::Happening, Key); }
static void DebtWork(const FString& Key, const FRow& Debt, FSink& Sink) { if (!IsHeld(Debt)) Sink.Add(Quick(Debt, FFields::Get().Retry), EDue::Owed, Key); }

/** The families whose rows answer for themselves. Agents, and the queue as a whole, need a look at other rows too. */
struct FSource
{
	const TCHAR* Family;
	/** Some kind of work of this family. */
	EDue Kind;
	void (*Collect)(const FString&, const FRow&, FSink&);
};
static const FSource WorkSources[] = {{TEXT("tickets"), EDue::Expiry, &TicketWork}, {TEXT("buckets"), EDue::Clearing, &PlaceWork}, {TEXT("jobs"), EDue::Offer, &JobWork},
	{TEXT("scenes"), EDue::Deadline, &SceneWork}, {TEXT("production"), EDue::Hold, &StreamWork}, {TEXT("happenings"), EDue::Happening, &HappeningWork}, {TEXT("owed"), EDue::Owed, &DebtWork}};

static TSharedPtr<FRow> FamilyRows(const FRow& Root, const TCHAR* Family)
{
	const FRow* State = Obj(Root, TEXT("simulation"));
	const FRow* From = State && FCString::Strcmp(Family, TEXT("buckets")) == 0 ? &BankOf(Root) : State;
	return From && Obj(*From, Family) ? From->TryGetField(Family)->AsObject() : nullptr;
}

/** When a family of a committed world is due next. Such a family never changes any more, the next commit that
 * touches it brings another one. So people who stand in line for an hour cost nothing until something happens. */
struct FKnownFamily
{
	TWeakPtr<FRow> Rows, Places;
	int64 Next = -1, Line = -1;
	bool bNext = false, bLine = false;
};
static TMap<const FRow*,FKnownFamily> KnownFamilies;
/** A check wants to see for itself. */
static bool bLookEverywhere = false;

static const FKnownFamily* KnownOf(const TSharedPtr<FRow>& Family)
{
	const FKnownFamily* Known = Family && !bLookEverywhere ? KnownFamilies.Find(Family.Get()) : nullptr;
	return Known && Known->Rows.Pin() == Family ? Known : nullptr;
}
static FKnownFamily& Remember(const TSharedPtr<FRow>& Family)
{
	if (KnownFamilies.Num() > 128)
		for (auto It = KnownFamilies.CreateIterator(); It; ++It) if (!It.Value().Rows.IsValid()) It.RemoveCurrent();
	FKnownFamily& Known = KnownFamilies.FindOrAdd(Family.Get());
	if (Known.Rows.Pin() != Family) Known = FKnownFamily();
	Known.Rows = Family;
	return Known;
}

/** Only the alarm looks at committed rows. A plan may still change what it reads, so it adds nothing to what is known. */
static void SourceWork(const FRow& Root, const FSource& Source, FSink& Sink, bool bCommitted)
{
	const TSharedPtr<FRow> Family = FamilyRows(Root, Source.Family);
	if (!Family) return;
	const FKnownFamily* Known = KnownOf(Family);
	if (Known && Known->bNext && (Known->Next < 0 || !Sink.Work || Known->Next > Sink.Through)) return Sink.Expect(Known->Next, Source.Kind, {});
	FSink Own{Sink.Work, Sink.Through};
	Each(&*Family, [&](const FString& Key, const FRow& Row) { Source.Collect(Key, Row, Own); });
	Sink.Expect(Own.Next, Own.NextKind, Own.NextKey);
	if (!bCommitted) return;
	FKnownFamily& Learned = Remember(Family);
	Learned.bNext = true;
	Learned.Next = Own.Next;
}

/** Line, when set, receives the look itself, so whoever settles it need not look again. */
static void QueueWork(const FRow& Root, FSink& Sink, bool bCommitted = false, FQueue* Line = nullptr)
{
	const TSharedPtr<FRow> Tickets = FamilyRows(Root, TEXT("tickets")), Places = FamilyRows(Root, TEXT("buckets"));
	if (!Tickets || !Places || Tickets->Values.IsEmpty()) return;
	const FKnownFamily* Known = KnownOf(Tickets);
	if (Known && Known->bLine && Known->Places.Pin() == Places && (Known->Line < 0 || !Sink.Work || Known->Line > Sink.Through)) return Sink.Expect(Known->Line, EDue::Queue, {});
	FQueue Queue = LookAtQueue(Root, Line ? MaxPage : 1, Sink.Work ? Sink.Through : -1);
	if (Queue.At >= 0) Sink.Add(Queue.At, EDue::Queue, Queue.Grants.Num() ? Queue.Grants[0] : FString());
	const int64 At = Queue.At;
	if (Line) *Line = MoveTemp(Queue);
	if (!bCommitted) return;
	FKnownFamily& Learned = Remember(Tickets);
	Learned.bLine = true;
	Learned.Places = Places;
	Learned.Line = At;
}

static void WakeWork(const FRow& Root, FSink& Sink)
{
	const FRow* Agents = Rows(Root, TEXT("agents"));
	Each(Rows(Root, TEXT("wakes")), [&](const FString& Agent, const FRow& Plan) { WakeOf(Root, Agents, Agent, Plan, Sink); });
}

/** Look at every row that could become due. */
static void Collect(const FRow& Root, FSink& Sink, bool bCommitted = false, FQueue* Line = nullptr)
{
	WakeWork(Root, Sink);
	Each(Rows(Root, TEXT("agents")), [&](const FString& Agent, const FRow& W) { AgentWork(Agent, W, Sink); });
	for (const FSource& Source : WorkSources) SourceWork(Root, Source, Sink, bCommitted);
	QueueWork(Root, Sink, bCommitted, Line);
}

int64 NextDue(const FRow& Root, int64 Now)
{
	FSink Sink;
	Collect(Root, Sink);
	return Sink.Next;
}

int64 NextOfCommitted(const FRow& Root, int64 Now)
{
	FSink Sink;
	Collect(Root, Sink, IsInGameThread());
	return Sink.Next;
}

FString FirstWake(const FRow& Root)
{
	const FRow* Agents = Rows(Root, TEXT("agents"));
	if (!Agents) return {};
	auto Look = [&](FSink& Sink) { Each(Rows(Root, TEXT("wakes")), [&](const FString& Agent, const FRow& Plan) { if (Obj(*Agents, Agent)) WakeOf(Root, Agents, Agent, Plan, Sink); }); };
	FSink First;
	Look(First);
	if (First.Next < 0) return {};
	// Only those of the first tick need the whole order.
	TArray<FDue> Work;
	FSink Sink{&Work, First.Next};
	Look(Sink);
	Work.Sort();
	return Work.Num() ? Work[0].Key : FString();
}

bool Overloaded(const FContext& C)
{
	const FRow* State = Obj(*C.Root, TEXT("simulation"));
	const int64 Most = State ? Int(*State, TEXT("overload")) : 0;
	if (Most <= 0) return false;
	const int64 First = NextDue(*C.Root, Present(C));
	return First >= 0 && Present(C) - First > Most;
}

void RunOrOwe(FContext& C, const TCHAR* Kind, const FString& Name, const TArray<FValue>& Steps, const FString& Author, const FRow& Names)
{
	if (Steps.IsEmpty() || !C.Error.IsEmpty()) return;
	// They draw the same numbers whenever they run, so nobody gains from refusing them for a while.
	const FString Fate = PartOf(C, Kind);
	FString Refusal;
	{
		const FOccasion Own(C, Fate);
		if (C.Attempt([&] { return Authored(C, Steps, Author, Names); }, Refusal)) return;
	}
	FRow& State = Header(C);
	const int64 Number = Int(State, TEXT("owed_sequence")) + 1;
	State.SetNumberField(TEXT("owed_sequence"), Number);
	const FString Key = FString(Kind) + TEXT("|") + Name + TEXT("|") + LexToString(Number);
	FRow& Debt = Edit(C, TEXT("owed"), Key);
	Debt.SetArrayField(TEXT("steps"), Steps);
	Debt.SetStringField(TEXT("issuer"), Author.IsEmpty() ? C.Issuer : Author);
	Debt.SetObjectField(TEXT("names"), Clone(Names));
	Debt.SetStringField(TEXT("occasion"), Fate);
	if (C.bResolvedIntent) Debt.SetBoolField(TEXT("guest"), true);
	Debt.SetStringField(TEXT("kind"), Kind);
	Debt.SetStringField(TEXT("id"), Name);
	Debt.SetNumberField(TEXT("since"), C.Now);
	// A page without room says nothing about the steps. They get a page of their own.
	if (IsNotNow(Refusal, false)) Debt.SetNumberField(TEXT("retry_at"), Present(C));
	else Stall(C, TEXT("steps"), Key, Debt, Refusal);
}

static const TCHAR* FamilyOf(EDue Kind)
{
	switch (Kind)
	{
	case EDue::Clearing: return TEXT("buckets");
	case EDue::Expiry: case EDue::Queue: return TEXT("tickets");
	case EDue::Hold: return TEXT("production");
	case EDue::Deadline: case EDue::Program: return TEXT("scenes");
	case EDue::Offer: case EDue::Finish: return TEXT("jobs");
	case EDue::Happening: return TEXT("happenings");
	case EDue::Owed: return TEXT("owed");
	default: return TEXT("agents");
	}
}
static const TCHAR* NameOf(EDue Kind)
{
	switch (Kind)
	{
	case EDue::Clearing: return TEXT("place");
	case EDue::Expiry: case EDue::Queue: return TEXT("ticket");
	case EDue::Hold: return TEXT("production");
	case EDue::Deadline: case EDue::Program: return TEXT("scene");
	case EDue::Offer: case EDue::Finish: return TEXT("job");
	case EDue::Happening: return TEXT("happening");
	case EDue::Owed: return TEXT("steps");
	default: return TEXT("agent");
	}
}

static bool PayDebt(FContext& C, const FString& Key)
{
	const auto Debt = Hold(*C.Root, TEXT("owed"), Key);
	if (!Debt) return true;
	const FRow* Names = Obj(*Debt, TEXT("names"));
	DropRow(C, TEXT("owed"), Key);
	const FOccasion Own(C, Str(*Debt, TEXT("occasion"), C.Request));
	TGuardValue<bool> Restriction(C.bResolvedIntent, Bool(*Debt, TEXT("guest")));
	return Authored(C, Arr(*Debt, TEXT("steps")), Str(*Debt, TEXT("issuer")), Names ? *Names : FRow());
}

/** Settle one piece of work. The context stands at its logical tick. */
static bool SettleItem(FContext& C, const FDue& Item, const FQueue& Line, int32 Room, int32& Units)
{
	switch (Item.Kind)
	{
	case EDue::Clearing: ClearPlace(C, Item.Key, 16); return C.Error.IsEmpty();
	case EDue::Expiry: return EndTicket(C, Item.Key, TEXT("expired"));
	case EDue::Hold: return SettleHolds(C, Item.Key);
	case EDue::Deadline: return ResolveScene(C, Item.Key, TEXT("timeout"));
	case EDue::Offer: return ExpireOffer(C, Item.Key);
	case EDue::Queue:
	{
		// Everybody whom one look at the line can serve at this tick, one after another.
		Units = 0;
		for (int32 I = 0; I < Line.Grants.Num() && I < Room && HasRoom(C); ++I)
		{
			const FRow* T = Find(*C.Root, TEXT("tickets"), Line.Grants[I]);
			const bool bScene = T && T->HasField(TEXT("scene"));
			if (!GrantTicket(C, Line.Grants[I]))
			{
				// The ones before keep their places. Whoever stepped back is no longer in this line.
				if (Units) C.Error.Reset();
				break;
			}
			Overtake(C, Line.Passed[I]);
			++Units;
			// A scene goes on at once and may change the line behind it.
			if (bScene) break;
		}
		Units = FMath::Max(1, Units);
		return C.Error.IsEmpty();
	}
	case EDue::Need: return SettleNeed(C, Item.Key, Item.Part);
	case EDue::Rest:
	{
		// A direct order is over, and no schedule says what comes next.
		if (const FRow* W = Find(*C.Root, TEXT("agents"), Item.Key); W && Bool(*W, TEXT("leaving"))) Retire(C, Item.Key);
		else if (W) SetFree(C, Item.Key, TEXT("idle"), C.Now, TEXT("duty"));
		return C.Error.IsEmpty();
	}
	case EDue::Finish: return FinishJob(C, Item.Key);
	case EDue::Arrival: return FinishRoute(C, Item.Key);
	case EDue::Happening: return SettleHappening(C, Item.Key);
	case EDue::Program:
	{
		Recover(Edit(C, TEXT("scenes"), Item.Key));
		return AdvanceScene(C, Item.Key);
	}
	case EDue::Owed: return PayDebt(C, Item.Key);
	default: return SettleWake(C, Item.Key);
	}
}

/** Work that can be refused after its first change, or that has many witnesses, is tried on its own. The rest
 * finds out before it changes anything. That spares a copy of the family for each piece of work. */
static bool NeedsCare(const FRow& Root, const FDue& Item)
{
	if (Item.Kind == EDue::Need || Item.Kind == EDue::Queue) return false;
	if (Item.Kind == EDue::Wake)
	{
		// A schedule that listens to events stops its triggers when it ends.
		const FRow *Plan = Find(Root, TEXT("wakes"), Item.Key), *W = Find(Root, TEXT("agents"), Item.Key);
		return !Plan || Plan->HasField(TEXT("wake_on")) || (W && Bool(*W, TEXT("leaving")));
	}
	const FRow* T = Item.Kind == EDue::Expiry ? Find(Root, TEXT("tickets"), Item.Key) : nullptr;
	if (!T || T->HasField(TEXT("scene")) || T->HasField(TEXT("fallback"))) return true;
	bool bSteps = false;
	if (const FRow* Costs = Obj(*T, TEXT("costs")))
		for (const auto& Pair : Costs->Values)
			if (const FRow* Place = Allocation::BucketOf(BankOf(Root), FString(*Pair.Key))) bSteps |= Place->HasField(TEXT("unclaim"));
	return bSteps;
}

/** Put a piece of work aside after a refusal, so the others can go on. */
static void SetAside(FContext& C, const FDue& Item, const FString& Refusal)
{
	const TCHAR* Family = FamilyOf(Item.Kind);
	if (Item.Kind == EDue::Wake)
	{
		// The time of the last decision is over. The agent waits instead of doing the old thing for ever.
		const FRow* W = Find(*C.Root, TEXT("agents"), Item.Key);
		if (W && Str(*W, TEXT("duty")) != TEXT("waiting")) SetFree(C, Item.Key, TEXT("waiting"), Item.At, TEXT("stalled"));
	}
	if (!Find(*C.Root, Family, Item.Key)) return;
	if (FCString::Strcmp(Family, TEXT("tickets")) == 0) LetPass(C, Item.Key);
	FRow& Row = Edit(C, Family, Item.Key);
	if (Item.Kind == EDue::Program) Row.SetNumberField(TEXT("resume_at"), Item.At);
	Stall(C, NameOf(Item.Kind), Item.Key, Row, Refusal);
}

struct FPage
{
	int32 Done = 0;
	/** The next due tick of the world after the page. */
	int64 Next = -1;
	TArray<FValue> Decisions;
	TSharedRef<FRow> Stalled = MakeShared<FRow>();
};

/** The due work of one page, the earliest first. */
struct FAgenda
{
	int64 Through = 0;
	bool bWakes = false;
	TArray<FDue> Work;

	/** What was due next when the page began, and every row that has changed since. */
	FSink Later;
	TMap<FString,TSet<FString>> Touched;
	/** The last look at the line in front of the places, and whether tickets or places have changed since. */
	FQueue Line;
	bool bLineChanged = false;

	void Look(const FRow& Root)
	{
		Work.Reset();
		FSink Sink{&Work, Through};
		if (bWakes) WakeWork(Root, Sink);
		else Collect(Root, Sink, false, &Line);
		Later = MoveTemp(Sink);
		Later.Work = nullptr;
		Work.Heapify();
	}

	/** Every row of these keys, as it is now. */
	void LookAt(const FRow& Root, const TMap<FString,TSet<FString>>& Rows_, FSink& Sink) const
	{
		if (const TSet<FString>* Agents = Rows_.Find(TEXT("agents")))
			for (const FString& Agent : *Agents)
			{
				if (const FRow* Plan = Find(Root, TEXT("wakes"), Agent)) WakeOf(Root, Rows(Root, TEXT("agents")), Agent, *Plan, Sink);
				if (const FRow* W = bWakes ? nullptr : Find(Root, TEXT("agents"), Agent)) AgentWork(Agent, *W, Sink);
			}
		if (bWakes) return;
		for (const FSource& Source : WorkSources)
			if (const TSet<FString>* Keys = Rows_.Find(Source.Family))
			{
				const auto All = FamilyRows(Root, Source.Family);
				for (const FString& Key : *Keys) if (const FRow* Row = All ? Obj(*All, Key) : nullptr) Source.Collect(Key, *Row, Sink);
			}
	}

	/** Look only at the rows that have changed. Everybody else keeps the place in the line. */
	void LookAgain(const FRow& Root, const FChanged& Changed)
	{
		auto Has = [&](const TCHAR* Family) { return Changed.In(Family) != nullptr; };
		const bool bQueue = Has(TEXT("tickets")) || Has(TEXT("buckets"));
		Work.RemoveAll([&](const FDue& Item)
		{
			const TSet<FString>* Keys = Changed.In(FamilyOf(Item.Kind));
			return (Item.Kind == EDue::Queue && bQueue) || (Keys && Keys->Contains(Item.Key));
		});
		FSink Sink{&Work, Through};
		LookAt(Root, Changed.Rows, Sink);
		bLineChanged |= bQueue && !bWakes;
		for (const auto& Family : Changed.Rows) Touched.FindOrAdd(Family.Key).Append(Family.Value);
		Work.Heapify();
	}

	/** The next due tick of the whole world after this page. Only the rows that have changed can have moved it, unless
	 * one of them was the next itself. */
	int64 NextAfter(const FRow& Root) const
	{
		if (Work.Num()) return Work[0].At;
		if (Touched.IsEmpty()) return Later.Next;
		const bool bLine = Touched.Contains(TEXT("tickets")) || Touched.Contains(TEXT("buckets"));
		const TSet<FString>* Same = Later.Next < 0 ? nullptr : Touched.Find(FamilyOf(Later.NextKind));
		if (Later.NextKind == EDue::Queue ? bLine : Same && (Later.NextKey.IsEmpty() || Same->Contains(Later.NextKey))) return NextDue(Root, Through);
		FSink Sink = Later;
		LookAt(Root, Touched, Sink);
		if (bLine) QueueWork(Root, Sink);
		return Sink.Next;
	}

	/** Look at the line in front of the places, but not while something is next that comes before it anyway. When a crowd
	 * leaves at the same tick, one look after the last of them is enough. */
	void LookAtLine(const FRow& Root, int64 Tick)
	{
		if (!bLineChanged || (Work.Num() && Work[0].At == Tick && Work[0].Kind < EDue::Queue)) return;
		bLineChanged = false;
		FSink Sink{&Work, Through};
		QueueWork(Root, Sink, false, &Line);
		Work.Heapify();
	}
};

#if WITH_DEV_AUTOMATION_TESTS
static bool bAgendaChecked = false;
void CheckAgenda(bool bOn) { bAgendaChecked = bOn; }
int64 NextByLooking(const FRow& Root)
{
	TGuardValue<bool> Everywhere(bLookEverywhere, true);
	return NextDue(Root, 0);
}

/** A forgotten change would only show as a different order of work. Compare with a look at the whole world. */
static void CheckAgainst(const FRow& Root, const FAgenda& Agenda, const FDue& Last)
{
	TGuardValue<bool> Everywhere(bLookEverywhere, true);
	FAgenda Whole;
	Whole.Through = Agenda.Through;
	Whole.bWakes = Agenda.bWakes;
	Whole.Look(Root);
	auto Names = [](const FAgenda& From)
	{
		TArray<FString> Out;
		for (const FDue& Item : From.Work) Out.Add(FString::Printf(TEXT("%lld|%d|%s|%s"), Item.At, int32(Item.Kind), *Item.Key, *Item.Part));
		Out.Sort();
		return FString::Join(Out, TEXT(" "));
	};
	const FString Has = Names(Agenda), Wants = Names(Whole);
	if (Has != Wants) UE_LOG(LogExtendedSQLGameplay, Error, TEXT("The agenda after %s %s is [%s] instead of [%s]"), NameOf(Last.Kind), *Last.Key, *Has, *Wants);
}
#endif

static bool Drain(FContext& C, int32 Limit, bool bWakes, FPage& Page)
{
	TGuardValue<int64> Clock(PresentTick, C.Now);
	// Behind other steps of the same plan a full page says nothing about the first piece of work either.
	const bool bAlone = C.ActiveStep <= 1 && C.Events.IsEmpty();
	// A large world of the first release gets a little more up to date with every page, also if nobody ever opens it.
	if (int64 Some = 48; IsOldWorld(*C.Root)) Modernize(C, Some, false);
	FAgenda Agenda;
	Agenda.Through = C.Now;
	Agenda.bWakes = bWakes;
	Agenda.Look(*C.Root);
	int32 Units = 1;
	auto Settle = [&](const FDue& Item)
	{
		Units = 1;
		TGuardValue<int64> Stamp(C.Now, FMath::Max<int64>(0, Item.At));
		// The same occasion draws the same numbers, whichever page settles it.
		TGuardValue<FString> Occurrence(C.Request, FString::Printf(TEXT("sim|%s|%s|%s|%lld"), NameOf(Item.Kind), *Item.Key, *Item.Part, Item.At));
		C.Output = MakeShared<FRow>();
		return SettleItem(C, Item, Agenda.Line, Limit - Page.Done, Units);
	};
	while (Page.Done < Limit && Agenda.Work.Num() && HasRoom(C))
	{
		FDue Item;
		Agenda.Work.HeapPop(Item, EAllowShrinking::No);
		FChanged Changed;
		Changed.Rows.FindOrAdd(FamilyOf(Item.Kind)).Add(Item.Key);
		FString Refusal;
		bool bDone = false;
		if (NeedsCare(*C.Root, Item)) bDone = C.Attempt([&] { return Settle(Item); }, Refusal);
		else
		{
			const int32 Before = C.Events.Num();
			bDone = Settle(Item);
			if (!bDone)
			{
				Swap(Refusal, C.Error);
				C.Events.SetNum(Before);
			}
		}
		if (!bDone && IsNotNow(Refusal, bAlone && !Page.Done))
		{
			// Nothing of it has happened. It begins the next page.
			if (Page.Done || !bAlone)
			{
				Page.Next = Item.At;
				return true;
			}
			const TCHAR* Family = FamilyOf(Item.Kind);
			if (Item.Kind == EDue::Queue) LetPass(C, Item.Key);
			if (Find(*C.Root, Family, Item.Key)) StepAside(C, Edit(C, Family, Item.Key), Item.Kind == EDue::Queue ? TEXT("reason") : TEXT("stalled"), Refusal);
			Agenda.LookAgain(*C.Root, Changed);
			Agenda.LookAtLine(*C.Root, Item.At);
			break;
		}
		if (!bDone)
		{
			SetAside(C, Item, Refusal);
			if (!C.Error.IsEmpty()) return false;
			if (Page.Stalled->Values.Num() < 64) Page.Stalled->SetStringField(Item.Key, Refusal);
		}
		else if (bWakes && C.Output->Values.Num()) Page.Decisions.Add(MakeShared<FJsonValueObject>(C.Output));
		Page.Done += bDone ? Units : 1;
		Agenda.LookAgain(*C.Root, Changed);
		Agenda.LookAtLine(*C.Root, Item.At);
#if WITH_DEV_AUTOMATION_TESTS
		if (bAgendaChecked && !Agenda.bLineChanged) CheckAgainst(*C.Root, Agenda, Item);
		// Whoever still waits could not be served before this tick.
		if (bAgendaChecked && !Agenda.bLineChanged && Agenda.Line.At >= 0 && Agenda.Line.At < Item.At)
			UE_LOG(LogExtendedSQLGameplay, Error, TEXT("After %s %s at %lld the line serves %s at %lld"), NameOf(Item.Kind), *Item.Key, Item.At, Agenda.Line.Grants.Num() ? *Agenda.Line.Grants[0] : TEXT("nobody"), Agenda.Line.At);
#endif
	}
	if (bWakes) return C.Error.IsEmpty();
	Page.Next = Agenda.NextAfter(*C.Root);
#if WITH_DEV_AUTOMATION_TESTS
	if (const int64 Whole = bAgendaChecked && !Agenda.bLineChanged ? NextByLooking(*C.Root) : Page.Next; Whole != Page.Next)
		UE_LOG(LogExtendedSQLGameplay, Error, TEXT("The next due tick is %lld instead of %lld"), Page.Next, Whole);
#endif
	return C.Error.IsEmpty();
}

static bool Tick(FContext& C, const FRow& A)
{
	const int64 Limit = Positive(A, TEXT("limit"), 16, MaxPage);
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Limit) return C.Fail(TEXT("invalid_limit"));
	FPage Page;
	if (!Drain(C, int32(Limit), false, Page)) return false;
	const int64 Next = Page.Next;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("count"), Page.Done);
	C.Output->SetNumberField(TEXT("value"), Next);
	C.Output->SetBoolField(TEXT("more"), Next >= 0 && Next <= C.Now);
	C.Output->SetNumberField(TEXT("overdue"), Next >= 0 ? FMath::Max<int64>(0, C.Now - Next) : 0);
	if (Page.Stalled->Values.Num()) C.Output->SetObjectField(TEXT("stalled"), Page.Stalled);
	return true;
}

static bool Dispatch(FContext& C, const FRow& A)
{
	const int64 Limit = Positive(A, TEXT("limit"), 16, MaxPage);
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!Limit) return C.Fail(TEXT("invalid_limit"));
	FPage Page;
	if (!Drain(C, int32(Limit), true, Page)) return false;
	// Not as a step of its own. A page that has asked many questions may have none left.
	TellNextDuty(C, FString());
	C.Output->SetArrayField(TEXT("decisions"), Page.Decisions);
	if (Page.Stalled->Values.Num()) C.Output->SetObjectField(TEXT("stalled"), Page.Stalled);
	return true;
}

static bool Settings(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
	if (!OptionalIntegers(A, {TEXT("overload")}, 0, LastTick)) return C.Fail(TEXT("invalid_settings"));
	if (A.HasField(TEXT("overload"))) Header(C).SetNumberField(TEXT("overload"), Int(A, TEXT("overload")));
	const FRow* State = Obj(*C.Root, TEXT("simulation"));
	C.Output->SetNumberField(TEXT("overload"), State ? Int(*State, TEXT("overload")) : 0);
	return true;
}

/** The host decides about work that waits for it: try it again now, or end it without its steps. */
static bool Resolve(FContext& C, const FRow& A)
{
	const FString Kind = Str(A, TEXT("kind")), Key = Str(A, TEXT("id")), Op = Str(A, TEXT("action"), TEXT("retry"));
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	static const TMap<FString,const TCHAR*> Families = {{TEXT("agent"), TEXT("agents")}, {TEXT("ticket"), TEXT("tickets")}, {TEXT("place"), TEXT("buckets")}, {TEXT("job"), TEXT("jobs")},
		{TEXT("scene"), TEXT("scenes")}, {TEXT("production"), TEXT("production")}, {TEXT("happening"), TEXT("happenings")}, {TEXT("interval"), TEXT("intervals")}, {TEXT("steps"), TEXT("owed")}};
	const TCHAR* const* Family = Families.Find(Kind);
	if (!Family || (Op != TEXT("retry") && Op != TEXT("drop"))) return C.Fail(TEXT("invalid_resolution"));
	const FRow* All = Rows(*C.Root, *Family);
	if (!All || !All->HasField(Key)) return C.Fail(TEXT("unknown_handle"));
	const FRow* Row = Obj(*All, Key);
	if (!Row || IsDamaged(*Family, Key, *Row))
	{
		if (Op == TEXT("retry")) return C.Fail(TEXT("damaged_row"));
		DropRow(C, *Family, Key);
		FreeNames(C);
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("id"), Key);
		return true;
	}
	Recover(Edit(C, *Family, Key));
	if (Op == TEXT("retry"))
	{
		if (Kind == TEXT("steps")) Edit(C, *Family, Key).SetNumberField(TEXT("retry_at"), C.Now);
	}
	else if (Kind == TEXT("agent"))
	{
		StopRoute(C, Key, C.Now, TEXT("waiting"));
		Unschedule(C, Key);
		if (!Asleep(*C.Root, Key, *Find(*C.Root, TEXT("agents"), Key))) SetFree(C, Key, TEXT("idle"), C.Now, TEXT("dropped"));
	}
	else if (Kind == TEXT("ticket"))
	{
		Edit(C, *Family, Key).RemoveField(TEXT("fallback"));
		if (!EndTicket(C, Key, TEXT("cancelled"), TEXT("dropped"))) return false;
	}
	else if (Kind == TEXT("job"))
	{
		if (!DropJob(C, Key)) return false;
	}
	else if (Kind == TEXT("scene"))
	{
		if (!ResolveScene(C, Key, TEXT("cancelled"), TEXT("dropped"))) return false;
	}
	else if (Kind == TEXT("happening"))
	{
		if (!StopHappening(C, Key)) return false;
	}
	else if (Kind == TEXT("steps")) DropRow(C, *Family, Key);
	else if (Kind == TEXT("interval"))
	{
		// What is settled stays settled. The rest never happens.
		Edit(C, *Family, Key).SetBoolField(TEXT("dropped"), true);
		if (Find(*C.Root, TEXT("timelines"), Key)) Table(C, TEXT("timelines")).RemoveField(Key);
		Close(C, *Family, Key);
	}
	else return C.Fail(TEXT("invalid_resolution"));
	C.Output = MakeShared<FRow>();
	C.Output->SetStringField(TEXT("id"), Key);
	return C.Error.IsEmpty();
}

bool RegisterUpkeep()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_tick"), &ESG::Simulation::Tick, TEXT("host limit:count? > count:int value:int more:bool overdue:int stalled:object?"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_dispatch"), &ESG::Simulation::Dispatch, TEXT("host limit:count? > value:int count:int more:bool overdue:int decisions:array stalled:object?"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_settings"), &ESG::Simulation::Settings, TEXT("host overload:int? > overload:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_resolve"), &ESG::Simulation::Resolve, TEXT("host kind:agent|ticket|place|job|scene|production|happening|interval|steps id:text action:retry|drop? > id:text"));
	FESGAlarmSource Alarm;
	Alarm.Next = &NextOfCommitted;
	Alarm.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"simulation_tick","limit":%d})"), Limit); };
	Alarm.Limit = 32;
	RegisterAlarm(TEXT("simulation"), Alarm);
	return true;
}

void UnregisterUpkeep()
{
	UnregisterAlarm(TEXT("simulation"));
	KnownFamilies.Empty();
}
}
