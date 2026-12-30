// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationScenes.h"
#include "ESGSimulationAgents.h"
#include "ESGSimulationDefinitions.h"
#include "ESGSimulationNeeds.h"
#include "ESGSimulationPlaces.h"
#include "ESGSimulationUpkeep.h"

namespace ESG::Simulation
{
static constexpr int32 MaxRoles = 16, MaxCandidates = 64, MaxAsked = 32;

/** Distinct people for all roles together. Each role gets the first person by ID that still leaves the other
 * roles a complete cast. The search follows chains of exchanges, so its cost stays small for any cast. */
struct FCasting
{
	TArray<FString> People;
	TArray<TArray<int32>> Eligible;
	TArray<int32> RoleOf, PersonOf;

	bool Place(int32 Role, int32 From, TArray<bool>& Seen)
	{
		for (const int32 Person : Eligible[Role])
		{
			if (Seen[Person] || (RoleOf[Person] != INDEX_NONE && RoleOf[Person] < From)) continue;
			Seen[Person] = true;
			if (RoleOf[Person] != INDEX_NONE && !Place(RoleOf[Person], From, Seen)) continue;
			RoleOf[Person] = Role;
			PersonOf[Role] = Person;
			return true;
		}
		return false;
	}

	bool Solve()
	{
		RoleOf.Init(INDEX_NONE, People.Num());
		PersonOf.Init(INDEX_NONE, Eligible.Num());
		for (int32 Role = 0; Role < Eligible.Num(); ++Role)
		{
			TArray<bool> Seen;
			Seen.Init(false, People.Num());
			if (!Place(Role, 0, Seen)) return false;
		}
		// Improve one role after the other without touching the ones before it.
		for (int32 Role = 0; Role < Eligible.Num(); ++Role)
			for (const int32 Person : Eligible[Role])
			{
				if (Person == PersonOf[Role]) break;
				const int32 Other = RoleOf[Person];
				if (Other != INDEX_NONE && Other < Role) continue;
				const auto People_ = RoleOf, Roles_ = PersonOf;
				RoleOf[PersonOf[Role]] = INDEX_NONE;
				RoleOf[Person] = Role;
				PersonOf[Role] = Person;
				TArray<bool> Seen;
				Seen.Init(false, People.Num());
				Seen[Person] = true;
				if (Other == INDEX_NONE || Place(Other, Role + 1, Seen)) break;
				RoleOf = People_;
				PersonOf = Roles_;
			}
		return true;
	}
};

FString BadCast(const FRow& Spec)
{
	const FRow* Cast = Obj(Spec, TEXT("cast"));
	bool bValid = Cast ? Cast->Values.Num() <= MaxRoles : !Spec.HasField(TEXT("cast"));
	if (Cast)
		for (const auto& Pair : Cast->Values)
		{
			// Names such as "@event.actor" are filled in when the scene begins.
			const FRow* One = AsRow(Pair.Value);
			bValid = bValid && Id(FString(*Pair.Key)) && One && OnlyFields(*One, {TEXT("person"), TEXT("people"), TEXT("role"), TEXT("skill"), TEXT("home"), TEXT("when")}) &&
				OptionalFields(*One, EJson::String, {TEXT("person"), TEXT("role"), TEXT("home")}) && OptionalFields(*One, EJson::Array, {TEXT("people")});
		}
	return bValid ? TEXT("") : TEXT("bad_cast");
}

/** Everybody that a described role can be: one person, a list, or free agents of a role with enough skill. */
static bool Candidates(FContext& C, const FRow& Wanted, TFunctionRef<bool(const FString&)> IsFree, TArray<FString>& Out)
{
	if (!OptionalIds(Wanted, {TEXT("person"), TEXT("role"), TEXT("home")}) || !IdList(Wanted, TEXT("people")) || !OptionalIntegers(Wanted, {TEXT("skill")}, 0, 1000) ||
		!OnlyFields(Wanted, {TEXT("person"), TEXT("people"), TEXT("role"), TEXT("skill"), TEXT("home"), TEXT("when")})) return false;
	if (Wanted.HasField(TEXT("person"))) Out.Add(Str(Wanted, TEXT("person")));
	for (const FValue& V : Arr(Wanted, TEXT("people"))) Out.AddUnique(TextOf(V));
	if (Out.Num() || Wanted.HasField(TEXT("people"))) return true;
	const FRow* Agents = Rows(*C.Root, TEXT("agents"));
	if (!Agents) return true;
	for (const FString& Key : SortedKeys(*Agents))
	{
		const FRow* W = Obj(*Agents, Key);
		if (!W || Out.Num() >= MaxCandidates || Bool(*W, TEXT("retired")) || (Wanted.HasField(TEXT("role")) && Str(*W, TEXT("role")) != Str(Wanted, TEXT("role"))) ||
			(Wanted.HasField(TEXT("home")) && Str(*W, TEXT("home")) != Str(Wanted, TEXT("home"))) || Int(*W, TEXT("skill")) < Int(Wanted, TEXT("skill"))) continue;
		if (IsFree(Key)) Out.Add(Key);
	}
	return true;
}

static FString FindCast(FContext& C, const FRow& A, const FString& Lane, FRow& Cast)
{
	const FRow *Roles = Obj(A, TEXT("roles")), *Described = Obj(A, TEXT("cast"));
	// Whoever is busy cannot be cast. A host may knowingly ask for people who do something else meanwhile.
	const bool bOverlap = Bool(A, TEXT("overlap"));
	auto IsFree = [&](const FString& Person)
	{
		if (Lane != BodyLane) return CommittedTo(*C.Root, Person, Lane).IsEmpty();
		const FString Why = Occupied(*C.Root, Person, C.Now);
		return Why.IsEmpty() || (bOverlap && Why != TEXT("in_scene") && Why != TEXT("retired"));
	};
	TMap<FString,TArray<FString>> Wanted;
	if (Roles)
		for (const FString& Role : SortedKeys(*Roles))
		{
			const FRow* People = Obj(*Roles, Role);
			if (!Id(Role) || !People) return TEXT("invalid_scene");
			if (People->Values.Num() > MaxCandidates) return TEXT("too_many_candidates");
			auto& List = Wanted.Add(Role);
			for (const FString& Person : SortedKeys(*People))
			{
				if (!Id(Person) || !People->HasTypedField<EJson::Boolean>(Person)) return TEXT("invalid_candidate");
				if (Bool(*People, Person)) List.Add(Person);
			}
		}
	if (Described)
		for (const FString& Role : SortedKeys(*Described))
		{
			const FRow* One = Obj(*Described, Role);
			TArray<FString> List;
			if (!Id(Role) || !One || Wanted.Contains(Role) || !Candidates(C, *One, IsFree, List)) return TEXT("invalid_scene");
			Wanted.Add(Role, List);
		}
	if (Wanted.IsEmpty() || Wanted.Num() > MaxRoles) return TEXT("invalid_scene");
	FCasting Casting;
	TArray<FString> Names;
	Wanted.GetKeys(Names);
	Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	for (const FString& Role : Names) for (const FString& Person : Wanted[Role]) Casting.People.AddUnique(Person);
	Casting.People.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
	TMap<FString,int32> Index;
	for (int32 I = 0; I < Casting.People.Num(); ++I) if (IsFree(Casting.People[I])) Index.Add(Casting.People[I], I);
	for (const FString& Role : Names)
	{
		auto& List = Casting.Eligible.AddDefaulted_GetRef();
		for (const FString& Person : Wanted[Role]) if (const int32* Known_ = Index.Find(Person)) List.AddUnique(*Known_);
		List.Sort();
	}
	// A condition is asked only about whoever would get the role. If it does not hold, the next one comes into question.
	TSet<TPair<int32,int32>> Passed;
	int32 Asked = 0;
	bool bUnknown = false;
	for (bool bAgain = true; bAgain;)
	{
		if (!Casting.Solve()) return bUnknown ? TEXT("unknown") : TEXT("no_cast");
		bAgain = false;
		for (int32 I = 0; I < Names.Num(); ++I)
		{
			const FRow* One = Described ? Obj(*Described, Names[I]) : nullptr;
			const TPair<int32,int32> Choice(I, Casting.PersonOf[I]);
			if (!One || !One->HasField(TEXT("when")) || Passed.Contains(Choice)) continue;
			if (++Asked > MaxAsked) return TEXT("too_many_candidates");
			FRow About;
			About.SetStringField(TEXT("person"), Casting.People[Choice.Value]);
			About.SetStringField(TEXT("role"), Names[I]);
			About.SetStringField(TEXT("scene"), Str(A, TEXT("scene")));
			const EPass Pass = Test(C, *One, TEXT("when"), About, TEXT("cast|") + Names[I] + TEXT("|") + Casting.People[Choice.Value]);
			if (!C.Error.IsEmpty()) return C.Error;
			if (Pass == EPass::Yes) { Passed.Add(Choice); continue; }
			bUnknown |= Pass == EPass::Unknown;
			Casting.Eligible[I].Remove(Choice.Value);
			bAgain = true;
		}
	}
	for (int32 I = 0; I < Names.Num(); ++I) Cast.SetStringField(Names[I], Casting.People[Casting.PersonOf[I]]);
	return {};
}

/** Bind a person to a scene, or let the person go. Everything that the person did before steps back. */
static void Join(FContext& C, const FString& Scene, const FRow& S, const FString& Member)
{
	const FString Lane = Str(S, TEXT("lane"), BodyLane);
	Commit(C, Member, Lane, Scene);
	if (Lane != BodyLane || Bool(S, TEXT("overlap")) || !Find(*C.Root, TEXT("agents"), Member)) return;
	LeavePost(C, Member);
	FRow& W = Edit(C, TEXT("agents"), Member);
	W.SetStringField(TEXT("scene"), Scene);
	W.SetStringField(TEXT("duty"), TEXT("scene"));
	W.SetNumberField(TEXT("logical_at"), C.Now);
	W.SetNumberField(TEXT("due"), Int(S, TEXT("deadline")));
	W.SetNumberField(TEXT("token"), Int(W, TEXT("token")) + 1);
	LeaveActivity(W);
	Retune(C, Member, C.Now);
	Announce(C, *Find(*C.Root, TEXT("agents"), Member), TEXT("scene"));
}

static void Leave(FContext& C, const FString& Scene, const FRow& S, const FString& Member)
{
	Uncommit(C, Member, Str(S, TEXT("lane"), BodyLane), Scene);
	const FRow* W = Find(*C.Root, TEXT("agents"), Member);
	if (!W || Str(*W, TEXT("scene")) != Scene) return;
	if (W->HasField(TEXT("route"))) StopRoute(C, Member, C.Now, TEXT("waiting"));
	Edit(C, TEXT("agents"), Member).RemoveField(TEXT("scene"));
	SetFree(C, Member, TEXT("idle"), C.Now, TEXT("scene"));
}

bool StartScene(FContext& C, const FRow& Input, FString& Refusal)
{
	const auto Whole = Completed(C, TEXT("scene"), Input);
	if (!Whole) { Refusal = C.Error; return false; }
	const FRow& A = *Whole;
	const FString Key = Str(A, TEXT("scene")), Lane = Str(A, TEXT("lane"), BodyLane), Lost = Str(A, TEXT("on_lost"), TEXT("cancel"));
	const int64 Deadline = A.HasField(TEXT("within")) ? C.Now + Positive(A, TEXT("within"), 0, LastTick - C.Now) : Int(A, TEXT("deadline"));
	auto Refuse = [&](const FString& Why) { Refusal = Why; return false; };
	const bool bProgram = A.HasField(TEXT("program"));
	const int32 Roles = (Obj(A, TEXT("roles")) ? Obj(A, TEXT("roles"))->Values.Num() : 0) + (Obj(A, TEXT("cast")) ? Obj(A, TEXT("cast"))->Values.Num() : 0);
	if (!Id(Key) || Known(*C.Root, TEXT("scenes"), Key) || !Roles || Roles > MaxRoles || Deadline <= C.Now || !Positive(A, TEXT("quorum"), Roles, Roles) ||
		(A.HasField(TEXT("roles")) && !Obj(A, TEXT("roles"))) || (A.HasField(TEXT("cast")) && !Obj(A, TEXT("cast"))) || !Id(Lane) || !OptionalFields(A, EJson::Boolean, {TEXT("overlap")}) ||
		(Lost != TEXT("cancel") && Lost != TEXT("ignore") && Lost != TEXT("interrupt"))) return Refuse(TEXT("invalid_scene"));
	if (const FString Why = BadProgram(A); !Why.IsEmpty()) return Refuse(Why == TEXT("unknown_role") ? Why : FString(TEXT("invalid_scene")));
	// What the call itself brings is checked like a definition. The definition has been.
	for (const TCHAR* Field : {TEXT("program"), TEXT("cast")})
		if (const FString Why = BadAuthored(C, Input.TryGetField(Field), Field); !Why.IsEmpty()) return Refuse(Why);
	FRow Cast;
	if (const FString Why = FindCast(C, A, Lane, Cast); !Why.IsEmpty()) return Refuse(Why);
	for (const FValue& Need : Arr(A, TEXT("needs"))) if (!Cast.HasField(TextOf(Need))) return Refuse(TEXT("unknown_role"));
	// A step of somebody who is not there would wait for ever.
	for (const FString& Role : RolesOf(Arr(A, TEXT("program")))) if (!Cast.HasField(Role)) return Refuse(TEXT("unknown_role"));
	auto S = MakeShared<FRow>();
	S->SetStringField(TEXT("scene"), Key);
	S->SetStringField(TEXT("state"), TEXT("open"));
	S->SetObjectField(TEXT("cast"), Clone(Cast));
	S->SetNumberField(TEXT("generation"), 1);
	S->SetNumberField(TEXT("deadline"), Deadline);
	S->SetNumberField(TEXT("quorum"), Int(A, TEXT("quorum"), Roles));
	S->SetNumberField(TEXT("started_at"), C.Now);
	S->SetStringField(TEXT("issuer"), C.Issuer);
	for (const TCHAR* Field : {TEXT("lane"), TEXT("overlap"), TEXT("on_lost"), TEXT("happening"), TEXT("key"), TEXT("link")}) if (const FValue V = A.TryGetField(Field)) S->SetField(Field, V);
	if (Input.HasField(TEXT("use")))
	{
		S->SetField(TEXT("use"), Input.TryGetField(TEXT("use")));
		S->SetField(TEXT("use_version"), A.TryGetField(TEXT("use_version")));
	}
	// What the definition says stays there. Only fields of this call lie in the scene itself.
	for (const TCHAR* Field : {TEXT("program"), TEXT("on_done"), TEXT("on_timeout"), TEXT("on_cancel")}) if (const FValue V = Input.TryGetField(Field)) S->SetField(Field, V);
	PutRow(C, TEXT("scenes"), Key, S);
	for (const FString& Role : SortedKeys(Cast)) Join(C, Key, *S, Str(Cast, Role));
	const int64 Before = LastTicket(*C.Root);
	if (!Authored(C, Arr(A, TEXT("reserve")), C.Issuer, FRow(), TEXT("reserve"))) { Refusal = C.Error; return false; }
	if (!Find(*C.Root, TEXT("scenes"), Key)) return Refuse(TEXT("cancelled"));
	// Places that were asked for in the same step belong to the scene.
	TArray<FString> Own;
	Each(Rows(*C.Root, TEXT("tickets")), [&](const FString& Ticket, const FRow& T) { if (Int(T, TEXT("sequence")) > Before) Own.Add(Ticket); });
	for (const FString& Ticket : Own) Edit(C, TEXT("tickets"), Ticket).SetStringField(TEXT("scene"), Key);
	if (bProgram)
	{
		BeginProgram(C, Key);
		if (!AdvanceScene(C, Key)) { Refusal = C.Error; return false; }
	}
	return C.Error.IsEmpty();
}

static TSharedRef<FRow> SceneView(const FRow& S)
{
	auto Out = Clone(S);
	for (const TCHAR* Field : {TEXT("program"), TEXT("on_done"), TEXT("on_timeout"), TEXT("on_cancel"), TEXT("ended"), TEXT("closed_at")}) Out->RemoveField(Field);
	return Out;
}

static bool Scene(FContext& C, const FRow& A)
{
	FString Refusal;
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	if (!StartScene(C, A, Refusal)) return C.Fail(Refusal);
	C.Output = SceneView(*CopyOf(*C.Root, TEXT("scenes"), Str(A, TEXT("scene"))));
	return true;
}

/** Steps that a scene runs at its end: its own, or those of its definition. */
static TArray<FValue> ClosingSteps(const FRow& Root, const FRow& S, const TCHAR* Field)
{
	if (S.HasField(Field)) return Arr(S, Field);
	int64 Version = Int(S, TEXT("use_version"));
	const FRow* Spec = Defined(Root, TEXT("scene"), Str(S, TEXT("use")), Version);
	return Spec ? Arr(*Spec, Field) : TArray<FValue>();
}

bool ResolveScene(FContext& C, const FString& Key, const TCHAR* State, const FString& Reason, const TArray<FValue>* Actions)
{
	const auto S = Hold(*C.Root, TEXT("scenes"), Key);
	if (!S || Str(*S, TEXT("state")) != TEXT("open")) return true;
	const bool bDone = FCString::Strcmp(State, TEXT("answered")) == 0;
	FRow& Row = Edit(C, TEXT("scenes"), Key);
	Row.SetStringField(TEXT("state"), State);
	if (!Reason.IsEmpty()) Row.SetStringField(TEXT("reason"), Reason);
	Row.RemoveField(TEXT("threads"));
	const auto Cast = Obj(*S, TEXT("cast")) ? Clone(*Obj(*S, TEXT("cast"))) : MakeShared<FRow>();
	TArray<FValue> Roster;
	FRow Names;
	for (const FString& Role : SortedKeys(*Cast))
	{
		const FString Member = Str(*Cast, Role);
		Leave(C, Key, *S, Member);
		Roster.Add(MakeShared<FJsonValueString>(Member));
		Names.SetStringField(Role, Member);
	}
	Names.SetStringField(TEXT("scene"), Key);
	if (Actions && !Authored(C, *Actions, C.Issuer)) return false;
	{
		// The stops of its own journeys end with the scene. If it did not take place, so does everything that it has
		// reserved and nobody has entered yet.
		TArray<FString> Open;
		Each(Rows(*C.Root, TEXT("tickets")), [&](const FString& Ticket, const FRow& T)
			{ if (Str(T, TEXT("scene")) == Key && (Bool(T, TEXT("trip")) || (!bDone && Str(T, TEXT("state")) != TEXT("occupied")))) Open.Add(Ticket); });
		Open.Sort();
		for (const FString& Ticket : Open)
		{
			if (!Find(*C.Root, TEXT("tickets"), Ticket)) continue;
			Edit(C, TEXT("tickets"), Ticket).RemoveField(TEXT("scene"));
			if (!EndTicket(C, Ticket, TEXT("released"))) return false;
		}
	}
	const FRow* After = Find(*C.Root, TEXT("scenes"), Key);
	if (!After) return C.Error.IsEmpty();
	auto Event = MakeShared<FRow>();
	for (const TCHAR* Field : {TEXT("scene"), TEXT("state"), TEXT("generation"), TEXT("reason"), TEXT("happening"), TEXT("key"), TEXT("use")}) if (const FValue V = After->TryGetField(Field)) Event->SetField(Field, V);
	Event->SetArrayField(TEXT("roster"), Roster);
	// A program asks several questions, so it counts every answer. Without one each role answers once.
	Event->SetNumberField(TEXT("accepted"), Int(*After, TEXT("answers")) + (Obj(*After, TEXT("accepted")) ? Obj(*After, TEXT("accepted"))->Values.Num() : 0));
	Event->SetNumberField(TEXT("logical_at"), C.Now);
	Report(C, TEXT("scene_resolved"), Event, FateOfScene(Key, *S));
	const auto Record = Clone(*After);
	Close(C, TEXT("scenes"), Key, {TEXT("program"), TEXT("on_done"), TEXT("on_timeout"), TEXT("on_cancel"), TEXT("waits"), TEXT("stalled"), TEXT("resume_at"), TEXT("moving")});
	// An answer of a guest may end a scene of the host. What follows is still the business of the host.
	const FAuthor Author(C, Str(*S, TEXT("issuer")));
	const FOccasion End(C, FateOfScene(Key, *S) + TEXT("|") + State);
	RunOrOwe(C, TEXT("scene"), Key, ClosingSteps(*C.Root, *S, bDone ? TEXT("on_done") : FCString::Strcmp(State, TEXT("timeout")) == 0 ? TEXT("on_timeout") : TEXT("on_cancel")), Str(*S, TEXT("issuer")), Names);
	HappeningEnded(C, Key, *Record);
	return C.Error.IsEmpty();
}

/** Take a role out of play. The person stays reserved until a replacement, a return or the deadline. */
static void Interrupt(FContext& C, const FString& Key, const FString& Role)
{
	if (!Find(*C.Root, TEXT("scenes"), Key)) return;
	FRow& S = Edit(C, TEXT("scenes"), Key);
	const FString Member = Str(Ensure(S, TEXT("cast")), Role);
	Ensure(S, TEXT("accepted")).RemoveField(Role);
	Ensure(S, TEXT("interrupted")).SetStringField(Role, Member);
	FRow& Lives = Ensure(S, TEXT("role_generations"));
	Lives.SetNumberField(Role, Int(Lives, Role, 1) + 1);
	S.SetNumberField(TEXT("generation"), Int(S, TEXT("generation")) + 1);
	PauseRole(C, Key, Role, true);
}

static bool Signal(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("scene")), Role = Str(A, TEXT("role")), Member = Str(A, TEXT("member"), C.bResolvedIntent ? C.Issuer : FString());
	const auto& Actions = Arr(A, TEXT("actions"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("timeout"), TEXT("cancel"), TEXT("interrupt"), TEXT("resume"), TEXT("eligible")}) || !OptionalFields(A, EJson::Array, {TEXT("actions"), TEXT("interrupt_actions")}) ||
		!OptionalIds(A, {TEXT("role"), TEXT("member"), TEXT("replacement"), TEXT("wait")}) || !OptionalIntegers(A, {TEXT("role_generation"), TEXT("generation")}, 1)) return C.Fail(TEXT("invalid_signal"));
	if (C.bResolvedIntent && (Member != C.Issuer || A.HasField(TEXT("replacement")) || Bool(A, TEXT("cancel")) || Bool(A, TEXT("timeout")) || Bool(A, TEXT("interrupt")) || Bool(A, TEXT("resume"))))
		return C.Fail(TEXT("not_cast"));
	const auto S = Hold(*C.Root, TEXT("scenes"), Key);
	if (!S) return C.Fail(Known(*C.Root, TEXT("scenes"), Key) ? TEXT("stale_wait") : TEXT("unknown_scene"));
	if (IsDamaged(TEXT("scenes"), Key, *S)) return C.Fail(TEXT("damaged_row"));
	if (Str(*S, TEXT("state")) != TEXT("open") || Int(A, TEXT("generation"), C.bResolvedIntent ? -1 : Int(*S, TEXT("generation"))) != Int(*S, TEXT("generation"))) return C.Fail(TEXT("stale_wait"));
	const FRow *Cast = Obj(*S, TEXT("cast")), *Interrupted = Obj(*S, TEXT("interrupted")), *Lives = Obj(*S, TEXT("role_generations")), *Accepted = Obj(*S, TEXT("accepted"));
	const int64 Deadline = Int(*S, TEXT("deadline"));
	if (C.Now >= Deadline)
	{
		if (!Bool(A, TEXT("timeout"))) return C.Fail(TEXT("stale_wait"));
		if (!ResolveScene(C, Key, TEXT("timeout"), {}, &Actions)) return false;
	}
	else if (Bool(A, TEXT("cancel")))
	{
		if (!ResolveScene(C, Key, TEXT("cancelled"), {}, &Actions)) return false;
	}
	else
	{
		if (Bool(A, TEXT("timeout")) || !Id(Member) || !Cast || Str(*Cast, Role) != Member) return C.Fail(TEXT("not_cast"));
		const int64 Life = Lives ? Int(*Lives, Role, 1) : 1;
		if (Int(A, TEXT("role_generation"), Life) != Life) return C.Fail(TEXT("stale_wait"));
		const bool bInterrupted = Interrupted && Interrupted->HasField(Role);
		if (Bool(A, TEXT("interrupt")))
		{
			if (A.HasField(TEXT("replacement")) || bInterrupted) return C.Fail(TEXT("stale_wait"));
			Interrupt(C, Key, Role);
			if (!Authored(C, Arr(A, TEXT("interrupt_actions")), C.Issuer)) return false;
		}
		else if (A.HasField(TEXT("replacement")))
		{
			const FString Next = Str(A, TEXT("replacement")), Lane = Str(*S, TEXT("lane"), BodyLane);
			const FString Busy = Lane == BodyLane ? Occupied(*C.Root, Next, C.Now) : CommittedTo(*C.Root, Next, Lane);
			if (!Id(Next) || !(Busy.IsEmpty() || (Bool(*S, TEXT("overlap")) && Busy != TEXT("in_scene") && Busy != TEXT("retired"))) || !Bool(A, TEXT("eligible"))) return C.Fail(TEXT("bad_replacement"));
			if (!bInterrupted) PauseRole(C, Key, Role, true);
			if (!Find(*C.Root, TEXT("scenes"), Key)) return C.Fail(TEXT("stale_wait"));
			Leave(C, Key, *S, Member);
			Join(C, Key, *S, Next);
			FRow& Row = Edit(C, TEXT("scenes"), Key);
			Ensure(Row, TEXT("cast")).SetStringField(Role, Next);
			Ensure(Row, TEXT("accepted")).RemoveField(Role);
			Ensure(Row, TEXT("interrupted")).RemoveField(Role);
			Ensure(Row, TEXT("role_generations")).SetNumberField(Role, Life + 1);
			Row.SetNumberField(TEXT("generation"), Int(Row, TEXT("generation")) + 1);
			PauseRole(C, Key, Role, false);
			MoveOn(C, Key);
		}
		else
		{
			if (bInterrupted)
			{
				if (!Bool(A, TEXT("resume")) || !Bool(A, TEXT("eligible"))) return C.Fail(TEXT("interrupted"));
				Ensure(Edit(C, TEXT("scenes"), Key), TEXT("interrupted")).RemoveField(Role);
				PauseRole(C, Key, Role, false);
			}
			if (bInterrupted && S->HasField(TEXT("threads")) && !A.HasField(TEXT("wait")))
			{
				// Coming back is no answer. The role goes on with the step that it has left.
				MoveOn(C, Key);
				if (!Authored(C, Actions, C.Issuer)) return false;
			}
			else if (S->HasField(TEXT("threads")))
			{
				if (!SignalProgram(C, Key, Str(A, TEXT("wait")), Role, Member)) return false;
				if (!Authored(C, Actions, C.Issuer)) return false;
			}
			else
			{
				if (Accepted && Accepted->HasField(Role)) return C.Fail(TEXT("already_signalled"));
				FRow& Row = Edit(C, TEXT("scenes"), Key);
				FRow& Answers = Ensure(Row, TEXT("accepted"));
				Answers.SetStringField(Role, Member);
				if (Answers.Values.Num() >= Int(Row, TEXT("quorum")) && !ResolveScene(C, Key, TEXT("answered"), {}, &Actions)) return false;
			}
		}
	}
	const FRow* After = Known(*C.Root, TEXT("scenes"), Key);
	if (!After) return C.Fail(TEXT("unknown_scene"));
	if (!C.bResolvedIntent)
	{
		C.Output = SceneView(*After);
		for (const TCHAR* Field : {TEXT("accepted"), TEXT("interrupted"), TEXT("role_generations")}) if (!C.Output->HasField(Field)) C.Output->SetObjectField(Field, MakeShared<FRow>());
		return C.Error.IsEmpty();
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetStringField(TEXT("scene"), Key);
	C.Output->SetStringField(TEXT("state"), Str(*After, TEXT("state")));
	C.Output->SetNumberField(TEXT("generation"), Int(*After, TEXT("generation")));
	return C.Error.IsEmpty();
}

