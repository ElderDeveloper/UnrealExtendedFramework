// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationScenes.h"
#include "ESGSimulationAgents.h"
#include "ESGSimulationDefinitions.h"
#include "ESGSimulationNeeds.h"
#include "ESGSimulationPlaces.h"

// The program of a scene. Each thread walks through one list of steps and stops where it has to wait. An
// address names a list inside the program: "" is the program itself, "/2t" the "then" of its third step and
// "/2t/0b1" the second branch of the first step in there. So the position survives a save as plain text.
namespace ESG::Simulation
{
static constexpr int32 MaxSteps = 64, MaxNesting = 4, MovesPerPage = 48;

static const FRow& ThreadsOf(const FRow& S)
{
	static const FRow None;
	const FRow* Threads = Obj(S, TEXT("threads"));
	return Threads ? *Threads : None;
}

/** The questions that a list of steps asks, those of its branches included. */
static void WaitsOf(const TArray<FValue>& Steps, TSet<FString>& Out)
{
	for (const FValue& V : Steps)
	{
		const FRow* Step = AsRow(V);
		if (!Step) continue;
		if (Str(*Step, TEXT("step")) == TEXT("signal")) Out.Add(Str(*Step, TEXT("wait")));
		for (const TCHAR* Field : {TEXT("late"), TEXT("then"), TEXT("else")}) WaitsOf(Arr(*Step, Field), Out);
		for (const FValue& Branch : Arr(*Step, TEXT("branches"))) if (Branch->Type == EJson::Array) WaitsOf(Branch->AsArray(), Out);
	}
}

TSet<FString> RolesOf(const TArray<FValue>& Steps)
{
	TSet<FString> Out;
	for (const FValue& V : Steps)
	{
		const FRow* Step = AsRow(V);
		if (!Step) continue;
		if (const FString Role = Str(*Step, TEXT("role")); !Role.IsEmpty()) Out.Add(Role);
		for (const FValue& Role : Arr(*Step, TEXT("roles"))) Out.Add(TextOf(Role));
		for (const TCHAR* Field : {TEXT("late"), TEXT("then"), TEXT("else")}) Out.Append(RolesOf(Arr(*Step, Field)));
		for (const FValue& Branch : Arr(*Step, TEXT("branches"))) if (Branch->Type == EJson::Array) Out.Append(RolesOf(Branch->AsArray()));
	}
	return Out;
}

static bool ValidSteps(const TArray<FValue>& Steps, int32 Depth, int32& Budget)
{
	if (Depth > MaxNesting) return false;
	for (const FValue& V : Steps)
	{
		const FRow* Step = AsRow(V);
		if (!Step || --Budget < 0) return false;
		const FString Kind = Str(*Step, TEXT("step"));
		const bool bTimes = OptionalIntegers(*Step, {TEXT("for"), TEXT("within"), TEXT("duration"), TEXT("wait"), TEXT("ttl")}, 1, LastTick) || Kind == TEXT("signal");
		if (!bTimes || !OptionalIds(*Step, {TEXT("role"), TEXT("cue"), TEXT("line"), TEXT("duty"), TEXT("post")}) || !OptionalFields(*Step, EJson::Array, {TEXT("late"), TEXT("then"), TEXT("else"), TEXT("actions"), TEXT("branches")}) ||
			!ValidSteps(Arr(*Step, TEXT("late")), Depth + 1, Budget)) return false;
		bool bValid = false;
		if (Kind == TEXT("cue")) bValid = Step->HasField(TEXT("cue")) && OnlyFields(*Step, {TEXT("step"), TEXT("cue"), TEXT("role"), TEXT("for"), TEXT("when")});
		else if (Kind == TEXT("line")) bValid = Step->HasField(TEXT("line")) && Step->HasField(TEXT("role")) && OnlyFields(*Step, {TEXT("step"), TEXT("line"), TEXT("role"), TEXT("for"), TEXT("when")});
		else if (Kind == TEXT("wait")) bValid = Step->HasField(TEXT("for")) && OnlyFields(*Step, {TEXT("step"), TEXT("for")});
		else if (Kind == TEXT("act")) bValid = Arr(*Step, TEXT("actions")).Num() && OnlyFields(*Step, {TEXT("step"), TEXT("actions"), TEXT("when")});
		else if (Kind == TEXT("work")) bValid = Step->HasField(TEXT("role")) && Step->HasField(TEXT("duty")) && Step->HasField(TEXT("for")) && OnlyFields(*Step, {TEXT("step"), TEXT("role"), TEXT("duty"), TEXT("for"), TEXT("post")});
		else if (Kind == TEXT("signal"))
			bValid = Id(Str(*Step, TEXT("wait"))) && IdList(*Step, TEXT("roles")) && OptionalIntegers(*Step, {TEXT("within")}, 1, LastTick) && OptionalIntegers(*Step, {TEXT("quorum")}, 1, 16) &&
				OnlyFields(*Step, {TEXT("step"), TEXT("wait"), TEXT("roles"), TEXT("quorum"), TEXT("within"), TEXT("late")});
		else if (Kind == TEXT("travel"))
			bValid = Step->HasField(TEXT("role")) && Step->HasField(TEXT("duration")) && Obj(*Step, TEXT("costs")) && IsPoint(Obj(*Step, TEXT("goal"))) &&
				Int(*Step, TEXT("ttl"), LastTick) > Int(*Step, TEXT("duration")) &&
				OnlyFields(*Step, {TEXT("step"), TEXT("role"), TEXT("goal"), TEXT("origin"), TEXT("duration"), TEXT("costs"), TEXT("wait"), TEXT("ttl"), TEXT("priority"), TEXT("late")});
		else if (Kind == TEXT("choose"))
			bValid = Step->HasField(TEXT("when")) && ValidSteps(Arr(*Step, TEXT("then")), Depth + 1, Budget) && ValidSteps(Arr(*Step, TEXT("else")), Depth + 1, Budget) &&
				OnlyFields(*Step, {TEXT("step"), TEXT("when"), TEXT("then"), TEXT("else")});
		else if (Kind == TEXT("parallel"))
		{
			const auto& Branches = Arr(*Step, TEXT("branches"));
			bValid = Branches.Num() > 0 && Branches.Num() <= 8 && OptionalIntegers(*Step, {TEXT("need")}, 1, Branches.Num()) && OnlyFields(*Step, {TEXT("step"), TEXT("branches"), TEXT("need")});
			TSet<FString> Asked;
			for (const FValue& Branch : Branches)
			{
				bValid = bValid && Branch->Type == EJson::Array && Branch->AsArray().Num() && ValidSteps(Branch->AsArray(), Depth + 1, Budget);
				if (!bValid) break;
				// Two questions of one name at the same time would take each other's answers.
				TSet<FString> Own;
				WaitsOf(Branch->AsArray(), Own);
				bValid = Own.Intersect(Asked).IsEmpty();
				Asked.Append(Own);
			}
		}
		if (!bValid) return false;
	}
	return true;
}

FString BadProgram(const FRow& Scene)
{
	int32 Budget = MaxSteps;
	// With "needs" a description says itself who takes part. Otherwise the call that begins the scene decides.
	if (Scene.HasField(TEXT("needs")))
	{
		TSet<FString> Known;
		for (const FValue& Role : Arr(Scene, TEXT("needs"))) Known.Add(TextOf(Role));
		for (const TCHAR* Field : {TEXT("cast"), TEXT("roles")}) if (const FRow* Roles = Obj(Scene, Field)) for (const auto& Pair : Roles->Values) Known.Add(FString(*Pair.Key));
		if (RolesOf(Arr(Scene, TEXT("program"))).Difference(Known).Num()) return TEXT("unknown_role");
	}
	return OptionalFields(Scene, EJson::Array, {TEXT("program"), TEXT("on_done"), TEXT("on_timeout"), TEXT("on_cancel"), TEXT("reserve")}) && IdList(Scene, TEXT("needs")) &&
		(!Scene.HasField(TEXT("program")) || Arr(Scene, TEXT("program")).Num()) && ValidSteps(Arr(Scene, TEXT("program")), 0, Budget) ? TEXT("") : TEXT("bad_program");
}

const TArray<FValue>& ProgramOf(const FRow& Root, const FRow& S)
{
	if (S.HasField(TEXT("program"))) return Arr(S, TEXT("program"));
	int64 Version = Int(S, TEXT("use_version"));
	const FRow* Spec = Defined(Root, TEXT("scene"), Str(S, TEXT("use")), Version);
	static const TArray<FValue> None;
	return Spec ? Arr(*Spec, TEXT("program")) : None;
}

static const TArray<FValue>* ListAt(const TArray<FValue>& Program, const FString& Address)
{
	const TArray<FValue>* List = &Program;
	TArray<FString> Parts;
	Address.ParseIntoArray(Parts, TEXT("/"));
	for (const FString& Part : Parts)
	{
		int32 Digits = 0;
		while (Digits < Part.Len() && FChar::IsDigit(Part[Digits])) ++Digits;
		const int32 Index = FCString::Atoi(*Part.Left(Digits));
		const FRow* Step = Digits && Digits < Part.Len() && List->IsValidIndex(Index) ? AsRow((*List)[Index]) : nullptr;
		if (!Step) return nullptr;
		const TCHAR Which = Part[Digits];
		if (Which == TEXT('b'))
		{
			const auto& Branches = Arr(*Step, TEXT("branches"));
			const int32 Branch = FCString::Atoi(*Part.Mid(Digits + 1));
			if (!Branches.IsValidIndex(Branch) || Branches[Branch]->Type != EJson::Array) return nullptr;
			List = &Branches[Branch]->AsArray();
		}
		else List = &Arr(*Step, Which == TEXT('t') ? TEXT("then") : Which == TEXT('e') ? TEXT("else") : TEXT("late"));
	}
	return List;
}

static FRow& Thread(FContext& C, const FString& Key, const FString& Name) { return Ensure(Ensure(Edit(C, TEXT("scenes"), Key), TEXT("threads")), Name); }

static void StartThread(FContext& C, const FString& Key, const FString& Name, const FString& Address)
{
	FRow& T = Thread(C, Key, Name);
	T.Values.Reset();
	T.SetStringField(TEXT("list"), Address);
	T.SetStringField(TEXT("base"), Address);
	T.SetNumberField(TEXT("index"), 0);
}

void BeginProgram(FContext& C, const FString& Key) { StartThread(C, Key, TEXT("main"), FString()); }

static void Next(FRow& T)
{
	for (const TCHAR* Field : {TEXT("wait"), TEXT("until"), TEXT("left"), TEXT("role"), TEXT("ticket"), TEXT("done"), TEXT("phase"), TEXT("fence"), TEXT("again")}) T.RemoveField(Field);
	T.SetNumberField(TEXT("index"), Int(T, TEXT("index")) + 1);
}
static void Descend(FRow& T, TCHAR Which)
{
	const FString Address = Str(T, TEXT("list")) + TEXT("/") + LexToString(Int(T, TEXT("index"))) + Which;
	Next(T);
	T.SetStringField(TEXT("list"), Address);
	T.SetNumberField(TEXT("index"), 0);
}
static void Wait(FRow& T, const TCHAR* Kind, int64 Until, const FString& Role = {})
{
	T.SetStringField(TEXT("wait"), Kind);
	if (Until >= 0) T.SetNumberField(TEXT("until"), Until);
	if (!Role.IsEmpty()) T.SetStringField(TEXT("role"), Role);
}

static FString MemberOf(const FRow& S, const FString& Role) { return Obj(S, TEXT("cast")) ? Str(*Obj(S, TEXT("cast")), Role) : FString(); }
static bool IsPaused(const FRow& S, const FString& Role) { return !Role.IsEmpty() && Obj(S, TEXT("interrupted")) && Obj(S, TEXT("interrupted"))->HasField(Role); }

/** Remove a thread and everything that its branches still wait for. False when that has ended the scene. */
static bool Drop(FContext& C, const FString& Key, const FString& Name)
{
	const auto S = Hold(*C.Root, TEXT("scenes"), Key);
	for (const FString& Other : SortedKeys(ThreadsOf(*S)))
	{
		if (Other != Name && !Other.StartsWith(Name + TEXT("/"), ESearchCase::CaseSensitive)) continue;
		const FRow* T = Obj(ThreadsOf(*S), Other);
		const FString Ticket = T ? Str(*T, TEXT("ticket")) : FString();
		Ensure(Edit(C, TEXT("scenes"), Key), TEXT("threads")).RemoveField(Other);
		if (Ticket.IsEmpty()) continue;
		EndTicket(C, Ticket, TEXT("released"));
		// Leaving a place can have steps of its own, and one of them may cancel this scene.
		if (!Find(*C.Root, TEXT("scenes"), Key)) return false;
	}
	return true;
}

/** Announce something that the audience sees or hears. */
static void Cue(FContext& C, const FString& Key, const FRow& S, const FRow& Step, int64 Until)
{
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("scene"), Key);
	for (const TCHAR* Field : {TEXT("cue"), TEXT("line"), TEXT("role")}) if (const FValue V = Step.TryGetField(Field)) Event->SetField(Field, V);
	if (const FString Member = MemberOf(S, Str(Step, TEXT("role"))); !Member.IsEmpty()) Event->SetStringField(TEXT("member"), Member);
	Event->SetNumberField(TEXT("until"), Until);
	Report(C, TEXT("simulation_scene_cue"), Event, C.Request);
}

