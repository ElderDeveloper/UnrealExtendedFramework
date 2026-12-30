// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorState.h"
#include "ESGDirectorProvider.h"
#include "ESGView.h"
#include "Misc/SecureHash.h"

namespace ESG::Director
{
// Everything that a source can take from a shared definition or a replacement.
static const TSet<FString>& DefinitionFields()
{
	static const TSet<FString> Names = {TEXT("lifetime"),TEXT("provider"),TEXT("version"),TEXT("catalog"),TEXT("roster"),TEXT("roster_of"),TEXT("chance"),TEXT("threshold"),TEXT("seed"),
		TEXT("cooldown"),TEXT("during_cooldown"),TEXT("warning"),TEXT("intensity"),TEXT("max_fires"),TEXT("attempts_per_pass"),TEXT("backlog"),TEXT("pool"),TEXT("draws"),
		TEXT("pool_mode"),TEXT("replacement"),TEXT("actions"),TEXT("filter"),TEXT("event"),TEXT("rewards"),TEXT("curve"),TEXT("interval"),TEXT("first"),TEXT("missed"),
		TEXT("duration"),TEXT("timer_amount"),TEXT("timer_child"),TEXT("region"),TEXT("marker"),TEXT("respawn"),TEXT("space"),TEXT("place"),TEXT("keep"),TEXT("visible"),TEXT("fill")};
	return Names;
}

static bool OneOf(const FRow& D, const TCHAR* Field, std::initializer_list<const TCHAR*> Words)
{
	if (!D.HasField(Field)) return true;
	for (const TCHAR* Word : Words) if (Str(D,Field) == Word) return true;
	return false;
}

static bool Installed(FContext& C, const TArray<FValue>& Steps)
{
	for (const auto& V : Steps)
	{
		const auto* Step = AsRow(V);
		if (!Step) return C.Fail(TEXT("invalid_step"));
		if (Step->HasField(TEXT("when"))) { if (!Installed(C,Arr(*Step,TEXT("then"))) || !Installed(C,Arr(*Step,TEXT("else")))) return false; }
		else if (OwnerOf(Str(*Step,TEXT("do"))).IsEmpty() && !HasDefinedAction(C,*Step)) return C.Fail(TEXT("missing_provider"));
	}
	return true;
}
// The fewest steps that a list can take. The members of a group are only known when it runs.
static int64 LeastSteps(const TArray<FValue>& Steps)
{
	int64 Sum = 0;
	for (const auto& V : Steps)
	{
		const auto* Step = AsRow(V);
		if (!Step) continue;
		if (Step->HasField(TEXT("when"))) { Sum += FMath::Min(LeastSteps(Arr(*Step,TEXT("then"))),LeastSteps(Arr(*Step,TEXT("else")))); continue; }
		++Sum;
		if (Str(*Step,TEXT("do")) == TEXT("rule_each") && !Step->HasField(TEXT("only"))) Sum += Arr(*Step,TEXT("members")).Num() * LeastSteps(Arr(*Step,TEXT("steps")));
	}
	return Sum;
}
bool KnownSteps(FContext& C, const TArray<FValue>& Steps, const FString& Path)
{
	const FString Reason = CheckSteps(C,Steps,C.Where,Path,true);
	if (!Reason.IsEmpty()) return C.Fail(Reason);
	C.Where = Path;
	if (!Installed(C,Steps)) return false;
	if (LeastSteps(Steps) > MaxSteps) return C.Fail(TEXT("action_budget"));
	C.Where.Reset();
	return true;
}

static bool StepMap(FContext& C, const FRow& D, const TCHAR* Field, const TCHAR* Reason)
{
	const auto* Map = Obj(D,Field);
	if (!Map) return !D.HasField(Field) || C.Fail(Reason);
	if (Map->Values.Num() > 128) return C.Fail(Reason);
	for (const auto& Pair : Map->Values)
	{
		if (!Id(FString(*Pair.Key)) || Arr(*Map,FString(*Pair.Key)).IsEmpty() || Arr(*Map,FString(*Pair.Key)).Num() > 64) return C.Fail(Reason);
		if (!KnownSteps(C,Arr(*Map,FString(*Pair.Key)),FString(Field) + TEXT(".") + FString(*Pair.Key))) return false;
	}
	return true;
}

static bool ValidTiming(FContext& C, const FRow& D)
{
	if (!OptionalFields(D,EJson::Array,{TEXT("curve")}) || Arr(D,TEXT("curve")).Num() > 64 ||
		!OptionalIntegers(D,{TEXT("catalog"),TEXT("interval"),TEXT("duration"),TEXT("timer_amount")},1,MAX_int32) ||
		!OptionalIntegers(D,{TEXT("first")},0,MAX_int32) || !OptionalIds(D,{TEXT("marker"),TEXT("timer_child")}) ||
		!OptionalIntegers(D,{TEXT("intensity")},0,1000000) || !OneOf(D,TEXT("missed"),{TEXT("all"),TEXT("skip"),TEXT("coalesce")}) ||
		((D.HasField(TEXT("first")) || D.HasField(TEXT("missed")) || D.HasField(TEXT("timer_child"))) && !D.HasField(TEXT("interval")))) return C.Fail(TEXT("invalid_timing"));
	// The ticks of a source with children must belong to one of them, or none of them would ever count.
	const auto* Pool = Obj(D,TEXT("pool"));
	if (Pool && D.HasField(TEXT("interval")) && Str(D,TEXT("pool_mode")) != TEXT("live") && !Pool->HasField(Str(D,TEXT("timer_child")))) return C.Fail(TEXT("invalid_timing"));
	int64 Last = -1;
	for (const auto& Item : Arr(D,TEXT("curve")))
	{
		const auto* Point = AsRow(Item);
		if (!Point || Int(*Point,TEXT("at"),-1) <= Last || Int(*Point,TEXT("at")) > MAX_int32 ||
			Int(*Point,TEXT("value"),-1) < 0 || Int(*Point,TEXT("value")) > 1000000) return C.Fail(TEXT("invalid_curve"));
		Last = Int(*Point,TEXT("at"));
	}
	const int64 Longest = FMath::Max3(Int(D,TEXT("duration")),Int(D,TEXT("interval")),Int(D,TEXT("first")));
	return C.Now <= MaxTick-Longest || C.Fail(TEXT("clock_overflow"));
}

bool ValidDefinition(FContext& C, const FRow& D)
{
	const auto* Region = Obj(D,TEXT("region"));
	if (!OptionalIds(D,{TEXT("event"),TEXT("provider"),TEXT("space"),TEXT("roster_of")}) || !OneOf(D,TEXT("lifetime"),{TEXT("durable"),TEXT("transient"),TEXT("rebuildable")}) ||
		!OptionalIntegers(D,{TEXT("seed")},0) || !OptionalIntegers(D,{TEXT("cooldown"),TEXT("warning")},0,MAX_int32) || !OptionalIntegers(D,{TEXT("roster"),TEXT("respawn")},1) ||
		!OptionalIntegers(D,{TEXT("chance")},0,1000000) || !Positive(D,TEXT("threshold"),1) || !Positive(D,TEXT("max_fires"),1) || !Positive(D,TEXT("attempts_per_pass"),1,128) ||
		!Positive(D,TEXT("backlog"),1,512) || D.HasField(TEXT("provider")) != D.HasField(TEXT("version")) || !Positive(D,TEXT("version"),1) ||
		!OptionalFields(D,EJson::Object,{TEXT("pool"),TEXT("filter"),TEXT("rewards"),TEXT("actions"),TEXT("region")}) || !OptionalFields(D,EJson::Boolean,{TEXT("replacement")}) ||
		(D.HasField(TEXT("filter")) && !D.HasField(TEXT("event"))) || (Region && D.HasField(TEXT("event"))) || !OneOf(D,TEXT("during_cooldown"),{TEXT("ignore"),TEXT("count")}) ||
		!OneOf(D,TEXT("pool_mode"),{TEXT("start"),TEXT("live")}) || !OneOf(D,TEXT("place"),{TEXT("keep"),TEXT("release")}) || !OneOf(D,TEXT("keep"),{TEXT("receipt"),TEXT("none")}) ||
		!OneOf(D,TEXT("visible"),{TEXT("all"),TEXT("host")}) || (D.HasField(TEXT("pool_mode")) && !D.HasField(TEXT("pool"))) ||
		(D.HasField(TEXT("replacement")) && Str(D,TEXT("pool_mode")) != TEXT("live"))) return C.Fail(TEXT("invalid_source"));
	if (Region && (Region->Values.Num() != 2 + int32(Region->HasField(TEXT("forget"))) || Num(*Region,TEXT("enter"),-1) < 0 || Num(*Region,TEXT("leave"),-1) <= Num(*Region,TEXT("enter")) ||
		!OptionalIntegers(*Region,{TEXT("forget")},1000,MAX_int32))) return C.Fail(TEXT("invalid_region"));
	if (!StepMap(C,D,TEXT("rewards"),TEXT("invalid_reward")) || !StepMap(C,D,TEXT("actions"),TEXT("invalid_actions")) || !ValidTiming(C,D) || !ValidFill(C,D)) return false;
	if (const auto* Pool = Obj(D,TEXT("pool")))
	{
		if (Pool->Values.IsEmpty() || Pool->Values.Num() > 128) return C.Fail(TEXT("invalid_pool"));
		for (const auto& Pair : Pool->Values) if (!Id(FString(*Pair.Key)) || !Positive(*Pool,FString(*Pair.Key),0,1000000)) return C.Fail(TEXT("invalid_pool"));
		if (!Positive(D,TEXT("draws"),1,Pool->Values.Num())) return C.Fail(TEXT("invalid_draw_count"));
		// A misspelled child would never be drawn, and the right one would wait for a host that does not know of it.
		if (const auto* Actions = Obj(D,TEXT("actions")))
			for (const auto& Pair : Actions->Values)
				if (FString(*Pair.Key) != TEXT("any") && !Pool->HasField(FString(*Pair.Key))) { C.Where = TEXT("actions.") + FString(*Pair.Key); return C.Fail(TEXT("unknown_child")); }
	}
	return true;
}

// Shared settings first, then the ones of this source, then replacements by region, scenario or difficulty.
// Two replacements that want different values for one setting have no right answer, so they are refused.
static bool Resolve(FContext& C, const FRow& A, FRow& D)
{
	const auto* Base = A.HasField(TEXT("base")) ? Find(*C.Root,TEXT("definitions"),Str(A,TEXT("base"))) : nullptr;
	if (A.HasField(TEXT("base")) && !Base) return C.Fail(TEXT("missing_definition"));
	if (const auto* Shared = Base ? Obj(*Base,TEXT("fields")) : nullptr) for (const auto& Pair : Shared->Values) D.SetField(Pair.Key,Pair.Value);
	for (const auto& Pair : A.Values) if (DefinitionFields().Contains(FString(*Pair.Key))) D.SetField(FString(*Pair.Key),Pair.Value);
	const auto* Replace = Obj(A,TEXT("replace"));
	if (!Replace) return !A.HasField(TEXT("replace")) || C.Fail(TEXT("invalid_replacement"));
	TMap<FString,FValue> Set;
	for (const FString& Name : SortedKeys(*Replace))
	{
		const auto* Fields = Obj(*Replace,Name);
		if (!Id(Name) || !Fields) return C.Fail(TEXT("invalid_replacement"));
		for (const auto& Pair : Fields->Values)
		{
			if (!DefinitionFields().Contains(FString(*Pair.Key))) return C.Fail(TEXT("invalid_replacement"));
			if (const auto* Other = Set.Find(FString(*Pair.Key)); Other && !Same(**Other,*Pair.Value)) return C.Fail(TEXT("competing_replacement"));
			Set.Add(FString(*Pair.Key),Pair.Value);
			D.SetField(Pair.Key,Pair.Value);
		}
	}
	return true;
}

static bool Define(FContext& C, const FRow& A)
{
	const FString Name = Str(A,TEXT("definition"));
	if (!HostOnly(C)) return false;
	const auto* Old = Find(*C.Root,TEXT("definitions"),Name);
	if (!Id(Name)) return C.Fail(TEXT("invalid_definition"));
	if (Int(A,TEXT("revision"),-1) != (Old ? Int(*Old,TEXT("revision")) : 0)) return C.Fail(TEXT("stale_definition"));
	if (Bool(A,TEXT("remove")))
	{
		// Running sources keep their own copy. A plan for later has only the name.
		FRow Ask;
		Ask.SetStringField(TEXT("kind"),TEXT("encounter"));
		Ask.SetStringField(TEXT("id"),Name);
		if (!C.Run(TEXT("rule_uses"),Ask)) return false;
		if (const auto& Places = Arr(*C.Output,TEXT("places")); Places.Num()) return Refuse(C,TEXT("definition_in_use"),Places[0]->AsString());
		C.Output = MakeShared<FRow>();
		Edit(C,TEXT("definitions")).RemoveField(Name);
		C.Output->SetNumberField(TEXT("revision"),0);
		return true;
	}
	auto Fields = MakeShared<FRow>();
	for (const auto& Pair : A.Values) if (DefinitionFields().Contains(FString(*Pair.Key))) Fields->SetField(FString(*Pair.Key),Pair.Value);
	if (!ValidDefinition(C,*Fields)) return false;
	const int64 Revision = Int(A,TEXT("revision"))+1;
	auto Row = MakeShared<FRow>();
	Row->SetNumberField(TEXT("revision"),Revision);
	Row->SetObjectField(TEXT("fields"),Clone(*Fields));
	Edit(C,TEXT("definitions")).SetObjectField(Name,Row);
	C.Output->SetNumberField(TEXT("revision"),Revision);
	return true;
}

/** True if something below V names the source. Then V is a copy with the new name. */
static bool FollowSource(FValue& V, const FString& From, const FString& To)
{
	static const TSet<FString> Fields = {TEXT("source"),TEXT("home"),TEXT("holder"),TEXT("base")};
	if (V && V->Type == EJson::Array)
	{
		auto Items = V->AsArray();
		bool bFound = false;
		for (auto& Item : Items) bFound |= FollowSource(Item,From,To);
		if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		return bFound;
	}
	const auto* Row = AsRow(V);
	if (!Row) return false;
	TSharedPtr<FRow> Next;
	for (const auto& Pair : Row->Values)
	{
		FValue Child = Pair.Value;
		if (Child && Child->Type == EJson::String ? Fields.Contains(FString(*Pair.Key)) && Child->AsString() == From : FollowSource(Child,From,To))
		{
			if (!Next) Next = MakeShared<FRow>(*Row);
			Next->SetField(Pair.Key,Child->Type == EJson::String ? MakeShared<FJsonValueString>(To) : Child);
		}
	}
	if (Next) V = MakeShared<FJsonValueObject>(Next);
	return Next.IsValid();
}
/** What runs under the name of a definition goes on under the new one, with everybody whom it has sent. */
static void RenameSource(FContext& C, const FString& From, const FString& To)
{
	for (const FString& Family : SortedKeys(*Obj(*C.Root,TEXT("director"))))
	{
		const bool bAnswers = Family == TEXT("decisions"), bSources = Family == TEXT("sources");
		for (const FString& Key : SortedKeys(Bank(*C.Root,*Family)))
		{
			FValue Row = Bank(*C.Root,*Family).TryGetField(Key);
			const bool bName = (bSources && Key == From) || (bAnswers && Key.StartsWith(From + TEXT("/"),ESearchCase::CaseSensitive));
			if (!FollowSource(Row,From,To) && !bName) continue;
			auto& All = Edit(C,*Family);
			if (bName) All.RemoveField(Key);
			All.SetField(bName ? To + Key.Mid(From.Len()) : Key,Row);
		}
	}
	auto& Readers = Ensure(C.State(TEXT("rules")),TEXT("readers"));
	if (const auto Cursor = Readers.TryGetField(TEXT("director/") + From))
	{
		Readers.RemoveField(TEXT("director/") + From);
		Readers.SetField(TEXT("director/") + To,Cursor);
	}
}

/** Players have worlds in which the encounter has its old name. The triggers and plans of all features follow the new one, and
 * so does a source that has the name of its definition. Another one keeps its name, and all of them their own copy. */
static bool RenameDefinition(FContext& C, const FRow& A)
{
	const FString From = Str(A,TEXT("definition")), To = Str(A,TEXT("to"));
	if (!HostOnly(C)) return false;
	if (!Id(From) || !Id(To) || From == To) return C.Fail(TEXT("invalid_rename"));
	int64 Count = 0;
	if (const auto* Old = Find(*C.Root,TEXT("definitions"),From))
	{
		const auto Row = Clone(*Old);
		auto& All = Edit(C,TEXT("definitions"));
		All.RemoveField(From);
		// The new name may be defined already. Then only the old definition leaves.
		if (!All.HasField(To)) All.SetObjectField(To,Row);
		++Count;
	}
	// director_begin gives a source the name of its definition. They stay together.
	const auto* Own = Find(*C.Root,TEXT("sources"),From);
	const bool bSource = Own && Str(*Own,TEXT("base")) == From && !Find(*C.Root,TEXT("sources"),To);
	if (bSource) RenameSource(C,From,To);
	for (const TCHAR* Kind : {TEXT("encounter"),TEXT("source")})
	{
		if (!bSource && FCString::Strcmp(Kind,TEXT("source")) == 0) continue;
		auto Others = MakeShared<FRow>();
		Others->SetStringField(TEXT("do"),TEXT("rule_rename"));
		Others->SetStringField(TEXT("kind"),Kind);
		Others->SetStringField(TEXT("from"),From);
		Others->SetStringField(TEXT("to"),To);
		if (!ESG::Actions(C,{MakeShared<FJsonValueObject>(Others)})) return false;
		Count += Int(*C.Output,TEXT("count"));
	}
	C.Output = MakeShared<FRow>();
	C.Output->SetStringField(TEXT("definition"),To);
	C.Output->SetNumberField(TEXT("count"),Count);
	return true;
}

TSharedRef<FRow> Brief(const FRow& S)
{
	auto Out = MakeShared<FRow>();
	for (const TCHAR* K : {TEXT("state"),TEXT("revision"),TEXT("lifetime"),TEXT("session"),TEXT("roster"),TEXT("intensity"),TEXT("started"),TEXT("stop_at"),TEXT("timer"),TEXT("armed"),
		TEXT("attempts"),TEXT("fires"),TEXT("progress"),TEXT("next"),TEXT("suspended"),TEXT("resting"),TEXT("reconciling"),TEXT("outstanding"),TEXT("expired"),TEXT("visibility"),TEXT("closed_at"),TEXT("dropped")})
		if (S.HasField(K)) Out->SetField(K,S.TryGetField(K));
	return Out;
}
static void Answer(FContext& C, const FString& Source)
{
	C.Output = Brief(*Find(*C.Root,TEXT("sources"),Source));
	C.Output->SetStringField(TEXT("source"),Source);
}

static void Position(FContext& C, FRow& S, const FString& Source, int64 Through)
{
	S.SetNumberField(TEXT("cursor"),Through);
	Ensure(C.State(TEXT("rules")),TEXT("readers")).SetNumberField(TEXT("director/")+Source,Through);
}
bool IsReading(const FRow& Root, const FString& Source)
{
	const auto* Rules = Obj(Root,TEXT("rules"));
	const auto* Readers = Rules ? Obj(*Rules,TEXT("readers")) : nullptr;
	return Readers && Readers->HasField(TEXT("director/")+Source);
}

uint32 DrawOf(const FRow& S, const FString& Stream, uint32 Limit)
{
	if (!S.HasField(TEXT("stream")) || Int(S,TEXT("stream_version")) < 2) return Draw(Stream,Limit);
	uint64 H = 14695981039346656037ull;
	for (TCHAR Ch : Stream) H = (H ^ uint64(Ch)) * 1099511628211ull;
	H ^= H >> 33;
	H *= 0xff51afd7ed558ccdull;
	H ^= H >> 33;
	H *= 0xc4ceb9fe1a85ec53ull;
	H ^= H >> 33;
	return uint32(((H >> 32) * Limit) >> 32);
}
FString PickOf(const FRow& S, const TMap<FString,int32>& Weights, const FString& Stream)
{
	int64 Total = 0;
	TArray<FString> Names;
	Weights.GenerateKeyArray(Names);
	Names.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	for (const FString& Key : Names) Total += FMath::Max(0,Weights.FindChecked(Key));
	if (Total <= 0 || Total > MAX_uint32) return {};
	int64 Roll = DrawOf(S,Stream,uint32(Total));
	for (const FString& Key : Names) if (Roll -= FMath::Max(0,Weights.FindChecked(Key)); Roll < 0) return Key;
	return {};
}
static FString PickFrom(const FRow& S, const FRow& Weights, const FString& Stream)
{
	TMap<FString,int32> Map;
	for (const auto& Pair : Weights.Values) Map.Add(FString(*Pair.Key),int32(Int(Weights,FString(*Pair.Key))));
	return PickOf(S,Map,Stream);
}
int64 NextNumber(FContext& C)
{
	auto& All = Edit(C,TEXT("population"));
	const int64 Number = Int(All,TEXT("sequence"))+1;
	All.SetNumberField(TEXT("sequence"),Number);
	return Number;
}

/** Fires of the last run that were refused and wait for another try. They keep their run and get a name that no fire of
 * the new one has. */
static TSharedPtr<FRow> Carried(const FRow& Old)
{
	const auto* Waiting = Obj(Old,TEXT("warnings"));
	if (!Waiting || Waiting->Values.IsEmpty()) return nullptr;
	auto Out = MakeShared<FRow>();
	for (const auto& Pair : Waiting->Values)
	{
		auto Fire = Clone(*AsRow(Pair.Value));
		const int64 Run = Int(*Fire,TEXT("run"),Int(Old,TEXT("run")));
		const FString Name = Fire->HasField(TEXT("run")) ? FString(*Pair.Key) : FString::Printf(TEXT("run_%lld_%s"),Run,*Pair.Key);
		Fire->SetNumberField(TEXT("run"),Run);
		Fire->SetStringField(TEXT("fire"),Name);
		Out->SetObjectField(Name,Fire);
	}
	return Out;
}

int64 RosterOf(const FContext& C, const FString& Party)
{
	const auto* Rules = Obj(*C.Root,TEXT("rules"));
	const auto* Rosters = Rules ? Obj(*Rules,TEXT("rosters")) : nullptr;
	const auto* Row = Rosters ? Obj(*Rosters,Party) : nullptr;
	return Row && !Row->HasField(TEXT("closed_at")) ? Int(*Row,TEXT("version")) : 0;
}
bool SameRoster(FContext& C, const FRow& S)
{
	const FString Party = Str(DefinitionOf(S),TEXT("roster_of"));
	return Party.IsEmpty() || RosterOf(C,Party) == Int(S,TEXT("roster")) || Refuse(C,TEXT("stale_roster"),Party);
}

static bool Start(FContext& C, const FRow& A)
{
	const FString Key = Str(A,TEXT("source")), Session = Str(A,TEXT("session"));
	if (!HostOnly(C)) return false;
	if (!Id(Key) || !OptionalIds(A,{TEXT("session"),TEXT("base")})) return C.Fail(TEXT("invalid_source"));
	int64 Revision = 1;
	TSharedPtr<FRow> Past, Waiting;
	if (const auto* Old = Find(*C.Root,TEXT("sources"),Key))
	{
		// A closed source can run again. Its revision and its sessions go on, so nothing sent for the last run fits this one.
		if (!Is(*Old,TEXT("closed")) || Int(A,TEXT("revision")) != Int(*Old,TEXT("revision"))) return C.Fail(TEXT("invalid_source"));
		Revision = Int(*Old,TEXT("revision"))+1;
		Past = Obj(*Old,TEXT("past_sessions")) ? Clone(*Obj(*Old,TEXT("past_sessions"))) : MakeShared<FRow>();
		if (!Session.IsEmpty() && Past->HasField(Session)) return C.Fail(TEXT("stale_session"));
		// The host of the last run may start the next one too.
		if (const FString Last = Str(*Old,TEXT("session")); !Last.IsEmpty() && Last != Session) Past->SetNumberField(Last,C.Now);
		Waiting = Carried(*Old);
	}
	else if (A.HasField(TEXT("revision")))
	{
		// The record of the last run has been cleaned away. The host still knows how far it had come.
		const int64 Known = Int(A,TEXT("revision"));
		if (Known < 1 || Known >= MAX_int32) return C.Fail(TEXT("invalid_source"));
		if (Known > 1) Revision = Known+1;
	}
	auto D = MakeShared<FRow>();
	if (!Resolve(C,A,*D) || !ValidDefinition(C,*D) || !Harden(C,*D)) return false;
	const FString Lifetime = Str(*D,TEXT("lifetime"),TEXT("durable")), Party = Str(*D,TEXT("roster_of"));
	const int64 Roster = Party.IsEmpty() ? Int(*D,TEXT("roster")) : RosterOf(C,Party);
	if (!Party.IsEmpty() && (!Roster || Int(*D,TEXT("roster"),Roster) != Roster)) return Refuse(C,TEXT("stale_roster"),Party);
	if (Lifetime == TEXT("transient") && Session.IsEmpty()) return C.Fail(TEXT("invalid_source"));
	if (Past)
	{
		Edit(C,TEXT("sources")).RemoveField(Key);
		TArray<FString> Answers;
		for (const auto& Pair : Bank(*C.Root,TEXT("decisions")).Values) if (FString(*Pair.Key).StartsWith(Key + TEXT("/"),ESearchCase::CaseSensitive)) Answers.Add(FString(*Pair.Key));
		for (const FString& Answer : Answers) Edit(C,TEXT("decisions")).RemoveField(Answer);
	}
	const int64 Run = NextNumber(C);
	auto& S = Edit(C,TEXT("sources"),Key);
	if (Past && Past->Values.Num()) S.SetObjectField(TEXT("past_sessions"),Past);
	if (Waiting) S.SetObjectField(TEXT("warnings"),Waiting);
	S.SetNumberField(TEXT("run"),Run);
	S.SetObjectField(TEXT("definition"),Clone(*D));
	S.SetStringField(TEXT("lifetime"),Lifetime);
	if (!Session.IsEmpty()) S.SetStringField(TEXT("session"),Session);
	// Events of this same plan came before the source.
	const auto* Rules = Obj(*C.Root,TEXT("rules"));
	const int64 Seen = (Rules ? Int(*Rules,TEXT("seq")) : 0) + C.Events.Num();
	S.SetStringField(TEXT("state"),TEXT("open"));
	if (Roster) S.SetNumberField(TEXT("roster"),Roster);
	S.SetNumberField(TEXT("intensity"),Int(*D,TEXT("intensity"),1000));
	S.SetNumberField(TEXT("started"),C.Now);
	S.SetNumberField(TEXT("revision"),Revision);
	S.SetNumberField(TEXT("stream_version"),D->HasField(TEXT("seed")) ? 1 : 2);
	if (D->HasField(TEXT("actions"))) S.SetStringField(TEXT("author"),C.Issuer);
	if (A.HasField(TEXT("base"))) S.SetStringField(TEXT("base"),Str(A,TEXT("base")));
	if (D->HasField(TEXT("event"))) Position(C,S,Key,Seen);
	if (D->HasField(TEXT("interval"))) S.SetNumberField(TEXT("timer"),C.Now + Int(*D,TEXT("first"),Int(*D,TEXT("interval"))));
	if (D->HasField(TEXT("duration"))) S.SetNumberField(TEXT("stop_at"),C.Now + Int(*D,TEXT("duration")));
	// Without a seed of the host nobody can compute the draws of this source.
	if (!D->HasField(TEXT("seed"))) S.SetNumberField(TEXT("stream"),double(int64(C.Random(FString::Printf(TEXT("director|%s|%lld"),*Key,Run)) * 9007199254740991.)));
	if (const auto* Pool = Obj(*D,TEXT("pool")); Pool && Str(*D,TEXT("pool_mode")) != TEXT("live"))
	{
		auto Left = Clone(*Pool);
		for (int32 I=0; I<Int(*D,TEXT("draws"),1); ++I)
		{
			const FString Picked = PickFrom(S,*Left,StreamOf(C,S,Key) + TEXT("|pool|") + LexToString(I));
			Ensure(S,TEXT("armed")).SetNumberField(Picked,I+1);
			Left->RemoveField(Picked);
		}
	}
	Answer(C,Key);
	return true;
}

bool HasCrossing(const FRow& S)
{
	const auto& D = DefinitionOf(S);
	return Int(S,TEXT("progress")) >= Positive(D,TEXT("threshold"),1) && Int(S,TEXT("fires")) < Positive(D,TEXT("max_fires"),MAX_int32);
}
static bool HasRoom(const FRow& S)
{
	const auto* Waiting = Obj(S,TEXT("warnings"));
	return !Waiting || Waiting->Values.Num() < Positive(DefinitionOf(S),TEXT("backlog"),256,512);
}
// The event that filled the threshold first and has not become an attempt yet.
static const FRow* FirstSaved(const FRow& S)
{
	const auto& Saved = Arr(S,TEXT("saved"));
	return Saved.Num() ? AsRow(Saved[0]) : nullptr;
}
static bool Nameless(const FRow& S, int64 Threshold)
{
	int64 Known = 0;
	for (const auto& V : Arr(S,TEXT("saved"))) Known += Int(*AsRow(V),TEXT("count"),1);
	return Int(S,TEXT("progress"))/Threshold > Known;
}
int64 CrossingAt(const FRow& S)
{
	const auto* Saved = Nameless(S,Positive(DefinitionOf(S),TEXT("threshold"),1)) ? nullptr : FirstSaved(S);
	const int64 At = FMath::Max(Int(S,TEXT("next")),Saved ? Int(*Saved,TEXT("at")) : 0);
	return HasCrossing(S) && HasRoom(S) && OpenAt(S,At) ? At : MAX_int64;
}
bool Ticks(const FRow& S)
{
	const auto& D = DefinitionOf(S);
	const auto* Armed = Obj(S,TEXT("armed"));
	return S.HasField(TEXT("timer")) && Int(S,TEXT("fires")) < Positive(D,TEXT("max_fires"),MAX_int32) && (!Armed || Armed->HasField(Str(D,TEXT("timer_child"))));
}

// The selected children of one fire. A bag gives every child once before it is filled again, and never one twice in a fire.
static void DrawChildren(const FContext& C, FRow& S, const FString& Source, const FString& Fire, FRow& Warning)
{
	const auto& D = DefinitionOf(S);
	const auto* Pool = Obj(D,TEXT("pool"));
	const bool bBag = !Bool(D,TEXT("replacement"),true);
	auto Left = Clone(bBag && Obj(S,TEXT("bag")) ? *Obj(S,TEXT("bag")) : *Pool);
	TArray<FValue> Chosen;
	for (int32 I=0; I<Int(D,TEXT("draws"),1); ++I)
	{
		if (Left->Values.IsEmpty()) Left = Clone(*Pool);
		auto Able = Clone(*Left);
		for (const auto& V : Chosen) Able->RemoveField(V->AsString());
		const FString Picked = PickFrom(S,*Able,StreamOf(C,S,Source) + TEXT("|live|") + Fire + TEXT("|") + LexToString(I));
		Left->RemoveField(Picked);
		Chosen.Add(MakeShared<FJsonValueString>(Picked));
	}
	if (bBag) S.SetObjectField(TEXT("bag"),Left);
	Warning.SetArrayField(TEXT("children"),Chosen);
}

bool Drain(FContext& C, const FString& Source)
{
	auto& S = Edit(C,TEXT("sources"),Source);
	const auto D = Clone(DefinitionOf(S));
	const int64 Threshold = Positive(*D,TEXT("threshold"),1), Cooldown = Int(*D,TEXT("cooldown")), Warning = Int(*D,TEXT("warning"));
	for (int32 I=0; I<Positive(*D,TEXT("attempts_per_pass"),32,128) && HasCrossing(S) && HasRoom(S) && C.Events.Num() < 250; ++I)
	{
		// Each attempt belongs to the event that made it possible, with its player, its child and its time. Of what an
		// earlier release has saved only the number is known, and it came first.
		const auto* First = Nameless(S,Threshold) ? nullptr : FirstSaved(S);
		const auto Context = First && Obj(*First,TEXT("context")) ? Clone(*Obj(*First,TEXT("context"))) : MakeShared<FRow>();
		const int64 Chain = First ? Int(*First,TEXT("chain")) : 0, Since = First ? Int(*First,TEXT("at")) : C.Now;
		const FString Occurrence = Str(*Context,TEXT("occurrence"),TEXT("saved"));
		// The clock of the crossing, not of the frame that happens to look at it.
		const int64 Tick = FMath::Min(C.Now,FMath::Max(Since,Int(S,TEXT("next"))));
		if (Tick < Int(S,TEXT("next")) || !OpenAt(S,Tick)) break;
		const int64 Attempt = Int(S,TEXT("attempts"))+1;
		S.SetNumberField(TEXT("progress"),Int(S,TEXT("progress"))-Threshold);
		S.SetNumberField(TEXT("attempts"),Attempt);
		if (First)
		{
			auto Saved = Arr(S,TEXT("saved"));
			if (const int64 Rest = Int(*First,TEXT("count"),1)-1; Rest > 0)
			{
				auto Next = MakeShared<FRow>(*First);
				Next->SetNumberField(TEXT("count"),Rest);
				Saved[0] = MakeShared<FJsonValueObject>(Next);
			}
			else Saved.RemoveAt(0);
			S.SetArrayField(TEXT("saved"),Saved);
		}
		if (DrawOf(S,StreamOf(C,S,Source) + TEXT("|") + Occurrence + TEXT("|chance|") + LexToString(Attempt)) >= Int(*D,TEXT("chance"),1000000)) continue;
		const int64 Number = Int(S,TEXT("fires"))+1;
		const FString Fire = FString::Printf(TEXT("fire_%lld"),Number);
		S.SetNumberField(TEXT("fires"),Number);
		S.SetNumberField(TEXT("next"),Tick+Cooldown);
		auto& W = Ensure(Ensure(S,TEXT("warnings")),Fire);
		W.SetObjectField(TEXT("context"),Clone(*Context));
		W.SetNumberField(TEXT("due"),Tick+Warning);
		W.SetStringField(TEXT("fire"),Fire);
		if (Chain) W.SetNumberField(TEXT("chain"),Chain);
		if (Str(*D,TEXT("pool_mode")) == TEXT("live")) DrawChildren(C,S,Source,Fire,W);
		auto Event = MakeShared<FRow>();
		Event->SetStringField(TEXT("source"),Source);
		Event->SetStringField(TEXT("scope"),C.Scope);
		Event->SetStringField(TEXT("fire"),Fire);
		Event->SetNumberField(TEXT("due"),Tick+Warning);
		Event->SetNumberField(TEXT("revision"),Int(S,TEXT("revision")));
		Event->SetStringField(TEXT("occurrence"),Occurrence);
		if (const FString Child = Str(*Context,TEXT("child")); !Child.IsEmpty()) Event->SetStringField(TEXT("child"),Child);
		if (W.HasField(TEXT("children"))) Event->SetField(TEXT("children"),W.TryGetField(TEXT("children")));
		if (D->HasField(TEXT("marker"))) Event->SetStringField(TEXT("marker"),Str(*D,TEXT("marker")));
		if (Chain) Event->SetNumberField(TEXT("chain"),Chain);
		TGuardValue<int64> Clock(C.Now,Tick);
		C.EmitOwned(TEXT("encounter_scheduled"),Event);
		if (!C.Error.IsEmpty()) return false;
	}
	if (!HasCrossing(S)) S.RemoveField(TEXT("saved"));
	return true;
}

bool Count(FContext& C, const FString& Source, const FRow& O, int64 Chain)
{
	// What waited behind a cooldown came before this. The order stays the same however long a frame was.
	if (CrossingAt(*Find(*C.Root,TEXT("sources"),Source)) <= C.Now && !Drain(C,Source)) return false;
	const auto& Known = *Find(*C.Root,TEXT("sources"),Source);
	const auto& D = DefinitionOf(Known);
	const auto* Armed = Obj(Known,TEXT("armed"));
	// Progress during a cooldown is lost unless the source says otherwise.
	if ((C.Now < Int(Known,TEXT("next")) && Str(D,TEXT("during_cooldown")) != TEXT("count")) ||
		Int(Known,TEXT("fires")) >= Positive(D,TEXT("max_fires"),MAX_int32) || (Armed && !Armed->HasField(Str(O,TEXT("child"))))) return true;
	const int64 Amount = Int(O,TEXT("amount"),1), Progress = Int(Known,TEXT("progress"));
	if (Progress > MAX_int32-Amount) return C.Fail(TEXT("progress_overflow"));
	if (C.Now > MaxTick - FMath::Max(Int(D,TEXT("cooldown")),Int(D,TEXT("warning")))) return C.Fail(TEXT("clock_overflow"));
	const int64 Threshold = Positive(D,TEXT("threshold"),1);
	auto& S = Edit(C,TEXT("sources"),Source);
	S.SetNumberField(TEXT("progress"),Progress+Amount);
	if (const int64 Crossings = (Progress+Amount)/Threshold - Progress/Threshold; Crossings > 0)
	{
		auto Saved = Arr(S,TEXT("saved"));
		// Bounded, because a source is one row. The last cause stands for those that do not fit any more.
		if (Saved.Num() < 32 || (Saved.Num() < 256 && Json(O).Len() <= 512))
		{
			auto Row = MakeShared<FRow>();
			Row->SetObjectField(TEXT("context"),Clone(O));
			Row->SetNumberField(TEXT("at"),C.Now);
			if (Crossings > 1) Row->SetNumberField(TEXT("count"),Crossings);
			if (Chain) Row->SetNumberField(TEXT("chain"),Chain);
			Saved.Add(MakeShared<FJsonValueObject>(Row));
		}
		else
		{
			auto Last = MakeShared<FRow>(*AsRow(Saved.Last()));
			Last->SetNumberField(TEXT("count"),Int(*Last,TEXT("count"),1)+Crossings);
			Saved.Last() = MakeShared<FJsonValueObject>(Last);
		}
		S.SetArrayField(TEXT("saved"),Saved);
	}
	return Drain(C,Source);
}

static FString IntentOf(const FRow& A)
{
	auto Intent = Clone(A);
	for (const TCHAR* K : {TEXT("do"),TEXT("when"),TEXT("session")}) Intent->RemoveField(K);
	return FMD5::HashAnsiString(*SortedJson(*Intent));
}
FString NoteIntent(const FRow& A) { return IntentOf(A); }
bool SameIntent(const FString& Noted, const FRow& A)
{
	// An earlier release kept the whole input.
	return (Noted.StartsWith(TEXT("{")) ? IntentOf(*Parse(Noted)) : Noted) == IntentOf(A);
}

static bool Trigger(FContext& C, const FRow& A)
{
	const FString Source = Str(A,TEXT("source")), Occurrence = Str(A,TEXT("occurrence")), Key = Source + TEXT("/") + Occurrence;
	const auto* S = Find(*C.Root,TEXT("sources"),Source);
	const int64 Amount = Int(A,TEXT("amount"),A.HasField(TEXT("amount")) ? -1 : 1);
	if (!S || !Id(Occurrence)) return C.Fail(TEXT("invalid_occurrence"));
	if (!Current(C,*S,A)) return false;
	if (S->HasField(TEXT("cursor")) || Occurrence.StartsWith(TEXT("ledger_")) || Occurrence.StartsWith(TEXT("timer_")) || Occurrence.StartsWith(TEXT("region_"))) return C.Fail(TEXT("event_required"));
	const auto* Prior = Find(*C.Root,TEXT("decisions"),Key);
	// An earlier release kept the decisions inside the source.
	if (const auto* Old = Prior ? nullptr : Obj(*S,TEXT("decisions"))) Prior = Obj(*Old,Occurrence);
	if (Prior)
	{
		if (!SameIntent(Str(*Prior,TEXT("intent")),A)) return C.Fail(TEXT("occurrence_conflict"));
		for (const TCHAR* K : {TEXT("attempts"),TEXT("fires"),TEXT("progress")}) C.Output->SetNumberField(K,Int(*Prior,K));
		return true;
	}
	if (!OpenAt(*S,C.Now) || Bool(*S,TEXT("resting"))) return C.Fail(TEXT("source_closed"));
	if (Amount < 0 || Amount > MAX_int32) return C.Fail(TEXT("bad_progress"));
	if (!OptionalIds(A,{TEXT("child")}) || !OptionalFields(A,EJson::Object,{TEXT("payload")}) || (A.HasField(TEXT("payload")) && Json(*Obj(A,TEXT("payload"))).Len() > 4096)) return C.Fail(TEXT("invalid_payload"));
	auto Context = Clone(A);
	for (const TCHAR* K : {TEXT("do"),TEXT("when")}) Context->RemoveField(K);
	if (!Count(C,Source,*Context,0)) return false;
	const auto& After = *Find(*C.Root,TEXT("sources"),Source);
	auto& Row = Edit(C,TEXT("decisions"),Key);
	Row.SetStringField(TEXT("intent"),NoteIntent(A));
	Row.SetNumberField(TEXT("at"),C.Now);
	for (const TCHAR* K : {TEXT("attempts"),TEXT("fires"),TEXT("progress")})
	{
		Row.SetNumberField(K,Int(After,K));
		C.Output->SetNumberField(K,Int(After,K));
	}
	return true;
}

bool Selects(const FRow& D, const FRow& Event)
{
	if (Str(Event,TEXT("event")) != Str(D,TEXT("event"))) return false;
	const auto* Filter = Obj(D,TEXT("filter"));
	if (!Filter) return true;
	for (const auto& Pair : Filter->Values)
	{
		const auto Value = Event.TryGetField(Pair.Key);
		if (!Value) return false;
		// A list means any of its values.
		if (Pair.Value->Type != EJson::Array) { if (!Same(*Value,*Pair.Value)) return false; }
		else if (!Pair.Value->AsArray().ContainsByPredicate([&](const FValue& V){ return Same(*V,*Value); }) && !Same(*Value,*Pair.Value)) return false;
	}
	return true;
}

// The fields of the event itself. What it carries from an earlier cause would grow with every round.
static TSharedRef<FRow> Flat(const FRow& Event)
{
	auto Out = MakeShared<FRow>();
	for (const FString& Key : SortedKeys(Event))
	{
		const auto& V = Event.Values.FindChecked(*Key);
		if (Out->Values.Num() >= 32) break;
		if (V->Type == EJson::Number || V->Type == EJson::Boolean || (V->Type == EJson::String && V->AsString().Len() <= 256)) Out->SetField(Key,V);
		else if (V->Type == EJson::Array && V->AsArray().Num() <= 32 && !V->AsArray().ContainsByPredicate([](const FValue& E){ return E->Type != EJson::String && E->Type != EJson::Number; })) Out->SetField(Key,V);
	}
	return Out;
}

bool ReadLedger(FContext& C, const FString& Source, int32 Limit, FPage& Out)
{
	const auto* Rules = Obj(*C.Root,TEXT("rules"));
	const auto* History = Rules ? Obj(*Rules,TEXT("history")) : nullptr;
	const int64 Latest = Rules ? Int(*Rules,TEXT("seq")) : 0, Trimmed = Rules ? Int(*Rules,TEXT("trimmed")) : 0;
	const auto D = Clone(DefinitionOf(*Find(*C.Root,TEXT("sources"),Source)));
	const FString Session = Str(*Find(*C.Root,TEXT("sources"),Source),TEXT("session"));
	int64 Cursor = FMath::Min(Latest,Int(*Find(*C.Root,TEXT("sources"),Source),TEXT("cursor")));
	// Events that are gone cannot be counted any more. The reader says so once and goes on behind them.
	int64 From = 0, To = 0;
	const TCHAR* Lost = TEXT("history_unavailable");
	auto Miss = [&](int64 First, int64 Last)
	{
		if (First > Last) return;
		if (!From) From = First;
		To = Last;
		Out.Missed += int32(FMath::Min<int64>(MAX_int32-Out.Missed,Last-First+1));
	};
	if (!IsReading(*C.Root,Source))
	{
		// An operator has removed this reader because it held the scope back. It starts again at the present.
		Lost = TEXT("reader_dropped");
		Miss(Cursor+1,Latest);
		Cursor = Latest;
	}
	else if (Cursor < Trimmed) { Miss(Cursor+1,Trimmed); Cursor = Trimmed; }
	const int64 End = FMath::Min(Cursor+Limit,Latest);
	TArray<TPair<int64,FString>> Aside;
	for (int64 I=Cursor+1; I<=End; ++I)
	{
		const auto* Event = History ? Obj(*History,LexToString(I)) : nullptr;
		if (Event && Selects(*D,*Event) && C.Events.Num() >= 200) break;
		Cursor = I;
		if (!Event) { Miss(I,I); continue; }
		if (!Selects(*D,*Event)) continue;
		const int64 At = FMath::Min(C.Now,Int(*Event,TEXT("at"),C.Now)), Amount = Int(*Event,TEXT("amount"),Event->HasField(TEXT("amount")) ? -1 : 1);
		if (!OpenAt(*Find(*C.Root,TEXT("sources"),Source),At)) continue;
		// Sources that start each other without anything in between would never come to rest.
		if (Int(*Event,TEXT("chain")) >= MaxChain) { Aside.Add({I,TEXT("chain_limit")}); continue; }
		if (Amount < 0 || Amount > MAX_int32) { Aside.Add({I,TEXT("bad_progress")}); continue; }
		FRow Input;
		Input.SetStringField(TEXT("source"),Source);
		Input.SetStringField(TEXT("occurrence"),TEXT("ledger_") + LexToString(I));
		if (!Session.IsEmpty()) Input.SetStringField(TEXT("session"),Session);
		Input.SetStringField(TEXT("child"),Str(*Event,TEXT("child")));
		Input.SetNumberField(TEXT("amount"),Amount);
		Input.SetObjectField(TEXT("payload"),Flat(*Event));
		TGuardValue<int64> Clock(C.Now,At);
		if (Count(C,Source,Input,Int(*Event,TEXT("chain"))+1)) { ++Out.Matched; continue; }
		// The counting checks everything before it writes, so a refused event has left nothing behind.
		if (IsNotNow(C.Error,false)) return false;
		Aside.Add({I,C.Error});
		C.Error.Reset();
	}
	auto& S = Edit(C,TEXT("sources"),Source);
	Position(C,S,Source,Cursor);
	if (Aside.Num())
	{
		Out.Skipped = Aside.Num();
		auto& Skipped = Ensure(S,TEXT("skipped"));
		Skipped.SetNumberField(TEXT("count"),Int(Skipped,TEXT("count"))+Aside.Num());
		auto Last = Arr(Skipped,TEXT("last"));
		for (const auto& Pair : Aside)
		{
			auto Row = MakeShared<FRow>();
			Row->SetNumberField(TEXT("seq"),Pair.Key);
			Row->SetStringField(TEXT("reason"),Pair.Value);
			Last.Add(MakeShared<FJsonValueObject>(Row));
		}
		if (Last.Num() > 8) Last.RemoveAt(0,Last.Num()-8);
		Skipped.SetArrayField(TEXT("last"),Last);
	}
	if (Out.Missed)
	{
		S.SetNumberField(TEXT("missed"),Int(S,TEXT("missed"))+Out.Missed);
		auto Gap = MakeShared<FRow>();
		Gap->SetStringField(TEXT("source"),Source);
		Gap->SetStringField(TEXT("scope"),C.Scope);
		Gap->SetNumberField(TEXT("from"),From);
		Gap->SetNumberField(TEXT("to"),To);
		Gap->SetNumberField(TEXT("count"),Out.Missed);
		Gap->SetStringField(TEXT("reason"),Lost);
		C.EmitOwned(TEXT("encounter_gap"),Gap);
	}
	Out.Through = Cursor;
	Out.bMore = Cursor < Latest;
	return true;
}

static bool Poll(FContext& C, const FRow& A)
{
	const FString Source = Str(A,TEXT("source"));
	const auto* S = Find(*C.Root,TEXT("sources"),Source);
	const int64 Limit = Positive(A,TEXT("limit"),32,128);
	if (!HostOnly(C)) return false;
	if (!S) return C.Fail(TEXT("unknown_source"));
	// A source without its provider still counts. Otherwise it would hold the history of the whole world.
	if (!SameSession(C,*S,A)) return false;
	if (!Is(*S,TEXT("open")) || !S->HasField(TEXT("cursor"))) return C.Fail(TEXT("source_closed"));
	if (!Limit) return C.Fail(TEXT("invalid_limit"));
	FPage Page;
	if (!ReadLedger(C,Source,int32(Limit),Page)) return false;
	if (HasCrossing(*Find(*C.Root,TEXT("sources"),Source)) && !Drain(C,Source)) return false;
	const auto& After = *Find(*C.Root,TEXT("sources"),Source);
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("through"),Page.Through);
	C.Output->SetNumberField(TEXT("matched"),Page.Matched);
	C.Output->SetNumberField(TEXT("skipped"),Page.Skipped);
	C.Output->SetNumberField(TEXT("missed"),Page.Missed);
	for (const TCHAR* K : {TEXT("attempts"),TEXT("fires"),TEXT("progress")}) C.Output->SetNumberField(K,Int(After,K));
	C.Output->SetBoolField(TEXT("more"),Page.bMore);
	return true;
}