void LosePlace(FContext& C, const FString& Key, const FString& Ticket, const TCHAR* State)
{
	const auto S = Hold(*C.Root, TEXT("scenes"), Key);
	if (!S || Str(*S, TEXT("state")) != TEXT("open")) return;
	bool bOfProgram = false;
	Each(Obj(*S, TEXT("threads")), [&](const FString&, const FRow& Thread) { bOfProgram |= Str(Thread, TEXT("ticket")) == Ticket; });
	// The program asked for this place itself and has its own answer.
	if (bOfProgram) { MoveOn(C, Key); return; }
	const FString Policy = Str(*S, TEXT("on_lost"), TEXT("cancel"));
	if (Policy == TEXT("cancel")) ResolveScene(C, Key, TEXT("cancelled"), TEXT("place_lost"));
	if (Policy != TEXT("interrupt")) return;
	const FRow* T = Known(*C.Root, TEXT("tickets"), Ticket);
	const FString Holder = T ? Str(*T, TEXT("holder")) : FString();
	const auto Cast = Obj(*S, TEXT("cast")) ? Clone(*Obj(*S, TEXT("cast"))) : MakeShared<FRow>();
	for (const FString& Role : SortedKeys(*Cast))
		if (Str(*Cast, Role) == Holder && !(Obj(*S, TEXT("interrupted")) && Obj(*S, TEXT("interrupted"))->HasField(Role))) Interrupt(C, Key, Role);
}

