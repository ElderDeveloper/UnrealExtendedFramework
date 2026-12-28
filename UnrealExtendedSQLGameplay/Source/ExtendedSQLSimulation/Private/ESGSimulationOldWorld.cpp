// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationState.h"
#include "ESGSimulationTimeline.h"
#include "Algo/Sort.h"

// Worlds of the first release. They have all places and all leases in one row each, schedules with a token and a due
// tick of their own, posts that name only their holder, and everything that ended long ago still among the living.
// A small world changes with its first plan. A large one changes in steps, so no single commit gets too big, and
// until then the rest of this module reads both forms.
namespace ESG::Simulation
{
/** What one plan of the game may bring up to date beside its own work. */
static constexpr int32 AtOnce = 64;

/** Its agent did something else, and that ended the schedule. The token tells. */
static bool IsLeftBehind(const FRow& Plan, const FRow* Worker) { return Plan.HasField(TEXT("token")) && (!Worker || Int(*Worker, TEXT("token")) != Int(Plan, TEXT("token"))); }

const FRow* ScheduleOf(const FRow& Root, const FString& Agent)
{
	const FRow* Plan = Find(Root, TEXT("wakes"), Agent);
	return Plan && IsLeftBehind(*Plan, Find(Root, TEXT("agents"), Agent)) ? nullptr : Plan;
}

void RenewSchedule(FRow& State, const FString& Agent)
{
	const FRow *Wakes = Obj(State, TEXT("wakes")), *Agents = Obj(State, TEXT("agents"));
	const FRow* Plan = Wakes ? Obj(*Wakes, Agent) : nullptr;
	if (!Plan || !Plan->HasField(TEXT("token"))) return;
	const bool bOver = IsLeftBehind(*Plan, Agents ? Obj(*Agents, Agent) : nullptr);
	FRow& All = Ensure(State, TEXT("wakes"));
	if (bOver) { All.RemoveField(Agent); return; }
	FRow& Kept = Ensure(All, Agent);
	for (const TCHAR* Field : {TEXT("token"), TEXT("due")}) Kept.RemoveField(Field);
}

/** Only the holder was kept, and the post was taken until the end of that activity. */
static void RenewPost(FRow& State, const FString& Post)
{
	const FString Agent = TextOf(Obj(State, TEXT("posts"))->TryGetField(Post));
	const FRow* Agents = Obj(State, TEXT("agents"));
	const FRow* Worker = Agents ? Obj(*Agents, Agent) : nullptr;
	auto Held = MakeShared<FRow>();
	Held->SetStringField(TEXT("agent"), Agent);
	Held->SetNumberField(TEXT("until"), Worker ? Int(*Worker, TEXT("due")) : 0);
	Ensure(State, TEXT("posts")).SetObjectField(Post, Held);
}

/** Give each place and each lease a row of its own. In the middle of it nobody can play, so only an opening does it in
 * steps. False when some are left. */
static bool MovePlaces(FRow& State, int64& Budget)
{
	if (!Obj(State, TEXT("bank"))) return true;
	for (const TCHAR* Part : {TEXT("buckets"), TEXT("leases")})
	{
		FRow &New = Ensure(State, Part), &Rest = Ensure(Ensure(State, TEXT("bank")), Part);
		for (const FString& Key : SortedKeys(Rest))
		{
			if (Budget <= 0) return false;
			--Budget;
			if (const FValue Entry = Rest.TryGetField(Key); AsRow(Entry)) New.SetField(Key, Entry);
			Rest.RemoveField(Key);
		}
	}
	State.SetNumberField(TEXT("sequence"), FMath::Max(Int(State, TEXT("sequence")), Int(*Obj(State, TEXT("bank")), TEXT("sequence"))));
	State.RemoveField(TEXT("bank"));
	return true;
}

static int32 PlacesTogether(const FRow& State)
{
	const FRow* Old = Obj(State, TEXT("bank"));
	int32 Count = 0;
	if (Old) for (const TCHAR* Part : {TEXT("buckets"), TEXT("leases")}) if (const FRow* Entries = Obj(*Old, Part)) Count += Entries->Values.Num();
	return Count;
}

/** A record that ended before anybody moved such records away. */
struct FEndedRow
{
	const TCHAR* Family;
	FString Key;
	int64 Age;
};
static TArray<FEndedRow> EndedRows(const FRow& Root)
{
	TArray<FEndedRow> Out;
	for (const TCHAR* Family : {TEXT("tickets"), TEXT("jobs"), TEXT("scenes"), TEXT("agents"), TEXT("intervals")})
	{
		const int32 First = Out.Num();
		Each(Rows(Root, Family), [&](const FString& Key, const FRow& Row)
		{
			if (IsOver(Str(Row, TEXT("state"))) || Bool(Row, TEXT("retired")) || (Family[0] == TEXT('i') && Bool(Row, TEXT("closed")))) Out.Add({Family, Key, Int(Row, TEXT("sequence"))});
		});
		Algo::Sort(MakeArrayView(Out).RightChop(First), [](const FEndedRow& L, const FEndedRow& R) { return L.Age == R.Age ? L.Key.Compare(R.Key, ESearchCase::CaseSensitive) < 0 : L.Age < R.Age; });
	}
	return Out;
}

static void FileAway(FContext& C, const FEndedRow& Row)
{
	if (Row.Family[0] == TEXT('i')) CloseInterval(C, Row.Key);
	else Close(C, Row.Family, Row.Key, {TEXT("seed"), TEXT("needs"), TEXT("decision"), TEXT("actions"), TEXT("compensate"), TEXT("ready_when"), TEXT("when"), TEXT("requires")});
	// It ended before everything that has ended since the update, so it is also forgotten before that.
	const int64 Order = Int(Header(C), TEXT("filed")) + 1;
	Header(C).SetNumberField(TEXT("filed"), Order);
	if (const FString Name = FString(Row.Family) + TEXT("|") + Row.Key; Find(*C.Root, TEXT("ended"), Name)) Edit(C, TEXT("ended"), Name).SetNumberField(TEXT("ended"), Order);
}

bool Modernize(FContext& C, int64& Budget, bool bOpening)
{
	if (!IsOldWorld(*C.Root)) return false;
	const FRow& Known_ = *Obj(*C.Root, TEXT("simulation"));
	// During play the places of a large town stay together in their two rows. That works as it always did.
	if (Bool(Known_, TEXT("swept")) && !bOpening && PlacesTogether(Known_) > AtOnce) return false;
	if (!Bool(Header(C), TEXT("swept")))
	{
		// The oldest first. What nobody could look up any more leaves without a detour, and four of them count as one step.
		const auto Ended = EndedRows(*C.Root);
		TSet<FString> Keep;
		Needed(*C.Root, Keep);
		const int32 Surplus = Ended.Num() - KeepEnded;
		int64 Quarters = FMath::Min<int64>(Budget, MAX_int32) * 4;
		for (int32 I = 0; I < Ended.Num(); ++I)
		{
			const bool bDrop = I < Surplus && !Keep.Contains(FString(Ended[I].Family) + TEXT("|") + Ended[I].Key);
			Quarters -= bDrop ? 1 : 4;
			if (Quarters < 0) { Budget = 0; return true; }
			if (bDrop) DropRow(C, Ended[I].Family, Ended[I].Key);
			else FileAway(C, Ended[I]);
		}
		Budget = Quarters / 4;
		FRow& State = Header(C);
		if (const FRow* Wakes = Obj(State, TEXT("wakes")))
			for (const FString& Agent : SortedKeys(*Wakes))
			{
				const FRow* Plan = Obj(*Obj(State, TEXT("wakes")), Agent);
				if (!Plan || !Plan->HasField(TEXT("token"))) continue;
				if (Budget <= 0) return true;
				--Budget;
				RenewSchedule(State, Agent);
			}
		if (const FRow* Posts = Obj(State, TEXT("posts")))
			for (const FString& Post : SortedKeys(*Posts))
			{
				if (AsRow(Obj(State, TEXT("posts"))->TryGetField(Post))) continue;
				if (Budget <= 0) return true;
				--Budget;
				RenewPost(State, Post);
			}
		State.SetBoolField(TEXT("swept"), true);
	}
	FRow& State = Header(C);
	if (!bOpening && PlacesTogether(State) > FMath::Min<int64>(Budget, AtOnce)) return false;
	if (!MovePlaces(State, Budget)) return true;
	for (const TCHAR* Field : {TEXT("swept"), TEXT("filed")}) State.RemoveField(Field);
	State.SetNumberField(TEXT("layout"), RowLayout);
	return false;
}

void BeginLayout(FContext& C)
{
	FRow& State = C.State(TEXT("simulation"));
	// Earlier releases numbered the queue by its rows, and those may leave now.
	if (const int64 Last = LastTicket(*C.Root); Last && !State.HasField(TEXT("ticket_sequence"))) State.SetNumberField(TEXT("ticket_sequence"), Last);
	State.SetNumberField(TEXT("layout"), OldLayout);
	const int32 Ended = EndedRows(*C.Root).Num();
	if (Ended) State.SetNumberField(TEXT("ended_sequence"), FMath::Max<int64>(Ended, Int(State, TEXT("ended_sequence"))));
	if (Ended > KeepEnded) FreeNames(C, Ended - KeepEnded);
	int32 Work = PlacesTogether(State) + Ended;
	Each(Obj(State, TEXT("wakes")), [&](const FString&, const FRow& Plan) { Work += Plan.HasField(TEXT("token")); });
	if (const FRow* Posts = Obj(State, TEXT("posts"))) for (const auto& Pair : Posts->Values) Work += !AsRow(Pair.Value);
	int64 All = MAX_int32;
	if (Work <= AtOnce) Modernize(C, All, true);
}

bool IsOldWorld(const FRow& Root)
{
	const FRow* State = Obj(Root, TEXT("simulation"));
	return State && Int(*State, TEXT("layout")) < RowLayout;
}
}
