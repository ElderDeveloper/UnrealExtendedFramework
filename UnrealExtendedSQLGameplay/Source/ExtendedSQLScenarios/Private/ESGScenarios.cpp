// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"
#include "ESGAlarm.h"
#include "ESGContent.h"
#include "ESGOpening.h"
#include "ESGTransfer.h"

namespace ESG::Scenarios
{
struct FIdentity
{
	FString Writer;
	FString Projection;
};

static FIdentity Identity(TSharedRef<FESQLSession> Session)
{
	check(IsInGameThread());
	if (!Session->IsOpen()) return {};
	static TMap<FESQLSession*, FIdentity> Sessions;
	auto* Db = &Session.Get();
	if (const auto* Existing = Sessions.Find(Db)) return *Existing;
	Session->OnClosed().AddLambda([Db](){ Sessions.Remove(Db); });
	// A public replacement fence must not reveal the private writer token.
	return Sessions.Add(Db,FIdentity{
		TEXT("session_")+FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower(),
		TEXT("view_")+FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower()});
}
}

FString ESG::ScenarioAuthority(TSharedRef<FESQLSession> Session)
{
	return Scenarios::Identity(Session).Writer;
}

void ESG::ScenarioDispatches(TSharedRef<FESQLSession> Session, const FESGResult& Result,
	TFunctionRef<void(const FJsonObject&)> Send)
{
	if (!Result.bAccepted || !Result.bTerminal || Result.bReplay || !Result.Reason.IsEmpty()) return;
	for (const auto& V : Result.Events)
	{
		const auto* Event = ESG::World::AsRow(V);
		if (Session->IsOpen() && Event && Str(*Event, TEXT("event")) == TEXT("scenario_dispatch_ready") &&
			Str(*Event, TEXT("authority")) == ScenarioAuthority(Session) && Obj(*Event, TEXT("payload"))) Send(*Event);
	}
}