static FRow RoleNames(const FString& Key, const FRow& S)
{
	FRow Names;
	if (const FRow* Cast = Obj(S, TEXT("cast"))) Names.Values = Cast->Values;
	Names.SetStringField(TEXT("scene"), Key);
	return Names;
}

/** The activity of a member who is an agent. Everybody else only exists by name. Beside other work, or in a lane of its
 * own, a scene has no say over what the body does. */
static void Occupy(FContext& C, const FString& Key, const FString& Member, const FString& Duty, const FString& Named, int64 Until)
{
	const FRow* Worker = Find(*C.Root, TEXT("agents"), Member);
	if (!Worker || Worker->HasField(TEXT("route")) || Str(*Worker, TEXT("scene")) != Key) return;
	const FString Post = PlaceOf(*C.Root, Duty, Named, Member, C.Now);
	TakePost(C, Member, PostTaken(*C.Root, Post, Member, C.Now) ? FString() : Post, Until);
	FRow& W = Edit(C, TEXT("agents"), Member);
	W.SetStringField(TEXT("duty"), Duty);
	W.SetNumberField(TEXT("logical_at"), C.Now);
	W.SetNumberField(TEXT("due"), Until);
	W.SetNumberField(TEXT("token"), Int(W, TEXT("token")) + 1);
	LeaveActivity(W);
	Retune(C, Member, C.Now);
	Announce(C, *Find(*C.Root, TEXT("agents"), Member), TEXT("scene"));
}

