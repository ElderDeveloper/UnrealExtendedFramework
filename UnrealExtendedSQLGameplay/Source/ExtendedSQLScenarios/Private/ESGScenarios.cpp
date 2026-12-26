// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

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

namespace ESG::Scenarios
{
using namespace ESG::World;

FRow& Table(FContext& C, const FString& Name)
{
	return Ensure(C.State(TEXT("scenarios")), Name);
}

bool Authorized(FContext& C, const FRow& Run, const FRow& A)
{
	if (!Run.HasField(TEXT("authority"))) return true;
	const auto Session = C.Authority.Pin();
	return Session && Session->IsOpen() && Str(Run, TEXT("authority")) == ScenarioAuthority(Session.ToSharedRef()) &&
		Str(Run, TEXT("authority")) == Str(A, TEXT("authority"));
}

static bool Rebind(FContext& C, const FRow& A)
{
	const auto Session = C.Authority.Pin();
	const FString Key = Str(A, TEXT("run"));
	auto& Runs = Table(C, TEXT("runs"));
	if (C.bResolvedIntent || !Session || !Session->IsOpen() || !Obj(Runs, Key) ||
		Str(A, TEXT("authority")) != ScenarioAuthority(Session.ToSharedRef())) return C.Fail(TEXT("stale_authority"));
	auto& R = Ensure(Runs, Key);
	if (Int(A, TEXT("epoch")) != Int(R, TEXT("epoch")) ||
		Str(A, TEXT("authority")) == Str(R, TEXT("authority"))) return C.Fail(TEXT("stale_authority"));
	R.SetStringField(TEXT("authority"), Str(A, TEXT("authority")));
	R.SetNumberField(TEXT("epoch"), Int(R, TEXT("epoch")) + 1);
	C.Output->SetNumberField(TEXT("epoch"), Int(R, TEXT("epoch")));
	return true;
}

static bool CreateRun(FContext& C, const FRow& A)
{
	const FString Key = Str(A, TEXT("run"));
	const int64 Seats = Positive(A, TEXT("seats"), 1, 64);
	const int64 Quorum = Positive(A, TEXT("quorum"), 1, Seats);
	if (!Id(Key) || Table(C, TEXT("runs")).HasField(Key) || !Seats || !Quorum || !Positive(A, TEXT("version"), 1)) return C.Fail(TEXT("invalid_run"));
	if (C.bResolvedIntent || !OptionalIds(A, {TEXT("late_phase"),TEXT("destination"),TEXT("home"),TEXT("ruleset"),TEXT("difficulty")}) ||
		!OptionalIntegers(A, {TEXT("seed")},0) ||
		!OptionalIntegers(A,{TEXT("quote"),TEXT("load_ms"),TEXT("first_ms"),TEXT("trial_ms")},1,MAX_int32) ||
		!OptionalFields(A,EJson::Object,{TEXT("loops"),TEXT("exit")}) ||
		!OptionalFields(A,EJson::Array,{TEXT("admission"),TEXT("compensation"),TEXT("cleanup"),TEXT("income"),TEXT("rollover")}) ||
		(A.HasField(TEXT("trial_ms")) && Seats!=1)) return C.Fail(TEXT("invalid_run"));
	if (const auto* Loops = Obj(A,TEXT("loops")))
	{
		for (const auto& Pair : Loops->Values)
			if (!Id(Pair.Key) || !Positive(*Loops,Pair.Key,0,128)) return C.Fail(TEXT("invalid_loop"));
	}
	if (const auto* Exit = Obj(A,TEXT("exit")))
	{
		if (!IdList(*Exit,TEXT("forks")) || !OptionalFields(*Exit,EJson::Boolean,{TEXT("credit")}) ||
			Arr(*Exit,TEXT("forks")).Num()>128 || !Positive(*Exit,TEXT("required"),0,Arr(*Exit,TEXT("forks")).Num()+int64(Bool(*Exit,TEXT("credit")))))
			return C.Fail(TEXT("invalid_exit"));
	}
	if (A.HasField(TEXT("teams")))
	{
		const auto* Teams = Obj(A, TEXT("teams"));
		if (!Teams || Teams->Values.IsEmpty() || Teams->Values.Num() > 64) return C.Fail(TEXT("invalid_team"));
		int64 Capacity = 0;
		for (const auto& Pair : Teams->Values)
		{
			const int64 MaxMembers = Positive(*Teams, Pair.Key, 0, Seats);
			if (!Id(Pair.Key) || !MaxMembers) return C.Fail(TEXT("invalid_team"));
			Capacity += MaxMembers;
		}
		if (Capacity < Quorum) return C.Fail(TEXT("no_quorum"));
	}
	if (A.HasField(TEXT("providers")))
	{
		const FRow* Required = Obj(A, TEXT("providers"));
		if (!Required || Required->Values.Num() > 32) return C.Fail(TEXT("invalid_provider"));
		for (const auto& Pair : Required->Values)
			if (!Id(Pair.Key) || !Positive(*Required, Pair.Key)) return C.Fail(TEXT("invalid_provider"));
	}
	if (A.HasField(TEXT("regenerate")))
	{
		const FRow* Allowed = Obj(A, TEXT("regenerate"));
		if (!Allowed) return C.Fail(TEXT("invalid_regeneration"));
		for (const auto& Pair : Allowed->Values)
			if ((Pair.Key != TEXT("scenery") && Pair.Key != TEXT("population")) || !Bool(*Allowed, Pair.Key)) return C.Fail(TEXT("invalid_regeneration"));
	}
	FRow& R = Ensure(Table(C, TEXT("runs")), Key);
	if (A.HasField(TEXT("authority")))
	{
		R.SetStringField(TEXT("authority"), Str(A, TEXT("authority")));
		if (!Authorized(C, R, A)) return C.Fail(TEXT("stale_authority"));
	}
	R.SetStringField(TEXT("run"), Key);
	R.SetStringField(TEXT("state"), TEXT("forming"));
	R.SetNumberField(TEXT("seats"), Seats);
	R.SetNumberField(TEXT("quorum"), Quorum);
	R.SetNumberField(TEXT("roster"), 1);
	R.SetNumberField(TEXT("objectives"), 1);
	R.SetNumberField(TEXT("inventory"), 1);
	R.SetNumberField(TEXT("epoch"), 1);
	if (A.HasField(TEXT("quote"))) R.SetNumberField(TEXT("quote"),Int(A,TEXT("quote")));
	R.SetObjectField(TEXT("definition"), Clone(A));
	C.Output = Clone(R);
	return true;
}

FRow* RunOf(FContext& C, const FRow& A)
{
	FRow& Runs = Table(C, TEXT("runs"));
	const FString Key = Str(A, TEXT("run"));
	if (!Obj(Runs, Key)) return nullptr;
	FRow& R = Ensure(Runs, Key);
	if (!Authorized(C, R, A)) { C.Fail(TEXT("stale_authority")); return nullptr; }
	return Int(A, TEXT("epoch"), A.HasField(TEXT("epoch")) ? -1 : 1) == Int(R, TEXT("epoch")) ? &R : nullptr;
}

static bool SeatAvailable(const FRow& Definition, const FRow& Party, const FString& Team)
{
	const auto* Teams = Obj(Definition, TEXT("teams"));
	if (!Teams) return Team.IsEmpty() || Id(Team);
	int64 Remaining = Int(*Teams, Team);
	for (const auto& Pair : Party.Values)
	{
		const auto* P = AsRow(Pair.Value);
		if (!Bool(*P, TEXT("final")) && Str(*P, TEXT("team")) == Team) --Remaining;
	}
	return Remaining > 0;
}

void Elect(FRow& Run)
{
	FString Next;
	int64 Order = MAX_int64;
	for (const auto& Pair : Ensure(Run, TEXT("party")).Values)
	{
		const auto& P = *AsRow(Pair.Value);
		if (!Bool(P, TEXT("connected")) || Bool(P, TEXT("final")) || Bool(P,TEXT("arriving")) ||
			Str(P,TEXT("role")) == TEXT("spectator")) continue;
		const int64 Position = Int(P,TEXT("admission"));
		if (Position < Order || (Position == Order && Pair.Key < Next)) { Order = Position; Next = Pair.Key; }
	}
	Run.SetStringField(TEXT("leader"), Next);
}

static bool Join(FContext& C, const FRow& A)
{
	FRow* Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("participant"));
	if (!Run || !Id(Key) || !OptionalIds(A,{TEXT("role"), TEXT("team")}) ||
		Int(*Run, TEXT("roster")) != Int(A, TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	const auto& Definition = Ensure(*Run, TEXT("definition"));
	const bool Late = Str(*Run, TEXT("state")) == TEXT("active");
	if (Run->HasField(TEXT("quote")) && Int(A,TEXT("quote"))!=Int(*Run,TEXT("quote"))) return C.Fail(TEXT("stale_quote"));
	if (!OptionalFields(A,EJson::Array,{TEXT("reserve"),TEXT("release")}) || (Late && A.HasField(TEXT("release"))) ||
		(Definition.HasField(TEXT("destination")) && !Arr(A,TEXT("reserve")).IsEmpty() && Arr(A,TEXT("release")).IsEmpty() && !Late))
		return C.Fail(TEXT("invalid_hold"));
	if (Late)
	{
		if (!Definition.HasField(TEXT("late_phase")) || Str(A,TEXT("phase")) != Str(Definition,TEXT("late_phase")) ||
			Int(A,TEXT("sequence"),-1) <= Int(*Run,TEXT("sequence"))) return C.Fail(TEXT("unsafe_entry"));
	}
	else if (Str(*Run, TEXT("state")) != TEXT("forming")) return C.Fail(TEXT("roster_changed"));
	FRow& Party = Ensure(*Run, TEXT("party"));
	if (Party.HasField(Key) || Party.Values.Num() >= 256) return C.Fail(TEXT("no_seat"));
	int32 Occupied = 0;
	for (const auto& Pair : Party.Values)
	{
		const auto& Member = *AsRow(Pair.Value);
		if (Bool(Member, TEXT("final"))) continue;
		if (Str(Member, TEXT("player")) == C.Issuer) return C.Fail(TEXT("duplicate_admission"));
		++Occupied;
	}
	if (Occupied >= Int(*Run, TEXT("seats"))) return C.Fail(TEXT("no_seat"));
	const bool Spectator = Str(A, TEXT("role")) == TEXT("spectator");
	const FString Team = Str(A,TEXT("team"));
	if (Spectator ? !Team.IsEmpty() : !SeatAvailable(Definition, Party, Team)) return C.Fail(TEXT("invalid_team"));
	FRow& P = Ensure(Party, Key);
	P.SetStringField(TEXT("player"), C.Issuer);
	P.SetStringField(TEXT("participant"), Key);
	P.SetStringField(TEXT("run"), Str(*Run, TEXT("run")));
	P.SetStringField(TEXT("role"), Str(A, TEXT("role"), TEXT("member")));
	P.SetStringField(TEXT("team"), Team);
	P.SetNumberField(TEXT("admission"), Int(*Run,TEXT("roster")));
	if (Late)
	{
		P.SetNumberField(TEXT("sequence"), Int(A,TEXT("sequence")));
		P.SetStringField(TEXT("phase"), Str(A,TEXT("phase")));
	}
	P.SetStringField(TEXT("state"), TEXT("standing"));
	P.SetNumberField(TEXT("life"), 1);
	P.SetNumberField(TEXT("connection"),1);
	P.SetBoolField(TEXT("connected"), true);
	Run->SetNumberField(TEXT("roster"), Int(*Run, TEXT("roster")) + 1);
	if (Str(*Run,TEXT("leader")).IsEmpty()) Elect(*Run);
	if (!Arr(A,TEXT("release")).IsEmpty())
		Ensure(Ensure(*Run,TEXT("holds")),Key).SetArrayField(TEXT("release"),Arr(A,TEXT("release")));
	if (!Steps(C, A, TEXT("reserve"))) return false;
	C.Output->SetNumberField(TEXT("roster"), Int(*Run, TEXT("roster")));
	return true;
}

static bool Ready(FContext& C, const FRow& A)
{
	FRow* Run = RunOf(C, A);
	if (!Run || Str(*Run, TEXT("state")) != TEXT("forming") || Int(*Run, TEXT("roster")) != Int(A, TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	const FString Key = Str(A, TEXT("participant"));
	FRow& Party = Ensure(*Run, TEXT("party"));
	const FRow* P = Obj(Party, Key);
	if (!P || Bool(*P,TEXT("final")) || Str(*P, TEXT("player")) != C.Issuer || !Bool(*P, TEXT("connected"))) return C.Fail(TEXT("not_member"));
	if (Run->HasField(TEXT("quote")) && Int(A,TEXT("quote"))!=Int(*Run,TEXT("quote"))) return C.Fail(TEXT("stale_quote"));
	Ensure(Party,Key).SetNumberField(TEXT("quote"),Int(*Run,TEXT("quote")));
	Ensure(Party, Key).SetNumberField(TEXT("ready"), Int(*Run, TEXT("roster")));
	return true;
}

static bool Start(FContext& C, const FRow& A)
{
	auto* Run = RunOf(C,A);
	if (!Run || C.bResolvedIntent || Int(*Run,TEXT("roster"))!=Int(A,TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	auto& Definition = Ensure(*Run,TEXT("definition"));
	if (Str(*Run,TEXT("state"))==TEXT("preparing"))
	{
		bool Aborted = false;
		if (!ReleaseTravel(C,*Run,A,Aborted)) return false;
		if (Aborted) return true;
	}
	else
	{
		if (Definition.HasField(TEXT("destination"))) return C.Fail(TEXT("travel_required"));
		if (!Prepare(C,*Run,A)) return false;
	}
	Run->SetNumberField(TEXT("start"),C.Now);
	Run->SetStringField(TEXT("state"),TEXT("active"));
	Run->RemoveField(TEXT("holds"));
	if (!Steps(C,Definition,TEXT("admission"))) return false;
	FRow Notice;
	Notice.SetStringField(TEXT("run"),Str(A,TEXT("run")));
	Notice.SetNumberField(TEXT("sequence"),Int(*Run,TEXT("sequence")));
	C.Emit(TEXT("scenario_started"),Notice);
	C.Output = Clone(Notice);
	C.Output->SetStringField(TEXT("state"),TEXT("active"));
	return true;
}

static bool FreshExit(const FRow& Run, const FRow& A)
{
	for (auto Field : {TEXT("roster"),TEXT("inventory"),TEXT("objectives")})
		if (A.HasField(Field) && Int(A, Field, -1) != Int(Run, Field, 1)) return false;
	return true;
}

static bool ExitOpen(const FRow& Run,const FRow& A,FRow* Preview = nullptr)
{
	const auto* Exit = Obj(*Obj(Run,TEXT("definition")),TEXT("exit"));
	if (!Exit) return Bool(A,TEXT("gate"));
	const auto* Forks = Obj(Run,TEXT("forks"));
	int32 Completed = 0;
	for (const auto& Key : Arr(*Exit,TEXT("forks")))
	{
		const auto* F = Forks ? Obj(*Forks,Key->AsString()) : nullptr;
		if (F && Str(*F,TEXT("state"))==TEXT("success")) ++Completed;
	}
	if (Bool(*Exit,TEXT("credit")) && Bool(A,TEXT("gate"))) ++Completed;
	if (Preview)
	{
		Preview->SetNumberField(TEXT("completed"),Completed);
		Preview->SetNumberField(TEXT("required"),Int(*Exit,TEXT("required")));
	}
	return Bool(A,TEXT("gate")) && Completed>=Int(*Exit,TEXT("required"));
}

static bool Member(FContext& C, const FRow& A)
{
	FRow* Run = RunOf(C, A);
	const FString Key = Str(A, TEXT("participant"));
	const FString Op = Str(A, TEXT("action"));
	if (!Run || (Str(*Run,TEXT("state"))!=TEXT("active") && Str(*Run,TEXT("state"))!=TEXT("preparing")) ||
		!Obj(Ensure(*Run,TEXT("party")),Key)) return C.Fail(TEXT("not_member"));
	FRow& P = Ensure(Ensure(*Run, TEXT("party")), Key);
	if (Bool(P, TEXT("final")) || Int(P, TEXT("life")) != Int(A, TEXT("life"))) return C.Fail(TEXT("stale_life"));
	const bool Connected = Bool(P, TEXT("connected"));
	const bool Alive = Str(P, TEXT("state")) == TEXT("standing");
	if (C.bResolvedIntent && C.Issuer != Str(P, TEXT("player"))) return C.Fail(TEXT("wrong_player"));
	if (C.bResolvedIntent && Op!=TEXT("withdraw") && Op!=TEXT("reconnect") && Op!=TEXT("extract")) return C.Fail(TEXT("host_only"));
	if (C.bResolvedIntent && (!A.HasField(TEXT("roster")) || Int(A,TEXT("connection"))!=Int(P,TEXT("connection"),1)))
		return C.Fail(TEXT("stale_connection"));
	if ((Str(*Run,TEXT("state"))==TEXT("preparing") || Bool(P,TEXT("arriving"))) &&
		Op!=TEXT("disconnect") && Op!=TEXT("reconnect") && !(Op==TEXT("forfeit") && Str(*Run,TEXT("state"))==TEXT("active")))
		return C.Fail(TEXT("still_loading"));
	if (A.HasField(TEXT("roster")) && Int(A, TEXT("roster")) != Int(*Run, TEXT("roster"))) return C.Fail(TEXT("roster_changed"));
	if (Op == TEXT("extract") && !FreshExit(*Run, A)) return C.Fail(TEXT("stale_exit"));
	if (Op==TEXT("extract") && (C.bResolvedIntent || Obj(Ensure(*Run,TEXT("definition")),TEXT("exit"))) &&
		(!A.HasField(TEXT("roster")) || !A.HasField(TEXT("inventory")) || !A.HasField(TEXT("objectives")))) return C.Fail(TEXT("stale_exit"));
	if (Str(P, TEXT("role")) == TEXT("spectator") && (Op == TEXT("fall") || Op == TEXT("revive") || Op == TEXT("extract")))
		return C.Fail(TEXT("spectator_only"));
	if (Op == TEXT("team"))
	{
		const FString Team = Str(A, TEXT("team"));
		if (C.bResolvedIntent || !A.HasField(TEXT("roster")) || !Standing(P) || !Id(Team) || Str(P,TEXT("team")) == Team ||
			!SeatAvailable(Ensure(*Run,TEXT("definition")),Ensure(*Run,TEXT("party")),Team)) return C.Fail(TEXT("invalid_team"));
		P.SetStringField(TEXT("team"), Team);
		Run->SetNumberField(TEXT("roster"), Int(*Run,TEXT("roster")) + 1);
	}
	else if (Op == TEXT("fall") && Alive)
	{
		if (!RecordLoss(C,*Run,P,A)) return false;
		P.SetStringField(TEXT("state"), TEXT("fallen"));
		C.Emit(TEXT("scenario_fallen"), P);
	}
	else if (Op == TEXT("revive") && !Alive)
	{
		P.SetStringField(TEXT("state"), TEXT("standing"));
		P.SetNumberField(TEXT("life"), Int(P, TEXT("life")) + 1);
		C.Emit(TEXT("scenario_revived"), P);
	}
	else if (Op == TEXT("disconnect") && Connected)
	{
		const int64 Grace = Positive(A, TEXT("grace"), 30000);
		if (!Grace || C.Now > 9007199254740991LL - Grace) return C.Fail(TEXT("invalid_grace"));
		P.SetBoolField(TEXT("connected"), false);
		if (Str(*Run,TEXT("state"))==TEXT("preparing")) P.SetBoolField(TEXT("arriving"),true);
		P.SetNumberField(TEXT("until"), C.Now + Grace);
		Run->SetNumberField(TEXT("roster"), Int(*Run,TEXT("roster")) + 1);
		if (Str(*Run,TEXT("leader")) == Key) Elect(*Run);
	}
	else if (Op == TEXT("forfeit") && !Connected && C.Now >= Int(P, TEXT("until"))) Resolve(C, *Run, P, TEXT("forfeited"));
	else if (C.Issuer != Str(P, TEXT("player"))) return C.Fail(TEXT("wrong_player"));
	else if (Op == TEXT("reconnect") && !Connected && C.Now < Int(P, TEXT("until")))
	{
		P.SetBoolField(TEXT("connected"), true);
		P.SetNumberField(TEXT("connection"),Int(P,TEXT("connection"),1)+1);
		P.RemoveField(TEXT("until"));
		Run->SetNumberField(TEXT("roster"), Int(*Run,TEXT("roster")) + 1);
		if (Str(*Run,TEXT("leader")).IsEmpty()) Elect(*Run);
	}
	else if (Op == TEXT("extract") && Alive && Connected && ExitOpen(*Run,A)) Resolve(C, *Run, P, TEXT("extracted"));
	else if (Op == TEXT("withdraw") && Connected) Resolve(C, *Run, P, TEXT("withdrawn"));
	else return C.Fail(TEXT("transition_denied"));
	if (!Steps(C, A, TEXT("actions"))) return false;
	C.Output = Clone(P);
	return true;
}

static bool Fork(FContext& C, const FRow& A)
{
	FRow* Run = RunOf(C, A);
	const FRow* Branches = Obj(A, TEXT("branches"));
	const FString ForkId = Str(A, TEXT("fork"));
	if (!Run || C.bResolvedIntent || Str(*Run, TEXT("state")) != TEXT("active") || !Branches || Branches->Values.Num() > 32 || !Id(ForkId)
		|| !Positive(A, TEXT("required"), Branches->Values.Num(), Branches->Values.Num())) return C.Fail(TEXT("invalid_fork"));
	FRow& Forks = Ensure(*Run, TEXT("forks"));
	if (Forks.HasField(ForkId)) return C.Fail(TEXT("duplicate_fork"));
	if (Forks.Values.Num()>=128 || !OptionalIds(A,{TEXT("phase")}) ||
		!OptionalIntegers(A,{TEXT("sequence")},Int(*Run,TEXT("sequence"))) ||
		!OptionalIntegers(A,{TEXT("duration")},1,MAX_int32) || !OptionalFields(A,EJson::Array,{TEXT("on_success"),TEXT("on_failure")}) ||
		C.Now>9007199254740991LL-Int(A,TEXT("duration"))) return C.Fail(TEXT("invalid_fork"));
	const auto Phase = Str(A,TEXT("phase"),ForkId);
	const auto* Loops = Obj(Ensure(*Run,TEXT("definition")),TEXT("loops"));
	const int64 Maximum = Loops ? Int(*Loops,Phase,1) : 1;
	int64 Visit = 1;
	for (const auto& Existing : Forks.Values)
	{
		auto& Previous = *AsRow(Existing.Value);
		if (Str(Previous,TEXT("phase"),Existing.Key)!=Phase) continue;
		if (Str(Previous,TEXT("state"))==TEXT("open")) return C.Fail(TEXT("phase_open"));
		++Visit;
	}
	if (Visit>Maximum) return C.Fail(TEXT("loop_limit"));
	FRow& F = Ensure(Forks, ForkId);
	F.SetStringField(TEXT("state"), TEXT("open"));
	F.SetStringField(TEXT("phase"),Phase);
	F.SetNumberField(TEXT("visit"),Visit);
	F.SetNumberField(TEXT("revision"),1);
	if (A.HasField(TEXT("duration"))) F.SetNumberField(TEXT("deadline"),C.Now+Int(A,TEXT("duration")));
	for (auto Field : {TEXT("on_success"),TEXT("on_failure")})
		if (A.HasField(Field)) F.SetArrayField(Field,Arr(A,Field));
	F.SetNumberField(TEXT("required"), Int(A, TEXT("required"), Branches->Values.Num()));
	F.SetNumberField(TEXT("start"), Int(A, TEXT("sequence"), Int(*Run, TEXT("sequence"))));
	for (const auto& Pair : Branches->Values)
	{
		if (!Id(Pair.Key) || !Positive(*Branches, Pair.Key, 0, 32)) return C.Fail(TEXT("invalid_attempt_limit"));
		FRow& Branch = Ensure(Ensure(F, TEXT("branches")), Pair.Key);
		Branch.SetNumberField(TEXT("limit"), Int(*Branches, Pair.Key));
		Branch.SetNumberField(TEXT("attempt"), 1);
		Branch.SetStringField(TEXT("state"), TEXT("open"));
	}
	if (!PlanSites(C,*Run,F,A)) return false;
	C.Output = Clone(F);
	C.Output->SetStringField(TEXT("run"),Str(A,TEXT("run")));
	C.Output->SetStringField(TEXT("fork"),ForkId);
	C.Output->RemoveField(TEXT("on_success"));
	C.Output->RemoveField(TEXT("on_failure"));
	C.Emit(TEXT("phase_entered"),*C.Output);
	Run->SetNumberField(TEXT("objectives"), Int(*Run,TEXT("objectives"), 1) + 1);
	return true;
}

static bool Evidence(FContext& C, const FRow& A)
{
	FRow* Run = RunOf(C, A);
	const FString ForkId = Str(A, TEXT("fork"));
	if (!Run || Str(*Run, TEXT("state")) != TEXT("active") || !Obj(Ensure(*Run, TEXT("forks")), ForkId)) return C.Fail(TEXT("stale_phase"));
	FRow& F = Ensure(Ensure(*Run, TEXT("forks")), ForkId);
	if (C.bResolvedIntent || Str(F, TEXT("state")) != TEXT("open") ||
		(A.HasField(TEXT("revision")) && Int(A,TEXT("revision"))!=Int(F,TEXT("revision"),1))) return C.Fail(TEXT("stale_phase"));
	if (!OptionalFields(A,EJson::Boolean,{TEXT("seal"),TEXT("timeout"),TEXT("success")}) ||
		(Bool(A,TEXT("seal")) && Bool(A,TEXT("timeout")))) return C.Fail(TEXT("invalid_evidence"));
	F.SetNumberField(TEXT("revision"),Int(F,TEXT("revision"),1)+1);
	FRow& Branches = Ensure(F, TEXT("branches"));
	const FString Name = Str(A, TEXT("branch"));
	const int64 Cause = Int(A, TEXT("cause"));
	Run->SetNumberField(TEXT("objectives"), Int(*Run,TEXT("objectives"), 1) + 1);
	if (Bool(A, TEXT("seal")))
	{
		if (F.HasField(TEXT("through")) || !A.HasField(TEXT("cause")) || Cause < Int(F,TEXT("last_cause"),Int(F,TEXT("start"))) ||
			C.Now<Int(F,TEXT("deadline"))) return C.Fail(TEXT("stale_boundary"));
		F.SetNumberField(TEXT("through"), Cause);
		return true;
	}
	if (Bool(A, TEXT("timeout")))
	{
		if (!F.HasField(TEXT("through")) || Int(A, TEXT("drained"), -1) < Int(F, TEXT("through"))) return C.Fail(TEXT("not_drained"));
	}
	else
	{
		if (Cause <= Int(F, TEXT("start")) || Cause > Int(F, TEXT("through"), MAX_int64) || !Obj(Branches, Name) ||
			(!F.HasField(TEXT("through")) && C.Now>Int(F,TEXT("deadline"),MAX_int64))) return C.Fail(TEXT("ineligible_evidence"));
		F.SetNumberField(TEXT("last_cause"),FMath::Max(Int(F,TEXT("last_cause")),Cause));
		FRow& B = Ensure(Branches, Name);
		if (Str(B, TEXT("state")) != TEXT("open") || Int(A, TEXT("attempt")) != Int(B, TEXT("attempt")) || Cause <= Int(B, TEXT("cause"))) return C.Fail(TEXT("stale_attempt"));
		B.SetNumberField(TEXT("cause"), Cause);
		if (Bool(A, TEXT("success"))) B.SetStringField(TEXT("state"), TEXT("success"));
		else if (Int(B, TEXT("attempt")) < Int(B, TEXT("limit"))) B.SetNumberField(TEXT("attempt"), Int(B, TEXT("attempt")) + 1);
		else B.SetStringField(TEXT("state"), TEXT("failed"));
	}
	int32 Successes = 0;
	int32 Open = 0;
	for (const auto& Pair : Branches.Values)
	{
		const FString State = Str(*AsRow(Pair.Value), TEXT("state"));
		if (State == TEXT("success")) ++Successes;
		if (State == TEXT("open")) ++Open;
	}
	const int64 Required = Int(F, TEXT("required"));
	if (Successes >= Required || Successes + Open < Required || Bool(A, TEXT("timeout")))
	{
		F.SetStringField(TEXT("state"), Successes >= Required ? TEXT("success") : TEXT("failed"));
		for (const FString& Key : SortedKeys(Branches))
		{
			FRow& B = Ensure(Branches, Key);
			if (Str(B, TEXT("state")) == TEXT("open")) B.SetStringField(TEXT("state"), TEXT("cancelled"));
		}
		auto Notice = Clone(A);
		Notice->RemoveField(TEXT("authority"));
		Notice->SetStringField(TEXT("state"),Str(F,TEXT("state")));
		Notice->SetNumberField(TEXT("revision"),Int(F,TEXT("revision")));
		C.Emit(TEXT("phase_resolved"),*Notice);
		if (!Steps(C,F,Successes>=Required ? TEXT("on_success") : TEXT("on_failure"))) return false;
	}
	C.Output = Clone(F);
	C.Output->RemoveField(TEXT("on_success"));
	C.Output->RemoveField(TEXT("on_failure"));
	return true;
}


// An upgrade may rename branch labels only. The fork ID still owns the
// irreversible resolution and its reward key. Never merge two decisions.
static bool RenameBranches(FRow& Forks, const FRow& Migration)
{
	for (const auto& Pair : Migration.Values)
	{
		const FRow* Map = AsRow(Pair.Value);
		if (!Map || !Obj(Forks, Pair.Key) || Map->Values.IsEmpty()) return false;
		FRow& Branches = Ensure(Ensure(Forks, Pair.Key), TEXT("branches"));
		for (const FString& From : SortedKeys(*Map))
		{
			const FString To = Str(*Map, From);
			if (!Id(To) || !Obj(Branches, From) || Branches.HasField(To) || Map->HasField(To)) return false;
			Branches.SetObjectField(To, Clone(*Obj(Branches, From)));
			Branches.RemoveField(From);
		}
	}
	return true;
}

static bool Checkpoint(FContext& C, const FRow& A)
{
	if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
	FRow* Run = RunOf(C, A);
	if (!Run || Str(*Run, TEXT("state")) != TEXT("active")) return C.Fail(TEXT("inactive_run"));
	if (Bool(A, TEXT("resume")))
	{
		const FRow* Snapshot = Obj(*Run, TEXT("checkpoint"));
		if (!Snapshot || Int(A, TEXT("number")) != Int(*Run, TEXT("number"))) return C.Fail(TEXT("stale_checkpoint"));
		FRow& Definition = Ensure(*Run, TEXT("definition"));
		if (const FRow* Required = Obj(Definition, TEXT("providers")))
		{
			const FRow* Available = Obj(A, TEXT("providers"));
			for (const auto& Pair : Required->Values)
				if (!Available || Int(*Available, Pair.Key) != Int(*Required, Pair.Key)) return C.Fail(TEXT("provider_unavailable"));
		}
		// A branch transition can release value through another action in the
		// same Rules plan. Keep its committed decision outside the rewind, even
		// when that fork was first created after the checkpoint.
		auto Restored = Clone(*Snapshot);
		const FRow& Live = Ensure(*Run, TEXT("forks"));
		for (const auto& Pair : Live.Values)
		{
			const FRow& ForkState = *AsRow(Pair.Value);
			if (Str(ForkState, TEXT("state")) != TEXT("open"))
			{
				Restored->SetObjectField(Pair.Key, Clone(ForkState));
				continue;
			}
			const FRow* Branches = Obj(ForkState, TEXT("branches"));
			if (!Branches) return C.Fail(TEXT("invalid_checkpoint"));
			for (const auto& Branch : Branches->Values)
			{
				const FRow& Decision = *AsRow(Branch.Value);
				if (Str(Decision, TEXT("state")) == TEXT("open")) continue;
				if (!Restored->HasField(Pair.Key))
				{
					Restored->SetObjectField(Pair.Key, Clone(ForkState));
					break;
				}
				auto& SavedFork=Ensure(*Restored,Pair.Key);
				Ensure(SavedFork,TEXT("branches")).SetObjectField(Branch.Key,Clone(Decision));
				// A retained outcome cannot lie beyond the next input seal. Keep
				// its cause even when a later, unfinished attempt is rewound.
				SavedFork.SetNumberField(TEXT("last_cause"),FMath::Max(Int(SavedFork,TEXT("last_cause"),Int(SavedFork,TEXT("start"))),
					Int(Decision,TEXT("cause"))));
			}
		}
		if (A.HasField(TEXT("rename")) || A.HasField(TEXT("to_version")))
		{
			const FRow* Migration = Obj(A, TEXT("rename"));
			const int64 Version = Positive(A, TEXT("to_version"));
			auto Upgraded = Clone(*Snapshot);
			if (Version <= Int(Definition, TEXT("version"), 1) || !Migration || Migration->Values.IsEmpty() ||
				!RenameBranches(*Upgraded, *Migration) || !RenameBranches(*Restored, *Migration)) return C.Fail(TEXT("invalid_migration"));
			Definition.SetNumberField(TEXT("version"), Version);
			Run->SetObjectField(TEXT("checkpoint"), Upgraded);
		}
		if (A.HasField(TEXT("regenerate")))
		{
			const FRow* Requested = Obj(A, TEXT("regenerate"));
			const FRow* Allowed = Obj(Definition, TEXT("regenerate"));
			if (!Allowed || !Requested || Requested->Values.IsEmpty()) return C.Fail(TEXT("invalid_regeneration"));
			FRow& Generations = Ensure(*Run, TEXT("generations"));
			for (const auto& Pair : Requested->Values)
			{
				if (!Bool(*Allowed, Pair.Key) || !Bool(*Requested, Pair.Key)) return C.Fail(TEXT("invalid_regeneration"));
				Generations.SetNumberField(Pair.Key, Int(Generations, Pair.Key, 1) + 1);
			}
			C.Output->SetObjectField(TEXT("generations"), Clone(Generations));
		}
		Run->SetObjectField(TEXT("forks"), Restored);
		Run->SetNumberField(TEXT("epoch"), Int(*Run, TEXT("epoch")) + 1);
		C.Output->SetNumberField(TEXT("version"), Int(Definition, TEXT("version"), 1));
		C.Output->SetObjectField(TEXT("forks"), Clone(*Restored));
		C.Emit(TEXT("checkpoint_resumed"), A);
	}
	else
	{
		Run->SetObjectField(TEXT("checkpoint"), Clone(Ensure(*Run, TEXT("forks"))));
		Run->SetNumberField(TEXT("number"), Int(*Run, TEXT("number")) + 1);
	}
	C.Output->SetNumberField(TEXT("epoch"), Int(*Run, TEXT("epoch")));
	C.Output->SetNumberField(TEXT("number"), Int(*Run, TEXT("number")));
	return true;
}

static bool Settle(FContext& C, const FRow& A)
{
	FRow* Run = RunOf(C, A);
	if (!Run || Str(*Run, TEXT("state")) != TEXT("active")) return C.Fail(TEXT("inactive_run"));
	const auto& D = Ensure(*Run,TEXT("definition"));
	const bool Trial = C.Operation==TEXT("scenario_finish_trial");
	if (Trial!=D.HasField(TEXT("trial_ms")) || (!Trial && C.bResolvedIntent) ||
		!OptionalIds(A,{TEXT("destination")}) || !OptionalFields(A,EJson::Boolean,{TEXT("success")})) return C.Fail(TEXT("invalid_settlement"));
	if (Trial)
	{
		const auto* P = Obj(Ensure(*Run,TEXT("party")),Str(A,TEXT("participant")));
		if (!P || !Standing(*P) || Str(*P,TEXT("player"))!=C.Issuer || Int(*P,TEXT("life"))!=Int(A,TEXT("life")) ||
			!Bool(A,TEXT("finish")) || A.HasField(TEXT("actions")) || A.HasField(TEXT("destination"))) return C.Fail(TEXT("not_at_finish"));
		if (C.bResolvedIntent && (Int(A,TEXT("roster"))!=Int(*Run,TEXT("roster")) || Int(A,TEXT("connection"))!=Int(*P,TEXT("connection"),1)))
			return C.Fail(TEXT("stale_connection"));
	}
	const bool Success = Trial ? C.Now-Int(*Run,TEXT("start"))<=Int(D,TEXT("trial_ms")) : Bool(A,TEXT("success"));
	if (Success && !ExitOpen(*Run,A) && D.HasField(TEXT("exit"))) return C.Fail(TEXT("unfinished_objectives"));
	for (const auto& Pair : Ensure(*Run, TEXT("rounds")).Values)
	{
		const FString State = Str(*AsRow(Pair.Value), TEXT("state"));
		if (State != TEXT("settled") && State != TEXT("void")) return C.Fail(TEXT("round_unresolved"));
	}
	CloseMembers(C,*Run,Success);
	if (!Steps(C,D,TEXT("cleanup")) || (Success && !Steps(C,D,TEXT("income"))) ||
		!Steps(C,A,TEXT("actions")) || (Success && !Steps(C,D,TEXT("rollover")))) return false;
	QueueReturns(*Run,Str(A,TEXT("destination"),Str(D,TEXT("home"))));
	FRow Notice;
	Notice.SetStringField(TEXT("run"),Str(A,TEXT("run")));
	Notice.SetBoolField(TEXT("success"),Success);
	Notice.SetNumberField(TEXT("elapsed"),C.Now-Int(*Run,TEXT("start")));
	C.Emit(TEXT("scenario_settled"),Notice);
	C.Output = Trial ? Clone(Notice) : Clone(*Run);
	return true;
}

static bool Read(FContext& C, const FRow& A)
{
	const FRow* R = RunOf(C, A);
	if (!R) return C.Fail(TEXT("unknown_run"));
	const bool Active = Str(*R, TEXT("state")) == TEXT("active");
	const FRow* Latest = nullptr;
	if (const auto* Party = Obj(*R, TEXT("party")))
	{
		for (const auto& Pair : Party->Values)
		{
			const auto* P = AsRow(Pair.Value);
			if (P && Str(*P, TEXT("player")) == C.Issuer && (!Latest || Int(*P, TEXT("admission")) > Int(*Latest, TEXT("admission"))))
				Latest = P;
		}
	}
	if (!Latest || !Bool(*Latest, TEXT("connected")) || (Str(*R,TEXT("state"))!=TEXT("closed") && Bool(*Latest,TEXT("final"))))
		return C.Fail(TEXT("not_member"));
	C.Output->SetStringField(TEXT("state"), Str(*R, TEXT("state")));
	C.Output->SetNumberField(TEXT("roster"), Int(*R, TEXT("roster")));
	C.Output->SetNumberField(TEXT("epoch"), Int(*R, TEXT("epoch")));
	C.Output->SetNumberField(TEXT("inventory"), Int(*R, TEXT("inventory"), 1));
	C.Output->SetNumberField(TEXT("objectives"), Int(*R, TEXT("objectives"), 1));
	C.Output->SetStringField(TEXT("leader"), Str(*R, TEXT("leader")));
	C.Output->SetBoolField(TEXT("success"), Bool(*R, TEXT("success")));
	if (R->HasField(TEXT("quote"))) C.Output->SetNumberField(TEXT("quote"),Int(*R,TEXT("quote")));
	if (const auto* T = Obj(*R,TEXT("travel")); T && Bool(*Latest,TEXT("arriving"))) C.Output->SetObjectField(TEXT("travel"),Clone(*T));
	if (C.Operation == TEXT("scenario_active"))
		C.Output->SetBoolField(TEXT("value"), Active && !Bool(*Latest,TEXT("arriving")) && Str(*Latest,TEXT("role")) != TEXT("spectator"));
	else if (C.Operation == TEXT("scenario_can_extract"))
		C.Output->SetBoolField(TEXT("value"), Active && Standing(*Latest) && FreshExit(*R,A) && ExitOpen(*R,A,&*C.Output) &&
			Int(*Latest, TEXT("life")) == Int(A, TEXT("life")) && Str(*Latest,TEXT("participant")) == Str(A, TEXT("participant")));
	else
	{
		C.Output->SetObjectField(TEXT("participant"), Clone(*Latest));
		if (R->HasField(TEXT("authority")))
		{
			const auto Session = C.Authority.Pin();
			if (!Session || !Session->IsOpen()) return C.Fail(TEXT("stale_authority"));
			C.Output->SetStringField(TEXT("projection"),Identity(Session.ToSharedRef()).Projection);
		}
		const FString Team = Str(*Latest,TEXT("team"));
		if (Active && !Team.IsEmpty())
		{
			auto& Members = Ensure(*C.Output,TEXT("teammates"));
			for (const auto& Other : Obj(*R,TEXT("party"))->Values)
			{
				const auto* Q = AsRow(Other.Value);
				if (Q && Q != Latest && Str(*Q,TEXT("team")) == Team && !Bool(*Q,TEXT("final")) && Bool(*Q,TEXT("connected")))
					Members.SetStringField(Other.Key, Str(*Q,TEXT("state")));
			}
		}
	}
	return true;
}
}
void RegisterESGScenarios()
{
	ESG::Scenarios::RegisterRounds();
	ESG::Scenarios::RegisterTravel();
	ESG::Scenarios::RegisterCargo();
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_rebind"), &ESG::Scenarios::Rebind);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_active"), &ESG::Scenarios::Read);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_can_extract"), &ESG::Scenarios::Read);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_read"), &ESG::Scenarios::Read);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_create"), &ESG::Scenarios::CreateRun);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_join"), &ESG::Scenarios::Join);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_ready"), &ESG::Scenarios::Ready);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_start"), &ESG::Scenarios::Start);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_member"), &ESG::Scenarios::Member);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_fork"), &ESG::Scenarios::Fork);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_evidence"), &ESG::Scenarios::Evidence);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_checkpoint"), &ESG::Scenarios::Checkpoint);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_settle"), &ESG::Scenarios::Settle);
	FESGContext::Register(TEXT("scenarios"), TEXT("scenario_finish_trial"), &ESG::Scenarios::Settle);
}