// Who takes part in a run and how it begins, goes on and ends.
namespace ESG::Scenarios
{
static constexpr int32 MaxAdmissions = 1024;
static constexpr int32 MaxSpectators = 64;

// --- Definitions

static bool Choice(const FRow& A, const TCHAR* Field, std::initializer_list<const TCHAR*> Values)
{
	if (!A.HasField(Field)) return true;
	for (const TCHAR* Value : Values) if (A.HasTypedField<EJson::String>(Field) && Str(A, Field) == Value) return true;
	return false;
}

/** Everything that a run needs to know before anybody pays for a place in it. */
static bool ValidPlan(FContext& C, const FRow& A, TArray<FValue>& Lonely)
{
	const int64 Seats = Positive(A, TEXT("seats"), 1, 64), Quorum = Positive(A, TEXT("quorum"), 1, Seats);
	if (!Seats || !Quorum || !Positive(A, TEXT("version"), 1) || !OptionalIds(A, {TEXT("late_phase"), TEXT("destination"), TEXT("home"), TEXT("ruleset"), TEXT("difficulty"), TEXT("first")}) ||
		!OptionalIntegers(A, {TEXT("seed")}, 0) || !OptionalIntegers(A, {TEXT("quote"), TEXT("load_ms"), TEXT("first_ms"), TEXT("trial_ms"), TEXT("grace_ms"), TEXT("reopen_ms"), TEXT("hold_ms"), TEXT("empty_ms")}, 1, MAX_int32) || !OptionalIntegers(A, {TEXT("return_ms")}, 1, LastTick) ||
		!OptionalIntegers(A, {TEXT("lives"), TEXT("gather_ms")}, 1, MAX_int32) || !Choice(A, TEXT("loses"), {TEXT("all"), TEXT("half"), TEXT("none")}) ||
		!OptionalFields(A, EJson::Object, {TEXT("loops"), TEXT("exit"), TEXT("phases")}) || (A.HasField(TEXT("trial_ms")) && Seats != 1) ||
		!Choice(A, TEXT("last_member"), {TEXT("wait"), TEXT("empty"), TEXT("down"), TEXT("fails")}) || !Choice(A, TEXT("fallen"), {TEXT("lost"), TEXT("home")}) || !Choice(A, TEXT("team_short"), {TEXT("wait"), TEXT("forfeit"), TEXT("fail")}) || !Choice(A, TEXT("offline"), {TEXT("run"), TEXT("pause")}) ||
		!Choice(A, TEXT("roster_visible"), {TEXT("all"), TEXT("team"), TEXT("self")}) || !Choice(A, TEXT("progress_visible"), {TEXT("all"), TEXT("team"), TEXT("self")})) return C.Fail(TEXT("invalid_run"));
	if (const FRow* Loops = Obj(A, TEXT("loops")))
		for (const auto& Pair : Loops->Values) if (!Id(FString(*Pair.Key)) || !Positive(*Loops, FString(*Pair.Key), 0, 128)) return C.Fail(TEXT("invalid_loop"));
	if (const FRow* Exit = Obj(A, TEXT("exit")))
	{
		const bool bClosed = Bool(*Exit, TEXT("closed"));
		if (!IdList(*Exit, TEXT("forks")) || !OptionalFields(*Exit, EJson::Boolean, {TEXT("credit"), TEXT("closed")}) || (bClosed && Exit->Values.Num() > 1) || Arr(*Exit, TEXT("forks")).Num() > 128 ||
			(!bClosed && !Positive(*Exit, TEXT("required"), 0, Arr(*Exit, TEXT("forks")).Num() + int64(Bool(*Exit, TEXT("credit")))))) return C.Fail(TEXT("invalid_exit"));
		// Without phases the host opens the forks and knows their names. Otherwise a wrong one would close the way out for good.
		if (const FRow* Phases = Obj(A, TEXT("phases")))
			for (const auto& Name : Arr(*Exit, TEXT("forks"))) if (!NamesPhase(*Phases, Name->AsString())) { C.Where = TEXT("exit.forks"); return C.Fail(TEXT("invalid_exit")); }
	}
	if (A.HasField(TEXT("teams")))
	{
		const FRow* Teams = Obj(A, TEXT("teams"));
		if (!Teams || Teams->Values.IsEmpty() || Teams->Values.Num() > 64) return C.Fail(TEXT("invalid_team"));
		int64 Capacity = 0, Needed = 0;
		for (const auto& Pair : Teams->Values)
		{
			// A number is the most members of a team. A minimum needs {"max":4,"min":2}.
			const FRow* Team = AsRow(Pair.Value);
			const int64 Most = Team ? Positive(*Team, TEXT("max"), 0, Seats) : Positive(*Teams, FString(*Pair.Key), 0, Seats);
			if (!Id(FString(*Pair.Key)) || !Most || (Team && !OptionalIntegers(*Team, {TEXT("min")}, 0, Most))) return C.Fail(TEXT("invalid_team"));
			Capacity += Most;
			Needed += Team ? Int(*Team, TEXT("min")) : 0;
		}
		if (Capacity < Quorum) return C.Fail(TEXT("no_quorum"));
		// The run could never begin.
		if (Needed > Seats) { C.Where = TEXT("teams"); return C.Fail(TEXT("invalid_team")); }
	}
	if (A.HasField(TEXT("providers")))
	{
		const FRow* Required = Obj(A, TEXT("providers"));
		if (!Required || Required->Values.Num() > 32) return C.Fail(TEXT("invalid_provider"));
		for (const auto& Pair : Required->Values) if (!Id(FString(*Pair.Key)) || !Positive(*Required, FString(*Pair.Key))) return C.Fail(TEXT("invalid_provider"));
	}
	if (A.HasField(TEXT("regenerate")))
	{
		const FRow* Allowed = Obj(A, TEXT("regenerate"));
		if (!Allowed) return C.Fail(TEXT("invalid_regeneration"));
		for (const auto& Pair : Allowed->Values) if ((FString(*Pair.Key) != TEXT("scenery") && FString(*Pair.Key) != TEXT("population")) || !Bool(*Allowed, FString(*Pair.Key))) return C.Fail(TEXT("invalid_regeneration"));
	}
	int32 Work = 0;
	for (const TCHAR* Field : {TEXT("admission"), TEXT("resumed")}) if (!CheckList(C, A, Field) || !CheckNames(C, A.TryGetField(Field), {}, Field)) return false;
	if (!CheckList(C, A, TEXT("hand_over")) || !CheckNames(C, A.TryGetField(TEXT("hand_over")), {TEXT("lot"), TEXT("asset"), TEXT("count"), TEXT("player")}, TEXT("hand_over"))) return false;
	for (const TCHAR* Field : {TEXT("compensation"), TEXT("cleanup"), TEXT("income"), TEXT("rollover")}) if (!CheckList(C, A, Field) || !CheckNames(C, A.TryGetField(Field), {TEXT("state"), TEXT("success")}, Field)) return false;
	for (const TCHAR* Field : {TEXT("cleanup"), TEXT("income"), TEXT("rollover")}) Work += Arr(A, Field).Num();
	// The settlement is one transaction. Refuse one that cannot fit before anybody plays.
	if (Work > EndSteps) return C.Fail(TEXT("settlement_too_large"));
	return CheckTooFew(C, A) && CheckPhases(C, A, Lonely);
}

static const TCHAR* const PlanFields[] = {TEXT("version"), TEXT("seats"), TEXT("quorum"), TEXT("seed"), TEXT("quote"), TEXT("ruleset"), TEXT("difficulty"), TEXT("digest"), TEXT("destination"), TEXT("home"), TEXT("late_phase"),
	TEXT("load_ms"), TEXT("first_ms"), TEXT("trial_ms"), TEXT("grace_ms"), TEXT("reopen_ms"), TEXT("hold_ms"), TEXT("empty_ms"), TEXT("return_ms"), TEXT("loops"), TEXT("exit"), TEXT("teams"), TEXT("providers"), TEXT("regenerate"), TEXT("phases"), TEXT("first"),
	TEXT("last_member"), TEXT("team_short"), TEXT("offline"), TEXT("roster_visible"), TEXT("progress_visible"), TEXT("admission"), TEXT("compensation"), TEXT("cleanup"), TEXT("income"), TEXT("rollover"), TEXT("resumed"),
	TEXT("lives"), TEXT("loses"), TEXT("gather_ms"), TEXT("hand_over"), TEXT("fallen"), TEXT("too_few")};

bool CheckPlan(FContext& C, const FRow& Plan)
{
	TArray<FValue> Lonely;
	if (!ValidPlan(C, Plan, Lonely)) return false;
	// A definition may be loaded before the actions of the project. A run that goes on without them could never end.
	const FString Missing = NotInstalled(C, MakeShared<FJsonValueObject>(Clone(Plan)));
	return Missing.IsEmpty() || C.Fail(TEXT("missing_handler_") + Missing);
}

static bool Define(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("definition")), Was = Str(A, TEXT("was"));
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Id(Key) || !OptionalIds(A, {TEXT("was")}) || !OptionalFields(A, EJson::Boolean, {TEXT("close")})) return C.Fail(TEXT("invalid_run"));
	if (!Was.IsEmpty())
	{
		const FHeld Known = Hold(Family(*C.Root, TEXT("definitions")), Was);
		if (Was == Key || !Known || Hold(Family(*C.Root, TEXT("definitions")), Key)) return C.Fail(TEXT("invalid_rename"));
		Table(C, TEXT("definitions")).SetObjectField(Key, Clone(*Known));
		Table(C, TEXT("definitions")).RemoveField(Was);
		// Running runs and the plans of every feature may name it. Nobody is left out.
		FRow Follow;
		Follow.SetStringField(TEXT("kind"), TEXT("mission"));
		Follow.SetStringField(TEXT("from"), Was);
		Follow.SetStringField(TEXT("to"), Key);
		TGuardValue<FString> Everybody(C.Module, TEXT("rules"));
		TGuardValue<FString> Nobody(C.CallingFeature, TEXT("rules"));
		if (!C.Run(TEXT("rule_rename"), Follow)) return false;
		C.Output = MakeShared<FRow>();
	}
	const FHeld Old = Hold(Family(*C.Root, TEXT("definitions")), Key);
	const int64 Before = Old ? Int(*Old, TEXT("revision")) : 0;
	if (Int(A, TEXT("revision"), -1) != Before) return C.Fail(TEXT("stale_definition"));
	// Nothing but another name.
	if (!Was.IsEmpty() && !A.HasField(TEXT("phases"))) { C.Output->SetNumberField(TEXT("revision"), Before); return true; }
	if (Bool(A, TEXT("close")))
	{
		// Runs keep their own copy. Content that would create a run of it needs it still.
		if (!Old) return C.Fail(TEXT("missing_definition"));
		FRow Asked;
		Asked.SetStringField(TEXT("kind"), TEXT("mission"));
		Asked.SetStringField(TEXT("id"), Key);
		if (!C.Run(TEXT("rule_uses"), Asked)) return false;
		if (const auto& Places = Arr(*C.Output, TEXT("places")); Places.Num()) { C.Where = Places[0]->AsString(); return C.Fail(TEXT("definition_in_use")); }
		C.Output = MakeShared<FRow>();
		Table(C, TEXT("definitions")).RemoveField(Key);
		return true;
	}
	auto Row = MakeShared<FRow>();
	for (const TCHAR* Field : PlanFields) if (const FValue V = A.TryGetField(Field)) Row->SetField(Field, V);
	TArray<FValue> Lonely;
	if (!ValidPlan(C, *Row, Lonely)) return false;
	Row->SetNumberField(TEXT("revision"), Before + 1);
	Table(C, TEXT("definitions")).SetObjectField(Key, Row);
	C.Output->SetNumberField(TEXT("revision"), Before + 1);
	if (Lonely.Num()) C.Output->SetArrayField(TEXT("unreachable"), Lonely);
	return true;
}

static bool CreateRun(FContext& C, const FRow& A)
{
	const FString Run = Str(A, TEXT("run"));
	if (C.bResolvedIntent || !Id(Run) || FindRun(*C.Root, Run).Head || !OptionalIntegers(A, {TEXT("epoch")}, 1, 1)) return C.Fail(TEXT("invalid_run"));
	auto Plan = MakeShared<FRow>();
	if (A.HasField(TEXT("definition")))
	{
		const FHeld Shared = Hold(Family(*C.Root, TEXT("definitions")), Str(A, TEXT("definition")));
		if (!Shared) return C.Fail(TEXT("missing_definition"));
		// The run keeps the version that it began with, whatever happens to the definition later.
		Plan->Values = Shared->Values;
		Plan->SetStringField(TEXT("definition"), Str(A, TEXT("definition")));
	}
	TArray<FValue> Own;
	for (const TCHAR* Field : PlanFields) if (const FValue V = A.TryGetField(Field)) { Plan->SetField(Field, V); Own.Add(Text(Field)); }
	if (!CheckPlan(C, *Plan)) return false;
	// A later version of the definition does not replace what this run chose for itself.
	if (Own.Num() && A.HasField(TEXT("definition"))) Plan->SetArrayField(TEXT("own"), Own);
	// Site choices and ties follow the seed, so a run without one gets a secret one.
	if (!Plan->HasField(TEXT("seed"))) Plan->SetNumberField(TEXT("seed"), int64(C.Random(TEXT("seed|") + Run) * MAX_int32));
	auto Head = MakeShared<FRow>();
	Head->SetStringField(TEXT("run"), Run);
	Head->SetStringField(TEXT("state"), TEXT("forming"));
	Head->SetNumberField(TEXT("seats"), Int(*Plan, TEXT("seats"), 1));
	Head->SetNumberField(TEXT("quorum"), Int(*Plan, TEXT("quorum"), 1));
	for (const TCHAR* Field : {TEXT("roster"), TEXT("objectives"), TEXT("inventory"), TEXT("epoch")}) Head->SetNumberField(Field, 1);
	if (Plan->HasField(TEXT("quote"))) Head->SetField(TEXT("quote"), Plan->TryGetField(TEXT("quote")));
	if (Plan->HasField(TEXT("gather_ms"))) Head->SetNumberField(TEXT("gather_until"), C.Now + Int(*Plan, TEXT("gather_ms")));
	if (A.HasField(TEXT("authority")))
	{
		Head->SetStringField(TEXT("authority"), Str(A, TEXT("authority")));
		if (!Authorized(C, *Head, A)) return C.Fail(TEXT("stale_authority"));
	}
	if (const FString Session = Opening::Session(C); !Session.IsEmpty()) Head->SetStringField(TEXT("session"), Session);
	C.Output = Clone(*Head);
	for (const TCHAR* Field : {TEXT("authority"), TEXT("session")}) C.Output->RemoveField(Field);
	Table(C, TEXT("plans")).SetObjectField(Run, Clone(*Plan));
	Table(C, TEXT("runs")).SetObjectField(Run, Head);
	return true;
}