static bool BeginTravel(FContext& C, const FString& Key, const FString& Name, const FRow& S, const FRow& Step)
{
	const FString Role = Str(Step, TEXT("role")), Member = MemberOf(S, Role);
	const FRow& T = *Obj(ThreadsOf(S), Name);
	const FString Ticket = TEXT("trip_") + Digest(Key + TEXT("|") + Str(T, TEXT("list")) + TEXT("|") + LexToString(Int(T, TEXT("index"))) + TEXT("|") + LexToString(Int(S, TEXT("generation"))));
	auto Request = MakeShared<FRow>();
	Request->SetStringField(TEXT("ticket"), Ticket);
	Request->SetStringField(TEXT("holder"), Member);
	for (const TCHAR* Field : {TEXT("costs"), TEXT("wait"), TEXT("ttl"), TEXT("priority")}) if (const FValue V = Step.TryGetField(Field)) Request->SetField(Field, V);
	if (!C.Run(TEXT("simulation_ticket"), *Request)) return false;
	FRow& Trip = Edit(C, TEXT("tickets"), Ticket);
	Trip.SetStringField(TEXT("scene"), Key);
	Trip.SetBoolField(TEXT("trip"), true);
	FRow& Row = Thread(C, Key, Name);
	Wait(Row, TEXT("travel"), -1, Role);
	Row.SetStringField(TEXT("ticket"), Ticket);
	Row.SetStringField(TEXT("phase"), TEXT("queue"));
	return true;
}

