// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationState.h"
#include "Misc/SecureHash.h"

namespace ESG::Simulation
{
static const TCHAR* SimulationState = TEXT("simulation");

/** Families that a world of the first release keeps together in "bank". */
static bool IsBanked(const TCHAR* Family) { return FCString::Strcmp(Family, TEXT("buckets")) == 0 || FCString::Strcmp(Family, TEXT("leases")) == 0; }

const FRow* Rows(const FRow& Root, const TCHAR* Family)
{
	const FRow* State = Obj(Root, SimulationState);
	return State ? Obj(IsBanked(Family) ? BankOf(Root) : *State, Family) : nullptr;
}

const FRow* Find(const FRow& Root, const TCHAR* Family, const FString& Key)
{
	const FRow* All = Rows(Root, Family);
	return All ? Obj(*All, Key) : nullptr;
}

bool IsDamaged(const TCHAR* Family, const FString& Key, const FRow& Row)
{
	struct FShape
	{
		const TCHAR* Family;
		const TCHAR* Name;
		const TCHAR* Numbers[2];
	};
	static const FShape Shapes[] = {{TEXT("agents"), TEXT("agent"), {TEXT("generation"), TEXT("token")}}, {TEXT("tickets"), TEXT("ticket"), {TEXT("sequence"), TEXT("until")}},
		{TEXT("jobs"), TEXT("job"), {TEXT("revision"), TEXT("remaining")}}, {TEXT("scenes"), TEXT("scene"), {TEXT("generation"), TEXT("deadline")}},
		{TEXT("intervals"), TEXT("interval"), {TEXT("cursor"), TEXT("debt")}}, {TEXT("production"), nullptr, {TEXT("generation"), TEXT("balance")}}};
	for (const FShape& Shape : Shapes)
		if (FCString::Strcmp(Shape.Family, Family) == 0)
			return (Shape.Name && Str(Row, Shape.Name) != Key) || Int(Row, Shape.Numbers[0], -1) < 0 || Int(Row, Shape.Numbers[1], -1) < 0;
	return false;
}

TSharedPtr<FRow> Hold(const FRow& Root, const TCHAR* Family, const FString& Key)
{
	const FRow* All = Rows(Root, Family);
	return All && Obj(*All, Key) ? All->TryGetField(Key)->AsObject() : nullptr;
}

static FChanged* Watching = nullptr;
FChanged::FChanged() : Outer(Watching) { Watching = this; }
FChanged::~FChanged()
{
	Watching = Outer;
	if (Outer) for (const auto& Family : Rows) Outer->Rows.FindOrAdd(Family.Key).Append(Family.Value);
}
static void NoteChange(const TCHAR* Family, const FString& Key) { if (Watching) Watching->Rows.FindOrAdd(FCString::Strcmp(Family, TEXT("wakes")) == 0 ? TEXT("agents") : Family).Add(Key); }

FRow& Header(FContext& C)
{
	if (Int(C.State(SimulationState), TEXT("layout")) < OldLayout) BeginLayout(C);
	return C.State(SimulationState);
}

FRow& Table(FContext& C, const TCHAR* Family) { return Ensure(IsBanked(Family) ? Bank(C) : Header(C), Family); }

/** The family of a row that is about to change. */
static FRow& Prepared(FContext& C, const TCHAR* Family, const FString& Key)
{
	NoteChange(Family, Key);
	FRow& State = Header(C);
	// An old schedule can only tell whether it still holds as long as its agent has not changed.
	if (Int(State, TEXT("layout")) < RowLayout && (FCString::Strcmp(Family, TEXT("agents")) == 0 || FCString::Strcmp(Family, TEXT("wakes")) == 0)) RenewSchedule(State, Key);
	return Table(C, Family);
}
FRow& Edit(FContext& C, const TCHAR* Family, const FString& Key) { return Ensure(Prepared(C, Family, Key), Key); }
void PutRow(FContext& C, const TCHAR* Family, const FString& Key, const TSharedPtr<FRow>& Row) { Prepared(C, Family, Key).SetObjectField(Key, Row); }
void DropRow(FContext& C, const TCHAR* Family, const FString& Key) { Prepared(C, Family, Key).RemoveField(Key); }

bool IsOver(const FString& State)
{
	static const TSet<FString> Ends = {TEXT("released"), TEXT("expired"), TEXT("revoked"), TEXT("cancelled"), TEXT("ineligible"), TEXT("redirected"), TEXT("completed"), TEXT("answered"), TEXT("timeout")};
	return Ends.Contains(State);
}

FString Digest(const FString& Text) { return FMD5::HashBytes(reinterpret_cast<const uint8*>(*Text), Text.Len() * sizeof(TCHAR)); }

static FString EndedKey(const TCHAR* Family, const FString& Key) { return FString(Family) + TEXT("|") + Key; }

const FRow* Known(const FRow& Root, const TCHAR* Family, const FString& Key)
{
	const FRow* Live = Find(Root, Family, Key);
	return Live ? Live : Find(Root, TEXT("ended"), EndedKey(Family, Key));
}

FString NextName(const FRow& Root, const TCHAR* Family, const FString& Base, int64 Number)
{
	FString Name;
	do Name = Base + TEXT("_") + LexToString(Number++); while (Known(Root, Family, Name));
	return Name;
}

TSharedRef<FRow> CopyOf(const FRow& Root, const TCHAR* Family, const FString& Key)
{
	const FRow* Row = Known(Root, Family, Key);
	return Row ? Clone(*Row) : MakeShared<FRow>();
}

void Needed(const FRow& Root, TSet<FString>& Out)
{
	// An offer that waits for other jobs reads their outcome.
	Each(Rows(Root, TEXT("jobs")), [&](const FString&, const FRow& Job)
	{
		for (const auto& V : Arr(Job, TEXT("requires")))
			if (V && V->Type == EJson::String) Out.Add(EndedKey(TEXT("jobs"), V->AsString()));
	});
}

void Close(FContext& C, const TCHAR* Family, const FString& Key, std::initializer_list<const TCHAR*> Drop)
{
	const FRow* Live = Find(*C.Root, Family, Key);
	if (!Live) return;
	auto Row = Clone(*Live);
	for (const TCHAR* Field : Drop) Row->RemoveField(Field);
	for (const TCHAR* Field : {TEXT("retry_at"), TEXT("tries"), TEXT("held"), TEXT("delays")}) Row->RemoveField(Field);
	FRow& State = Header(C);
	const int64 Order = Int(State, TEXT("ended_sequence")) + 1;
	State.SetNumberField(TEXT("ended_sequence"), Order);
	Row->SetNumberField(TEXT("ended"), Order);
	Row->SetNumberField(TEXT("closed_at"), C.Now);
	DropRow(C, Family, Key);
	FRow& Past = Table(C, TEXT("ended"));
	Past.SetObjectField(EndedKey(Family, Key), Row);
	// Places have a memory of their own. A crowd of tickets that end must not let an old handle fit a new place.
	static constexpr int32 Most = KeepEnded + KeepEnded / 8;
	int64 Places = Int(State, TEXT("ended_places")) + IsBanked(Family);
	if (IsBanked(Family)) State.SetNumberField(TEXT("ended_places"), Places);
	if (Past.Values.Num() - Places <= Most && Places <= Most) return;
	// Make room in one go, so not every ending has to look at all of them.
	TSet<FString> Keep;
	Needed(*C.Root, Keep);
	for (const bool bPlaces : {false, true})
	{
		int32 Count = 0;
		TArray<TPair<int64,FString>> Oldest;
		for (const auto& Pair : Past.Values)
		{
			if (FString(*Pair.Key).StartsWith(TEXT("buckets|"), ESearchCase::CaseSensitive) != bPlaces) continue;
			++Count;
			if (!Keep.Contains(FString(*Pair.Key))) Oldest.Emplace(AsRow(Pair.Value) ? Int(*AsRow(Pair.Value), TEXT("ended")) : 0, FString(*Pair.Key));
		}
		if (bPlaces) State.SetNumberField(TEXT("ended_places"), FMath::Min(Count, Count > Most ? KeepEnded : Count));
		if (Count <= Most) continue;
		Oldest.Sort([](const auto& L, const auto& R) { return L.Key == R.Key ? L.Value.Compare(R.Value, ESearchCase::CaseSensitive) < 0 : L.Key < R.Key; });
		const int32 Surplus = FMath::Min(Count - KeepEnded, Oldest.Num());
		for (int32 I = 0; I < Surplus; ++I) Forget(C, Oldest[I].Value);
	}
}

void FreeNames(FContext& C, int64 Count)
{
	FRow& State = Header(C);
	State.SetNumberField(TEXT("freed"), Int(State, TEXT("freed")) + Count);
}
void BeBorn(FContext& C, FRow& Row)
{
	// A name can only be taken again after it was freed, so this number is always a higher one then.
	if (const int64 Freed = Int(*Obj(*C.Root, SimulationState), TEXT("freed"))) Row.SetNumberField(TEXT("born"), Freed);
	else Row.RemoveField(TEXT("born"));
}

void Forget(FContext& C, const FString& Name)
{
	const auto Row = Hold(*C.Root, TEXT("ended"), Name);
	Table(C, TEXT("ended")).RemoveField(Name);
	FreeNames(C);
	FString Family, Key;
	if (!Row || !Name.Split(TEXT("|"), &Family, &Key)) return;
	if (Family != TEXT("production")) return;
	// The answers of a removed machine go with it, unless a new one has taken the name.
	for (int64 Page = FirstPage(*Row); Page <= Int(*Row, TEXT("last_page"), -1); ++Page)
		Table(C, TEXT("receipts")).RemoveField(FString::Printf(TEXT("%s|%lld|%lld"), *Key, Int(*Row, TEXT("generation")), Page));
}

// Each place and each lease is a row of its own, so a grant writes two small rows and not every place in the world. A
// large world of the first release has all of them in two rows until somebody opens it.
const FRow& BankOf(const FRow& Root)
{
	static const FRow Empty;
	const FRow* State = Obj(Root, SimulationState);
	const FRow* Old = State ? Obj(*State, TEXT("bank")) : nullptr;
	return Old ? *Old : State ? *State : Empty;
}

FRow& Bank(FContext& C)
{
	FRow& State = Header(C);
	return Obj(State, TEXT("bank")) ? Ensure(State, TEXT("bank")) : State;
}

FRow& EditPlace(FContext& C, const FString& Resource)
{
	return Edit(C, TEXT("buckets"), Resource);
}

struct FPost
{
	FString Agent;
	int64 Until = 0;
};

static FPost ReadPost(const FRow& Root, const FString& Post)
{
	FPost Out;
	const FRow* Posts = Rows(Root, TEXT("posts"));
	const FValue Held = Posts ? Posts->TryGetField(Post) : FValue();
	if (!Held) return Out;
	if (const FRow* Row = AsRow(Held))
	{
		Out.Agent = Str(*Row, TEXT("agent"));
		Out.Until = Int(*Row, TEXT("until"));
	}
	else if (Held->Type == EJson::String)
	{
		// Earlier releases stored only the holder. The hold lasted until that agent was due.
		Out.Agent = Held->AsString();
		if (const FRow* Worker = Find(Root, TEXT("agents"), Out.Agent)) Out.Until = Int(*Worker, TEXT("due"));
	}
	const FRow* Worker = Find(Root, TEXT("agents"), Out.Agent);
	if (!Worker || Bool(*Worker, TEXT("retired"))) Out = FPost();
	return Out;
}

bool PostTaken(const FRow& Root, const FString& Post, const FString& Agent, int64 Tick, int64* Until)
{
	if (Post.IsEmpty()) return false;
	const FPost Held = ReadPost(Root, Post);
	if (Until) *Until = Held.Until;
	return !Held.Agent.IsEmpty() && Held.Agent != Agent && Held.Until > Tick;
}

void LeavePost(FContext& C, const FString& Agent)
{
	const FRow* Worker = Find(*C.Root, TEXT("agents"), Agent);
	const FString Post = Worker ? Str(*Worker, TEXT("post")) : FString();
	if (Post.IsEmpty()) return;
	if (ReadPost(*C.Root, Post).Agent == Agent) Table(C, TEXT("posts")).RemoveField(Post);
	Edit(C, TEXT("agents"), Agent).SetStringField(TEXT("post"), FString());
}

void TakePost(FContext& C, const FString& Agent, const FString& Post, int64 Until)
{
	LeavePost(C, Agent);
	if (Post.IsEmpty()) return;
	// Whoever stood here before has gone. The own row must not claim the place any longer.
	const FPost Before = ReadPost(*C.Root, Post);
	if (!Before.Agent.IsEmpty()) LeavePost(C, Before.Agent);
	auto Held = MakeShared<FRow>();
	Held->SetStringField(TEXT("agent"), Agent);
	Held->SetNumberField(TEXT("until"), Until);
	Table(C, TEXT("posts")).SetObjectField(Post, Held);
	Edit(C, TEXT("agents"), Agent).SetStringField(TEXT("post"), Post);
}

static FString LaneKey(const FString& Member, const FString& Lane) { return Lane.IsEmpty() || Lane == BodyLane ? Member : Member + TEXT("|") + Lane; }

static FString MarkOf(const FRow& Root, const FString& Member, const FString& Lane)
{
	const FRow* All = Rows(Root, TEXT("committed"));
	return All ? Str(*All, LaneKey(Member, Lane)) : FString();
}

FString CommittedTo(const FRow& Root, const FString& Member, const FString& Lane)
{
	const FString To = MarkOf(Root, Member, Lane);
	if (To.IsEmpty()) return To;
	// A mark that outlived its scene or ticket binds nobody.
	const bool bTicket = To.StartsWith(TEXT("ticket|"));
	return Find(Root, bTicket ? TEXT("tickets") : TEXT("scenes"), bTicket ? To.Mid(7) : To) ? To : FString();
}
void Commit(FContext& C, const FString& Member, const FString& Lane, const FString& To)
{
	NoteChange(TEXT("agents"), Member);
	Table(C, TEXT("committed")).SetStringField(LaneKey(Member, Lane), To);
}
void Uncommit(FContext& C, const FString& Member, const FString& Lane, const FString& From)
{
	if (MarkOf(*C.Root, Member, Lane) != From) return;
	NoteChange(TEXT("agents"), Member);
	Table(C, TEXT("committed")).RemoveField(LaneKey(Member, Lane));
}

FString Occupied(const FRow& Root, const FString& Member, int64 Tick)
{
	if (!CommittedTo(Root, Member).IsEmpty()) return TEXT("in_scene");
	const FRow* Worker = Known(Root, TEXT("agents"), Member);
	if (!Worker) return {};
	if (Bool(*Worker, TEXT("retired"))) return TEXT("retired");
	if (Worker->HasField(TEXT("job"))) return TEXT("working");
	if (Worker->HasField(TEXT("route"))) return TEXT("travelling");
	const FString Post = Str(*Worker, TEXT("post"));
	const FPost Held = Post.IsEmpty() ? FPost() : ReadPost(Root, Post);
	return Held.Agent == Member && Held.Until > Tick ? TEXT("on_duty") : TEXT("");
}

TSet<FString> TicketHolders(const FRow& Root)
{
	TSet<FString> Out;
	Each(Rows(Root, TEXT("tickets")), [&](const FString&, const FRow& T)
	{
		const FString State = Str(T, TEXT("state"));
		if (State == TEXT("waiting") || State == TEXT("reserved") || State == TEXT("occupied")) Out.Add(Str(T, TEXT("holder")));
	});
	return Out;
}

ERelease ReleaseOf(const FRow& Root, const FRow& Worker, const TSet<FString>& Holders, int64 Now)
{
	const FString Agent = Str(Worker, TEXT("agent")), Duty = Str(Worker, TEXT("duty"), TEXT("idle"));
	if (Bool(Worker, TEXT("hired")) || Worker.HasField(TEXT("job")) || Worker.HasField(TEXT("paused")) || Worker.HasField(TEXT("route")) ||
		!CommittedTo(Root, Agent).IsEmpty() || Holders.Contains(Agent)) return ERelease::Never;
	if (Int(Worker, TEXT("due")) <= Now || IsIdle(Duty)) return ERelease::Now;
	// Between two decisions of a schedule nobody misses anything. A direct order is a commitment of the host.
	return ScheduleOf(Root, Agent) ? ERelease::Later : ERelease::Never;
}

void Stall(FContext& C, const TCHAR* Kind, const FString& Id, FRow& Row, const FString& Reason)
{
	static constexpr int64 MaxTries = 8;
	const int64 Tries = FMath::Clamp<int64>(Int(Row, TEXT("tries")), 0, MaxTries) + 1;
	Row.SetNumberField(TEXT("tries"), Tries);
	Row.SetStringField(TEXT("stalled"), ESG::Id(Reason) ? Reason : FString(TEXT("refused")));
	auto Note = MakeShared<FRow>();
	Note->SetStringField(TEXT("kind"), Kind);
	Note->SetStringField(TEXT("id"), Id);
	Note->SetField(TEXT("reason"), Row.TryGetField(TEXT("stalled")));
	Note->SetNumberField(TEXT("tries"), Tries);
	if (Tries >= MaxTries)
	{
		Row.SetBoolField(TEXT("held"), true);
		Row.RemoveField(TEXT("retry_at"));
	}
	else
	{
		// Count from the present, not from the logical tick. A world that catches up must not use up its tries at once.
		const int64 At = FMath::Min(LastTick, Present(C) + 500 * (int64(1) << Tries));
		Row.SetNumberField(TEXT("retry_at"), At);
		Note->SetNumberField(TEXT("retry_at"), At);
	}
	Note->SetBoolField(TEXT("held"), Tries >= MaxTries);
	const int64 Number = Int(Header(C), TEXT("stall_sequence")) + 1;
	Header(C).SetNumberField(TEXT("stall_sequence"), Number);
	Report(C, TEXT("simulation_stalled"), Note, FString::Printf(TEXT("%s|%s|%lld"), Kind, *Id, Number));
}

bool StepAside(FContext& C, FRow& Row, const TCHAR* Field, const FString& Reason)
{
	const int64 Delays = FMath::Clamp<int64>(Int(Row, TEXT("delays")), 0, 10);
	Row.SetNumberField(TEXT("delays"), Delays + 1);
	if (!Delays) return false;
	Row.SetStringField(Field, Reason);
	Row.SetNumberField(TEXT("retry_at"), FMath::Min(LastTick, Present(C) + 50 * (int64(1) << Delays)));
	return true;
}

void Recover(FRow& Row)
{
	for (const TCHAR* Field : {TEXT("stalled"), TEXT("tries"), TEXT("retry_at"), TEXT("held"), TEXT("delays")}) Row.RemoveField(Field);
}

/** Put the known names into steps or a condition. The others belong to whoever runs them later. A plan that binds
 * names of its own lets only those with a dot pass, so "@sim.agent" means the same as "@agent". */
static FString PlainName(const FString& Name) { return Name.StartsWith(TEXT("sim."), ESearchCase::CaseSensitive) ? Name.Mid(4) : Name; }
static bool FillIn(FContext& C, FValue& Value, const FRow& Names)
{
	if (Names.Values.IsEmpty()) return true;
	return FillNames(C, Value, [&](const FString& Name, FValue& Out)
	{
		if (const FValue Known = Names.TryGetField(PlainName(Name))) Out = Known;
		return true;
	});
}

static bool Mentions(const FValue& Value, const FString& Name)
{
	if (!Value) return false;
	if (Value->Type == EJson::String) return Value->AsString().StartsWith(TEXT("@")) && PlainName(Value->AsString().Mid(1)) == Name;
	if (Value->Type == EJson::Array) return Value->AsArray().ContainsByPredicate([&](const FValue& Item) { return Mentions(Item, Name); });
	if (const FRow* Row = AsRow(Value)) for (const auto& Pair : Row->Values) if (Mentions(Pair.Value, Name)) return true;
	return false;
}
TArray<FValue> Without(const TArray<FValue>& Steps, const FString& Name)
{
	return Steps.FilterByPredicate([&](const FValue& Step) { return !Mentions(Step, Name); });
}

EPass Test(FContext& C, const FRow& Spec, const TCHAR* Field, const FRow& Names, const FString& Part)
{
	FValue When = Spec.TryGetField(Field);
	if (!When) return EPass::Yes;
	const FOccasion Own(C, PartOf(C, Part));
	const int32 Events = C.Events.Num();
	const bool bFilled = FillIn(C, When, Names);
	FRow Query;
	Query.SetField(TEXT("when"), When);
	if (!bFilled || !C.Run(TEXT("rule_evaluate"), Query))
	{
		// The question itself is broken. Only a spent plan concerns the others.
		if (IsNotNow(C.Error, false)) return EPass::Unknown;
		C.Error.Reset();
		C.Events.SetNum(Events);
		return EPass::Unknown;
	}
	const FString Answer = Str(*C.Output, TEXT("answer"));
	return Answer == TEXT("true") ? EPass::Yes : Answer == TEXT("false") ? EPass::No : EPass::Unknown;
}

bool Authored(FContext& C, const TArray<FValue>& List, const FString& Author, const FRow& Names, const FString& Part)
{
	if (List.IsEmpty()) return C.Error.IsEmpty();
	if (List.Num() > 64) return C.Fail(TEXT("step_limit"));
	TGuardValue<FString> Source(C.Issuer, Author.IsEmpty() ? C.Issuer : Author);
	FValue Steps = MakeShared<FJsonValueArray>(List);
	if (!FillIn(C, Steps, Names)) return false;
	if (Part.IsEmpty()) return ESG::Actions(C, Steps->AsArray());
	const FOccasion Own(C, PartOf(C, Part));
	return ESG::Actions(C, Steps->AsArray());
}

void Report(FContext& C, const TCHAR* Name, const TSharedRef<FRow>& Event, const FString& Occurrence)
{
	Event->SetStringField(TEXT("occurrence"), Occurrence);
	Event->SetNumberField(TEXT("payload"), 2);
	C.EmitOwned(Name, Event);
}

void Announce(FContext& C, const FRow& Worker, const FString& Source)
{
	auto Event = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("agent"), TEXT("generation"), TEXT("token"), TEXT("duty"), TEXT("due"), TEXT("logical_at"), TEXT("ordinal"), TEXT("version"),
		TEXT("role"), TEXT("post"), TEXT("job"), TEXT("scene"), TEXT("segment"), TEXT("selected_priority"), TEXT("arrives")})
		if (const FValue V = Worker.TryGetField(Field); V && !(V->Type == EJson::String && V->AsString().IsEmpty())) Event->SetField(Field, V);
	if (!Source.IsEmpty()) Event->SetStringField(TEXT("source"), Source);
	Report(C, TEXT("activity_changed"), Event, FString::Printf(TEXT("%s|%s|%lld"), *Str(Worker, TEXT("agent")), *RunOf(Worker), Int(Worker, TEXT("token"))));
}

TSharedRef<FRow> WorkerView(const FRow& Worker, bool bWhole)
{
	auto View = Clone(Worker);
	// When the host reported the end of the last work is its own business. The work ended at logical_at.
	for (const TCHAR* Field : {TEXT("seed"), TEXT("born"), TEXT("freed_at"), TEXT("decided_at"), TEXT("ends_at"), TEXT("by_day"), TEXT("last_duty"), TEXT("ended"), TEXT("closed_at")}) View->RemoveField(Field);
	if (!bWhole) for (const TCHAR* Field : {TEXT("needs"), TEXT("decision"), TEXT("route"), TEXT("position")}) View->RemoveField(Field);
	return View;
}
}