// --- The roster

static int64 TeamLimit(const FRow& Plan, const FString& Team, const TCHAR* Field)
{
	const FRow* Teams = Obj(Plan, TEXT("teams"));
	const FRow* Row = Teams ? Obj(*Teams, Team) : nullptr;
	return Row ? Int(*Row, Field) : Teams && FCString::Strcmp(Field, TEXT("max")) == 0 ? Int(*Teams, Team) : 0;
}
static int32 TeamSize(const FRow& Root, const FString& Run, const FString& Team)
{
	int32 Count = 0;
	for (const FString& Key : PartsOf(Root, Part::Members, Run))
		if (const FHeld P = PartOf(Root, Part::Members, Run, Key); !Bool(*P, TEXT("final")) && !Spectates(*P) && Str(*P, TEXT("team")) == Team) ++Count;
	return Count;
}
bool CheckRoster(const FContext& C, const FRun& Run, const FRow& Plan)
{
	const FRow* Teams = Obj(Plan, TEXT("teams"));
	for (const FString& Key : Teams ? PartsOf(*C.Root, Part::Members, Run.Key) : TArray<FString>())
		if (const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Key); !Bool(*P, TEXT("final")) && !Spectates(*P) && !Teams->HasField(Str(*P, TEXT("team")))) return false;
	return true;
}
static bool SeatAvailable(const FContext& C, const FRun& Run, const FString& Team)
{
	if (!Obj(*Run.Plan, TEXT("teams"))) return Team.IsEmpty() || Id(Team);
	return TeamSize(*C.Root, Run.Key, Team) < TeamLimit(*Run.Plan, Team, TEXT("max"));
}

void Elect(FContext& C, const FString& Run)
{
	// Whoever led when the run ended stays the one that the steps of the end mean.
	if (const FRun R = FindRun(*C.Root, Run); R.Is(TEXT("closed")) || R.Is(TEXT("cancelling")) || R.Is(TEXT("cancelled"))) return;
	FString Next;
	int64 Order = MAX_int64;
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run, Key);
		if (!Bool(*P, TEXT("connected")) || Bool(*P, TEXT("final")) || Bool(*P, TEXT("arriving")) || Spectates(*P)) continue;
		if (const int64 Position = Int(*P, TEXT("admission")); Position < Order) { Order = Position; Next = Key; }
	}
	FRow& Head = Edit(C, Run);
	if (const FString Last = Str(Head, TEXT("leader")); Next.IsEmpty() && !Last.IsEmpty()) Head.SetStringField(TEXT("led_by"), Last);
	Head.SetStringField(TEXT("leader"), Next);
}

static bool Join(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("participant")), Team = Str(A, TEXT("team"));
	const bool bSpectator = Str(A, TEXT("role")) == TEXT("spectator");
	if (!Run || !Id(Key) || !OptionalIds(A, {TEXT("role"), TEXT("team")}) || !IdList(A, TEXT("credit")) || Int(*Run, TEXT("roster")) != Int(A, TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	// Somebody who only watches may also come while the crew is loading.
	const bool bLate = Run.Is(TEXT("active")) || (bSpectator && Run.Is(TEXT("preparing"))), bLoads = Bool(A, TEXT("loading"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("loading")}) || (bLoads && (!Run.Is(TEXT("active")) || !Obj(*Run, TEXT("travel"))))) return C.Fail(TEXT("invalid_travel"));
	if (Run->HasField(TEXT("quote")) && !bSpectator && Int(A, TEXT("quote")) != Int(*Run, TEXT("quote"))) return C.Fail(TEXT("stale_quote"));
	// What a seat reserves has to come back when its player leaves the lobby.
	if (!OptionalFields(A, EJson::Array, {TEXT("reserve"), TEXT("release")}) || (bLate && A.HasField(TEXT("release"))) || (!bLate && !Arr(A, TEXT("reserve")).IsEmpty() && Arr(A, TEXT("release")).IsEmpty())) return C.Fail(TEXT("invalid_hold"));
	for (const TCHAR* Field : {TEXT("reserve"), TEXT("release")})
		if (!CheckList(C, A, Field) || !CheckNames(C, A.TryGetField(Field), {TEXT("participant"), TEXT("player")}, Field)) return false;
	if (bLate && !bSpectator)
	{
		if (!Run.Plan->HasField(TEXT("late_phase")) || Str(A, TEXT("phase")) != Str(*Run.Plan, TEXT("late_phase")) || Int(A, TEXT("sequence"), -1) <= Int(*Run, TEXT("sequence"))) return C.Fail(TEXT("unsafe_entry"));
	}
	else if (!Run.Is(TEXT("forming")) && !bLate) return C.Fail(TEXT("roster_changed"));
	const TArray<FString> Party = PartsOf(*C.Root, Part::Members, Run.Key);
	if (Party.Contains(Key) || Party.Num() >= MaxAdmissions) return C.Fail(TEXT("no_seat"));
	int32 Seats = 0, Watching = 0;
	for (const FString& Other : Party)
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Other);
		if (Bool(*P, TEXT("final"))) continue;
		if (Str(*P, TEXT("player")) == C.Issuer) return C.Fail(TEXT("duplicate_admission"));
		++(Spectates(*P) ? Watching : Seats);
	}
	// Somebody who only watches needs no seat.
	if (bSpectator ? Watching >= MaxSpectators : Seats >= Int(*Run, TEXT("seats"))) return C.Fail(TEXT("no_seat"));
	if (bSpectator ? !Team.IsEmpty() : !SeatAvailable(C, Run, Team)) return C.Fail(TEXT("invalid_team"));
	const int64 Roster = Int(*Run, TEXT("roster"));
	auto P = MakeShared<FRow>();
	P->SetStringField(TEXT("player"), C.Issuer);
	P->SetStringField(TEXT("participant"), Key);
	P->SetStringField(TEXT("run"), Run.Key);
	P->SetStringField(TEXT("role"), Str(A, TEXT("role"), TEXT("member")));
	P->SetStringField(TEXT("team"), Team);
	P->SetNumberField(TEXT("admission"), Roster);
	if (bLate)
	{
		P->SetNumberField(TEXT("sequence"), bSpectator ? Int(*Run, TEXT("sequence")) : Int(A, TEXT("sequence")));
		if (!bSpectator) P->SetStringField(TEXT("phase"), Str(A, TEXT("phase")));
		// A right to something from before the entry exists only when the host names it.
		if (A.HasField(TEXT("credit"))) P->SetArrayField(TEXT("credit"), Arr(A, TEXT("credit")));
	}
	P->SetStringField(TEXT("state"), TEXT("standing"));
	P->SetNumberField(TEXT("life"), 1);
	P->SetNumberField(TEXT("connection"), 1);
	P->SetBoolField(TEXT("connected"), true);
	// Until scenario_arrive nothing can happen to this member and nothing is earned.
	if (bLoads) P->SetBoolField(TEXT("arriving"), true);
	if (!Arr(A, TEXT("release")).IsEmpty()) P->SetArrayField(TEXT("release"), Arr(A, TEXT("release")));
	if (!bLate && !bSpectator && Run.Plan->HasField(TEXT("hold_ms"))) P->SetNumberField(TEXT("hold_until"), C.Now + Int(*Run.Plan, TEXT("hold_ms")));
	PutPart(C, Part::Members, Run.Key, Key, P);
	Edit(C, Run.Key).SetNumberField(TEXT("roster"), Roster + 1);
	if (bSpectator && Run.Is(TEXT("forming")))
		for (const FString& Other : Party)
			// Nobody has to agree to an onlooker. What the crew has agreed to stands.
			if (const FHeld Seat = PartOf(*C.Root, Part::Members, Run.Key, Other); !Bool(*Seat, TEXT("final")) && Int(*Seat, TEXT("ready")) == Roster) EditPart(C, Part::Members, Run.Key, Other).SetNumberField(TEXT("ready"), Roster + 1);
	if (Str(*Run, TEXT("leader")).IsEmpty()) Elect(C, Run.Key);
	if (!bSpectator && Edit(C, Run.Key).HasField(TEXT("empty_at"))) Edit(C, Run.Key).RemoveField(TEXT("empty_at"));
	if (bLate && !MatchSubjects(C, Run.Key)) return false;
	if (!Perform(C, Run.Key, Arr(A, TEXT("reserve")), {{TEXT("participant"), Text(Key)}, {TEXT("player"), Text(C.Issuer)}})) return false;
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("roster"), Roster + 1);
	return true;
}