/** Follow a journey: queue, way, arrival. True in bOver when the step has ended, bArrived says how. */
static bool FollowTravel(FContext& C, const FString& Key, const FString& Name, const FRow& S, const FRow& Step, bool& bOver, bool& bArrived)
{
	const FRow& T = *Obj(ThreadsOf(S), Name);
	const FString Ticket = Str(T, TEXT("ticket")), Member = MemberOf(S, Str(T, TEXT("role")));
	const FRow* Held = Find(*C.Root, TEXT("tickets"), Ticket);
	const FString State = Held ? Str(*Held, TEXT("state")) : FString();
	bArrived = State == TEXT("occupied");
	bOver = bArrived || State.IsEmpty();
	const FRow* Worker = Find(*C.Root, TEXT("agents"), Member);
	const bool bOnWay = Worker && Worker->HasField(TEXT("route"));
	if (bOver || State != TEXT("reserved") || bOnWay) return true;
	const bool bAgain = Str(T, TEXT("phase")) == TEXT("way");
	if (bAgain && Int(T, TEXT("fence")) == Int(*Held, TEXT("fence")))
	{
		// The journey ended without an arrival. The gate was closed, or the traveller was stopped.
		bOver = true;
		return EndTicket(C, Ticket, TEXT("released"));
	}
	auto Request = MakeShared<FRow>();
	Request->SetStringField(TEXT("agent"), Member);
	Request->SetStringField(TEXT("ticket"), Ticket);
	Request->SetStringField(TEXT("scene"), Key);
	Request->SetNumberField(TEXT("route_revision"), 1);
	for (const TCHAR* Field : {TEXT("goal"), TEXT("origin"), TEXT("duration")}) if (const FValue V = Step.TryGetField(Field)) Request->SetField(Field, V);
	// After a stop on the way, or with a new place, the traveller sets out from where it stands.
	if ((bAgain || Bool(T, TEXT("again"))) && Worker && IsPoint(Obj(*Worker, TEXT("position")))) Request->RemoveField(TEXT("origin"));
	for (const TCHAR* Field : {TEXT("complete"), TEXT("verified"), TEXT("auto")}) Request->SetBoolField(Field, true);
	FRow& Way = Thread(C, Key, Name);
	Way.SetStringField(TEXT("phase"), TEXT("way"));
	Way.SetNumberField(TEXT("fence"), Int(*Held, TEXT("fence")));
	return C.Run(TEXT("simulation_travel"), *Request);
}