bool RunTimer(FContext& C, const FString& Source, int32 Limit, FTimer& Out, bool bEnding)
{
	for (;;)
	{
		const auto& S = *Find(*C.Root,TEXT("sources"),Source);
		const auto& D = DefinitionOf(S);
		const int64 Due = Int(S,TEXT("timer"),MAX_int64), End = Int(S,TEXT("stop_at"),MAX_int64), Gap = Int(D,TEXT("interval"));
		// The stop owns its own tick. Everything before it has still happened, however long this frame was.
		if (!Is(S,TEXT("open")) || (!bEnding && (Resting(S) || Bool(S,TEXT("reconciling")))) || Due > C.Now || Due >= End || !Ticks(S)) return true;
		if (Out.Done >= Limit || C.Events.Num() >= 200) { Out.bMore = true; return true; }
		if (Gap < 1) return C.Fail(TEXT("invalid_timing"));
		const FString Missed = Str(D,TEXT("missed"),TEXT("all"));
		const int64 Behind = (FMath::Min(C.Now,End-1)-Due)/Gap, Take = Missed == TEXT("all") ? 1 : Behind+1;
		const int64 Logical = Due+(Take-1)*Gap, Ordinal = Int(S,TEXT("boundary"))+Take, Each = Int(D,TEXT("timer_amount"),1);
		if (Logical > MaxTick-Gap) return C.Fail(TEXT("clock_overflow"));
		if (Out.Oldest < 0) Out.Oldest = Due;
		FRow Input;
		Input.SetStringField(TEXT("source"),Source);
		if (S.HasField(TEXT("session"))) Input.SetStringField(TEXT("session"),Str(S,TEXT("session")));
		Input.SetStringField(TEXT("occurrence"),TEXT("timer_") + LexToString(Ordinal));
		Input.SetStringField(TEXT("child"),Str(D,TEXT("timer_child")));
		Input.SetNumberField(TEXT("logical_at"),Logical);
		Input.SetNumberField(TEXT("amount"),Missed == TEXT("coalesce") ? FMath::Min<int64>(MAX_int32,Each*Take) : Each);
		{
			auto& Row = Edit(C,TEXT("sources"),Source);
			Row.SetNumberField(TEXT("boundary"),Ordinal);
			Row.SetNumberField(TEXT("timer"),Logical+Gap);
		}
		TGuardValue<int64> Clock(C.Now,Logical);
		// A tick that cannot count any more is over. The next one is not to blame.
		if (!Count(C,Source,Input,0))
		{
			if (C.Error != TEXT("progress_overflow")) return false;
			C.Error.Reset();
		}
		++Out.Done;
	}
}