static bool Ready(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	if (!Run || !Run.Is(TEXT("forming")) || Int(*Run, TEXT("roster")) != Int(A, TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	const FString Key = Str(A, TEXT("participant"));
	const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Key);
	if (!P || Bool(*P, TEXT("final")) || Str(*P, TEXT("player")) != C.Issuer || !Bool(*P, TEXT("connected"))) return C.Fail(TEXT("not_member"));
	if (Run->HasField(TEXT("quote")) && Int(A, TEXT("quote")) != Int(*Run, TEXT("quote"))) return C.Fail(TEXT("stale_quote"));
	const int64 Roster = Int(*Run, TEXT("roster")), Quote = Int(*Run, TEXT("quote"));
	FRow& Row = EditPart(C, Part::Members, Run.Key, Key);
	Row.SetNumberField(TEXT("quote"), Quote);
	Row.SetNumberField(TEXT("ready"), Roster);
	if (Run->HasField(TEXT("gather_until")))
	{
		// Nobody is left to wait for. The next wake begins.
		int64 Waiting = Int(*Run, TEXT("seats"));
		for (const FString& Other : PartsOf(*C.Root, Part::Members, Run.Key))
			if (const FHeld Seat = PartOf(*C.Root, Part::Members, Run.Key, Other); Standing(*Seat) && Seat->HasField(TEXT("ready"))) --Waiting;
		if (Waiting <= 0) Edit(C, Run.Key).SetNumberField(TEXT("gather_until"), C.Now);
	}
	return true;
}

/** Freeze the starters. Spectators neither count nor have to agree. */
bool Prepare(FContext& C, const FRun& Run, const FRow& A)
{
	if (!Run.Is(TEXT("forming")) || Int(*Run, TEXT("roster")) != Int(A, TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	if (!OptionalIntegers(A, {TEXT("sequence")}, 0)) return C.Fail(TEXT("invalid_sequence"));
	if (Run->HasField(TEXT("quote")) && Int(A, TEXT("quote")) != Int(*Run, TEXT("quote"))) return C.Fail(TEXT("stale_quote"));
	int32 Members = 0;
	const TArray<FString> Party = PartsOf(*C.Root, Part::Members, Run.Key);
	for (const FString& Key : Party)
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Key);
		if (Bool(*P, TEXT("final"))) continue;
		if (!Spectates(*P) && (Int(*P, TEXT("ready")) != Int(*Run, TEXT("roster")) || Int(*P, TEXT("quote")) != Int(*Run, TEXT("quote")))) return C.Fail(TEXT("not_ready"));
		Members += Standing(*P);
	}
	if (Members < Int(*Run, TEXT("quorum"))) return C.Fail(TEXT("no_quorum"));
	if (const FRow* Teams = Obj(*Run.Plan, TEXT("teams")))
		for (const FString& Team : SortedKeys(*Teams)) if (TeamSize(*C.Root, Run.Key, Team) < TeamLimit(*Run.Plan, Team, TEXT("min"))) return C.Fail(TEXT("team_incomplete"));
	for (const FString& Key : Party)
	{
		if (Bool(*PartOf(*C.Root, Part::Members, Run.Key, Key), TEXT("final"))) continue;
		FRow& P = EditPart(C, Part::Members, Run.Key, Key);
		P.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
		P.RemoveField(TEXT("hold_until"));
	}
	Edit(C, Run.Key).SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
	return true;
}

static bool Start(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	if (!Run || C.bResolvedIntent || Int(*Run, TEXT("roster")) != Int(A, TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	if (!OptionalFields(A, EJson::Boolean, {TEXT("abort")})) return C.Fail(TEXT("invalid_run"));
	if (Run.Is(TEXT("forming")) && Bool(A, TEXT("abort"))) return BeginCancel(C, Run.Key, 128, false);
	if (Run.Is(TEXT("preparing")))
	{
		bool bAborted = false;
		if (!ReleaseTravel(C, Run, A, bAborted)) return false;
		if (bAborted) return true;
	}
	else
	{
		if (Run.Plan->HasField(TEXT("destination"))) return C.Fail(TEXT("travel_required"));
		if (!CheckProviders(C, *Run.Plan, A) || !Prepare(C, Run, A)) return false;
	}
	{
		FRow& Head = Edit(C, Run.Key);
		Head.RemoveField(TEXT("gather_until"));
		Head.SetNumberField(TEXT("start"), C.Now);
		Head.SetStringField(TEXT("state"), TEXT("active"));
	}
	// The seats are paid for now. Nothing of them comes back when somebody leaves later. A refund that is still due to
	// somebody who left the lobby stays.
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run.Key))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Key);
		if (Bool(*P, TEXT("final"))) continue;
		if (P->HasField(TEXT("release"))) EditPart(C, Part::Members, Run.Key, Key).RemoveField(TEXT("release"));
		// Whoever lost the connection while loading has the usual time from now on.
		if (!Bool(*P, TEXT("connected"))) EditPart(C, Part::Members, Run.Key, Key).SetNumberField(TEXT("until"), FMath::Max(Int(*P, TEXT("until")), C.Now + Int(*Run.Plan, TEXT("grace_ms"), 30000)));
	}
	if (!Perform(C, Run.Key, Arr(*Run.Plan, TEXT("admission")), {}, ActorOf(C, Run.Key))) return false;
	const int64 Sequence = Int(*FindRun(*C.Root, Run.Key), TEXT("sequence"));
	auto Notice = MakeShared<FRow>();
	Notice->SetStringField(TEXT("run"), Run.Key);
	Notice->SetNumberField(TEXT("sequence"), Sequence);
	C.EmitOwned(TEXT("scenario_started"), Notice);
	const FRow* Few = Bool(*FindRun(*C.Root, Run.Key), TEXT("too_few")) ? Obj(*Run.Plan, TEXT("too_few")) : nullptr;
	if (Few && !Perform(C, Run.Key, Arr(*Few, TEXT("actions")), {}, ActorOf(C, Run.Key))) return false;
	if (Few && Few->HasField(TEXT("end"))) Conclude(C, Run.Key, Str(*Few, TEXT("end")) == TEXT("success"), TEXT("too_few"));
	else if (Run.Plan->HasField(TEXT("phases")) && !EnterPhase(C, Run.Key, Str(Few ? *Few : *Run.Plan, Few ? TEXT("to") : TEXT("first")), Sequence, FString())) return C.Fail(TEXT("loop_limit"));
	CheckCrew(C, Run.Key);
	C.Output = MakeShared<FRow>();
	C.Output->SetStringField(TEXT("run"), Run.Key);
	C.Output->SetNumberField(TEXT("sequence"), Sequence);
	C.Output->SetStringField(TEXT("state"), TEXT("active"));
	return C.Error.IsEmpty();
}