/** Begin the step that a thread has reached. */
static bool Begin(FContext& C, const FString& Key, const FString& Name, const FRow& S, const FRow& Step)
{
	const FString Kind = Str(Step, TEXT("step")), Role = Str(Step, TEXT("role"));
	const int64 For = Int(Step, TEXT("for")), Until = FMath::Min(LastTick, C.Now + For);
	const FRow& Here = *Obj(ThreadsOf(S), Name);
	const FOccasion Fate(C, FateOfScene(Key, S) + TEXT("|") + Str(Here, TEXT("list")) + TEXT("|") + LexToString(Int(Here, TEXT("index"))));
	EPass Pass = EPass::Yes;
	if (Step.HasField(TEXT("when")))
	{
		Pass = Test(C, Step, TEXT("when"), RoleNames(Key, S), TEXT("when"));
		if (!C.Error.IsEmpty()) return false;
	}
	if (Kind == TEXT("choose")) { Descend(Thread(C, Key, Name), Pass == EPass::Yes ? TEXT('t') : TEXT('e')); return true; }
	// A line whose condition does not hold is not spoken.
	if (Pass != EPass::Yes) { Next(Thread(C, Key, Name)); return true; }
	if (Kind == TEXT("act"))
	{
		if (!Authored(C, Arr(Step, TEXT("actions")), Str(S, TEXT("issuer")), RoleNames(Key, S), TEXT("steps"))) return false;
		// The steps may have ended the scene or this branch of it.
		const FRow* Left = Find(*C.Root, TEXT("scenes"), Key);
		if (Left && Obj(ThreadsOf(*Left), Name)) Next(Thread(C, Key, Name));
		return true;
	}
	if (Kind == TEXT("cue") || Kind == TEXT("line"))
	{
		Cue(C, Key, S, Step, Until);
		if (For) Wait(Thread(C, Key, Name), TEXT("time"), Until, Role);
		else Next(Thread(C, Key, Name));
		return true;
	}
	if (Kind == TEXT("wait")) { Wait(Thread(C, Key, Name), TEXT("time"), Until); return true; }
	if (Kind == TEXT("work"))
	{
		const FString Duty = Str(Step, TEXT("duty"));
		Occupy(C, Key, MemberOf(S, Role), Duty, Str(Step, TEXT("post")), Until);
		Wait(Thread(C, Key, Name), TEXT("work"), Until, Role);
		return true;
	}
	if (Kind == TEXT("signal"))
	{
		auto Open = MakeShared<FRow>();
		const FRow* Cast = Obj(S, TEXT("cast"));
		TArray<FValue> Roles = Arr(Step, TEXT("roles"));
		if (Roles.IsEmpty() && Cast) for (const FString& One : SortedKeys(*Cast)) Roles.Add(MakeShared<FJsonValueString>(One));
		Open->SetArrayField(TEXT("roles"), Roles);
		Open->SetNumberField(TEXT("quorum"), FMath::Min<int64>(Roles.Num(), Int(Step, TEXT("quorum"), Roles.Num())));
		Open->SetObjectField(TEXT("accepted"), MakeShared<FRow>());
		const int64 End = Step.HasField(TEXT("within")) ? FMath::Min(LastTick, C.Now + Int(Step, TEXT("within"))) : -1;
		if (End >= 0) Open->SetNumberField(TEXT("until"), End);
		Ensure(Edit(C, TEXT("scenes"), Key), TEXT("waits")).SetObjectField(Str(Step, TEXT("wait")), Open);
		Wait(Thread(C, Key, Name), TEXT("signal"), End);
		return true;
	}
	if (Kind == TEXT("travel")) return BeginTravel(C, Key, Name, S, Step);
	if (Kind == TEXT("parallel"))
	{
		const FRow& T = *Obj(ThreadsOf(S), Name);
		const FString Address = Str(T, TEXT("list")) + TEXT("/") + LexToString(Int(T, TEXT("index"))) + TEXT("b");
		Wait(Thread(C, Key, Name), TEXT("join"), -1);
		for (int32 I = 0; I < Arr(Step, TEXT("branches")).Num(); ++I) StartThread(C, Key, FString::Printf(TEXT("%s/%lld_%d"), *Name, Int(T, TEXT("index")), I), Address + LexToString(I));
		return true;
	}
	return C.Fail(TEXT("bad_program"));
}