static bool Advance(FContext& C, const FRow& A)
{
	const FString Source = Str(A,TEXT("source"));
	const int64 Limit = Positive(A,TEXT("limit"),16,64);
	const auto* Known = Find(*C.Root,TEXT("sources"),Source);
	if (!HostOnly(C)) return false;
	if (!Known || !Limit) return C.Fail(TEXT("invalid_source"));
	if (!Current(C,*Known,A)) return false;
	if (!Is(*Known,TEXT("open")) || Int(*Known,TEXT("revision")) != Int(A,TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	if (!Recover(C,Source)) return false;
	FTimer Timer;
	if (!RunTimer(C,Source,int32(Limit),Timer)) return false;
	if (HasCrossing(*Find(*C.Root,TEXT("sources"),Source)) && !Drain(C,Source)) return false;
	bool bMore = Timer.bMore || CrossingAt(*Find(*C.Root,TEXT("sources"),Source)) <= C.Now;
	if (!bMore && C.Now >= Int(*Find(*C.Root,TEXT("sources"),Source),TEXT("stop_at"),MAX_int64) && !Conclude(C,Source,100,true,bMore)) return false;
	const auto& S = *Find(*C.Root,TEXT("sources"),Source);
	const bool bOpen = OpenAt(S,C.Now);
	C.Output = MakeShared<FRow>();
	C.Output->SetStringField(TEXT("state"),Str(S,TEXT("state")));
	C.Output->SetNumberField(TEXT("count"),Timer.Done);
	C.Output->SetNumberField(TEXT("overdue"),Timer.Oldest < 0 ? 0 : C.Now-Timer.Oldest);
	C.Output->SetNumberField(TEXT("fires"),Int(S,TEXT("fires")));
	C.Output->SetNumberField(TEXT("attempts"),Int(S,TEXT("attempts")));
	C.Output->SetNumberField(TEXT("next"),bOpen && Ticks(S) ? Int(S,TEXT("timer"),-1) : -1);
	C.Output->SetBoolField(TEXT("more"),bMore);
	return true;
}

// Who stands inside, with the number of the arrival and the time of the last look. An earlier release kept the number alone.
static int64 LastLook(const FRow& Inside, const FString& Who)
{
	const auto* Row = Obj(Inside,Who);
	return Row ? Int(*Row,TEXT("at")) : 0;
}

// Distances come from the host. Two radii make one arrival out of a player who stands on the border.
static bool Observe(FContext& C, const FRow& A)
{
	const FString Source = Str(A,TEXT("source")), Who = Str(A,TEXT("participant"));
	const auto* S = Find(*C.Root,TEXT("sources"),Source);
	const double Distance = Num(A,TEXT("distance"),-1);
	if (!HostOnly(C)) return false;
	const auto* Region = S ? Obj(DefinitionOf(*S),TEXT("region")) : nullptr;
	if (!Region || !Id(Who) || Distance < 0 || !OptionalIds(A,{TEXT("child")})) return C.Fail(TEXT("invalid_region"));
	if (!Current(C,*S,A)) return false;
	if (!OpenAt(*S,C.Now) || Bool(*S,TEXT("resting"))) return C.Fail(TEXT("source_closed"));
	const auto* Inside = Obj(*S,TEXT("inside"));
	// Somebody who has died or left the game is never seen outside. With "forget" a long silence means the same.
	const int64 Forget = Int(*Region,TEXT("forget")), Silence = Forget ? Forget : 60000;
	const bool bWas = Inside && Inside->HasField(Who) && (!Forget || C.Now-LastLook(*Inside,Who) < Forget);
	const bool bIs = bWas ? Distance < Num(*Region,TEXT("leave")) : Distance <= Num(*Region,TEXT("enter"));
	if (bWas && bIs)
	{
		if (C.Now-LastLook(*Inside,Who) >= Silence/4)
		{
			auto& Seen = Ensure(Edit(C,TEXT("sources"),Source),TEXT("inside"));
			auto Row = MakeShared<FRow>();
			Row->SetNumberField(TEXT("arrival"),Obj(Seen,Who) ? Int(*Obj(Seen,Who),TEXT("arrival")) : Int(Seen,Who));
			Row->SetNumberField(TEXT("at"),C.Now);
			Seen.SetObjectField(Who,Row);
		}
	}
	else if (bWas != bIs || (Inside && Inside->HasField(Who)))
	{
		auto& Row = Edit(C,TEXT("sources"),Source);
		auto& Now = Ensure(Row,TEXT("inside"));
		Now.RemoveField(Who);
		if (bIs)
		{
			// Those who were not seen for a while make room.
			if (Now.Values.Num() >= 128) for (const FString& Other : SortedKeys(Now)) if (C.Now-LastLook(Now,Other) >= Silence) Now.RemoveField(Other);
			if (Now.Values.Num() >= 128) return C.Fail(TEXT("region_full"));
			const int64 Arrival = Int(Row,TEXT("arrivals"))+1;
			Row.SetNumberField(TEXT("arrivals"),Arrival);
			auto& Mine = Ensure(Now,Who);
			Mine.SetNumberField(TEXT("arrival"),Arrival);
			Mine.SetNumberField(TEXT("at"),C.Now);
			FRow Input;
			Input.SetStringField(TEXT("source"),Source);
			Input.SetStringField(TEXT("occurrence"),TEXT("region_") + LexToString(Arrival));
			if (Row.HasField(TEXT("session"))) Input.SetStringField(TEXT("session"),Str(Row,TEXT("session")));
			Input.SetStringField(TEXT("child"),Str(A,TEXT("child")));
			Ensure(Input,TEXT("payload")).SetStringField(TEXT("participant"),Who);
			if (!Count(C,Source,Input,0)) return false;
		}
	}
	const auto& After = *Find(*C.Root,TEXT("sources"),Source);
	C.Output->SetBoolField(TEXT("value"),bIs);
	C.Output->SetBoolField(TEXT("changed"),bWas != bIs);
	C.Output->SetNumberField(TEXT("fires"),Int(After,TEXT("fires")));
	return true;
}

bool RunSteps(FContext& C, const TArray<FValue>& Steps, const FRow& Names, const FString& Occurrence, const FString& Issuer)
{
	TGuardValue<FString> Who(C.Issuer,Issuer);
	TGuardValue<FString> Request(C.Request,Occurrence);
	// The author of the source has written them, whoever has caused this.
	TGuardValue<bool> Rights(C.bResolvedIntent,false);
	TGuardValue<const TArray<FString>*> Questions(C.VisibleQuestions,nullptr);
	TGuardValue<uint32> Draws(C.Slot,2166136261u);
	FValue Bound = MakeShared<FJsonValueArray>(Steps);
	// "@event.name" is that value with its own type, as in the plans of triggers.
	if (!FillNames(C,Bound,[&](const FString& Name, FValue& Out)
	{
		if (!Name.StartsWith(TEXT("event."),ESearchCase::CaseSensitive)) return true;
		Out = Names.TryGetField(Name.Mid(6));
		return Out.IsValid() || C.Fail(TEXT("missing_event_field"));
	})) return false;
	FRow Plan;
	Plan.SetField(TEXT("do"),Bound);
	return C.Run(TEXT("rule_plan"),Plan);
}

// A fire whose children have actions runs by itself when its warning is over. The others wait for the host.
static TArray<TPair<FString,TArray<FValue>>> ActionsOf(const FRow& S, const FRow& Warning)
{
	TArray<TPair<FString,TArray<FValue>>> Out;
	const auto* Actions = Obj(DefinitionOf(S),TEXT("actions"));
	if (!Actions) return Out;
	TArray<FString> Children;
	for (const auto& V : Arr(Warning,TEXT("children"))) Children.Add(V->AsString());
	if (Children.IsEmpty()) Children.Add(Obj(Warning,TEXT("context")) ? Str(*Obj(Warning,TEXT("context")),TEXT("child")) : FString());
	for (const FString& Child : Children)
	{
		const FString Name = Actions->HasField(Child) ? Child : FString(TEXT("any"));
		if (Actions->HasField(Name)) Out.Add({Child,Arr(*Actions,Name)});
	}
	return Out;
}
bool RunsItself(const FRow& S, const FRow& Warning) { return DefinitionOf(S).HasField(TEXT("fill")) || !ActionsOf(S,Warning).IsEmpty(); }

bool RunFire(FContext& C, const FString& Source, const FString& Fire, bool bAlone)
{
	const auto S = Clone(*Find(*C.Root,TEXT("sources"),Source));
	const auto* Warnings = Obj(*S,TEXT("warnings"));
	const auto* W = Warnings ? Obj(*Warnings,Fire) : nullptr;
	if (!W) return C.Fail(TEXT("not_due"));
	const auto* Context = Obj(*W,TEXT("context"));
	auto Names = MakeShared<FRow>();
	if (const auto* Payload = Context ? Obj(*Context,TEXT("payload")) : nullptr) for (const auto& Pair : Payload->Values) Names->SetField(Pair.Key,Pair.Value);
	if (Context) for (const TCHAR* K : {TEXT("occurrence"),TEXT("amount")}) if (Context->HasField(K)) Names->SetField(K,Context->TryGetField(K));
	Names->SetStringField(TEXT("source"),Source);
	Names->SetStringField(TEXT("fire"),Fire);
	Names->SetNumberField(TEXT("due"),Int(*W,TEXT("due")));
	// Nobody in particular causes a fire. Whoever settles it, the plan runs as the author of the source.
	const FString Author = Str(*S,TEXT("author"),C.Issuer);
	// A source that runs again counts its fires from one. The run keeps their luck apart.
	const int64 Run = Int(*W,TEXT("run"),Int(*S,TEXT("run")));
	const FString Occurrence = FString::Printf(TEXT("director|%s|%lld|%s|"),*Source,Run,*Fire);
	Names->SetStringField(TEXT("life"),W->HasField(TEXT("run")) ? Fire : FString::Printf(TEXT("run_%lld_%s"),Run,*Fire));
	const int32 First = C.Events.Num();
	const auto Works = ActionsOf(*S,*W);
	// Children without actions are the business of the host. The fire waits for it with them.
	TArray<FValue> Ran, Left;
	for (const auto& V : Arr(*W,TEXT("children"))) (Works.ContainsByPredicate([&](const auto& Work){ return Work.Key == V->AsString(); }) ? Ran : Left).Add(V);
	FString Refusal;
	if (C.Attempt([&]
	{
		int32 Index = 0;
		if (DefinitionOf(*S).HasField(TEXT("fill")) && !FillSource(C,Source)) return false;
		for (const auto& Work : Works)
		{
			Names->SetStringField(TEXT("child"),Work.Key);
			if (!RunSteps(C,Work.Value,*Names,Occurrence + LexToString(Index++),Author)) return false;
		}
		const int64 Chain = Int(*W,TEXT("chain"));
		auto Event = MakeShared<FRow>();
		Event->SetStringField(TEXT("source"),Source);
		Event->SetStringField(TEXT("scope"),C.Scope);
		Event->SetStringField(TEXT("fire"),Fire);
		Event->SetStringField(TEXT("occurrence"),Str(*Names,TEXT("occurrence")));
		if (Ran.Num()) Event->SetArrayField(TEXT("children"),Ran);
		else if (Context && !Str(*Context,TEXT("child")).IsEmpty()) Event->SetStringField(TEXT("child"),Str(*Context,TEXT("child")));
		C.EmitOwned(TEXT("encounter_fired"),Event);
		// What follows in the same breath belongs to the same cause. Later answers of players start a new one.
		if (Chain) for (int32 I=First; I<C.Events.Num(); ++I) if (!C.Events[I]->AsObject()->HasField(TEXT("chain"))) C.Events[I]->AsObject()->SetNumberField(TEXT("chain"),Chain);
		if (!Find(*C.Root,TEXT("sources"),Source)) return C.Error.IsEmpty();
		auto& Fires = Ensure(Edit(C,TEXT("sources"),Source),TEXT("warnings"));
		if (Left.IsEmpty()) Fires.RemoveField(Fire);
		else if (Fires.HasField(Fire))
		{
			auto& Rest = Ensure(Fires,Fire);
			Rest.SetArrayField(TEXT("children"),Left);
			for (const TCHAR* K : {TEXT("tries"),TEXT("reason"),TEXT("retry_at"),TEXT("held")}) Rest.RemoveField(K);
		}
		return C.Error.IsEmpty();
	},Refusal)) return true;
	// Behind other work it comes first in the next transaction. If it does not fit there either, it is its own fault.
	if (IsNotNow(Refusal,bAlone)) return C.Fail(Refusal);
	auto& Row = Ensure(Ensure(Edit(C,TEXT("sources"),Source),TEXT("warnings")),Fire);
	const int64 Tries = Int(Row,TEXT("tries"))+1;
	Row.SetNumberField(TEXT("tries"),Tries);
	Row.SetStringField(TEXT("reason"),Refusal);
	// After a dozen attempts only the host can still help.
	if (Tries < MaxTries) Row.SetNumberField(TEXT("retry_at"),Later(C.Now,Tries));
	else { Row.RemoveField(TEXT("retry_at")); Row.SetBoolField(TEXT("held"),true); }
	if (Tries > 1 && Tries < MaxTries) return true;
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("source"),Source);
	Event->SetStringField(TEXT("fire"),Fire);
	Event->SetStringField(TEXT("reason"),Refusal);
	Event->SetNumberField(TEXT("tries"),Tries);
	C.EmitOwned(TEXT("encounter_stuck"),Event);
	return C.Error.IsEmpty();
}

// The host runs a warning now, or writes it off.
static bool ResolveFire(FContext& C, const FRow& A)
{
	const FString Source = Str(A,TEXT("source")), Fire = Str(A,TEXT("fire"));
	const auto* S = Find(*C.Root,TEXT("sources"),Source);
	if (!HostOnly(C)) return false;
	const auto* Warnings = S ? Obj(*S,TEXT("warnings")) : nullptr;
	const auto* W = Warnings ? Obj(*Warnings,Fire) : nullptr;
	if (!W) return C.Fail(TEXT("not_due"));
	// A closed source has no host any more. What it still owes belongs to whoever is there.
	if (!Is(*S,TEXT("closed")) && !SameSession(C,*S,A)) return false;
	const bool bForfeit = Bool(A,TEXT("forfeit"));
	if (!bForfeit && (C.Now < Int(*W,TEXT("due")) || !RunsItself(*S,*W))) return C.Fail(TEXT("not_due"));
	if (bForfeit)
	{
		auto& Row = Edit(C,TEXT("sources"),Source);
		Ensure(Row,TEXT("warnings")).RemoveField(Fire);
		Row.RemoveField(TEXT("waits"));
	}
	else if (!RunFire(C,Source,Fire,true)) return false;
	const auto* After = Find(*C.Root,TEXT("sources"),Source);
	const auto* Fires = After ? Obj(*After,TEXT("warnings")) : nullptr;
	const auto* Refused = Fires ? Obj(*Fires,Fire) : nullptr;
	if (Refused && !Refused->HasField(TEXT("tries"))) Refused = nullptr;
	C.Output = MakeShared<FRow>();
	C.Output->SetBoolField(TEXT("value"),!Refused);
	if (Refused) C.Output->SetStringField(TEXT("reason"),Str(*Refused,TEXT("reason")));
	return true;
}

static bool SetIntensity(FContext& C, const FRow& A)
{
	const FString Key = Str(A,TEXT("source"));
	const auto* Known = Find(*C.Root,TEXT("sources"),Key);
	if (!HostOnly(C)) return false;
	if (!Known || Int(A,TEXT("intensity"),-1) < 0 || Int(A,TEXT("intensity")) > 1000000) return C.Fail(TEXT("bad_source"));
	if (!Current(C,*Known,A)) return false;
	if (!Is(*Known,TEXT("open")) || Int(*Known,TEXT("revision")) != Int(A,TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	auto& S = Edit(C,TEXT("sources"),Key);
	S.SetNumberField(TEXT("intensity"),Int(A,TEXT("intensity")));
	S.SetNumberField(TEXT("revision"),Int(S,TEXT("revision"))+1);
	Answer(C,Key);
	return true;
}

// Somebody has joined or left. The host has looked at its plans and goes on with the people of now.
static bool SetRoster(FContext& C, const FRow& A)
{
	const FString Key = Str(A,TEXT("source"));
	const auto* Known = Find(*C.Root,TEXT("sources"),Key);
	if (!HostOnly(C)) return false;
	const FString Party = Known ? Str(DefinitionOf(*Known),TEXT("roster_of")) : FString();
	if (Party.IsEmpty()) return C.Fail(TEXT("bad_source"));
	if (!Current(C,*Known,A)) return false;
	if (!Is(*Known,TEXT("open")) || Int(*Known,TEXT("revision")) != Int(A,TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	const int64 Roster = RosterOf(C,Party);
	if (!Roster || Int(A,TEXT("roster"),Roster) != Roster) return Refuse(C,TEXT("stale_roster"),Party);
	auto& S = Edit(C,TEXT("sources"),Key);
	S.SetNumberField(TEXT("roster"),Roster);
	S.SetNumberField(TEXT("revision"),Int(S,TEXT("revision"))+1);
	Answer(C,Key);
	return true;
}

// Close admission first, then cancel what has not reached the world. Survivors stay until somebody ends or takes them.
bool Shut(FContext& C, const FString& Source, bool bExpireLive, int32 Limit, bool& bMore, int32* Ended)
{
	{
		auto& S = Edit(C,TEXT("sources"),Source);
		if (Is(S,TEXT("open")))
		{
			S.SetStringField(TEXT("state"),TEXT("draining"));
			S.SetNumberField(TEXT("ending"),C.Now);
			S.SetNumberField(TEXT("revision"),Int(S,TEXT("revision"))+1);
			// A fire that was refused is owed like a reward. The others were only announced and never come.
			auto Owed = MakeShared<FRow>();
			int64 Dropped = 0;
			if (const auto* Waiting = Obj(S,TEXT("warnings")))
				for (const auto& Pair : Waiting->Values)
					if (const auto* W = AsRow(Pair.Value); !bExpireLive && W && W->HasField(TEXT("tries"))) Owed->SetObjectField(Pair.Key,Clone(*W));
					else ++Dropped;
			for (const TCHAR* K : {TEXT("warnings"),TEXT("saved"),TEXT("timer"),TEXT("inside"),TEXT("bag"),TEXT("waits")}) S.RemoveField(K);
			if (Owed->Values.Num()) S.SetObjectField(TEXT("warnings"),Owed);
			if (Dropped) S.SetNumberField(TEXT("dropped"),Dropped);
			if (S.HasField(TEXT("cursor"))) Ensure(C.State(TEXT("rules")),TEXT("readers")).RemoveField(TEXT("director/")+Source);
		}
		if (bExpireLive) S.SetBoolField(TEXT("expired"),true);
	}
	const bool bExpired = Bool(*Find(*C.Root,TEXT("sources"),Source),TEXT("expired"));
	TArray<FString> Ending;
	for (const auto& Pair : Bank(*C.Root,TEXT("entries")).Values)
	{
		const auto* E = AsRow(Pair.Value);
		if (E && Says(*E,TEXTVIEW("source"),Source) && (Is(*E,TEXT("pending")) || Is(*E,TEXT("away")) || (bExpired && Is(*E,TEXT("live"))))) Ending.Add(FString(*Pair.Key));
	}
	Ending.Sort([](const FString& L, const FString& R){ return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	for (int32 I=0; I<Ending.Num(); ++I)
	{
		if (I >= Limit || C.Events.Num() >= 250) { bMore = true; return true; }
		if (Find(*C.Root,TEXT("entries"),Ending[I]) && !Finish(C,Ending[I],bExpired ? TEXT("expired") : TEXT("cancelled"),TEXT("source_stopped"))) return false;
		if (Ended) ++*Ended;
	}
	SettleSource(C,Source);
	return C.Error.IsEmpty();
}

static bool Stop(FContext& C, const FRow& A)
{
	const FString Source = Str(A,TEXT("source"));
	const auto* S = Find(*C.Root,TEXT("sources"),Source);
	if (!HostOnly(C)) return false;
	if (!S) return C.Fail(TEXT("unknown_source"));
	// A source that has lost its provider can always be closed.
	if (!SameSession(C,*S,A)) return false;
	if (!Is(*S,TEXT("open")) || Int(*S,TEXT("revision")) != Int(A,TEXT("revision"))) return C.Fail(TEXT("stale_source"));
	// Whatever has happened until now came before this stop. If it needs more than one transaction, nothing new is
	// admitted any more and the tick finishes it.
	const auto Planned = S->TryGetField(TEXT("stop_at"));
	const int64 End = FMath::Min(Int(*S,TEXT("stop_at"),MAX_int64),C.Now+1);
	Edit(C,TEXT("sources"),Source).SetNumberField(TEXT("stop_at"),End);
	bool bMore = false;
	if (!Conclude(C,Source,100,true,bMore)) return false;
	if (!Is(*Find(*C.Root,TEXT("sources"),Source),TEXT("open")))
	{
		auto& Row = Edit(C,TEXT("sources"),Source);
		if (Planned) Row.SetField(TEXT("stop_at"),Planned);
		else Row.RemoveField(TEXT("stop_at"));
	}
	Answer(C,Source);
	C.Output->SetBoolField(TEXT("more"),bMore);
	return true;
}

static bool Restore(FContext& C, const FRow& A)
{
	const FString Source = Str(A,TEXT("source")), Session = Str(A,TEXT("session"));
	const auto* Known = Find(*C.Root,TEXT("sources"),Source);
	if (!HostOnly(C)) return false;
	if (!Known) return C.Fail(TEXT("unknown_source"));
	const auto* Past = Obj(*Known,TEXT("past_sessions"));
	const bool bClosed = Is(*Known,TEXT("closed"));
	// The host of now asks again. It has not lost anything, but by now it may have the provider that was missing.
	const bool bAgain = !bClosed && Session == Str(*Known,TEXT("session")) && !Bool(*Known,TEXT("resting"));
	if (!Id(Session) || (Past && Past->HasField(Session)) || (Session == Str(*Known,TEXT("session")) && !bAgain) || Str(A,TEXT("previous")) != Str(*Known,TEXT("session")) ||
		(!bClosed && Int(A,TEXT("revision")) != Int(*Known,TEXT("revision")) && !Bool(*Known,TEXT("expired"))) || (bClosed && !Bool(*Known,TEXT("expired")))) return C.Fail(TEXT("stale_session"));
	// The opening of the world has already ended a source that only lived in the last session.
	if (bClosed || (bAgain && !Bool(*Known,TEXT("suspended")))) { Answer(C,Source); return true; }
	if (!Audit(C)) return false;
	if (!bAgain)
	{
		auto& S = Edit(C,TEXT("sources"),Source);
		if (S.HasField(TEXT("session")))
		{
			auto& Retired = Ensure(S,TEXT("past_sessions"));
			Retired.SetNumberField(Str(S,TEXT("session")),C.Now);
			while (Retired.Values.Num() > 64)
			{
				FString Oldest;
				for (const FString& Name : SortedKeys(Retired)) if (Oldest.IsEmpty() || Int(Retired,Name) < Int(Retired,Oldest)) Oldest = Name;
				Retired.RemoveField(Oldest);
			}
		}
		S.SetStringField(TEXT("session"),Session);
		S.RemoveField(TEXT("audience"));
		S.RemoveField(TEXT("resting"));
		S.SetNumberField(TEXT("visibility"),Int(S,TEXT("visibility"))+1);
	}
	if (!bAgain) Uncertain(C,Source);
	bool bMore = false;
	if (!bAgain && Str(*Find(*C.Root,TEXT("sources"),Source),TEXT("lifetime")) == TEXT("transient"))
	{
		if (!Shut(C,Source,true,100,bMore)) return false;
		Answer(C,Source);
		C.Output->SetBoolField(TEXT("more"),bMore);
		return true;
	}
	const auto D = Clone(DefinitionOf(*Find(*C.Root,TEXT("sources"),Source)));
	// The host names the provider that it has. A native one that is registered names itself.
	const FString Provider = Str(A,TEXT("provider"),A.HasField(TEXT("version")) ? FString() : Str(*D,TEXT("provider")));
	const int64 Version = Int(A,TEXT("version"),FESGEncounterProvider::VersionOf(Provider));
	const bool bMissing = (D->HasField(TEXT("provider")) && (Str(*D,TEXT("provider")) != Provider || Int(*D,TEXT("version")) != Version)) ||
		(D->HasField(TEXT("catalog")) && Int(*D,TEXT("catalog")) != Int(A,TEXT("catalog")));
	if (bAgain && bMissing) { Answer(C,Source); return true; }
	{
		auto& S = Edit(C,TEXT("sources"),Source);
		S.SetBoolField(TEXT("suspended"),bMissing);
		S.SetNumberField(TEXT("revision"),Int(S,TEXT("revision"))+1);
	}
	if (!bMissing)
	{
		if (!Recover(C,Source)) return false;
		if (const auto& S = *Find(*C.Root,TEXT("sources"),Source); Is(S,TEXT("open")) && !OpenAt(S,C.Now) && !Conclude(C,Source,100,true,bMore)) return false;
	}
	Answer(C,Source);
	C.Output->SetBoolField(TEXT("more"),bMore);
	return true;
}

static bool Ready(FContext& C, const FRow& A)
{
	const auto* S = Find(*C.Root,TEXT("sources"),Str(A,TEXT("source")));
	if (S && IsGuest(C) && Str(DefinitionOf(*S),TEXT("visible")) == TEXT("host")) return C.Fail(TEXT("private"));
	const auto* Warnings = S ? Obj(*S,TEXT("warnings")) : nullptr;
	const auto* Warning = Warnings ? Obj(*Warnings,Str(A,TEXT("fire"))) : nullptr;
	bool bReady = S && OpenAt(*S,C.Now) && !Resting(*S) && !Bool(*S,TEXT("reconciling"));
	// Without a fire: whether another attempt can count now. A source that has used its last one is done.
	if (bReady) bReady = A.HasField(TEXT("fire")) ? Warning && Int(*Warning,TEXT("due")) <= C.Now :
		Int(*S,TEXT("next")) <= C.Now && Int(*S,TEXT("fires")) < Positive(DefinitionOf(*S),TEXT("max_fires"),MAX_int32);
	C.Output->SetBoolField(TEXT("value"),bReady);
	return true;
}
}

void RegisterESGDirector()
{
	using namespace ESG::Director;
	RegisterEntries();
	RegisterGroups();
	RegisterPermits();
	RegisterState();
	RegisterUpkeep();
	RegisterProvider();
	RegisterFill();
	FESGContext::Register(TEXT("director"), TEXT("director_rename"), &ESG::Director::RenameDefinition, TEXT("host definition:id to:id > definition:id count:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_define"), &ESG::Director::Define, TEXT("host definition:id revision:int remove:bool? lifetime:durable|transient|rebuildable? provider:id? version:count? catalog:count? roster:count? roster_of:id? event:id? filter:object? threshold:count? chance:int? cooldown:int? during_cooldown:ignore|count? max_fires:count? attempts_per_pass:count? backlog:count? warning:int? marker:id? interval:count? first:int? timer_amount:count? timer_child:id? missed:all|skip|coalesce? duration:count? region:object? pool:object? draws:count? pool_mode:start|live? replacement:bool? actions:object? rewards:object? intensity:int? curve:array? seed:int? respawn:count? space:id? place:keep|release? keep:receipt|none? visible:all|host? fill:object? > revision:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_start"), &ESG::Director::Start, TEXT("host source:id session:id? base:id? replace:object? revision:int? lifetime:durable|transient|rebuildable? provider:id? version:count? catalog:count? roster:count? roster_of:id? event:id? filter:object? threshold:count? chance:int? cooldown:int? during_cooldown:ignore|count? max_fires:count? attempts_per_pass:count? backlog:count? warning:int? marker:id? interval:count? first:int? timer_amount:count? timer_child:id? missed:all|skip|coalesce? duration:count? region:object? pool:object? draws:count? pool_mode:start|live? replacement:bool? actions:object? rewards:object? intensity:int? curve:array? seed:int? respawn:count? space:id? place:keep|release? keep:receipt|none? visible:all|host? fill:object? > source:id state:id revision:int lifetime:id? session:id? roster:int? intensity:int? started:int? stop_at:int? timer:int? armed:object? attempts:int? fires:int? progress:int? next:int? suspended:bool? resting:bool? reconciling:bool? outstanding:int? expired:bool? visibility:int? closed_at:int? dropped:int?"));
	FESGContext::Register(TEXT("director"), TEXT("director_trigger"), &ESG::Director::Trigger, TEXT("source:id occurrence:id session:id? child:id? amount:int? payload:object? > attempts:int fires:int progress:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_poll"), &ESG::Director::Poll, TEXT("host source:id session:id? limit:count? > through:int matched:int skipped:int missed:int attempts:int fires:int progress:int more:bool"));
	FESGContext::Register(TEXT("director"), TEXT("director_advance"), &ESG::Director::Advance, TEXT("host source:id revision:int session:id? limit:count? > state:id count:int overdue:int fires:int attempts:int next:int more:bool"));
	FESGContext::Register(TEXT("director"), TEXT("director_observe"), &ESG::Director::Observe, TEXT("host source:id participant:id distance:number session:id? child:id? > value:bool changed:bool fires:int"));
	FESGContext::Register(TEXT("director"), TEXT("director_resolve"), &ESG::Director::ResolveFire, TEXT("host source:id fire:id session:id? forfeit:bool? > value:bool reason:text?"));
	FESGContext::Register(TEXT("director"), TEXT("director_ready"), &ESG::Director::Ready, TEXT("live source:id fire:id? > value:bool"));
	FESGContext::Register(TEXT("director"), TEXT("director_set_intensity"), &ESG::Director::SetIntensity, TEXT("host source:id revision:int intensity:int session:id? > source:id state:id revision:int lifetime:id? session:id? roster:int? intensity:int? started:int? stop_at:int? timer:int? armed:object? attempts:int? fires:int? progress:int? next:int? suspended:bool? resting:bool? reconciling:bool? outstanding:int? expired:bool? visibility:int? closed_at:int? dropped:int?"));
	FESGContext::Register(TEXT("director"), TEXT("director_set_roster"), &ESG::Director::SetRoster, TEXT("host source:id revision:int roster:count? session:id? > source:id state:id revision:int lifetime:id? session:id? roster:int? intensity:int? started:int? stop_at:int? timer:int? armed:object? attempts:int? fires:int? progress:int? next:int? suspended:bool? resting:bool? reconciling:bool? outstanding:int? expired:bool? visibility:int? closed_at:int? dropped:int?"));
	FESGContext::Register(TEXT("director"), TEXT("director_stop"), &ESG::Director::Stop, TEXT("host source:id revision:int session:id? > source:id state:id revision:int lifetime:id? session:id? roster:int? intensity:int? started:int? stop_at:int? timer:int? armed:object? attempts:int? fires:int? progress:int? next:int? suspended:bool? resting:bool? reconciling:bool? outstanding:int? expired:bool? visibility:int? closed_at:int? dropped:int? more:bool"));
	FESGContext::Register(TEXT("director"), TEXT("director_restore"), &ESG::Director::Restore, TEXT("host source:id session:id revision:int previous:text? provider:id? version:int? catalog:int? > source:id state:id revision:int lifetime:id? session:id? roster:int? intensity:int? started:int? stop_at:int? timer:int? armed:object? attempts:int? fires:int? progress:int? next:int? suspended:bool? resting:bool? reconciling:bool? outstanding:int? expired:bool? visibility:int? closed_at:int? dropped:int? more:bool?"));
}