void Conclude(FContext& C, const FString& Run, bool bSuccess, const FString& Reason, bool bCrew)
{
	const FRun R = FindRun(*C.Root, Run);
	if (!R || (!R.Is(TEXT("active")) && !R.Is(TEXT("resolving"))) || R->HasField(TEXT("ending"))) return;
	auto Ending = MakeShared<FRow>();
	Ending->SetBoolField(TEXT("success"), bSuccess);
	Ending->SetStringField(TEXT("reason"), Reason);
	Ending->SetNumberField(TEXT("at"), C.Now);
	if (bCrew) Ending->SetBoolField(TEXT("crew"), true);
	{
		FRow& Head = Edit(C, Run);
		Head.SetObjectField(TEXT("ending"), Ending);
		Head.RemoveField(TEXT("retry"));
	}
	auto Event = Clone(*Ending);
	for (const TCHAR* Field : {TEXT("at"), TEXT("crew")}) Event->RemoveField(Field);
	Event->SetStringField(TEXT("run"), Run);
	C.EmitOwned(TEXT("scenario_ending"), Event);
}

static void CrewRules(FContext& C, const FString& Run, bool bNow)
{
	FRun R = FindRun(*C.Root, Run);
	if (!R || !R.Is(TEXT("active")) || R->HasField(TEXT("ending"))) return;
	const FString Short = Str(*R.Plan, TEXT("team_short"), TEXT("wait")), Last = Str(*R.Plan, TEXT("last_member"), TEXT("wait"));
	if (const FRow* Teams = Obj(*R.Plan, TEXT("teams")); Teams && Short != TEXT("wait"))
		for (const FString& Team : SortedKeys(*Teams))
		{
			// Every team had its minimum at the start. One that is empty now has lost as well.
			if (TeamSize(*C.Root, Run, Team) >= TeamLimit(*R.Plan, Team, TEXT("min"))) continue;
			if (Short == TEXT("fail")) { Conclude(C, Run, false, TEXT("team_short"), true); return; }
			for (const FString& Key : PartsOf(*C.Root, Part::Members, Run))
				if (const FHeld P = PartOf(*C.Root, Part::Members, Run, Key); !Bool(*P, TEXT("final")) && !Spectates(*P) && Str(*P, TEXT("team")) == Team) Resolve(C, Run, Key, TEXT("forfeited"));
		}
	if (Last == TEXT("wait")) return;
	bool bAnybody = false, bInside = false, bOut = false;
	for (const FString& Key : PartsOf(*C.Root, Part::Members, Run))
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run, Key);
		bOut |= Str(*P, TEXT("state")) == TEXT("extracted");
		if (Bool(*P, TEXT("final")) || Spectates(*P)) continue;
		bInside = true;
		// Somebody who may still come back keeps the run open.
		bAnybody |= Last == TEXT("empty") || Str(*P, TEXT("state")) == TEXT("standing");
	}
	R = FindRun(*C.Root, Run);
	if (bAnybody) { if (R->HasField(TEXT("empty_at"))) Edit(C, Run).RemoveField(TEXT("empty_at")); return; }
	if (!bNow && R->HasField(TEXT("empty_at"))) return;
	const int64 Wait = Int(*R.Plan, TEXT("empty_ms"));
	if (Wait > 0 && !bNow) { Edit(C, Run).SetNumberField(TEXT("empty_at"), ClockOf(C, *R) + Wait); return; }
	// A crew that got out through the exit has made it.
	const bool bMade = bOut && !bInside;
	// What they were at has failed, and the author says where that leads.
	if (!bMade && Last == TEXT("fails") && !bOut && FailPhases(C, Run)) return;
	Conclude(C, Run, bMade, bMade ? TEXT("everybody_out") : TEXT("nobody_left"), true);
}

void CheckCrew(FContext& C, const FString& Run, bool bNow)
{
	CrewRules(C, Run, bNow);
	const FRun R = FindRun(*C.Root, Run);
	if (!C.Error.IsEmpty() || !R || !R.Is(TEXT("active")) || R->HasField(TEXT("ending")) || R->HasField(TEXT("paused_at"))) return;
	// Perhaps only this member was still missing in a phase that everybody has to finish.
	if (MatchSubjects(C, Run)) DecideAll(C, Run);
}

// --- What a member does

static bool FreshExit(const FRow& Head, const FRow& A)
{
	for (const TCHAR* Field : {TEXT("roster"), TEXT("inventory"), TEXT("objectives")}) if (A.HasField(Field) && Int(A, Field, -1) != Int(Head, Field, 1)) return false;
	return true;
}

bool ExitOpen(const FContext& C, const FRun& Run, const FRow& A, FRow* Preview)
{
	const FRow* Exit = Obj(*Run.Plan, TEXT("exit"));
	if (!Exit) return Bool(A, TEXT("gate"));
	// Nobody leaves before the end, which brings them home.
	if (Bool(*Exit, TEXT("closed"))) return false;
	// A phase counts once, whichever of its visits succeeded.
	TSet<FString> Done;
	for (const FString& Key : PartsOf(*C.Root, Part::Forks, Run.Key))
		if (const FHeld F = PartOf(*C.Root, Part::Forks, Run.Key, Key); Str(*F, TEXT("state")) == TEXT("success")) { Done.Add(Key); Done.Add(Str(*F, TEXT("phase"), Key)); }
	int32 Completed = 0;
	for (const auto& Key : Arr(*Exit, TEXT("forks"))) Completed += Done.Contains(Key->AsString());
	if (Bool(*Exit, TEXT("credit")) && Bool(A, TEXT("gate"))) ++Completed;
	if (Preview)
	{
		Preview->SetNumberField(TEXT("completed"), Completed);
		Preview->SetNumberField(TEXT("required"), Int(*Exit, TEXT("required")));
	}
	return Bool(A, TEXT("gate")) && Completed >= Int(*Exit, TEXT("required"));
}