/** A branch has reached its end. The thread that started it goes on as soon as enough of them have. */
static void Finish(FContext& C, const FString& Key, const FString& Name)
{
	Ensure(Edit(C, TEXT("scenes"), Key), TEXT("threads")).RemoveField(Name);
	int32 Slash = INDEX_NONE;
	if (!Name.FindLastChar(TEXT('/'), Slash)) return;
	const FString Parent = Name.Left(Slash);
	const auto S = Hold(*C.Root, TEXT("scenes"), Key);
	const FRow* Waiting = Obj(ThreadsOf(*S), Parent);
	if (!Waiting) return;
	const auto* List = ListAt(ProgramOf(*C.Root, *S), Str(*Waiting, TEXT("list")));
	const int32 Index = int32(Int(*Waiting, TEXT("index")));
	const FRow* Step = List && List->IsValidIndex(Index) ? AsRow((*List)[Index]) : nullptr;
	const int64 Done = Int(*Waiting, TEXT("done")) + 1, Need = Step ? Int(*Step, TEXT("need"), Arr(*Step, TEXT("branches")).Num()) : 0;
	Thread(C, Key, Parent).SetNumberField(TEXT("done"), Done);
	if (Done < Need) return;
	for (const FString& Other : SortedKeys(ThreadsOf(*Hold(*C.Root, TEXT("scenes"), Key)))) if (Other.StartsWith(Parent + TEXT("/"), ESearchCase::CaseSensitive) && !Drop(C, Key, Other)) return;
	Next(Thread(C, Key, Parent));
}

/** Move one thread by one step. Returns false in bMoved when it still has to wait. */
static bool Move(FContext& C, const FString& Key, const FString& Name, bool& bMoved)
{
	bMoved = false;
	const auto S = Hold(*C.Root, TEXT("scenes"), Key);
	const FRow* T = Obj(ThreadsOf(*S), Name);
	if (!T) return true;
	const auto* List = ListAt(ProgramOf(*C.Root, *S), Str(*T, TEXT("list")));
	if (!List) return C.Fail(TEXT("bad_program"));
	const int32 Index = int32(Int(*T, TEXT("index")));
	if (!List->IsValidIndex(Index))
	{
		bMoved = true;
		const FString Address = Str(*T, TEXT("list"));
		int32 Slash = INDEX_NONE;
		if (Address == Str(*T, TEXT("base")) || !Address.FindLastChar(TEXT('/'), Slash)) { Finish(C, Key, Name); return true; }
		FRow& Up = Thread(C, Key, Name);
		Up.SetStringField(TEXT("list"), Address.Left(Slash));
		Up.SetNumberField(TEXT("index"), FCString::Atoi(*Address.Mid(Slash + 1)) + 1);
		return true;
	}
	if (!AsRow((*List)[Index])) return C.Fail(TEXT("bad_program"));
	const auto Step = (*List)[Index]->AsObject();
	const FString Waiting = Str(*T, TEXT("wait")), Role = Str(*Step, TEXT("role"));
	if (IsPaused(*S, Role)) return true;
	if (Waiting.IsEmpty()) { bMoved = true; return Begin(C, Key, Name, *S, *Step); }
	const bool bTime = T->HasField(TEXT("until")) && Int(*T, TEXT("until")) <= C.Now;
	if (Waiting == TEXT("time") || Waiting == TEXT("work"))
	{
		if (!bTime) return true;
		bMoved = true;
		if (Waiting == TEXT("work")) Occupy(C, Key, MemberOf(*S, Role), TEXT("scene"), FString(), Int(*S, TEXT("deadline")));
		Next(Thread(C, Key, Name));
		return true;
	}
	if (Waiting == TEXT("signal"))
	{
		const FString Wait_ = Str(*Step, TEXT("wait"));
		const FRow* Open = Obj(*S, TEXT("waits")) ? Obj(*Obj(*S, TEXT("waits")), Wait_) : nullptr;
		const bool bEnough = Open && Obj(*Open, TEXT("accepted")) && Obj(*Open, TEXT("accepted"))->Values.Num() >= Int(*Open, TEXT("quorum"), 1);
		if (!bEnough && !bTime && Open) return true;
		bMoved = true;
		Ensure(Edit(C, TEXT("scenes"), Key), TEXT("waits")).RemoveField(Wait_);
		if (bEnough) Next(Thread(C, Key, Name));
		else if (Arr(*Step, TEXT("late")).Num()) Descend(Thread(C, Key, Name), TEXT('l'));
		else return ResolveScene(C, Key, TEXT("timeout"), Wait_);
		return true;
	}
	if (Waiting == TEXT("travel"))
	{
		bool bOver = false, bArrived = false;
		if (!FollowTravel(C, Key, Name, *S, *Step, bOver, bArrived)) return false;
		if (!bOver || !Find(*C.Root, TEXT("scenes"), Key)) return true;
		bMoved = true;
		if (bArrived) Next(Thread(C, Key, Name));
		else if (Arr(*Step, TEXT("late")).Num()) Descend(Thread(C, Key, Name), TEXT('l'));
		else return ResolveScene(C, Key, TEXT("cancelled"), TEXT("no_arrival"));
	}
	return true;
}