void LeaveScenes(FContext& C, const FString& Member)
{
	const FRow* All = Rows(*C.Root, TEXT("scenes"));
	if (!All) return;
	for (const FString& Key : SortedKeys(*All))
	{
		const auto S = Hold(*C.Root, TEXT("scenes"), Key);
		if (!S || Str(*S, TEXT("state")) != TEXT("open") || !Obj(*S, TEXT("cast"))) continue;
		for (const FString& Role : SortedKeys(*Obj(*S, TEXT("cast"))))
			if (Str(*Obj(*S, TEXT("cast")), Role) == Member)
			{
				Leave(C, Key, *S, Member);
				if (!(Obj(*S, TEXT("interrupted")) && Obj(*S, TEXT("interrupted"))->HasField(Role))) Interrupt(C, Key, Role);
			}
	}
}

bool RegisterScenes()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_scene"), &ESG::Simulation::Scene, TEXT("host scene:id roles:object? cast:object? deadline:int? within:count? quorum:count? reserve:steps? use:id? use_version:count? program:array? needs:ids? lane:id? overlap:bool? on_lost:cancel|ignore|interrupt? on_done:steps? on_timeout:steps? on_cancel:steps? > scene:id state:id cast:object generation:int deadline:int"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_signal"), &ESG::Simulation::Signal, TEXT("scene:id generation:count? role:id? member:id? role_generation:count? wait:id? timeout:bool? cancel:bool? interrupt:bool? resume:bool? eligible:bool? replacement:id? actions:steps? interrupt_actions:steps? > scene:id state:id generation:int"));
	return true;
}
}