static bool Member(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("participant")), Op = Str(A, TEXT("action"));
	const FHeld P = Run ? PartOf(*C.Root, Part::Members, Run.Key, Key) : FHeld();
	const bool bActive = Run && Run.Is(TEXT("active")), bLoading = Run && Run.Is(TEXT("preparing"));
	// In the lobby nobody can fall or leave through an exit yet.
	const bool bLobby = Run && Run.Is(TEXT("forming")) && (Op == TEXT("disconnect") || Op == TEXT("reconnect") || Op == TEXT("team") || Op == TEXT("lead"));
	if ((!bActive && !bLoading && !bLobby) || !P) return C.Fail(TEXT("not_member"));
	// During a pause nobody runs out of time to come back.
	const int64 Clock = ClockOf(C, *Run);
	if (Bool(*P, TEXT("final")) || Int(*P, TEXT("life")) != Int(A, TEXT("life"))) return C.Fail(TEXT("stale_life"));
	const bool bConnected = Bool(*P, TEXT("connected")), bAlive = Str(*P, TEXT("state")) == TEXT("standing");
	if (C.bResolvedIntent && C.Issuer != Str(*P, TEXT("player"))) return C.Fail(TEXT("wrong_player"));
	if (C.bResolvedIntent && Op != TEXT("withdraw") && Op != TEXT("reconnect") && Op != TEXT("extract") && Op != TEXT("lead")) return C.Fail(TEXT("host_only"));
	if (C.bResolvedIntent && (!A.HasField(TEXT("roster")) || Int(A, TEXT("connection")) != Int(*P, TEXT("connection"), 1))) return C.Fail(TEXT("stale_connection"));
	if ((bLoading || Bool(*P, TEXT("arriving"))) && Op != TEXT("disconnect") && Op != TEXT("reconnect") && !(bActive && (Op == TEXT("forfeit") || Op == TEXT("withdraw")))) return C.Fail(TEXT("still_loading"));
	if (A.HasField(TEXT("roster")) && Int(A, TEXT("roster")) != Int(*Run, TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	if (Op == TEXT("extract") && (!FreshExit(*Run, A) || ((C.bResolvedIntent || Obj(*Run.Plan, TEXT("exit"))) &&
		(!A.HasField(TEXT("roster")) || !A.HasField(TEXT("inventory")) || !A.HasField(TEXT("objectives")))))) return C.Fail(TEXT("stale_exit"));
	if (Spectates(*P) && (Op == TEXT("fall") || Op == TEXT("revive") || Op == TEXT("extract") || Op == TEXT("lead"))) return C.Fail(TEXT("spectator_only"));
	if (!CheckList(C, A, TEXT("actions"))) return false;
	const bool bLeads = Str(*Run, TEXT("leader")) == Key;
	if (Op == TEXT("team"))
	{
		const FString Team = Str(A, TEXT("team"));
		if (C.bResolvedIntent || !A.HasField(TEXT("roster")) || !Standing(*P) || !Id(Team) || Str(*P, TEXT("team")) == Team || !SeatAvailable(C, Run, Team)) return C.Fail(TEXT("invalid_team"));
		EditPart(C, Part::Members, Run.Key, Key).SetStringField(TEXT("team"), Team);
		Bump(C, Run.Key, TEXT("roster"));
	}
	else if (Op == TEXT("lead"))
	{
		// Party decisions move to somebody else. The host may choose, a guest can only hand over the own lead.
		const FHeld Next = PartOf(*C.Root, Part::Members, Run.Key, Str(A, TEXT("to")));
		if (!Next || !Standing(*Next) || (C.bResolvedIntent && !bLeads) || Str(*Run, TEXT("leader")) == Str(A, TEXT("to"))) return C.Fail(TEXT("invalid_leader"));
		Edit(C, Run.Key).SetStringField(TEXT("leader"), Str(A, TEXT("to")));
		Bump(C, Run.Key, TEXT("roster"));
	}
	else if (Op == TEXT("fall") && bAlive)
	{
		if (!RecordLoss(C, Run, *P, A)) return false;
		FRow& Row = EditPart(C, Part::Members, Run.Key, Key);
		Row.SetStringField(TEXT("state"), TEXT("fallen"));
		C.EmitOwned(TEXT("scenario_fallen"), Shown(Row));
		// The last life of this run is over.
		if (const int64 Lives = Int(*Run.Plan, TEXT("lives")); Lives && Int(*P, TEXT("life")) >= Lives) Resolve(C, Run.Key, Key, TEXT("forfeited"));
	}
	else if (Op == TEXT("revive") && !bAlive)
	{
		FRow& Row = EditPart(C, Part::Members, Run.Key, Key);
		Row.SetStringField(TEXT("state"), TEXT("standing"));
		Row.SetNumberField(TEXT("life"), Int(Row, TEXT("life")) + 1);
		C.EmitOwned(TEXT("scenario_revived"), Shown(Row));
	}
	else if (Op == TEXT("disconnect") && bConnected)
	{
		const int64 Grace = Positive(A, TEXT("grace"), Int(*Run.Plan, TEXT("grace_ms"), 30000));
		if (!Grace || Clock > LastTick - Grace) return C.Fail(TEXT("invalid_grace"));
		FRow& Row = EditPart(C, Part::Members, Run.Key, Key);
		Row.SetBoolField(TEXT("connected"), false);
		if (bLoading) Row.SetBoolField(TEXT("arriving"), true);
		Row.SetNumberField(TEXT("until"), Clock + Grace);
		Bump(C, Run.Key, TEXT("roster"));
		if (bLeads) Elect(C, Run.Key);
	}
	else if (Op == TEXT("forfeit") && !bConnected && Clock >= Int(*P, TEXT("until"))) Resolve(C, Run.Key, Key, TEXT("forfeited"));
	else if (C.Issuer != Str(*P, TEXT("player"))) return C.Fail(TEXT("wrong_player"));
	// A change of the level drops connections. The seat is kept as long as the crew is loading.
	else if (Op == TEXT("reconnect") && !bConnected && (bLoading || Clock < Int(*P, TEXT("until"))))
	{
		FRow& Row = EditPart(C, Part::Members, Run.Key, Key);
		Row.SetBoolField(TEXT("connected"), true);
		Row.SetNumberField(TEXT("connection"), Int(Row, TEXT("connection"), 1) + 1);
		for (const TCHAR* Field : {TEXT("until"), TEXT("retry")}) Row.RemoveField(Field);
		Bump(C, Run.Key, TEXT("roster"));
		if (Str(*Run, TEXT("leader")).IsEmpty()) Elect(C, Run.Key);
		if (Bool(*Run, TEXT("paused_offline")))
		{
			// The run waited for its first player.
			ShiftClock(C, Run.Key, C.Now - Int(*Run, TEXT("paused_at"), C.Now));
			for (const TCHAR* Field : {TEXT("paused_at"), TEXT("paused_offline")}) Edit(C, Run.Key).RemoveField(Field);
		}
	}
	else if (Op == TEXT("extract") && bAlive && bConnected && ExitOpen(C, Run, A)) Resolve(C, Run.Key, Key, TEXT("extracted"));
	else if (Op == TEXT("withdraw") && bConnected) Resolve(C, Run.Key, Key, TEXT("withdrawn"));
	else return C.Fail(TEXT("transition_denied"));
	if (!C.Error.IsEmpty() || !Perform(C, Run.Key, Arr(A, TEXT("actions")), {{TEXT("participant"), Text(Key)}, {TEXT("player"), P->TryGetField(TEXT("player"))}})) return false;
	HandOver(C, Run.Key);
	CheckCrew(C, Run.Key);
	C.Output = Shown(*PartOf(*C.Root, Part::Members, Run.Key, Key));
	return C.Error.IsEmpty();
}

// --- The end

/** Stop taking input at a sequence. What happened until then may still arrive and count. */
static bool Seal(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const int64 Through = Int(A, TEXT("sequence"), -1);
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Run || !Run.Is(TEXT("active"))) return C.Fail(TEXT("inactive_run"));
	// What happened before the pause has to arrive first, and nothing arrives during one.
	if (Run->HasField(TEXT("paused_at"))) return C.Fail(TEXT("run_paused"));
	if (Through < Int(*Run, TEXT("sequence"))) return C.Fail(TEXT("stale_boundary"));
	FRow& Head = Edit(C, Run.Key);
	Head.SetStringField(TEXT("state"), TEXT("resolving"));
	Head.SetNumberField(TEXT("through"), Through);
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("run"), Run.Key);
	Event->SetNumberField(TEXT("through"), Through);
	C.EmitOwned(TEXT("scenario_sealed"), Event);
	return true;
}