bool AdvanceScene(FContext& C, const FString& Key)
{
	const FRow* Known_ = Find(*C.Root, TEXT("scenes"), Key);
	const FAuthor Author(C, Known_ ? Str(*Known_, TEXT("issuer")) : FString());
	for (int32 Moves = 0; ; ++Moves)
	{
		const auto S = Hold(*C.Root, TEXT("scenes"), Key);
		if (!S || Str(*S, TEXT("state")) != TEXT("open") || !S->HasField(TEXT("threads")) || Bool(*S, TEXT("moving"))) return C.Error.IsEmpty();
		if (ThreadsOf(*S).Values.IsEmpty()) return ResolveScene(C, Key, TEXT("answered"));
		if (Moves >= MovesPerPage)
		{
			// Go on with the next page. The threads know where they are.
			Edit(C, TEXT("scenes"), Key).SetNumberField(TEXT("resume_at"), C.Now);
			return C.Error.IsEmpty();
		}
		bool bMoved = false;
		for (const FString& Name : SortedKeys(ThreadsOf(*S)))
		{
			// A step may reach back into its own scene. Only one of them moves the threads.
			Edit(C, TEXT("scenes"), Key).SetBoolField(TEXT("moving"), true);
			const bool bValid = Move(C, Key, Name, bMoved);
			if (Find(*C.Root, TEXT("scenes"), Key)) Edit(C, TEXT("scenes"), Key).RemoveField(TEXT("moving"));
			if (!bValid || !C.Error.IsEmpty()) return false;
			if (bMoved) break;
		}
		if (!bMoved)
		{
			if (const FRow* Rest = Find(*C.Root, TEXT("scenes"), Key); Rest && Rest->HasField(TEXT("resume_at"))) Edit(C, TEXT("scenes"), Key).RemoveField(TEXT("resume_at"));
			return true;
		}
	}
}

void MoveOn(FContext& C, const FString& Key)
{
	const FRow* S = Find(*C.Root, TEXT("scenes"), Key);
	if (!S || !S->HasField(TEXT("threads")) || Bool(*S, TEXT("moving"))) return;
	FString Refusal;
	if (C.Attempt([&] { return AdvanceScene(C, Key); }, Refusal)) return;
	if (!Find(*C.Root, TEXT("scenes"), Key)) return;
	if (IsNotNow(Refusal, false)) Edit(C, TEXT("scenes"), Key).SetNumberField(TEXT("resume_at"), C.Now);
	else
	{
		FRow& Row = Edit(C, TEXT("scenes"), Key);
		Row.SetNumberField(TEXT("resume_at"), C.Now);
		Stall(C, TEXT("scene"), Key, Row, Refusal);
	}
}

int64 SceneDue(const FRow& S, bool& bDeadline)
{
	bDeadline = false;
	if (Str(S, TEXT("state")) != TEXT("open")) return -1;
	int64 First = Int(S, TEXT("deadline"), LastTick);
	bDeadline = true;
	// Whatever happens to the steps, the deadline of a scene holds.
	if (IsHeld(S)) return First;
	auto Earlier = [&](int64 At) { if (At < First) { First = At; bDeadline = false; } };
	if (S.HasField(TEXT("resume_at"))) Earlier(NotBefore(S, Int(S, TEXT("resume_at"))));
	Each(Obj(S, TEXT("threads")), [&](const FString&, const FRow& T) { if (T.HasField(TEXT("until"))) Earlier(NotBefore(S, Int(T, TEXT("until")))); });
	return First;
}

void PauseRole(FContext& C, const FString& Key, const FString& Role, bool bPause)
{
	const auto S = Hold(*C.Root, TEXT("scenes"), Key);
	if (!S || !S->HasField(TEXT("threads"))) return;
	// A role that has already signalled gives its answer back.
	if (const FRow* Waits = bPause ? Obj(*S, TEXT("waits")) : nullptr)
		for (const FString& Wait_ : SortedKeys(*Waits)) Ensure(Ensure(Ensure(Edit(C, TEXT("scenes"), Key), TEXT("waits")), Wait_), TEXT("accepted")).RemoveField(Role);
	for (const FString& Name : SortedKeys(ThreadsOf(*S)))
	{
		// A place that was given back can have steps of its own. They may have ended the scene or this branch of it.
		const auto Now = Hold(*C.Root, TEXT("scenes"), Key);
		if (!Now) return;
		const FRow* T = Obj(ThreadsOf(*Now), Name);
		if (!T || Str(*T, TEXT("role")) != Role) continue;
		if (Str(*T, TEXT("wait")) == TEXT("travel"))
		{
			if (!bPause) continue;
			// Nobody can walk half a way for somebody else. The step begins again.
			const FString Ticket = Str(*T, TEXT("ticket"));
			FRow& Again = Thread(C, Key, Name);
			for (const TCHAR* Field : {TEXT("wait"), TEXT("ticket"), TEXT("phase"), TEXT("role"), TEXT("fence")}) Again.RemoveField(Field);
			Again.SetBoolField(TEXT("again"), true);
			EndTicket(C, Ticket, TEXT("released"));
			continue;
		}
		FRow& Row = Thread(C, Key, Name);
		if (bPause && Row.HasField(TEXT("until")))
		{
			Row.SetNumberField(TEXT("left"), FMath::Max<int64>(0, Int(Row, TEXT("until")) - C.Now));
			Row.RemoveField(TEXT("until"));
		}
		else if (!bPause && Row.HasField(TEXT("left")))
		{
			const int64 Until = FMath::Min(LastTick, C.Now + Int(Row, TEXT("left")));
			Row.SetNumberField(TEXT("until"), Until);
			Row.RemoveField(TEXT("left"));
			if (Str(Row, TEXT("wait")) == TEXT("work"))
			{
				const auto* List = ListAt(ProgramOf(*C.Root, *Now), Str(*T, TEXT("list")));
				const int32 Index = int32(Int(*T, TEXT("index")));
				const FRow* Step = List && List->IsValidIndex(Index) ? AsRow((*List)[Index]) : nullptr;
				// Whoever takes the role over also takes the place where it works.
				if (Step) Occupy(C, Key, MemberOf(*Find(*C.Root, TEXT("scenes"), Key), Role), Str(*Step, TEXT("duty")), Str(*Step, TEXT("post")), Until);
			}
		}
	}
}

bool SignalProgram(FContext& C, const FString& Key, const FString& Named, const FString& Role, const FString& Member)
{
	const auto S = Hold(*C.Root, TEXT("scenes"), Key);
	const FRow* Waits = Obj(*S, TEXT("waits"));
	FString Name = Named;
	auto Asks = [&](const FString& Wait_)
	{
		const FRow* Open = Waits ? Obj(*Waits, Wait_) : nullptr;
		return Open && Arr(*Open, TEXT("roles")).ContainsByPredicate([&](const FValue& V) { return TextOf(V) == Role; });
	};
	if (Name.IsEmpty() && Waits) for (const FString& Wait_ : SortedKeys(*Waits)) if (Name.IsEmpty() && Asks(Wait_)) Name = Wait_;
	if (Name.IsEmpty() || !Asks(Name)) return C.Fail(TEXT("stale_wait"));
	const FRow& Open = *Obj(*Waits, Name);
	// The end of the wait wins at the same tick.
	if (Open.HasField(TEXT("until")) && Int(Open, TEXT("until")) <= C.Now) return C.Fail(TEXT("stale_wait"));
	if (Obj(Open, TEXT("accepted")) && Obj(Open, TEXT("accepted"))->HasField(Role)) return C.Fail(TEXT("already_signalled"));
	FRow& Row = Edit(C, TEXT("scenes"), Key);
	Row.SetNumberField(TEXT("answers"), Int(Row, TEXT("answers")) + 1);
	Ensure(Ensure(Ensure(Row, TEXT("waits")), Name), TEXT("accepted")).SetStringField(Role, Member);
	MoveOn(C, Key);
	return C.Error.IsEmpty();
}
}