/** The economic end of a run: members, cleanup, income, the actions of the host, the calendar, then the providers. It is
 * one step for a host that settles by itself, so a refusal changes nothing. An ending that the run has found alone closes
 * in any case. What cannot run now, for example because a bag is full, stays due and holds up nobody else. */
bool SettleRun(FContext& C, const FString& Key, bool bSuccess, const FRow& A, bool bOwe)
{
	const FRun Run = FindRun(*C.Root, Key);
	const FRow* Ending = Obj(*Run, TEXT("ending"));
	// Nobody is left who would settle the rounds of a run that its crew rules have ended.
	if (Ending && Bool(*Ending, TEXT("crew"))) VoidRounds(C, Key);
	for (const FString& Round : PartsOf(*C.Root, Part::Rounds, Key))
		if (const FString State = Str(*PartOf(*C.Root, Part::Rounds, Key, Round), TEXT("state")); State != TEXT("settled") && State != TEXT("void")) return C.Fail(TEXT("round_unresolved"));
	const int64 Elapsed = ClockOf(C, *Run) - Int(*Run, TEXT("start"));
	const FString Reason = Ending ? Str(*Ending, TEXT("reason")) : FString(), Actor = ActorOf(C, Key);
	const bool bSkip = Bool(A, TEXT("skip")), bTried = Run->HasField(TEXT("retry"));
	const TMap<FString, FValue> Names = {{TEXT("state"), Text(TEXT("closed"))}, {TEXT("success"), MakeShared<FJsonValueBoolean>(bSuccess)}};
	auto Skipped = MakeShared<FRow>();
	TArray<FValue> Owed;
	FString Why;
	CloseMembers(C, Key, bSuccess);
	HandOver(C, Key);
	const auto Do = [&](const TCHAR* Name, const FRow& From, const FString& As)
	{
		const TArray<FValue> Work = Arr(From, Name);
		FString Refusal;
		if (Work.IsEmpty() || (!bSkip && !bOwe)) return Perform(C, Key, Work, Names, As);
		if (bOwe)
		{
			if (C.Attempt([&] { return Perform(C, Key, Work, Names, As); }, Refusal)) return true;
			// Another page may have room for all of it. Only a second try leaves the list to pages of its own.
			if (PageFull(Refusal) && !bTried) return C.Fail(Refusal);
			Owed.Add(Text(Name));
			// A list that only lets effects be settled first is due at once and has not failed.
			if (Why.IsEmpty() && !IsNotNow(Refusal, true)) Why = Refusal;
			return true;
		}
		// The host names what can never succeed. The good steps beside it run all the same.
		for (const FValue& Step : Work)
		{
			if (C.Attempt([&] { return Perform(C, Key, {Step}, Names, As); }, Refusal)) continue;
			if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
			if (!Skipped->HasField(Name)) Skipped->SetStringField(Name, Refusal);
		}
		return C.Error.IsEmpty();
	};
	if (!C.Error.IsEmpty() || !Do(TEXT("cleanup"), *Run.Plan, Actor) || (bSuccess && !Do(TEXT("income"), *Run.Plan, Actor)) || !Do(TEXT("actions"), A, C.Issuer) ||
		(bSuccess && !Do(TEXT("rollover"), *Run.Plan, Actor))) return false;
	// The providers come last. Every step before could still read what they know about this run.
	auto Refused = MakeShared<FRow>();
	if (!TellProviders(C, Key, TEXT("on_end"), Names, bSkip || bOwe ? &*Refused : nullptr)) return false;
	for (const FString& Provider : SortedKeys(*Refused))
	{
		const FString Refusal = Str(*Refused, Provider);
		const bool bWaits = IsNotNow(Refusal, false);
		// The host leaves out what can never succeed. What only has to wait would be lost.
		if (!bOwe && bWaits) return C.Fail(Refusal);
		if (!bOwe) { Skipped->SetStringField(TEXT("provider_") + Provider, Refusal); continue; }
		Owed.Add(Text(TEXT("on_end/") + Provider));
		if (Why.IsEmpty() && !bWaits) Why = Refusal;
	}
	if (Owed.Num())
	{
		Edit(C, Key).SetArrayField(TEXT("owed"), Owed);
		// This was the first try. The host sees the reason beside the list.
		if (!Why.IsEmpty()) SetAside(C, TEXT("owed"), Key, FString(), Why);
	}
	QueueReturns(C, Key, Str(A, TEXT("destination"), Str(*Run.Plan, TEXT("home"))));
	auto Notice = MakeShared<FRow>();
	Notice->SetStringField(TEXT("run"), Key);
	Notice->SetBoolField(TEXT("success"), bSuccess);
	Notice->SetNumberField(TEXT("elapsed"), Elapsed);
	if (!Reason.IsEmpty()) Notice->SetStringField(TEXT("reason"), Reason);
	if (Skipped->Values.Num()) Notice->SetObjectField(TEXT("skipped"), Skipped);
	if (Owed.Num()) Notice->SetArrayField(TEXT("owed"), Owed);
	C.Output = Clone(*Notice);
	C.EmitOwned(TEXT("scenario_settled"), Notice);
	const FRun After = FindRun(*C.Root, Key);
	for (const TCHAR* Field : {TEXT("state"), TEXT("end"), TEXT("epoch"), TEXT("roster"), TEXT("inventory"), TEXT("destination")}) if (After->HasField(Field)) C.Output->SetField(Field, After->TryGetField(Field));
	return C.Error.IsEmpty();
}
static bool Settle(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	if (!Run || (!Run.Is(TEXT("active")) && !Run.Is(TEXT("resolving")))) return C.Fail(TEXT("inactive_run"));
	const bool bFinish = C.Operation == TEXT("scenario_finish_trial"), bTrial = Run.Plan->HasField(TEXT("trial_ms"));
	if (!OptionalIds(A, {TEXT("destination")}) || !OptionalFields(A, EJson::Boolean, {TEXT("success"), TEXT("skip")}) || (bFinish ? !bTrial : C.bResolvedIntent) || !CheckList(C, A, TEXT("actions"))) return C.Fail(TEXT("invalid_settlement"));
	// Only a runner at the finish wins a trial. The host can always end it as lost.
	if (!bFinish && bTrial && Bool(A, TEXT("success"))) return C.Fail(TEXT("invalid_settlement"));
	if (bFinish)
	{
		const FHeld P = PartOf(*C.Root, Part::Members, Run.Key, Str(A, TEXT("participant")));
		if (!P || !Standing(*P) || Str(*P, TEXT("player")) != C.Issuer || Int(*P, TEXT("life")) != Int(A, TEXT("life")) || !Bool(A, TEXT("finish")) || A.HasField(TEXT("actions")) || A.HasField(TEXT("destination"))) return C.Fail(TEXT("not_at_finish"));
		if (C.bResolvedIntent && (Int(A, TEXT("roster")) != Int(*Run, TEXT("roster")) || Int(A, TEXT("connection")) != Int(*P, TEXT("connection"), 1))) return C.Fail(TEXT("stale_connection"));
	}
	if (Run.Is(TEXT("resolving")))
	{
		// Every provider that the run depends on has to report through the seal first.
		const FRow* Cursors = Obj(*Run, TEXT("cursors"));
		const FRow* Required = Obj(*Run.Plan, TEXT("providers"));
		if (Required && Int(A, TEXT("drained"), -1) < Int(*Run, TEXT("through")))
			for (const FString& Name : SortedKeys(*Required)) if (!Cursors || Int(*Cursors, Name, -1) < Int(*Run, TEXT("through"))) { C.Where = TEXT("providers.") + Name; return C.Fail(TEXT("not_drained")); }
	}
	// A forgotten result is no defeat. It would cost the crew everything they carry.
	const FRow* Ending = Obj(*Run, TEXT("ending"));
	if (!bFinish && !Ending && !A.HasField(TEXT("success"))) return C.Fail(TEXT("missing_result"));
	const bool bSuccess = bFinish ? ClockOf(C, *Run) - Int(*Run, TEXT("start")) <= Int(*Run.Plan, TEXT("trial_ms")) : Bool(A, TEXT("success"), Ending && Bool(*Ending, TEXT("success")));
	const FRow* Exit = Obj(*Run.Plan, TEXT("exit"));
	if (bSuccess && Exit && !Bool(*Exit, TEXT("closed")) && !ExitOpen(C, Run, A)) return C.Fail(TEXT("unfinished_objectives"));
	return SettleRun(C, Run.Key, bSuccess, A);
}

/** Stop the clocks of a run, or let them go on where they were. */
static bool Pause(FContext& C, const FRow& A)
{
	const FRun Run = RunOf(C, A);
	const bool bPause = Bool(A, TEXT("paused"));
	if (!Trusted(C)) return C.Fail(TEXT("host_only"));
	if (!Run || !Run.Is(TEXT("active")) || !A.HasTypedField<EJson::Boolean>(TEXT("paused")) || bPause == Run->HasField(TEXT("paused_at"))) return C.Fail(TEXT("inactive_run"));
	if (bPause) Edit(C, Run.Key).SetNumberField(TEXT("paused_at"), C.Now);
	else
	{
		ShiftClock(C, Run.Key, C.Now - Int(*Run, TEXT("paused_at")));
		for (const TCHAR* Field : {TEXT("paused_at"), TEXT("paused_offline")}) Edit(C, Run.Key).RemoveField(Field);
	}
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("run"), Run.Key);
	Event->SetBoolField(TEXT("paused"), bPause);
	C.EmitOwned(TEXT("scenario_paused"), Event);
	return C.Error.IsEmpty();
}

FString Projection(FContext& C)
{
	const auto Session = C.Authority.Pin();
	return Session && Session->IsOpen() ? Identity(Session.ToSharedRef()).Projection : FString();
}
bool Fresh(const FRow& Head, const FRow& A) { return FreshExit(Head, A); }

void RegisterRuns()
{
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_define"), &Define, TEXT("host definition:id revision:int was:id? close:bool? version:count? seats:count? quorum:count? seed:int? quote:count? ruleset:id? difficulty:id? digest:text? destination:id? home:id? late_phase:id? load_ms:count? first_ms:count? trial_ms:count? grace_ms:count? reopen_ms:count? hold_ms:count? empty_ms:count? return_ms:int? loops:object? exit:object? teams:object? providers:object? regenerate:object? phases:object? first:id? last_member:wait|empty|down|fails? fallen:lost|home? too_few:object? team_short:wait|forfeit|fail? offline:run|pause? roster_visible:all|team|self? progress_visible:all|team|self? admission:steps? compensation:steps? cleanup:steps? income:steps? rollover:steps? resumed:steps? lives:count? loses:all|half|none? gather_ms:count? hand_over:steps? > revision:int? unreachable:ids?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_create"), &CreateRun, TEXT("host run:id definition:id? epoch:int? authority:text? version:count? seats:count? quorum:count? seed:int? quote:count? ruleset:id? difficulty:id? digest:text? destination:id? home:id? late_phase:id? load_ms:count? first_ms:count? trial_ms:count? grace_ms:count? reopen_ms:count? hold_ms:count? empty_ms:count? return_ms:int? loops:object? exit:object? teams:object? providers:object? regenerate:object? phases:object? first:id? last_member:wait|empty|down|fails? fallen:lost|home? too_few:object? team_short:wait|forfeit|fail? offline:run|pause? roster_visible:all|team|self? progress_visible:all|team|self? admission:steps? compensation:steps? cleanup:steps? income:steps? rollover:steps? resumed:steps? lives:count? loses:all|half|none? gather_ms:count? hand_over:steps? > run:id state:id seats:int quorum:int roster:int objectives:int inventory:int epoch:int quote:int?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_join"), &Join, TEXT("run:id participant:id roster:int epoch:int? authority:text? quote:int? role:id? team:id? phase:id? sequence:int? credit:ids? loading:bool? reserve:steps? release:steps? > roster:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_ready"), &Ready, TEXT("run:id participant:id roster:int epoch:int? authority:text? quote:int?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_start"), &Start, TEXT("host run:id roster:int epoch:int? authority:text? quote:int? sequence:int? providers:object? generation:int? destination:id? elapsed:int? abort:bool? > run:id state:id sequence:int?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_member"), &Member, TEXT("run:id participant:id life:int action:team|lead|fall|revive|disconnect|forfeit|reconnect|extract|withdraw epoch:int? authority:text? roster:int? inventory:int? objectives:int? connection:int? team:id? to:id? grace:count? gate:bool? losses:ids? award:id? actions:steps? > run:id participant:id player:id role:id state:id life:int connected:bool"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_seal"), &Seal, TEXT("host run:id sequence:int epoch:int? authority:text?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_settle"), &Settle, TEXT("host run:id success:bool? epoch:int? authority:text? gate:bool? drained:int? destination:id? actions:steps? skip:bool? > run:id state:id success:bool elapsed:int end:int epoch:int roster:int inventory:int destination:id? reason:id? skipped:object? owed:array?"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_finish_trial"), &Settle, TEXT("run:id participant:id life:int finish:bool epoch:int? authority:text? gate:bool? roster:int? connection:int? success:bool? drained:int? destination:id? actions:steps? > run:id state:id success:bool elapsed:int end:int"));
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_pause"), &Pause, TEXT("host run:id paused:bool epoch:int? authority:text?"));
}
}

void RegisterESGScenarioContent();

void RegisterESGScenarios()
{
	using namespace ESG;
	Scenarios::RegisterRuns();
	Scenarios::RegisterPhases();
	Scenarios::RegisterTravel();
	Scenarios::RegisterCargo();
	Scenarios::RegisterRounds();
	Scenarios::RegisterAwards();
	Scenarios::RegisterBrackets();
	Scenarios::RegisterViews();
	Scenarios::RegisterCare();
	Scenarios::RegisterVisits();
	Scenarios::RegisterAuthored();
	RegisterESGScenarioContent();
	FESGContext::DeclareNames(TEXT("scenarios"), TEXT("definition:mission asset:item action:word"));
	FESGContext::DeclareEvents(TEXT("scenarios"), TEXT("scenario_started scenario_fallen scenario_revived scenario_ending scenario_sealed scenario_paused scenario_settled scenario_prepared scenario_cancelled scenario_returned ")
		TEXT("scenario_stalled scenario_dispatch_ready participant_resolved phase_entered phase_waiting phase_resolved phase_subject_resolved phase_left phase_round checkpoint_resumed round_settled cargo_moved cargo_crafted cargo_claimed ")
		TEXT("scenario_awarded scenario_collected scenario_award_lapsed scenario_goods_arrived match_ready matches_ready match_resolved bracket_resolved"));
	FESGAlarmSource Alarm;
	Alarm.Next = &Scenarios::NextDue;
	Alarm.Plan = [](int32 Limit) { return FString::Printf(TEXT("{\"do\":\"scenario_recover\",\"limit\":%d}"), FMath::Clamp(Limit, 1, 64)); };
	RegisterAlarm(TEXT("scenarios"), Alarm);
	Opening::Register(TEXT("scenarios"), &Scenarios::Open);
	Retention::Register(TEXT("scenarios"), &Scenarios::Prune);
}

void UnregisterESGScenarios()
{
	ESG::Content::Unregister(TEXT("scenarios"));
	ESG::UnregisterAlarm(TEXT("scenarios"));
	ESG::Opening::Unregister(TEXT("scenarios"));
	ESG::Retention::Unregister(TEXT("scenarios"));
	ESG::UnregisterPortable(TEXT("scenarios"));
	FESGContext::Unregister(TEXT("scenarios"));
}
